// Standard text cells expose the entire row value through AX even when a
// narrow window clips the visible preview. The text below is selectable.
@interface BLMarkerList : NSTableView
@end
@implementation BLMarkerList
- (void)keyDown:(NSEvent *)event {
    if ((event.keyCode==36 || event.keyCode==76) && self.selectedRow>=0) {
        [NSApp sendAction:self.doubleAction to:self.target from:self];
        return;
    }
    [super keyDown:event];
}
@end
@interface BLMarkerOutline : NSView <NSTableViewDataSource,NSTableViewDelegate,NSTextFieldDelegate>
@property (strong) NSArray<NSDictionary *> *items,*visibleItems;
@property (strong) NSTableView *list;
@property (strong) NSTextView *detail;
@property (strong) NSButton *go;
@property (strong) NSTextField *search;
@end
@implementation BLMarkerOutline
- (BOOL)isFlipped { return YES; }
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.visibleItems.count; }
- (id)tableView:(NSTableView *)table objectValueForTableColumn:(NSTableColumn *)column row:(NSInteger)i {
    (void)table; (void)column;
    NSDictionary *row=self.visibleItems[i];
    return [NSString stringWithFormat:@"%@. %@",row[@"heading"],[row[@"text"] stringByReplacingOccurrencesOfString:@"\n" withString:@" "]];
}
- (void)tableViewSelectionDidChange:(NSNotification *)note {
    (void)note; [self updateSelection];
}
- (void)updateSelection {
    NSInteger index=self.list.selectedRow;
    self.go.enabled=index>=0 && (NSUInteger)index<self.visibleItems.count;
    NSDictionary *row=self.go.enabled ? self.visibleItems[index] : nil;
    self.detail.string=row ? [NSString stringWithFormat:@"%@\n\n%@",row[@"heading"],row[@"text"]] : @"No matching markers.";
    [self.detail scrollRangeToVisible:NSMakeRange(0,0)];
}
- (void)controlTextDidChange:(NSNotification *)note {
    (void)note; [self filterMarkers];
}
- (void)filterMarkers {
    NSString *term=self.search.stringValue;
    self.visibleItems=!term.length ? self.items : [self.items filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *row,NSDictionary *bindings) {
        (void)bindings;
        return [row[@"heading"] localizedStandardContainsString:term] || [row[@"text"] localizedStandardContainsString:term];
    }]];
    [self.list reloadData];
    if (self.visibleItems.count) {
        [self.list selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [self.list scrollRowToVisible:0];
    }
    [self updateSelection];
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)action {
    (void)control; (void)view;
    if (action==@selector(moveDown:)) { [self.window makeFirstResponder:self.list]; return YES; }
    if (action==@selector(cancelOperation:)) { [self finish:nil]; return YES; }
    if (action==@selector(insertNewline:)) { [self finish:self.go]; return YES; }
    return NO;
}
- (void)finish:(id)sender {
    BOOL accept=sender==self.go || sender==self.list;
    if (accept && !self.go.enabled) return;
    [self.window.sheetParent endSheet:self.window returnCode:accept ? NSModalResponseOK : NSModalResponseCancel];
}
@end
void BLPresentReviewOutline(NSWindow *parent, NSArray<NSDictionary *> *items, void (^open)(NSDictionary *)) {
    if (!items.count) { BLMessage(parent,@"Review outline",@"No errors, warnings, comments or tracked edits in this project."); return; }
    CGFloat w=MAX(308,MIN(720,NSWidth(parent.contentView.bounds)-28));
    CGFloat h=MAX(294,MIN(550,NSHeight(parent.contentView.bounds)-46));
    BLMarkerOutline *v=[[BLMarkerOutline alloc] initWithFrame:NSMakeRect(0,0,w,h)];
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:v.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.title=@"Review outline"; sheet.contentView=v; sheet.backgroundColor=sidebarColor(); v.items=items;
    NSTextField *find=v.search=[NSTextField textFieldWithString:@""];
    find.placeholderString=@"Filter errors, comments and edits"; find.accessibilityLabel=@"Filter review markers";
    find.delegate=v; BLStyleInput(find); find.frame=NSMakeRect(16,10,w-32,30); [v addSubview:find];
    CGFloat split=round(h*.56);
    NSScrollView *top=[[NSScrollView alloc] initWithFrame:NSMakeRect(16,50,w-32,split-50)];
    top.hasVerticalScroller=YES; top.autohidesScrollers=YES;
    NSTableView *list=v.list=[[BLMarkerList alloc] initWithFrame:top.bounds];
    NSTableColumn *col=[[NSTableColumn alloc] initWithIdentifier:@"Review markers"]; col.width=w-54;
    [list addTableColumn:col]; list.headerView=nil; list.rowHeight=26; list.style=NSTableViewStyleFullWidth;
    list.usesAlternatingRowBackgroundColors=YES; list.delegate=v; list.dataSource=v;
    list.accessibilityLabel=@"Review markers"; list.accessibilityHelp=@"Use the arrow keys to select a marker. Return goes to it. Tab reads the full text.";
    list.target=v; list.doubleAction=@selector(finish:); top.documentView=list; [v addSubview:top];
    NSScrollView *bottom=[NSTextView scrollableTextView]; bottom.frame=NSMakeRect(16,split+9,w-32,h-split-65);
    NSTextView *detail=v.detail=(NSTextView *)bottom.documentView;
    detail.editable=NO; detail.selectable=YES; detail.richText=NO; detail.font=[NSFont systemFontOfSize:13*BLInterfaceScale()];
    detail.textContainerInset=NSMakeSize(8,7); detail.accessibilityLabel=@"Selected marker details"; [v addSubview:bottom];
    NSButton *cancel=BLActionButton(@"Cancel",v,@selector(finish:),NO); cancel.keyEquivalent=@"\e";
    cancel.frame=NSMakeRect(w-212,h-45,90,32); [v addSubview:cancel];
    NSButton *go=v.go=BLActionButton(@"Go to",v,@selector(finish:),YES); go.keyEquivalent=@"\r";
    go.frame=NSMakeRect(w-112,h-45,96,32); [v addSubview:go];
    find.nextKeyView=list; list.nextKeyView=detail; detail.nextKeyView=cancel; cancel.nextKeyView=go; go.nextKeyView=find;
    sheet.initialFirstResponder=list; [v filterMarkers];
    [parent beginSheet:sheet completionHandler:^(NSModalResponse result) {
        NSInteger index=list.selectedRow;
        if (result==NSModalResponseOK && index>=0 && (NSUInteger)index<v.visibleItems.count) open(v.visibleItems[index]);
    }];
}
