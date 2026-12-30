// Dragging edits an array of ordinals only. The editor applies the final
// permutation to its original attributed substrings as one undoable edit.
@interface BLStanzaBoard : NSPanel <NSTableViewDataSource,NSTableViewDelegate>
@property (strong) NSMutableArray<NSNumber *> *order;
@property (strong) NSArray<NSString *> *texts;
@property (strong) NSTableView *table;
@property (copy) NSString *dragID;
- (void)present:(NSWindow *)window texts:(NSArray *)texts done:(void (^)(NSArray *))done;
@end
@implementation BLStanzaBoard
- (NSInteger)numberOfRowsInTableView:(NSTableView *)view { (void)view; return self.order.count; }
- (NSView *)tableView:(NSTableView *)view viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)view; (void)column;
    NSString *s=self.texts[self.order[row].unsignedIntegerValue];
    NSArray *lines=[s componentsSeparatedByString:@"\n"];
    NSTextField *label=[NSTextField labelWithString:[NSString stringWithFormat:@"%ld    %@\n       %@",row+1,lines.firstObject,lines.lastObject]];
    label.font=[NSFont systemFontOfSize:14]; label.maximumNumberOfLines=2;
    label.lineBreakMode=NSLineBreakByTruncatingTail; label.toolTip=s;
    return label;
}
- (id<NSPasteboardWriting>)tableView:(NSTableView *)view pasteboardWriterForRow:(NSInteger)row {
    (void)view;
    NSPasteboardItem *item=[NSPasteboardItem new];
    [item setString:@(row).stringValue forType:self.dragID]; return item;
}
- (NSDragOperation)tableView:(NSTableView *)view validateDrop:(id<NSDraggingInfo>)info proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)operation {
    (void)operation;
    if (info.draggingSource!=view) return NSDragOperationNone;
    [view setDropRow:row dropOperation:NSTableViewDropAbove]; return NSDragOperationMove;
}
- (BOOL)moveRow:(NSInteger)source to:(NSInteger)target {
    if (source<0 || target<0 || source>=(NSInteger)self.order.count || target>(NSInteger)self.order.count) return NO;
    NSNumber *item=self.order[source]; [self.order removeObjectAtIndex:source];
    if (source<target) target--;
    [self.order insertObject:item atIndex:target]; [self.table reloadData];
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:target] byExtendingSelection:NO]; return YES;
}
- (BOOL)tableView:(NSTableView *)table acceptDrop:(id<NSDraggingInfo>)info row:(NSInteger)row dropOperation:(NSTableViewDropOperation)operation {
    (void)operation;
    NSString *text=[info.draggingPasteboard stringForType:self.dragID];
    return text.length && info.draggingSource==table && [self moveRow:text.integerValue to:row];
}
- (void)button:(NSButton *)sender {
    if (sender.tag<2) [self.sheetParent endSheet:self returnCode:sender.tag==1 ? NSModalResponseOK : NSModalResponseCancel];
    else [self moveRow:self.table.selectedRow to:self.table.selectedRow+(sender.tag==2 ? -1 : 2)];
}
- (void)cancelOperation:(id)sender { (void)sender; [self.sheetParent endSheet:self returnCode:NSModalResponseCancel]; }
- (void)present:(NSWindow *)window texts:(NSArray *)texts done:(void (^)(NSArray *))done {
    self.title=@"Rearrange Stanzas"; self.texts=texts; self.order=[NSMutableArray array];
    for (NSUInteger i=0;i<texts.count;i++) [self.order addObject:@(i)];
    CGFloat w=NSWidth(self.contentView.bounds),h=NSHeight(self.contentView.bounds);
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(14,56,w-28,h-74)];
    scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES;
    NSTableView *table=[[NSTableView alloc] initWithFrame:scroll.bounds]; self.table=table;
    NSTableColumn *col=[[NSTableColumn alloc] initWithIdentifier:@"Poem"];
    col.width=w-58; col.resizingMask=NSTableColumnAutoresizingMask; [table addTableColumn:col];
    table.delegate=self; table.dataSource=self; table.headerView=nil; table.rowHeight=52; table.usesAlternatingRowBackgroundColors=YES;
    self.dragID=[@"com.breathless.stanza." stringByAppendingString:NSUUID.UUID.UUIDString];
    [table registerForDraggedTypes:@[self.dragID]]; [table setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
    [table setAccessibilityLabel:@"Drag stanzas to rearrange"]; scroll.documentView=table; [self.contentView addSubview:scroll];
    for (NSInteger i=0;i<4;i++) {
        NSButton *b=BLActionButton(@[@"Cancel",@"Apply",@"↑",@"↓"][i],self,@selector(button:),i==1);
        b.tag=i; b.frame=NSMakeRect(i<2 ? w-196+92*i : 16+45*(i-2),12,i<2 ? 86 : 40,32);
        if (i>=2) [b setAccessibilityLabel:i==2 ? @"Move up" : @"Move down"];
        else b.keyEquivalent=i ? @"\r" : @"\e";
        [self.contentView addSubview:b];
    }
    [window beginSheet:self completionHandler:^(NSModalResponse answer){ if (answer==NSModalResponseOK) done(self.order); }];
}
@end
