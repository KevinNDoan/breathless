#import "planning.h"
#import "appearance.h"
#import "counts.h"
#import "glass.h"
#import <QuartzCore/QuartzCore.h>

static NSString *const dragType = @"com.breathless.binder-section";

static NSString *swatchKey(BLPart *p, BLPlanner *plan) {
    NSString *label=p.data[@"label"] ?: @"";
    NSString *status=p.data[@"status"] ?: @"";
    NSString *override=plan.palette[[@"label:" stringByAppendingString:label]] ?: plan.palette[[@"status:" stringByAppendingString:status]];
    return override ?: label;
}
static NSColor *labelColor(BLPart *p, BLPlanner *plan) {
    NSDictionary *colors = @{@"Red":@0xD57471,@"Orange":@0xDC9752,@"Yellow":@0xD6B65E,
        @"Green":@0x63A48C,@"Blue":@0x6898CF,@"Purple":@0x987ABC,@"Pink":@0xDD85A5,
        @"Idea":@0xD6B65E,@"Notes":@0xDC9752,@"Chapter":@0x6898CF,
        @"Character":@0x987ABC,@"Location":@0x63A48C,@"Research":@0xD57471};
    NSNumber *c = colors[swatchKey(p,plan)];
    return c ? BLRGB(c.unsignedIntValue) : p.folder ? BLRGB(0x7DADDC) : BLRGB(0x9DAAC1);
}

// Shape follows the resolved swatch (including custom Scrivener mappings).
// The status glyph stays independent so an overridden label cannot hide it.
static BOOL patternedReview(void) {
    return [NSUserDefaults.standardUserDefaults boolForKey:@"BLReviewPatterns"];
}
static NSString *reviewDetails(BLPart *part) {
    NSMutableArray *fields=[NSMutableArray array];
    for (NSString *key in @[@"label",@"status"]) if ([part.data[key] length])
        [fields addObject:[NSString stringWithFormat:@"%@  %@",key.capitalizedString,part.data[key]]];
    return [fields componentsJoinedByString:@"  ·  "];
}
static NSString *reviewShape(BLPart *part,BLPlanner *plan) {
    if (![part.data[@"label"] length] && ![part.data[@"status"] length]) return @"";
    NSDictionary *shapes=@{@"Red":@"✚",@"Orange":@"■",@"Yellow":@"★",@"Green":@"▲",
        @"Blue":@"◆",@"Purple":@"●",@"Pink":@"◇",@"Idea":@"★",@"Notes":@"■",
        @"Chapter":@"◆",@"Character":@"●",@"Location":@"▲",@"Research":@"✚"};
    NSString *key=swatchKey(part,plan);
    if (shapes[key]) return shapes[key];
    return key.length ? [[key substringWithRange:[key rangeOfComposedCharacterSequenceAtIndex:0]] uppercaseString] : @"";
}
static NSString *reviewStatus(BLPart *part) {
    NSString *status=part.data[@"status"];
    if (!status.length) return @"";
    NSDictionary *stages=@{@"to do":@"○",@"first draft":@"1",@"revised draft":@"2",@"final draft":@"3",@"done":@"✓"};
    return stages[status.lowercaseString] ?: [[status substringWithRange:[status rangeOfComposedCharacterSequenceAtIndex:0]] uppercaseString];
}
static NSString *reviewKey(BLPart *part,BLPlanner *plan) {
    if (!patternedReview() || part.role) return @"";
    return [reviewShape(part,plan) stringByAppendingString:reviewStatus(part)];
}

static NSTextField *caption(NSString *text, CGFloat point, NSColor *color) {
    NSTextField *f = [NSTextField labelWithString:text ?: @""];
    f.font = [NSFont systemFontOfSize:point];
    f.lineBreakMode = NSLineBreakByTruncatingTail;
    f.textColor = color;
    return f;
}

@interface BLPaperRow : NSTableRowView
@end
@implementation BLPaperRow
- (void)drawSelectionInRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    (void)dirty;
    [BLRGB(0xDFE8F6) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,5,1) xRadius:5 yRadius:5] fill];
}
@end

// Resolve the destination while hovering, then apply it exactly once on
// drop. A cancelled drag never changes a label, binder order or position.
@interface BLDrop : NSObject
@property (nonatomic,strong) BLPart *folder;
@property (nonatomic,copy) NSString *label;
@property NSInteger index;
@property NSRect indicator;
@property BOOL freeform;
@end
@implementation BLDrop
@end

@interface BLPlanner () <NSOutlineViewDelegate, NSOutlineViewDataSource>
@property (nonatomic,strong) NSScrollView *scroll;
@property (nonatomic,strong,readwrite) NSOutlineView *outline;
@property (nonatomic,strong) NSView *board;
@property (nonatomic,strong) NSArray<BLPart *> *items;
@property (nonatomic,strong) BLPart *chosen;
@property (nonatomic,strong) BLPart *displayedFolder;
@property (nonatomic,strong) BLDrop *pending;
@property BOOL flat, updating;
- (void)arrange;
- (void)press:(BLPart *)part open:(BOOL)open;
- (NSArray<BLPart *> *)draggedParts:(id<NSDraggingInfo>)info;
- (BOOL)validateParts:(NSArray<BLPart *> *)parts drop:(BLDrop *)drop info:(id<NSDraggingInfo>)info;
- (BOOL)commitDrop:(BLDrop *)drop parts:(NSArray<BLPart *> *)parts;
- (BLDrop *)boardDrop:(BLPart *)part point:(NSPoint)location offset:(NSPoint)offset;
- (BOOL)commitDrop:(BLDrop *)drop part:(BLPart *)part;
- (void)context:(NSEvent *)event part:(BLPart *)part;
@end

@interface BLTreeView : NSOutlineView
@property (nonatomic,weak) BLPlanner *planner;
@end
@implementation BLTreeView
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)e {
    NSInteger row = [self rowAtPoint:[self convertPoint:e.locationInWindow fromView:nil]];
    [self.planner context:e part:row < 0 ? nil : [self itemAtRow:row]];
}
- (void)mouseDown:(NSEvent *)e {
    if (e.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:e]; else [super mouseDown:e];
}
- (void)keyDown:(NSEvent *)e {
    if (e.keyCode==36 && self.selectedRow >= 0) [self.planner press:[self itemAtRow:self.selectedRow] open:YES];
    else [super keyDown:e];
}
@end

@interface BLBoard : NSView
@property (nonatomic,weak) BLPlanner *planner;
@end
@interface BLCard : NSView <NSDraggingSource>
@property (nonatomic,weak) BLPlanner *planner;
@property (nonatomic,strong) BLPart *part;
@property (nonatomic,copy) NSString *footerText;
@property (nonatomic,strong) NSTrackingArea *area;
@property NSPoint start;
@property BOOL dragging, hover;
@end

@implementation BLBoard
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [self.window makeFirstResponder:self];
}
- (void)keyDown:(NSEvent *)event {
    NSArray *items = self.planner.items;
    if (event.keyCode==36 && [items containsObject:self.planner.chosen]) {
        [self.planner press:self.planner.chosen open:YES]; return;
    }
    if (event.keyCode<123 || event.keyCode>126 || !items.count) { [super keyDown:event]; return; }
    BLCard *selected = nil, *nearest = nil;
    for (BLCard *card in self.subviews) if (card.part == self.planner.chosen) selected=card;
    CGFloat best=CGFLOAT_MAX;
    for (BLCard *card in self.subviews) {
        if (!selected) { nearest=card; break; }
        CGFloat dx=NSMidX(card.frame)-NSMidX(selected.frame), dy=NSMidY(card.frame)-NSMidY(selected.frame);
        CGFloat distance=event.keyCode==123 ? -dx : event.keyCode==124 ? dx : event.keyCode==125 ? dy : -dy;
        if (distance<=0) continue;
        CGFloat score=distance+3*fabs(event.keyCode<125 ? dy : dx);
        if (score<best) { nearest=card; best=score; }
    }
    if (nearest) { [nearest scrollRectToVisible:nearest.bounds]; [self.planner press:nearest.part open:NO]; }
}
- (void)rightMouseDown:(NSEvent *)e { [self.planner context:e part:nil]; }
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info { return [self draggingUpdated:info]; }
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
    NSArray *parts=[self.planner draggedParts:info];
    BLPart *part=parts.firstObject;
    NSPoint p=[self convertPoint:info.draggingLocation fromView:nil];
    NSPoint offset=[info.draggingSource isKindOfClass:BLCard.class] ? [(BLCard *)info.draggingSource start] : NSMakePoint(50,20);
    BLDrop *drop=part ? [self.planner boardDrop:part point:p offset:offset] : nil;
    self.planner.pending=[self.planner validateParts:parts drop:drop info:info] ? drop : nil;
    self.needsDisplay=YES;
    if (NSApp.currentEvent) [self autoscroll:NSApp.currentEvent];
    return self.planner.pending ? NSDragOperationMove : NSDragOperationNone;
}
- (void)draggingExited:(id<NSDraggingInfo>)info {
    (void)info;
    self.planner.pending=nil; self.needsDisplay=YES;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    [self draggingUpdated:info];
    BLDrop *drop=self.planner.pending;
    [self draggingExited:info];
    return [self.planner commitDrop:drop parts:[self.planner draggedParts:info]];
}
- (void)draggingEnded:(id<NSDraggingInfo>)info { [self draggingExited:info]; }
- (void)drawRect:(NSRect)dirty {
    NSRectClip(self.bounds);
    [BLRGB(0xF3F0EB) setFill]; NSRectFill(dirty);
    if (self.planner.cardLayout == 2) {
        NSMutableSet *seen = [NSMutableSet set];
        for (BLCard *card in self.subviews) {
            NSString *label = card.part.data[@"label"];
            if (!label.length) label = @"No label";
            if ([seen containsObject:label]) continue;
            [seen addObject:label];
            CGFloat y=NSMinY(card.frame)-21;
            [labelColor(card.part,self.planner) setFill];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(18,y+4,7,7)] fill];
            NSString *shape=patternedReview() ? reviewShape(card.part,self.planner) : nil;
            if (shape.length) label=[NSString stringWithFormat:@"%@  %@",shape,label];
            [label drawAtPoint:NSMakePoint(31,y) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12],
                NSForegroundColorAttributeName:BLRGB(0x52504A)}];
        }
    }
    if (self.planner.cardLayout==0) for (BLCard *card in self.subviews) {
        if (![self.planner.dividers containsObject:card.part.uid]) continue;
        [BLRGB(0xB5AFA6) setFill];
        NSRectFill(NSMakeRect(15,NSMinY(card.frame)-13,MAX(1,NSWidth(self.bounds)-30),1));
    }
    if (self.planner.pending) {
        NSRect r=self.planner.pending.indicator;
        NSBezierPath *shape=[NSBezierPath bezierPathWithRoundedRect:r xRadius:NSWidth(r)>8 ? 9 : 1.5 yRadius:NSWidth(r)>8 ? 9 : 1.5];
        [[BLAccent() colorWithAlphaComponent:self.planner.pending.freeform ? 0.09 : 1] setFill];
        [shape fill];
        if (self.planner.pending.freeform) { [BLAccent() setStroke]; shape.lineWidth=1.5; [shape stroke]; }
    } else if (!self.planner.items.count) {
        [@"Use + to add a scene" drawAtPoint:NSMakePoint(24,28)
            withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13],NSForegroundColorAttributeName:muted()}];
    }
}
@end

@implementation BLCard
- (BOOL)isFlipped { return YES; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSString *)accessibilityLabel {
    NSString *details=reviewDetails(self.part);
    return [NSString stringWithFormat:@"%@, %@%@",self.part.title,self.part.data[@"synopsis"] ?: @"",
        details.length ? [@", " stringByAppendingString:details] : @""];
}
- (BOOL)accessibilityPerformPress { [self.planner press:self.part open:YES]; return YES; }
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.area) [self removeTrackingArea:self.area];
    self.area = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingInVisibleRect |
        NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow owner:self userInfo:nil];
    [self addTrackingArea:self.area];
}
- (void)mouseEntered:(NSEvent *)event { (void)event; self.hover=YES; self.needsDisplay=YES; }
- (void)mouseExited:(NSEvent *)event { (void)event; self.hover=NO; self.needsDisplay=YES; }
- (NSString *)footerText {
    // Don't recount every chapter on each pointer move or drag update.
    if (!_footerText) {
        NSUInteger count=0;
        for (BLPart *part in self.part.subtree) if (!part.asset) count+=BLTextCount(part.body,0);
        _footerText=self.part.asset ? [self.part.data[@"extension"] uppercaseString] :
            [NSString stringWithFormat:@"%lu %@",(unsigned long)count,count==1 ? @"word" : @"words"];
    }
    return _footerText;
}
- (void)drawRect:(NSRect)rect {
    NSRectClip(self.bounds);
    (void)rect;
    NSRect b = self.bounds;
    CGFloat w=NSWidth(b);
    NSBezierPath *path = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(b,1,1) xRadius:7 yRadius:7];
    [NSColor.whiteColor setFill]; [path fill];
    BOOL selected = self.part == self.planner.chosen;
    [(selected ? BLAccent() : self.hover ? BLRGB(0x8CA5C9) : BLRGB(0xDAD7D1)) setStroke];
    path.lineWidth = selected ? 1.7 : 1;
    [path stroke];
    [labelColor(self.part,self.planner) setFill];
    if (self.part.folder) {
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(11,14,14,11) xRadius:2 yRadius:2] fill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(11,12,7,6) xRadius:2 yRadius:2] fill];
    } else [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(13,15,9,9) xRadius:4.5 yRadius:4.5] fill];
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSString *cue=reviewKey(self.part,self.planner);
    CGFloat extra=cue.length && w>=100 ? 29 : 0;
    if (extra) [cue drawInRect:NSMakeRect(29,11,27,18) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12],
        NSParagraphStyleAttributeName:style,NSForegroundColorAttributeName:ink()}];
    [self.part.title drawInRect:NSMakeRect(29+extra,10,MAX(0,w-40-extra),20) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:14],
        NSParagraphStyleAttributeName:style, NSForegroundColorAttributeName:ink()}];
    [lineColor() setFill]; NSRectFill(NSMakeRect(2,36,w-4,1));
    NSString *summary = self.part.data[@"synopsis"];
    if (!summary.length) summary = self.part.body;
    if (!summary.length) summary = self.part.folder ? [NSString stringWithFormat:@"%ld %@",(long)self.part.children.count,
        self.part.children.count==1 ? @"section" : @"sections"] : @"";
    if (summary.length>512) summary=[summary substringWithRange:[summary rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,512)]];
    style.lineSpacing = 2;
    style.lineBreakMode = NSLineBreakByWordWrapping;
    [summary drawWithRect:NSMakeRect(13,47,w-26,NSHeight(b)-78) options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingTruncatesLastVisibleLine
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13], NSForegroundColorAttributeName:BLRGB(0x495366),NSParagraphStyleAttributeName:style} context:nil];
    style.lineBreakMode=NSLineBreakByTruncatingTail;
    NSDictionary *footer=@{NSFontAttributeName:[NSFont systemFontOfSize:11],NSForegroundColorAttributeName:muted(),NSParagraphStyleAttributeName:style};
    NSString *words=self.footerText;
    CGFloat wordWidth=[words sizeWithAttributes:footer].width;
    NSString *state=self.part.data[@"status"];
    if (cue.length && [self.part.data[@"label"] length]) state=state.length ?
        [NSString stringWithFormat:@"%@ · %@",self.part.data[@"label"],state] : self.part.data[@"label"];
    [state drawInRect:NSMakeRect(13,NSHeight(b)-24,MAX(0,w-36-wordWidth),16) withAttributes:footer];
    if (w>=wordWidth+28) [words drawAtPoint:NSMakePoint(w-14-wordWidth,NSHeight(b)-24) withAttributes:footer];
}
- (void)rightMouseDown:(NSEvent *)e { [self.planner context:e part:self.part]; }
- (void)mouseDown:(NSEvent *)e {
    if (e.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:e]; return; }
    [self.window makeFirstResponder:self.superview];
    self.start = [self convertPoint:e.locationInWindow fromView:nil];
    [self.planner press:self.part open:e.clickCount==2];
}
- (void)mouseDragged:(NSEvent *)e {
    if (self.planner.readOnly || self.part.role || self.planner.flat || self.dragging) return;
    NSPoint point = [self convertPoint:e.locationInWindow fromView:nil];
    if (hypot(point.x-self.start.x,point.y-self.start.y)<4) return;
    NSPasteboardItem *item=[NSPasteboardItem new];
    [item setString:self.part.uid forType:dragType];
    NSDraggingItem *drag=[[NSDraggingItem alloc] initWithPasteboardWriter:item];
    NSBitmapImageRep *bitmap=[self bitmapImageRepForCachingDisplayInRect:self.bounds];
    [self cacheDisplayInRect:self.bounds toBitmapImageRep:bitmap];
    NSImage *image=[[NSImage alloc] initWithSize:self.bounds.size];
    [image addRepresentation:bitmap];
    [drag setDraggingFrame:self.bounds contents:image];
    self.dragging = YES;
    self.alphaValue = 0.36;
    [self beginDraggingSessionWithItems:@[drag] event:e source:self];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session;
    return context==NSDraggingContextWithinApplication ? NSDragOperationMove : NSDragOperationNone;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    (void)session; (void)point; (void)operation;
    self.dragging = NO;
    self.alphaValue = 1;
}
@end

@implementation BLPlanner
- (BOOL)isFlipped { return YES; }
- (instancetype)initWithMode:(BLPlanMode)mode {
    if (!(self = [super initWithFrame:NSZeroRect])) return nil;
    _mode = mode;
    _column = @"status";
    self.scroll = [NSScrollView new];
    self.scroll.hasVerticalScroller = YES;
    self.scroll.hasHorizontalScroller = mode != BLTree;
    self.scroll.autohidesScrollers = YES;
    self.scroll.drawsBackground = NO;
    [self addSubview:self.scroll];
    if (mode==BLCards) {
        BLBoard *board = [BLBoard new]; board.planner = self;
        [board registerForDraggedTypes:@[dragType]];
        self.scroll.minMagnification=.05; self.scroll.maxMagnification=2;
        self.board = board;
        self.scroll.documentView = board;
    } else {
        BLTreeView *tree = [BLTreeView new];
        tree.planner = self;
        tree.headerView = nil;
        tree.backgroundColor = NSColor.clearColor;
        tree.style = NSTableViewStylePlain;
        tree.indentationPerLevel = 14;
        tree.rowHeight = mode==BLTree ? 26 : 48;
        tree.intercellSpacing = NSMakeSize(0,0);
        tree.allowsEmptySelection = YES;
        tree.allowsMultipleSelection=YES;
        tree.draggingDestinationFeedbackStyle=NSTableViewDraggingDestinationFeedbackStyleGap;
        tree.focusRingType = NSFocusRingTypeNone;
        tree.usesAlternatingRowBackgroundColors = mode==BLTable;
        NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:@"title"];
        col.minWidth = 65;
        [tree addTableColumn:col];
        tree.outlineTableColumn = col;
        [tree registerForDraggedTypes:@[dragType]];
        [tree setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
        tree.dataSource = self; tree.delegate = self;
        tree.target = self; tree.doubleAction = @selector(open:);
        self.outline = tree;
        [tree setAccessibilityLabel:mode==BLTree ? @"Binder" : @"Outliner"];
        self.scroll.documentView = tree;
    }
    return self;
}
- (void)drawRect:(NSRect)rect {
    NSRectClip(self.bounds);
    [(self.mode == BLTree ? BLRGB(0xF8F9FB) : pageColor()) setFill]; NSRectFill(rect);
    if (self.mode!=BLTable) return;
    CGFloat w=NSWidth(self.bounds);
    [sidebarColor() setFill]; NSRectFill(NSMakeRect(0,0,w,28));
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:11], NSForegroundColorAttributeName:muted()};
    [@"Title & synopsis" drawAtPoint:NSMakePoint(20,7) withAttributes:attrs];
    if (w>=420) [self.column.capitalizedString drawAtPoint:NSMakePoint(w-206,7) withAttributes:attrs];
    if (w>=260) [@"Words" drawAtPoint:NSMakePoint(w-65,7) withAttributes:attrs];
}
- (void)layout {
    [super layout];
    CGFloat top = self.mode==BLTable ? 28 : 0;
    self.scroll.frame = NSMakeRect(0,top,NSWidth(self.bounds),MAX(0,NSHeight(self.bounds)-top));
    if (self.mode==BLCards) [self arrange];
    else {
        CGFloat width = self.scroll.contentSize.width;
        if (width>0 && fabs(width-self.outline.outlineTableColumn.width)>0.5) {
            self.outline.outlineTableColumn.width = width;
            [self.outline reloadData];
        }
    }
}
- (NSView *)focusTarget { return self.outline ?: self.scroll.documentView; }
- (NSDictionary *)viewState {
    NSPoint origin=self.scroll.documentVisibleRect.origin;
    return @{@"x":@(origin.x),@"y":@(origin.y),@"magnification":@(self.scroll.magnification)};
}
- (void)restoreViewState:(NSDictionary *)state {
    if (![state isKindOfClass:NSDictionary.class]) return;
    for (NSString *key in @[@"magnification",@"x",@"y"]) if (![state[key] isKindOfClass:NSNumber.class]) return;
    if (self.mode==BLCards) self.scroll.magnification=MAX(.05,MIN(2,[state[@"magnification"] doubleValue]));
    [self.scroll.documentView scrollPoint:NSMakePoint([state[@"x"] doubleValue],[state[@"y"] doubleValue])];
}
- (NSRect)cardFrame:(BLPart *)part {
    for (BLCard *card in self.board.subviews) if (card.part==part) return card.frame;
    return NSZeroRect;
}
- (BOOL)placeCard:(BLPart *)part at:(NSPoint)position {
    if (self.mode!=BLCards || self.cardLayout!=1 || part.parent!=self.displayedFolder ||
        NSIsEmptyRect([self cardFrame:part]) || !isfinite(position.x) || !isfinite(position.y) ||
        position.x<0 || position.y<0 || position.x>20000 || position.y>20000) return NO;
    BLDrop *drop=[self boardDrop:part point:position offset:NSZeroPoint];
    if (![self commitDrop:drop part:part]) return NO;
    [self arrange];
    [self.board scrollRectToVisible:[self cardFrame:part]];
    return YES;
}
- (void)resetBoard { self.scroll.magnification=1; [self arrange]; }
- (void)fitBoard {
    if (self.mode!=BLCards) return;
    self.scroll.magnification=1;
    [self arrange];
    NSSize s=self.scroll.contentSize, board=self.board.bounds.size;
    self.scroll.magnification=MAX(self.scroll.minMagnification, MIN(1,MIN(s.width/MAX(1,board.width),s.height/MAX(1,board.height))));
    [self.board scrollPoint:NSZeroPoint];
}
- (void)arrange {
    NSSize s=self.scroll.contentSize;
    if (s.width < 25) return;
    CGFloat pitch=self.cardDensity<0 ? 175 : self.cardDensity>0 ? 285 : 225;
    CGFloat height=self.cardDensity<0 ? 119 : self.cardDensity>0 ? 204 : 155;
    NSInteger columns=MAX(1,floor((s.width-14)/pitch));
    CGFloat w=MIN(310,floor((s.width-14)/columns)-14);
    CGFloat right=s.width,bottom=s.height;
    NSMutableDictionary *lanes = [NSMutableDictionary dictionary];
    NSInteger i=0, breaks=0;
    for (NSView *v in self.board.subviews) if ([v isKindOfClass:BLCard.class]) {
        BLCard *card = (BLCard *)v;
        if (!self.cardLayout && [self.dividers containsObject:card.part.uid]) {
            if (i%columns) i+=columns-i%columns;
            breaks++;
        }
        CGFloat x=14+(i%columns)*(w+14),y=16+(i/columns)*(height+15)+breaks*12;
        if (self.cardLayout==1 && card.part.data[@"cardX"]) {
            x=MAX(0,MIN(20000,[card.part.data[@"cardX"] doubleValue]));
            y=MAX(0,MIN(20000,[card.part.data[@"cardY"] doubleValue]));
        } else if (self.cardLayout==2) {
            NSString *key = card.part.data[@"label"] ?: @"";
            if (!lanes[key]) lanes[key] = [@[@(lanes.count),@0] mutableCopy];
            NSMutableArray *lane=lanes[key]; x=14+[lane[1] integerValue]*(w+14); y=33+[lane[0] integerValue]*(height+39);
            lane[1]=@([lane[1] integerValue]+1);
        }
        if (!card.dragging) card.frame = NSMakeRect(x,y,MAX(1,w),height);
        right=MAX(right,x+w+14); bottom=MAX(bottom,y+height+14); i++;
    }
    [self.board setFrameSize:NSMakeSize(right,bottom)];
    self.board.needsDisplay=YES;
}
- (void)show:(NSArray *)parts select:(BLPart *)part flat:(BOOL)flat {
    self.updating=YES;
    BOOL reset = !self.items || flat != self.flat || self.items.firstObject != parts.firstObject;
    self.items=parts.copy; self.flat=flat;
    self.displayedFolder = self.items.firstObject.parent ?: (part.folder ? part : nil);
    if (self.mode==BLCards) {
        self.board.subviews = @[];
        for (BLPart *p in parts) {
            BLCard *card = [BLCard new]; card.part=p; card.planner=self;
            card.toolTip=reviewDetails(p);
            [self.board addSubview:card];
        }
        [self arrange]; self.board.needsDisplay=YES;
    } else {
        [self.outline reloadData];
        if (!flat && (reset || self.mode==BLTable)) {
            if (self.mode==BLTable) [self.outline expandItem:nil expandChildren:YES];
            else [self.outline expandItem:parts.firstObject expandChildren:YES];
        }
    }
    [self select:part];
    self.updating=NO;
}
- (void)select:(BLPart *)part {
    self.chosen=part;
    if (self.mode==BLCards) {
        for (NSView *card in self.board.subviews) card.needsDisplay=YES;
        return;
    }
    BOOL busy=self.updating; self.updating=YES;
    if (!self.flat && self.mode==BLTree) {
        NSMutableArray *parents=[NSMutableArray array];
        for (BLPart *p=part.parent;p.parent;p=p.parent) [parents insertObject:p atIndex:0];
        for (BLPart *p in parents) [self.outline expandItem:p];
    }
    NSInteger index = part ? [self.outline rowForItem:part] : -1;
    if (index>=0) {
        [self.outline selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
        [self.outline scrollRowToVisible:index];
    } else [self.outline deselectAll:nil];
    self.updating=busy;
}
- (void)refreshReviewPatterns {
    if (self.board) {
        self.board.needsDisplay=YES;
        for (NSView *card in self.board.subviews) card.needsDisplay=YES;
    } else if (self.outline.numberOfRows>0) {
        [self.outline reloadDataForRowIndexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0,self.outline.numberOfRows)]
            columnIndexes:[NSIndexSet indexSetWithIndex:0]];
    }
}
- (void)refresh:(BLPart *)part {
    if (self.mode==BLCards) {
        for (BLCard *card in self.board.subviews) {
            card.footerText=nil; card.toolTip=reviewDetails(card.part);
            card.needsDisplay=YES;
        }
        [self arrange];
    } else {
        self.updating=YES;
        for (BLPart *p=part;p;p=self.showCounts ? p.parent : nil)
            if ([self.outline rowForItem:p]>=0) [self.outline reloadItem:p];
        self.updating=NO;
    }
}
- (void)press:(BLPart *)part open:(BOOL)open {
    if (!part || self.updating) return;
    self.chosen=part;
    if (self.mode==BLCards) [self select:part];
    if (self.activate) self.activate(part,open);
}
- (void)open:(id)sender {
    (void)sender;
    if (self.outline.clickedRow>=0) [self press:[self.outline itemAtRow:self.outline.clickedRow] open:YES];
}
- (void)context:(NSEvent *)event part:(BLPart *)part {
    if (part && self.chosen!=part) [self press:part open:NO];
    if (self.commands) [BLGlassMenu show:self.commands(part) at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
- (BOOL)canMove:(BLPart *)part into:(BLPart *)folder {
    if (!part || part.role || !part.parent || self.readOnly || self.flat || !folder.folder || !folder.parent) return NO;
    BLPart *source=part, *target=folder;
    while (source.parent) source=source.parent;
    while (target.parent) target=target.parent;
    if (source!=target) return NO;
    for (BLPart *child in part.subtree)
        if (child==folder || folder.level+1+child.level-part.level>32) return NO;
    return YES;
}

- (BOOL)commitDrop:(BLDrop *)drop part:(BLPart *)part {
    BOOL changed=[self applyDrop:drop part:part];
    if (changed && self.moved) self.moved(part);
    return changed;
}
- (BOOL)applyDrop:(BLDrop *)drop part:(BLPart *)part {
    if (!drop || ![self canMove:part into:drop.folder]) return NO;
    BLPart *previous=part.parent;
    BOOL deleted=part.discarded;
    // A freeform card move changes only its coordinates, never draft order.
    BOOL moved=!(drop.freeform && previous==drop.folder) && [part moveTo:drop.folder at:drop.index];
    if (!moved && previous!=drop.folder) return NO;
    if (!deleted && part.discarded) part.data[@"previous"]=previous.uid;
    else if (deleted && !part.discarded) [part.data removeObjectForKey:@"previous"];
    if (drop.freeform) {
        part.data[@"cardX"]=@(NSMinX(drop.indicator)); part.data[@"cardY"]=@(NSMinY(drop.indicator));
        moved=YES;
    } else if (previous!=drop.folder) {
        [part.data removeObjectsForKeys:@[@"cardX",@"cardY"]];
    }
    if (drop.label && ![drop.label isEqual:(part.data[@"label"] ?: @"")]) {
        part.data[@"label"]=drop.label; moved=YES;
    }
    return moved;
}

- (BLDrop *)boardDrop:(BLPart *)part point:(NSPoint)location offset:(NSPoint)offset {
    if (![self canMove:part into:self.displayedFolder]) return nil;
    BLDrop *drop=[BLDrop new];
    drop.folder=self.displayedFolder;
    drop.index=drop.folder.children.count;
    NSSize cardSize=self.board.subviews.count ? self.board.subviews.firstObject.frame.size :
        NSMakeSize(MIN(310,MAX(1,NSWidth(self.bounds)-28)),155);
    if (self.cardLayout==1) {
        // Keep the grabbed point under the cursor, including after scrolling.
        drop.indicator=NSMakeRect(MIN(20000,MAX(0,location.x-offset.x)),MIN(20000,MAX(0,location.y-offset.y)),
            cardSize.width,cardSize.height);
        drop.freeform=YES;
        return drop;
    }
    BLCard *nearest=nil;
    CGFloat best=CGFLOAT_MAX, lastY=0;
    for (BLCard *card in self.board.subviews) {
        NSRect frame=card.frame;
        lastY=MAX(lastY,NSMaxY(frame));
        // The center of a folder means "inside". The edges still offer
        // positions on either side of the folder in the current sequence.
        if (card.part.folder && NSPointInRect(location,NSInsetRect(frame,NSWidth(frame)*0.2,9))) {
            if (![self canMove:part into:card.part]) return nil;
            drop.folder=card.part; drop.index=-1; drop.indicator=NSInsetRect(frame,-2,-2);
            return drop;
        }
        CGFloat score=fabs(location.y-NSMidY(frame))*50000+fabs(location.x-NSMidX(frame));
        if (score<best) { nearest=card; best=score; }
    }
    if (!nearest) {
        drop.indicator=NSMakeRect(7,16,3,cardSize.height);
        return drop;
    }
    if (self.cardLayout==2) drop.label=nearest.part.data[@"label"] ?: @"";
    else if (location.y>lastY+7) nearest=self.board.subviews.lastObject;
    BOOL after=location.x>=NSMidX(nearest.frame) || location.y>lastY+7;
    NSUInteger index=[drop.folder.children indexOfObjectIdenticalTo:nearest.part];
    if (index==NSNotFound) return nil;
    drop.index=index+(after ? 1 : 0);
    CGFloat edge=after ? NSMaxX(nearest.frame)+5 : NSMinX(nearest.frame)-8;
    drop.indicator=NSMakeRect(edge,NSMinY(nearest.frame)+2,3,NSHeight(nearest.frame)-4);
    return drop;
}
- (NSInteger)outlineView:(NSOutlineView *)v numberOfChildrenOfItem:(BLPart *)item {
    (void)v; return item ? item.children.count : self.items.count;
}
- (id)outlineView:(NSOutlineView *)v child:(NSInteger)i ofItem:(BLPart *)item {
    (void)v; return item ? item.children[i] : self.items[i];
}
- (BOOL)outlineView:(NSOutlineView *)v isItemExpandable:(BLPart *)item {
    (void)v; return !self.flat && item.children.count>0;
}
- (NSTableRowView *)outlineView:(NSOutlineView *)v rowViewForItem:(id)item {
    (void)v;(void)item; return [BLPaperRow new];
}
- (NSView *)outlineView:(NSOutlineView *)v viewForTableColumn:(NSTableColumn *)column item:(BLPart *)part {
    (void)column;
    BOOL table=self.mode==BLTable;
    CGFloat w=MAX(45,NSWidth(v.bounds)-(self.flat ? 1 : [v levelForItem:part]+1)*v.indentationPerLevel-10);
    NSTableCellView *cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,w,v.rowHeight)];
    NSImage *image = [[NSImage imageWithSystemSymbolName:part.icon accessibilityDescription:nil] imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:13 weight:NSFontWeightRegular]];
    cell.imageView = [NSImageView imageViewWithImage:image];
    cell.imageView.contentTintColor = part.role ? BLRGB(0x637DA0) : labelColor(part,self);
    cell.imageView.frame = NSMakeRect(1,table ? 23 : 4,17,18);
    [cell addSubview:cell.imageView];
    BOOL meta = table && NSWidth(v.bounds)>=420, number=table && NSWidth(v.bounds)>=260;
    CGFloat room = MAX(16,w-26-(meta ? 206 : number ? 68 : 0));
    if (!table && self.showCounts && !part.asset && w>=115) {
        NSUInteger words=0,characters=0;
        BOOL chars=[part.data[@"targetUnit"] boolValue];
        for (BLPart *p in part.subtree) if (!p.asset) {
            words+=BLTextCount(p.body,0);
            if (chars) characters+=BLTextCount(p.body,1);
        }
        NSInteger target=[part.data[@"target"] integerValue];
        BOOL bar=self.showProgress && target>0;
        NSTextField *count=caption([NSNumberFormatter localizedStringFromNumber:@(words) numberStyle:NSNumberFormatterDecimalStyle],11,muted());
        count.alignment=NSTextAlignmentRight;
        count.frame=NSMakeRect(w-54,bar ? 8 : 5,49,15);
        count.autoresizingMask=NSViewMinXMargin;
        count.toolTip=[NSString stringWithFormat:@"%lu words",words];
        [cell addSubview:count]; room=MAX(16,room-55);
        if (bar) {
            NSProgressIndicator *meter=[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(w-46,2,41,5)];
            meter.indeterminate=NO; meter.controlSize=NSControlSizeMini;
            meter.maxValue=target; meter.doubleValue=MIN((double)target,chars?characters:words);
            meter.toolTip=[NSString stringWithFormat:@"%lu of %ld %@",chars?characters:words,target,chars?@"characters":@"words"];
            [meter setAccessibilityLabel:meter.toolTip]; meter.autoresizingMask=NSViewMinXMargin;
            [cell addSubview:meter];
        }
    }
    NSString *details=reviewDetails(part), *cue=reviewKey(part,self);
    CGFloat extra=cue.length && room>=54 ? 28 : 0;
    if (extra) {
        NSTextField *mark=caption(cue,12,ink());
        mark.identifier=@"reviewCue"; mark.toolTip=details; [mark setAccessibilityLabel:details];
        mark.frame=NSMakeRect(22,table ? 23 : 4,27,18);
        [cell addSubview:mark];
    }
    cell.textField = caption(part.title,13,ink());
    if (details.length) {
        cell.toolTip=details;
        [cell.textField setAccessibilityLabel:[NSString stringWithFormat:@"%@, %@",part.title,details]];
    }
    cell.textField.frame = NSMakeRect(23+extra,table ? 23 : 4,room-extra,18);
    cell.textField.autoresizingMask=NSViewWidthSizable;
    [cell addSubview:cell.textField];
    if (table) {
        NSTextField *snippet = caption([part.data[@"synopsis"] length] ? part.data[@"synopsis"] : part.body,12,muted());
        snippet.frame=NSMakeRect(23,5,room,17); [cell addSubview:snippet];
        if (meta) {
            NSTextField *value = caption(part.data[self.column],12,muted());
            value.frame=NSMakeRect(w-196,15,124,18); [cell addSubview:value];
        }
        if (number) {
            NSUInteger words=0;
            for (BLPart *p in part.subtree) if (!p.asset) words+=BLTextCount(p.body,0);
            NSTextField *count = caption(part.asset ? @"—" : @(words).stringValue,12,muted());
            count.frame=NSMakeRect(w-55,15,54,18); [cell addSubview:count];
        }
    }
    return cell;
}
- (void)outlineViewSelectionDidChange:(NSNotification *)note {
    (void)note;
    if (self.outline.numberOfSelectedRows==1) [self press:[self.outline itemAtRow:self.outline.selectedRow] open:NO];
}
- (id<NSPasteboardWriting>)outlineView:(NSOutlineView *)view pasteboardWriterForItem:(BLPart *)part {
    (void)view;
    if (self.readOnly || part.role || self.flat) return nil;
    NSPasteboardItem *item=[NSPasteboardItem new];
    [item setString:part.uid forType:dragType]; return item;
}
// Resolve all pasteboard IDs in binder order. Dropping a folder carries its
// descendants once, even when an expanded range selected them as well.
- (NSArray<BLPart *> *)draggedParts:(id<NSDraggingInfo>)info {
    NSView *source=info.draggingSource;
    if (self.readOnly || self.flat || ![source isKindOfClass:NSView.class] || source.window!=self.window) return @[];
    if ([source isKindOfClass:BLCard.class]) {
        BLCard *card=(BLCard *)source;
        return card.planner.readOnly || card.planner.flat || !card.part ? @[] : @[card.part];
    }
    if (![source isKindOfClass:BLTreeView.class]) return @[];
    BLPlanner *planner=((BLTreeView *)source).planner;
    if (planner.readOnly || planner.flat) return @[];
    NSPasteboard *board=info.draggingPasteboard;
    NSArray *writers=[board respondsToSelector:@selector(pasteboardItems)] ? board.pasteboardItems : board ? @[board] : @[];
    NSMutableSet *ids=[NSMutableSet set];
    for (NSPasteboardItem *item in writers) {
        NSString *key=[item stringForType:dragType];
        if (!key.length) return @[];
        [ids addObject:key];
    }
    NSMutableArray *parts=[NSMutableArray array];
    NSUInteger found=0;
    for (BLPart *node in planner.items) for (BLPart *part in node.subtree) {
        if (![ids containsObject:part.uid]) continue;
        found++;
        BOOL nested=NO;
        for (BLPart *parent=part.parent;parent;parent=parent.parent)
            if ([ids containsObject:parent.uid]) { nested=YES; break; }
        if (!nested) [parts addObject:part];
    }
    return found==ids.count ? parts : @[];
}
- (BOOL)validateParts:(NSArray<BLPart *> *)parts drop:(BLDrop *)drop info:(id<NSDraggingInfo>)info {
    BOOL valid=drop && parts.count;
    for (BLPart *part in parts) if (![self canMove:part into:drop.folder]) { valid=NO; break; }
    if ([info respondsToSelector:@selector(setNumberOfValidItemsForDrop:)])
        info.numberOfValidItemsForDrop=valid ? parts.count : 0;
    return valid;
}
- (BOOL)commitDrop:(BLDrop *)drop parts:(NSArray<BLPart *> *)parts {
    if (![self validateParts:parts drop:drop info:nil]) return NO;
    if (parts.count==1) return [self commitDrop:drop part:parts.firstObject];
    // Anchor the insertion gap on the first unselected successor. Its index
    // shifts as earlier siblings move, including for noncontiguous selections.
    NSArray *children=drop.folder.children;
    BLPart *next=nil;
    NSUInteger at=drop.index<0 ? children.count : (NSUInteger)drop.index;
    NSSet *selected=[NSSet setWithArray:parts];
    while (at<children.count) {
        if (![selected containsObject:children[at]]) { next=children[at]; break; }
        at++;
    }
    BOOL changed=NO;
    NSPoint origin=drop.indicator.origin;
    NSUInteger n=0;
    for (BLPart *part in parts) {
        drop.index=next ? (NSInteger)[children indexOfObjectIdenticalTo:next] : -1;
        if (drop.freeform) drop.indicator=NSMakeRect(MIN(20000,origin.x+24*n),MIN(20000,origin.y+24*n),
            NSWidth(drop.indicator),NSHeight(drop.indicator));
        changed|=[self applyDrop:drop part:part];
        n++;
    }
    if (changed && self.moved) self.moved(parts.firstObject);
    return changed;
}

- (BLDrop *)treeDrop:(BLPart *)part item:(BLPart *)item index:(NSInteger)i point:(NSPoint)point {
    BLDrop *drop=[BLDrop new];
    drop.folder=item ?: self.displayedFolder;
    drop.index=i;
    if (!item && self.mode==BLTree) {
        // The binder root only holds the permanent groups. Blank space below
        // Trash means "move to end", never an accidental deletion.
        if (i>=0 && (NSUInteger)i<self.items.count) {
            drop.folder=self.items[MAX(0,i-1)];
            drop.index=i==0 ? 0 : (NSInteger)drop.folder.children.count;
        } else {
            drop.folder=part.discarded ? self.items.firstObject : part.parent;
            drop.index=drop.folder.children.count;
        }
    } else if (item && !item.folder) {
        NSInteger row=[self.outline rowForItem:item];
        if (row<0) return nil;
        NSRect frame=[self.outline rectOfRow:row];
        drop.folder=item.parent;
        drop.index=[item.parent.children indexOfObjectIdenticalTo:item]+(point.y>=NSMidY(frame) ? 1 : 0);
    }
    if (![self canMove:part into:drop.folder]) return nil;
    return drop;
}

- (NSDragOperation)outlineView:(NSOutlineView *)view validateDrop:(id<NSDraggingInfo>)info proposedItem:(BLPart *)item proposedChildIndex:(NSInteger)i {
    NSArray *parts=[self draggedParts:info];
    BLPart *part=parts.firstObject;
    BLDrop *drop=[self treeDrop:part item:item index:i point:[view convertPoint:info.draggingLocation fromView:nil]];
    if (![self validateParts:parts drop:drop info:info]) return NSDragOperationNone;
    BLPart *display=drop.folder==self.displayedFolder ? nil : drop.folder;
    if (display!=item || i!=drop.index) [view setDropItem:display dropChildIndex:drop.index];
    return NSDragOperationMove;
}
- (BOOL)outlineView:(NSOutlineView *)view acceptDrop:(id<NSDraggingInfo>)info item:(BLPart *)item childIndex:(NSInteger)i {
    NSArray *parts=[self draggedParts:info];
    BLPart *part=parts.firstObject;
    BLDrop *drop=[self treeDrop:part item:item index:i point:[view convertPoint:info.draggingLocation fromView:nil]];
    return [self commitDrop:drop parts:parts];
}
@end
