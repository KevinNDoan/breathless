// A detachable composition workspace. TextKit handles selection, composition,
// and undo across all columns. Commit the entire section as one undoable edit.
@interface BLColumnView : NSTextView
@end
@implementation BLColumnView
- (NSMenu *)menuForEvent:(NSEvent *)event {
    NSMenu *m=[NSMenu new];
    for (NSString *s in @[@"Cut",@"Copy",@"Paste",@"Select All"]) {
        SEL a=[s isEqual:@"Select All"] ? @selector(selectAll:) : NSSelectorFromString([s.lowercaseString stringByAppendingString:@":"]);
        [m addItemWithTitle:s action:a keyEquivalent:@""].target=self;
    }
    [BLGlassMenu show:m at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
    return nil;
}
@end

@interface BLColumnWriting : NSView <NSTextViewDelegate>
@property (nonatomic,strong) NSTextStorage *source;
@property (nonatomic,strong) NSLayoutManager *layoutManager;
@property (nonatomic,strong) NSScrollView *scroll;
@property (nonatomic,strong) NSTextField *status;
@property (nonatomic,strong) NSMutableArray<NSTextView *> *columns;
@property (nonatomic) NSSize sheet;
@property (nonatomic) NSEdgeInsets edges;
@property (nonatomic) NSUInteger count;
@property (nonatomic) CGFloat gap;
@property (nonatomic) BOOL vertical;
@end
@implementation BLColumnWriting
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect {
    CGFloat stride=self.sheet.height+14;
    for (NSUInteger i=0;i<self.columns.count;i+=self.count) {
        NSRect r=NSMakeRect(12,12+(i/self.count)*stride,self.sheet.width,self.sheet.height);
        if (NSIntersectsRect(r,rect)) {
            [NSColor.whiteColor setFill]; NSRectFill(r);
            [BLRGB(0xDADCE0) setStroke]; NSFrameRect(r);
        }
    }
}
- (void)appendSheet {
    CGFloat w=(self.sheet.width-self.edges.left-self.edges.right-self.gap*(self.count-1))/self.count;
    CGFloat h=self.sheet.height-self.edges.top-self.edges.bottom;
    CGFloat y=12+self.columns.count/self.count*(self.sheet.height+14);
    [self setFrameSize:NSMakeSize(self.sheet.width+24,y+self.sheet.height+12)];
    for (NSUInteger i=0;i<self.count;i++) {
        NSTextContainer *container=[[NSTextContainer alloc] initWithSize:NSMakeSize(w,h)];
        container.lineFragmentPadding=0;
        [self.layoutManager addTextContainer:container];
        NSRect r=NSMakeRect(12+self.edges.left+i*(w+self.gap),y+self.edges.top,w,h);
        BLColumnView *v=[[BLColumnView alloc] initWithFrame:r textContainer:container];
        v.delegate=self;
        v.allowsUndo=YES; v.verticallyResizable=NO; v.horizontallyResizable=NO;
        container.widthTracksTextView=NO; container.heightTracksTextView=NO;
        v.richText=YES; v.importsGraphics=YES;
        if (self.vertical) [v setLayoutOrientation:NSTextLayoutOrientationVertical];
        [self.columns addObject:v]; [self addSubview:v];
    }
}
- (void)reflow {
    if (!self.layoutManager) {
        self.columns=[NSMutableArray array];
        self.layoutManager=[NSLayoutManager new];
        balanceLineSpacing(self.layoutManager);
        [self.source addLayoutManager:self.layoutManager];
        [self appendSheet];
    }
    NSUInteger shown=0, sheets=0;
    do {
        if (sheets++*self.count>=self.columns.count) [self appendSheet];
        NSTextContainer *last=self.columns[sheets*self.count-1].textContainer;
        [self.layoutManager ensureLayoutForTextContainer:last];
        NSRange glyphs=[self.layoutManager glyphRangeForTextContainer:last];
        NSUInteger end=NSMaxRange([self.layoutManager characterRangeForGlyphRange:glyphs actualGlyphRange:NULL]);
        if (end<=shown) break; // oversized unbreakable content stays in storage
        shown=end;
    } while (shown<self.source.length);
    self.status.stringValue=shown<self.source.length ? @"Oversized content continues off the sheet." :
        [NSString stringWithFormat:@"%lu sheet%@ · %lu characters",sheets,sheets==1 ? @"" : @"s",self.source.length];
}
- (void)textDidChange:(NSNotification *)notification { (void)notification; [self reflow]; }
- (void)finish:(NSButton *)sender { [self.window.sheetParent endSheet:self.window returnCode:sender.tag]; }
- (void)present:(NSWindow *)window commit:(void (^)(NSAttributedString *))commit {
    CGFloat w=MAX(320,MIN(self.sheet.width+54,NSWidth(window.contentView.bounds)-24));
    CGFloat h=MAX(250,MIN(self.sheet.height+80,NSHeight(window.contentView.bounds)-32));
    NSPanel *p=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    self.scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,52,w,h-52)];
    self.scroll.hasVerticalScroller=YES; self.scroll.hasHorizontalScroller=YES;
    self.scroll.backgroundColor=BLRGB(0xF3F4F6); self.scroll.documentView=self;
    [p.contentView addSubview:self.scroll];
    self.status=[NSTextField labelWithString:@""];
    self.status.frame=NSMakeRect(16,16,w-224,20); [p.contentView addSubview:self.status];
    for (NSInteger i=0;i<2;i++) {
        NSButton *b=BLActionButton(i ? @"Apply" : @"Cancel",self,@selector(finish:),i);
        b.frame=NSMakeRect(w-198+94*i,11,88,30); b.tag=i;
        if (!i) b.keyEquivalent=@"\e";
        [p.contentView addSubview:b];
    }
    [self reflow];
    [window beginSheet:p completionHandler:^(NSModalResponse r){
        if (r==1) commit(self.source);
        self.scroll.documentView=nil; self.scroll=nil;
    }];
    [p makeFirstResponder:self.columns.firstObject];
}
@end
