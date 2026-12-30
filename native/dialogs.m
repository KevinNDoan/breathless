#import "dialogs.h"
#import "appearance.h"
#import "glass.h"

#import <QuartzCore/QuartzCore.h>

// A weak key keeps transient cells and closed sheets out of future updates.
// Retain the original font so multiple scale changes never compound.
static NSMapTable<NSControl *,NSFont *> *interfaceFonts(void) {
    static NSMapTable *fonts;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ fonts=[NSMapTable weakToStrongObjectsMapTable]; });
    return fonts;
}
static void applyInterfaceType(NSControl *control,NSFont *base,CGFloat factor) {
    if (!base) return;
    NSFont *font=[NSFont fontWithDescriptor:base.fontDescriptor size:base.pointSize*factor] ?: base;
    if (![control.font isEqual:font]) control.font=font;
    if ([control isKindOfClass:NSTextField.class]) {
        NSTextField *field=(NSTextField *)control;
        NSAttributedString *hint=field.placeholderAttributedString;
        NSFont *current=hint.length ? [hint attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] : nil;
        if (current && ![current isEqual:font]) {
            NSMutableAttributedString *scaled=hint.mutableCopy;
            [scaled addAttribute:NSFontAttributeName value:font range:NSMakeRange(0,hint.length)];
            field.placeholderAttributedString=scaled;
        }
        if (field.currentEditor && !field.currentEditor.richText) field.currentEditor.font=font;
    }
    control.superview.needsLayout=YES;
    control.needsDisplay=YES;
}
void BLUseInterfaceFont(NSControl *control,NSFont *font) {
    if (!control || !font) return;
    [interfaceFonts() setObject:font forKey:control];
    applyInterfaceType(control,font,BLInterfaceScale());
}
void BLUseInterfaceType(NSControl *control,CGFloat baseSize) {
    BLUseInterfaceFont(control,[NSFont systemFontOfSize:baseSize]);
}
void BLRefreshInterfaceType(void) {
    CGFloat factor=BLInterfaceScale();
    NSMapTable *fonts=interfaceFonts();
    for (NSControl *control in fonts.keyEnumerator.allObjects)
        applyInterfaceType(control,[fonts objectForKey:control],factor);
}

static void background(NSView *view, NSColor *color) {
    CALayer *layer = view.layer;
    if (!layer) return;
    CGColorRef previous = (layer.presentationLayer ?: layer).backgroundColor;
    if (previous && CGColorEqualToColor(previous,color.CGColor)) return;
    if (view.window && previous && BLMotionEnabled()) {
        CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"backgroundColor"];
        fade.fromValue = (__bridge id)previous;
        fade.toValue = (__bridge id)color.CGColor;
        fade.duration = 0.13;
        [layer addAnimation:fade forKey:@"hover"];
    }
    layer.backgroundColor = color.CGColor;
}

@interface BLHoverButton ()
@property (nonatomic,strong) NSTrackingArea *mouseArea;
@property (nonatomic, readwrite) BOOL hovering;
@end
@implementation BLHoverButton
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.bordered = NO;
        self.wantsLayer = YES;
        self.layer.cornerRadius = 7;
        self.layer.cornerCurve = kCACornerCurveContinuous;
        self.layer.backgroundColor = NSColor.clearColor.CGColor;
    }
    return self;
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.mouseArea) [self removeTrackingArea:self.mouseArea];
    self.mouseArea = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited |
        NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect owner:self userInfo:nil];
    [self addTrackingArea:self.mouseArea];
}
- (void)refreshBackground {
    background(self,self.emphasized ? BLRGB(0xE3E9F2) : self.hovering && self.enabled ? BLRGB(0xEEF1F5) : NSColor.clearColor);
}
- (void)drawRect:(NSRect)dirty {
    if (self.overflowHint) {
        NSGradient *hint=[[NSGradient alloc] initWithStartingColor:[muted() colorWithAlphaComponent:.02]
                                                    endingColor:[muted() colorWithAlphaComponent:.13]];
        [hint drawInRect:NSMakeRect(0,3,6,NSHeight(self.bounds)-6) angle:0];
    }
    [super drawRect:dirty];
}
- (void)setEmphasized:(BOOL)flag { _emphasized = flag; [self refreshBackground]; }
- (void)mouseEntered:(NSEvent *)event { (void)event; self.hovering = YES; [self refreshBackground]; }
- (void)mouseExited:(NSEvent *)event { (void)event; self.hovering = NO; [self refreshBackground]; }
- (void)viewDidHide { [super viewDidHide]; self.hovering = NO; [self refreshBackground]; }
@end

@interface BLDialogButton : BLHoverButton
@property BOOL primary;
@end
@implementation BLDialogButton
- (void)setEnabled:(BOOL)enabled { [super setEnabled:enabled]; [self refreshBackground]; }
- (void)refreshBackground {
    BOOL hover = self.enabled && self.hovering;
    NSColor *fill = hover ? BLRGB(0xF0F3F8) : NSColor.whiteColor;
    if (self.primary) fill = self.hasDestructiveAction ? BLRGB(hover ? 0xAA2F26 : 0xBF382D)
                                                       : (hover ? BLRGB(0x1B52BD) : BLAccent());
    background(self,self.enabled ? fill : BLRGB(0xE9EDF3));
    self.layer.borderWidth = self.primary ? 0 : 1;
    self.layer.borderColor = BLRGB(hover ? 0x9DA9BC : 0xC7CFDA).CGColor;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    if (self.highlighted) {
        [[NSColor.blackColor colorWithAlphaComponent:0.10] setFill];
        [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:8 yRadius:8] fill];
    }
    NSColor *color = !self.enabled ? muted() : self.primary ? NSColor.whiteColor : ink();
    NSDictionary *attrs = @{NSFontAttributeName:self.font,NSForegroundColorAttributeName:color};
    NSSize size = [self.title sizeWithAttributes:attrs];
    NSRect caption=NSInsetRect(self.bounds,6,0);
    caption.origin.y=round(NSMidY(self.bounds)-size.height/2);caption.size.height=ceil(size.height);
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.lineBreakMode=NSLineBreakByTruncatingTail;style.alignment=NSTextAlignmentCenter;
    [self.title drawInRect:caption withAttributes:@{NSFontAttributeName:self.font,NSForegroundColorAttributeName:color,NSParagraphStyleAttributeName:style}];
}
@end

NSButton *BLActionButton(NSString *title, id target, SEL action, BOOL primary) {
    BLDialogButton *button = [[BLDialogButton alloc] initWithFrame:NSZeroRect];
    button.title = title;
    button.target = target;
    button.action = action;
    BLUseInterfaceType(button,13);
    button.toolTip=title;
    button.primary = primary;
    button.layer.cornerRadius = 8;
    [button setAccessibilityLabel:title];
    [button refreshBackground];
    return button;
}

// Unbezeled search fields keep their native clear button and magnifier, but
// the default cell aligns their text to the top of a taller sidebar input.
@interface BLPanelSearchCell : NSSearchFieldCell
@end
@implementation BLPanelSearchCell
- (void)selectWithFrame:(NSRect)frame inView:(NSView *)view editor:(NSText *)editor delegate:(id)delegate
                  start:(NSInteger)start length:(NSInteger)length {
    [super selectWithFrame:[self drawingRectForBounds:frame] inView:view editor:editor delegate:delegate start:start length:length];
}
- (void)editWithFrame:(NSRect)frame inView:(NSView *)view editor:(NSText *)editor delegate:(id)delegate event:(NSEvent *)event {
    [super editWithFrame:[self drawingRectForBounds:frame] inView:view editor:editor delegate:delegate event:event];
}
- (NSRect)drawingRectForBounds:(NSRect)bounds {
    NSRect text=[super drawingRectForBounds:bounds];
    text.size.height=MIN(NSHeight(text),ceil(self.font.ascender-self.font.descender+self.font.leading)+1);
    text.origin.y=round(NSMidY(bounds)-NSHeight(text)*.5);
    return text;
}
@end
@implementation BLPanelSearchField
+ (Class)cellClass { return BLPanelSearchCell.class; }
@end

@implementation BLInputCell
- (void)selectWithFrame:(NSRect)frame inView:(NSView *)view editor:(NSText *)editor delegate:(id)delegate
                  start:(NSInteger)start length:(NSInteger)length {
    [super selectWithFrame:[self drawingRectForBounds:frame] inView:view editor:editor delegate:delegate start:start length:length];
}
- (void)editWithFrame:(NSRect)frame inView:(NSView *)view editor:(NSText *)editor delegate:(id)delegate event:(NSEvent *)event {
    [super editWithFrame:[self drawingRectForBounds:frame] inView:view editor:editor delegate:delegate event:event];
}
- (NSRect)drawingRectForBounds:(NSRect)bounds {
    NSRect r = [super drawingRectForBounds:bounds];
    CGFloat h = MIN(NSHeight(r),ceil(self.font.ascender-self.font.descender+self.font.leading)+2);
    r.origin.y += floor((NSHeight(r)-h)/2);
    r.size.height = h;
    return NSInsetRect(r,NSWidth(r)>100 ? 8 : 3,0);
}
- (void)editing:(NSNotification *)note {
    NSTextField *field = note.object;
    BOOL active = [note.name isEqual:NSControlTextDidBeginEditingNotification];
    field.layer.borderColor = (active ? BLAccent() : BLRGB(0xAEB9CA)).CGColor;
    field.layer.borderWidth = active ? 1.5 : 1;
}
@end

void BLStyleInput(NSTextField *field) {
    if (![interfaceFonts() objectForKey:field]) BLUseInterfaceFont(field,field.font ?: [NSFont systemFontOfSize:13]);
    // Preserve the specialized search cell (including the clear button).
    if (![field isKindOfClass:NSSearchField.class] && ![field.cell isKindOfClass:BLInputCell.class]) {
        BLInputCell *cell = [[BLInputCell alloc] initTextCell:field.stringValue];
        cell.font = field.font;
        cell.placeholderString = field.placeholderString;
        cell.alignment = field.alignment;
        cell.usesSingleLineMode = YES;
        cell.scrollable = YES;
        cell.lineBreakMode = field.lineBreakMode;
        cell.editable = field.editable;
        cell.selectable = field.selectable;
        cell.enabled = field.enabled;
        cell.target = field.target;
        cell.action = field.action;
        cell.tag = field.tag;
        field.cell = cell;
        for (NSNotificationName name in @[NSControlTextDidBeginEditingNotification, NSControlTextDidEndEditingNotification])
            [NSNotificationCenter.defaultCenter addObserver:cell selector:@selector(editing:) name:name object:field];
    }
    field.textColor = ink();
    field.bordered = field.bezeled = field.drawsBackground = NO;
    field.wantsLayer = YES;
    field.layer.cornerCurve = kCACornerCurveContinuous;
    field.layer.cornerRadius = 8;
    field.layer.borderWidth = 1;
    field.layer.borderColor = BLRGB(0xAEB9CA).CGColor;
    field.layer.backgroundColor = NSColor.whiteColor.CGColor;
    field.focusRingType = NSFocusRingTypeExterior;
}

// Use the same typography and field event handling as the main workspace.
// Destructive actions deliberately have no Return key equivalent.
@interface BLSheet : NSPanel
@end
@implementation BLSheet
- (void)finish:(NSButton *)button {
    [BLGlassMenu close];
    [self.sheetParent endSheet:self returnCode:button.tag];
}
- (void)cancelOperation:(id)sender {
    (void)sender;
    [BLGlassMenu close];
    [self.sheetParent endSheet:self returnCode:NSModalResponseCancel];
}
@end

static void present(NSWindow *window, NSString *title, NSString *detail, NSView *control, NSArray<NSString *> *actions,
                    BOOL destructive, void (^chosen)(NSInteger result)) {
    if (window.attachedSheet) return;
    [BLGlassMenu close];
    BOOL preview=[control isKindOfClass:NSScrollView.class];
    CGFloat width = MIN((preview ? 720 : 452)*MAX(1,BLInterfaceScale()),NSWidth(window.contentView.bounds)-16);
    CGFloat inner = width-48;
    BLSheet *panel = [[BLSheet alloc] initWithContentRect:NSMakeRect(0,0,width,240)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.titlebarAppearsTransparent = YES;
    panel.titleVisibility = NSWindowTitleHidden;
    panel.title = title;
    panel.backgroundColor = BLRGB(0xFBFCFE);
    NSTextField *heading = [NSTextField wrappingLabelWithString:title];
    heading.textColor = ink();
    heading.font = [NSFont systemFontOfSize:18*BLInterfaceScale()];
    NSString *symbol = destructive ? @"trash" : [title containsString:@"Rename"] ? @"pencil" :
        [title containsString:@"Date"] ? @"calendar" :
        [title localizedCaseInsensitiveContainsString:@"link"] ? @"link" : control ? @"square.and.pencil" : @"info.circle";
    NSImageView *mark = [NSImageView imageViewWithImage:[[NSImage imageWithSystemSymbolName:symbol
        accessibilityDescription:nil] imageWithSymbolConfiguration:[NSImageSymbolConfiguration
        configurationWithPointSize:16 weight:NSFontWeightRegular]]];
    mark.wantsLayer = YES;
    mark.contentTintColor = destructive ? BLRGB(0xB2392B) : BLAccent();
    mark.layer.cornerRadius = 9;
    mark.layer.backgroundColor = [mark.contentTintColor colorWithAlphaComponent:0.095].CGColor;
    [panel.contentView addSubview:mark];
    heading.preferredMaxLayoutWidth = inner-44;
    CGFloat headingHeight = ceil(heading.intrinsicContentSize.height);
    NSTextField *body = [NSTextField wrappingLabelWithString:detail ?: @""];
    body.font = [NSFont systemFontOfSize:13*BLInterfaceScale()];
    body.textColor = muted();
    body.preferredMaxLayoutWidth = inner;
    CGFloat bodyHeight = detail.length ? ceil(body.intrinsicContentSize.height)+2 : 0;
    body.selectable=YES; body.textColor=BLRGB(0x505B6C);
    body.toolTip = detail;
    CGFloat right = width-24;
    CGFloat buttonY = 20;
    for (NSUInteger i = 0; i < actions.count; i++) {
        BLDialogButton *button = (BLDialogButton *)BLActionButton(actions[i],panel,@selector(finish:),i == 0);
        button.font = [NSFont systemFontOfSize:13*BLInterfaceScale()];
        button.tag = i == 0 ? NSModalResponseOK : (i == 1 && actions.count == 3 ? 2 : NSModalResponseCancel);
        if (!i && !destructive) button.keyEquivalent = @"\r";
        if (button.tag == NSModalResponseCancel) button.keyEquivalent = @"\e";
        if (!i && destructive) button.hasDestructiveAction = YES;
        [button refreshBackground];
        CGFloat w = MIN(inner,MAX(84,ceil([button.title sizeWithAttributes:@{NSFontAttributeName:button.font}].width)+32));
        if (right-w < 23) { buttonY += 42; right = width-24; }
        button.frame = NSMakeRect(right-w,buttonY,w,34);
        [panel.contentView addSubview:button];
        right -= w+10;
    }
    CGFloat y = buttonY+54;
    if (control) {
        CGFloat h = preview ? MIN(470,MAX(74,NSHeight(window.contentView.bounds)-y-headingHeight-MIN(bodyHeight,70)-108)) : MAX(36,control.intrinsicContentSize.height);
        NSView *field = control;
        if ([control isKindOfClass:NSTextField.class]) {
            BLStyleInput((NSTextField *)control);
        } else if ([control isKindOfClass:NSDatePicker.class]) {
            // The native stepper aligns itself to the bottom of a tall cell.
            // Center the picker at its intrinsic height inside the field.
            field = [NSView new];
            field.wantsLayer = YES;
            field.layer.borderColor = BLRGB(0xAEB9CA).CGColor;
            field.layer.backgroundColor = NSColor.whiteColor.CGColor;
            field.layer.borderWidth = 1;
            field.layer.cornerRadius = 8;
            CGFloat pickerHeight = control.intrinsicContentSize.height;
            control.frame = NSMakeRect(5,floor((h-pickerHeight)/2),inner-11,pickerHeight);
            [field addSubview:control];
        }
        field.frame = NSMakeRect(24,y,inner,h);
        [panel.contentView addSubview:field];
        panel.initialFirstResponder = control;
        y += h+16;
    }
    if (detail.length) {
        CGFloat limit=MAX(48,MIN(280,NSHeight(window.contentView.bounds)-y-MAX(34,headingHeight)-86));
        if (bodyHeight<=limit) {
            body.frame=NSMakeRect(24,y,inner,bodyHeight);
            [panel.contentView addSubview:body];
        } else {
            NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(24,y,inner,limit)];
            scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES; scroll.drawsBackground=NO;
            body.preferredMaxLayoutWidth=inner-18;
            body.frame=NSMakeRect(0,0,inner-18,ceil(body.intrinsicContentSize.height)+6);
            scroll.documentView=body;
            [panel.contentView addSubview:scroll];
            [body scrollPoint:NSMakePoint(0,body.isFlipped ? 0 : NSHeight(body.bounds)-limit)];
            bodyHeight=limit;
        }
        y += bodyHeight+13;
    }
    CGFloat rowHeight = MAX(34,headingHeight);
    mark.frame = NSMakeRect(24,y+floor((rowHeight-34)/2),34,34);
    heading.frame = NSMakeRect(68,y+floor((rowHeight-headingHeight)/2),inner-44,headingHeight);
    [panel.contentView addSubview:heading];
    [panel setContentSize:NSMakeSize(width,y+rowHeight+16)];
    [window beginSheet:panel completionHandler:^(NSModalResponse result) {
        if (!chosen || result==NSModalResponseCancel) return;
        // A choice can immediately open another sheet, such as a save panel.
        if (window.attachedSheet==panel) dispatch_async(dispatch_get_main_queue(),^{ chosen(result); });
        else chosen(result);
    }];
    if ([control isKindOfClass:NSTextField.class]) [(NSTextField *)control selectText:nil];
}

void BLTextPromptWithAction(NSWindow *window, NSString *title, NSString *detail, NSString *initial,
                            NSString *action, void (^apply)(NSString *)) {
    NSTextField *field = [NSTextField textFieldWithString:initial ?: @""];
    BLUseInterfaceType(field,14);
    field.usesSingleLineMode = YES;
    [field setAccessibilityLabel:title];
    present(window,title,detail,field,@[action,@"Cancel"],NO,^(NSInteger result) {
        if (result == NSModalResponseOK) apply(field.stringValue);
    });
}

void BLTextPrompt(NSWindow *window, NSString *title, NSString *detail, NSString *initial, void (^apply)(NSString *)) {
    BLTextPromptWithAction(window,title,detail,initial,@"Save",apply);
}

void BLDatePrompt(NSWindow *window, NSString *title, NSString *actionTitle, NSDateFormatter *dateKey,
                  NSString *initial, void (^apply)(NSString *)) {
    NSDatePicker *picker = [NSDatePicker new];
    picker.datePickerStyle = NSDatePickerStyleTextFieldAndStepper;
    picker.presentsCalendarOverlay = NO;
    BLUseInterfaceType(picker,13);
    picker.bezeled = NO;
    picker.drawsBackground = NO;
    picker.datePickerElements = NSDatePickerElementFlagYearMonthDay;
    picker.calendar = dateKey.calendar;
    picker.timeZone = dateKey.timeZone;
    NSDateFormatter *local = [dateKey copy];
    local.timeZone = NSTimeZone.localTimeZone;
    picker.dateValue = [dateKey dateFromString:initial.length ? initial : [local stringFromDate:NSDate.date]];
    [picker setAccessibilityLabel:title];
    present(window,title,@"",picker,@[actionTitle,@"Cancel"],NO,^(NSInteger result) {
        if (result == NSModalResponseOK) apply([dateKey stringFromDate:picker.dateValue]);
    });
}

void BLConfirmDeletion(NSWindow *window, NSString *title, NSString *detail, NSString *actionTitle, void (^apply)(void)) {
    present(window,title,detail,nil,@[actionTitle,@"Cancel"],YES,^(NSInteger result) {
        if (result == NSModalResponseOK) apply();
    });
}

void BLMessage(NSWindow *window, NSString *title, NSString *detail) {
    present(window,title,detail,nil,@[@"OK"],NO,nil);
}

void BLChoice(NSWindow *window, NSString *title, NSString *detail, NSString *primary, NSString *secondary,
              void (^choice)(BOOL primary)) {
    NSArray *actions=[secondary isEqual:@"Cancel"] ? @[primary,secondary] : @[primary,secondary,@"Cancel"];
    present(window,title,detail,nil,actions,NO,^(NSInteger result) {
        choice(result == NSModalResponseOK);
    });
}

void BLRevisionPreview(NSWindow *parent, NSString *title, NSAttributedString *body, void (^restore)(void)) {
    NSScrollView *scroll=[NSTextView scrollableTextView];
    scroll.borderType=NSBezelBorder;
    NSTextView *view=scroll.documentView;
    view.editable=NO;
    view.textContainerInset=NSMakeSize(14,14);
    view.usesAdaptiveColorMappingForDarkAppearance=NO;
    [view.textStorage setAttributedString:body];
    [view setAccessibilityLabel:@"Draft before this edit"];
    present(parent,@"Undo history",title,scroll,@[@"Restore",@"Cancel"],NO,^(NSInteger result) {
        if (result==NSModalResponseOK) restore();
    });
}

#import "reviewrows.inc"

// Let typing continue immediately. Both actions stay in the window's key
// loop and the receipt stays open while either button has keyboard focus.
@interface BLReceipt : NSVisualEffectView
@property (nonatomic,strong) NSURL *url;
@end
@implementation BLReceipt
- (void)perform:(NSButton *)button {
    if (button.tag==1) [NSWorkspace.sharedWorkspace openURL:self.url];
    else [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[self.url]];
    [self removeFromSuperview];
}
- (void)expire {
    if (!self.superview) return;
    NSResponder *focus=self.window.firstResponder;
    if (([focus isKindOfClass:NSView.class] && [(NSView *)focus isDescendantOf:self]) ||
        NSPointInRect([self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil],self.bounds)) {
        [self performSelector:@selector(expire) withObject:nil afterDelay:3];
    } else [self removeFromSuperview];
}
@end

void BLExportReceipt(NSWindow *window, NSURL *url, NSString *revision) {
    if (!window.visible || !url.isFileURL) return;
    NSView *v=window.contentView;
    for (NSView *s in v.subviews.copy) if ([s isKindOfClass:BLReceipt.class]) [s removeFromSuperview];
    CGFloat w=MAX(262,MIN(NSWidth(v.bounds)-30,530)),h=56;
    BLReceipt *receipt=[[BLReceipt alloc] initWithFrame:NSMakeRect((NSWidth(v.bounds)-w)/2,v.isFlipped ? NSHeight(v.bounds)-h-24 : 24,w,h)];
    receipt.url=url;
    receipt.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin|(v.isFlipped ? NSViewMinYMargin : NSViewMaxYMargin);
    receipt.material=NSVisualEffectMaterialPopover; receipt.blendingMode=NSVisualEffectBlendingModeWithinWindow;
    receipt.wantsLayer=YES; receipt.layer.cornerRadius=15; receipt.layer.borderColor=lineColor().CGColor; receipt.layer.borderWidth=1;
    NSTextField *file=[NSTextField labelWithString:revision ?: [NSString stringWithFormat:@"Saved %@",url.lastPathComponent]];
    file.lineBreakMode=NSLineBreakByTruncatingMiddle; file.toolTip=url.path;
    file.frame=NSMakeRect(16,18,w-232,20); [receipt addSubview:file];
    NSButton *open=BLActionButton(@"Open",receipt,@selector(perform:),YES);
    NSButton *reveal=BLActionButton(@"Reveal in Finder",receipt,@selector(perform:),NO);
    open.tag=1; open.frame=NSMakeRect(w-81,12,69,32); reveal.frame=NSMakeRect(w-215,12,128,32);
    for (NSButton *button in @[open,reveal]) {
        button.keyEquivalent=button==open ? @"o" : @"r";
        button.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagShift;
        button.toolTip=[button.title stringByAppendingString:button==open ? @"   ⇧⌥⌘O" : @"   ⇧⌥⌘R"];
        [receipt addSubview:button];
    }
    [v addSubview:receipt positioned:NSWindowAbove relativeTo:nil]; BLReveal(receipt,0,6);
    NSAccessibilityPostNotificationWithUserInfo(receipt,NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey:file.stringValue,NSAccessibilityPriorityKey:@(NSAccessibilityPriorityMedium)});
    [receipt performSelector:@selector(expire) withObject:nil afterDelay:9];
}
