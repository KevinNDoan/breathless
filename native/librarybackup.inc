// Portable archives are independent copies. Restoration always appends with
// fresh IDs and never carries credentials or the authority to overwrite a link.
- (void)measureLibraryContent:(NSDictionary *)record kind:(NSString *)kind counts:(NSMutableDictionary *)counts {
    NSString *archive=record[@"archive"] ?: record[@"rtfd"];
    if (![archive isKindOfClass:NSString.class] || !archive.length) return;
    void (^count)(NSUInteger)=^(NSUInteger bytes){
        counts[@"attachments"]=@([counts[@"attachments"] unsignedIntegerValue]+1);
        counts[@"bytes"]=@([counts[@"bytes"] unsignedLongLongValue]+bytes);
    };
    if ([kind isEqual:@"Document"]) {
        @try {
            NSData *bytes=[[NSData alloc] initWithBase64EncodedString:archive options:0];
            NSFileWrapper *bundle=bytes ? [[NSFileWrapper alloc] initWithSerializedRepresentation:bytes] : nil;
            if (!bundle.isDirectory) {counts[@"unreadable"]=@YES;return;}
            for (NSString *name in bundle.fileWrappers) {
                NSFileWrapper *item=bundle.fileWrappers[name];
                if ([name caseInsensitiveCompare:@"TXT.rtf"]==NSOrderedSame || [name hasPrefix:@"breathless-"]) continue;
                if (item.isRegularFile) count(item.regularFileContents.length);
            }
        } @catch (NSException *exception) { (void)exception;counts[@"unreadable"]=@YES; }
        return;
    }
    NSDictionary *project=[NSJSONSerialization JSONObjectWithData:[archive dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![project isKindOfClass:NSDictionary.class]) {counts[@"unreadable"]=@YES;return;}
    if ([kind isEqual:@"Latex"]) {
        if (![project[@"files"] isKindOfClass:NSDictionary.class] || ![BLTeXEditor mainSourceForProject:archive]) {
            counts[@"unreadable"]=@YES;return;
        }
        for (NSString *name in project[@"files"]) {
            if ([name isEqual:project[@"main"]]) continue;
            NSString *raw=project[@"files"][name];
            NSData *bytes=[raw isKindOfClass:NSString.class] ? [[NSData alloc] initWithBase64EncodedString:raw options:0] : nil;
            if (bytes) count(bytes.length);else counts[@"unreadable"]=@YES;
        }
    } else if ([kind isEqual:@"Manuscript"]) {
        if (![project[@"root"] isKindOfClass:NSDictionary.class] || ![BLManuscriptEditor textForProject:archive]) {
            counts[@"unreadable"]=@YES;return;
        }
        NSMutableArray *nodes=[NSMutableArray arrayWithObject:project[@"root"]];
        while (nodes.count) {
            NSDictionary *node=nodes.lastObject;[nodes removeLastObject];
            if (![node isKindOfClass:NSDictionary.class]) {counts[@"unreadable"]=@YES;continue;}
            if ([node[@"children"] isKindOfClass:NSArray.class]) [nodes addObjectsFromArray:node[@"children"]];
            if ([node[@"asset"] isKindOfClass:NSString.class]) {
                NSData *bytes=[[NSData alloc]initWithBase64EncodedString:node[@"asset"] options:0];
                if (bytes) count(bytes.length);else counts[@"unreadable"]=@YES;
            }
            if ([node[@"rtfd"] isKindOfClass:NSString.class]) [self measureLibraryContent:node kind:@"Document" counts:counts];
        }
    }
}
- (NSDictionary *)measureLibrary:(NSDictionary *)payload {
    NSMutableDictionary *counts=[@{@"attachments":@0,@"bytes":@0,@"unreadable":@NO} mutableCopy];
    for (NSDictionary *e in payload[@"entries"]) @autoreleasepool {
        [self measureLibraryContent:e kind:e[@"kind"] ?: @"Document" counts:counts];
    }
    return counts;
}
- (NSString *)librarySummary:(NSDictionary *)stats media:(NSDictionary *)media {
    NSUInteger files=[stats[@"files"] unsignedIntegerValue],projects=[stats[@"projects"] unsignedIntegerValue];
    NSString *line=[NSString stringWithFormat:@"%lu documents, %lu projects, %@ versions and %@ attachments or supporting files in current drafts.",
                    files-projects,projects,stats[@"versions"],media[@"attachments"]];
    return [media[@"unreadable"] boolValue] ? [line stringByAppendingString:@" Some content could not be decoded. Keep the original library."] : line;
}
- (void)verifyLibraryBackup:(NSURL *)url { [self importURL:url]; }
- (void)verifyLibraryBackup:(NSURL *)url snapshot:(NSData *)snapshot {
    if (!url.isFileURL) return;
    NSDictionary *stats=[self libraryQuery:@{@"action":@"verify",@"path":url.path}];
    if (!stats) return;
    NSData *bytes=snapshot ?: [NSData dataWithContentsOfURL:url];
    NSDictionary *payload=bytes ? [NSJSONSerialization JSONObjectWithData:bytes options:0 error:NULL] : nil;
    if (!payload) { [self showError:@"The archive changed during verification."];return; }
    NSString *summary=[self librarySummary:stats media:[self measureLibrary:payload]];
    BLChoice(self.window,@"Test restore complete",[summary stringByAppendingString:@" Import appends independent copies to your library."],
             @"Import copies",@"Close",^(BOOL import){
        if (!import || ![self leaveEntry]) return;
        if (![bytes isEqual:[NSData dataWithContentsOfURL:url]]) { [self showError:@"The archive changed after verification. Open it again."];return; }
        self.browser.folderPath=@"";self.browser.special=@"";
        [self libraryEdit:@{@"action":@"recover",@"path":url.path}];
    });
}
- (BOOL)captureLibraryChanges {
    if (!self.pendingRichText) return YES;
    NSError *error=nil;
    NSString *archive=self.isBook ? self.book.serializedProject : self.isTeX ? self.tex.serializedProject : [self.writing encodedDocument:&error];
    if (!archive || ![self send:BLWriteRichText entry:self.editingID value:archive]) {
        NSString *detail=error.localizedDescription ?: @"Could not capture the latest changes.";
        [self updateStatus:BLSaveFailed words:0 detail:detail]; [self showError:detail];return NO;
    }
    self.pendingRichText=NO;
    return YES;
}
- (BOOL)writeLibraryBackup:(NSURL *)url selection:(NSArray *)ids scheduled:(BOOL)scheduled {
    if (!url.isFileURL || ![url.pathExtension.lowercaseString isEqual:@"breathless"]) {
        [self showError:@"Use the .breathless extension when saving a library archive."];return NO;
    }
    if (![self captureLibraryChanges]) return NO;
    NSDictionary *payload=[self libraryQuery:ids ? @{@"action":@"portable",@"ids":ids} : @{@"action":@"portable"}];
    if (!payload) return NO;
    NSError *error=nil;
    NSData *bytes=[NSJSONSerialization dataWithJSONObject:payload options:NSJSONWritingSortedKeys error:&error];
    NSDataWritingOptions options=scheduled ? NSDataWritingWithoutOverwriting : NSDataWritingAtomic;
    if (!bytes || ![bytes writeToURL:url options:options error:&error]) {
        [self showError:error.localizedDescription ?: @"The backup could not be written."];return NO;
    }
    [NSFileManager.defaultManager setAttributes:@{NSFilePosixPermissions:@0600} ofItemAtPath:url.path error:NULL];
    if (![bytes isEqual:[NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:&error]]) {
        [self showError:error.localizedDescription ?: @"The archive on disk does not match your draft. Check the backup drive."];return NO;
    }
    NSDictionary *stats=[self libraryQuery:@{@"action":@"verify",@"path":url.path}];
    if (!stats) return NO;
    NSDictionary *media=[self measureLibrary:payload];
    if (!scheduled || [media[@"unreadable"] boolValue]) {
        BLMessage(self.window,[media[@"unreadable"] boolValue] ? @"Check this backup" : @"Test restore complete",
                  [self librarySummary:stats media:media]);
    }
    return ![media[@"unreadable"] boolValue];
}
- (void)chooseLibraryDestination:(NSArray *)ids {
    NSSavePanel *panel=NSSavePanel.savePanel;
    panel.canCreateDirectories=YES;
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"breathless"]];
    panel.nameFieldStringValue=ids.count==1 ? [self.exportName stringByAppendingPathExtension:@"breathless"] :
        ids ? @"Selected files.breathless" : @"Library backup.breathless";
    panel.message=ids ? @"Includes formatting, discussions, supporting files and saved versions." :
        @"Includes the entire library, Trash and version history. Choose a private destination. The backup is unencrypted.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
        if (result==NSModalResponseOK) [self writeLibraryBackup:panel.URL selection:ids scheduled:NO];
    }];
}
- (void)showLibraryStorage {
    NSDictionary *s=[self libraryQuery:@{@"action":@"storage"}];
    if (!s) return;
    NSDictionary *media=[self measureLibrary:[self libraryQuery:@{@"action":@"portable"}]];
    NSString *(^size)(unsigned long long)=^NSString *(unsigned long long bytes){
        return [NSByteCountFormatter stringFromByteCount:(long long)bytes countStyle:NSByteCountFormatterCountStyleFile];
    };
    NSFileManager *fm=NSFileManager.defaultManager;
    unsigned long long projects=0;
    for (NSURL *file in [fm contentsOfDirectoryAtURL:BLBackupDirectory() includingPropertiesForKeys:nil options:0 error:NULL])
        if ([file.pathExtension isEqual:@"manuscript"]) projects+=[fm attributesOfItemAtPath:file.path error:NULL].fileSize;
    NSArray *rows=@[
        @[[NSString stringWithFormat:@"%@ files on disk · %@",s[@"files"],size([s[@"disk"] unsignedLongLongValue])],s[@"path"]],
        @[@"Searchable text",size([s[@"body"] unsignedLongLongValue])],
        @[@"Formatted drafts and project data",size([s[@"archives"] unsignedLongLongValue])],
        @[[NSString stringWithFormat:@"%@ attachments and supporting files",media[@"attachments"]],
          [size([media[@"bytes"] unsignedLongLongValue]) stringByAppendingString:@" decoded, already included in project data"]],
        @[[NSString stringWithFormat:@"%@ saved versions",s[@"versions"]],size([s[@"history"] unsignedLongLongValue])],
        @[@"Local manuscript backups",size(projects)]];
    BLReviewRows(self.window,@"Library storage",@"Content sizes are approximate. File size includes JSON and metadata.",rows,nil,NO,nil);
}
- (void)showRecoveryCenter {
    NSFileManager *fm=NSFileManager.defaultManager;
    NSMutableArray *urls=[NSMutableArray array],*rows=[NSMutableArray array];
    NSString *scheduled=self.libraryPreferences[@"schedule"][@"directory"] ?: @"";
    for (NSString *dir in @[[self.libraryDirectory stringByAppendingPathComponent:@"Recovery"],BLBackupDirectory().path,scheduled]) {
        if (!dir.length) continue;
        NSArray *files=[[fm contentsOfDirectoryAtPath:dir error:NULL] sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
        for (NSString *name in files.reverseObjectEnumerator) {
            BOOL draft=[name hasPrefix:@"Unsaved "] && [name.pathExtension isEqual:@"txt"] && [dir isEqual:[self.libraryDirectory stringByAppendingPathComponent:@"Recovery"]];
            if (!draft && ![@[@"partial",@"breathless",@"manuscript"] containsObject:name.pathExtension]) continue;
            NSString *path=[dir stringByAppendingPathComponent:name];
            if ([path isEqual:self.draftFile]) continue;
            NSString *detail=draft ? @"Recovered plain text. Open a new copy without changing the original." : [name.pathExtension isEqual:@"partial"] ? @"Incomplete save. Reveal original bytes in Finder." :
                [name.pathExtension isEqual:@"manuscript"] ? @"Manuscript backup. Import as a separate project." : @"Test restore before importing independent copies.";
            [rows addObject:@[name,detail]];[urls addObject:[NSURL fileURLWithPath:path]];
        }
    }
    NSString *pending=self.libraryPreferences[@"pendingImport"];
    if (pending.length) {
        [rows addObject:@[pending.lastPathComponent,@"Interrupted import. Retry from the original file."]];
        [urls addObject:[NSURL fileURLWithPath:pending]];
    }
    if (!rows.count) { BLMessage(self.window,@"No recovery files",@"Interrupted saves, pending imports and local backups appear here when available.");return; }
    BLReviewRows(self.window,@"Recovery center",@"Existing drafts stay in your library.",rows,@"Review",NO,^(NSIndexSet *selection){
        if (selection.firstIndex>=urls.count) return;
        NSURL *url=urls[selection.firstIndex];
        if ([url.pathExtension isEqual:@"partial"]) [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[url]];
        else [self importURL:url];
    });
}
- (void)configureBackup {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.canChooseDirectories=YES;panel.canChooseFiles=NO;panel.canCreateDirectories=YES;
    panel.message=@"Choose a private folder. Scheduled archives are unencrypted and include Trash and version history.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        BLTextPrompt(self.window,@"Backup interval",@"Hours between backups while breathless is open, from 1 to 720.",@"24",^(NSString *hourText){
            NSInteger hours=hourText.integerValue;
            if (hours<1 || hours>720) { [self showError:@"Choose an interval of 1 to 720 hours."];return; }
            BLTextPrompt(self.window,@"Backups to keep",@"Keep 1 to 100 scheduled copies. Older unchanged copies move to the Mac Trash.",@"7",^(NSString *text){
                if (text.integerValue<1 || text.integerValue>100) { [self showError:@"Choose a limit of 1 to 100."];return; }
                self.libraryPreferences[@"schedule"]=@{@"directory":panel.URL.path,@"hours":@(hours),@"limit":@(text.integerValue)};
                [self saveLibraryPreferences];[self checkLibraryBackup:nil];
            });
        });
    }];
}
- (NSDictionary *)libraryBackupStamp:(NSString *)path {
    NSDictionary *attr=[NSFileManager.defaultManager attributesOfItemAtPath:path error:NULL];
    if (![attr.fileType isEqual:NSFileTypeRegular] || [attr[NSFileReferenceCount] integerValue]!=1 || !attr.fileModificationDate) return nil;
    return @{@"name":path.lastPathComponent,@"inode":@(attr.fileSystemFileNumber),@"size":@(attr.fileSize),
             @"modified":@(attr.fileModificationDate.timeIntervalSince1970)};
}
- (void)checkLibraryBackup:(NSTimer *)timer {
    (void)timer;
    if (!self.libraryDirectory || self.window.attachedSheet || self.libraryBackupInFlight) return;
    NSFileManager *fm=NSFileManager.defaultManager;
    NSNumber *available=[fm attributesOfFileSystemForPath:self.libraryDirectory error:NULL][NSFileSystemFreeSize];
    unsigned long long free=available.unsignedLongLongValue;
    unsigned long long journal=[fm attributesOfItemAtPath:[self.libraryDirectory stringByAppendingPathComponent:@"journal.json"] error:NULL].fileSize;
    if (available && free<journal+100ULL*1024*1024 && ![self.backupWarning isEqual:@"space"]) {
        self.backupWarning=@"space";
        BLChoice(self.window,@"Low disk space",@"There may be too little room for the next save. Choose a different drive for a recovery archive.",
                 @"Save copy…",@"Later",^(BOOL save){if (save) [self chooseLibraryDestination:nil];});
        return;
    }
    NSMutableDictionary *schedule=[self.libraryPreferences[@"schedule"] mutableCopy];
    if (!schedule) return;
    double now=NSDate.date.timeIntervalSince1970;
    if (now-[schedule[@"last"] doubleValue]<[schedule[@"hours"] doubleValue]*3600) return;
    NSString *dir=schedule[@"directory"];
    BOOL isDirectory=NO;
    if (![fm fileExistsAtPath:dir isDirectory:&isDirectory] || !isDirectory || ![fm isWritableFileAtPath:dir]) {
        if (![self.backupWarning isEqual:dir]) {
            self.backupWarning=dir;BLMessage(self.window,@"Backup location unavailable",[NSString stringWithFormat:@"Reconnect or grant access to %@. breathless will try again in 15 minutes.",dir]);
        }
        return;
    }
    self.libraryBackupInFlight=YES;
    NSString *name=[NSString stringWithFormat:@"breathless %.0f %@.breathless",now,NSUUID.UUID.UUIDString];
    NSString *path=[dir stringByAppendingPathComponent:name];
    BOOL success=[self writeLibraryBackup:[NSURL fileURLWithPath:path] selection:nil scheduled:YES];
    self.libraryBackupInFlight=NO;
    NSDictionary *stamp=[self libraryBackupStamp:path];
    if (!success || !stamp) return;
    NSMutableArray *owned=[schedule[@"created"] mutableCopy] ?: [NSMutableArray array];
    [owned addObject:stamp];
    while (owned.count>MAX(1,[schedule[@"limit"] unsignedIntegerValue])) {
        NSDictionary *old=owned.firstObject;
        NSString *previous=[dir stringByAppendingPathComponent:[old[@"name"] lastPathComponent]];
        if ([previous.pathExtension isEqual:@"breathless"] && [previous.lastPathComponent hasPrefix:@"breathless "] &&
            [old isEqual:[self libraryBackupStamp:previous]]) {
            if (![fm trashItemAtURL:[NSURL fileURLWithPath:previous] resultingItemURL:NULL error:NULL]) break;
        }
        [owned removeObjectAtIndex:0];
    }
    schedule[@"created"]=owned;schedule[@"last"]=@(now);self.libraryPreferences[@"schedule"]=schedule;
    self.backupWarning=nil;[self saveLibraryPreferences];
}
- (void)libraryBackupAction:(NSString *)op {
    if ([op isEqual:@"export"]) [self chooseLibraryDestination:self.librarySelection];
    else if ([op isEqual:@"backup"]) [self chooseLibraryDestination:nil];
    else if ([op isEqual:@"restore"]) {
        NSOpenPanel *panel=NSOpenPanel.openPanel;panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"breathless"]];
        panel.prompt=@"Check archive";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            if (response==NSModalResponseOK) [self verifyLibraryBackup:panel.URL];
        }];
    } else if ([op isEqual:@"storage"]) [self showLibraryStorage];
    else if ([op isEqual:@"recovery"]) [self showRecoveryCenter];
    else if ([op isEqual:@"schedule"]) {
        NSDictionary *schedule=self.libraryPreferences[@"schedule"];
        if (!schedule) { [self configureBackup];return; }
        NSString *details=[NSString stringWithFormat:@"Every %@ hours while open. Keep %@ copies in %@. Stopping leaves existing copies in place.",
                           schedule[@"hours"],schedule[@"limit"],schedule[@"directory"]];
        BLChoice(self.window,@"Scheduled backups",details,@"Change…",@"Stop backups",^(BOOL change){
            if (change) [self configureBackup];
            else { [self.libraryPreferences removeObjectForKey:@"schedule"];[self saveLibraryPreferences]; }
        });
    }
}
