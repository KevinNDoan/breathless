// Read-only diagnostics use snapshots, never an editor's live text storage.
- (void)addMaintenanceTools:(NSMenu *)menu {
    [self libraryCommandGroup:menu title:@"Maintenance" commands:@[
        @[@"maint",@"Activity log…",@"activity"],@[@"maint",@"Check library health…",@"health"],@[@"maint",@"Rehearse library upgrade…",@"rehearse"],
        @[@"maint",@"Browse backup…",@"browse"],@[@"maint",@"Compare backups…",@"compare"],@[@"maint",@"Run recovery drill…",@"drill"],@[],
        @[@"maint",@"Spotlight settings…",@"spotlight"],@[@"maint",@"Remove library from Spotlight",@"unindex"],
        @[@"maint",@"Remembered folders…",@"permissions"],@[@"maint",@"Local data inventory…",@"inventory"],
        @[@"maint",@"Thumbnail budget…",@"cache"],@[@"maint",@"Export preferences…",@"preferences"],@[@"maint",@"Make layout example…",@"example"]]];
    [self libraryCommandGroup:menu title:@"Private library" commands:@[
        @[@"maint",@"Create encrypted library…",@"createVault"],@[@"maint",@"Open encrypted library…",@"openVault"],
        @[@"maint",@"Passphrase and recovery",@"vaultHelp"]]];
}
- (void)maintenance:(NSString *)op {
    if ([op isEqual:@"activity"]) [self activityReport];
    else if ([op isEqual:@"health"]) {
        if (![self captureLibraryChanges]) return;
        NSArray *files=[self libraryQuery:@{@"action":@"portable"}][@"entries"];
        if (!files) return;
        NSArray *issues=[self libraryProblems:files];
        if (issues.count) BLReviewRows(self.window,@"Library health",@"Read-only inspection of stored drafts and their attachments.",issues,nil,NO,nil);
        else BLMessage(self.window,@"Library health",[NSString stringWithFormat:@"Checked %lu files. No unreadable projects, missing embedded data or broken library links were detected.",files.count]);
    } else if ([op isEqual:@"rehearse"]) {
        if (![self send:BLSave entry:0 value:nil]) return;
        NSDictionary *r=[self libraryQuery:@{@"action":@"rehearse"}];
        if (r) BLMessage(self.window,@"Upgrade rehearsal",[NSString stringWithFormat:@"The temporary copy reopened with %@ files. Current size is %@. The upgraded library would use %@. The temporary copy was removed.",r[@"files"],[self fileSizeLabel:r[@"before"]],[self fileSizeLabel:r[@"after"]]]);
    } else if ([@[@"browse",@"compare",@"drill"] containsObject:op]) {
        NSOpenPanel *panel=[NSOpenPanel openPanel];panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"breathless"] ?: UTTypeData];
        panel.allowsMultipleSelection=[op isEqual:@"compare"];panel.message=panel.allowsMultipleSelection ? @"Select two .breathless archives." : @"Choose a .breathless archive. The active library will stay unchanged.";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            if (response!=NSModalResponseOK) return;
            if ([op isEqual:@"drill"]) { [self recoveryDrill:panel.URL];return; }
            if (panel.allowsMultipleSelection && panel.URLs.count!=2) { [self showError:@"Select exactly two backups."];return; }
            NSMutableArray *inputs=[NSMutableArray array];
            for (NSURL *url in panel.URLs) {
                NSData *bytes=[NSData dataWithContentsOfURL:url];
                if (!bytes || ![self libraryQuery:@{@"action":@"verify",@"path":url.path}]) return;
                NSDictionary *data=[NSJSONSerialization JSONObjectWithData:bytes options:0 error:NULL];
                if (![data isKindOfClass:NSDictionary.class] || ![data[@"entries"] isKindOfClass:NSArray.class]) { [self showError:@"The backup changed during verification."];return; }
                [inputs addObject:data[@"entries"]];
            }
            if (inputs.count==1) [self browseArchive:inputs.firstObject];
            else [self compareArchives:inputs[0] with:inputs[1] names:[panel.URLs valueForKey:@"lastPathComponent"]];
        }];
    } else if ([op isEqual:@"inventory"]) [self dataInventory];
    else if ([op isEqual:@"permissions"]) [self manageLocations];
    else if ([op isEqual:@"preferences"]) [self exportSafePreferences];
    else if ([op isEqual:@"cache"]) [self configureLibraryCache];
    else if ([op isEqual:@"example"]) [self makeLibraryExample];
    else if ([op isEqual:@"spotlight"] || [op isEqual:@"unindex"]) [self configureLibrarySpotlight:[op isEqual:@"unindex"]];
    else [self managePrivateLibrary:op];
}
- (NSString *)fileSizeLabel:(NSNumber *)bytes {
    return [NSByteCountFormatter stringFromByteCount:bytes.longLongValue countStyle:NSByteCountFormatterCountStyleFile];
}
- (void)activityReport {
    NSInteger days=[self.libraryPreferences[@"activityDays"] ?: @30 integerValue];
    NSMutableAttributedString *list=[NSMutableAttributedString new];
    for (NSDictionary *event in self.libraryPreferences[@"activity"]) {
        if ([event[@"at"] doubleValue]<NSDate.date.timeIntervalSince1970-days*86400.0) continue;
        BLReportLine(list,[NSString stringWithFormat:@"%@   ·   %@",BLShortDate(event[@"at"]),[event[@"event"] capitalizedString]],
            [event[@"ids"] count] ? [@"File IDs   " stringByAppendingString:[[event[@"ids"] valueForKey:@"stringValue"] componentsJoinedByString:@", "]] : @"",nil);
    }
    if (!list.length) BLReportLine(list,days ? @"No recent activity" : @"Logging is off",nil,nil);
    BLProjectReport(self.window,@"Local activity",[NSString stringWithFormat:@"Retained for %ld days. Only time, action and file IDs are logged.",days],@[list],@"Retention…",nil,^(id key){
        if (![key isEqual:@"accept"]) return;
        BLTextPrompt(self.window,@"Keep activity",@"Enter days from 1 to 365, or 0 to clear the log and stop recording.",@(days).stringValue,^(NSString *value){
            if (!value.length || [value rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound || value.integerValue>365) { [self showError:@"Enter a number from 0 to 365."];return; }
            self.libraryPreferences[@"activityDays"]=@(value.integerValue);
            [self logLibraryEvent:@"Retention updated" files:@[]];
        });
    });
}
- (NSArray *)archiveMembers:(NSDictionary *)file {
    NSMutableArray *members=[NSMutableArray array];
    NSString *archive=file[@"rtfd"] ?: file[@"archive"], *kind=file[@"kind"] ?: @"Document";
    if (![archive isKindOfClass:NSString.class] || !archive.length) return @[];
    void (^append)(NSString *,NSData *)=^(NSString *name,NSData *data) {
        if (data && name.length) [members addObject:@[name,data]];
    };
    @try {
        if ([kind isEqual:@"Document"]) {
            NSData *data=[[NSData alloc]initWithBase64EncodedString:archive options:0];
            NSFileWrapper *wrapper=data ? [[NSFileWrapper alloc]initWithSerializedRepresentation:data] : nil;
            if (!wrapper.isDirectory) return @[];
            for (NSString *name in wrapper.fileWrappers) {
                if ([name hasPrefix:@"breathless-"] || [name caseInsensitiveCompare:@"TXT.rtf"]==NSOrderedSame) continue;
                NSFileWrapper *member=wrapper.fileWrappers[name];
                if (member.isRegularFile) append(name,member.regularFileContents);
            }
        } else if ([kind isEqual:@"Latex"]) {
            NSDictionary *project=[NSJSONSerialization JSONObjectWithData:[archive dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
            if ([project isKindOfClass:NSDictionary.class] && [project[@"files"] isKindOfClass:NSDictionary.class]) for (NSString *name in project[@"files"]) {
                NSString *value=project[@"files"][name];
                if ([value isKindOfClass:NSString.class]) append(name,[[NSData alloc]initWithBase64EncodedString:value options:0]);
            }
        } else if ([kind isEqual:@"Manuscript"]) {
            for (BLPart *part in [BLBinder decode:archive].all) {
                if (part.asset) append(part.title,[[NSData alloc]initWithBase64EncodedString:part.data[@"asset"] options:0]);
                if ([part.data[@"rtfd"] length]) [members addObjectsFromArray:[self archiveMembers:@{@"rtfd":part.data[@"rtfd"]}]];
            }
        }
    } @catch (NSException *exception) { (void)exception;return @[]; }
    return members.copy;
}
- (BOOL)fileOpens:(NSDictionary *)file {
    NSString *archive=file[@"rtfd"] ?: file[@"archive"] ?: @"", *kind=file[@"kind"] ?: @"Document";
    @try {
        if ([kind isEqual:@"Latex"]) return archive.length ? [BLTeXEditor mainSourceForProject:archive]!=nil : [file[@"body"] isKindOfClass:NSString.class];
        if ([kind isEqual:@"Manuscript"]) return [BLBinder decode:archive]!=nil;
        BLWritingView *view=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
        return [view loadBody:file[@"body"] ?: @"" archive:archive];
    } @catch (NSException *exception) { (void)exception;return NO; }
}
- (NSArray *)libraryProblems:(NSArray *)files {
    NSMutableArray *issues=[NSMutableArray array];
    NSMutableSet *ids=[NSMutableSet set];for (NSDictionary *f in files) if (f[@"id"]) [ids addObject:f[@"id"]];
    NSRegularExpression *links=[NSRegularExpression regularExpressionWithPattern:@"breathless://file/([0-9]+)" options:0 error:NULL];
    NSRegularExpression *media=[NSRegularExpression regularExpressionWithPattern:@"\\\\includegraphics(?:\\[[^\\]]*\\])?\\{([^}]+)\\}" options:0 error:NULL];
    for (NSDictionary *file in files) @autoreleasepool {
        NSString *name=[file[@"title"] length] ? file[@"title"] : @"Untitled";
        if (![self fileOpens:file]) { [issues addObject:@[name,@"The stored project or formatted document could not be opened."]];continue; }
        if ([[self measureLibrary:@{@"entries":@[file]}][@"unreadable"] boolValue]) [issues addObject:@[name,@"An attachment or project member is unreadable."]];
        NSString *body=file[@"body"] ?: @"";
        for (NSTextCheckingResult *hit in [links matchesInString:body options:0 range:NSMakeRange(0,body.length)]) {
            NSString *target=[body substringWithRange:[hit rangeAtIndex:1]];
            if (![ids containsObject:@(target.longLongValue)]) [issues addObject:@[name,[@"Missing library file " stringByAppendingString:target]]];
        }
        if ([file[@"kind"] isEqual:@"Latex"]) {
            NSArray *members=[[self archiveMembers:file] valueForKey:@"firstObject"];
            for (NSTextCheckingResult *hit in [media matchesInString:body options:0 range:NSMakeRange(0,body.length)]) {
                NSString *asset=[body substringWithRange:[hit rangeAtIndex:1]];
                BOOL found=[members containsObject:asset];
                if (!asset.pathExtension.length) for (NSString *path in members) if ([path.stringByDeletingPathExtension isEqual:asset]) { found=YES;break; }
                if (!found) [issues addObject:@[name,[@"Check the graphics path for " stringByAppendingString:asset]]];
            }
        }
    }
    return issues;
}
- (void)browseArchive:(NSArray *)files {
    if (!files.count) { BLMessage(self.window,@"Empty backup",@"There are no files in this backup.");return; }
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *file in files) [rows addObject:@[[file[@"title"] length] ? file[@"title"] : @"Untitled",file[@"kind"] ?: @"Document"]];
    BLReviewRows(self.window,@"Browse backup",@"Read-only. Select a file to inspect its text and attachments.",rows,@"Inspect",NO,^(NSIndexSet *selected){
        if (selected.firstIndex>=files.count) return;
        NSDictionary *file=files[selected.firstIndex]; NSArray *members=[self archiveMembers:file];
        NSMutableAttributedString *text=[NSMutableAttributedString new];
        BLReportLine(text,rows[selected.firstIndex][0],file[@"body"],nil);
        NSMutableAttributedString *assets=[NSMutableAttributedString new];NSUInteger i=0;
        for (NSArray *item in members) BLReportLine(assets,item[0],[self fileSizeLabel:@([item[1] length])],@(i++).stringValue);
        BLProjectReport(self.window,@"Backup preview",members.count ? @"Choose an attachment to save an independent copy." : @"This file has no supporting files.",
            members.count ? @[text,assets] : @[text],@"Back",nil,^(id result) {
            if ([result isEqual:@"accept"]) { [self browseArchive:files];return; }
            if ((NSUInteger)[result integerValue]>=members.count) return;
            NSArray *member=members[[result integerValue]];
            NSSavePanel *save=NSSavePanel.savePanel;save.nameFieldStringValue=[member[0] lastPathComponent];
            [save beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
                if (answer!=NSModalResponseOK) return;
                NSError *error=nil;if (![member[1] writeToURL:save.URL options:NSDataWritingAtomic error:&error]) [self showError:error.localizedDescription];
                else [self browseArchive:files];
            }];
        });
    });
}
- (NSDictionary *)archiveDifference:(NSArray *)left right:(NSArray *)right {
    NSMutableDictionary *a=[NSMutableDictionary dictionary], *b=[NSMutableDictionary dictionary];
    for (NSDictionary *file in left) a[file[@"id"]]=file;
    for (NSDictionary *file in right) b[file[@"id"]]=file;
    NSMutableSet *keys=[NSMutableSet setWithArray:a.allKeys];[keys addObjectsFromArray:b.allKeys];
    NSMutableArray *rows=[NSMutableArray array];NSUInteger bytes=0;
    for (NSNumber *key in [keys.allObjects sortedArrayUsingSelector:@selector(compare:)]) {
        if ([a[key] isEqual:b[key]]) continue;
        NSString *status=!a[key] ? @"Only in second" : !b[key] ? @"Only in first" : @"Different versions";
        [rows addObject:@[[NSString stringWithFormat:@"#%@    %@",key,b[key][@"title"] ?: a[key][@"title"] ?: @"Untitled"],status]];
        if (b[key]) bytes+=[NSJSONSerialization dataWithJSONObject:b[key] options:0 error:NULL].length;
    }
    return @{@"rows":rows,@"size":@(bytes)};
}
- (void)compareArchives:(NSArray *)a with:(NSArray *)b names:(NSArray *)names {
    NSDictionary *delta=[self archiveDifference:a right:b];
    if (![delta[@"rows"] count]) { BLMessage(self.window,@"No differences",@"The file records match.");return; }
    NSString *summary=[NSString stringWithFormat:@"%@  →  %@    ·    Adding changed and unique records to the first would take about %@.",names[0],names[1],[self fileSizeLabel:delta[@"size"]]];
    BLReviewRows(self.window,@"Compare backups",summary,delta[@"rows"],nil,NO,nil);
}
- (void)recoveryDrill:(NSURL *)url {
    NSDictionary *drill=[self libraryQuery:@{@"action":@"drill",@"path":url.path}];
    if (!drill) return;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *file in drill[@"entries"]) @autoreleasepool {
        NSString *kind=file[@"kind"] ?: @"Document";
        [rows addObject:@[[file[@"title"] length] ? file[@"title"] : @"Untitled",[NSString stringWithFormat:@"%@    ·    %@",kind,[self fileOpens:file] ? @"Opened" : @"Unable to decode"]]];
    }
    if (rows.count) BLReviewRows(self.window,@"Recovery drill",@"Random sample restored in a temporary library, reopened and checked by each format reader.",rows,nil,NO,nil);
    else BLMessage(self.window,@"Empty sample",@"There are no files to restore.");
}
- (NSDictionary *)rememberedLocations {
    NSMutableDictionary *locations=[NSMutableDictionary dictionary];
    NSMutableArray *items=[NSMutableArray array];
    for (NSString *key in self.libraryPreferences) {
        if ([key hasPrefix:@"export-"] || [key isEqual:@"pendingImport"]) [items addObject:@[[self.libraryPreferences[key] stringByDeletingLastPathComponent],key]];
    }
    NSString *dir=self.libraryPreferences[@"schedule"][@"directory"];
    if (dir.length) [items addObject:@[dir,@"schedule"]];
    NSString *links=[self.libraryDirectory stringByAppendingPathComponent:@"Scrivener Links"];
    for (NSString *name in [NSFileManager.defaultManager contentsOfDirectoryAtPath:links error:NULL]) {
        if (![name.pathExtension isEqual:@"plist"]) continue;
        NSString *path=[links stringByAppendingPathComponent:name];
        NSString *source=[NSDictionary dictionaryWithContentsOfURL:[NSURL fileURLWithPath:path] error:NULL][@"source"];
        if (source.length) [items addObject:@[source.stringByDeletingLastPathComponent,path]];
    }
    for (NSArray *pair in items) {
        if (![pair[0] length]) continue;
        if (!locations[pair[0]]) locations[pair[0]]=[NSMutableArray array];
        [locations[pair[0]] addObject:pair[1]];
    }
    return locations;
}
- (void)manageLocations {
    NSDictionary *locations=self.rememberedLocations;
    NSArray *paths=[locations.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    if (!paths.count) { BLMessage(self.window,@"No remembered folders",@"Backup destinations, linked projects and exports will appear here.");return; }
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *path in paths) [rows addObject:@[path.lastPathComponent,path.stringByAbbreviatingWithTildeInPath]];
    BLReviewRows(self.window,@"Remembered folders",@"Forget removes breathless references. macOS permissions are managed in System Settings.",rows,@"Forget…",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=paths.count) return;
        NSString *path=paths[chosen.firstIndex];
        BLChoice(self.window,@"Forget this location?",[NSString stringWithFormat:@"Remove backup schedules, project links and remembered paths for %@. Files on disk stay in place.",path],@"Forget",@"Cancel",^(BOOL yes){
            if (!yes) return;
            for (NSString *key in locations[path]) {
                if (key.isAbsolutePath) {
                    NSError *error=nil;
                    if (![NSFileManager.defaultManager removeItemAtPath:key error:&error]) { [self showError:error.localizedDescription];return; }
                } else [self.libraryPreferences removeObjectForKey:key];
            }
            [self saveLibraryPreferences];[self refreshScrivenerLink];[self installMainMenu];[self updateLayout];
        });
    });
}
- (void)dataInventory {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *name in @[@"Library preferences.json",@"Recovery",@"Scrivener Links",@"Backups",@"Release copies",@"journal.tmp"]) {
        NSString *root=[self.libraryDirectory stringByAppendingPathComponent:name];
        if (![NSFileManager.defaultManager fileExistsAtPath:root]) continue;
        NSUInteger size=[NSFileManager.defaultManager attributesOfItemAtPath:root error:NULL].fileSize;
        for (NSString *member in [NSFileManager.defaultManager enumeratorAtPath:root]) size+=[NSFileManager.defaultManager attributesOfItemAtPath:[root stringByAppendingPathComponent:member] error:NULL].fileSize;
        [rows addObject:@[name,[self fileSizeLabel:@(size)]]];
    }
    NSSet *present=[NSSet setWithArray:[[self libraryQuery:@{@"action":@"portable"}][@"entries"] valueForKey:@"id"] ?: @[]];
    NSUInteger stale=0;
    for (NSString *key in self.libraryPreferences) if ([@[@"workspace",@"comments",@"opened",@"scratch",@"brief",@"export",@"variants"] containsObject:[key componentsSeparatedByString:@"-"].firstObject] &&
        ![present containsObject:@(key.lastPathComponent.pathExtension.length ? 0 : [[key componentsSeparatedByString:@"-"].lastObject longLongValue])]) stale++;
    [rows addObject:@[@"Detached per-file preferences",[NSString stringWithFormat:@"%lu records remain for files no longer in the library.",stale]]];
    [rows addObject:@[@"Thumbnails",[self fileSizeLabel:@(self.libraryCoverBytes)]]];
    NSString *destination=self.libraryPreferences[@"schedule"][@"directory"];
    if (destination) [rows addObject:@[@"Scheduled archives",destination]];
    BLReviewRows(self.window,@"Local data inventory",@"Deleting a document does not erase past exports, backups or detached preferences.",rows,nil,NO,nil);
}
- (NSDictionary *)shareableWritingDefaults:(NSDictionary *)record {
    NSMutableDictionary *settings=[NSMutableDictionary dictionary];
    for (NSString *name in @[@"font",@"paper"]) if ([record[name] isKindOfClass:NSString.class]) settings[name]=record[name];
    for (NSString *name in @[@"size",@"spacing",@"line",@"before",@"after",@"align",@"red",@"green",@"blue",@"underline",@"strike"])
        if ([record[name] isKindOfClass:NSNumber.class]) settings[name]=record[name];
    return settings;
}
- (NSDictionary *)shareablePreferences {
    NSMutableDictionary *out=[NSMutableDictionary dictionary];
    NSDictionary *writing=[self shareableWritingDefaults:[NSUserDefaults.standardUserDefaults dictionaryForKey:@"BLNewDocument"]];
    if (writing.count) out[@"BLNewDocument"]=writing;
    for (NSString *key in self.libraryPreferences) {
        if ([key hasPrefix:@"commands-"]) {
            // Shortcut targets are full menu paths. Menus containing named layouts,
            // folder names and other document-specific items are private.
            NSMutableDictionary *portable=[NSMutableDictionary dictionary];
            NSDictionary *bindings=self.libraryPreferences[key];
            for (NSString *shortcut in bindings) {
                NSString *path=bindings[shortcut];
                if (![path isKindOfClass:NSString.class] || ![self parseKey:shortcut]) continue;
                NSArray *parts=[path componentsSeparatedByString:@"  ›  "];
                BOOL named=[parts.firstObject isEqual:@"Workspace"] && parts.count==2 &&
                    ![@[@"Focus",@"Leave Focus",@"Next pane",@"Review outline…",@"Save layout…",@"Restore last workspace at launch",
                        @"Hide drafts when switching apps",@"Reduce background work on battery or in Low Power Mode",
                        @"Patterned review marks",@"Local diagnostics…"] containsObject:parts.lastObject];
                for (NSString *group in @[@"Delete layout",@"Manage tags",@"Recent searches",@"Saved searches",@"Move to Folder",@"Move Folder To",@"Folders",@"Character styles",
                    @"Snippets",@"Open recent",@"Project files",@"Bookmarks",@"Move to folder",@"Folder"]) {
                    if ([parts containsObject:group]) { named=YES;break; }
                }
                if (!named) portable[shortcut]=path;
            }
            out[key]=portable;
        }
        if ([@[@"columns",@"density",@"energy",@"speech",@"mask",@"cacheMiB"] containsObject:key] && [self.libraryPreferences[key] isKindOfClass:NSNumber.class])
            out[key]=self.libraryPreferences[key];
        if (![key hasPrefix:@"layouts-"]) continue;
        // Scope, selection, labels and source locations can disclose content.
        NSMutableArray *presets=[NSMutableArray array];
        for (NSDictionary *layout in [self.libraryPreferences[key] allValues]) {
            NSMutableDictionary *geometry=[NSMutableDictionary dictionary];
            for (NSString *field in @[@"kind",@"comments",@"outline",@"collapsed",@"count",@"metric",@"rulers",@"zoom",@"explicit"]) {
                if ([layout[field] isKindOfClass:NSNumber.class]) geometry[field]=layout[field];
            }
            [presets addObject:geometry];
        }
        out[key]=presets;
    }
    return @{@"format":@"breathless-preferences-1",@"preferences":out};
}
- (void)exportSafePreferences {
    NSData *data=[NSJSONSerialization dataWithJSONObject:self.shareablePreferences options:NSJSONWritingPrettyPrinted|NSJSONWritingSortedKeys error:NULL];
    NSSavePanel *panel=NSSavePanel.savePanel;panel.nameFieldStringValue=@"breathless preferences.json";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSError *error=nil;if (![data writeToURL:panel.URL options:NSDataWritingAtomic error:&error]) [self showError:error.localizedDescription];
    }];
}
- (NSUInteger)libraryCoverBytes {
    NSUInteger bytes=0;
    for (NSNumber *key in self.libraryThumbnailSizes) if ([self.libraryPDFCovers objectForKey:key]) bytes+=[self.libraryThumbnailSizes[key] unsignedIntegerValue];
    return bytes;
}
- (NSUInteger)libraryCacheLimit {
    return MIN(512,[self.libraryPreferences[@"cacheMiB"] ?: @32 unsignedIntegerValue])*1024*1024;
}
- (void)configureLibraryCache {
    BLTextPromptWithAction(self.window,@"Thumbnail budget",[NSString stringWithFormat:@"About %@ can be reclaimed from PDF covers. Enter 0–512 MiB. Saving clears cached covers only.",[self fileSizeLabel:@(self.libraryCoverBytes)]],
        @(self.libraryCacheLimit/1024/1024).stringValue,@"Clear and set",^(NSString *value){
        if (!value.length || [value rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound || value.integerValue>512) { [self showError:@"Enter 0 to 512."];return; }
        self.libraryPreferences[@"cacheMiB"]=@(value.integerValue);
        [self.libraryPDFCovers removeAllObjects]; [self.libraryThumbnailSizes removeAllObjects];[self saveLibraryPreferences];
    });
}
- (NSString *)layoutExample:(BLWritingView *)source {
    BLWritingView *sample=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
    [sample applyNewDocumentDefaults];[sample choosePaper:source.paperName];sample.paperMargins=source.paperMargins;
    NSString *text=@"The path turns between two trees. A small boat crosses the water.\n\n";
    sample.string=[@"" stringByPaddingToLength:text.length*35 withString:text startingAtIndex:0];
    [sample.textStorage setAttributes:sample.bodyAttributes range:NSMakeRange(0,sample.string.length)];
    return [sample encodedDocument:NULL];
}
- (void)makeLibraryExample {
    if (!self.inEntry || self.kind!=BLDocument) { [self showError:@"Open a Document to copy its paper size and margins into a synthetic example."];return; }
    NSString *archive=[self layoutExample:self.writing];NSData *bytes=[[NSData alloc]initWithBase64EncodedString:archive options:0];
    NSFileWrapper *wrapper=bytes ? [[NSFileWrapper alloc]initWithSerializedRepresentation:bytes] : nil;
    if (!wrapper) { [self showError:@"Could not create a synthetic example."];return; }
    NSSavePanel *panel=NSSavePanel.savePanel;panel.nameFieldStringValue=@"Layout example.rtfd";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSError *error=nil;if (![wrapper writeToURL:panel.URL options:NSFileWrapperWritingAtomic originalContentsURL:nil error:&error]) [self showError:error.localizedDescription];
    }];
}
