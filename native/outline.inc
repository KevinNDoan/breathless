// A document's body remains the source of its outline while the user types in
// the header, footer or review panel. Never add navigation markers to the text.
@interface BLDocumentDestination : NSObject
@property (nonatomic, copy) NSString *name;
@property NSRange range;
@property NSInteger level; // zero for bookmarks
@end
@implementation BLDocumentDestination
@end

@interface BLDocumentOutline : NSView <NSTableViewDataSource,NSTableViewDelegate,NSSearchFieldDelegate>
@property (nonatomic,weak) BLWritingView *writing;
@property (nonatomic,strong) BLHoverButton *closeButton;
@property (nonatomic,strong) NSTextField *title, *empty;
@property (nonatomic,strong) NSSearchField *filter;
@property (nonatomic,strong) NSScrollView *scroll;
@property (nonatomic,strong) NSTableView *table;
@property (nonatomic,copy) NSArray<BLDocumentDestination *> *destinations;
@property (nonatomic,strong) NSTimer *pending;
@end

@implementation BLDocumentOutline
- (BOOL)isFlipped { return YES; }
- (instancetype)initWithWriting:(BLWritingView *)writing {
    if (!(self=[super initWithFrame:NSZeroRect])) return nil;
    self.writing=writing;
    self.hidden=YES;
    self.title=label(@"Outline",[NSFont systemFontOfSize:14],ink());
    BLUseInterfaceType(self.title,14);
    self.closeButton=[[BLHoverButton alloc] initWithFrame:NSZeroRect];
    self.closeButton.image=[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:@"Close outline"];
    self.closeButton.imagePosition=NSImageOnly;
    self.closeButton.contentTintColor=muted();
    self.closeButton.toolTip=@"Close outline";
    self.filter=[BLPanelSearchField new];
    BLUseInterfaceType(self.filter,12);
    self.filter.placeholderString=@"Search outline";
    self.filter.sendsSearchStringImmediately=YES;
    self.filter.toolTip=@"Filter headings and bookmarks";
    [self.filter setAccessibilityLabel:self.filter.toolTip];
    BLStyleInput(self.filter);
    self.filter.delegate=self;
    self.empty=[NSTextField wrappingLabelWithString:@""];
    self.empty.textColor=muted();
    BLUseInterfaceType(self.empty,12);
    self.table=[NSTableView new];
    self.table.style=NSTableViewStyleInset;
    self.table.backgroundColor=NSColor.clearColor;
    self.table.headerView=nil;
    self.table.rowHeight=27;
    self.table.allowsColumnReordering=NO;
    self.table.allowsColumnResizing=NO;
    self.table.focusRingType=NSFocusRingTypeNone;
    self.table.columnAutoresizingStyle=NSTableViewUniformColumnAutoresizingStyle;
    [self.table addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"location"]];
    [self.table setAccessibilityLabel:@"Document headings and bookmarks"];
    self.table.delegate=self;
    self.table.dataSource=self;
    self.table.target=self;
    self.table.action=@selector(openSelected:);
    self.scroll=[NSScrollView new];
    self.scroll.drawsBackground=NO;
    self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    self.scroll.hasVerticalScroller=YES;
    self.scroll.documentView=self.table;
    for (NSView *view in @[self.title,self.closeButton,self.filter,self.scroll,self.empty]) [self addSubview:view];
    NSNotificationCenter *center=NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(edited:) name:NSTextStorageDidProcessEditingNotification object:writing.textStorage];
    [center addObserver:self selector:@selector(highlight:) name:NSTextViewDidChangeSelectionNotification object:writing];
    return self;
}
- (void)drawRect:(NSRect)dirty {
    [sidebarColor() setFill]; NSRectFill(NSIntersectionRect(self.bounds,dirty));
    [lineColor() setFill]; NSRectFill(NSMakeRect(NSWidth(self.bounds)-1,0,1,NSHeight(self.bounds)));
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds);
    self.title.frame=NSMakeRect(14,12,w-56,20);
    self.closeButton.frame=NSMakeRect(w-36,7,26,26);
    self.filter.frame=NSMakeRect(14,42,w-28,29);
    self.scroll.frame=NSMakeRect(0,80,w-1,MAX(0,NSHeight(self.bounds)-80));
    [self.table sizeLastColumnToFit];
    self.empty.frame=NSMakeRect(14,91,w-28,74);
}
- (void)edited:(NSNotification *)note {
    (void)note;
    if (self.isHiddenOrHasHiddenAncestor) return;
    [self.pending invalidate];
    __weak BLDocumentOutline *weakSelf=self;
    self.pending=[NSTimer scheduledTimerWithTimeInterval:.16 repeats:NO block:^(NSTimer *timer) {
        (void)timer; [weakSelf reload];
    }];
}
- (void)viewDidHide {
    [super viewDidHide];
    [self.pending invalidate];
    self.pending=nil;
}
- (void)controlTextDidChange:(NSNotification *)note { (void)note; [self reload]; }
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)action {
    (void)control; (void)textView;
    if (action==@selector(cancelOperation:)) {
        self.filter.stringValue=@"";
        [self reload];
        [self.window makeFirstResponder:self.writing];
    } else if (action==@selector(insertNewline:)) {
        if (self.destinations.count) [self navigate:0];
    } else return NO;
    return YES;
}
- (void)reload {
    [self.pending invalidate];
    self.pending=nil;
    NSMutableArray *rows=[NSMutableArray array];
    NSString *query=[self.filter.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    void (^append)(NSString *,NSRange,NSInteger)=^(NSString *name,NSRange range,NSInteger level) {
        if (!name.length || (query.length && ![name localizedStandardContainsString:query])) return;
        BLDocumentDestination *row=[BLDocumentDestination new];
        row.name=name; row.range=range; row.level=level;
        [rows addObject:row];
    };
    NSTextStorage *text=self.writing.textStorage;
    BLEnumerateHeadings(text,^(NSString *title, NSRange p, NSInteger level, NSUInteger occurrence, BOOL *stop) {
        (void)occurrence; (void)stop;
        append(title,p,level);
    });
    [text enumerateAttribute:BLBookmarkAttribute inRange:NSMakeRange(0,text.length) options:0
        usingBlock:^(NSString *name,NSRange range,BOOL *stop){ (void)stop; append(name,range,0); }];
    self.destinations=rows;
    self.empty.hidden=rows.count!=0;
    self.empty.stringValue=query.length ? @"No matching headings or bookmarks." :
        @"Apply a heading style or add a bookmark to see it here.";
    [self.table reloadData];
    [self highlight:nil];
}
- (void)highlight:(NSNotification *)note {
    if (self.pending || self.isHiddenOrHasHiddenAncestor || (note && self.filter.currentEditor)) return;
    NSUInteger caret=self.writing.selectedRange.location;
    NSInteger current=-1;
    for (NSUInteger i=0;i<self.destinations.count;i++) {
        BLDocumentDestination *row=self.destinations[i];
        if (row.level && row.range.location<=caret) current=i;
        if (!row.level && NSLocationInRange(caret,row.range)) { current=i; break; }
    }
    if (self.table.selectedRow==current) return;
    if (current<0) [self.table deselectAll:nil];
    else {
        [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:current] byExtendingSelection:NO];
        [self.table scrollRowToVisible:current];
    }
}
- (void)openSelected:(id)sender { (void)sender; [self navigate:self.table.selectedRow]; }
- (void)navigate:(NSInteger)index {
    if (index<0 || index>=(NSInteger)self.destinations.count) return;
    BLDocumentDestination *row=self.destinations[index];
    if (self.pending) {
        // An edit can move a target between the click and the debounced refresh.
        [self reload];
        if (index>=(NSInteger)self.destinations.count || ![self.destinations[index].name isEqual:row.name]) return;
        row=self.destinations[index];
    }
    if (NSMaxRange(row.range)>self.writing.string.length) return;
    [self.writing endPageElementEditing];
    [self.window makeFirstResponder:self.writing];
    self.writing.selectedRange=row.level ? NSMakeRange(row.range.location,0) : row.range;
    [self.writing scrollRangeToVisible:row.range];
    [self.writing showFindIndicatorForRange:row.range];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.destinations.count; }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)index {
    NSView *cell=[table makeViewWithIdentifier:column.identifier owner:self];
    if (!cell) {
        cell=[[NSView alloc] initWithFrame:NSMakeRect(0,0,200,27)];
        cell.identifier=column.identifier;
        NSImageView *mark=[NSImageView new];
        mark.contentTintColor=BLAccent();
        [cell addSubview:mark];
        NSTextField *text=label(@"",[NSFont systemFontOfSize:13],ink());
        BLUseInterfaceType(text,13);
        text.autoresizingMask=NSViewWidthSizable;
        [cell addSubview:text];
    }
    BLDocumentDestination *row=self.destinations[index];
    NSImageView *mark=(NSImageView *)cell.subviews.firstObject;
    NSTextField *text=(NSTextField *)cell.subviews.lastObject;
    mark.hidden=row.level!=0;
    if (!mark.hidden) mark.image=[NSImage imageWithSystemSymbolName:@"bookmark" accessibilityDescription:@"Bookmark"];
    mark.frame=NSMakeRect(7,6,14,15);
    CGFloat x=row.level ? 8+MIN(5,row.level-1)*11 : 27;
    text.frame=NSMakeRect(x,3,MAX(0,NSWidth(cell.bounds)-x-4),21);
    text.stringValue=row.name;
    text.toolTip=row.name;
    return cell;
}
@end
