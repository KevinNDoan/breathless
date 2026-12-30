// The selected destination and immutable bytes belong to this export, even
// if the user immediately opens a different project while the worker runs.
static BOOL writeSourceFolder(BLFiles *files, NSURL *target, NSError **error) {
    NSMutableSet *names=[NSMutableSet set];
    if (!target.isFileURL || !files.count) return NO;
    for (NSString *path in files) if (!reservePath(names,path)) {
        if (error) *error=projectError([NSString stringWithFormat:@"Rename “%@” to a unique relative path before exporting.",path]);
        return NO;
    }
    NSFileManager *fm=NSFileManager.defaultManager;
    NSURL *stage=[target.URLByDeletingLastPathComponent URLByAppendingPathComponent:
        [@".breathless-" stringByAppendingString:NSUUID.UUID.UUIDString] isDirectory:YES];
    if (![fm createDirectoryAtURL:stage withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    BOOL committed=NO;
    @try {
        for (NSString *path in files) {
            NSURL *url=[stage URLByAppendingPathComponent:path];
            if (![fm createDirectoryAtURL:url.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:error] ||
                ![files[path] writeToURL:url options:NSDataWritingWithoutOverwriting error:error]) return NO;
        }
        if (renamex_np(stage.fileSystemRepresentation,target.fileSystemRepresentation,RENAME_EXCL)) {
            if (error) *error=[NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
            return NO;
        }
        committed=YES;
        return YES;
    } @finally {
        if (!committed) [fm removeItemAtURL:stage error:NULL];
    }
}
- (void)presentExportPanel:(NSSavePanel *)panel completion:(void (^)(NSModalResponse))completion {
    [panel beginSheetModalForWindow:self.window completionHandler:completion];
}
- (void)chooseExport:(NSString *)name type:(UTType *)type message:(NSString *)message save:(void (^)(NSURL *))save {
    if (!self.window || self.window.attachedSheet) return;
    NSSavePanel *panel;
    if ([type isEqual:UTTypeFolder]) {
        NSOpenPanel *folder=NSOpenPanel.openPanel;
        folder.canChooseDirectories=YES; folder.canChooseFiles=NO;
        folder.prompt=@"Export Here";
        panel=folder;
    } else {
        panel=NSSavePanel.savePanel;
        if (type) panel.allowedContentTypes=@[type];
        panel.nameFieldStringValue=name;
        panel.prompt=@"Export";
    }
    panel.canCreateDirectories=YES;
    panel.message=message;
    [self presentExportPanel:panel completion:^(NSModalResponse response) {
        if (response!=NSModalResponseOK) return;
        if (!panel.URL) { [self showError:@"Choose a location to save your export."]; return; }
        if (BLCheckBookDestination(self.window,panel.URL)) save(panel.URL);
    }];
}
- (void)exportData:(NSData *)data name:(NSString *)name type:(UTType *)type {
    if (!data) { [self showError:@"The file is unavailable. Reopen the project and choose an existing file."]; return; }
    NSData *frozen=data.copy;
    NSString *message=[type isEqual:UTTypePDF] ? @"Save the compiled PDF without the project source." :
        [type isEqual:UTTypeZIP] ? @"Save the project and its recorded build dependencies." : @"Save a copy of this file.";
    [self chooseExport:name type:type message:message save:^(NSURL *url) {
        if (self.snapshotWriter) { self.snapshotWriter(frozen,url); return; }
        NSError *error=nil;
        if (![frozen writeToURL:url options:NSDataWritingAtomic error:&error]) [self showError:error.localizedDescription];
        else BLExportReceipt(self.window,url,nil);
    }];
}
- (void)exportRecovery:(id)sender {
    (void)sender;
    [self exportData:[self.brokenProject dataUsingEncoding:NSUTF8StringEncoding] name:@"LaTeX recovery.json" type:UTTypeJSON];
}
- (void)exportFile:(NSMenuItem *)sender {
    NSString *path=sender.representedObject;
    [self exportData:self.files[path] name:path.lastPathComponent type:nil];
}
- (NSString *)exportBase {
    return self.projectName.length ? self.projectName : self.root.lastPathComponent.stringByDeletingPathExtension;
}
- (void)exportSourcesAsZIP:(BOOL)zip {
    if (!self.files.count || self.brokenProject) {
        [self showError:@"This project couldn’t be read. Export the recovery copy to keep the original data."];
        return;
    }
    BLFiles *files=[[NSDictionary alloc] initWithDictionary:self.files copyItems:YES];
    NSString *base=self.exportBase;
    NSString *message=[NSString stringWithFormat:@"%@ Includes %lu project file%@, with source comments and original images.",
        zip ? @"Save an editable ZIP." : [NSString stringWithFormat:@"Choose where to create the “%@” folder.",base],
        files.count,files.count==1 ? @"" : @"s"];
    [self chooseExport:zip ? [base stringByAppendingPathExtension:@"zip"] : base type:zip ? UTTypeZIP : UTTypeFolder
               message:message save:^(NSURL *url) {
        NSURL *target=url;
        if (!zip) {
            target=[url URLByAppendingPathComponent:base isDirectory:YES];
            for (NSUInteger i=2; [NSFileManager.defaultManager fileExistsAtPath:target.path]; i++) {
                if (i>10000) { [self showError:@"Choose another folder for this project."]; return; }
                target=[url URLByAppendingPathComponent:[NSString stringWithFormat:@"%@ %lu",base,i] isDirectory:YES];
            }
        }
        BOOL (^write)(NSError **)=^BOOL(NSError **error) {
            if (!zip) return writeSourceFolder(files,target,error);
            NSData *archive=zipProject(files);
            if (!archive.length) {
                if (error) *error=projectError(@"Couldn’t create the ZIP. Try exporting a project folder instead.");
                return NO;
            }
            return [archive writeToURL:target options:NSDataWritingAtomic error:error];
        };
        id<BLBookExportHost> host=(id)self.window.delegate;
        if ([host respondsToSelector:@selector(writeBookDirectory:operation:)]) [host writeBookDirectory:target operation:write];
        else {
            NSError *error=nil;
            if (!write(&error)) [self showError:error.localizedDescription ?: @"Couldn’t write the project. Choose another location."];
            else BLExportReceipt(self.window,target,nil);
        }
    }];
}
- (void)exportZIP:(id)sender { (void)sender; [self exportSourcesAsZIP:YES]; }
- (void)exportProject:(id)sender { (void)sender; [self exportSourcesAsZIP:NO]; }

- (void)saveRenderedPDF {
    [self exportData:self.renderedPDF name:[self.exportBase stringByAppendingPathExtension:@"pdf"] type:UTTypePDF];
}
- (void)exportPDF:(id)sender {
    (void)sender;
    if (self.currentExportPDF) { [self saveRenderedPDF]; return; }
    if (self.brokenProject || self.readOnly || !self.root) {
        [self showError:@"Open an editable project with a main TeX file to compile its PDF."];
        return;
    }
    if (self.partialOutput && self.currentPrintPDF && !self.busy) {
        NSUInteger job=self.job;
        BLChoice(self.window,@"Export the whole project?",@"The preview shows one chapter. Compile all chapters for a complete PDF or save just this chapter.",
                 @"Compile & Export All",@"Export Chapter",^(BOOL all) {
            if (job!=self.job) return;
            if (all) { self.pendingPDFExport=YES; [self compile:nil]; }
            else [self saveRenderedPDF];
        });
        return;
    }
    self.pendingPDFExport=YES;
    if (!self.busy) [self compile:nil];
    self.status.stringValue=@"Compiling for export…";
}
- (void)resumePDFExport:(NSNotification *)note {
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowDidEndSheetNotification object:note.object];
    NSUInteger job=self.job;
    dispatch_async(dispatch_get_main_queue(),^{
        if (job==self.job && self.pendingPDFExport && !self.busy)
            [self finishPDFExport:YES success:self.currentExportPDF!=nil];
    });
}
- (void)finishPDFExport:(BOOL)current success:(BOOL)success {
    if (!self.pendingPDFExport) return;
    if (!current || (success && self.partialOutput)) { [self compile:nil]; return; }
    // An unrelated sheet (e.g. Find) may have opened while TeX was running.
    // Keep the request alive until AppKit can present the save panel.
    if (self.window.attachedSheet) {
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(resumePDFExport:)
            name:NSWindowDidEndSheetNotification object:self.window];
        return;
    }
    self.pendingPDFExport=NO;
    if (success) [self saveRenderedPDF];
    else {
        self.status.stringValue=@"PDF export failed · Fix the error and export again";
        if (self.renderedPDF) {
            NSData *last=self.renderedPDF;
            NSString *name=[self.exportBase stringByAppendingString:@" (previous build).pdf"];
            BLChoice(self.window,@"The latest changes didn’t compile",@"Fix the highlighted error and try again, or save the last successful PDF without your latest edits.",
                @"Review Error",@"Export Previous PDF",^(BOOL review){
                    if (review) [self displayIssue:0];
                    else [self exportData:last name:name type:UTTypePDF];
                });
        }
    }
}
