// Use the active file's TextKit manager, so typing and project commands
// stay in order. Hold only the affected paths, never a whole-project snapshot.
- (void)registerProjectAction:(NSString *)title inverse:(void (^)(BLTeXEditor *))inverse {
    NSUndoManager *manager=self.sourceUndo;
    if (!manager.undoRegistrationEnabled) return;
    if (!manager.isUndoing && !manager.isRedoing) {
        [self.source breakUndoCoalescing];
        if (manager.groupsByEvent && manager.groupingLevel==1) {
            [manager endUndoGrouping];
            [manager beginUndoGrouping];
        }
    }
    __weak NSMutableDictionary *session=self.fileUndo;
    [manager registerUndoWithTarget:self handler:^(BLTeXEditor *editor) {
        if (editor.fileUndo==session && !editor.readOnly && !editor.brokenProject) inverse(editor);
    }];
    [manager setActionName:title];
}
- (void)setCompilerValue:(NSString *)value main:(BOOL)main {
    if (self.readOnly || self.brokenProject || !value.length) return;
    NSString *old=main ? self.root : self.engine;
    if ([old isEqual:value] || (main ? !isMain(value) || !self.files[value] : ![BLTeXCompiler.engines containsObject:value])) return;
    [self registerProjectAction:main ? @"Change Main File" : @"Change Compiler" inverse:^(BLTeXEditor *editor) {
        if ([(main ? editor.root : editor.engine) isEqual:value]) [editor setCompilerValue:old main:main];
    }];
    if (main) { self.root=value; [self refreshTree]; }
    else { self.engine=value; [self updatePosition]; }
    [self projectChanged];
}

// An import is one transaction. Refuse to remove a changed or repurposed
// file when another source's history has moved on independently.
- (BOOL)changeProjectFiles:(BLFiles *)files adding:(BOOL)adding title:(NSString *)title
                      open:(NSString *)open restoring:(NSDictionary *)saved {
    if (!files.count || self.readOnly || self.brokenProject) return NO;
    if (adding) {
        NSMutableSet *names=[NSMutableSet set];
        for (NSString *path in self.files) if (!reservePath(names,path)) return NO;
        for (NSString *path in files) if (!reservePath(names,path)) return NO;
    } else {
        for (NSString *path in files)
            if ([self.root isEqual:path] || ![self.files[path] isEqual:files[path]]) return NO;
        if (files[self.active]) [self openPath:self.root];
    }
    NSUndoManager *history=self.sourceUndo;
    NSString *origin=self.active;
    NSMutableDictionary *prior=[NSMutableDictionary dictionary];
    if (!adding) {
        prior[@"anchors"]=[self.reviewPanel anchorsForRemovedFiles:[NSSet setWithArray:files.allKeys]];
        NSMutableDictionary *state=[NSMutableDictionary dictionary];
        for (NSString *path in files) {
            NSMutableDictionary *record=[NSMutableDictionary dictionary];
            record[@"history"]=self.fileUndo[path];
            record[@"selection"]=self.selections[path];
            record[@"offset"]=self.sourceOffsets[path];
            record[@"encoding"]=self.settingsData[@"encodings"][path];
            if ([self.settingsData[@"unchecked"] containsObject:path]) record[@"unchecked"]=@YES;
            if (record.count) state[path]=record;
        }
        prior[@"files"]=state;
        prior[@"tabs"]=self.openTabs.copy;
    }
    if (adding && saved[@"tabs"]) {
        NSArray *order=saved[@"tabs"];
        for (NSString *path in order) if (files[path] && ![self.openTabs containsObject:path]) {
            NSUInteger index=MIN(self.openTabs.count,[order indexOfObject:path]);
            [self.openTabs insertObject:path atIndex:index];
        }
    }
    [self registerProjectAction:title inverse:^(BLTeXEditor *editor) {
        if (open && adding && [editor.active isEqual:open] && editor.files[origin]) [editor openPath:origin];
        if (![editor changeProjectFiles:files adding:!adding title:title open:open restoring:prior])
            [editor showError:@"The project changed after this action. No files were replaced or removed."];
    }];
    for (NSString *path in files) {
        if (!adding) {
            [self retirePath:path replacingWith:nil];
            [self.files removeObjectForKey:path];
        } else {
            self.files[path]=files[path];
            NSDictionary *record=saved[@"files"][path];
            if (!record) continue;
            self.fileUndo[path]=record[@"history"];
            self.selections[path]=record[@"selection"];
            self.sourceOffsets[path]=record[@"offset"];
            if (record[@"encoding"]) self.settingsData[@"encodings"][path]=record[@"encoding"];
            if (record[@"unchecked"]) {
                NSMutableArray *files=self.settingsData[@"unchecked"] ?: [NSMutableArray array];
                if (![files containsObject:path]) [files addObject:path];
                self.settingsData[@"unchecked"]=files;
            }
        }
    }
    if (adding && saved[@"anchors"]) [self.reviewPanel restoreRemovedFileAnchors:saved[@"anchors"]];
    if (adding && open) {
        [self openPath:open];
        BLTeXFileHistory *child=(BLTeXFileHistory *)self.sourceUndo;
        if ([child isKindOfClass:BLTeXFileHistory.class] && child!=history) {
            child.creator=history; child.creation=title;
        }
        [self focusSource];
    } else [self refreshTree];
    [self refreshSourceTabs];
    [self projectChanged];
    return YES;
}
- (void)removeProjectFile:(NSString *)path {
    if (path && self.files[path]) [self changeProjectFiles:@{path:self.files[path]} adding:NO title:@"Delete Project File" open:nil restoring:nil];
}
- (BOOL)updatePath:(NSString *)old to:(NSString *)path duplicate:(BOOL)duplicate {
    if (self.readOnly || self.brokenProject || !path.length || (old && !self.files[old])) return NO;
    if (!old || duplicate) {
        NSString *name=[NSString stringWithFormat:@"%@ “%@”",duplicate ? @"Duplicate" : @"Create",path];
        return [self changeProjectFiles:@{path:old ? self.files[old] : NSData.data} adding:YES title:name open:path restoring:nil];
    }
    BOOL main=[self.root isEqual:old];
    NSMutableDictionary *updated=self.files.mutableCopy;
    [updated removeObjectForKey:old];
    if ((main && !isMain(path)) || !pathAvailable(updated,path) || [old isEqual:path]) return NO;
    updated[path]=self.files[old];
    [self retirePath:old replacingWith:path];
    self.files=updated;
    if (main) self.root=path;
    [self openPath:path];
    if (isSource(path)==isSource(old)) {
        [self registerProjectAction:@"Rename Project File" inverse:^(BLTeXEditor *editor) {
            if ([editor.active isEqual:path] && ![editor updatePath:path to:old duplicate:NO])
                [editor showError:@"That filename is now in use. Your current files were kept."];
        }];
    }
    [self projectChanged];
    [self focusSource];
    return YES;
}
