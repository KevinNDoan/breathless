// Draw in screen points and keep edit values in the same 72 pt/in coordinates
// as TextKit. The scroll view supplies the translation and zoom on both axes.
typedef struct {
    CGFloat start, end;         // sheet edges in ruler coordinates
    CGFloat leading, trailing; // printable edges
    CGFloat scale;
} BLRuleSpan;

typedef struct { CGFloat first, head, tail; } BLRuleIndents;

typedef NS_ENUM(NSInteger, BLRuleHandle) {
    BLNoHandle, BLLeadingMargin, BLTrailingMargin, BLFirstLine, BLParagraphStart,
    BLParagraphEnd, BLTab, BLNewTab
};

// Keep measurement units independent from the screen-space controls.
static const CGFloat rulerThickness = 16;
static NSInteger ruleUnits(void) {
    return MAX(0,MIN(2,[NSUserDefaults.standardUserDefaults integerForKey:@"BLRulerUnit"]));
}
static CGFloat ruleUnit(void) { return (CGFloat[]){72,72/2.54,1}[ruleUnits()]; }
static CGFloat ruleStep(void) { return (CGFloat[]){4.5,72/25.4,1}[ruleUnits()]; }
static NSString *ruleName(void) { return @[@"inches",@"centimeters",@"points"][ruleUnits()]; }
static NSString *ruleNumber(CGFloat points) {
    return [NSString stringWithFormat:@"%.6g", points/ruleUnit()];
}
static NSString *ruleValue(CGFloat points) {
    return [NSString stringWithFormat:@"%@ %@",ruleNumber(points),ruleName()];
}
static void announceMarker(NSView *view, NSString *name, CGFloat points) {
    if (!NSWorkspace.sharedWorkspace.voiceOverEnabled) return;
    NSString *value = [NSString stringWithFormat:@"%@, %@",name,ruleValue(points)];
    NSAccessibilityPostNotificationWithUserInfo(view,NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey:value, NSAccessibilityPriorityKey:@(NSAccessibilityPriorityMedium)});
}

static NSColor *ruleTint(unsigned quiet, unsigned active, CGFloat fraction) {
    if (fraction <= 0) return BLRGB(quiet);
    if (fraction >= 1) return BLRGB(active);
    return [BLRGB(quiet) blendedColorWithFraction:fraction ofColor:BLRGB(active)];
}

@interface BLRuleGuide : NSView
@property BOOL vertical;
@end
@implementation BLRuleGuide
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    NSBezierPath *guide = [NSBezierPath bezierPath];
    [guide setLineDash:(CGFloat[]){4,3} count:2 phase:0];
    [[BLAccent() colorWithAlphaComponent:0.75] setStroke];
    [guide moveToPoint:NSMakePoint(0.5,0.5)];
    [guide lineToPoint:self.vertical ? NSMakePoint(0.5,NSHeight(self.bounds)) : NSMakePoint(NSWidth(self.bounds),0.5)];
    [guide stroke];
}
@end

// The standard Cocoa tab array is a grid of implicit tabs. Don't paint its
// twelve markers as custom stops, or let them catch clicks on a blank ruler.
static NSArray<NSTextTab *> *customStops(NSParagraphStyle *style) {
    if ([style.tabStops isEqual:NSParagraphStyle.defaultParagraphStyle.tabStops]) return @[];
    return style.tabStops ?: @[];
}

static NSTextAlignment stopKind(NSTextTab *tab) {
    return tab.options[NSTabColumnTerminatorsAttributeName] ? NSTextAlignmentNatural : tab.alignment;
}

static CGFloat tailIndent(NSParagraphStyle *style, CGFloat width) {
    return style.tailIndent > 0 ? MIN(width,style.tailIndent) : MAX(0,width+style.tailIndent);
}

// Passing through a magnified clip view can turn a precise stop into
// 8.99999999 pt. Remove roundoff without moving a non-grid paper edge.
static CGFloat ruleDistance(CGFloat delta, CGFloat scale) {
    CGFloat value = delta/scale, snapped = round(value*4)/4;
    return fabs(value-snapped)<1e-6 ? snapped : value;
}

@interface BLDocumentRuler : NSRulerView
@property (nonatomic, weak) BLWritingView *editor;
@property (nonatomic, strong) BLRuleGuide *guide;
@property BLRuleHandle handle;
@property BLRuleSpan activeSpan;
@property CGFloat marker, grabOffset, startPoint;
@property (nonatomic, strong) NSTextTab *selectedTab;
@property BOOL removeTab, dragged;
@property CGFloat pendingGap, gapStart;
@property CGFloat gapDirection;
@property (nonatomic, strong) NSTrackingArea *hoverArea;
@property (nonatomic) CGFloat emphasis;
@property (nonatomic,strong) NSTimer *hoverAnimation;
@property BLRuleHandle hotHandle;
@property CGFloat hotMarker;
- (void)observeEditor:(BLWritingView *)editor;
@end

@implementation BLDocumentRuler

- (void)setAccessoryView:(NSView *)view { (void)view; }
- (BOOL)horizontal { return self.orientation == NSHorizontalRuler; }
- (CGFloat)requiredThickness { return rulerThickness; }
- (BOOL)isFlipped { return YES; }
- (CGFloat)pixel { return 1 / MAX(1,self.window.backingScaleFactor); }

- (void)highlight:(BOOL)active {
    [self.hoverAnimation invalidate];
    CGFloat initial = self.emphasis, target = active ? 1 : 0;
    if (!BLMotionEnabled() || !self.window.visible || initial==target) {
        self.emphasis = target;
        self.needsDisplay = YES;
        return;
    }
    // Only the drawn colors change. Never move the ruler or its hit targets
    // during the transition. A quick re-entry resumes from the current tint.
    CFTimeInterval start = CACurrentMediaTime(), duration = active ? 0.13 : 0.20;
    __weak BLDocumentRuler *ruler = self;
    self.hoverAnimation = [NSTimer timerWithTimeInterval:1.0/60 repeats:YES block:^(NSTimer *timer) {
        CGFloat remaining = MAX(0,1-(CACurrentMediaTime()-start)/duration);
        if (!ruler || !remaining) [timer invalidate];
        ruler.emphasis = target+(initial-target)*remaining*remaining*remaining;
        ruler.needsDisplay = YES;
    }];
    [NSRunLoop.mainRunLoop addTimer:self.hoverAnimation forMode:NSRunLoopCommonModes];
}
- (CGFloat)contrast {
    if (self.handle || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast) return 1;
    return self.emphasis;
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.hoverArea) return;
    self.hoverArea = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
        owner:self userInfo:nil];
    [self addTrackingArea:self.hoverArea];
}

- (void)observeEditor:(BLWritingView *)editor {
    self.editor = editor;
    self.toolTip = self.horizontal ?
        @"Drag the margin boundaries or blue indents. Click to add a tab stop, right-click to choose its type, or drag it off to remove it." :
        @"Drag the top or bottom margin boundary. Hold Option while dragging for precise adjustments.";
    [self refresh:nil];
    NSNotificationCenter *notes = NSNotificationCenter.defaultCenter;
    NSClipView *clip = self.scrollView.contentView;
    clip.postsBoundsChangedNotifications = YES;
    editor.postsFrameChangedNotifications = YES;
    [notes addObserver:self selector:@selector(refresh:) name:NSViewBoundsDidChangeNotification object:clip];
    [notes addObserver:self selector:@selector(refresh:) name:NSViewFrameDidChangeNotification object:editor];
    [notes addObserver:self selector:@selector(refresh:) name:NSTextDidChangeNotification object:editor];
    if (self.horizontal) {
        [notes addObserver:self selector:@selector(refresh:) name:NSTextViewDidChangeSelectionNotification object:editor];
        [notes addObserver:self selector:@selector(refresh:) name:NSTextViewDidChangeTypingAttributesNotification object:editor];
    }
}
- (void)refresh:(NSNotification *)note {
    if (!note) {
        [self setAccessibilityLabel:[NSString stringWithFormat:@"%@ ruler in %@", self.horizontal ? @"Horizontal" : @"Vertical",ruleName()]];
        [self setAccessibilityHelp:@"Use Ruler Settings in the View menu to enter exact positions."];
    }
    self.needsDisplay = YES;
    [self.window invalidateCursorRectsForView:self];
}

- (NSParagraphStyle *)paragraph {
    BLWritingView *editor = self.editor;
    NSUInteger index = editor.selectedRange.location;
    if (index < editor.string.length)
        return [editor.textStorage attribute:NSParagraphStyleAttributeName atIndex:index effectiveRange:NULL] ?: bodyParagraph();
    return editor.currentAttributes[NSParagraphStyleAttributeName] ?: bodyParagraph();
}

- (BLRuleSpan)spanAt:(CGFloat)position {
    BLWritingView *editor = self.editor;
    NSSize sheet = editor.paperSize;
    NSEdgeInsets m = editor.paperMargins;
    CGFloat scale = self.scrollView.magnification;
    NSPoint origin = [self convertPoint:NSZeroPoint fromView:editor];
    if (self.horizontal) {
        CGFloat leading = origin.x + editor.textContainerOrigin.x * scale;
        CGFloat trailing = leading + editor.textContainer.size.width * scale;
        return (BLRuleSpan){leading - (sheet.width ? m.left*scale : 0),
            trailing + (sheet.width ? m.right*scale : 0),leading,trailing,scale};
    }
    if (!sheet.height) {
        CGFloat top = origin.y + editor.textContainerOrigin.y * scale;
        CGFloat end = origin.y + NSHeight(editor.bounds) * scale;
        return (BLRuleSpan){top,end,top,end,scale};
    }
    CGFloat step = (sheet.height + pageGap) * scale;
    CGFloat page = MAX(0,floor((position-origin.y-pageGap*scale)/step));
    CGFloat start = origin.y + pageGap*scale + page*step;
    CGFloat end = start + sheet.height*scale;
    return (BLRuleSpan){start,end,start + m.top*scale,end - m.bottom*scale,scale};
}

- (NSRect)bandFrom:(CGFloat)start to:(CGFloat)end {
    return self.horizontal ? NSMakeRect(start,0,end-start,NSHeight(self.bounds)) :
                             NSMakeRect(0,start,NSWidth(self.bounds),end-start);
}

- (BOOL)highlightHandle:(BLRuleHandle)handle at:(CGFloat)position {
    if (self.handle) return self.handle==handle && fabs(self.marker-position)<0.5;
    return self.hotHandle==handle && fabs(self.hotMarker-position)<0.5;
}

- (BLRuleIndents)indentsIn:(BLRuleSpan)span {
    NSParagraphStyle *p = self.paragraph;
    CGFloat first = span.leading + p.firstLineHeadIndent*span.scale;
    CGFloat head = span.leading + p.headIndent*span.scale;
    CGFloat tail = span.leading + tailIndent(p,self.editor.textContainer.size.width)*span.scale;
    if (self.handle == BLFirstLine) first = self.marker;
    if (self.handle == BLParagraphStart) { first += self.marker-head; head = self.marker; }
    if (self.handle == BLParagraphEnd) tail = self.marker;
    return (BLRuleIndents){first,head,tail};
}

- (void)drawScale:(BLRuleSpan)span {
    CGFloat focus = self.contrast, pixel = self.pixel;
    [ruleTint(0xEBEDF1,0xE1E6EE,focus) setFill];
    NSRectFill([self bandFrom:span.start to:span.end]);
    [ruleTint(0xFAFBFC,0xFFFFFF,focus) setFill];
    NSRectFill([self bandFrom:span.leading to:span.trailing]);
    BOOL horizontal = self.horizontal;
    BLRuleIndents marks = horizontal ? [self indentsIn:span] : (BLRuleIndents){0};
    NSArray *tabs = horizontal ? customStops(self.paragraph) : nil;
    CGFloat limit = horizontal ? NSWidth(self.bounds) : NSHeight(self.bounds);
    NSInteger units = ruleUnits();
    NSInteger major = units == 2 ? 72 : (units == 1 && span.scale<0.85 ? 2 : 1);
    CGFloat spacing = ruleUnit()*major*span.scale;
    NSInteger divisions = units == 1 ? (spacing >= 56 ? 10 : 5) : (spacing >= 144 ? 16 : (spacing >= 64 ? 8 : 4));
    CGFloat step = spacing / divisions;
    NSInteger first = ceil((MAX(0,span.start)-span.leading)/step);
    NSInteger last = floor((MIN(limit,span.end)-span.leading)/step);
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:9*BLInterfaceScale() weight:NSFontWeightRegular],
                             NSForegroundColorAttributeName:ruleTint(0x788392,0x49566A,focus)};
    if (!horizontal && units==2) attrs = @{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:7*BLInterfaceScale() weight:NSFontWeightRegular],NSForegroundColorAttributeName:attrs[NSForegroundColorAttributeName]};
    NSBezierPath *ticks = [NSBezierPath bezierPath];
    ticks.lineWidth = pixel;
    CGFloat edge = rulerThickness-pixel;
    for (NSInteger i=first; i<=last; i++) {
        CGFloat location = floor((span.leading+i*step)/pixel)*pixel+pixel/2;
        BOOL whole = i%divisions == 0;
        if (whole && i != 0 && location > span.start+6 && location < span.end-6 && fabs(location-span.trailing)>6) {
            // An indent or tab can land precisely on a whole-inch number.
            if (horizontal) {
                if (fabs(marks.first-location)<8 || fabs(marks.head-location)<8 || fabs(marks.tail-location)<8) continue;
                if ((self.handle==BLTab || self.handle==BLNewTab) && fabs(self.marker-location)<8) continue;
                BOOL obscured = NO;
                for (NSTextTab *tab in tabs) {
                    if (fabs(span.leading+tab.location*span.scale-location)<8) { obscured = YES; break; }
                }
                if (obscured) continue;
            }
            NSString *label = [NSString stringWithFormat:@"%ld", (long)labs(i/divisions)*major];
            NSSize size = [label sizeWithAttributes:attrs];
            if (!horizontal && size.width > edge-1) continue;
            NSPoint point = horizontal ? NSMakePoint(round(location-size.width/2),floor((edge-size.height)/2)) :
                                         NSMakePoint(floor((edge-size.width)/2),round(location-size.height/2));
            [label drawAtPoint:point withAttributes:attrs];
            continue;
        }
        CGFloat length = whole ? 5 : (i%(divisions/2) == 0 ? 4 : (i%(divisions/4) == 0 ? 3 : 2));
        if (horizontal) {
            [ticks moveToPoint:NSMakePoint(location,edge)];
            [ticks lineToPoint:NSMakePoint(location,edge-length)];
        } else {
            [ticks moveToPoint:NSMakePoint(edge,location)];
            [ticks lineToPoint:NSMakePoint(edge-length,location)];
        }
    }
    [ruleTint(0xB5BDC8,0x8592A4,focus) setStroke];
    [ticks stroke];
    if (self.editor.paperSize.width) {
        for (int i=0; i<2; i++) {
            CGFloat edgePosition = i ? span.trailing : span.leading;
            BOOL active = [self highlightHandle:i ? BLTrailingMargin : BLLeadingMargin at:edgePosition];
            CGFloat pos = floor(edgePosition/pixel)*pixel;
            [(active ? BLAccent() : ruleTint(0xBFC8D2,0x94A3B6,focus)) setFill];
            NSRectFill([self bandFrom:pos to:pos+(active ? 1.5 : pixel)]);
        }
    }
}

- (NSColor *)markerColor:(BOOL)active {
    return active ? BLAccent() : ruleTint(0x6288CA,0x376BC6,self.contrast);
}

- (void)drawTab:(CGFloat)x alignment:(NSTextAlignment)alignment {
    BOOL active = [self highlightHandle:BLTab at:x] || [self highlightHandle:BLNewTab at:x];
    NSBezierPath *tab = [NSBezierPath bezierPath];
    CGFloat right = alignment == NSTextAlignmentRight ? 0 : 3.5;
    CGFloat left = alignment == NSTextAlignmentLeft ? 0 : 3.5;
    [tab moveToPoint:NSMakePoint(x,active ? 7 : 8)];
    [tab lineToPoint:NSMakePoint(x,13)];
    [tab moveToPoint:NSMakePoint(x-left,13)];
    [tab lineToPoint:NSMakePoint(x+right,13)];
    tab.lineWidth = active ? 1.75 : 1.5;
    tab.lineCapStyle = NSLineCapStyleRound;
    [[self markerColor:active] setStroke];
    [tab stroke];
    if (alignment == NSTextAlignmentNatural) {
        [[self markerColor:active] setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x+2,8,2,2)] fill];
    }
}

- (void)drawMarkers:(BLRuleSpan)span {
    NSParagraphStyle *style = self.paragraph;
    CGFloat width = self.editor.textContainer.size.width;
    BLRuleIndents marks = [self indentsIn:span];
    BOOL active = [self highlightHandle:BLFirstLine at:marks.first];
    [[self markerColor:active] setFill];
    CGFloat halfWidth = active ? 5 : 4;
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(marks.first-halfWidth,2,halfWidth*2,active ? 4 : 3)
        xRadius:1.5 yRadius:1.5] fill];
    for (int i=0; i<2; i++) {
        CGFloat x = i ? marks.tail : marks.head;
        active = [self highlightHandle:i ? BLParagraphEnd : BLParagraphStart at:x];
        halfWidth = active ? 4.5 : 3.75;
        [[self markerColor:active] setFill];
        NSBezierPath *shape = [NSBezierPath bezierPath];
        [shape moveToPoint:NSMakePoint(x-halfWidth,active ? 9 : 10)];
        [shape lineToPoint:NSMakePoint(x+halfWidth,active ? 9 : 10)];
        [shape lineToPoint:NSMakePoint(x,14.5)];
        [shape closePath];
        [shape fill];
    }
    for (NSTextTab *tab in customStops(style)) {
        if (self.handle == BLTab && tab.location == self.selectedTab.location) continue;
        if (tab.location <= width) [self drawTab:span.leading+tab.location*span.scale alignment:stopKind(tab)];
    }
    if ((self.handle == BLNewTab || self.handle == BLTab) && !self.removeTab)
        [self drawTab:self.marker alignment:self.selectedTab ? stopKind(self.selectedTab) : NSTextAlignmentLeft];
}

- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [BLRGB(0xF3F4F6) setFill];
    NSRectFill(dirty);
    if (!self.editor || !self.editor.viewport.width) return;
    BLRuleSpan span = [self spanAt:0];
    if (self.horizontal) {
        [self drawScale:span];
        [self drawMarkers:span];
        [self columnHandles:span hit:NSMakePoint(-CGFLOAT_MAX,0)];
    } else {
        CGFloat height = self.editor.paperSize.height;
        if (!height) [self drawScale:span];
        else {
            CGFloat step = (height + pageGap)*span.scale;
            CGFloat bottom = [self convertPoint:NSMakePoint(0,NSHeight(self.editor.bounds)) fromView:self.editor].y;
            for (; span.start < MIN(NSHeight(self.bounds),bottom-1); span = [self spanAt:span.start+step+1])
                [self drawScale:span];
        }
    }
    [lineColor() setFill];
    CGFloat pixel = self.pixel;
    if (self.horizontal) NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-pixel,NSWidth(self.bounds),pixel));
    else NSRectFill(NSMakeRect(NSWidth(self.bounds)-pixel,0,pixel,NSHeight(self.bounds)));
    if (self.handle && !self.removeTab && self.dragged) [self drawMeasurement];
}

- (void)drawMeasurement {
    BLRuleSpan span = self.activeSpan;
    CGFloat value = self.handle == BLLeadingMargin ? self.marker-span.start :
        self.handle == BLTrailingMargin ? span.end-self.marker : self.marker-span.leading;
    NSString *label = [NSString stringWithFormat:@"%.2f%@",value/(ruleUnit()*span.scale),@[@"″",@" cm",@" pt"][ruleUnits()]];
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:9*BLInterfaceScale() weight:NSFontWeightRegular],
                            NSForegroundColorAttributeName:NSColor.whiteColor};
    NSSize size = [label sizeWithAttributes:attrs];
    [NSGraphicsContext saveGraphicsState];
    if (!self.horizontal) {
        NSAffineTransform *t = [NSAffineTransform transform];
        [t translateXBy:0 yBy:NSHeight(self.bounds)];
        [t rotateByDegrees:-90];
        [t concat];
    }
    CGFloat width = self.horizontal ? NSWidth(self.bounds) : NSHeight(self.bounds);
    CGFloat x = self.horizontal ? self.marker : width - self.marker;
    x = x + size.width + 19 < width ? x+10 : x-size.width-18;
    [BLAccent() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x,1,size.width+8,rulerThickness-2) xRadius:4 yRadius:4] fill];
    [label drawAtPoint:NSMakePoint(x+4,floor((rulerThickness-size.height)/2)) withAttributes:attrs];
    [NSGraphicsContext restoreGraphicsState];
}

- (void)resetCursorRects {
    if (!self.editor.editable) return;
    BLRuleSpan span = [self spanAt:0];
    if (self.horizontal) {
        [self addCursorRect:[self bandFrom:span.leading to:span.trailing] cursor:NSCursor.crosshairCursor];
        NSParagraphStyle *p = self.paragraph;
        BLRuleIndents marks = [self indentsIn:span];
        for (NSNumber *n in @[@(marks.first),@(marks.head),@(marks.tail)]) {
            CGFloat x = n.doubleValue;
            [self addCursorRect:[self bandFrom:x-7 to:x+7] cursor:NSCursor.resizeLeftRightCursor];
        }
        for (NSTextTab *tab in customStops(p)) {
            CGFloat x = span.leading + tab.location*span.scale;
            [self addCursorRect:[self bandFrom:x-5 to:x+5] cursor:NSCursor.openHandCursor];
        }
    }
    if (!self.editor.paperSize.width) return;
    NSCursor *cursor = self.horizontal ? NSCursor.resizeLeftRightCursor : NSCursor.resizeUpDownCursor;
    do {
        [self addCursorRect:[self bandFrom:span.leading-7 to:span.leading+7] cursor:cursor];
        [self addCursorRect:[self bandFrom:span.trailing-7 to:span.trailing+7] cursor:cursor];
        if (self.horizontal) break;
        span = [self spanAt:span.end+(pageGap+1)*span.scale];
    } while (span.start < NSHeight(self.bounds));
}

- (NSTextTab *)tabNear:(CGFloat)x span:(BLRuleSpan)span {
    for (NSTextTab *tab in customStops(self.paragraph))
        if (fabs(span.leading+tab.location*span.scale-x) < 5) return tab;
    return nil;
}

// The visual markers are small, but the upper and lower lanes remain easy
// to grab. The center lane and the shaded edge also reach a coincident margin.
- (BLRuleHandle)handleAt:(NSPoint)point span:(BLRuleSpan)span target:(CGFloat *)target {
    CGFloat x = self.horizontal ? point.x : point.y;
    BOOL paper = self.editor.paperSize.width > 0;
    *target = x;
    if (self.horizontal) {
        BLRuleIndents marks = [self indentsIn:span];
        BOOL marginEdge = paper && (x<span.leading-5 || x>span.trailing+5);
        if (!marginEdge) {
            if (point.y<6 && fabs(x-marks.first)<=7) { *target=marks.first; return BLFirstLine; }
            if (point.y>=10 && fabs(x-marks.head)<=7) { *target=marks.head; return BLParagraphStart; }
            if (point.y>=10 && fabs(x-marks.tail)<=7) { *target=marks.tail; return BLParagraphEnd; }
        }
    }
    if (paper) {
        if (fabs(x-span.leading)<=7) { *target=span.leading; return BLLeadingMargin; }
        if (fabs(x-span.trailing)<=7) { *target=span.trailing; return BLTrailingMargin; }
    }
    if (self.horizontal && x>span.leading && x<span.trailing) {
        NSTextTab *tab = [self tabNear:x span:span];
        if (!tab) return BLNewTab;
        *target = span.leading + tab.location*span.scale;
        return BLTab;
    }
    return BLNoHandle;
}
- (void)mouseEntered:(NSEvent *)event {
    [self highlight:YES];
    [self mouseMoved:event];
}
- (void)mouseExited:(NSEvent *)event {
    (void)event;
    self.hotHandle = BLNoHandle;
    [self highlight:NO];
}
- (void)mouseMoved:(NSEvent *)event {
    if (!self.editor.editable || self.handle) return;
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    BLRuleSpan span = [self spanAt:self.horizontal ? point.x : point.y];
    CGFloat marker;
    BLRuleHandle handle = [self handleAt:point span:span target:&marker];
    if (handle == BLNewTab) handle = BLNoHandle;
    if (handle == self.hotHandle && (!handle || self.hotMarker == marker)) return;
    self.hotHandle = handle;
    self.hotMarker = marker;
    self.needsDisplay = YES;
}
// Both edges edit the same physical gap. The editor remains a single
// stream so the handles are proportional guides to the exported columns.
- (CGFloat)columnHandles:(BLRuleSpan)span hit:(NSPoint)point {
    if (!self.horizontal || !self.editor.previewSections) return 0;
    NSArray *v=[self.editor outputLayoutAt:self.editor.paragraphRange.location];
    NSInteger columns=[v[1] integerValue];
    if (columns<2) return 0;
    CGFloat gap=(self.gapDirection ? self.pendingGap : [v[2] doubleValue])*span.scale;
    CGFloat step=(span.trailing-span.leading+gap)/columns;
    BOOL draw=point.x==-CGFLOAT_MAX;
    for (NSInteger i=1;i<columns;i++) {
        CGFloat end=span.leading+step*i;
        if (draw) {
            [[BLRGB(0x537EB1) colorWithAlphaComponent:0.15] setFill];
            NSRectFillUsingOperation(NSMakeRect(end-gap,0,gap,rulerThickness),NSCompositingOperationSourceOver);
            [BLRGB(0x527698) setFill];
            for (NSNumber *x in @[@(end-gap),@(end)]) NSRectFill(NSMakeRect(round(x.doubleValue)-1,2,2,rulerThickness-4));
        } else if (fabs(point.x-end)<=4 || fabs(point.x-end+gap)<=4) {
            self.gapStart=self.pendingGap=[v[2] doubleValue];
            return (CGFloat)columns/(point.x>end-gap/2 ? i : i-columns);
        }
    }
    return 0;
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:event]; return; }
    if (!self.editor.editable) return;
    [self.window makeFirstResponder:self.editor];
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    CGFloat x = self.horizontal ? point.x : point.y;
    BLRuleSpan span = [self spanAt:x];
    self.activeSpan = span;
    self.dragged = self.removeTab = NO;
    self.startPoint = x;
    self.gapDirection=[self columnHandles:span hit:point];
    if (self.gapDirection) { [NSCursor.resizeLeftRightCursor set]; return; }
    CGFloat target;
    self.handle = [self handleAt:point span:span target:&target];
    self.selectedTab = self.handle==BLTab ? [self tabNear:x span:span] : nil;
    if (!self.handle) return;
    self.grabOffset = x-target;
    self.marker = target;
    if (self.handle == BLNewTab) [self moveHandle:point event:event];
    self.needsDisplay = YES;
}

- (void)moveHandle:(NSPoint)point event:(NSEvent *)event {
    BLRuleSpan span = self.activeSpan;
    CGFloat x = (self.horizontal ? point.x : point.y)-self.grabOffset;
    CGFloat increment = event.modifierFlags & NSEventModifierFlagOption ? 0.25 : ruleStep();
    CGFloat unit = increment*span.scale;
    CGFloat min = span.leading, max = span.trailing, base = span.leading;
    switch (self.handle) {
        case BLLeadingMargin:
            base = span.start;
            min = base + minimumMargin*span.scale;
            max = span.trailing-minimumColumn*span.scale;
            break;
        case BLTrailingMargin:
            base = span.end;
            min = span.leading+minimumColumn*span.scale;
            max = base - minimumMargin*span.scale;
            break;
        case BLTab:
        case BLNewTab:
            self.removeTab = point.y < -5 || point.y > NSHeight(self.bounds)+5;
            min += unit;
            max -= unit;
            break;
        case BLParagraphEnd:
            base = span.trailing;
            min += (MAX(self.paragraph.firstLineHeadIndent,self.paragraph.headIndent)+18)*span.scale;
            break;
        case BLParagraphStart:
        case BLFirstLine: {
            NSParagraphStyle *p = self.paragraph;
            max = span.leading + (tailIndent(p,self.editor.textContainer.size.width)-18)*span.scale;
            if (self.handle == BLParagraphStart) {
                CGFloat offset = (p.firstLineHeadIndent-p.headIndent)*span.scale;
                min -= MIN(offset,0);
                max -= MAX(offset,0);
            }
            break;
        }
        default: return;
    }
    self.marker = MIN(max,MAX(min,base+round((x-base)/unit)*unit));
    if (!self.guide) {
        self.guide = [BLRuleGuide new];
        self.guide.vertical = self.horizontal;
        [self.guide setAccessibilityElement:NO];
        [self.scrollView addSubview:self.guide positioned:NSWindowAbove relativeTo:nil];
    }
    NSRect clip = self.scrollView.contentView.frame;
    NSPoint marker = [self convertPoint:NSMakePoint(self.marker,self.marker) toView:self.scrollView];
    self.guide.frame = self.horizontal ? NSMakeRect(floor(marker.x),NSMinY(clip),1,NSHeight(clip)) :
                                       NSMakeRect(NSMinX(clip),floor(marker.y),NSWidth(clip),1);
    self.guide.hidden = self.removeTab;
    self.needsDisplay = YES;
}

- (void)mouseDragged:(NSEvent *)event {
    if (self.gapDirection) {
        CGFloat x=[self convertPoint:event.locationInWindow fromView:nil].x;
        self.pendingGap=MIN(72,MAX(4,round(self.gapStart+self.gapDirection*(x-self.startPoint)/self.activeSpan.scale)));
        self.needsDisplay=YES;
        return;
    }
    if (!self.handle) return;
    self.dragged = YES;
    [self moveHandle:[self convertPoint:event.locationInWindow fromView:nil] event:event];
}

- (void)setTabAt:(CGFloat)position alignment:(NSTextAlignment)alignment removing:(BOOL)remove {
    NSTextTab *selected = self.selectedTab;
    if (remove && !selected) return;
    [self.editor updateParagraph:remove ? @"Remove Tab Stop" : @"Tab Stop" change:^(NSMutableParagraphStyle *p) {
        NSMutableArray *stops = [customStops(p) mutableCopy];
        for (NSTextTab *tab in [stops copy]) {
            if ((selected && fabs(tab.location-selected.location)<0.1) || (!remove && fabs(tab.location-position)<0.1))
                [stops removeObject:tab];
        }
        p.tabStops = stops;
        if (p.defaultTabInterval <= 0) p.defaultTabInterval = 36;
        if (!remove && position > 0) {
            BOOL decimal = alignment == NSTextAlignmentNatural;
            NSDictionary *options = decimal ?
                @{NSTabColumnTerminatorsAttributeName:[NSTextTab columnTerminatorsForLocale:NSLocale.currentLocale]} : @{};
            NSTextTab *tab = [[NSTextTab alloc] initWithTextAlignment:decimal ? NSTextAlignmentRight : alignment
                                                              location:position options:options];
            [p addTabStop:tab];
        }
    }];
    [self refresh:nil];
}

- (void)applyMarker {
    BLRuleSpan span = self.activeSpan;
    CGFloat offset = ruleDistance(self.marker-span.leading,span.scale);
    CGFloat inset = ruleDistance(span.trailing-self.marker,span.scale);
    if (self.handle == BLLeadingMargin || self.handle == BLTrailingMargin) {
        NSEdgeInsets m = self.editor.paperMargins;
        if (self.handle == BLLeadingMargin) {
            CGFloat value = ruleDistance(self.marker-span.start,span.scale);
            if (self.horizontal) m.left = value; else m.top = value;
        } else {
            CGFloat value = ruleDistance(span.end-self.marker,span.scale);
            if (self.horizontal) m.right = value; else m.bottom = value;
        }
        self.editor.paperMargins = m;
    } else if (self.handle == BLTab || self.handle == BLNewTab) {
        [self setTabAt:offset alignment:self.selectedTab ? stopKind(self.selectedTab) : NSTextAlignmentLeft removing:self.removeTab];
    } else {
        BLRuleHandle handle = self.handle;
        [self.editor updateParagraph:@"Paragraph Indent" change:^(NSMutableParagraphStyle *p) {
            if (handle == BLFirstLine) p.firstLineHeadIndent = offset;
            if (handle == BLParagraphStart) {
                p.firstLineHeadIndent = MAX(0,p.firstLineHeadIndent+offset-p.headIndent);
                p.headIndent = offset;
            }
            if (handle == BLParagraphEnd) p.tailIndent = -inset;
        }];
    }
}

- (void)mouseUp:(NSEvent *)event {
    if (self.gapDirection) {
        self.gapDirection=0;
        if (self.pendingGap!=self.gapStart) {
            NSMutableArray *value=[[self.editor outputLayoutAt:self.editor.paragraphRange.location] mutableCopy];
            value[2]=@(self.pendingGap);
            [self.editor setOutputLayout:value range:self.editor.layoutSelection];
        }
        [NSCursor.arrowCursor set];
        [self refresh:nil]; return;
    }
    if (!self.handle) return;
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (self.dragged || fabs((self.horizontal ? point.x : point.y)-self.startPoint) > 1 || self.handle == BLNewTab) {
        [self moveHandle:point event:event];
        [self applyMarker];
    }
    [self.guide removeFromSuperview];
    self.guide = nil;
    self.handle = self.hotHandle = BLNoHandle;
    self.selectedTab = nil;
    [self refresh:nil];
}

- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    if (!self.editor.editable) return;
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    BLRuleSpan span = [self spanAt:point.x];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Ruler"];
    if (self.horizontal && point.x > span.leading && point.x < span.trailing) {
        self.selectedTab = [self tabNear:point.x span:span];
        CGFloat location = self.selectedTab ? self.selectedTab.location :
            MAX(ruleStep(),MIN(self.editor.textContainer.size.width-ruleStep(),round((point.x-span.leading)/(ruleStep()*span.scale))*ruleStep()));
        for (NSNumber *key in @[@(NSTextAlignmentLeft),@(NSTextAlignmentCenter),@(NSTextAlignmentRight),@(NSTextAlignmentNatural)]) {
            NSString *label = key.integerValue == NSTextAlignmentLeft ? @"Left tab stop" :
                key.integerValue == NSTextAlignmentRight ? @"Right tab stop" :
                key.integerValue == NSTextAlignmentCenter ? @"Center tab stop" : @"Decimal tab stop";
            NSMenuItem *item = [menu addItemWithTitle:label action:@selector(chooseTab:) keyEquivalent:@""];
            item.target = self;
            item.tag = key.integerValue;
            item.representedObject = @(location);
            if (self.selectedTab && stopKind(self.selectedTab) == key.integerValue) item.state = NSControlStateValueOn;
        }
        if (self.selectedTab) {
            NSMenuItem *item = [menu addItemWithTitle:@"Remove tab stop" action:@selector(chooseTab:) keyEquivalent:@""];
            item.target = self;
            item.tag = -1;
        }
    }
    if (self.horizontal && customStops(self.paragraph).count)
        [menu addItemWithTitle:@"Clear tab stops" action:@selector(clearTabs:) keyEquivalent:@""].target = self;
    if (self.editor.paperSize.width) {
        if (menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Reset margins" action:@selector(clearMargins:) keyEquivalent:@""].target = self;
    }
    if (menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Ruler Settings" action:nil keyEquivalent:@""].submenu = self.editor.measurementMenu;
    [BLGlassMenu show:menu at:point inView:self];
}
- (void)clearTabs:(id)sender {
    (void)sender;
    [self.editor updateParagraph:@"Clear Tab Stops" change:^(NSMutableParagraphStyle *p) {
        p.tabStops = @[]; p.defaultTabInterval = 36;
    }];
    [self refresh:nil];
}
- (void)clearMargins:(id)sender {
    (void)sender;
    self.editor.paperMargins = defaultMargins;
}
- (void)chooseTab:(NSMenuItem *)item {
    [self setTabAt:[item.representedObject doubleValue] alignment:item.tag removing:item.tag<0];
    self.selectedTab = nil;
}
@end

@implementation BLWritingView (DocumentRulers)
- (NSMenu *)measurementMenu {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Ruler Settings"];
    for (NSString *name in @[@"Inches", @"Centimeters", @"Points"]) {
        NSInteger index = menu.numberOfItems;
        NSMenuItem *item = [menu addItemWithTitle:name action:@selector(setRulerUnits:) keyEquivalent:@""];
        item.target = self;
        item.tag = index;
        item.state = index == ruleUnits() ? NSControlStateValueOn : NSControlStateValueOff;
    }
    if (!self.editable) return menu;
    [menu addItem:NSMenuItem.separatorItem];
    NSEdgeInsets m = self.paperMargins;
    NSParagraphStyle *p = self.currentAttributes[NSParagraphStyleAttributeName] ?: bodyParagraph();
    CGFloat width = self.textContainer.size.width;
    NSArray *titles = @[@"Left margin",@"Right margin",@"Top margin",@"Bottom margin",
                        @"First line indent",@"Left indent",@"Right indent",@"Add tab stop"];
    CGFloat measures[] = {m.left,m.right,m.top,m.bottom,p.firstLineHeadIndent,p.headIndent,width-tailIndent(p,width),36};
    for (NSInteger index=self.paperSize.width ? 0 : 4;index<8;index++) {
        if (index == 7 || (index == 4 && self.paperSize.width)) [menu addItem:NSMenuItem.separatorItem];
        NSString *name = titles[index];
        NSString *label = index == 7 ? @"Add tab stop…" : [NSString stringWithFormat:@"%@ · %@…",name,ruleValue(measures[index])];
        NSMenuItem *item = [menu addItemWithTitle:label action:@selector(editMeasurement:) keyEquivalent:@""];
        item.target = self;
        item.tag = index;
        item.representedObject = @[name,@(measures[index])];
    }
    for (NSTextTab *stop in customStops(p)) {
        NSString *label = [NSString stringWithFormat:@"Tab stop · %@…",ruleValue(stop.location)];
        NSMenuItem *item = [menu addItemWithTitle:label action:@selector(editMeasurement:) keyEquivalent:@""];
        item.target = self;
        item.tag = 8;
        item.representedObject = @[@"Tab stop",@(stop.location),stop];
    }
    return menu;
}
- (void)setRulerUnits:(NSMenuItem *)sender {
    [NSUserDefaults.standardUserDefaults setInteger:sender.tag forKey:@"BLRulerUnit"];
    for (id ruler in @[self.enclosingScrollView.horizontalRulerView ?: NSNull.null,
                      self.enclosingScrollView.verticalRulerView ?: NSNull.null])
        if ([ruler isKindOfClass:BLDocumentRuler.class]) [(BLDocumentRuler *)ruler refresh:nil];
}
- (BOOL)applyMeasurement:(CGFloat)value kind:(NSInteger)kind previous:(NSTextTab *)stop {
    if (!self.editable || value < 0 || !isfinite(value)) return NO;
    if (kind < 4) {
        if (value < minimumMargin || !self.paperSize.width) return NO;
        NSEdgeInsets m = self.paperMargins;
        switch (kind) {
            case 0: m.left = value; break;
            case 1: m.right = value; break;
            case 2: m.top = value; break;
            case 3: m.bottom = value; break;
        }
        if (m.left+m.right > self.paperSize.width-minimumColumn ||
            m.top+m.bottom > self.paperSize.height-minimumColumn) return NO;
        self.paperMargins = m;
        return YES;
    }
    CGFloat width = self.textContainer.size.width;
    NSParagraphStyle *current = self.currentAttributes[NSParagraphStyleAttributeName] ?: bodyParagraph();
    CGFloat tail = tailIndent(current,width);
    if ((kind==4 && value>tail-18) || (kind==5 &&
        (value+MIN(0,current.firstLineHeadIndent-current.headIndent)<0 ||
         value+MAX(0,current.firstLineHeadIndent-current.headIndent)>tail-18)) ||
        (kind==6 && value>width-18-MAX(current.firstLineHeadIndent,current.headIndent)) ||
        (kind>=7 && (value>=width || (!value && !stop)))) return NO;
    [self updateParagraph:kind>=7 ? @"Tab Stop" : @"Paragraph Indent" change:^(NSMutableParagraphStyle *p) {
        if (kind == 4) p.firstLineHeadIndent = value;
        if (kind == 5) {
            p.firstLineHeadIndent = MAX(0,value+p.firstLineHeadIndent-p.headIndent);
            p.headIndent = value;
        }
        if (kind == 6) p.tailIndent = -value;
        if (kind >= 7) {
            NSMutableArray *tabs = [customStops(p) mutableCopy];
            for (NSTextTab *tab in [tabs copy])
                if ((stop && fabs(tab.location-stop.location)<0.01) || fabs(tab.location-value)<0.01)
                    [tabs removeObject:tab];
            p.tabStops = tabs;
            if (p.defaultTabInterval<=0) p.defaultTabInterval=36;
            if (value) [p addTabStop:[[NSTextTab alloc] initWithTextAlignment:stop ? stop.alignment : NSTextAlignmentLeft
                                                                  location:value options:stop.options ?: @{}]];
        }
    }];
    return YES;
}
- (void)editMeasurement:(NSMenuItem *)sender {
    NSArray *data = sender.representedObject;
    NSString *name = data[0];
    CGFloat unit = ruleUnit();
    NSInteger kind = sender.tag;
    NSString *hint = [NSString stringWithFormat:@"Enter a distance in %@.%@",ruleName(),kind==8 ? @" Set it to 0 to remove this stop." : @""];
    BLTextPromptWithAction(self.window,name,hint,ruleNumber([data[1] doubleValue]),@"Apply",^(NSString *input) {
        NSScanner *s = [NSScanner scannerWithString:[input stringByReplacingOccurrencesOfString:@"," withString:@"."]];
        double n;
        if (![s scanDouble:&n] || !s.isAtEnd || ![self applyMeasurement:n*unit kind:kind previous:kind==8 ? data[2] : nil]) {
            NSBeep();
            return;
        }
        announceMarker(self,name,n*unit);
    });
}

- (BOOL)documentRulersVisible {
    return self.enclosingScrollView.rulersVisible &&
        [self.enclosingScrollView.horizontalRulerView isKindOfClass:BLDocumentRuler.class];
}
- (void)setDocumentRulersVisible:(BOOL)visible {
    NSScrollView *scroll = self.enclosingScrollView;
    if (!scroll || visible == self.documentRulersVisible) return;
    if (visible && ![scroll.horizontalRulerView isKindOfClass:BLDocumentRuler.class]) {
        self.usesRuler = NO;
        BLDocumentRuler *horizontal = [[BLDocumentRuler alloc] initWithScrollView:scroll orientation:NSHorizontalRuler];
        BLDocumentRuler *vertical = [[BLDocumentRuler alloc] initWithScrollView:scroll orientation:NSVerticalRuler];
        scroll.horizontalRulerView = horizontal;
        scroll.verticalRulerView = vertical;
        scroll.hasHorizontalRuler = scroll.hasVerticalRuler = YES;
        [horizontal observeEditor:self];
        [vertical observeEditor:self];
    }
    // Replacing NSTextView's default container resets the ruler flags. Fit
    // the page first, then tile again after AppKit installs the insets.
    [self fitDocumentToSize:scroll.contentView.bounds.size];
    scroll.rulersVisible = visible;
    [scroll tile];
    [self fitDocumentToSize:scroll.contentView.bounds.size];
    [self syncCaret];
}
@end
