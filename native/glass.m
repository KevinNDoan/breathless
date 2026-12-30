#import "glass.h"
#import "appearance.h"
#import <QuartzCore/QuartzCore.h>

static NSString *shortcut(NSMenuItem *item) {
    if (!item.keyEquivalent.length) return @"";
    NSEventModifierFlags flags = item.keyEquivalentModifierMask;
    return [NSString stringWithFormat:@"%@%@%@%@%@",
        flags & NSEventModifierFlagControl ? @"⌃" : @"", flags & NSEventModifierFlagOption ? @"⌥" : @"",
        flags & NSEventModifierFlagShift ? @"⇧" : @"", flags & NSEventModifierFlagCommand ? @"⌘" : @"",
        item.keyEquivalent.uppercaseString];
}

static NSString *glyph(NSString *title) {
    static NSDictionary *symbols;
    if (!symbols) symbols = @{
        @"Save":@"square.and.arrow.down", @"Export project folder…":@"folder", @"Export project ZIP…":@"doc.zipper", @"Export PDF…":@"doc",
        @"Rename…":@"pencil", @"Make a copy":@"plus.square.on.square", @"Rename Document…":@"pencil", @"Duplicate Document":@"plus.square.on.square",
        @"Add to Favorites":@"star", @"Remove from Favorites":@"star.fill",
        @"Change Date…":@"calendar", @"Browse by Date…":@"calendar",
        @"Version History…":@"clock.arrow.circlepath", @"Export Rich Text with Images…":@"doc.richtext",
        @"Export as Markdown…":@"square.and.arrow.up", @"Move to Trash":@"trash", @"Empty Trash…":@"trash",
        @"Restore Document":@"arrow.uturn.backward", @"Delete Permanently…":@"trash",
        @"Cut":@"scissors", @"Copy":@"doc.on.doc", @"Paste":@"clipboard",
        @"Paste and Match Style":@"textformat", @"Select All":@"selection.pin.in.out",
        @"Undo":@"arrow.uturn.backward", @"Redo":@"arrow.uturn.forward", @"Image Size":@"arrow.up.left.and.arrow.down.right",
        @"Remove Image":@"trash", @"Format":@"textformat", @"Remove Link":@"link.badge.minus",
        @"Open Document":@"doc.text", @"Custom Width…":@"ruler", @"Clear Filters":@"xmark.circle",
        @"Spelling and Grammar…":@"textformat.abc", @"Paragraph Style":@"paragraphsign", @"Font":@"textformat",
        @"Font Size":@"textformat.size", @"Paste Special…":@"doc.on.clipboard"
    };
    return symbols[title];
}

@interface BLGlassRow : NSButton
@property (nonatomic, strong) NSMenuItem *command;
@property BOOL selected;
@property BOOL completion;
@end

@implementation BLGlassRow
- (void)drawRect:(NSRect)rect {
    (void)rect;
    NSMenuItem *item = self.command;
    BOOL destructive = [item.title containsString:@"Delete"] || [item.title hasPrefix:@"Move to Trash"] ||
        [item.title hasPrefix:@"Empty Trash"] || [item.title isEqualToString:@"Remove Image"];
    NSColor *color = destructive ? BLRGB(0xBD392E) : ink();
    if (!self.enabled) color = [color colorWithAlphaComponent:0.35];
    if (self.selected || self.cell.highlighted) {
        [[color colorWithAlphaComponent:self.cell.highlighted ? 0.15 : 0.085] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 1, 1) xRadius:9 yRadius:9] fill];
    }
    NSString *name = item.state == NSControlStateValueOn ? @"checkmark" : glyph(item.title);
    NSImage *image = !item.action && !item.submenu && item.image ? item.image : name ? [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil] : item.image;
    if (image) {
        NSSize s = image.size;
        CGFloat scale = MIN(16/MAX(1,s.width),16/MAX(1,s.height));
        NSRect frame = NSMakeRect(20 - s.width * scale / 2, NSMidY(self.bounds)-s.height * scale / 2, s.width*scale, s.height*scale);
        [image drawInRect:frame fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:self.enabled ? 0.9 : 0.4 respectFlipped:YES hints:nil];
    }
    NSString *suffix = item.submenu ? @"›" : shortcut(item);
    NSDictionary *small = @{NSFontAttributeName:[NSFont systemFontOfSize:item.submenu ? 18 : 12*BLInterfaceScale()],
        NSForegroundColorAttributeName:muted()};
    NSSize size = [suffix sizeWithAttributes:small];
    [suffix drawAtPoint:NSMakePoint(NSWidth(self.bounds)-size.width-13, round((NSHeight(self.bounds)-size.height)/2)) withAttributes:small];
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSFont *font=self.completion ? [NSFont monospacedSystemFontOfSize:12*BLInterfaceScale() weight:NSFontWeightRegular] :
        [NSFont systemFontOfSize:13*BLInterfaceScale()];
    [item.title drawInRect:NSMakeRect(38, round(NSMidY(self.bounds))-round(9*BLInterfaceScale()), NSWidth(self.bounds)-(self.completion ? 53 : 60)-size.width, ceil(19*BLInterfaceScale()))
        withAttributes:@{NSFontAttributeName:font,
                         NSForegroundColorAttributeName:color,NSParagraphStyleAttributeName:style}];
}
@end

@interface BLFlippedList : NSView
@end
@implementation BLFlippedList
- (BOOL)isFlipped { return YES; }
@end

// A thin highlight traces the top edge over the live backdrop. Menu rows
// live above this surface, independent of AppKit's effect-view rendering.
@interface BLGlassSurface : NSView
@end
@implementation BLGlassSurface
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    NSBezierPath *rim = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0.75,0.75)
                                                      xRadius:17.5 yRadius:17.5];
    NSGradient *shine = [[NSGradient alloc] initWithColors:@[
        [NSColor.whiteColor colorWithAlphaComponent:0.55],
        [BLRGB(0xFFFDF7) colorWithAlphaComponent:0.16],
        [BLRGB(0xEBEAF2) colorWithAlphaComponent:0.14],
        [NSColor.whiteColor colorWithAlphaComponent:0.32]]];
    [shine drawInBezierPath:rim angle:285];
    [[NSColor.whiteColor colorWithAlphaComponent:0.92] setStroke];
    rim.lineWidth = 1.2;
    [rim stroke];
}
@end

@interface BLGlassMenu ()
@property (nonatomic, strong) NSScrollView *scroll;
@property (nonatomic, strong) NSMutableArray<NSMenu *> *stack;
@property (nonatomic, strong) NSMutableArray<BLGlassRow *> *items;
@property (nonatomic, strong) NSView *surface;
@property (nonatomic, strong) id monitor;
@property NSPoint origin;
@property (nonatomic,weak) BLHoverButton *trigger;
@property (nonatomic,weak) NSTextView *completionSource;
@property NSRect completionCaret;
@property (nonatomic,copy) NSArray<NSButton *> *siblings;
@property BOOL dropDown;
@property NSInteger selected;
@property (nonatomic, copy) NSString *typeahead;
@property NSTimeInterval lastType;
@property (weak) id previewTarget;
@property (strong) NSTimer *hoverTimer, *graceTimer;
@property (strong) BLGlassMenu *childMenu;
@property (weak) BLGlassMenu *parentMenu;
@property NSPoint lastPointer, departure;
@property BOOL hasPointer;
@property NSInteger pendingRow;
@end
@protocol BLMenuPreview <NSObject>
- (void)previewGlassItem:(NSMenuItem *)item;
@end

@implementation BLGlassMenu
static BLGlassMenu *current;
+ (void)close {
    BLGlassMenu *menu = current;
    if (!menu) return;
    current = nil;
    [menu dismissChild];
    [menu clearItemPreview];
    menu.trigger.emphasized = NO;
    if (menu.monitor) [NSEvent removeMonitor:menu.monitor];
    [NSNotificationCenter.defaultCenter removeObserver:menu];
    [menu removeFromSuperview];
}

+ (void)show:(NSMenu *)commands below:(NSView *)button {
    [self present:commands at:NSMakePoint(0,button.flipped ? NSMaxY(button.bounds)+4 : -4) inView:button dropDown:YES];
}

+ (void)show:(NSMenu *)commands below:(NSButton *)button trackingButtons:(NSArray<NSButton *> *)buttons {
    [self show:commands below:button];
    current.siblings = buttons;
    if ([button isKindOfClass:BLHoverButton.class]) {
        current.trigger = (BLHoverButton *)button;
        current.trigger.emphasized = YES;
    }
}

+ (void)show:(NSMenu *)commands at:(NSPoint)point inView:(NSView *)anchor {
    [self present:commands at:point inView:anchor dropDown:NO];
}

+ (void)closeCompletionsInTextView:(NSTextView *)view {
    if (view && current.completionSource==view) [self close];
}

+ (void)showCompletions:(NSMenu *)commands caret:(NSRect)caret inTextView:(NSTextView *)view {
    CGFloat y = NSMaxY(caret)+3;
    if (current.completionSource==view) {
        current.origin=[view convertPoint:NSMakePoint(NSMinX(caret),y) toView:current.superview];
        current.completionCaret=[view convertRect:caret toView:current.superview];
        current.stack=[NSMutableArray arrayWithObject:commands];
        [current rebuild];
    } else {
        [self present:commands at:NSMakePoint(NSMinX(caret),y) inView:view dropDown:YES caret:caret];
        NSClipView *clip=view.enclosingScrollView.contentView;
        if (clip && current) {
            clip.postsBoundsChangedNotifications=YES;
            [NSNotificationCenter.defaultCenter addObserver:current selector:@selector(dismiss:)
                name:NSViewBoundsDidChangeNotification object:clip];
        }
    }
}

+ (void)present:(NSMenu *)commands at:(NSPoint)point inView:(NSView *)anchor dropDown:(BOOL)dropdown {
    [self present:commands at:point inView:anchor dropDown:dropdown caret:NSZeroRect];
}

+ (void)present:(NSMenu *)commands at:(NSPoint)point inView:(NSView *)anchor dropDown:(BOOL)dropdown caret:(NSRect)caret {
    BOOL switching = current.siblings.count > 0 || NSHeight(caret)>0;
    [self close];
    NSView *canvas = anchor.window.contentView;
    if (!canvas || !commands.numberOfItems) return;
    BLGlassMenu *menu = [self panelWithCommands:commands point:point anchor:anchor dropdown:dropdown switching:switching caret:caret];
    current = menu;
    for (NSNotificationName name in @[NSWindowDidResignKeyNotification,NSWindowDidResizeNotification,NSWindowWillCloseNotification]) {
        [NSNotificationCenter.defaultCenter addObserver:menu selector:@selector(dismiss:) name:name object:anchor.window];
    }
    __weak BLGlassMenu *weakMenu = menu;
    menu.monitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskLeftMouseDown |
        NSEventMaskRightMouseDown | NSEventMaskMouseMoved | NSEventMaskScrollWheel handler:^NSEvent *(NSEvent *event) {
        return [weakMenu handleEvent:event];
    }];
}

+ (instancetype)panelWithCommands:(NSMenu *)commands point:(NSPoint)point anchor:(NSView *)anchor
                         dropdown:(BOOL)dropdown switching:(BOOL)switching caret:(NSRect)caret {
    NSView *canvas = anchor.window.contentView;
    BLGlassMenu *menu = [[self alloc] initWithFrame:NSMakeRect(0,0,300,180)];
    menu.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    menu.origin = [anchor convertPoint:point toView:canvas];
    menu.dropDown = dropdown;
    if (NSHeight(caret)>0) {
        menu.completionSource=(NSTextView *)anchor;
        menu.completionCaret=[anchor convertRect:caret toView:canvas];
    }
    menu.stack = [NSMutableArray arrayWithObject:commands];
    menu.wantsLayer = YES;
    menu.layer.shadowColor = BLRGB(0x29221D).CGColor;
    menu.layer.shadowOffset = CGSizeMake(0, -5);
    menu.layer.shadowOpacity = 0.22;
    menu.layer.shadowRadius = 14;
    NSView *surface = [[BLGlassSurface alloc] initWithFrame:menu.bounds];
    surface.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    surface.wantsLayer = YES;
    surface.layer.cornerRadius = 18;
    surface.layer.masksToBounds = YES;
    surface.layer.cornerCurve = kCACornerCurveContinuous;
    BOOL opaque = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
    surface.layer.backgroundColor = [BLRGB(0xFFFEFB) colorWithAlphaComponent:opaque ? 1 : 0.28].CGColor;
    surface.layer.borderColor = [ink() colorWithAlphaComponent:0.10].CGColor;
    surface.layer.borderWidth = 0.5;
    menu.surface = surface;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:menu.bounds];
        glass.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        glass.cornerRadius = 18;
        glass.style = NSGlassEffectViewStyleRegular;
        [menu addSubview:glass];
    } else
#endif
    {
        NSVisualEffectView *blur = [[NSVisualEffectView alloc] initWithFrame:menu.bounds];
        blur.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        blur.blendingMode = NSVisualEffectBlendingModeWithinWindow;
        blur.material = NSVisualEffectMaterialPopover;
        blur.state = NSVisualEffectStateActive;
        blur.wantsLayer = YES;
        blur.layer.cornerRadius = 18;
        blur.layer.masksToBounds = YES;
        [menu addSubview:blur];
    }
    [menu addSubview:surface];
    menu.scroll = [[NSScrollView alloc] initWithFrame:NSInsetRect(menu.bounds,6,6)];
    menu.scroll.drawsBackground = NO;
    menu.scroll.hasVerticalScroller = YES;
    menu.scroll.autohidesScrollers = YES;
    menu.scroll.scrollerStyle = NSScrollerStyleOverlay;
    [surface addSubview:menu.scroll];
    [canvas addSubview:menu positioned:NSWindowAbove relativeTo:nil];
    [menu rebuild];
    if (!switching && BLMotionEnabled()) {
        CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
        fade.fromValue = @0.15;
        fade.toValue = @1;
        fade.duration = 0.105;
        [menu.layer addAnimation:fade forKey:@"open"];
    }
    return menu;
}

- (void)dismiss:(NSNotification *)note { (void)note; [BLGlassMenu close]; }

- (void)rebuild {
    [self dismissChild];
    self.hasPointer=NO;
    [self clearItemPreview];
    NSMenu *commands = self.stack.lastObject;
    NSMutableArray *list = [commands.itemArray mutableCopy];
    if (self.stack.count > 1) {
        NSMenuItem *back = [[NSMenuItem alloc] initWithTitle:commands.title action:NULL keyEquivalent:@""];
        back.image = [NSImage imageWithSystemSymbolName:@"chevron.left" accessibilityDescription:@"Back"];
        [list insertObject:NSMenuItem.separatorItem atIndex:0];
        [list insertObject:back atIndex:0];
    }
    BOOL completing=self.completionSource!=nil;
    CGFloat width = MIN(round((completing ? 276 : 306)*BLInterfaceScale()),NSWidth(self.superview.bounds)-20);
    CGFloat y = 0;
    BLFlippedList *document = [[BLFlippedList alloc] initWithFrame:NSMakeRect(0,0,width-12,1)];
    self.items = [NSMutableArray array];
    self.selected = -1;
    self.typeahead = @"";
    for (NSMenuItem *item in list) {
        if (item.hidden) continue;
        if (item.action && [item.target respondsToSelector:@selector(validateMenuItem:)] && commands.autoenablesItems) {
            item.enabled = [(id<NSMenuItemValidation>)item.target validateMenuItem:item];
        }
        if (item.separatorItem) {
            NSView *rule = [[NSView alloc] initWithFrame:NSMakeRect(13,y+4,width-38,1)];
            rule.wantsLayer = YES;
            rule.layer.backgroundColor = [ink() colorWithAlphaComponent:0.11].CGColor;
            [document addSubview:rule];
            y += 9;
            continue;
        }
        BLGlassRow *row = [[BLGlassRow alloc] initWithFrame:NSMakeRect(0,y,width-12,ceil((completing ? 26 : 32)*BLInterfaceScale()))];
        row.command = item;
        row.completion = completing;
        row.title = item.title;
        row.toolTip = item.toolTip;
        row.bordered = NO;
        row.target = self;
        row.action = @selector(choose:);
        row.enabled = item.enabled || (self.stack.count > 1 && item == list.firstObject);
        row.tag = self.items.count;
        [row setAccessibilityLabel:item.title];
        [document addSubview:row];
        [self.items addObject:row];
        y += NSHeight(row.frame);
    }
    CGFloat full = NSHeight(self.superview.bounds);
    CGFloat height = MIN(y+12,full-20);
    CGFloat down = self.superview.flipped ? full-self.origin.y : self.origin.y;
    CGFloat up = full-down;
    // Never move an overflowing menu away from the click. Anchor its near
    // edge to the pointer and scroll long lists within the available space.
    BOOL opensUp = height > down-10 && up > down && (completing || !self.dropDown || down<116);
    if (completing && opensUp) up-=NSHeight(self.completionCaret)+6;
    height = MIN(height,MAX(74,(opensUp ? up : down)-10));
    BOOL searching = [commands.title isEqual:@"Search the menus"];
    if (searching || completing) {
        for (BLGlassRow *row in self.items) if (row.enabled) { [self highlight:row.tag]; break; }
    }
    CGFloat top = (self.superview.flipped != opensUp) ? self.origin.y : self.origin.y-height;
    if (completing && opensUp) top+=self.superview.flipped ? -NSHeight(self.completionCaret)-6 : NSHeight(self.completionCaret)+6;
    CGFloat left = self.origin.x;
    if (!self.dropDown && left+width+10>NSWidth(self.superview.bounds) && left>width+10) left -= width;
    self.frame = NSMakeRect(MAX(10,MIN(left,NSWidth(self.superview.bounds)-width-10)),
        MAX(10,MIN(top,NSHeight(self.superview.bounds)-height-10)),width,height);
    self.surface.needsDisplay = YES;
    self.scroll.frame = NSInsetRect(self.bounds,6,6);
    [document setFrameSize:NSMakeSize(width-12,y)];
    self.scroll.documentView = document;
    [document scrollPoint:NSZeroPoint];
    CGPathRef path = CGPathCreateWithRoundedRect(self.bounds,18,18,NULL);
    self.layer.shadowPath = path;
    CGPathRelease(path);
}

- (void)clearItemPreview {
    [self.hoverTimer invalidate]; self.hoverTimer=nil;
    [(id<BLMenuPreview>)self.previewTarget previewGlassItem:nil]; self.previewTarget=nil;
}
- (void)highlight:(NSInteger)index {
    if (index == self.selected) return;
    [self dismissChild];
    [self clearItemPreview];
    self.selected = index;
    if (index>=0 && (NSUInteger)index<self.items.count) {
        BLGlassRow *hit=self.items[index]; NSMenuItem *i=hit.command;
        if (hit.enabled && i.submenu && NSApp.currentEvent.type==NSEventTypeMouseMoved) {
            __weak BLGlassMenu *weakMenu=self;
            self.hoverTimer=[NSTimer scheduledTimerWithTimeInterval:BLPopoverDelay(self.window,.29) repeats:NO block:^(NSTimer *t){
                (void)t; BLGlassMenu *m=weakMenu;
                if (m && m.superview && m.selected==index) [m choose:hit];
            }];
        } else if (hit.enabled && [i.target respondsToSelector:@selector(previewGlassItem:)]) {
            __weak BLGlassMenu *weakMenu=self;
            self.hoverTimer=[NSTimer scheduledTimerWithTimeInterval:BLPopoverDelay(self.window,.15) repeats:NO block:^(NSTimer *t){
                (void)t; BLGlassMenu *m=weakMenu;
                if (!m || !m.superview || m.selected!=index) return;
                m.previewTarget=i.target;
                [(id<BLMenuPreview>)i.target previewGlassItem:i];
            }];
        }
    }
    for (BLGlassRow *row in self.items) {
        row.selected = row.tag == index && row.enabled;
        row.needsDisplay = YES;
    }
}

- (void)cancelGrace {
    [self.graceTimer invalidate];
    self.graceTimer=nil;
}
- (void)dismissChild {
    [self cancelGrace];
    [self.childMenu dismissChild];
    [self.childMenu clearItemPreview];
    [self.childMenu removeFromSuperview];
    self.childMenu=nil;
}
- (BOOL)showChildForRow:(BLGlassRow *)row {
    NSView *canvas=self.superview;
    CGFloat width=NSWidth(self.bounds);
    BOOL left=self.parentMenu && NSMinX(self.frame)<NSMinX(self.parentMenu.frame);
    BOOL fitsRight=NSMaxX(self.frame)+width+13<=NSWidth(canvas.bounds);
    BOOL fitsLeft=NSMinX(self.frame)>=width+13;
    if (!self.parentMenu) left=!fitsRight;
    // At the window edge keep the in-place submenu and Back row. Never
    // cover an ancestor panel or shrink its scrollable list to a sliver.
    if (left ? !fitsLeft : !fitsRight) return NO;
    [self highlight:row.tag];
    [self clearItemPreview];
    if (self.childMenu) return YES;
    NSRect anchor=[row convertRect:row.bounds toView:canvas];
    CGFloat x=left ? NSMinX(self.frame)-width-3 : NSMaxX(self.frame)+3;
    NSPoint origin=NSMakePoint(x,canvas.flipped ? 10 : NSHeight(canvas.bounds)-10);
    BLGlassMenu *child=[BLGlassMenu panelWithCommands:row.command.submenu point:origin anchor:canvas dropdown:YES switching:NO caret:NSZeroRect];
    CGFloat y=canvas.flipped ? NSMinY(anchor)-6 : NSMaxY(anchor)+6-NSHeight(child.frame);
    [child setFrameOrigin:NSMakePoint(x,MAX(10,MIN(y,NSHeight(canvas.bounds)-NSHeight(child.frame)-10)))];
    child.parentMenu=self;
    self.childMenu=child;
    return YES;
}
// Keep the parent row selected when the pointer crosses its neighbours on
// the way to the child. A stationary pointer still selects the new row.
- (BOOL)deferRow:(NSInteger)index atPoint:(NSPoint)point {
    if (!self.childMenu || !self.hasPointer || index==self.selected) return NO;
    NSRect child=self.childMenu.frame;
    CGFloat edge=NSMinX(child)>NSMinX(self.frame) ? NSMinX(child) : NSMaxX(child);
    NSPoint from=self.graceTimer ? self.departure : self.lastPointer;
    if (fabs(edge-from.x)<1 || fabs(edge-point.x)>=fabs(edge-self.lastPointer.x)) return NO;
    CGFloat fraction=(point.x-from.x)/(edge-from.x);
    if (fraction<=0 || fraction>1) return NO;
    CGFloat lower=from.y+(NSMinY(child)-from.y)*fraction-5;
    CGFloat upper=from.y+(NSMaxY(child)-from.y)*fraction+5;
    if (point.y<lower || point.y>upper) return NO;
    self.pendingRow=index;
    if (!self.graceTimer) {
        self.departure=from;
        __weak BLGlassMenu *weak=self;
        self.graceTimer=[NSTimer scheduledTimerWithTimeInterval:.30 repeats:NO block:^(NSTimer *timer){
            BLGlassMenu *menu=weak;
            if (menu && timer==menu.graceTimer) { [menu cancelGrace]; [menu highlight:menu.pendingRow]; }
        }];
    }
    return YES;
}
- (void)back {
    if (self.stack.count<=1 && self.parentMenu) { [self.parentMenu dismissChild]; return; }
    if (self.stack.count <= 1) { [BLGlassMenu close]; return; }
    [self.stack removeLastObject];
    [self rebuild];
}

- (void)choose:(BLGlassRow *)row {
    if (!row.enabled) return;
    NSMenuItem *item = row.command;
    if (item.submenu) {
        if ([self showChildForRow:row]) return;
        [self.stack addObject:item.submenu];
        [self rebuild];
    } else if (!item.action) {
        [self back];
    } else {
        [BLGlassMenu close];
        [NSApp sendAction:item.action to:item.target from:item];
    }
}

- (NSEvent *)handleEvent:(NSEvent *)event {
    NSWindow *eventWindow = event.window ?: NSApp.keyWindow;
    if (self.completionSource && event.type==NSEventTypeKeyDown) {
        NSEventModifierFlags modifiers=event.modifierFlags &
            (NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagShift);
        if (eventWindow!=self.window || self.window.firstResponder!=self.completionSource) {
            [BLGlassMenu close];
            return event;
        }
        switch (event.keyCode) {
            case 53:
                if (!modifiers) { [BLGlassMenu close]; return nil; }
                break;
            case 36: case 48: case 76:
                if (!modifiers && self.selected>=0) { [self choose:self.items[self.selected]]; return nil; }
                break;
            case 125: case 126:
                if (!modifiers) break; // Use the regular menu's arrow navigation.
                [BLGlassMenu close];
                return event;
            default:
                if (!(modifiers & (NSEventModifierFlagCommand|NSEventModifierFlagControl)) &&
                    (event.keyCode==51 || (event.characters.length &&
                      ![NSCharacterSet.controlCharacterSet characterIsMember:[event.characters characterAtIndex:0]] &&
                      (event.keyCode<115 || event.keyCode>126)))) return event;
                break;
        }
        if (event.keyCode!=125 && event.keyCode!=126) { [BLGlassMenu close]; return event; }
    }
    if (self.siblings.count && eventWindow == self.window &&
        (event.type == NSEventTypeMouseMoved || event.type == NSEventTypeLeftMouseDown)) {
        for (NSButton *button in self.siblings) {
            if (!button.enabled || button.hiddenOrHasHiddenAncestor ||
                !NSPointInRect([button convertPoint:event.locationInWindow fromView:nil],button.bounds)) continue;
            if (button != self.trigger) [button sendAction:button.action to:button.target];
            else if (event.type == NSEventTypeLeftMouseDown) [BLGlassMenu close];
            return event.type == NSEventTypeMouseMoved ? event : nil;
        }
    }
    if (self.childMenu) {
        NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
        BOOL keyboard=event.type==NSEventTypeKeyDown;
        if (keyboard || (eventWindow==self.window && !NSPointInRect(p,self.bounds))) {
            if (keyboard || NSPointInRect([self.superview convertPoint:event.locationInWindow fromView:nil],self.childMenu.frame))
                [self cancelGrace];
            return [self.childMenu handleEvent:event];
        }
        if (event.type==NSEventTypeScrollWheel) [self dismissChild];
    }
    if (event.type == NSEventTypeKeyDown) {
        unsigned short key = event.keyCode;
        if (self.siblings.count && self.stack.count == 1 && (key == 123 ||
            (key == 124 && (self.selected < 0 || !self.items[self.selected].command.submenu)))) {
            NSInteger count = self.siblings.count, index = [self.siblings indexOfObject:self.trigger];
            if (index == NSNotFound) return event;
            NSButton *next = self.siblings[(index+(key == 124 ? 1 : count-1))%count];
            [next sendAction:next.action to:next.target];
            return nil;
        }
        BOOL searching = [self.stack.lastObject.title isEqual:@"Search the menus"];
        if (searching && key != 125 && key != 126 && key != 36 && key != 76) {
            if (key == 53) [BLGlassMenu close];
            return event;
        }
        if (key == 53 || key == 123) [self back];
        else if ((key == 125 || key == 126) && self.items.count) {
            NSInteger count = self.items.count;
            NSInteger index = self.selected;
            for (NSInteger i = 0; i < count; i++) {
                index = key == 125 ? (index+1)%count : (index <= 0 ? count-1 : index-1);
                if (self.items[index].enabled) break;
            }
            [self highlight:index];
            [self.items[index] scrollRectToVisible:self.items[index].bounds];
        } else if (key == 36 || key == 76 || key == 124) {
            if (self.selected >= 0) [self choose:self.items[self.selected]];
        } else if ([self.stack.lastObject.title isEqual:@"Font"] && event.characters.length &&
                   !(event.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)) &&
                   ![event.characters rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].length) {
            if (event.timestamp - self.lastType > 0.85) self.typeahead = @"";
            self.lastType = event.timestamp;
            self.typeahead = [self.typeahead stringByAppendingString:event.characters];
            for (BLGlassRow *row in self.items) {
                if (row.enabled && row.command.action && [row.title rangeOfString:self.typeahead
                    options:NSAnchoredSearch|NSCaseInsensitiveSearch|NSDiacriticInsensitiveSearch].location == 0) {
                    [self highlight:row.tag];
                    [row scrollRectToVisible:row.bounds];
                    break;
                }
            }
        } else {
            [BLGlassMenu close];
            return event;
        }
        return nil;
    }
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    BOOL inside = eventWindow == self.window && NSPointInRect(point,self.bounds);
    if (event.type == NSEventTypeMouseMoved) {
        NSInteger index = -1;
        NSPoint local = [self.scroll.documentView convertPoint:point fromView:self];
        if (inside) for (BLGlassRow *row in self.items) if (NSPointInRect(local,row.frame)) { index = row.tag; break; }
        NSPoint canvas=[self.superview convertPoint:event.locationInWindow fromView:nil];
        BOOL defer=inside && [self deferRow:index atPoint:canvas];
        self.lastPointer=canvas;
        self.hasPointer=inside;
        if (!defer) {
            [self cancelGrace];
            if (self.completionSource ? index>=0 : inside || ![self.stack.lastObject.title isEqual:@"Search the menus"])
                [self highlight:index];
        }
    } else if (!inside) {
        NSView *canvas = self.superview;
        [BLGlassMenu close];
        if (event.type == NSEventTypeLeftMouseDown && eventWindow == canvas.window) {
            NSView *hit = [canvas hitTest:[canvas.superview convertPoint:event.locationInWindow fromView:nil]];
            for (NSView *v = hit; v; v = v.superview) {
                if ([v isKindOfClass:NSButton.class] || [v isKindOfClass:NSTextField.class] ||
                    [v isKindOfClass:NSTextView.class] || [v isKindOfClass:NSTableView.class]) return event;
            }
            return nil;
        }
    }
    return event;
}
@end

// NSApplication can dispatch shortcuts to the system menu before the
// window receives a keyDown. Route our own editors and sheets explicitly.
@implementation BLApplication

- (BOOL)handleFieldShortcut:(NSEvent *)event window:(NSWindow *)window {
    if (![window.firstResponder isKindOfClass:NSTextView.class]) return NO;
    NSTextView *field = (NSTextView *)window.firstResponder;
    if (!field.isFieldEditor && ![field conformsToProtocol:@protocol(BLPlainTextMenu)] && [window isKindOfClass:BLCommandWindow.class]) return NO;
    if (field.hasMarkedText) return NO;
    NSEventModifierFlags flags = event.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagOption|
        NSEventModifierFlagShift|NSEventModifierFlagControl);
    if ((flags & ~NSEventModifierFlagShift) != NSEventModifierFlagCommand) return NO;
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    BOOL shift = (flags & NSEventModifierFlagShift) != 0;
    if (!shift && [key isEqual:@"a"]) [field selectAll:nil];
    else if (!shift && [key isEqual:@"c"]) [field copy:nil];
    else if (!field.editable) return NO;
    else if (!shift && [key isEqual:@"x"]) [field cut:nil];
    else if ([key isEqual:@"v"]) [field pasteAsPlainText:nil];
    else if (!shift && [key isEqual:@"z"]) [field.undoManager undo];
    else if ((shift && [key isEqual:@"z"]) || (!shift && [key isEqual:@"y"])) [field.undoManager redo];
    else return NO;
    return YES;
}

- (BOOL)showFieldMenu:(NSEvent *)event window:(NSWindow *)window {
    NSView *canvas = window.contentView;
    NSView *hit = [canvas hitTest:[canvas.superview convertPoint:event.locationInWindow fromView:nil]];
    NSTextView *editor = nil;
    for (NSView *view = hit; view && view != canvas; view = view.superview) {
        if ([view isKindOfClass:NSTextView.class]) {
            if (![(NSTextView *)view isFieldEditor] && ![view conformsToProtocol:@protocol(BLPlainTextMenu)]) return NO;
            editor = (NSTextView *)view;
            break;
        }
        if ([view isKindOfClass:NSTextField.class] && [(NSTextField *)view isSelectable]) {
            NSTextField *field = (NSTextField *)view;
            [window makeFirstResponder:field];
            editor = (NSTextView *)field.currentEditor;
            break;
        }
    }
    if (!editor) return NO;
    NSMenu *commands = [NSMenu new];
    commands.autoenablesItems = NO;
    if (editor.editable) {
        NSMenuItem *undo = [commands addItemWithTitle:@"Undo" action:@selector(undo) keyEquivalent:@"z"];
        undo.target = editor.undoManager;
        undo.enabled = editor.undoManager.canUndo;
        NSMenuItem *redo = [commands addItemWithTitle:@"Redo" action:@selector(redo) keyEquivalent:@"z"];
        redo.target = editor.undoManager;
        redo.keyEquivalentModifierMask = NSEventModifierFlagCommand|NSEventModifierFlagShift;
        redo.enabled = editor.undoManager.canRedo;
        [commands addItem:NSMenuItem.separatorItem];
        [commands addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"].target = editor;
    }
    [commands addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"].target = editor;
    [commands itemWithTitle:@"Copy"].enabled = [commands itemWithTitle:@"Cut"].enabled = editor.selectedRange.length > 0;
    if (editor.editable) [commands addItemWithTitle:@"Paste" action:@selector(pasteAsPlainText:) keyEquivalent:@"v"].target = editor;
    [commands addItem:NSMenuItem.separatorItem];
    [commands addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"].target = editor;
    [BLGlassMenu show:commands at:[canvas convertPoint:event.locationInWindow fromView:nil] inView:canvas];
    return YES;
}

- (void)sendEvent:(NSEvent *)event {
    BOOL key = event.type == NSEventTypeKeyDown;
    BOOL secondary = event.type == NSEventTypeRightMouseDown ||
        (event.type == NSEventTypeLeftMouseDown && (event.modifierFlags & NSEventModifierFlagControl));
    if (!current && (key || secondary)) {
        NSWindow *window = event.window ?: self.keyWindow;
        BOOL main = [window isKindOfClass:BLCommandWindow.class];
        BOOL sheet = [window.sheetParent isKindOfClass:BLCommandWindow.class] && ![window isKindOfClass:NSSavePanel.class];
        if ((main || sheet) && !window.attachedSheet) {
            if (secondary && [self showFieldMenu:event window:window]) return;
            if (key && [self handleFieldShortcut:event window:window]) return;
            if (key && main) {
                BLCommandWindow *appWindow = (BLCommandWindow *)window;
                if (appWindow.shortcut && appWindow.shortcut(event)) return;
            }
        }
    }
    [super sendEvent:event];
}

@end

@implementation BLCommandWindow
- (BOOL)performKeyEquivalent:(NSEvent *)event {
    if (![NSApp isKindOfClass:BLApplication.class] && !current && !self.attachedSheet &&
        self.shortcut && self.shortcut(event)) return YES;
    return [super performKeyEquivalent:event];
}
@end
