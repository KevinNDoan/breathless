// Library sheets share a compact footer and an opaque result. Nothing in a
// sheet is persisted until the caller accepts its choice.
static NSString *BLDayKey(NSDate *date) {
    NSDateComponents *c=[[NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian] components:NSCalendarUnitYear|NSCalendarUnitMonth|NSCalendarUnitDay fromDate:date];
    return [NSString stringWithFormat:@"%04ld-%02ld-%02ld",c.year,c.month,c.day];
}
static NSString *BLShortDate(NSNumber *time) {
    return [NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:time.doubleValue] dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle];
}
@interface BLLibrarySheet : NSPanel
@property (copy) void (^completion)(id);
@property (strong) id result;
@end
@implementation BLLibrarySheet
- (instancetype)initWithTitle:(NSString *)title parent:(NSWindow *)parent width:(CGFloat)w height:(CGFloat)h {
    w=MAX(300,MIN(w,NSWidth(parent.contentView.bounds)-20));
    h=MAX(210,MIN(h,NSHeight(parent.contentView.bounds)-24));
    if ((self=[super initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO])) {
        self.title=title; self.titleVisibility=NSWindowTitleHidden;self.titlebarAppearsTransparent=YES;self.backgroundColor=pageColor();
        [self header:title x:20 y:h-33 width:w-40 height:25 size:18];
        NSButton *button=BLActionButton(@"Cancel",self,@selector(cancelOperation:),NO);
        button.keyEquivalent=@"\e";button.frame=NSMakeRect(16,13,82,32);[self.contentView addSubview:button];
    }
    return self;
}
- (NSTextField *)header:(NSString *)title x:(CGFloat)x y:(CGFloat)y width:(CGFloat)w height:(CGFloat)h size:(CGFloat)size {
    NSTextField *field=label(title,[NSFont systemFontOfSize:size*BLInterfaceScale()],size<14 ? muted() : ink());
    field.frame=NSMakeRect(x,y,w,h); field.lineBreakMode=NSLineBreakByTruncatingTail;[self.contentView addSubview:field];return field;
}
- (void)cancelOperation:(id)sender { (void)sender;[self.sheetParent endSheet:self returnCode:NSModalResponseCancel]; }
- (void)accept:(id)value { self.result=value;[self.sheetParent endSheet:self returnCode:NSModalResponseOK]; }
- (void)show:(NSWindow *)parent completion:(void (^)(id))handler {
    if (!parent || parent.attachedSheet) return;
    self.completion=handler;
    [parent beginSheet:self completionHandler:^(NSModalResponse response) {
        if (response==NSModalResponseOK && self.completion) self.completion(self.result);
        self.completion=nil;
    }];
}
@end

@interface BLGroupedResults : BLLibrarySheet
@property (strong) NSDictionary *groups;
@property (strong) NSMutableSet *collapsed;
@property (strong) NSScrollView *scroll;
@property (strong) NSArray *keys;
@end
@implementation BLGroupedResults
- (void)display:(NSDictionary *)groups title:(NSString *)title window:(NSWindow *)window pick:(void (^)(id))pick {
    self.groups=groups;
    self.keys=[groups.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    self.collapsed=[NSMutableSet set];
    NSRect b=self.contentView.bounds;
    self.scroll=[[NSScrollView alloc]initWithFrame:NSMakeRect(14,55,b.size.width-28,b.size.height-100)];
    self.scroll.hasVerticalScroller=YES;self.scroll.autohidesScrollers=YES;self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    self.scroll.drawsBackground=NO;[self.contentView addSubview:self.scroll];
    [self header:title x:108 y:19 width:b.size.width-126 height:18 size:12];
    [self rebuild];[self show:window completion:pick];
}
- (void)toggleGroup:(NSButton *)sender {
    NSString *key=self.keys[sender.tag];
    if ([self.collapsed containsObject:key]) [self.collapsed removeObject:key];else [self.collapsed addObject:key];
    [self rebuild];
}
- (void)pick:(NSButton *)sender { [self accept:sender.identifier]; }
- (void)rebuild {
    CGFloat previous=self.scroll.documentView ? NSMaxY(self.scroll.documentView.bounds)-NSMaxY(self.scroll.documentVisibleRect) : 0;
    CGFloat w=self.scroll.contentSize.width, height=0;
    for (NSString *key in self.keys) height+=38+([self.collapsed containsObject:key] ? 0 : [self.groups[key] count]*31);
    CGFloat y=MAX(height,self.scroll.contentSize.height);
    NSView *content=[[NSView alloc]initWithFrame:NSMakeRect(0,0,w,y)];
    NSInteger index=0;
    for (NSString *key in self.keys) {
        BOOL closed=[self.collapsed containsObject:key];
        NSButton *header=BLActionButton([NSString stringWithFormat:@"%@   %@     ·    %lu",closed ? @"▸" : @"▾",key,[self.groups[key] count]],self,@selector(toggleGroup:),NO);
        header.alignment=NSTextAlignmentLeft;header.tag=index++;
        header.frame=NSMakeRect(4,y-34,w-8,32); y-=38;[content addSubview:header];
        if (closed) continue;
        for (NSArray *item in self.groups[key]) {
            BLHoverButton *button=[BLHoverButton new];BLUseInterfaceType(button,13);button.title=item[0]; button.identifier=item[1];
            button.target=self;button.action=@selector(pick:);button.toolTip=item[0];button.alignment=NSTextAlignmentLeft;
            button.lineBreakMode=NSLineBreakByTruncatingTail;button.frame=NSMakeRect(25,y-30,w-36,29);y-=31;
            [content addSubview:button];
        }
    }
    self.scroll.documentView=content;
    [content scrollPoint:NSMakePoint(0,MAX(0,NSHeight(content.bounds)-self.scroll.contentSize.height-previous))];
}
@end

@interface BLDraftCalendar : BLLibrarySheet
@property (strong) NSDictionary *days;
@property (strong) NSDate *month;
@property (strong) NSCalendar *calendar;
@property (strong) NSView *grid;
@property (strong) NSTextField *caption,*rangeInfo;
@property (copy) NSString *first;
@property BOOL range;
@end
@implementation BLDraftCalendar
- (void)display:(NSArray *)dates range:(BOOL)range window:(NSWindow *)window pick:(void (^)(id))pick {
    self.range=range;self.calendar=[NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    self.calendar.locale=NSLocale.currentLocale;
    self.month=[self.calendar dateFromComponents:[self.calendar components:NSCalendarUnitMonth|NSCalendarUnitYear fromDate:NSDate.date]];
    NSMutableDictionary *days=[NSMutableDictionary dictionary];
    for (NSDictionary *file in dates) {
        NSMutableSet *seen=[NSMutableSet set];
        for (NSNumber *time in file[@"times"]) {
            NSString *day=BLDayKey([NSDate dateWithTimeIntervalSince1970:time.doubleValue]);
            if ([seen containsObject:day]) continue;
            [seen addObject:day];
            if (!days[day]) days[day]=[NSMutableArray array];
            [days[day] addObject:file];
        }
    }
    self.days=days;CGFloat w=NSWidth(self.contentView.bounds),h=NSHeight(self.contentView.bounds);
    self.caption=[self header:@"" x:54 y:h-75 width:w-108 height:25 size:15];self.caption.alignment=NSTextAlignmentCenter;
    self.rangeInfo=[self header:range ? @"Select the first day." : @"A dot marks a day with saved changes." x:106 y:20 width:w-120 height:19 size:12];
    for (NSInteger i=-1;i<=1;i+=2) {
        NSButton *button=BLActionButton(i<0 ? @"‹" : @"›",self,@selector(moveMonth:),NO);
        button.frame=NSMakeRect(i<0 ? 16 : w-49,h-77,33,32);button.tag=i;
        [button setAccessibilityLabel:i<0 ? @"Previous month" : @"Next month"];[self.contentView addSubview:button];
    }
    self.grid=[[NSView alloc]initWithFrame:NSMakeRect(12,54,w-24,h-143)];[self.contentView addSubview:self.grid];
    [self rebuild];[self show:window completion:pick];
}
- (void)moveMonth:(NSButton *)sender {
    self.month=[self.calendar dateByAddingUnit:NSCalendarUnitMonth value:sender.tag toDate:self.month options:0];[self rebuild];
}
- (void)rebuild {
    self.grid.subviews=@[];
    NSDateFormatter *formatter=[NSDateFormatter new];formatter.calendar=self.calendar;[formatter setLocalizedDateFormatFromTemplate:@"MMMM yyyy"];
    self.caption.stringValue=[formatter stringFromDate:self.month];
    CGFloat w=NSWidth(self.grid.bounds)/7,h=NSHeight(self.grid.bounds)/7;
    NSInteger first=self.calendar.firstWeekday-1;
    for (NSInteger d=0;d<7;d++) {
        NSTextField *name=label(self.calendar.shortStandaloneWeekdaySymbols[(d+first)%7],[NSFont systemFontOfSize:11*BLInterfaceScale()],muted());
        name.alignment=NSTextAlignmentCenter;name.frame=NSMakeRect(d*w,h*6+(h-17)/2,w,17);[self.grid addSubview:name];
    }
    NSInteger pad=([self.calendar component:NSCalendarUnitWeekday fromDate:self.month]-1-first+7)%7;
    NSInteger length=[self.calendar rangeOfUnit:NSCalendarUnitDay inUnit:NSCalendarUnitMonth forDate:self.month].length;
    for (NSInteger i=0;i<length;i++) {
        NSString *date=BLDayKey([self.calendar dateByAddingUnit:NSCalendarUnitDay value:i toDate:self.month options:0]);
        NSInteger index=i+pad; NSUInteger count=[self.days[date] count];
        BLHoverButton *day=[BLHoverButton new];BLUseInterfaceType(day,12);day.identifier=date;day.title=[NSString stringWithFormat:@"%ld%@",i+1,count ? @" •" : @""];
        day.target=self;day.action=@selector(selectDay:);day.emphasized=[self.first isEqual:date];day.enabled=self.range || count;
        day.toolTip=[NSString stringWithFormat:@"%@   ·   %lu files",date,count];[day setAccessibilityLabel:day.toolTip];
        day.frame=NSMakeRect(index%7*w+1,(5-index/7)*h+1,w-2,h-2);[self.grid addSubview:day];
    }
}
- (void)selectDay:(NSButton *)sender {
    NSString *day=sender.identifier;
    if (!self.range) { [self accept:@[day,self.days[day] ?: @[]]];return; }
    if (!self.first) {
        self.first=day; self.rangeInfo.stringValue=[NSString stringWithFormat:@"%@  →  Select the other day",day]; [self rebuild];return;
    }
    [self accept:[@[self.first,day] sortedArrayUsingSelector:@selector(compare:)]];
}
@end

@interface BLVisualQuery : BLLibrarySheet <NSTextFieldDelegate>
@property (strong) NSMutableArray *terms,*counts,*operators;
@property (copy) NSNumber *(^countMatches)(NSString *);
@property (copy) NSString *built;
@end
@implementation BLVisualQuery
- (void)display:(NSWindow *)window count:(NSNumber *(^)(NSString *))count search:(void (^)(id))search {
    self.terms=[NSMutableArray array]; self.counts=[NSMutableArray array];self.operators=[NSMutableArray array];self.countMatches=count;
    CGFloat w=NSWidth(self.contentView.bounds),h=NSHeight(self.contentView.bounds),step=(h-105)/3;
    [self header:@"Use quotes for phrases, -word to exclude, folder:name or title:word." x:20 y:h-56 width:w-40 height:18 size:12];
    for (NSInteger i=0;i<4;i++) {
        BOOL root=i==0;CGFloat x=root ? 20 : 41,y=root ? 17 : h-89-step*(i-1);
        NSButton *join=BLActionButton(root ? @"Match all" : @"Match any",self,@selector(toggle:),NO);
        join.tag=i;join.frame=NSMakeRect(root ? 102 : x,y,100,27);[self.contentView addSubview:join];[self.operators addObject:join];
        [self.counts addObject:[self header:@"" x:root ? 208 : x+108 y:y+4 width:MAX(35,w-(root ? 350 : 178)) height:18 size:12]];
        if (root) continue;
        for (NSInteger col=0;col<2;col++) {
            CGFloat width=(w-x-26)/2;
            NSTextField *field=[NSTextField textFieldWithString:@""];field.placeholderString=col ? @"Another condition" : @"Word or expression";
            field.frame=NSMakeRect(x+col*(width+6),y-35,width,30);BLStyleInput(field);field.delegate=self;[self.contentView addSubview:field];
            [field setAccessibilityLabel:[NSString stringWithFormat:@"Group %ld condition %ld",i,col+1]];
            [self.terms addObject:field];if (!self.initialFirstResponder) self.initialFirstResponder=field;
        }
    }
    NSButton *run=BLActionButton(@"Search",self,@selector(run:),YES);
    run.keyEquivalent=@"\r";run.frame=NSMakeRect(w-98,13,82,32);[self.contentView addSubview:run];
    [self refresh]; [self show:window completion:search];
}
- (void)toggle:(NSButton *)button { button.title=[button.title isEqual:@"Match any"] ? @"Match all" : @"Match any";[self refresh]; }
- (void)controlTextDidChange:(NSNotification *)note {
    (void)note;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refresh) object:nil];
    [self performSelector:@selector(refresh) withObject:nil afterDelay:.18];
}
- (NSString *)joined:(NSArray *)terms index:(NSUInteger)index {
    NSString *join=[[self.operators[index] title] isEqual:@"Match any"] ? @" OR " : @" AND ";
    NSString *query=[terms componentsJoinedByString:join];
    NSTextField *size=self.counts[index];
    size.stringValue=query.length ? [NSString stringWithFormat:@"%@ matches",self.countMatches(query)] : @"";
    return query;
}
- (void)refresh {
    NSMutableArray *groups=[NSMutableArray array];
    for (NSUInteger i=0;i<3;i++) {
        NSMutableArray *terms=[NSMutableArray array];
        for (NSUInteger j=0;j<2;j++) {
            NSString *term=[[self.terms[i*2+j] stringValue] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (term.length) [terms addObject:term];
        }
        NSString *query=[self joined:terms index:i+1];
        if (query.length) [groups addObject:[NSString stringWithFormat:@"(%@)",query]];
    }
    self.built=groups.count==1 ? [groups[0] substringWithRange:NSMakeRange(1,[groups[0] length]-2)] : [self joined:groups index:0];
    if (groups.count==1) [self joined:@[self.built] index:0];
}
- (void)run:(id)sender { (void)sender;[self refresh];if (self.built.length) [self accept:self.built];else NSBeep(); }
@end

@interface BLPlanningText : NSTextView <BLPlainTextMenu>
@end
@implementation BLPlanningText
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event;return nil; }
@end
@interface BLPlanningPanel : NSPanel <NSWindowDelegate,NSTextViewDelegate>
@property (copy) BOOL (^store)(NSDictionary *);
@property (copy) void (^promote)(NSString *,NSUInteger);
@property (strong) NSMutableDictionary<NSString *,NSTextView *> *views;
@property (strong) NSArray *keys;
@property (strong) NSTextField *status;
@property BOOL changed;
@property uint64_t ownerKey;
@end
@implementation BLPlanningPanel
- (instancetype)initWithParent:(NSWindow *)parent title:(NSString *)title keys:(NSArray *)keys labels:(NSArray *)labels values:(NSDictionary *)values {
    CGFloat width=keys.count>1 ? 665 : 338, height=MIN(550,MAX(270,NSHeight(parent.frame)-112));
    width=MIN(width,NSWidth(parent.screen.visibleFrame) ?: width);
    if (!(self=[super initWithContentRect:NSMakeRect(0,0,width,height) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskUtilityWindow backing:NSBackingStoreBuffered defer:NO])) return nil;
    self.delegate=self;self.releasedWhenClosed=NO;self.title=title;self.backgroundColor=pageColor();self.minSize=NSMakeSize(keys.count>1 ? 472 : 282,240);
    self.views=[NSMutableDictionary dictionary];self.keys=keys;
    BOOL vertical=keys.count>1 && [keys.firstObject isEqual:@"brief"];
    CGFloat column=vertical ? width-28 : (width-16)/keys.count-12;
    for (NSUInteger i=0;i<keys.count;i++) {
        NSString *key=keys[i];CGFloat x=vertical ? 14 : 14+i*(column+12), y=height-31-(vertical && i ? 124 : 0);
        NSTextField *header=label(labels[i],[NSFont systemFontOfSize:13*BLInterfaceScale()],muted());header.frame=NSMakeRect(x,y,column,20);
        header.autoresizingMask=NSViewMinYMargin|NSViewWidthSizable; [self.contentView addSubview:header];
        NSScrollView *scroll=[[NSScrollView alloc]initWithFrame:vertical && !i ? NSMakeRect(x,y-98,column,94) : NSMakeRect(x,50,column,y-56)];
        scroll.autoresizingMask=NSViewWidthSizable|(vertical && !i ? NSViewMinYMargin : NSViewHeightSizable);
        if (keys.count>1 && !vertical) {
            scroll.autoresizingMask|=i ? NSViewMinXMargin : NSViewMaxXMargin;
            header.autoresizingMask|=i ? NSViewMinXMargin : NSViewMaxXMargin;
        }
        scroll.hasVerticalScroller=YES;scroll.autohidesScrollers=YES;scroll.scrollerStyle=NSScrollerStyleOverlay;
        scroll.wantsLayer=YES;scroll.layer.borderWidth=1;scroll.layer.borderColor=lineColor().CGColor;scroll.layer.cornerRadius=8;
        BLPlanningText *text=[[BLPlanningText alloc]initWithFrame:scroll.bounds];
        text.verticallyResizable=YES;text.horizontallyResizable=NO;text.minSize=NSMakeSize(0,scroll.contentSize.height);
        text.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);text.autoresizingMask=NSViewWidthSizable;text.textContainer.widthTracksTextView=YES;
        text.allowsUndo=YES;text.richText=NO;text.textContainerInset=NSMakeSize(8,10);
        text.font=[NSFont systemFontOfSize:14*BLInterfaceScale()];text.string=values[key] ?: @"";text.delegate=self;[text setAccessibilityLabel:labels[i]];
        scroll.documentView=text;[self.contentView addSubview:scroll];self.views[key]=text;
        if (vertical && !i) continue;
        NSButton *use=BLActionButton(vertical ? @"Promote branch" : keys.count==1 ? @"Clear" : i ? @"Use B" : @"Use A",self,@selector(use:),keys.count>1);
        use.frame=NSMakeRect(width-14-(vertical ? 138 : 86*(keys.count-i)),11,vertical ? 138 : 80,29);
        use.autoresizingMask=NSViewMinXMargin|NSViewMaxYMargin;use.tag=i;[self.contentView addSubview:use];
    }
    self.status=label(@"Saved",[NSFont systemFontOfSize:12*BLInterfaceScale()],muted());self.status.frame=NSMakeRect(14,16,width-208,18);
    self.status.autoresizingMask=NSViewWidthSizable|NSViewMaxYMargin;[self.contentView addSubview:self.status];
    NSRect frame=self.frame;frame.origin=NSMakePoint(NSMaxX(parent.frame)-NSWidth(frame)-12,NSMaxY(parent.frame)-NSHeight(frame)-70);
    [self setFrame:[self constrainFrameRect:frame toScreen:parent.screen] display:NO];
    return self;
}
- (void)textDidChange:(NSNotification *)notification {
    (void)notification;self.changed=YES;self.status.stringValue=@"Saving…";
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(flush) object:nil];
    [self performSelector:@selector(flush) withObject:nil afterDelay:.45];
}
- (BOOL)flush {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(flush) object:nil];
    if (!self.changed) return YES;
    NSMutableDictionary *payload=[NSMutableDictionary dictionary];
    for (NSString *key in self.keys) payload[key]=self.views[key].string.copy;
    BOOL done=self.store && self.store(payload); self.changed=!done;
    self.status.stringValue=done ? @"Saved" : @"Save failed";return done;
}
- (BOOL)windowShouldClose:(NSWindow *)window { (void)window;return [self flush]; }
- (void)use:(NSButton *)button {
    NSTextView *view=self.views[self.keys[button.tag]];
    if (self.keys.count==1) { [view insertText:@"" replacementRange:NSMakeRange(0,view.string.length)];[self flush];return; }
    if (self.promote && [self flush]) self.promote(view.string,view.selectedRange.location);
}
@end

@interface BLPreviewSession : NSObject
@property void *snapshot;
@property (strong) dispatch_queue_t queue;
@end
@implementation BLPreviewSession
- (void)dealloc { if (_snapshot) breathless_preview_destroy(_snapshot); }
@end
