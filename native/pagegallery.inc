// One bounded, per-document cache. Each rendered page remembers the end of
// the source range that produced it. TextKit tells us the earliest affected
// character before reflow, so earlier page revisions can stay resident.
@interface BLThumbnailCache : NSObject
@property (nonatomic,strong) NSCache<NSNumber *,NSImage *> *images;
@property (nonatomic,strong) NSMutableDictionary<NSNumber *,NSNumber *> *ends;
@property (nonatomic,copy) NSDictionary *geometry,*running;
@property NSUInteger count,revision;
@end
@implementation BLThumbnailCache
- (instancetype)initWithStorage:(NSTextStorage *)text {
    if (!(self=[super init])) return nil;
    self.images=[NSCache new]; self.images.totalCostLimit=24*1024*1024; self.images.countLimit=120;
    self.ends=[NSMutableDictionary dictionary];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(change:) name:NSTextStorageDidProcessEditingNotification object:text];
    return self;
}
- (void)clear {
    [self.images removeAllObjects]; [self.ends removeAllObjects]; self.revision++;
}
- (void)change:(NSNotification *)note {
    NSTextStorage *text=note.object;
    NSUInteger index=MIN(text.editedRange.location,text.length);
    if (index) index=[text.string paragraphRangeForRange:NSMakeRange(index,0)].location;
    if (index && [text attribute:@"BLKeepNext" atIndex:index-1 effectiveRange:NULL])
        index=[text.string paragraphRangeForRange:NSMakeRange(index-1,0)].location;
    self.revision++;
    for (NSNumber *page in self.ends.allKeys) {
        if (self.ends[page].unsignedIntegerValue<index && [self.images objectForKey:page]) continue;
        [self.images removeObjectForKey:page]; [self.ends removeObjectForKey:page];
    }
}
- (void)prepare:(BLWritingView *)editor pages:(NSUInteger)count {
    NSDictionary *geometry=editor.paperAttributes;
    NSDictionary *running=editor.running ?: @{};
    if (![self.geometry isEqual:geometry] || ![running isEqual:self.running] || (self.count!=count && running.count))
        [self clear];
    self.count=count; self.geometry=geometry; self.running=running;
}
- (NSImage *)thumbnail:(NSUInteger)page layout:(BLPrintedPages *)print {
    if (!page || page>print.pages.pageCount) return nil;
    NSImage *ready=[self.images objectForKey:@(page)];
    if (ready) return ready;
    NSRect rect=[print rectForPage:page];
    if (NSIsEmptyRect(rect)) return nil;
    NSUInteger revision=self.revision;
    CGFloat scale=MIN(240/NSWidth(rect),440/NSHeight(rect));
    NSInteger width=MAX(1,ceil(NSWidth(rect)*scale)),height=MAX(1,ceil(NSHeight(rect)*scale));
    NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    if (!rep) return nil;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(0,0,width,height));
    NSAffineTransform *t=[NSAffineTransform transform];
    [t translateXBy:0 yBy:height];
    [t scaleXBy:scale yBy:-scale];
    [t translateXBy:0 yBy:-rect.origin.y];
    [t concat];
    [print drawRect:rect];
    [NSGraphicsContext restoreGraphicsState];
    NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(width,height)];
    [image addRepresentation:rep];
    if (self.revision==revision) {
        NSLayoutManager *layout=print.pages.layoutManager;
        NSRect body=NSMakeRect(0,NSMinY(rect),print.pages.size.width,print.pages.printableHeight);
        NSRange glyphs=[layout glyphRangeForBoundingRect:body inTextContainer:print.pages];
        NSRange characters=[layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
        self.ends[@(page)]=@(characters.length ? NSMaxRange(characters) : print.content.length);
        [self.images setObject:image forKey:@(page) cost:width*height*4];
    }
    return image;
}
@end

// Draw only visible sheets. Selecting one never changes the text selection.
@interface BLPageGallery : NSView
@property (nonatomic,strong) BLPrintedPages *printed;
@property (nonatomic,weak) BLWritingView *editor;
@property (nonatomic,weak) NSPopover *popover;
@property NSSize paper;
@property NSInteger current;
@property CGFloat scale,gutter;
@property BOOL facing,cover;
@end
@implementation BLPageGallery
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (CGFloat)rowHeight { return ceil(self.paper.height*self.scale)+34; }
- (NSRect)frameForPage:(NSInteger)page {
    NSInteger slot=page-1+(self.cover && self.facing);
    CGFloat w=floor(self.paper.width*self.scale);
    return NSMakeRect(10+(self.facing ? slot%2*(w+5) : 0),
        8+self.rowHeight*(self.facing ? slot/2 : slot),w,w*self.paper.height/self.paper.width);
}
- (NSString *)warningForPage:(NSUInteger)page {
    BLPageContainer *flow=self.printed.pages;
    NSLayoutManager *layout=flow.layoutManager;
    NSRect source=NSMakeRect(0,(page-1)*(flow.sheetHeight+pageGap),flow.size.width,flow.printableHeight);
    NSRange glyphs=[layout glyphRangeForBoundingRect:source inTextContainer:flow];
    CGFloat end=NSMinY(source),gap=0;
    for (NSUInteger i=glyphs.location;i<NSMaxRange(glyphs);) {
        NSRange line;
        NSRect r=[layout lineFragmentUsedRectForGlyphAtIndex:i effectiveRange:&line];
        if (NSMaxRange(line)<=i) break;
        i=NSMaxRange(line);
        if (NSMinY(r)<NSMinY(source)) continue;
        gap=MAX(gap,NSMinY(r)-end);
        end=NSMaxY(r);
    }
    return gap>=40 ? @"Wide gap" : end-NSMinY(source)<.35*NSHeight(source) ? @"Sparse" : nil;
}
- (void)drawRect:(NSRect)dirty {
    [BLRGB(0xF1F2F4) setFill]; NSRectFill(dirty);
    NSUInteger cols=self.facing ? 2 : 1;
    NSUInteger first=MAX(0,floor(NSMinY(dirty)/self.rowHeight)*cols);
    NSUInteger last=MIN(self.printed.pages.pageCount,ceil(NSMaxY(dirty)/self.rowHeight)*cols+1);
    for (NSUInteger page=MAX(1,first);page<=last;page++) {
        NSRect tile=[self frameForPage:page];
        [NSColor.whiteColor setFill]; NSRectFill(tile);
        NSImage *preview=self.facing ? nil : [self.editor.pageCache thumbnail:page layout:self.printed];
        if (preview) {
            [preview drawInRect:tile fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
        } else {
        [NSGraphicsContext saveGraphicsState]; NSRectClip(tile);
        NSAffineTransform *t=[NSAffineTransform transform];
        [t translateXBy:tile.origin.x yBy:tile.origin.y];
        CGFloat z=NSWidth(tile)/self.paper.width;
        [t scaleBy:z];
        NSRect src=[self.printed rectForPage:page];
        CGFloat dx=self.facing && !(page%2) ? self.printed.margins.right-self.printed.margins.left : 0;
        if (self.facing) dx+=(page%2 ? 1 : -1)*self.gutter;
        [t translateXBy:dx yBy:-src.origin.y];
        [t concat];
        [self.printed drawRect:src];
        [NSGraphicsContext restoreGraphicsState];
        }
        BOOL active=(NSInteger)page==self.current;
        [(active ? BLAccent() : lineColor()) setStroke];
        NSBezierPath *outline=[NSBezierPath bezierPathWithRect:tile];
        outline.lineWidth=active ? 1.6 : 0.75;
        [outline stroke];
        NSString *flag=[self warningForPage:page];
        NSString *label=flag ? [NSString stringWithFormat:@"%lu · %@",page,flag] : @(page).stringValue;
        if (flag) {
            [BLRGB(0xD8892B) setFill];
            NSRectFill(NSMakeRect(NSMinX(tile)+1,NSMinY(tile)+1,NSWidth(tile)-2,2));
        }
        NSDictionary *attrs=@{NSFontAttributeName:[NSFont systemFontOfSize:11*BLInterfaceScale()],NSForegroundColorAttributeName:active ? BLAccent() : muted()};
        [label drawAtPoint:NSMakePoint(NSMidX(tile)-[label sizeWithAttributes:attrs].width/2,NSMaxY(tile)+5) withAttributes:attrs];
    }
}
- (void)visit:(NSInteger)page {
    if (page<1 || page>(NSInteger)self.printed.pages.pageCount) return;
    self.current=page;
    self.needsDisplay=YES;
    [self scrollRectToVisible:NSInsetRect([self frameForPage:page],-3,-4)];
    NSPoint origin=self.editor.visibleRect.origin;
    origin.y=(page-1)*(self.paper.height+pageGap);
    [self.editor scrollPoint:origin];
    [self setAccessibilityValue:[NSString stringWithFormat:@"Page %ld of %lu",page,self.printed.pages.pageCount]];
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    NSInteger row=MAX(0,floor(p.y/self.rowHeight));
    NSInteger page=self.facing ? 2*row+(p.x>=NSMidX(self.bounds))+1-self.cover : row+1;
    if (page>0 && NSPointInRect(p,[self frameForPage:page])) [self visit:page];
}
- (void)keyDown:(NSEvent *)event {
    unichar key=event.charactersIgnoringModifiers.length ? [event.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (key==NSUpArrowFunctionKey || key==NSLeftArrowFunctionKey) [self visit:self.current-1];
    else if (key==NSDownArrowFunctionKey || key==NSRightArrowFunctionKey) [self visit:self.current+1];
    else if (key=='\e' || key=='\r') [self.popover performClose:nil];
    else [super keyDown:event];
}
@end

