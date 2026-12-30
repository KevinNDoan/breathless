static NSString *binderLocation(BLPart *part) {
    NSMutableArray *names=[NSMutableArray array];
    for (BLPart *parent=part.parent;parent.parent;parent=parent.parent) [names insertObject:parent.title atIndex:0];
    return [names componentsJoinedByString:@" › "];
}

@interface BLManuscriptMatchRow : NSTableRowView
@end
@implementation BLManuscriptMatchRow
- (void)drawSelectionInRect:(NSRect)dirtyRect {
    (void)dirtyRect;
    [BLSelection() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,5,1) xRadius:7 yRadius:7] fill];
}
@end

@interface BLManuscriptResults : NSView <NSTableViewDataSource,NSTableViewDelegate>
@property (nonatomic,strong) NSScrollView *scroll;
@property (nonatomic,strong) NSTableView *table;
@property (nonatomic,strong) NSTextField *summary;
@property (nonatomic,copy) NSArray<NSDictionary *> *rows;
@property (nonatomic,copy) NSString *query;
@property (nonatomic,copy) void (^jump)(NSInteger row);
- (void)show:(NSArray<NSDictionary *> *)rows limited:(BOOL)limited keepSelection:(BOOL)keep;
- (void)choose:(NSInteger)row;
@end

@implementation BLManuscriptResults
- (BOOL)isFlipped { return YES; }
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    self.wantsLayer=YES; self.layer.backgroundColor=sidebarColor().CGColor;
    self.summary=[NSTextField labelWithString:@""];
    self.summary.textColor=muted(); BLUseInterfaceType(self.summary,11);
    [self addSubview:self.summary];
    self.scroll=[NSScrollView new];
    self.scroll.hasVerticalScroller=YES; self.scroll.autohidesScrollers=YES; self.scroll.drawsBackground=NO;
    self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    [self addSubview:self.scroll];
    self.table=[NSTableView new];
    self.table.headerView=nil; self.table.rowHeight=56; self.table.intercellSpacing=NSZeroSize;
    self.table.style=NSTableViewStylePlain; self.table.backgroundColor=NSColor.clearColor;
    self.table.target=self; self.table.action=@selector(openSelected:);
    self.table.delegate=self; self.table.dataSource=self;
    NSTableColumn *column=[[NSTableColumn alloc] initWithIdentifier:@"matches"];
    column.minWidth=0;
    [self.table addTableColumn:column];
    [self.table setAccessibilityLabel:@"Project search results"];
    self.scroll.documentView=self.table;
    return self;
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds);
    self.summary.frame=NSMakeRect(12,4,MAX(1,w-24),18);
    self.scroll.frame=NSMakeRect(0,26,w,MAX(1,NSHeight(self.bounds)-26));
    self.table.tableColumns.firstObject.width=self.scroll.contentSize.width;
}
- (void)show:(NSArray<NSDictionary *> *)rows limited:(BOOL)limited keepSelection:(BOOL)keep {
    self.summary.stringValue=limited ? @"Showing the first 500 matches" : rows.count ?
        [NSString localizedStringWithFormat:@"%lu %@",rows.count,rows.count==1 ? @"match" : @"matches"] : @"No matches";
    NSUInteger previous=(NSUInteger)self.table.selectedRow;
    if (keep && previous<self.rows.count && [self.rows isEqualToArray:rows]) return;
    NSDictionary *selected=keep && previous<self.rows.count ? self.rows[previous] : nil;
    NSUInteger index=0;
    if (selected) {
        NSUInteger found=[rows indexOfObjectPassingTest:^BOOL(NSDictionary *row,NSUInteger i,BOOL *stop) {
            (void)i; (void)stop;
            return row[@"part"]==selected[@"part"] && [row[@"field"] isEqual:selected[@"field"]] &&
                [row[@"range"] isEqual:selected[@"range"]];
        }];
        if (found!=NSNotFound) index=found;
    }
    self.rows=rows;
    [self.table reloadData];
    if (rows.count) [self choose:index];
    else [self.table deselectAll:nil];
}
- (void)choose:(NSInteger)row {
    if ((NSUInteger)row>=self.rows.count) return;
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    [self.table scrollRowToVisible:row];
}
- (void)openSelected:(NSTableView *)sender {
    if (self.jump && (NSUInteger)sender.selectedRow<self.rows.count) self.jump(sender.selectedRow);
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.rows.count; }
- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {
    (void)table; (void)row; return [BLManuscriptMatchRow new];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table;
    NSDictionary *hit=self.rows[row];
    BLPart *part=hit[@"part"];
    NSString *path=binderLocation(part);
    NSString *location=path.length ? [NSString stringWithFormat:@"%@ · %@",path,hit[@"label"]] : hit[@"label"];
    NSView *cell=[[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,56)];
    NSArray *lines=@[part.title,location,hit[@"excerpt"]];
    for (NSInteger i=0;i<3;i++) {
        NSTextField *label=[NSTextField labelWithString:lines[i]];
        label.textColor=i==0 ? ink() : muted(); BLUseInterfaceType(label,i==0 ? 13 : 11);
        label.lineBreakMode=NSLineBreakByTruncatingTail;
        label.frame=NSMakeRect(12,37-16*i,MAX(1,column.width-24),16);
        label.autoresizingMask=NSViewWidthSizable;
        label.toolTip=lines[i];
        if (i==2) {
            NSRange match=[hit[@"excerptRange"] rangeValue];
            if (match.length && NSMaxRange(match)<=label.stringValue.length) {
                NSMutableAttributedString *highlight=label.attributedStringValue.mutableCopy;
                [highlight addAttribute:NSForegroundColorAttributeName value:BLAccent() range:match];
                label.attributedStringValue=highlight;
            }
        }
        [cell addSubview:label];
    }
    [cell setAccessibilityLabel:[lines componentsJoinedByString:@", "]];
    return cell;
}
@end
