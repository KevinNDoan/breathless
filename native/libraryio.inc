// Reading and packing happen away from AppKit. Only the final, complete
// record crosses into the Rust store. Cancel never writes a partial record.
- (void)finishLibraryImport {
    self.libraryImport=nil;
    [self.libraryPreferences removeObjectForKey:@"pendingImport"];
    [self saveLibraryPreferences];
}
- (void)cancelLibraryImport:(NSButton *)sender {
    [self.libraryImport cancel];
    sender.enabled=NO;sender.title=@"Canceling…";
}
// Read only regular members. Following aliases or symbolic links here could
// unexpectedly turn an attachment import into a read outside the package.
- (NSFileWrapper *)readRTFD:(NSURL *)url depth:(NSUInteger)depth error:(NSError **)error {
    if (depth>64 || BLImportProgress().cancelled) return nil;
    NSDictionary *attrs=[NSFileManager.defaultManager attributesOfItemAtPath:url.path error:error];
    if (!attrs) return nil;
    if ([attrs.fileType isEqual:NSFileTypeRegular]) {
        NSData *data=BLReadImportBytes(url,url.lastPathComponent,NSUIntegerMax,error);
        return data ? [[NSFileWrapper alloc]initRegularFileWithContents:data] : nil;
    }
    if (![attrs.fileType isEqual:NSFileTypeDirectory]) {
        if (error) *error=[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadUnsupportedSchemeError userInfo:@{NSLocalizedDescriptionKey:@"This package contains a linked or unsupported member. Copy the original file into the package first."}];
        return nil;
    }
    NSArray *members=[NSFileManager.defaultManager contentsOfDirectoryAtURL:url includingPropertiesForKeys:nil options:0 error:error];
    if (!members) return nil;
    NSMutableDictionary *children=[NSMutableDictionary dictionary];
    for (NSURL *child in members) {
        NSFileWrapper *wrapper=[self readRTFD:child depth:depth+1 error:error];
        if (!wrapper) return nil;
        wrapper.preferredFilename=child.lastPathComponent; children[child.lastPathComponent]=wrapper;
    }
    return [[NSFileWrapper alloc]initDirectoryWithFileWrappers:children];
}
- (void)readLibraryImport:(NSURL *)url size:(unsigned long long)size project:(BOOL)project {
    NSProgress *progress=[NSProgress progressWithTotalUnitCount:size>0 && size<INT64_MAX ? (int64_t)size : -1];
    self.libraryImport=progress;progress.localizedDescription=url.lastPathComponent;
    CGFloat width=MAX(310,MIN(452,NSWidth(self.window.contentView.bounds)-18));
    NSPanel *sheet=[[NSPanel alloc]initWithContentRect:NSMakeRect(0,0,width,160) styleMask:NSWindowStyleMaskTitled
                                              backing:NSBackingStoreBuffered defer:NO];
    sheet.titleVisibility=NSWindowTitleHidden;sheet.titlebarAppearsTransparent=YES;sheet.backgroundColor=pageColor();
    NSTextField *heading=label(@"Importing…",[NSFont systemFontOfSize:18],ink());
    NSTextField *name=label(url.lastPathComponent,[NSFont systemFontOfSize:13],muted());
    NSTextField *counter=label(@"Reading…",[NSFont systemFontOfSize:12],muted());
    heading.frame=NSMakeRect(22,127,width-44,25);name.frame=NSMakeRect(22,99,width-44,20);
    name.lineBreakMode=NSLineBreakByTruncatingMiddle;
    counter.frame=NSMakeRect(22,27,width-151,20);
    NSProgressIndicator *bar=[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(22,69,width-44,18)];
    bar.style=NSProgressIndicatorStyleBar;bar.minValue=0;bar.maxValue=1;
    bar.indeterminate=progress.totalUnitCount<0;
    if (bar.indeterminate) [bar startAnimation:nil];
    NSButton *cancel=BLActionButton(@"Cancel",self,@selector(cancelLibraryImport:),NO);
    cancel.frame=NSMakeRect(width-116,18,94,33);cancel.keyEquivalent=@"\e";
    for (NSView *view in @[heading,name,counter,cancel,bar]) [sheet.contentView addSubview:view];
    NSTimer *update=[NSTimer scheduledTimerWithTimeInterval:.08 repeats:YES block:^(NSTimer *t) {
        (void)t;
        name.stringValue=progress.localizedDescription;
        NSString *done=[NSByteCountFormatter stringFromByteCount:progress.completedUnitCount countStyle:NSByteCountFormatterCountStyleFile];
        if (progress.totalUnitCount>0) {
            bar.doubleValue=progress.fractionCompleted;
            NSString *total=[NSByteCountFormatter stringFromByteCount:progress.totalUnitCount countStyle:NSByteCountFormatterCountStyleFile];
            counter.stringValue=[NSString stringWithFormat:@"%@ of %@",done,total];
        } else counter.stringValue=[done stringByAppendingString:@" read"];
    }];
    __block void (^commit)(void)=nil;
    [self.window beginSheet:sheet completionHandler:^(NSModalResponse response){
        (void)response;
        if (commit) commit();
        [self finishLibraryImport];
    }];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        @autoreleasepool {
            NSThread.currentThread.threadDictionary[BLImportTrackingKey]=progress;
            NSError *error=nil;NSData *bytes=nil;NSString *archive=nil,*body=nil;
            BOOL manuscript=[url.pathExtension.lowercaseString isEqual:@"manuscript"];
            NSString *extension=url.pathExtension.lowercaseString;
            BOOL scriv=[@[@"scriv",@"scrivx"] containsObject:extension];
            BLBinder *book=nil;NSString *signature=nil;
            @try {
                if (scriv) book=BLReadScrivener(url,&signature,&error);
                else if ([extension isEqual:@"rtfd"]) bytes=[self readRTFD:url depth:0 error:&error].serializedRepresentation;
                else if (project) {
                    archive=[BLTeXEditor projectForURL:url error:&error];
                    if (archive && !progress.cancelled) body=[BLTeXEditor mainSourceForProject:archive];
                } else {
                    bytes=BLReadImportBytes(url,url.lastPathComponent,NSUIntegerMax,&error);
                    if (manuscript && bytes && !progress.cancelled) {
                        archive=[[NSString alloc]initWithData:bytes encoding:NSUTF8StringEncoding];
                        if (archive) body=[BLManuscriptEditor textForProject:archive];
                    }
                }
            } @finally { [NSThread.currentThread.threadDictionary removeObjectForKey:BLImportTrackingKey]; }
            dispatch_async(dispatch_get_main_queue(),^{
                [update invalidate];[bar stopAnimation:nil];
                commit=^{
                    if (progress.cancelled) return;
                    if (scriv) {
                        if (book) [self receiveScrivener:book url:url signature:signature];
                        else [self showError:error.localizedDescription ?: @"Could not open this Scrivener project."];
                    } else if (project || manuscript) {
                        NSString *title=url.hasDirectoryPath ? url.lastPathComponent : url.URLByDeletingPathExtension.lastPathComponent;
                        if (!archive || !body) [self showError:error.localizedDescription ?: @"The project could not be decoded. Your library is unchanged."];
                        else [self importCheckedTitle:title body:body archive:archive kind:project ? BLLatex : BLManuscript format:url.pathExtension.lowercaseString];
                    } else if (bytes) [self importLibraryFile:url bytes:bytes];
                    else [self showError:error.localizedDescription ?: @"This file could not be read."];
                };
                [self.window endSheet:sheet];
            });
        }
    });
}
- (NSString *)libraryStringFromBytes:(NSData *)data {
    if (!data.length) return @"";
    NSString *value=nil;
    [NSString stringEncodingForData:data encodingOptions:@{NSStringEncodingDetectionAllowLossyKey:@NO,
         NSStringEncodingDetectionSuggestedEncodingsKey:@[@(NSUTF8StringEncoding),@(NSUTF16StringEncoding)]}
                      convertedString:&value usedLossyConversion:NULL];
    return value;
}
// AppKit owns the rich text and attachments. Freeze those bytes before the
// worker starts and serialize disk writes, including repeated exports to the
// same destination. The completion message refers to the frozen draft.
- (void)writeLibrarySnapshot:(NSData *)data toURL:(NSURL *)url package:(BOOL)package {
    [self writeLibrarySnapshot:data toURL:url package:package identity:self.editingID title:self.displayName];
}
- (void)writeLibrarySnapshot:(NSData *)data toURL:(NSURL *)url package:(BOOL)package identity:(uint64_t)entry title:(NSString *)title {
    if (!data || !url) { [self showError:@"Could not prepare a file to export."];return; }
    NSData *frozen=data.copy;
    uint64_t revision=self.exportRevision;
    NSString *stamp=[NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterMediumStyle];
    self.pendingLibraryExports++;
    if (!self.exportWriter) self.exportWriter=dispatch_queue_create("breathless.library.exports",DISPATCH_QUEUE_SERIAL);
    dispatch_async(self.exportWriter,^{
        @autoreleasepool {
            NSError *error=nil;
            BOOL success=NO;
            if (package) {
                NSFileWrapper *wrapper=[[NSFileWrapper alloc]initWithSerializedRepresentation:frozen];
                success=[wrapper writeToURL:url options:NSFileWrapperWritingAtomic originalContentsURL:nil error:&error];
            } else success=[frozen writeToURL:url options:NSDataWritingAtomic error:&error];
            dispatch_async(dispatch_get_main_queue(),^{
                self.pendingLibraryExports--;
                if (success && entry) [self recordLibraryExport:url key:entry];
                if (!success) {
                    if (self.terminateAfterExports) {self.terminateAfterExports=NO;[NSApp replyToApplicationShouldTerminate:NO];}
                    [self showError:error.localizedDescription ?: @"The export could not be written. Your local draft is safe."];
                } else if (self.terminateAfterExports && !self.pendingLibraryExports) {
                    self.terminateAfterExports=NO;
                    [NSApp replyToApplicationShouldTerminate:[self windowShouldClose:self.window]];
                } else if (!self.terminateAfterExports) {
                    BOOL changed=(entry && entry!=self.editingID) || revision!=self.exportRevision;
                    BLExportReceipt(self.window,url,changed ? [NSString stringWithFormat:@"Exported “%@” at %@",title,stamp] : nil);
                }
            });
        }
    });
}

- (void)cancelLibraryPreview:(BOOL)discard {
    if (!self.previewSession) return;
    self.previewVersion=breathless_cancel_preview();
    if (discard) self.previewSession=nil;
}
- (BOOL)queueLibraryPreview:(NSString *)query completion:(void (^)(NSArray *))completion {
    if (!self.context || !query.length) return NO;
    if (!self.previewSession) {
        BLPreviewSession *session=[BLPreviewSession new];
        session.queue=dispatch_queue_create("breathless.library.preview",DISPATCH_QUEUE_SERIAL);
        NSData *filters=[NSJSONSerialization dataWithJSONObject:@{@"folder":self.browser.folderPath ?: @"",@"special":self.browser.special ?: @""} options:0 error:NULL];
        session.snapshot=breathless_preview_snapshot(self.context,(BLText){filters.bytes,filters.length});
        if (!session.snapshot) return NO;
        self.previewSession=session;
    }
    BLPreviewSession *session=self.previewSession;
    uint64_t generation=self.previewVersion=breathless_cancel_preview();
    __weak BLController *owner=self;
    dispatch_async(session.queue,^{
        @autoreleasepool {
            NSData *bytes=[query dataUsingEncoding:NSUTF8StringEncoding];
            char *json=breathless_preview_rank(session.snapshot,generation,(BLText){bytes.bytes,bytes.length});
            if (!json) return;
            NSArray *records=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:json length:strlen(json)] options:0 error:NULL];
            breathless_preview_free(json);
            NSMutableArray *rows=[NSMutableArray array];
            for (NSDictionary *item in records) {
                BLListEntry *row=[BLListEntry new];row.entryID=[item[@"id"] unsignedLongLongValue];row.title=item[@"title"];
                row.preview=item[@"preview"];row.kind=[item[@"kind"] isEqual:@"Latex"] ? BLLatex : [item[@"kind"] isEqual:@"Manuscript"] ? BLManuscript : BLDocument;
                [rows addObject:row];
            }
            dispatch_async(dispatch_get_main_queue(),^{ if (owner.previewVersion==generation && owner.previewSession==session) completion(rows); });
        }
    });
    return YES;
}

// The plain-text safety copy bridges the autosave delay. Rich snapshots and
// verified commits are still the authority for formatting and attachments.
- (void)stageLibraryDraft:(NSString *)body {
    if (!self.libraryDirectory.length || !self.editingID || !self.inEntry || self.trashed || self.libraryArchived) return;
    if (!self.draftWriter) self.draftWriter=dispatch_queue_create("breathless.draft.recovery",DISPATCH_QUEUE_SERIAL);
    if (!self.draftFile) {
        NSString *name=[NSString stringWithFormat:@"Unsaved %llu %@.txt",self.editingID,NSUUID.UUID.UUIDString];
        self.draftFile=[[self.libraryDirectory stringByAppendingPathComponent:@"Recovery"] stringByAppendingPathComponent:name];
    }
    NSString *path=self.draftFile,*copy=body.copy;
    [self.draftGeneration cancel];NSProgress *version=[NSProgress progressWithTotalUnitCount:1];self.draftGeneration=version;
    dispatch_async(self.draftWriter,^{
        @autoreleasepool {
            if (version.cancelled) return;
            NSError *error=nil;
            NSString *dir=path.stringByDeletingLastPathComponent;
            if (![NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:&error] ||
                ![copy writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:&error]) {
                dispatch_async(dispatch_get_main_queue(),^{
                    if (self.draftGeneration==version) self.saveIcon.toolTip=@"Could not write a recovery copy. Save the document now.";
                });
            }
        }
    });
}
- (void)retireLibraryDraft {
    NSString *path=self.draftFile;
    if (!path.length) return;
    self.draftFile=nil;[self.draftGeneration cancel];self.draftGeneration=nil;
    dispatch_async(self.draftWriter,^{[NSFileManager.defaultManager removeItemAtPath:path error:NULL];});
}
