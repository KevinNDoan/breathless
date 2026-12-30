@interface BLReviewRowsView : NSView <NSTableViewDataSource,NSTableViewDelegate>
@property (strong) NSArray<NSArray<NSString *> *> *rows;
@property (strong) NSMutableIndexSet *picked;
@property (strong) NSTableView *list;
@property (strong) NSButton *go;
@property (strong) NSTextField *count;
@property (copy) void (^chosen)(NSIndexSet *);
@end

static CGFloat reviewHeight(NSString *text, CGFloat size,CGFloat width) {
    if (!text.length) return 0;
    return 3+ceil([text boundingRectWithSize:NSMakeSize(MAX(10,width-5),CGFLOAT_MAX)
        options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:size*BLInterfaceScale()]}].size.height);
}
static CGFloat rowHeightFor(NSArray *row,CGFloat width) {
    return MAX(38,15+reviewHeight(row.firstObject,13.5,width)+(row.count>1 ? 2+reviewHeight(row[1],12,width) : 0));
}
@implementation BLReviewRowsView
- (CGFloat)tableView:(NSTableView *)table heightOfRow:(NSInteger)row {
    return rowHeightFor(self.rows[row],table.tableColumns.firstObject.width-(self.picked ? 43 : 18));
}
- (BOOL)isFlipped { return YES; }
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.rows.count; }
- (void)update {
    self.count.stringValue=[NSString stringWithFormat:@"%lu of %lu selected",self.picked.count,self.rows.count];
    self.go.enabled=self.picked ? self.picked.count>0 : self.list.selectedRow>=0;
}
- (void)toggle:(NSButton *)box {
    if (box.state) [self.picked addIndex:box.tag]; else [self.picked removeIndex:box.tag];
    [self update];
}
- (void)all:(NSButton *)sender {
    if (self.picked.count==self.rows.count) [self.picked removeAllIndexes];
    else [self.picked addIndexesInRange:NSMakeRange(0,self.rows.count)];
    sender.title=self.picked.count ? @"Clear all" : @"Select all";
    [self.list reloadData]; [self update];
}
- (void)tableViewSelectionDidChange:(NSNotification *)note { (void)note; [self update]; }
- (void)finish:(id)sender {
    BOOL accept=sender==self.go || sender==self.list;
    NSIndexSet *selection=self.picked.copy ?: self.list.selectedRowIndexes;
    if (accept && (!selection.count || !self.chosen)) return;
    [self.window.sheetParent endSheet:self.window returnCode:accept ? NSModalResponseOK : NSModalResponseCancel];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)index {
    NSArray *row=self.rows[index];
    CGFloat height=[self tableView:table heightOfRow:index];
    NSView *v=[[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,height)];
    CGFloat x=10;
    if (self.picked) {
        NSButton *box=[NSButton checkboxWithTitle:@"" target:self action:@selector(toggle:)];
        [box setAccessibilityLabel:row.firstObject]; box.frame=NSMakeRect(8,height-28,22,22);
        box.tag=index; box.state=[self.picked containsIndex:index]; [v addSubview:box]; x+=25;
    }
    CGFloat y=height-7,width=MAX(1,column.width-x-8);
    for (NSUInteger i=0;i<MIN(row.count,2);i++) {
        NSTextField *label=[NSTextField wrappingLabelWithString:row[i]];
        CGFloat size=i ? 12 : 13.5;
        label.font=[NSFont systemFontOfSize:size*BLInterfaceScale()];
        label.textColor=i ? BLRGB(0x505B6C) : ink();
        CGFloat h=reviewHeight(row[i],size,width); y-=h;
        label.frame=NSMakeRect(x,y,width,h);
        [v addSubview:label]; y-=2;
    }
    v.toolTip=[[row subarrayWithRange:NSMakeRange(0,MIN(2,row.count))] componentsJoinedByString:@"\n"];
    return v;
}
@end
void BLReviewRows(NSWindow *parent, NSString *title, NSString *subtitle, NSArray<NSArray<NSString *> *> *rows, NSString *action,
                  BOOL multiple, void (^chosen)(NSIndexSet *)) {
    if (!rows.count) { BLMessage(parent,title,subtitle.length ? subtitle : @"No items to show."); return; }
    CGFloat w=MAX(305,MIN(682,NSWidth(parent.contentView.bounds)-24));
    CGFloat titleHeight=MIN(58,reviewHeight(title,19,w-40));
    CGFloat hint=reviewHeight(subtitle,13,w-40), header=titleHeight+hint+26;
    CGFloat buttonWidth=chosen ? MIN(w-130,MAX(92,ceil([action sizeWithAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13*BLInterfaceScale()]}].width)+30)) : 0;
    CGFloat cancelX=w-18-86-(chosen ? buttonWidth+8 : 0);
    BOOL stack=multiple && cancelX<132;
    CGFloat footer=stack ? 104 : 68;
    CGFloat rowsHeight=0;
    for (NSArray *row in rows) {
        rowsHeight+=rowHeightFor(row,w-54-(multiple ? 43 : 18))+3;
        if (rowsHeight>=560) break;
    }
    CGFloat h=MAX(196,MIN(MIN(618,NSHeight(parent.contentView.bounds)-48),header+footer+rowsHeight+6));
    BLReviewRowsView *v=[[BLReviewRowsView alloc] initWithFrame:NSMakeRect(0,0,w,h)];
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:v.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.title=title; sheet.titleVisibility=NSWindowTitleHidden; sheet.titlebarAppearsTransparent=YES;
    sheet.backgroundColor=sidebarColor(); sheet.contentView=v; v.chosen=chosen; v.rows=rows;
    NSTextField *heading=[NSTextField wrappingLabelWithString:title]; heading.font=[NSFont systemFontOfSize:19*BLInterfaceScale()];
    heading.frame=NSMakeRect(20,6,w-40,titleHeight); heading.toolTip=title; [v addSubview:heading];
    NSTextField *label=[NSTextField wrappingLabelWithString:subtitle ?: @""];
    label.frame=NSMakeRect(20,titleHeight+11,w-40,hint);label.toolTip=subtitle; label.font=[NSFont systemFontOfSize:13*BLInterfaceScale()]; label.textColor=BLRGB(0x505B6C);
    [v addSubview:label];
    if (multiple) v.picked=[NSMutableIndexSet indexSetWithIndexesInRange:NSMakeRange(0,rows.count)];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(18,header,w-36,MAX(34,h-header-footer))];
    scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES; scroll.wantsLayer=YES;
    scroll.layer.cornerRadius=10; scroll.layer.borderWidth=1; scroll.layer.borderColor=lineColor().CGColor;
    NSTableView *list=v.list=[[NSTableView alloc] initWithFrame:scroll.bounds];
    NSTableColumn *column=[[NSTableColumn alloc] initWithIdentifier:@"item"]; column.width=w-54;
    [list addTableColumn:column]; list.headerView=nil; list.rowHeight=49; list.style=NSTableViewStyleFullWidth;
    list.delegate=v; list.dataSource=v; list.target=v; list.doubleAction=@selector(finish:);
    list.usesAlternatingRowBackgroundColors=YES; scroll.documentView=list; [v addSubview:scroll];
    [list reloadData]; [list selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    sheet.initialFirstResponder=list;
    NSButton *cancel=BLActionButton(chosen ? @"Cancel" : @"Done",v,@selector(finish:),!chosen);
    cancel.keyEquivalent=@"\e"; cancel.frame=NSMakeRect(cancelX,h-50,86,33); [v addSubview:cancel];
    if (chosen) {
        v.go=BLActionButton(action,v,@selector(finish:),YES); v.go.keyEquivalent=@"\r";
        v.go.frame=NSMakeRect(w-18-buttonWidth,h-50,buttonWidth,33); [v addSubview:v.go];
    }
    if (multiple) {
        NSButton *toggle=BLActionButton(@"Clear all",v,@selector(all:),NO);
        CGFloat y=stack ? h-91 : h-50;
        toggle.frame=NSMakeRect(18,y,104,33); [v addSubview:toggle];
        CGFloat room=(stack ? w-20 : cancelX)-136;
        if (room>=130*BLInterfaceScale()) {
            v.count=[NSTextField labelWithString:@""]; v.count.font=[NSFont systemFontOfSize:12*BLInterfaceScale()]; v.count.textColor=muted();
            v.count.frame=NSMakeRect(130,y+7,room,20); [v addSubview:v.count];
        }
    }
    [v update];
    [parent beginSheet:sheet completionHandler:^(NSModalResponse response) {
        if (response==NSModalResponseOK && v.chosen) {
            NSIndexSet *selection=v.picked.copy ?: v.list.selectedRowIndexes;
            void (^apply)(NSIndexSet *)=v.chosen;
            if (parent.attachedSheet==sheet) dispatch_async(dispatch_get_main_queue(),^{ apply(selection); });
            else apply(selection);
        }
        v.chosen=nil;
    }];
}
