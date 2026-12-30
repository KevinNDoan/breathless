// Use the PDF view's own page transform. The rectangle is the visible
// intersection of the viewport and the page, including horizontal panning.
static const CGFloat BLThumbStep=136;
@interface BLThumbList : NSView
@property (weak) PDFView *pdf;
@property (strong) NSCache<NSNumber *,NSImage *> *cache;
- (NSRect)viewport:(PDFPage *)page thumbnail:(NSRect)box;
@end
@implementation BLThumbList
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (NSRect)viewport:(PDFPage *)page thumbnail:(NSRect)box {
    PDFView *v=self.pdf;
    NSRect screen=[v convertRect:[page boundsForBox:v.displayBox] fromPage:page];
    NSRect visible=NSIntersectionRect(v.visibleRect,screen);
    if (NSIsEmptyRect(visible)) return NSZeroRect;
    CGFloat sx=box.size.width/screen.size.width,sy=box.size.height/screen.size.height;
    CGFloat y=v.isFlipped ? NSMinY(visible)-NSMinY(screen) : NSMaxY(screen)-NSMaxY(visible);
    return NSMakeRect(NSMinX(box)+sx*(NSMinX(visible)-NSMinX(screen)),NSMinY(box)+sy*y,sx*visible.size.width,sy*visible.size.height);
}
- (void)drawRect:(NSRect)dirty {
    [sidebarColor() setFill]; NSRectFill(dirty);
    NSUInteger first=MAX(0,floor(NSMinY(dirty)/BLThumbStep));
    NSUInteger end=MIN(self.pdf.document.pageCount,ceil(NSMaxY(dirty)/BLThumbStep));
    NSUInteger current=previewPage(self.pdf);
    for (NSUInteger i=first;i<end;i++) {
        PDFPage *page=[self.pdf.document pageAtIndex:i];
        NSImage *image=[self.cache objectForKey:@(i)];
        if (!image) {
            image=[page thumbnailOfSize:NSMakeSize(160,196) forBox:self.pdf.displayBox];
            if (image) [self.cache setObject:image forKey:@(i)];
        }
        if (!image || NSIsEmptyRect((NSRect){NSZeroPoint,image.size})) continue;
        CGFloat scale=MIN(80/image.size.width,98/image.size.height);
        CGFloat w=image.size.width*scale,h=image.size.height*scale,y=i*BLThumbStep;
        NSRect rect=NSMakeRect(round((NSWidth(self.bounds)-w)/2),y+10+(98-h)/2,w,h);
        [image drawInRect:rect fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
        [lineColor() setStroke]; [NSBezierPath strokeRect:rect];
        NSRect hover=[self viewport:page thumbnail:rect];
        if (!NSIsEmptyRect(hover)) {
            [[BLAccent() colorWithAlphaComponent:.10] setFill]; NSRectFillUsingOperation(hover,NSCompositingOperationSourceOver);
            [BLAccent() setStroke]; NSBezierPath *outline=[NSBezierPath bezierPathWithRect:hover]; outline.lineWidth=1.5; [outline stroke];
        }
        NSString *title=page.label ?: @(i+1).stringValue;
        NSDictionary *attrs=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular],
                              NSForegroundColorAttributeName:i==current ? BLAccent() : muted()};
        [title drawAtPoint:NSMakePoint(floor((NSWidth(self.bounds)-[title sizeWithAttributes:attrs].width)/2),y+114) withAttributes:attrs];
    }
}
- (void)mouseDown:(NSEvent *)event {
    NSInteger row=floor([self convertPoint:event.locationInWindow fromView:nil].y/BLThumbStep);
    if (row<0 || row>=(NSInteger)self.pdf.document.pageCount) return;
    [self.window makeFirstResponder:self];
    [self.pdf goToPage:[self.pdf.document pageAtIndex:row]];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode==126) [self.pdf goToPreviousPage:nil];
    else if (event.keyCode==125) [self.pdf goToNextPage:nil];
    else [super keyDown:event];
}
@end

@interface BLTeXPageStrip : NSScrollView
@property (nonatomic,weak) PDFView *PDFView;
@property (strong) BLThumbList *list;
@property (weak) NSClipView *observed;
@end
@implementation BLTeXPageStrip
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    self.hasVerticalScroller=YES; self.autohidesScrollers=YES; self.scrollerStyle=NSScrollerStyleOverlay;
    self.list=[[BLThumbList alloc] initWithFrame:self.bounds]; self.list.autoresizingMask=NSViewWidthSizable;
    self.documentView=self.list; self.backgroundColor=sidebarColor();
    [self.list setAccessibilityElement:YES]; [self.list setAccessibilityRole:NSAccessibilityGroupRole];
    [self.list setAccessibilityLabel:@"PDF pages. Use the arrow keys to change page."];
    return self;
}
- (void)redrawStrip:(NSNotification *)note { (void)note; self.list.needsDisplay=YES; }
- (void)follow:(NSNotification *)note {
    (void)note;
    if (!self.PDFView.document.pageCount) return;
    NSUInteger i=previewPage(self.PDFView);
    [self.list setAccessibilityValue:[NSString stringWithFormat:@"Page %lu of %lu",i+1,self.PDFView.document.pageCount]];
    [self.list scrollRectToVisible:NSMakeRect(0,BLThumbStep*i,NSWidth(self.list.bounds),BLThumbStep)];
    self.list.needsDisplay=YES;
}
- (void)refreshDocument:(NSNotification *)note {
    NSNotificationCenter *nc=NSNotificationCenter.defaultCenter;
    if (self.observed) [nc removeObserver:self name:NSViewBoundsDidChangeNotification object:self.observed];
    self.observed=self.PDFView.documentView.enclosingScrollView.contentView;
    if (self.observed) {
        self.observed.postsBoundsChangedNotifications=YES;
        [nc addObserver:self selector:@selector(redrawStrip:) name:NSViewBoundsDidChangeNotification object:self.observed];
    }
    self.list.cache=[NSCache new]; self.list.cache.countLimit=32;
    self.list.frame=NSMakeRect(0,0,NSWidth(self.bounds),BLThumbStep*self.PDFView.document.pageCount);
    [self follow:note];
}
- (void)setPDFView:(PDFView *)pdf {
    NSNotificationCenter *nc=NSNotificationCenter.defaultCenter;
    for (NSString *name in @[PDFViewDocumentChangedNotification,PDFViewPageChangedNotification,PDFViewScaleChangedNotification])
        [nc removeObserver:self name:name object:_PDFView];
    _PDFView=pdf; self.list.pdf=pdf;
    if (pdf) {
        [nc addObserver:self selector:@selector(refreshDocument:) name:PDFViewDocumentChangedNotification object:pdf];
        [nc addObserver:self selector:@selector(follow:) name:PDFViewPageChangedNotification object:pdf];
        [nc addObserver:self selector:@selector(redrawStrip:) name:PDFViewScaleChangedNotification object:pdf];
    }
    [self refreshDocument:nil];
}
@end
