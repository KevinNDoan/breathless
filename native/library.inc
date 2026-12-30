- (NSDictionary *)libraryQuery:(NSDictionary *)query {
    self.libraryResponse=nil;
    NSData *payload=[NSJSONSerialization dataWithJSONObject:query options:0 error:NULL];
    if (!payload || ![self send:BLLibraryQuery entry:0 value:[[NSString alloc] initWithData:payload encoding:NSUTF8StringEncoding]]) return nil;
    NSString *result=self.libraryResponse;
    self.libraryResponse=nil;
    return result.length ? [NSJSONSerialization JSONObjectWithData:[result dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL] : nil;
}
#import "libraryfolders.inc"
- (void)initializeLibrary {
    if (!self.context) return;
    self.libraryDirectory=BLBackupDirectory().URLByDeletingLastPathComponent.path;
    NSString *path=[self.libraryDirectory stringByAppendingPathComponent:@"Library preferences.json"];
    NSData *data=[NSData dataWithContentsOfFile:path];
    id prefs=data ? [NSJSONSerialization JSONObjectWithData:data options:NSJSONReadingMutableContainers error:NULL] : nil;
    self.libraryPreferences=[prefs isKindOfClass:NSMutableDictionary.class] ? prefs : [NSMutableDictionary dictionary];
    self.browser.density=MAX(0,MIN(2,[self.libraryPreferences[@"density"] integerValue]));
    self.browser.infoColumn=MAX(0,MIN(4,[self.libraryPreferences[@"info"] integerValue]));
    self.browser.infoMask=([self.libraryPreferences[@"columns"] unsignedIntegerValue]&31) ?: (1u<<self.browser.infoColumn);
    [self.libraryPreferences removeObjectsForKeys:@[@"searches",@"recent",@"noRecent"]];
    self.libraryBackupTimer=[NSTimer scheduledTimerWithTimeInterval:900 target:self selector:@selector(checkLibraryBackup:) userInfo:nil repeats:YES];
    [self performSelector:@selector(checkLibraryBackup:) withObject:nil afterDelay:4];
}
- (void)saveLibraryPreferences {
    if (!self.libraryPreferences) return;
    NSData *data=[NSJSONSerialization dataWithJSONObject:self.libraryPreferences options:0 error:NULL];
    if (![data writeToFile:[self.libraryDirectory stringByAppendingPathComponent:@"Library preferences.json"]
                  options:NSDataWritingAtomic error:NULL]) {
        self.libraryPreferencesError=@"Library preferences could not be saved. Check available disk space.";
        if (![self.saveLabel.toolTip containsString:self.libraryPreferencesError]) {
            self.saveLabel.toolTip=[(self.saveLabel.toolTip ?: @"") stringByAppendingFormat:@"\n%@",self.libraryPreferencesError];
            self.saveIcon.toolTip=self.saveLabel.toolTip;
        }
    } else if (self.libraryPreferencesError) {
        self.saveLabel.toolTip=[self.saveLabel.toolTip stringByReplacingOccurrencesOfString:[@"\n" stringByAppendingString:self.libraryPreferencesError] withString:@""];
        self.saveIcon.toolTip=self.saveLabel.toolTip; self.libraryPreferencesError=nil;
    }
}
- (NSString *)librarySaveHint:(BLStatus)status detail:(NSString *)detail {
    NSMutableArray *lines=[NSMutableArray array];
    if (detail.length) [lines addObject:detail];
    NSMutableArray *pending=[NSMutableArray array];
    if (self.pendingLibraryWrites & BLPendingTitle) [pending addObject:@"title"];
    if (self.pendingLibraryWrites & BLPendingBody) [pending addObject:self.isTeX ? @"source" : @"text"];
    if (self.pendingRichText || (self.pendingLibraryWrites & BLPendingArchive))
        [pending addObject:self.isTeX ? @"project files" : self.isBook ? @"binder and research" : @"formatting and attachments"];
    if (pending.count && status!=BLSaved) {
        NSString *fields=[NSListFormatter localizedStringByJoiningStrings:pending];
        [lines addObject:status==BLSaveFailed ? [NSString stringWithFormat:@"Unsaved changes include %@. Press ⌘S to retry.",fields]
            : [NSString stringWithFormat:@"Queued for autosave — %@.",fields]];
    } else if (status==BLSaveFailed) [lines addObject:@"The library change was not committed."];
    if (self.librarySavePath.length) {
        [lines addObject:self.libraryVerifiedStamp.length ? [@"Last verified library save — " stringByAppendingString:self.libraryVerifiedStamp] : @"No verified library save yet."];
        [lines addObject:self.librarySavePath];
    }
    if (self.libraryPreferencesError) [lines addObject:self.libraryPreferencesError];
    return [lines componentsJoinedByString:@"\n"];
}
- (void)libraryDidOpen {
    if (!self.libraryPreferences || !self.editingID) return;
    NSString *key=[@"opened-" stringByAppendingString:@(self.editingID).stringValue];
    self.libraryPreferences[key]=@((uint64_t)NSDate.date.timeIntervalSince1970);
    [self saveLibraryPreferences];
}
- (void)libraryDidSave {
    if (!self.libraryPreferences || !self.editingID) return;
    NSString *key=[@"comments-" stringByAppendingString:@(self.editingID).stringValue];
    NSNumber *count=@(self.discussionPanel.openCount);
    if (![self.libraryPreferences[key] isEqual:count]) {
        self.libraryPreferences[key]=count;
        [self saveLibraryPreferences];
    }
}
- (NSDictionary *)libraryView {
    return @{@"query":self.browser.currentSearch,@"section":@(self.section),@"date":self.dateFilter ?: @"",
             @"folder":self.browser.folderPath ?: @"",@"special":self.browser.special ?: @""};
}
- (void)applyLibraryView:(NSDictionary *)view {
    self.browser.special=view[@"special"] ?: @"";
    self.browser.folderPath=view[@"folder"] ?: @"";
    [self send:BLSetSection entry:[view[@"section"] unsignedIntegerValue] value:nil];
    [self send:BLClearFilters entry:0 value:nil];
    if ([view[@"date"] length]) [self send:BLFilterDate entry:0 value:view[@"date"]];
    [self.browser submitSearch:view[@"query"] ?: @""];
    // A committed search has already reloaded the rows and explained any
    // exclusions. Only an empty query can leave a folder without a reload.
    if (!self.browser.currentSearch.length) [self finishList:self.editingID hasEntries:self.hasEntries];
    [self selectFirstFolderResultIfNeeded];
}
- (void)selectFirstFolderResultIfNeeded {
    if (self.inEntry || (!self.browser.folderPath.length && !self.browser.special.length) || self.browser.table.selectedRow>=0 || !self.browser.rows.count) return;
    uint64_t first=self.browser.rows.firstObject.entryID;
    if ([self send:BLSelect entry:first value:nil]) {
        [self.browser restoreSelection:@[@(first)] origin:self.browser.table.visibleRect.origin];
    }
}
- (NSArray *)libraryVisibleRows {
    NSString *path=self.browser.folderPath;
    NSDictionary *prefs=self.libraryPreferences[@"folders"][path ?: @""];
    self.browser.folderNote=prefs[@"note"];
    NSMutableDictionary *ranks=[NSMutableDictionary dictionary];
    for (NSNumber *key in prefs[@"order"]) ranks[key]=@(ranks.count);
    self.browser.folderRanks=ranks;
    NSString *special=self.browser.special.lowercaseString;
    if (!path.length && !special.length) return self.rows.copy;
    NSString *prefix=[path stringByAppendingString:@"/"];
    return [self.rows filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(BLListEntry *row,NSDictionary *bindings) {
        (void)bindings;
        if (special.length && ![row.organization[special] boolValue]) return NO;
        if (!path.length || [row.folder isEqual:path] || [row.folder hasPrefix:prefix]) return YES;
        for (NSString *alias in row.organization[@"aliases"]) if ([alias isEqual:path] || [alias hasPrefix:prefix]) return YES;
        return NO;
    }]];
}
- (void)updateLibraryChips {
    NSMutableArray *chips=[NSMutableArray array];
    if (self.section>=BLDocumentsSection)
        [chips addObject:@[@1,@[@"Documents",@"LaTeX",@"Manuscripts"][self.section-BLDocumentsSection]]];
    if (self.dateFilter.length) [chips addObject:@[@2,self.dateFilter]];
    if (self.browser.folderPath.length && (self.browser.currentSearch.length || self.dateFilter.length || self.section!=BLJournalSection || self.browser.special.length))
        [chips addObject:@[@4,self.browser.folderPath.lastPathComponent]];
    if (self.browser.special.length) [chips addObject:@[@5,self.browser.special]];
    if (chips.count || self.browser.currentSearch.length) [chips addObject:@[@0,@"Clear all"]];
    [self.browser replaceChips:chips];
    // Filters and folder changes can refresh the list independently of a
    // search. Wait until the Rust list callback has returned before querying.
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshEmptyHint) object:nil];
    if (self.browser.currentSearch.length && !self.browser.rows.count)
        [self performSelector:@selector(refreshEmptyHint) withObject:nil afterDelay:0];
}
- (void)refreshEmptyHint {
    if (!self.inEntry && self.browser.currentSearch.length && !self.browser.rows.count)
        [self librarySuggestions:self.browser.currentSearch];
}
- (void)clearLibraryFilter:(NSButton *)sender {
    NSMutableDictionary *view=[self.libraryView mutableCopy];
    switch (sender.tag) {
        case 1:view[@"section"]=@0;break;
        case 2:view[@"date"]=@"";break;
        case 4:view[@"folder"]=@"";break;
        case 5:view[@"special"]=@"";break;
        default:[view removeAllObjects];break;
    }
    [self applyLibraryView:view];
}
- (void)startEmptySection:(id)sender {
    if (self.dateFilter.length || self.browser.special.length || self.browser.currentSearch.length
        || self.section==BLFavoritesSection || self.section==BLTrashSection) [self applyLibraryView:@{}];
    else if (self.section==BLLatexSection) [self newTeX:sender];
    else if (self.section==BLManuscriptsSection) [self newManuscript:sender];
    else [self createEntry:sender];
}
- (void)showExcludedMatches:(NSUInteger)mask {
    NSMutableDictionary *view=self.libraryView.mutableCopy;
    if (mask&1) view[@"section"]=@0;
    if (mask&2) view[@"date"]=@"";
    if (mask&8) { view[@"folder"]=@"";view[@"special"]=@""; }
    [self applyLibraryView:view];
}
- (void)librarySuggestions:(NSString *)text {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshEmptyHint) object:nil];
    if (self.browser.rows.count || !text.length) return;
    NSMutableDictionary *request=self.libraryView.mutableCopy;
    request[@"action"]=@"suggest"; request[@"query"]=text;
    NSDictionary *response=[self libraryQuery:request];
    NSUInteger mask=[response[@"remove"] unsignedIntegerValue];
    self.browser.removeFilters=mask;
    NSString *hint=nil;
    if (mask) {
        NSMutableArray *filters=[NSMutableArray array];
        if (mask&1) [filters addObject:@[@"",@"Favorites",@"Trash",@"Documents",@"LaTeX",@"Manuscripts"][self.section]];
        if (mask&2) [filters addObject:[@"date " stringByAppendingString:self.dateFilter]];
        if (mask&8) [filters addObject:self.browser.special.length ? self.browser.special : [@"folder “" stringByAppendingFormat:@"%@”",self.browser.folderPath]];
        NSUInteger count=[response[@"count"] unsignedIntegerValue];
        hint=[NSString stringWithFormat:@"Clear the filters for %@ to see %lu %@.",[NSListFormatter localizedStringByJoiningStrings:filters],count,count==1 ? @"match" : @"matches"];
    }
    NSArray *nearby=response[@"nearby"];
    if (!hint && nearby.count) hint=[@"Similar words in this view — " stringByAppendingString:[nearby componentsJoinedByString:@", "]];
    [self.browser showEmptyHint:hint suggestion:nearby.firstObject];
}
- (void)jumpToLibraryMatch:(uint64_t)entry {
    NSString *term=self.browser.currentSearch;
    if (!term.length || self.trashed) return;
    for (BLListEntry *row in self.browser.rows) if (row.entryID==entry && row.targetPath.length) {
        if (self.isTeX) [self.tex openDiscussionPath:row.targetPath];
        if (self.isBook) [self.book openDiscussionSection:row.targetPath];
        break;
    }
    NSTextView *text=self.discussionSource;
    if (!text) return;
    term=[term stringByReplacingOccurrencesOfString:@"\"" withString:@""];
    NSRange match=[text.string localizedStandardRangeOfString:term];
    if (match.location==NSNotFound) for (NSString *word in [term componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceCharacterSet]) {
        if (!word.length) continue;
        match=[text.string localizedStandardRangeOfString:word];
        if (match.location!=NSNotFound) break;
    }
    if (match.location!=NSNotFound) {
        [self.window makeFirstResponder:text];[text setSelectedRange:match];[text scrollRangeToVisible:match];[text showFindIndicatorForRange:match];
    }
}
- (NSArray *)librarySelection {
    NSArray *keys=self.browser.selectedIDs;
    if (!self.inEntry) return keys ?: @[];
    return self.editingID ? @[@(self.editingID)] : @[];
}
- (BOOL)trashSelection:(uint64_t)entry {
    NSArray *keys=[self librarySelection];
    if (!keys.count || !entry) return NO;
    if (![keys containsObject:@(entry)]) keys=@[@(entry)];
    if (!self.inEntry && self.browser.folderPath.length && [self removeAliasSelection:keys]) return YES;
    NSPoint origin=self.browser.table.visibleRect.origin;
    NSMutableDictionary *view=[self.libraryView mutableCopy];view[@"ids"]=keys;
    if (![self libraryEdit:@{@"action":@"trash",@"ids":keys}]) return NO;
    self.trashedSelection=view;self.trashOrigin=origin;
    if (self.inEntry) [self setWritingScreen:NO];
    [self.browser presentUndo:keys.count];
    return YES;
}
- (void)undoTrash:(id)sender {
    (void)sender;
    if (self.trashedSelection && self.libraryUndo.canUndo) { [self.libraryUndo undo];return; }
    NSArray *keys=self.trashedSelection[@"ids"];
    if (!keys.count || ![self libraryEdit:@{@"action":@"restore",@"ids":keys}]) return;
    [self applyLibraryView:self.trashedSelection];
    [self send:BLSelect entry:[keys.firstObject unsignedLongLongValue] value:nil];
    [self.browser restoreSelection:keys origin:self.trashOrigin];
    [self.browser clearUndo];self.trashedSelection=nil;
}
- (void)wireHistory:(uint64_t)entry {
    __weak BLController *owner=self;
    self.history.latexHistory=self.isTeX;
    self.history.manuscriptHistory=self.isBook;
    if (self.isBook && self.inEntry && self.archiveReadable && !self.book.readOnly)
        self.history.restoreSource=^(NSString *archive,NSWindow *panel,dispatch_block_t done) {
            if (owner.editingID==entry && owner.inEntry && owner.isBook)
                [owner.book chooseSceneFromHistory:archive panel:panel done:done];
        };
    if (self.isTeX && self.inEntry && self.tex.projectReadable && !self.tex.readOnly)
        self.history.restoreSource=^(NSString *archive,NSWindow *panel,dispatch_block_t done) {
            if (owner.editingID==entry && owner.inEntry && owner.isTeX)
                [owner.tex chooseSourceFromHistory:archive panel:panel done:done];
        };
    self.history.nameSnapshot=^BOOL(uint64_t index,NSString *name) {
        return owner.editingID==entry && [owner libraryEdit:@{@"action":@"milestone",@"ids":@[@(entry)],@"index":@(index),@"value":name}];
    };
    self.history.makeCopy=^(uint64_t index) {
        if (owner.editingID==entry) [owner libraryEdit:@{@"action":@"copyVersion",@"ids":@[@(entry)],@"index":@(index)}];
    };
    self.history.search=^NSArray *(NSString *text) {
        return [owner libraryQuery:@{@"action":@"versionSearch",@"id":@(entry),@"query":text}][@"matches"];
    };
    if (self.inEntry && self.archiveReadable && self.discussionSource.editable) self.history.insertSelection=^(NSAttributedString *text) {
        NSTextView *target=owner.discussionSource;
        if (owner.editingID!=entry || !target.editable) return;
        [owner.window makeFirstResponder:target];
        [target insertText:owner.isTeX ? (id)text.string : text replacementRange:target.selectedRange];
    };
}
- (void)libraryOpenFile:(uint64_t)entry {
    if (![self leaveEntry]) return;
    [self applyLibraryView:@{}];
    [self openEntry:entry];
}
- (void)presentLibraryPicker:(BOOL)quick {
    if (self.window.attachedSheet) return;
    NSMutableArray *items=[NSMutableArray array];
    if (quick) {
        for (NSDictionary *file in [self libraryQuery:@{@"action":@"catalog"}][@"files"]) {
            NSMutableDictionary *item=file.mutableCopy;
            item[@"active"]=@(self.inEntry && [file[@"id"] unsignedLongLongValue]==self.editingID);
            item[@"opened"]=self.libraryPreferences[[@"opened-" stringByAppendingString:[file[@"id"] stringValue]]] ?: @0;
            [items addObject:item];
        }
    } else for (BLListEntry *row in self.browser.rows) {
        [items addObject:@{@"id":@(row.entryID),@"title":row.title,@"folder":row.folder ?: @"",
            @"kind":@[@"Document",@"Latex",@"Manuscript"][row.kind]}];
    }
    if (!items.count) { NSBeep();return; }
    BLFilePicker *picker=[BLFilePicker new];
    __weak BLController *owner=self;
    picker.fetch=^NSDictionary *(NSNumber *key) { return [owner libraryQuery:@{@"action":@"record",@"id":key}]; };
    picker.openFile=^(NSNumber *key) {
        if (quick) [owner libraryOpenFile:key.unsignedLongLongValue];
        else [owner openEntry:key.unsignedLongLongValue];
    };
    picker.openReference=^(NSNumber *key) { [owner referenceLibraryFile:key]; };
    [picker present:items selected:self.editingID quick:quick window:self.window];
}
- (void)showLibraryPreview:(id)sender { (void)sender;[self presentLibraryPicker:NO]; }
- (void)showQuickSwitcher:(id)sender { (void)sender;[self presentLibraryPicker:YES]; }
- (BOOL)libraryShortcut:(NSEvent *)event {
    NSEventModifierFlags cmd=NSEventModifierFlagCommand;
    NSEventModifierFlags flags=event.modifierFlags&(cmd|NSEventModifierFlagControl|NSEventModifierFlagShift|NSEventModifierFlagOption);
    NSString *key=event.charactersIgnoringModifiers.lowercaseString;
    if (self.window.attachedSheet) return NO;
    if (event.keyCode==49 && flags==(cmd|NSEventModifierFlagControl|NSEventModifierFlagShift)) { [self writingDesk:@"capture"];return YES; }
    if ([key isEqual:@"j"] && (flags==(cmd|NSEventModifierFlagControl) || (flags==cmd && !self.inEntry))) {
        [self showQuickSwitcher:nil];return YES;
    }
    if (self.inEntry || [self.window.firstResponder isKindOfClass:NSTextView.class]) return NO;
    if (flags==cmd && [key isEqual:@"z"] && self.libraryUndo.canUndo) { [self.libraryUndo undo];return YES; }
    if (((flags==(cmd|NSEventModifierFlagShift) && [key isEqual:@"z"]) || (flags==cmd && [key isEqual:@"y"])) && self.libraryUndo.canRedo) {
        [self.libraryUndo redo];return YES;
    }
    if (flags==(cmd|NSEventModifierFlagShift) && [key isEqual:@"l"]) { [self showLibraryTools:nil];return YES; }
    if (flags==cmd && event.keyCode==126 && self.browser.folderPath.length) {
        NSString *child=self.browser.folderPath;
        [self openLibraryFolder:child.stringByDeletingLastPathComponent];
        [self.browser selectFolder:child];return YES;
    }
    if (flags==cmd && event.keyCode==125 && self.browser.table.selectedRow>=0) { [self.browser openSelection];return YES; }
    NSString *folder=self.browser.selectedFolderPath;
    if (folder.length && self.window.firstResponder==self.browser.table) {
        if ((flags==(cmd|NSEventModifierFlagShift) && [key isEqual:@"r"]) || (!flags && event.keyCode==120)) {
            [self folderCommand:[[self menuForLibraryFolder:folder] itemWithTitle:@"Rename Folder…"]];return YES;
        }
        if (flags==cmd && event.keyCode==51) {
            [self folderCommand:[[self menuForLibraryFolder:folder] itemWithTitle:@"Delete Empty Folder"]];return YES;
        }
    }
    if (flags==cmd && event.keyCode==125) { [self pickLibraryFolder:nil];return YES; }
    if (flags==0 && event.keyCode==49 && self.browser.rows.count) { [self showLibraryPreview:nil];return YES; }
    return NO;
}


- (NSMenuItem *)libraryCommand:(NSString *)op title:(NSString *)title menu:(NSMenu *)menu value:(id)value {
    NSMenuItem *item=[menu addItemWithTitle:title action:@selector(libraryAction:) keyEquivalent:@""];
    item.target=self;
    item.representedObject=@{@"op":op,@"value":value ?: @""};
    return item;
}
- (void)showLibraryMenu:(NSMenu *)menu sender:(NSButton *)sender {
    if ([sender isKindOfClass:NSButton.class]) [BLGlassMenu show:menu below:sender];
    else [BLGlassMenu show:menu at:NSMakePoint(20,52) inView:self.browser];
}
- (NSArray *)libraryFolders { return self.browser.folderPaths ?: @[]; }
- (void)pickLibraryFolder:(NSButton *)sender {
    NSMenu *menu=[NSMenu new];
    [menu addItemWithTitle:@"New Folder…" action:@selector(newLibraryFolder:) keyEquivalent:@""].target=self;
    [menu addItem:NSMenuItem.separatorItem];
    [self libraryCommand:@"inboxView" title:@"Inbox" menu:menu value:nil];
    [self libraryCommand:@"archiveView" title:@"Archived" menu:menu value:nil];
    [menu addItem:NSMenuItem.separatorItem];
    [self libraryCommand:@"browse" title:@"All folders" menu:menu value:@""].state=self.browser.folderPath.length ? 0 : 1;
    for (NSString *folder in self.libraryFolders) {
        NSString *label=[folder stringByReplacingOccurrencesOfString:@"/" withString:@"  ›  "];
        [self libraryCommand:@"browse" title:label menu:menu value:folder].state=[self.browser.folderPath isEqual:folder];
    }
    if (self.librarySelection.count && !self.trashed) {
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Move to Folder" action:nil keyEquivalent:@""].submenu=[self destinationMenuForFolder:nil];
    }
    [self showLibraryMenu:menu sender:sender];
}
- (void)addLibraryItemCommands:(NSMenu *)menu {
    NSArray *keys=self.librarySelection;
    BOOL pinned=YES,anyActive=NO,anyArchived=NO;
    for (BLListEntry *row in self.rows) if ([keys containsObject:@(row.entryID)]) {
        if (!row.pin) pinned=NO;
        if ([row.organization[@"archived"] boolValue]) anyArchived=YES;else anyActive=YES;
    }
    if (!keys.count) return;
    NSMenu *organize=[NSMenu new];
    [self libraryCommand:pinned ? @"unpin" : @"pin" title:pinned ? @"Unpin" : @"Pin to top" menu:menu value:nil];
    if (pinned && keys.count==1) {
        [self libraryCommand:@"earlier" title:@"Move pin up" menu:organize value:nil];
        [self libraryCommand:@"later" title:@"Move pin down" menu:organize value:nil];
    }
    [menu addItemWithTitle:@"Move to Folder" action:nil keyEquivalent:@""].submenu=[self destinationMenuForFolder:nil];
    [self libraryCommand:@"alias" title:@"Add alias in folder…" menu:organize value:nil];
    [self libraryCommand:@"inbox" title:@"Send to inbox" menu:organize value:nil];
    if (keys.count>1 && !anyArchived) [self libraryCommand:@"batchRename" title:@"Batch rename…" menu:organize value:nil];
    if (keys.count==1) [self libraryCommand:@"fileInfo" title:@"File information…" menu:organize value:nil];
    if (anyActive) [self libraryCommand:@"archive" title:@"Archive as read-only" menu:organize value:nil];
    if (anyArchived) [self libraryCommand:@"resume" title:@"Resume editing" menu:organize value:nil];
    [self libraryCommand:@"export" title:@"Export portable archive…" menu:organize value:nil];
    NSString *title=keys.count>1 ? [NSString stringWithFormat:@"Organize %lu files",keys.count] : @"Organize";
    [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu=organize;
}
- (NSMenu *)libraryMenu { return [self libraryMenuIncludingSelection:YES]; }
- (NSMenu *)libraryMenuIncludingSelection:(BOOL)includeSelection {
    NSMenu *menu=[NSMenu new];
    [menu addItemWithTitle:@"Quick switcher…" action:@selector(showQuickSwitcher:) keyEquivalent:@""].target=self;
    if (self.librarySelection.count) [menu addItemWithTitle:@"Open reference window" action:@selector(referenceCurrentLibraryFile:) keyEquivalent:@""].target=self;
    if (!self.inEntry) {
        if (self.browser.rows.count) [menu addItemWithTitle:@"Cover gallery…" action:@selector(showCoverGallery:) keyEquivalent:@""].target=self;
        if (self.browser.rows.count) [menu addItemWithTitle:@"Preview selection" action:@selector(showLibraryPreview:) keyEquivalent:@""].target=self;
        if (self.trashedSelection) [menu addItemWithTitle:@"Undo move to Trash" action:@selector(undoTrash:) keyEquivalent:@""].target=self;
        [menu addItem:NSMenuItem.separatorItem];
        for (NSArray *spec in @[@[@"density",@"Row spacing",@[@"Regular",@"Compact",@"Spacious"],@(self.browser.density)],
                                @[@"info",@"Information columns",@[@"Modified",@"Word count",@"File size",@"Last opened",@"Open comments"],@(self.browser.infoColumn)]]) {
            NSMenu *choices=[NSMenu new];NSInteger i=0;
            for (NSString *label in spec[2]) {
                NSMenuItem *option=[self libraryCommand:spec[0] title:label menu:choices value:@(i)];
                if ([spec[0] isEqual:@"info"]) {
                    option.state=(self.browser.infoMask & (1u<<i))!=0;
                    option.enabled=self.browser.infoMask!=(1u<<i);
                } else option.state=i==[spec[3] integerValue];
                i++;
            }
            [menu addItemWithTitle:spec[1] action:nil keyEquivalent:@""].submenu=choices;
        }
        if (includeSelection && self.librarySelection.count && !self.trashed) [self addLibraryItemCommands:menu];
    }
    [menu addItem:NSMenuItem.separatorItem];
    [self addOrganizerTools:menu];
    [menu addItem:NSMenuItem.separatorItem];
    [self libraryCommand:@"backup" title:@"Back up library…" menu:menu value:nil];
    [self libraryCommand:@"restore" title:@"Check or recover archive…" menu:menu value:nil];
    [self libraryCommand:@"schedule" title:@"Scheduled backups…" menu:menu value:nil];
    [menu addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","].target=self;
    [self libraryCommand:@"recovery" title:@"Recovery center…" menu:menu value:nil];
    [menu addItem:NSMenuItem.separatorItem];
    BOOL gated=self.libraryRequiresLogin;
    [menu addItemWithTitle:gated ? @"Turn off Mac login…" : @"Require Mac login at launch…" action:@selector(configureLibraryLogin:) keyEquivalent:@""].target=self;
    if (gated) [menu addItemWithTitle:@"Lock and quit" action:@selector(terminate:) keyEquivalent:@""].target=NSApp;
    return menu;
}
- (void)showLibraryTools:(NSButton *)sender { [self showLibraryMenu:self.libraryMenu sender:sender]; }
- (void)libraryAction:(NSMenuItem *)item {
    NSString *op=item.representedObject[@"op"];
    id value=item.representedObject[@"value"];
    NSArray *keys=self.librarySelection;
    if ([op isEqual:@"browse"]) {
        [self applyLibraryView:@{@"folder":value}];
    } else if ([op isEqual:@"moveFiles"]) {
        [self moveLibraryItems:keys toFolder:value];
    } else if ([op isEqual:@"newAndMove"]) {
        [self promptForFolder:self.browser.folderPath moving:keys];
    } else if ([op isEqual:@"density"] || [op isEqual:@"info"]) {
        if ([op isEqual:@"density"]) {
            self.libraryPreferences[op]=value; self.browser.density=[value integerValue];
        } else {
            NSUInteger mask=self.browser.infoMask ^ (1u<<[value unsignedIntegerValue]);
            if (!mask) return;
            self.browser.infoMask=mask; self.libraryPreferences[@"columns"]=@(mask);
        }
        [self saveLibraryPreferences];[self finishList:self.editingID hasEntries:self.hasEntries];
    } else if ([@[@"pin",@"unpin",@"earlier",@"later"] containsObject:op]) {
        [self libraryEdit:@{@"action":op,@"ids":keys}];
    } else if (![self handleLibraryTool:op value:value]) [self libraryBackupAction:op];
}
- (void)importCheckedTitle:(NSString *)title body:(NSString *)body archive:(NSString *)archive kind:(BLFileKind)kind format:(NSString *)format {
    NSDictionary *record=[self libraryQuery:@{@"action":@"duplicates",@"body":body ?: @"",@"archive":archive ?: @"",
                                                 @"kind":@[@"Document",@"Latex",@"Manuscript"][kind]}];
    void (^makeCopy)(void)=^{
        self.libraryImportFormat=format.length ? format : @"File";
        [self importTitle:title body:body archive:archive kind:kind];
        self.libraryImportFormat=nil;
    };
    if (!record[@"id"]) { makeCopy();return; }
    BLChoice(self.window,@"This file is already here",
             [NSString stringWithFormat:[record[@"exact"] boolValue] ? @"“%@” has the same content. You can keep editing it or import a separate copy." : @"“%@” has matching text. Formatting and attachments may differ. Import a copy to keep both.",record[@"title"]],
             @"Open existing",@"Import copy",^(BOOL existing) {
        if (existing) [self libraryOpenFile:[record[@"id"] unsignedLongLongValue]];
        else makeCopy();
    });
}
#import "libraryorganize.inc"
#import "librarybackup.inc"
#import "libraryresearch.inc"
#import "libraryprivacy.inc"
#import "librarymaintenance.inc"
#import "librarywriting.inc"


- (void)referenceCurrentLibraryFile:(id)sender {
    (void)sender;
    if (self.editingID) [self referenceLibraryFile:@(self.editingID)];
}
- (void)referenceLibraryFile:(NSNumber *)key {
    if (!key || ![self captureLibraryChanges]) return;
    NSDictionary *record=[self libraryQuery:@{@"action":@"record",@"id":key}];
    if (!record) return;
    NSRect area=self.window.screen.visibleFrame;
    NSRect r=NSMakeRect(0,0,MIN(690,MAX(340,area.size.width-48)),MIN(750,MAX(350,area.size.height-78)));
    NSWindow *reference=[[NSWindow alloc]initWithContentRect:r styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|
        NSWindowStyleMaskMiniaturizable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    reference.contentMinSize=NSMakeSize(300,210);reference.releasedWhenClosed=NO;
    reference.appearance=self.window.appearance;
    reference.collectionBehavior=NSWindowCollectionBehaviorFullScreenAuxiliary;
    NSString *path=[record[@"folder"] length] ? [record[@"folder"] stringByAppendingPathComponent:record[@"title"]] : record[@"title"];
    reference.title=[NSString stringWithFormat:@"All files / %@   ·   #%@   ·   Read-only copy",path,key];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:r];
    scroll.autohidesScrollers=YES;scroll.hasVerticalScroller=YES;scroll.allowsMagnification=YES;
    scroll.minMagnification=.65;scroll.maxMagnification=4;
    BLWritingView *text=[[BLWritingView alloc]initWithFrame:r];
    text.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    text.richText=YES;text.verticallyResizable=YES;text.horizontallyResizable=NO;
    text.autoresizingMask=NSViewWidthSizable;text.textContainer.widthTracksTextView=YES;
    text.textContainerInset=NSMakeSize(30,28);
    text.usesFindBar=YES;text.usesFindPanel=YES;
    NSString *archive=[record[@"kind"] isEqual:@"Document"] ? record[@"archive"] : @"";
    if (![text loadBody:record[@"body"] archive:archive]) text.string=record[@"body"];
    if ([record[@"kind"] isEqual:@"Latex"]) text.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    text.editable=NO;text.selectable=YES;
    scroll.documentView=text;reference.contentView=scroll;
    if (!self.referenceWindows) self.referenceWindows=[NSMutableSet set];
    [self.referenceWindows addObject:reference];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(referenceWindowClosed:) name:NSWindowWillCloseNotification object:reference];
    [reference center];[reference makeKeyAndOrderFront:nil];[reference makeFirstResponder:text];
    [text scrollPoint:NSZeroPoint];
}
- (void)referenceWindowClosed:(NSNotification *)notification {
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:notification.object];
    [self.referenceWindows removeObject:notification.object];
}
// This is a launch gate. It does not claim to encrypt the journal or exports.
// The main window, app command targets, previews and queued Finder imports are
// created only after authentication. Lock and Quit uses the normal save path.
- (NSURL *)libraryLoginMarker {
    return [BLBackupDirectory().URLByDeletingLastPathComponent URLByAppendingPathComponent:@"Require Mac login"];
}
- (BOOL)libraryRequiresLogin {
    return [NSFileManager.defaultManager fileExistsAtPath:self.libraryLoginMarker.path];
}
- (void)requestLibraryLogin:(NSString *)reason completion:(void (^)(BOOL,NSError *))completion {
    if (self.libraryLoginContext) return;
    LAContext *context=[LAContext new];NSError *error=nil;
    if (![context canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication error:&error]) { completion(NO,error);return; }
    self.libraryLoginContext=context;
    [context evaluatePolicy:LAPolicyDeviceOwnerAuthentication localizedReason:reason reply:^(BOOL success,NSError *problem){
        dispatch_async(dispatch_get_main_queue(),^{
            self.libraryLoginContext=nil;
            completion(success,problem);
        });
    }];
}
- (void)configureLibraryLogin:(id)sender {
    (void)sender;
    BOOL enabled=self.libraryRequiresLogin;
    NSString *title=enabled ? @"Turn off Mac login?" : @"Require Mac login at launch?";
    NSString *message=@"This checks your identity only when breathless starts. Files and backups are unencrypted and still accessible in Finder. Use Lock and Quit before leaving your Mac. If you lose access, recover your Mac login in macOS.";
    BLChoice(self.window,title,message,enabled ? @"Turn off…" : @"Turn on…",@"Cancel",^(BOOL apply){
        if (!apply) return;
        [self requestLibraryLogin:@"change your breathless login preference" completion:^(BOOL ok,NSError *error) {
            if (!ok) {
                if (error.code!=LAErrorUserCancel && error.code!=LAErrorAppCancel) [self showError:error.localizedDescription ?: @"Mac login is unavailable."];
                return;
            }
            NSError *writeError=nil;
            BOOL written=enabled ? [NSFileManager.defaultManager removeItemAtURL:self.libraryLoginMarker error:&writeError] :
                [NSData.data writeToURL:self.libraryLoginMarker options:NSDataWritingWithoutOverwriting error:&writeError];
            if (!written) [self showError:writeError.localizedDescription];
            else BLMessage(self.window,enabled ? @"Mac login turned off" : @"Mac login enabled",
                           enabled ? @"breathless opens directly on the next launch." : @"Use File → Library → Lock and Quit. Reopening breathless will require Mac authentication.");
        }];
    });
}


- (void)rememberLibraryCover {
    if (!self.isTeX || !self.editingID || BLConserveEnergy()) return;
    NSImage *image=self.tex.libraryThumbnail;
    if (!image) return;
    if (!self.libraryPDFCovers) {self.libraryPDFCovers=[NSCache new];self.libraryPDFCovers.countLimit=48;}
    if (!self.libraryCacheLimit) return;
    if (!self.libraryThumbnailSizes) self.libraryThumbnailSizes=[NSMutableDictionary dictionary];
    NSImageRep *rep=image.representations.firstObject;
    NSUInteger cost=MAX(1,rep.pixelsWide)*MAX(1,rep.pixelsHigh)*4;
    self.libraryPDFCovers.totalCostLimit=self.libraryCacheLimit;
    self.libraryThumbnailSizes[@(self.editingID)]=@(cost);
    [self.libraryPDFCovers setObject:image forKey:@(self.editingID) cost:cost];
}
- (NSImage *)documentCover:(NSDictionary *)record {
    if (![record[@"kind"] isEqual:@"Document"] || BLConserveEnergy()) return nil;
    @autoreleasepool {
        BLWritingView *doc=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,612,792)];
        if (![doc loadBody:record[@"body"] ?: @"" archive:record[@"archive"] ?: @""]) return nil;
        if (doc.usesSectionLayout) {
            NSData *bytes=doc.sectionPDF;
            PDFDocument *pdf=bytes ? [[PDFDocument alloc] initWithData:bytes] : nil;
            if (pdf.pageCount) return [[pdf pageAtIndex:0] thumbnailOfSize:NSMakeSize(300,390) forBox:kPDFDisplayBoxMediaBox];
            return nil;
        }
        NSPrintInfo *info=[NSPrintInfo.sharedPrintInfo copy];
        NSView *print=[doc printViewWithInfo:info];
        NSRect rect=[print rectForPage:1];
        if (NSIsEmptyRect(rect)) return nil;
        CGFloat scale=MIN(300/info.paperSize.width,390/info.paperSize.height);
        NSInteger w=MAX(1,ceil(info.paperSize.width*scale)), h=MAX(1,ceil(info.paperSize.height*scale));
        NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        if (!rep) return nil;
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
        [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(0,0,w,h));
        NSAffineTransform *matrix=[NSAffineTransform transform];
        [matrix translateXBy:0 yBy:h]; [matrix scaleXBy:scale yBy:-scale];
        [matrix translateXBy:info.leftMargin yBy:info.topMargin]; [matrix concat];
        NSRectClip(rect); [print drawRect:rect];
        [NSGraphicsContext restoreGraphicsState];
        NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(w,h)];
        [image addRepresentation:rep];
        return image;
    }
}
- (void)showCoverGallery:(id)sender {
    (void)sender;
    if (!self.browser.rows.count || self.window.attachedSheet) return;
    NSMutableArray *items=[NSMutableArray array];
    for (BLListEntry *file in self.browser.rows) [items addObject:@{@"id":@(file.entryID),@"title":file.title,
        @"symbol":@[@"doc.richtext",@"doc.text",@"book.closed"][file.kind]}];
    BLCoverGallery *gallery=[BLCoverGallery new];
    __weak BLController *owner=self;
    gallery.fetch=^NSDictionary *(NSNumber *key) {
        NSImage *image=[owner.libraryPDFCovers objectForKey:key];
        if (image) return @{@"pdf":image};
        if (BLConserveEnergy()) return nil;
        NSDictionary *record=[owner libraryQuery:@{@"action":@"record",@"id":key}];
        NSImage *page=[owner documentCover:record];
        return page ? @{@"pdf":page} : record;
    };
    gallery.openFile=^(NSNumber *key) { [owner openEntry:key.unsignedLongLongValue]; };
    [gallery present:items selected:self.editingID window:self.window];
}

