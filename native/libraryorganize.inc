// Per-library preferences stay outside the portable document payload. Alias
// targets, import provenance and the archive lock belong to the document.
- (void)storeFolder:(NSString *)path setting:(NSString *)key value:(id)value {
    NSMutableDictionary *folders=[self.libraryPreferences[@"folders"] mutableCopy] ?: [NSMutableDictionary dictionary];
    NSMutableDictionary *folder=[folders[path] mutableCopy] ?: [NSMutableDictionary dictionary];
    id previous=folder[key];
    if (previous==value || [previous isEqual:value]) return;
    [self registerLibraryUndo:[key isEqual:@"order"] ? @"Reorder Files" : @"Edit Folder Note" run:^(BLController *target){
        [target storeFolder:path setting:key value:previous];
    }];
    if (value) folder[key]=value; else [folder removeObjectForKey:key];
    folders[path]=folder;self.libraryPreferences[@"folders"]=folders;
    [self saveLibraryPreferences];
    [self finishList:self.editingID hasEntries:self.hasEntries];
}
- (void)initializeLibraryRecord {
    NSString *folder=self.browser.folderPath ?: @"";
    if (!folder.length && !self.libraryImportFormat.length) return;
    NSArray *keys=@[@(self.editingID)];
    if (![self libraryEdit:@{@"action":@"initialize",@"ids":keys,@"value":folder,@"format":self.libraryImportFormat ?: @""}]) {
        self.browser.folderPath=@"";
        [self showError:@"The file was saved. Its folder could not be applied."];
    } else if (self.libraryImportFormat.length) [self logLibraryEvent:@"Import" files:keys];
}
- (void)recordLibraryExport:(NSURL *)url key:(uint64_t)key {
    if (!key || !url.isFileURL || !self.libraryPreferences) return;
    self.libraryPreferences[[NSString stringWithFormat:@"export-%llu",key]]=url.path;
    [self logLibraryEvent:@"Export" files:@[@(key)]];
}
- (void)logLibraryEvent:(NSString *)event files:(NSArray *)keys {
    if (!self.libraryPreferences || !event.length) return;
    NSInteger days=[self.libraryPreferences[@"activityDays"] ?: @30 integerValue];
    NSTimeInterval now=NSDate.date.timeIntervalSince1970;
    NSMutableArray *log=[NSMutableArray array];
    if (days>0) {
        [log addObject:@{@"at":@((uint64_t)now),@"event":event,@"ids":keys ?: @[]}];
        for (NSDictionary *item in self.libraryPreferences[@"activity"]) {
            if ([item[@"at"] doubleValue]>=now-86400.0*days && log.count<5000) [log addObject:item];
        }
    }
    self.libraryPreferences[@"activity"]=log; [self saveLibraryPreferences];
}
- (void)libraryCommandGroup:(NSMenu *)menu title:(NSString *)title commands:(NSArray *)commands {
    NSMenu *group=[NSMenu new];
    for (NSArray *cmd in commands) {
        if (!cmd.count) [group addItem:NSMenuItem.separatorItem];
        else [self libraryCommand:cmd[0] title:cmd[1] menu:group value:cmd.count>2 ? cmd[2] : nil];
    }
    [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu=group;
}
- (void)addOrganizerTools:(NSMenu *)menu {
    [self addWritingTools:menu];
    if (!self.inEntry) [menu addItemWithTitle:@"Editions" action:nil keyEquivalent:@""].submenu=self.editionsMenu;
    [self addMaintenanceTools:menu];
    [self libraryCommandGroup:menu title:@"Research" commands:@[
        @[@"research",@"Descriptions, captions and file names…",@"media"],@[@"research",@"Paragraphs by heading…",@"headings"],
        @[@"research",@"Excluded manuscript sections…",@"excluded"],@[@"research",@"Phrase map…",@"map"],
        @[@"research",@"Concordance…",@"concordance"],@[@"research",@"Changed passages…",@"changed"]]];
    if (!self.inEntry) {
        [self libraryCommandGroup:menu title:@"Browse" commands:@[
            @[@"inboxView",@"Inbox"],@[@"archiveView",@"Archived"],@[@"trashGroups",@"Restore a deletion…"],@[],
            @[@"groups",@"Group by project",@"project"],@[@"groups",@"Group by creation month",@"month"],
            @[@"groups",@"Group by last edit week",@"week"],@[@"calendar",@"Activity calendar…"],@[@"range",@"Search a date range…"],@[@"builder",@"Build a search…"],@[@"searchHelp",@"Search syntax…" ]]];
        if (self.browser.folderPath.length) [self libraryCommandGroup:menu title:@"Current folder" commands:@[
            @[@"folderNote",@"Edit private note…"],
            @[],@[@"rank",@"Move selection to top",@"top"],@[@"rank",@"Move selection up",@"up"],
            @[@"rank",@"Move selection down",@"down"],@[@"rank",@"Reset custom order",@"clear"]]];
    } else {
        [self libraryCommand:@"fileInfo" title:@"File information…" menu:menu value:nil];
        [self libraryCommand:self.libraryArchived ? @"resume" : @"archive" title:self.libraryArchived ? @"Resume editing" : @"Archive as read-only" menu:menu value:nil];
    }
}
- (BOOL)removeAliasSelection:(NSArray *)keys {
    NSString *folder=self.browser.folderPath;
    NSMutableArray *matches=[NSMutableArray array];
    for (BLListEntry *row in self.browser.rows) if ([keys containsObject:@(row.entryID)]) {
        if ([row.folder isEqual:folder] || [row.folder hasPrefix:[folder stringByAppendingString:@"/"]]) continue;
        for (NSString *alias in row.organization[@"aliases"]) if ([alias isEqual:folder] || [alias hasPrefix:[folder stringByAppendingString:@"/"]]) {
            [matches addObject:@[@(row.entryID),alias]];break;
        }
    }
    if (!matches.count) return NO;
    if (matches.count!=keys.count) {
        [self showError:@"Select aliases or original files separately. Nothing was removed."];return YES;
    }
    for (NSArray *match in matches) if (![self libraryEdit:@{@"action":@"unalias",@"ids":@[match[0]],@"value":match[1]}]) break;
    return YES;
}
- (void)showLibraryInformation:(NSNumber *)key {
    NSDictionary *record=[self libraryQuery:@{@"action":@"record",@"id":key}];
    if (!record) return;
    NSDictionary *org=record[@"organization"];
    NSString *format=org[@"imported"];
    NSString *when=[NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:[record[@"created"] doubleValue]]
        dateStyle:NSDateFormatterLongStyle timeStyle:NSDateFormatterShortStyle];
    NSMutableAttributedString *report=[NSMutableAttributedString new];
    BLReportLine(report,record[@"title"],[NSString stringWithFormat:@"%@    ·    %@",record[@"kind"],[record[@"folder"] length] ? record[@"folder"] : @"Library"],nil);
    BLReportLine(report,format.length ? [@"Imported from " stringByAppendingString:format.uppercaseString] : @"Created",when,nil);
    BLReportLine(report,@"Last export",self.libraryPreferences[[@"export-" stringByAppendingString:key.stringValue]] ?: @"No recorded export",nil);
    if ([org[@"aliases"] count]) BLReportLine(report,@"Aliases",[org[@"aliases"] componentsJoinedByString:@"\n"],nil);
    BLReportLine(report,@"Description",[org[@"description"] length] ? org[@"description"] : @"None",nil);
    BLProjectReport(self.window,@"File information",@"The description is stored with this file.",@[report],@"Edit description",nil,^(id choice){
        if (![choice isEqual:@"accept"]) return;
        BLTextPrompt(self.window,@"Description",record[@"title"],org[@"description"] ?: @"",^(NSString *text){
            [self libraryEdit:@{@"action":@"description",@"ids":@[key],@"value":text}];
        });
    });
}
- (NSArray *)librarySelectionRecords:(NSArray *)keys {
    NSArray *catalog=[self libraryQuery:@{@"action":@"catalog"}][@"files"];
    NSMutableDictionary *map=[NSMutableDictionary dictionary];
    for (NSDictionary *file in catalog) map[file[@"id"]]=file;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSNumber *key in keys) if (map[key]) [rows addObject:map[key]];
    return rows;
}
- (void)previewRename:(NSArray *)keys values:(NSDictionary *)fields {
    NSMutableSet *seen=[NSMutableSet set];
    NSMutableArray *names=[NSMutableArray array];
    NSMutableAttributedString *preview=[NSMutableAttributedString new];
    BOOL valid=YES;
    NSInteger number=[fields[@"first"] integerValue];
    for (NSDictionary *file in [self libraryQuery:@{@"action":@"catalog"}][@"files"]) if (![keys containsObject:file[@"id"]])
        [seen addObject:@[file[@"folder"],[file[@"title"] lowercaseString]]];
    for (NSDictionary *file in [self librarySelectionRecords:keys]) {
        NSString *title=file[@"title"];
        NSString *name=[fields[@"find"] length] ? [title stringByReplacingOccurrencesOfString:fields[@"find"] withString:fields[@"replacement"]] : title;
        NSString *proposal=[[[fields[@"pattern"] stringByReplacingOccurrencesOfString:@"{n}" withString:[NSString stringWithFormat:@"%03ld",number++]]
               stringByReplacingOccurrencesOfString:@"{date}" withString:file[@"date"]] stringByReplacingOccurrencesOfString:@"{name}" withString:name];
        proposal=[proposal stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSArray *marker=@[file[@"folder"],proposal.lowercaseString];
        NSString *problem=!proposal.length ? @"Empty name" : [seen containsObject:marker] ? @"Name already in use" :
            [file[@"organization"][@"archived"] boolValue] ? @"Archived" : nil;
        if (problem) valid=NO;
        [seen addObject:marker]; [names addObject:proposal];
        BLReportLine(preview,proposal,problem ?: [@"Previously   " stringByAppendingString:title],nil);
    }
    if (keys.count!=names.count) { [self showError:@"The selection changed. Select the files again."];return; }
    BLProjectReport(self.window,@"Rename preview",valid ? @"Names will change together in the order shown." : @"Resolve the conflicts before renaming.",@[preview],
        valid ? @"Rename" : @"Revise",valid ? @"Revise" : nil,^(id choice){
        if (!valid || [choice isEqual:@"alternate"]) [self batchRename:keys defaults:fields];
        else if (![self libraryEdit:@{@"action":@"batchRename",@"ids":keys,@"names":names}]) [self showError:@"Could not rename this selection. Check for conflicting names."];
    });
}
- (void)batchRename:(NSArray *)keys defaults:(NSDictionary *)defaults {
    if (!keys.count) return;
    BLProjectForm(self.window,@"Batch rename",@[@[@"pattern",@"Name with {name}, {n} and {date}",defaults[@"pattern"] ?: @"{n}  {name}"],
        @[@"first",@"First number",defaults[@"first"] ?: @"1"],@[@"find",@"Find in original name",defaults[@"find"] ?: @""],
        @[@"replacement",@"Replace with",defaults[@"replacement"] ?: @""]],@"Preview",^(NSDictionary *fields){ [self previewRename:keys values:fields]; });
}
- (void)configureFolder:(NSString *)folder {
    BLTextPrompt(self.window,@"Private folder note",folder,self.libraryPreferences[@"folders"][folder][@"note"] ?: @"",^(NSString *text){
        [self storeFolder:folder setting:@"note" value:text];
    });
}
- (void)sortFolder:(NSString *)folder move:(NSString *)direction keys:(NSArray *)keys {
    if ([direction isEqual:@"clear"]) { [self storeFolder:folder setting:@"order" value:nil];return; }
    if (!keys.count || self.browser.currentSearch.length) { [self showError:@"Select files in the folder before changing its order."];return; }
    NSMutableArray *order=[NSMutableArray array];
    for (BLListEntry *row in self.browser.rows) [order addObject:@(row.entryID)];
    BOOL down=[direction isEqual:@"down"];
    NSUInteger i=[order indexOfObject:down ? keys.lastObject : keys.firstObject];
    if (i==NSNotFound) return;
    if ([direction isEqual:@"top"]) i=0;
    else if (down) i=i+2>=keys.count ? i+2-keys.count : 0; else if (i) i--;
    [order removeObjectsInArray:keys];
    [order insertObjects:keys atIndexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(MIN(i,order.count),keys.count)]];
    [self storeFolder:folder setting:@"order" value:order];
}
- (void)reviewTrashEvents {
    [self applyLibraryView:@{@"section":@(BLTrashSection)}];
    NSMutableDictionary *events=[NSMutableDictionary dictionary];NSMutableArray *order=[NSMutableArray array];
    for (BLListEntry *row in self.browser.rows) {
        NSString *event=row.organization[@"trash_event"];
        if (!event.length) event=[NSString stringWithFormat:@"Older deletion %llu",row.entryID];
        if (!events[event]) { events[event]=[NSMutableArray array];[order addObject:event]; }
        [events[event] addObject:row];
    }
    if (!order.count) { BLMessage(self.window,@"Trash is empty",@"Deleted files will be grouped here.");return; }
    NSMutableArray *choices=[NSMutableArray array];
    for (NSString *event in order) {
        NSDate *date=[NSDate dateWithTimeIntervalSince1970:event.doubleValue/1e9];
        NSString *when=[event hasPrefix:@"Older"] ? event : [NSDateFormatter localizedStringFromDate:date dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterMediumStyle];
        [choices addObject:@[[NSString stringWithFormat:@"%@    ·    %lu files",when,[events[event] count]],[[events[event] valueForKey:@"title"] componentsJoinedByString:@", "]]];
    }
    BLReviewRows(self.window,@"Deletion events",@"Choose a group to review all its files.",choices,@"Review",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=order.count) return;
        NSArray *group=events[order[chosen.firstIndex]]; NSMutableAttributedString *list=[NSMutableAttributedString new];
        for (BLListEntry *row in group) BLReportLine(list,row.title,row.folder,nil);
        BLProjectReport(self.window,@"Restore deletion",@"This returns every listed file to the library.",@[list],@"Restore group",nil,^(id choice){
            if ([choice isEqual:@"accept"] && [self libraryEdit:@{@"action":@"restore",@"ids":[group valueForKey:@"entryID"]}]) [self applyLibraryView:@{}];
        });
    });
}
- (BOOL)handleLibraryTool:(NSString *)op value:(id)value {
    NSString *path=self.browser.folderPath;
    NSArray *keys=self.librarySelection;
    if ([op isEqual:@"plan"]) [self writingDesk:value];
    else if ([op isEqual:@"maint"]) [self maintenance:value];
    else if ([op isEqual:@"research"]) [self researchLibrary:value];
    else if ([op isEqual:@"inboxView"] || [op isEqual:@"archiveView"]) [self applyLibraryView:@{@"special":[op isEqual:@"inboxView"] ? @"Inbox" : @"Archived"}];
    else if ([@[@"archive",@"resume",@"inbox"] containsObject:op] && keys.count) {
        if (![self closeLibraryPlanning]) return YES;
        if ([self libraryEdit:@{@"action":op,@"ids":keys}] && self.inEntry) [self installMainMenu];
    } else if ([op isEqual:@"alias"]) BLTextPrompt(self.window,@"Add alias",@"Enter a folder path. The original file will stay where it is.",@"",^(NSString *text){
        if (text.length && ![self libraryEdit:@{@"action":op,@"ids":keys,@"value":text}]) [self showError:@"Use a valid folder name."];
    });
    else if ([op isEqual:@"fileInfo"] && keys.count) [self showLibraryInformation:keys.firstObject];
    else if ([op isEqual:@"batchRename"]) [self batchRename:keys defaults:nil];
    else if ([op isEqual:@"trashGroups"]) [self reviewTrashEvents];
    else if ([op isEqual:@"folderNote"]) [self configureFolder:path];
    else if ([op isEqual:@"rank"]) [self sortFolder:path move:value keys:keys];
    else if ([op isEqual:@"groups"]) [self groupLibraryRows:value];
    else if ([op isEqual:@"calendar"] || [op isEqual:@"range"]) [self showDraftCalendar:[op isEqual:@"range"]];
    else if ([op isEqual:@"builder"]) {
        BLVisualQuery *builder=[[BLVisualQuery alloc]initWithTitle:@"Search builder" parent:self.window width:590 height:384];
        [builder display:self.window count:^NSNumber *(NSString *query){
            return [self libraryQuery:@{@"action":@"queryCount",@"query":query}][@"count"] ?: @0;
        } search:^(id query){ [self applyLibraryView:@{@"query":query}]; }];
    } else if ([op isEqual:@"searchHelp"])
        BLMessage(self.window,@"Search syntax",@"Use quotes for exact phrases and -word to exclude a term. Combine groups with AND or OR. Try (ocean OR shore) -winter. For two words in either order within three sentences, try tide NEAR/3 moon. Use title:, folder:, from:2026-01-01 or through:2026-12-31 to narrow the results.");
    else return NO;
    return YES;
}

- (void)groupLibraryRows:(NSString *)mode {
    NSMutableDictionary *groups=[NSMutableDictionary dictionary];
    for (BLListEntry *row in self.browser.rows) {
        NSString *key=row.folder.length ? row.folder : @"Library";
        if ([mode isEqual:@"month"]) key=[BLDayKey([NSDate dateWithTimeIntervalSince1970:row.created]) substringToIndex:7];
        else if ([mode isEqual:@"week"]) {
            NSDate *date=[NSDate dateWithTimeIntervalSince1970:row.modified];
            NSDate *start=nil;[NSCalendar.currentCalendar rangeOfUnit:NSCalendarUnitWeekOfYear startDate:&start interval:NULL forDate:date];
            key=[@"Week of " stringByAppendingString:BLDayKey(start ?: date)];
        }
        if (!groups[key]) groups[key]=[NSMutableArray array];
        [groups[key] addObject:@[[NSString stringWithFormat:@"%@       ·       %@",row.title,BLShortDate(@(row.modified))],@(row.entryID).stringValue]];
    }
    if (!groups.count) { BLMessage(self.window,@"No files",@"Choose a view that contains files.");return; }
    BLGroupedResults *sheet=[[BLGroupedResults alloc]initWithTitle:@"Grouped files" parent:self.window width:644 height:540];
    [sheet display:groups title:@"Click a heading to collapse its files or a title to open it." window:self.window pick:^(NSString *identifier){
        [self openEntry:identifier.longLongValue];
    }];
}
- (void)showDraftCalendar:(BOOL)range {
    NSArray *dates=range ? @[] : [self libraryQuery:@{@"action":@"calendar"}][@"dates"];
    BLDraftCalendar *calendar=[[BLDraftCalendar alloc]initWithTitle:range ? @"Document dates" : @"Saved changes" parent:self.window width:410 height:402];
    [calendar display:dates range:range window:self.window pick:^(NSArray *choice){
        if (range) [self applyLibraryView:@{@"query":[NSString stringWithFormat:@"from:%@ through:%@",choice[0],choice[1]]}];
        else {
            NSMutableArray *rows=[NSMutableArray array];
            for (NSDictionary *file in choice[1]) [rows addObject:@[file[@"title"],file[@"folder"]]];
            BLReviewRows(self.window,choice[0],@"Files with a saved change on this day",rows,@"Open",NO,^(NSIndexSet *selected){
                if (selected.firstIndex<rows.count) [self libraryOpenFile:[choice[1][selected.firstIndex][@"id"] unsignedLongLongValue]];
            });
        }
    }];
}
