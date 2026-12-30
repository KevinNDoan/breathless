// A folder is committed by exclusive rename, unlike a replaceable file or
// RTFD package. Its worker owns only frozen member data and the destination.
- (void)writeBookDirectory:(NSURL *)url operation:(BOOL (^)(NSError **error))operation {
    uint64_t entry=self.editingID,revision=self.exportRevision;
    NSString *name=[self.displayName copy];
    NSString *stamp=[NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterMediumStyle];
    self.pendingLibraryExports++;
    if (!self.exportWriter) self.exportWriter=dispatch_queue_create("breathless.library.exports",DISPATCH_QUEUE_SERIAL);
    dispatch_async(self.exportWriter,^{
        @autoreleasepool {
            NSError *error=nil;
            BOOL success=operation(&error);
            dispatch_async(dispatch_get_main_queue(),^{
                self.pendingLibraryExports--;
                if (!success) {
                    if (self.terminateAfterExports) { self.terminateAfterExports=NO; [NSApp replyToApplicationShouldTerminate:NO]; }
                    [self showError:error.localizedDescription ?: @"Couldn’t create the export folder. Choose a fresh name and verify the file names."];
                    return;
                }
                if (entry) [self recordLibraryExport:url key:entry];
                if (self.terminateAfterExports) {
                    if (!self.pendingLibraryExports) {
                        self.terminateAfterExports=NO;
                        [NSApp replyToApplicationShouldTerminate:[self windowShouldClose:self.window]];
                    }
                    return;
                }
                BOOL changed=entry!=self.editingID || revision!=self.exportRevision;
                BLExportReceipt(self.window,url,changed ? [NSString stringWithFormat:@"Exported “%@” at %@",name,stamp] : nil);
            });
        }
    });
}

// A local association is deliberately separate from portable manuscript
// files. Importing an untrusted project cannot grant it a write destination.
- (NSURL *)scrivLinkURL {
    NSURL *dir=[BLBackupDirectory().URLByDeletingLastPathComponent URLByAppendingPathComponent:@"Scrivener Links" isDirectory:YES];
    return [dir URLByAppendingPathComponent:[@(self.editingID).stringValue stringByAppendingPathExtension:@"plist"]];
}
- (void)linkScrivener:(NSURL *)url signature:(NSString *)signature {
    [self linkScrivener:url signature:signature draft:BLScrivenerDraftID(self.book.binder)];
}
- (void)linkScrivener:(NSURL *)url signature:(NSString *)signature draft:(NSString *)draft {
    NSMutableDictionary *link=[@{@"source":url.path,@"expected":signature,@"binder":self.book.binder.root.uid,
        @"draft":draft ?: @"",@"imported":self.scrivLink[@"imported"] ?: NSDate.date} mutableCopy];
    if (self.scrivLink[@"receipts"]) link[@"receipts"]=self.scrivLink[@"receipts"];
    self.scrivLink=link;
    NSURL *path=self.scrivLinkURL;
    NSError *error=nil;
    if (![NSFileManager.defaultManager createDirectoryAtURL:path.URLByDeletingLastPathComponent withIntermediateDirectories:YES
            attributes:@{NSFilePosixPermissions:@0700} error:&error] || ![link writeToURL:path error:&error]) {
        BLMessage(self.window,@"Project link unavailable after quitting",error.localizedDescription);
    }
    [self installMainMenu];
    [self updateLayout];
}
- (void)refreshScrivenerLink {
    self.scrivLink=nil;
    self.saveProjectButton.title=@"Save to .scriv";
    if (!self.isBook || !self.editingID || !self.archiveReadable) return;
    NSDictionary *link=[NSDictionary dictionaryWithContentsOfURL:self.scrivLinkURL error:NULL];
    if ([self.book.binder.root.uid isEqual:link[@"binder"]] &&
        [link[@"source"] isKindOfClass:NSString.class] && [link[@"source"] isAbsolutePath] &&
        [link[@"expected"] isKindOfClass:NSString.class] && [link[@"expected"] length]) self.scrivLink=link;
}
- (void)openScrivener:(NSURL *)url {
    NSString *signature=nil;
    NSError *error=nil;
    BLBinder *book=BLReadScrivener(url,&signature,&error);
    if (!book) { [self showError:error.localizedDescription ?: @"Couldn’t open this Scrivener project."]; return; }
    [self receiveScrivener:book url:url signature:signature];
}
- (void)receiveScrivener:(BLBinder *)book url:(NSURL *)url signature:(NSString *)signature {
    NSURL *root=BLScrivenerRoot(url);
    NSString *archive=book.encoded;
    if (!archive) { [self showError:@"Couldn’t preserve the project. The original is unchanged."]; return; }
    NSDictionary *existing=[self libraryQuery:@{@"action":@"duplicates",@"kind":@"Manuscript",@"body":book.searchableText ?: @"",@"archive":archive}];
    if (existing[@"id"]) {
        BLChoice(self.window,@"A manuscript has matching text",[NSString stringWithFormat:@"“%@” has matching text. Research, notes, formatting and external links may differ. Import a copy to keep both.",existing[@"title"]],@"Open existing",@"Import copy",^(BOOL open){
            if (open) [self libraryOpenFile:[existing[@"id"] unsignedLongLongValue]];
            else [self importScrivenerCopy:book archive:archive root:root signature:signature];
        });return;
    }
    [self importScrivenerCopy:book archive:archive root:root signature:signature];
}
- (void)importScrivenerCopy:(BLBinder *)book archive:(NSString *)archive root:(NSURL *)root signature:(NSString *)signature {
    self.libraryImportFormat=@"scriv";
    BOOL added=[self importTitle:root.lastPathComponent.stringByDeletingPathExtension body:book.searchableText archive:archive kind:BLManuscript];
    self.libraryImportFormat=nil;
    if (!added) return;
    [self linkScrivener:root signature:signature];
    [self updateStatus:BLSaved words:0 detail:nil];
    [self.book focusEditor];
    // Let the import sheet close first. If several packages were opened at
    // once, only the active manuscript should present its compatibility sheet.
    uint64_t imported=self.editingID;
    dispatch_async(dispatch_get_main_queue(),^{
        if (self.editingID==imported && self.isBook && !self.window.attachedSheet)
            [self scrivCompatibility:nil];
    });
}
- (void)showProjectStatus:(NSString *)status atURL:(NSURL *)url {
    self.saveLabel.stringValue=status;
    self.saveLabel.toolTip=[self librarySaveHint:BLSaved detail:[NSString stringWithFormat:@"%@ — %@",status,url.path]];
    self.saveIcon.toolTip=self.saveLabel.toolTip;
    if (!self.saveProjectButton.hidden) {
        self.saveProjectButton.title=status;
        BLReveal(self.saveProjectButton,0,3);
        __weak BLController *controller=self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
            BLHoverButton *button=controller.saveProjectButton;
            if ([button.title isEqual:status]) button.title=@"Save to .scriv";
        });
    } else if (!self.saveLabel.hidden) BLReveal(self.saveLabel,0,3);
    else BLMessage(self.window,status,url.path.stringByAbbreviatingWithTildeInPath);
}
- (BOOL)checkScrivenerDestination:(NSURL *)destination {
    for (NSString *part in destination.URLByDeletingLastPathComponent.URLByResolvingSymlinksInPath.pathComponents)
        if ([part.pathExtension.lowercaseString isEqual:@"scriv"]) {
            BLMessage(self.window,@"Choose another location",@"A new Scrivener package cannot be placed inside an existing project.");
            return NO;
        }
    return YES;
}
- (void)writeScrivener:(NSURL *)destination expected:(NSString *)expected {
    if (!self.isBook || self.trashed || !self.archiveReadable || ![self.window makeFirstResponder:nil]) return;
    if (![self send:BLSave entry:0 value:nil]) return;
    NSError *error=nil;
    if (expected && [BLScrivenerDraftID(self.book.binder) isEqual:self.scrivLink[@"draft"]]) {
        if (!BLScrivenerMatches(destination,expected,&error))
            BLMessage(self.window,@"Couldn’t verify the Scrivener project",error.localizedDescription);
        else [self showProjectStatus:@"Up to date" atURL:destination];
        return;
    }
    NSURL *backup=nil;
    NSString *token=BLWriteScrivener(self.book.binder,destination,expected,&backup,&error);
    if (!token) {
        BLMessage(self.window,@"Couldn’t save the Scrivener project",error.localizedDescription ?: @"The local draft is safe in breathless.");
        return;
    }
    [self recordLibraryExport:destination key:self.editingID];
    if (expected) {
        NSDictionary *receipt=BLScrivenerReceipt(destination,backup,token);
        if (receipt) {
            NSMutableDictionary *link=self.scrivLink.mutableCopy;
            link[@"receipts"]=[(link[@"receipts"] ?: @[]) arrayByAddingObject:receipt]; self.scrivLink=link;
        }
        [self linkScrivener:destination signature:token];
        if (!receipt) BLMessage(self.window,@"Saved without a receipt",@"The current project could not be reread for the change log.");
    }
    if (!backup) [self showProjectStatus:expected ? @"Up to date" : @"Copy exported" atURL:destination];
    else {
        BLChoice(self.window,@"Saved to Scrivener",
            [NSString stringWithFormat:@"The previous project is next to %@ as “%@”.",destination.lastPathComponent,backup.lastPathComponent],
            @"Done",@"Show in Finder",^(BOOL done){
                if (!done) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[destination,backup]];
            });
    }
}
#import "scrivreview.inc"
#import "scrivexchange.inc"
- (void)saveScrivener:(id)sender { [self reviewScrivenerUpdate:sender]; }
- (void)exportScrivener:(id)sender {
    (void)sender;
    if (self.window.attachedSheet || !self.isBook || self.trashed || !self.archiveReadable ||
        ![self.window makeFirstResponder:nil] || !self.book.serializedProject) return;
    uint64_t revision=self.exportRevision;
    [self presentScrivenerCompatibility:^{ [self chooseScrivenerDestination:revision]; }];
}
- (void)chooseScrivenerDestination:(uint64_t)revision {
    NSSavePanel *panel=NSSavePanel.savePanel;
    panel.title=@"Export Scrivener Project";
    panel.message=@"Choose a new name. The project will contain the binder, writing, notes and research.";
    panel.prompt=@"Export";
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"scriv"]];
    NSString *name=self.scrivLink ? [self.exportName stringByAppendingString:@" copy"] : self.exportName;
    panel.nameFieldStringValue=[name stringByAppendingPathExtension:@"scriv"];
    uint64_t entry=self.editingID;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK || entry!=self.editingID || ![self checkScrivenerDestination:panel.URL]) return;
        if (revision!=self.exportRevision) {
            BLMessage(self.window,@"The manuscript changed",@"Review the current project before exporting. No files were written.");
            return;
        }
        [self writeScrivener:panel.URL expected:nil];
    }];
}
- (void)addScrivenerCommands:(NSMenu *)menu {
    if (self.trashed || !self.archiveReadable) return;
    NSMenuItem *copy=[menu addItemWithTitle:@"Export Scrivener Project…" action:@selector(exportScrivener:) keyEquivalent:@"s"];
    copy.target=self;
    copy.keyEquivalentModifierMask=NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [menu addItemWithTitle:@"Scrivener Tools" action:nil keyEquivalent:@""].submenu=self.scrivenerTools;
    [menu addItemWithTitle:@"Scrivener Compatibility…" action:@selector(scrivCompatibility:) keyEquivalent:@""].target=self;
    [menu addItemWithTitle:@"Validate Scrivener Export…" action:@selector(validateScrivener:) keyEquivalent:@""].target=self;
    if (self.scrivLink) {
        [menu addItemWithTitle:@"Review Scrivener Changes…" action:@selector(reviewScrivenerUpdate:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Relink Scrivener Project…" action:@selector(relinkScrivener:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Browse Scrivener Backups…" action:@selector(browseScrivenerBackups:) keyEquivalent:@""].target=self;
    }
    if (self.scrivLink) [menu addItemWithTitle:@"Show Scrivener Project in Finder" action:@selector(revealScrivener:) keyEquivalent:@""].target=self;
}
- (void)revealScrivener:(id)sender {
    (void)sender;
    if (self.scrivLink) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:
        @[[NSURL fileURLWithPath:self.scrivLink[@"source"] isDirectory:YES]]];
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    (void)app;
    // Finder may deliver a File Open event before applicationDidFinishLaunching.
    if (!self.window || self.window.attachedSheet) {
        if (!self.pendingURLs) self.pendingURLs=[NSMutableArray array];
        [self.pendingURLs addObjectsFromArray:urls];
        return;
    }
    for (NSURL *url in urls) {
        if (!url.isFileURL || ![@[@"scriv",@"scrivx",@"manuscript"] containsObject:url.pathExtension.lowercaseString]) continue;
        if (![self leaveEntry]) break;
        [self importURL:url];
    }
    [self.window makeKeyAndOrderFront:nil];
}
- (void)openPendingFiles {
    if (!self.pendingURLs.count || self.window.attachedSheet) return;
    NSArray *urls=self.pendingURLs.copy;
    [self.pendingURLs removeAllObjects];
    [self application:NSApp openURLs:urls];
}
- (void)windowDidEndSheet:(NSNotification *)notification {
    (void)notification;
    if (self.pendingURLs.count) dispatch_async(dispatch_get_main_queue(),^{ [self openPendingFiles]; });
}

