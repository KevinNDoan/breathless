// Each row is a projection of one scene. Only its date changes on drop.
@interface BLStoryTrack : NSView
@property (strong) NSArray<BLPart *> *scenes;
@property (strong) NSCalendar *calendar;
@property (strong) NSDateFormatter *format;
@property (strong) NSDate *start;
@property NSInteger span;
@property (strong) BLPart *drag;
@property (copy) NSString *pending;
@property (copy) void (^change)(BLPart *,NSString *);
@property NSPoint down;
@end
@implementation BLStoryTrack
- (BOOL)isFlipped { return YES; }
- (void)reflow {
    self.scenes=[self.scenes sortedArrayUsingComparator:^NSComparisonResult(BLPart *a,BLPart *b) {
        NSString *left=a.data[@"storyDate"], *right=b.data[@"storyDate"];
        return [(left.length ? left : @"~") compare:right.length ? right : @"~"];
    }];
    NSDate *lo=nil,*hi=nil;
    for (BLPart *scene in self.scenes) {
        NSDate *date=[self.format dateFromString:scene.data[@"storyDate"] ?: @""];
        if (!date) continue;
        lo=lo ? [lo earlierDate:date] : date; hi=hi ? [hi laterDate:date] : date;
    }
    lo=lo ?: [self.calendar startOfDayForDate:NSDate.date]; hi=hi ?: lo;
    self.start=[self.calendar dateByAddingUnit:NSCalendarUnitDay value:-7 toDate:lo options:0];
    self.span=[self.calendar components:NSCalendarUnitDay fromDate:lo toDate:hi options:0].day+14;
    self.needsDisplay=YES;
}
- (CGFloat)left { return MIN(230,NSWidth(self.bounds)*.38); }
- (CGFloat)width { return MAX(1,NSWidth(self.bounds)-self.left-50); }
- (NSString *)dateAtX:(CGFloat)x {
    NSInteger days=llround(MAX(0,MIN(1,(x-self.left)/self.width))*self.span);
    return [self.format stringFromDate:[self.calendar dateByAddingUnit:NSCalendarUnitDay value:days toDate:self.start options:0]];
}
- (void)drawRect:(NSRect)dirty {
    [NSColor.whiteColor setFill]; NSRectFill(dirty);
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.lineBreakMode=NSLineBreakByTruncatingTail;
    NSDictionary *large=@{NSFontAttributeName:[NSFont systemFontOfSize:13],NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:style};
    NSDictionary *small=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular],NSForegroundColorAttributeName:muted()};
    NSInteger ticks=MAX(1,floor(self.width/115));
    for (NSInteger t=0;t<=ticks;t++) {
        CGFloat x=self.left+self.width*t/ticks;
        [lineColor() setFill]; NSRectFill(NSMakeRect(floor(x),30,1,NSHeight(self.bounds)-30));
        [[self dateAtX:x] drawAtPoint:NSMakePoint(x-32,8) withAttributes:small];
    }
    NSInteger n=self.scenes.count,first=MAX(0,floor((NSMinY(dirty)-30)/47));
    for (NSInteger i=first;i<n && 30+i*47<NSMaxY(dirty);i++) {
        BLPart *p=self.scenes[i];
        CGFloat y=30+i*47;
        NSString *date=(p==self.drag && self.pending) ? self.pending : p.data[@"storyDate"];
        NSDate *when=[self.format dateFromString:date ?: @""];
        CGFloat fraction=when ? [self.calendar components:NSCalendarUnitDay fromDate:self.start toDate:when options:0].day/(CGFloat)self.span : .5;
        CGFloat x=self.left+fraction*self.width;
        if (p==self.drag) { [BLSelection() setFill]; NSRectFill(NSMakeRect(0,y,NSWidth(self.bounds),47)); }
        [lineColor() setFill]; NSRectFill(NSMakeRect(0,y,NSWidth(self.bounds),1));
        [p.title drawInRect:NSMakeRect(10,y+6,self.left-56,18) withAttributes:large];
        [(p.data[@"thread"] ?: p.parent.title) drawInRect:NSMakeRect(10,y+25,self.left-56,16)
            withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:11],NSForegroundColorAttributeName:muted(),NSParagraphStyleAttributeName:style}];
        [(when ? BLSelection() : BLRGB(0xF0F1F4)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(x-40,y+10,80,27) xRadius:7 yRadius:7] fill];
        NSString *label=when ? date : @"Undated";
        [label drawAtPoint:NSMakePoint(x-[label sizeWithAttributes:small].width/2,y+16) withAttributes:small];
    }
}
- (void)mouseDown:(NSEvent *)event {
    self.down=[self convertPoint:event.locationInWindow fromView:nil];
    NSInteger i=floor((self.down.y-30)/47);
    if (i>=0 && i<(NSInteger)self.scenes.count) self.drag=self.scenes[i];
    self.needsDisplay=YES;
}
- (void)mouseDragged:(NSEvent *)event {
    NSPoint now=[self convertPoint:event.locationInWindow fromView:nil];
    if (self.change && self.drag && fabs(now.x-self.down.x)>3 && self.down.x>=self.left-40) self.pending=[self dateAtX:now.x];
    self.needsDisplay=YES;
}
- (void)mouseUp:(NSEvent *)event {
    (void)event;
    if (!self.drag) return;
    BLPart *part=self.drag; self.drag=nil;
    if (self.pending && self.change) {
        self.change(part,self.pending); self.pending=nil; [self reflow];
    } else {
        BLProjectSheet *panel=(BLProjectSheet *)self.window;
        panel.result=part.uid;
        [panel.sheetParent endSheet:panel returnCode:NSModalResponseOK];
    }
}
@end
void BLProjectTimeline(NSWindow *window,NSArray<BLPart *> *scenes,void (^change)(BLPart *,NSString *),void (^select)(NSString *)) {
    if (!window || window.attachedSheet) return;
    BLProjectSheet *panel=projectSheet(window,@"Story timeline",875,575);
    CGFloat w=NSWidth(panel.contentView.bounds),h=NSHeight(panel.contentView.bounds);
    projectLabel(panel.contentView,change ? @"Drag a date left or right to change it. Click a row to choose any date." : @"Choose a scene to open it.",
        12,NSMakeRect(20,h-54,w-36,20));
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(14,57,w-28,h-122)];
    scroll.hasVerticalScroller=YES; scroll.hasHorizontalScroller=YES; scroll.autohidesScrollers=YES;
    scroll.scrollerStyle=NSScrollerStyleOverlay;
    BLStoryTrack *track=[[BLStoryTrack alloc] initWithFrame:NSMakeRect(0,0,MAX(430,w-28),MAX(h-122,scenes.count*47+31))];
    track.scenes=scenes; track.change=change;
    track.calendar=[NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    track.format=[NSDateFormatter new]; track.format.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    track.format.calendar=track.calendar; track.format.dateFormat=@"yyyy-MM-dd";
    [track setAccessibilityLabel:@"Story dates in chronological order"];
    [track reflow]; scroll.documentView=track;
    [panel.contentView addSubview:scroll];
    [panel addButtons:nil other:nil]; panel.choice=^(id key){ if (![key isEqual:@"accept"]) select(key); };
    [panel present:window];
}
