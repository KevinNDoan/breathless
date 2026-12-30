- (NSString *)currentSearch { return self.committed ?: @""; }
- (BLListEntry *)itemAtRow:(NSInteger)row {
    return (NSUInteger)row<self.tableRows.count ? self.tableRows[row] : nil;
}
- (NSString *)selectedFolderPath {
    BLListEntry *item=[self itemAtRow:self.table.selectedRow];
    return self.table.numberOfSelectedRows==1 && item.folderRow ? item.folder : nil;
}
- (void)selectFolder:(NSString *)path {
    NSUInteger row=[self.tableRows indexOfObjectPassingTest:^BOOL(BLListEntry *item,NSUInteger idx,BOOL *stop) {
        (void)idx; (void)stop;
        return item.folderRow && [item.folder isEqual:path];
    }];
    if (row==NSNotFound || !self.tableRows.count) return;
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    [self.table scrollRowToVisible:row];
}
- (void)itemMenuAtRow:(NSInteger)row point:(NSPoint)point inView:(NSView *)view {
    BLListEntry *item=[self itemAtRow:row];
    if (item.folderRow) [self.target libraryFolderMenu:item.folder at:point inView:view];
    else if (item) [self.target menuForEntry:item.entryID at:point inView:view];
}
- (NSArray<NSNumber *> *)selectedIDs {
    NSMutableArray *ids=[NSMutableArray array];
    [self.table.selectedRowIndexes enumerateIndexesUsingBlock:^(NSUInteger idx,BOOL *stop){
        (void)stop;
        uint64_t key=[self itemAtRow:idx].entryID;
        if (key) [ids addObject:@(key)];
    }];
    return ids;
}
- (void)submitSearch:(NSString *)text {
    self.search.stringValue=text;
    if (text.length) [self commitSearch];
    else [self cancelSearch:nil];
}
- (void)restoreSelection:(NSArray<NSNumber *> *)keys origin:(NSPoint)origin {
    NSSet *ids=[NSSet setWithArray:keys];
    NSIndexSet *rows=[self.tableRows indexesOfObjectsPassingTest:^BOOL(BLListEntry *row,NSUInteger index,BOOL *stop){
        (void)index;(void)stop;return [ids containsObject:@(row.entryID)];
    }];
    [self.table selectRowIndexes:rows byExtendingSelection:NO];
    [self.table scrollPoint:origin];
}
- (void)setFolderPaths:(NSArray<NSString *> *)paths {
    NSArray *ordered=[paths sortedArrayUsingComparator:^NSComparisonResult(NSString *a,NSString *b) {
        NSArray *left=[a componentsSeparatedByString:@"/"], *right=[b componentsSeparatedByString:@"/"];
        for (NSUInteger i=0;i<MIN(left.count,right.count);i++) {
            NSComparisonResult result=[left[i] localizedStandardCompare:right[i]];
            if (result!=NSOrderedSame) return result;
        }
        return [@(left.count) compare:@(right.count)];
    }];
    if ([_folderPaths isEqual:ordered]) return;
    for (NSButton *b in self.folderRows) [b removeFromSuperview];
    _folderPaths=ordered;
    NSMutableArray *buttons=[NSMutableArray array];
    for (NSString *path in ordered) {
        BLFolderButton *button=[BLFolderButton buttonWithTitle:path.lastPathComponent image:icon(@"folder",14) target:self action:@selector(browseFolder:)];
        button.bordered=NO;
        [button configure:self path:path];
        BLUseInterfaceType(button,13);button.toolTip=path;
        [button setAccessibilityLabel:path];
        [self.folderScroll.documentView addSubview:button];
        [buttons addObject:button];
    }
    self.folderRows=buttons;
    self.needsLayout=YES;
}
- (void)browseFolder:(BLFolderButton *)button { [self.target openLibraryFolder:button.path]; }
- (void)updateBreadcrumbs {
    NSString *current=self.showingResults ? @"" : self.folderPath ?: @"";
    if ([self.breadcrumbPath isEqual:current]) return;
    self.breadcrumbPath=current;
    for (NSButton *b in self.breadcrumbs) [b removeFromSuperview];
    self.breadcrumbs=nil;
    if (!current.length) return;
    NSArray<NSString *> *parts=[current componentsSeparatedByString:@"/"];
    NSMutableArray *buttons=[NSMutableArray array];
    NSString *path=@"";
    for (NSUInteger i=0;i<parts.count;i++) {
        BLFolderButton *button=[BLFolderButton buttonWithTitle:i ? path.lastPathComponent : @"All files"
            image:icon(i ? @"chevron.right" : @"folder",13) target:self action:@selector(browseFolder:)];
        button.bordered=NO;
        BLUseInterfaceType(button,12);
        [button configure:self path:path];
        button.toolTip=i ? path : @"All files";
        [button setAccessibilityLabel:[@"Open " stringByAppendingString:button.toolTip]];
        [self addSubview:button];
        [buttons addObject:button];
        path=[path stringByAppendingPathComponent:parts[i]];
    }
    self.breadcrumbs=buttons;
}
- (void)layoutBreadcrumbsAt:(NSPoint)origin width:(CGFloat)width {
    if (!self.breadcrumbs.count) return;
    NSUInteger slots=MIN(self.breadcrumbs.count,MAX(2,(NSUInteger)(MAX(0,width)/135)));
    NSUInteger firstVisible=self.breadcrumbs.count-slots+1;
    CGFloat x=origin.x-10, limit=MAX(90,MIN(220,width/slots));
    for (NSUInteger i=0;i<self.breadcrumbs.count;i++) {
        BLFolderButton *b=self.breadcrumbs[i];
        b.hidden=i>0 && i<firstVisible;
        if (b.hidden) continue;
        b.title=i==firstVisible && i>1 ? [@"…  " stringByAppendingString:b.path.lastPathComponent] : i ? b.path.lastPathComponent : @"All files";
        CGFloat w=MIN(limit,ceil([b.title sizeWithAttributes:@{NSFontAttributeName:b.font}].width)+48);
        b.frame=NSMakeRect(x,origin.y,w,27);
        x+=w;
    }
}
- (void)layoutFolderRows {
    NSView *list=self.folderScroll.documentView;
    list.frame=NSMakeRect(0,0,self.folderScroll.contentSize.width,MAX(self.folderScroll.contentSize.height,34*self.folderRows.count));
    NSInteger i=0;
    for (BLFolderButton *button in self.folderRows) {
        CGFloat inset=MIN(64,10*([button.path componentsSeparatedByString:@"/"].count-1));
        button.frame=NSMakeRect(inset,i++*34,MAX(0,list.frame.size.width-inset),32);
        BOOL active=[button.path isEqual:self.folderPath];
        if (button.active!=active) {
            button.active=active;button.needsDisplay=YES;
            if (active) [list scrollRectToVisible:button.frame];
        }
    }
}
- (id<NSPasteboardWriting>)tableView:(NSTableView *)tableView pasteboardWriterForRow:(NSInteger)row {
    BLListEntry *entry=[self itemAtRow:row];
    if (tableView!=self.table || self.section==BLTrashSection || !entry) return nil;
    NSPasteboardItem *item=[NSPasteboardItem new];
    if (entry.folderRow) [item setString:entry.folder forType:BLFolderDrag];
    else [item setString:@(entry.entryID).stringValue forType:BLDocumentDrag];
    return item;
}
- (NSDragOperation)tableView:(NSTableView *)table validateDrop:(id<NSDraggingInfo>)drag
    proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)operation {
    if (!self.browsingFolders) return NSDragOperationNone;
    BLListEntry *item=[self itemAtRow:row];
    if (operation==NSTableViewDropOn && item.folderRow) return libraryFolderDrop(self,drag,item.folder,NO);
    // A drop between rows moves into the open folder. The entire table is
    // highlighted because moving a file doesn't change the sort order.
    NSDragOperation allowed=libraryFolderDrop(self,drag,self.folderPath ?: @"",NO);
    if (allowed!=NSDragOperationNone) [table setDropRow:-1 dropOperation:NSTableViewDropOn];
    return allowed;
}
- (BOOL)tableView:(NSTableView *)table acceptDrop:(id<NSDraggingInfo>)drag
    row:(NSInteger)row dropOperation:(NSTableViewDropOperation)operation {
    (void)table;
    if (!self.browsingFolders) return NO;
    BLListEntry *item=[self itemAtRow:row];
    NSString *path=operation==NSTableViewDropOn && item.folderRow ? item.folder : self.folderPath ?: @"";
    return libraryFolderDrop(self,drag,path,YES)!=NSDragOperationNone;
}
- (void)replaceChips:(NSArray *)chips {
    for (NSButton *b in self.chips) [b removeFromSuperview];
    NSMutableArray *buttons=[NSMutableArray array];
    for (NSArray *pair in chips) {
        BLHoverButton *chip=[BLHoverButton new];
        chip.tag=[pair[0] integerValue]; chip.target=self.target;chip.action=@selector(clearLibraryFilter:);
        chip.title=[pair[1] stringByAppendingString:chip.tag==0 ? @"" : @"  ×"];
        BLUseInterfaceType(chip,12);chip.toolTip=chip.title;
        chip.cell.lineBreakMode=NSLineBreakByTruncatingTail;
        chip.contentTintColor=BLRGB(0x255692);chip.emphasized=YES;
        [self addSubview:chip];[buttons addObject:chip];
    }
    self.chips=buttons;self.clear.hidden=YES;self.needsLayout=YES;
}
- (void)showEmptyHint:(NSString *)detail suggestion:(NSString *)suggestion {
    if (self.rows.count || !self.showingResults) return;
    if (detail.length) { self.hint.stringValue=detail; self.hint.toolTip=detail; }
    if (self.removeFilters) {
        self.emptyAction.title=@"Show matches";
        [self.emptyAction setAccessibilityLabel:self.emptyAction.title];
    }
    if (suggestion.length && suggestion.length<=18) {
        self.suggestion=suggestion;
        self.emptyAction.title=[NSString stringWithFormat:@"Search “%@”",suggestion];
        [self.emptyAction setAccessibilityLabel:self.emptyAction.title];
    }
}
- (void)emptyAction:(id)sender {
    if (self.removeFilters) [self.target showExcludedMatches:self.removeFilters];
    else if (self.suggestion.length) [self submitSearch:self.suggestion];
    else [self.target startEmptySection:sender];
}
- (void)presentUndo:(NSUInteger)count {
    self.undoToast.title=count==1 ? @"Moved to Trash    Undo  ⌘Z" : [NSString stringWithFormat:@"%lu moved    Undo  ⌘Z",count];
    [self.undoToast setAccessibilityLabel:self.undoToast.title];
    self.undoToast.hidden=NO;self.needsLayout=YES;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(clearUndo) object:nil];
    [self performSelector:@selector(clearUndo) withObject:nil afterDelay:8];
    BLReveal(self.undoToast,0,6);
}
- (void)clearUndo {self.undoToast.hidden=YES;self.needsLayout=YES;}

