// The browser owns a separate undo stack. Never put editor content (or
// buffers containing images) on this stack. Rust supplies sparse inverses
// only after a successful atomic write, including all affected pin ranks.
@synthesize libraryUndo = _libraryUndo;
- (NSUndoManager *)libraryUndo {
    if (!_libraryUndo) {
        _libraryUndo=[NSUndoManager new];
        _libraryUndo.groupsByEvent=NO;
        _libraryUndo.levelsOfUndo=100;
    }
    return _libraryUndo;
}
- (void)registerLibraryUndo:(NSString *)name run:(void (^)(BLController *))handler {
    [self registerLibraryUndo:name manager:self.libraryUndo run:handler];
}
- (void)registerLibraryUndo:(NSString *)name manager:(NSUndoManager *)manager run:(void (^)(BLController *))handler {
    BOOL group=!manager.isUndoing && !manager.isRedoing && !manager.groupingLevel;
    if (group) [manager beginUndoGrouping];
    [manager registerUndoWithTarget:self handler:handler];
    [manager setActionName:name];
    if (group) [manager endUndoGrouping];
    self.trashedSelection=nil;
    [self.browser clearUndo];
}
- (BOOL)editLibraryEntry:(uint64_t)entry action:(BLAction)action value:(NSString *)value {
    NSString *op=@{@(BLRename):@"rename",@(BLToggleFavorite):@"favorite",@(BLSetDate):@"date",@(BLRestore):@"restore"}[@(action)];
    return op && [self libraryEdit:@{@"action":op,@"ids":@[@(entry)],@"value":value ?: @""}];
}
- (void)registerCreatedLibraryEntry:(uint64_t)entry action:(BLAction)action {
    if (!entry) return;
    NSString *name=action==BLDuplicate ? @"Duplicate File" : action==BLImportDocument ? @"Import File" : @"Create File";
    [self registerLibraryUndo:name run:^(BLController *target) {
        // Do not purge a new file on undo. It may already contain work.
        [target libraryEdit:@{@"action":@"trash",@"ids":@[@(entry)],@"undoCreation":@YES,@"undoName":name}];
    }];
}
- (void)remapLibraryFolder:(NSString *)old to:(NSString *)path {
    NSString *prefix=[old stringByAppendingString:@"/"];
    NSMutableDictionary *folders=[self.libraryPreferences[@"folders"] mutableCopy];
    for (NSString *key in folders.allKeys) if ([key isEqual:old] || [key hasPrefix:prefix]) {
        folders[[path stringByAppendingString:[key substringFromIndex:old.length]]]=folders[key];
        [folders removeObjectForKey:key];
    }
    if (folders) { self.libraryPreferences[@"folders"]=folders;[self saveLibraryPreferences]; }
    NSString *current=self.browser.folderPath;
    BOOL selecting=[self.browser.selectedFolderPath isEqual:old];
    if ([current isEqual:old] || [current hasPrefix:prefix])
        self.browser.folderPath=[path stringByAppendingString:[current substringFromIndex:old.length]];
    [self finishList:self.editingID hasEntries:self.hasEntries];
    if (selecting) [self.browser selectFolder:path];
}
- (BOOL)libraryEdit:(NSDictionary *)query {
    NSData *payload=[NSJSONSerialization dataWithJSONObject:query options:0 error:NULL];
    NSString *op=query[@"action"];
    NSDictionary *view=self.libraryView;
    NSArray *keys=self.librarySelection;
    NSPoint origin=self.browser.table.visibleRect.origin;
    self.libraryResponse=nil;
    uint64_t editorID=self.inEntry ? self.editingID : 0;
    BOOL done=payload && [self send:BLLibraryEdit entry:0 value:[[NSString alloc] initWithData:payload encoding:NSUTF8StringEncoding]];
    NSData *response=[self.libraryResponse dataUsingEncoding:NSUTF8StringEncoding];
    self.libraryResponse=nil;
    if (!done) return NO;
    NSDictionary *inverse=response.length && ![op isEqual:@"initialize"] ?
        [NSJSONSerialization JSONObjectWithData:response options:NSJSONReadingFragmentsAllowed error:NULL] : nil;
    if ([inverse isKindOfClass:NSDictionary.class] && [inverse[@"action"] isEqual:@"applyLibraryChanges"]) {
        NSDictionary *names=@{@"pin":@"Pin to Top",@"unpin":@"Unpin",@"earlier":@"Move Pin Up",@"later":@"Move Pin Down",
            @"rename":@"Rename File",@"favorite":@"Change Favorite",@"date":@"Change Date",@"batchRename":@"Rename Files",
            @"folder":@"Move Files",@"createFolder":@"Create Folder",@"moveFolder":@"Move Folder",@"removeFolder":@"Delete Folder",
            @"archive":@"Archive",@"resume":@"Resume Editing",@"alias":@"Add Alias",@"unalias":@"Remove Alias",
            @"inbox":@"Move to Inbox",@"trash":@"Move to Trash",@"restore":@"Restore from Trash",@"description":@"Edit Description"};
        NSString *name=query[@"undoName"] ?: names[op] ?: @"Organize Files";
        NSMutableDictionary *request=inverse.mutableCopy;
        request[@"undoName"]=name;
        if ([op isEqual:@"moveFolder"] || query[@"remapFrom"]) {
            NSString *from=query[@"remapFrom"] ?: query[@"old"],*to=query[@"remapTo"] ?: query[@"value"];
            [self remapLibraryFolder:from to:to];request[@"remapFrom"]=to;request[@"remapTo"]=from;
        }
        // Keep notes and custom order attached to the original folder if
        // its name is reused after deletion. Restore them with the folder.
        NSString *cleared=[op isEqual:@"removeFolder"] ? query[@"old"] : query[@"clearFolderSettings"];
        NSString *restored=query[@"restoreFolderSettings"];
        if (cleared || restored) {
            NSMutableDictionary *folders=[self.libraryPreferences[@"folders"] mutableCopy] ?: [NSMutableDictionary dictionary];
            if (cleared && folders[cleared]) {
                request[@"restoreFolderSettings"]=cleared;
                request[@"settings"]=folders[cleared];
                [folders removeObjectForKey:cleared];
            } else if (restored && query[@"settings"]) {
                request[@"clearFolderSettings"]=restored;
                folders[restored]=query[@"settings"];
            }
            self.libraryPreferences[@"folders"]=folders;
            [self saveLibraryPreferences];
        }
        if (!self.inEntry && !self.window.attachedSheet) [self.window makeFirstResponder:self.browser.table];
        // Commands from the editor’s file menu belong beside text edits.
        // Trash and other operations that leave the editor stay in Finder.
        BOOL editing=editorID && editorID==self.editingID && self.inEntry && self.discussionSource.editable &&
            ([query[@"ids"] containsObject:@(editorID)] || [query[@"editorUndo"] isEqual:@(editorID)]) && ![op isEqual:@"trash"];
        if (editing) request[@"editorUndo"]=@(editorID);
        if (editing) [self.discussionSource breakUndoCoalescing];
        NSUndoManager *stack=editing ? self.discussionSource.undoManager : self.libraryUndo;
        [self registerLibraryUndo:name manager:stack run:^(BLController *target) {
            if (![target libraryEdit:request]) {
                [target showError:@"This change could not be applied. The affected files or folders may have changed since the original action."];
                return;
            }
            if (!target.inEntry) {
                if (![view isEqual:target.libraryView]) [target applyLibraryView:view];
                if (keys.count) {
                    [target send:BLSelect entry:[keys.firstObject unsignedLongLongValue] value:nil];
                    [target.browser restoreSelection:keys origin:origin];
                }
            }
        }];
    }
    if ([@[@"folder",@"archive",@"resume",@"alias",@"unalias",@"recover",@"restore",@"trash",@"batchRename"] containsObject:op])
        [self logLibraryEvent:op files:query[@"ids"] ?: @[]];
    return YES;
}

- (void)newLibraryFolder:(id)sender {
    (void)sender;
    [self promptForFolder:self.browser.folderPath moving:nil];
}
- (void)promptForFolder:(NSString *)parent moving:(NSArray *)keys {
    NSString *detail=parent.length ? [NSString stringWithFormat:@"Create inside “%@”.",parent] : @"Create a folder in All files.";
    NSString *initial=@"Untitled Folder";
    NSString *prefix=parent.length ? [parent stringByAppendingString:@"/"] : @"";
    NSSet *folders=[NSSet setWithArray:self.libraryFolders];
    for (NSUInteger n=2;[folders containsObject:[prefix stringByAppendingString:initial]];n++)
        initial=[NSString stringWithFormat:@"Untitled Folder %lu",n];
    BLTextPromptWithAction(self.window,@"New Folder",detail,initial,keys.count ? @"Create and Move" : @"Create",^(NSString *name){
        NSString *path=[self libraryFolderNamed:name under:parent];
        if (!path) return;
        NSMutableDictionary *request=[@{@"action":@"createFolder",@"value":path} mutableCopy];
        if (keys.count) request[@"ids"]=keys;
        if (![self libraryEdit:request]) { [self showError:@"Couldn’t create this folder. Check the folder name and try again."];return; }
        if (!self.inEntry) {
            [self openLibraryFolder:parent];
            [self.browser selectFolder:path];
        }
    });
}
- (NSString *)libraryFolderNamed:(NSString *)name under:(NSString *)parent {
    name=[name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSString *path=parent.length ? [parent stringByAppendingFormat:@"/%@",name] : name;
    if (!name.length || [name isEqual:@"."] || [name isEqual:@".."] || [name containsString:@"/"] ||
        [name rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound ||
        [path lengthOfBytesUsingEncoding:NSUTF8StringEncoding]>2048) {
        [self showError:@"Choose a short folder name without a slash or line break."];return nil;
    }
    if ([self.libraryFolders containsObject:path]) {
        [self showError:@"A folder with this name already exists here. Choose another name."];return nil;
    }
    return path;
}
- (void)openLibraryFolder:(NSString *)path {
    BOOL changed=![self.browser.folderPath ?: @"" isEqual:path ?: @""];
    [self applyLibraryView:@{@"folder":path ?: @""}];
    if (changed) {
        [self.browser.table scrollPoint:NSZeroPoint];
        BLReveal(self.browser.table.enclosingScrollView,0,4);
    }
    [self.window makeFirstResponder:self.browser.table];
}
- (BOOL)moveLibraryItems:(NSArray *)keys toFolder:(NSString *)path {
    if (!keys.count || (path.length && ![self.libraryFolders containsObject:path])) return NO;
    BOOL done=[self libraryEdit:@{@"action":@"folder",@"value":path ?: @"",@"ids":keys}];
    if (done && !self.inEntry) [self.window makeFirstResponder:self.browser.table];
    return done;
}
- (BOOL)moveLibraryFolder:(NSString *)old toFolder:(NSString *)parent {
    NSString *new=[self libraryFolderNamed:old.lastPathComponent under:parent];
    if (!new || [new hasPrefix:[old stringByAppendingString:@"/"]]) return NO;
    return [self libraryEdit:@{@"action":@"moveFolder",@"old":old,@"value":new}];
}
- (NSMenu *)destinationMenuForFolder:(NSString *)source {
    NSMenu *menu=[NSMenu new];
    if (!source) {
        [self libraryCommand:@"newAndMove" title:@"New Folder…" menu:menu value:nil];
        [menu addItem:NSMenuItem.separatorItem];
    }
    for (NSString *path in [@[@""] arrayByAddingObjectsFromArray:self.libraryFolders]) {
        if (source && ([path isEqual:source] || [path hasPrefix:[source stringByAppendingString:@"/"]] ||
                       [path isEqual:source.stringByDeletingLastPathComponent])) continue;
        NSString *title=path.length ? [path stringByReplacingOccurrencesOfString:@"/" withString:@"  ›  "] : @"Top Level";
        NSMenuItem *item=[self libraryCommand:@"moveFiles" title:title menu:menu value:path];
        if (source) { item.action=@selector(folderCommand:);item.representedObject=@{@"path":source,@"to":path}; }
    }
    return menu;
}
- (NSMenu *)menuForLibraryFolder:(NSString *)path {
    NSMenu *menu=[NSMenu new];
    for (NSArray *pair in @[@[@"open",@"Open Folder"],@[@"new",@"New Folder…"],@[@"rename",@"Rename Folder…"],@[@"move",@"Move Folder To"],@[@"remove",@"Delete Empty Folder"]]) {
        if ([pair[0] isEqual:@"move"]) {
            NSMenu *destinations=[self destinationMenuForFolder:path];
            if (destinations.numberOfItems) [menu addItemWithTitle:pair[1] action:nil keyEquivalent:@""].submenu=destinations;
        } else {
            if ([pair[0] isEqual:@"remove"]) [menu addItem:NSMenuItem.separatorItem];
            NSMenuItem *item=[menu addItemWithTitle:pair[1] action:@selector(folderCommand:) keyEquivalent:@""];
            item.target=self; item.representedObject=@{@"path":path,@"action":pair[0]};
        }
    }
    return menu;
}
- (void)libraryFolderMenu:(NSString *)path at:(NSPoint)point inView:(NSView *)view {
    [BLGlassMenu show:[self menuForLibraryFolder:path] at:point inView:view];
}
- (void)folderCommand:(NSMenuItem *)sender {
    NSDictionary *item=sender.representedObject;
    NSString *path=item[@"path"],*action=item[@"action"];
    if ([action isEqual:@"open"]) [self openLibraryFolder:path];
    else if ([action isEqual:@"new"]) [self promptForFolder:path moving:nil];
    else if ([action isEqual:@"rename"]) {
        BLTextPromptWithAction(self.window,@"Rename Folder",@"Files and subfolders will stay together.",path.lastPathComponent,@"Rename",^(NSString *name) {
            if ([name isEqual:path.lastPathComponent]) return;
            NSString *new=[self libraryFolderNamed:name under:path.stringByDeletingLastPathComponent];
            if (new && [self libraryEdit:@{@"action":@"moveFolder",@"old":path,@"value":new,@"undoName":@"Rename Folder"}])
                [self.browser selectFolder:new];
        });
    } else if (item[@"to"]) [self moveLibraryFolder:path toFolder:item[@"to"]];
    else if ([action isEqual:@"remove"]) {
        if (![self libraryEdit:@{@"action":@"removeFolder",@"old":path}]) {
            [self showError:@"Only empty folders can be deleted. Move any files, subfolders and aliases first. Files in Trash still belong to their original folder."];
        } else if ([self.browser.folderPath isEqual:path]) [self openLibraryFolder:path.stringByDeletingLastPathComponent];
    }
}
