// Quick switcher and a read-only, keyboard-driven preview share one sheet.
// Neither browses via BLSelect, so moving through results cannot run TeX.
@interface BLFilePicker () <NSTableViewDataSource,NSTableViewDelegate,NSSearchFieldDelegate>
@property (nonatomic,strong) NSArray *all,*visible;
@property (nonatomic,strong) BLPanelSearchField *query;
@property (nonatomic,strong) NSTextField *header,*empty;
@property (nonatomic,strong) NSTableView *table;
@property (nonatomic,strong) BLWritingView *document;
@property (nonatomic,strong) NSButton *open;
@property BOOL quick;
@end
@implementation BLFilePicker
- (BOOL)isFlipped {return YES;}
static double pickerScore(NSString *title,NSString *needle) {
    if (!needle.length) return 1;
    NSRange exact=[title localizedStandardRangeOfString:needle];
    if (exact.location!=NSNotFound) return (exact.location==0 ? 200 : 100)+1.0/(1+title.length);
    NSUInteger pos=0; double score=0;
    NSString *haystack=title.lowercaseString;
    for (NSUInteger i=0;i<needle.length;i++) {
        NSRange next=[haystack rangeOfString:[needle substringWithRange:NSMakeRange(i,1)] options:0
                                      range:NSMakeRange(pos,haystack.length-pos)];
        if (next.location==NSNotFound) return 0;
        score+=1.0/(1+next.location-pos);
        pos=NSMaxRange(next);
    }
    return score/needle.length;
}
- (void)present:(NSArray *)items selected:(uint64_t)current quick:(BOOL)quick window:(NSWindow *)parent {
    self.quick=quick;
    self.all=items;
    CGFloat w=MAX(320,MIN(quick ? 570 : 780,NSWidth(parent.contentView.bounds)-16));
    CGFloat h=MAX(230,MIN(quick ? 475 : 630,NSHeight(parent.contentView.bounds)-26));
    self.frame=NSMakeRect(0,0,w,h);
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:self.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.titleVisibility=NSWindowTitleHidden; sheet.titlebarAppearsTransparent=YES;
    sheet.backgroundColor=pageColor(); sheet.contentView=self;
    self.header=field(@"",18,YES);
    self.header.frame=NSMakeRect(22,9,w-44,28);
    [self addSubview:self.header]; self.header.hidden=quick;
    self.query=[BLPanelSearchField new];
    self.query.frame=NSMakeRect(16,5,w-32,35);
    BLStyleInput(self.query);
    BLUseInterfaceType(self.query,15); self.query.placeholderString=@"Switch to a file…";
    self.query.delegate=self;self.query.sendsSearchStringImmediately=YES;
    self.query.hidden=!quick; [self addSubview:self.query];
    self.open=BLActionButton(@"Open",self,@selector(choose:),YES);
    self.open.frame=NSMakeRect(w-105,h-45,89,32); self.open.keyEquivalent=@"\r";
    NSButton *cancel=BLActionButton(@"Close",self,@selector(cancel:),NO);
    cancel.frame=NSMakeRect(w-201,h-45,85,32); cancel.keyEquivalent=@"\e";
    [self addSubview:self.open]; [self addSubview:cancel];
    NSTextField *help=field(quick ? @"↑ ↓ to select" : @"← → to browse",12,NO);
    help.frame=NSMakeRect(19,h-37,MAX(0,w-364),19); [self addSubview:help];
    help.hidden=w<476;
    if (self.openReference) {
        NSButton *reference=BLActionButton(@"Reference",self,@selector(reference:),NO);
        reference.frame=NSMakeRect(w-305,h-45,97,32);
        reference.toolTip=@"Open in a separate read-only window";
        [self addSubview:reference];
    }
    NSScrollView *list=[NSScrollView new];
    list.hasVerticalScroller=YES;list.autohidesScrollers=YES;
    list.frame=NSMakeRect(13,49,w-26,h-102);
    [self addSubview:list];
    self.table=[NSTableView new];self.table.headerView=nil;
    self.table.style=NSTableViewStylePlain;self.table.rowHeight=51;
    self.table.intercellSpacing=NSZeroSize;self.table.delegate=self;self.table.dataSource=self;
    NSTableColumn *col=[[NSTableColumn alloc]initWithIdentifier:@"file"];
    col.width=list.contentSize.width;
    [self.table addTableColumn:col]; self.table.autoresizingMask=NSViewWidthSizable;
    self.table.target=self;self.table.doubleAction=@selector(choose:);
    self.table.focusRingType=NSFocusRingTypeNone;
    self.empty=field(@"No matching files",14,NO);self.empty.alignment=NSTextAlignmentCenter;
    self.empty.frame=NSMakeRect(8,h/2-20,w-16,32);[self addSubview:self.empty];
    self.document=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,w-26,h-102)];
    self.document.editable=NO;self.document.richText=YES;self.document.verticallyResizable=YES;
    self.document.horizontallyResizable=NO;self.document.selectable=YES;self.document.textContainerInset=NSMakeSize(16,10);
    self.document.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);self.document.autoresizingMask=NSViewWidthSizable;
    self.document.textContainer.widthTracksTextView=YES;
    (void)self.document.layoutManager;
    list.documentView=quick ? (NSView *)self.table : self.document;
    [parent beginSheet:sheet completionHandler:nil];
    [self controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:self.query]];
    if (quick) [sheet makeFirstResponder:self.query];
    else {
        NSUInteger index=[self.all indexOfObjectPassingTest:^BOOL(NSDictionary *item,NSUInteger i,BOOL *stop){
            (void)i;(void)stop;return [item[@"id"] unsignedLongLongValue]==current;
        }];
        if (index!=NSNotFound) [self select:index];
        [sheet makeFirstResponder:self];
    }
}
- (BOOL)acceptsFirstResponder {return YES;}
- (void)select:(NSInteger)row {
    if (!self.visible.count) return;
    row=MAX(0,MIN(row,(NSInteger)self.visible.count-1));
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    if (self.quick) [self.table scrollRowToVisible:row];
    else {
        NSDictionary *item=self.visible[row], *data=self.fetch(item[@"id"]);
        self.header.stringValue=[NSString stringWithFormat:@"%@   ·   %ld of %lu", item[@"title"],row+1,self.visible.count];
        NSString *body=data[@"body"] ?: @"";
        if (![self.document loadBody:body archive:[data[@"kind"] isEqual:@"Document"] ? data[@"archive"] : @""])
            self.document.string=body;
        if ([data[@"kind"] isEqual:@"Latex"]) self.document.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
        [self.document scrollPoint:NSZeroPoint];
    }
}
- (void)keyDown:(NSEvent *)event {
    switch (event.keyCode) {
        case 49: case 53:[self cancel:nil];break;
        case 36:[self choose:nil];break;
        case 123:case 126:[self select:self.table.selectedRow-1];break;
        case 124:case 125:[self select:self.table.selectedRow+1];break;
        default:[super keyDown:event];break;
    }
}
- (void)controlTextDidChange:(NSNotification *)note {
    (void)note;
    NSString *needle=[self.query.stringValue.lowercaseString stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSMutableDictionary *rank=[NSMutableDictionary dictionary];
    NSMutableArray *items=[NSMutableArray array];
    for (NSDictionary *item in self.all){
        double score=pickerScore(item[@"title"],needle);
        if (score<=0) score=pickerScore(item[@"folder"] ?: @"",needle)*.08;
        if (score>0) {rank[item[@"id"]]=@(score); [items addObject:item];}
    }
    if (self.quick) [items sortUsingComparator:^NSComparisonResult(NSDictionary *a, NSDictionary *b){
        NSComparisonResult r=[b[@"active"] compare:a[@"active"]];
        if (!r) r=[b[@"opened"] compare:a[@"opened"]];
        if (!r) r=[rank[b[@"id"]] compare:rank[a[@"id"]]];
        if (!r) r=[b[@"modified"] compare:a[@"modified"]];
        return r;
    }];
    self.visible=items;
    [self.table reloadData];self.empty.hidden=items.count>0;self.open.enabled=items.count>0;
    if (items.count && self.quick) [self select:0];
}
- (BOOL)control:(NSControl *)field textView:(NSTextView *)editor doCommandBySelector:(SEL)command {
    (void)field;(void)editor;
    if(command==@selector(moveDown:))[self select:self.table.selectedRow+1];
    else if(command==@selector(moveUp:))[self select:self.table.selectedRow-1];
    else if(command==@selector(cancelOperation:))[self cancel:nil];
    else if(command==@selector(insertNewline:))[self choose:nil];
    else return NO;
    return YES;
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.visible.count; }
- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {(void)table;(void)row;return [BLRevisionRow new];}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table;
    NSDictionary *item=self.visible[row];
    NSView *view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,51)];
    NSTextField *name=field(item[@"title"],14,YES);
    name.frame=NSMakeRect(15,26,column.width-33,19);
    NSString *kind=[item[@"kind"] isEqual:@"Latex"] ? @"LaTeX" : item[@"kind"];
    NSTextField *detail=field([NSString stringWithFormat:@"%@  ·  All files%@%@  ·  #%@",
        [item[@"active"] boolValue] ? @"Open" : kind,[item[@"folder"] length] ? @" / " : @"",item[@"folder"] ?: @"",item[@"id"]],12,NO);
    detail.frame=NSMakeRect(15,6,column.width-33,18);
    detail.lineBreakMode=NSLineBreakByTruncatingMiddle;
    detail.toolTip=detail.stringValue;
    name.toolTip=[NSString stringWithFormat:@"%@ / %@  ·  #%@",item[@"folder"] ?: @"",item[@"title"],item[@"id"]];
    [view addSubview:name]; [view addSubview:detail]; return view;
}
- (void)cancel:(id)sender {(void)sender;[self.window.sheetParent endSheet:self.window];}
- (void)reference:(id)sender {
    (void)sender;
    NSInteger row=self.table.selectedRow;
    if ((NSUInteger)row>=self.visible.count || !self.openReference) return;
    NSNumber *key=self.visible[row][@"id"];
    [self cancel:nil];self.openReference(key);
}
- (void)choose:(id)sender {
    (void)sender; NSInteger row=self.table.selectedRow;
    if ((NSUInteger)row>=self.visible.count) return;
    NSNumber *key=self.visible[row][@"id"];
    [self cancel:nil]; self.openFile(key);
}
@end
