#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <IOKit/ps/IOPowerSources.h>
#import <notify.h>
#import <dlfcn.h>

static inline NSColor *BLRGB(unsigned hex) {
    return [NSColor colorWithSRGBRed:((hex >> 16) & 255) / 255.0
                               green:((hex >> 8) & 255) / 255.0
                                blue:(hex & 255) / 255.0 alpha:1];
}

// The brand mark and ink use brubru’s warm neutrals. The document canvas is white.
static inline NSColor *BLPrimary(void) { return BLRGB(0x1E1A15); }
static inline NSColor *BLPrimaryForeground(void) { return BLRGB(0xFCFAF4); }
static inline NSColor *ink(void) { return BLRGB(0x1A1612); }
static inline NSColor *muted(void) { return BLRGB(0x646B76); }
static inline NSColor *lineColor(void) { return BLRGB(0xE3E6EB); }
static inline NSColor *pageColor(void) { return BLRGB(0xFFFFFF); }
static inline NSColor *sidebarColor(void) { return BLRGB(0xF7F8FA); }
static inline NSColor *BLSelection(void) { return BLRGB(0xE4ECFB); }
static inline NSColor *BLAccent(void) { return BLRGB(0x2864D7); }
static inline CGFloat BLInterfaceScale(void) {
    CGFloat factor=[NSUserDefaults.standardUserDefaults doubleForKey:@"BLInterfaceScale"];
    return factor>=.9 && factor<=1.2 ? factor : 1;
}
static inline BOOL BLBatterySource(CFStringRef type) {
    return type && CFEqual(type,CFSTR(kIOPMBatteryPowerKey));
}
// Query IOKit on demand and invalidate the snapshot when AC power changes.
// Standalone editor test hosts share this header and need no additional framework links.
static inline BOOL BLOnBattery(void) {
    static dispatch_once_t once;
    static __typeof__(&IOPSCopyPowerSourcesInfo) snapshot;
    static __typeof__(&IOPSGetProvidingPowerSourceType) provider;
    static int token=-1;
    static BOOL battery;
    static NSTimeInterval checked;
    dispatch_once(&once,^{
        void *kit=dlopen("/System/Library/Frameworks/IOKit.framework/IOKit",RTLD_LAZY|RTLD_LOCAL);
        if (kit) {
            snapshot=dlsym(kit,"IOPSCopyPowerSourcesInfo");
            provider=dlsym(kit,"IOPSGetProvidingPowerSourceType");
        }
        if (notify_register_check(kIOPSNotifyPowerSource,&token)!=NOTIFY_STATUS_OK) token=-1;
    });
    if (!snapshot || !provider) return NO;
    @synchronized(NSProcessInfo.processInfo) {
        int changed=0;
        NSTimeInterval now=NSProcessInfo.processInfo.systemUptime;
        BOOL subscribed=token>=0 && notify_check(token,&changed)==NOTIFY_STATUS_OK;
        if (!checked || changed || now-checked>(subscribed ? 60 : 3)) {
            CFTypeRef info=snapshot();
            CFStringRef source=info ? provider(info) : NULL;
            battery=BLBatterySource(source);
            if (info) CFRelease(info);
            checked=now;
        }
        return battery;
    }
}
static inline BOOL BLConserveEnergy(void) {
    return [NSUserDefaults.standardUserDefaults boolForKey:@"BLEconomize"] &&
        (NSProcessInfo.processInfo.lowPowerModeEnabled || BLOnBattery());
}
static inline BOOL BLMotionEnabled(void) {
    return !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion && !BLConserveEnergy();
}

// Animate the presentation layer only. The destination has its final
// geometry immediately so typing, selection and scrolling stay responsive.
static inline void BLReveal(NSView *view, CGFloat x, CGFloat y) {
    if (!view.window.visible || !BLMotionEnabled()) return;
    view.wantsLayer = YES;
    CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
    fade.fromValue = @0.4;
    fade.toValue = @1;
    CABasicAnimation *slide = [CABasicAnimation animationWithKeyPath:@"transform"];
    slide.fromValue = [NSValue valueWithCATransform3D:CATransform3DMakeTranslation(x,y,0)];
    slide.toValue = [NSValue valueWithCATransform3D:CATransform3DIdentity];
    CAAnimationGroup *group = [CAAnimationGroup animation];
    fade.duration = slide.duration = group.duration = 0.18;
    group.timingFunction = [CAMediaTimingFunction functionWithControlPoints:0.2 :0.76 :0.24 :1];
    group.animations = @[fade,slide];
    [view.layer addAnimation:group forKey:@"breathless.reveal"];
}

@interface BLPanelSearchField : NSSearchField
@end

@interface BLInputCell : NSTextFieldCell
@end

// Register only interface controls. Never walk document storage or change a
// writing view, source view, PDF, proof, font sample or attachment when scaling.
void BLUseInterfaceType(NSControl *control, CGFloat baseSize);
void BLUseInterfaceFont(NSControl *control, NSFont *baseFont);
void BLRefreshInterfaceType(void);
void BLStyleInput(NSTextField *field);
NSButton *BLActionButton(NSString *title, id target, SEL action, BOOL primary);

@interface BLHoverButton : NSButton
@property (nonatomic) BOOL emphasized;
@property (nonatomic) BOOL overflowHint;
@property (nonatomic, readonly) BOOL hovering;
- (void)refreshBackground;
@end

// The full wordmark and the square icon use the same unmodified SVG.
static inline NSData *BLBrandSource(void) {
    NSURL *resource = [NSBundle.mainBundle URLForResource:@"breathless" withExtension:@"svg"];
    if (resource) return [NSData dataWithContentsOfURL:resource];
    // The command-line build and the icon generator have no bundle.
#if defined(__has_embed)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
    static const unsigned char data[] = {
#embed "breathless.svg"
    };
#pragma clang diagnostic pop
    return [NSData dataWithBytesNoCopy:(void *)data length:sizeof(data) freeWhenDone:NO];
#else
    return [NSData dataWithContentsOfFile:@"native/breathless.svg"];
#endif
}

static inline NSImage *BLWordmark(void) {
    static NSImage *image;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        image = [[NSImage alloc] initWithData:BLBrandSource()];
    });
    return image;
}

static inline NSImage *BLInitial(void) {
    static NSImage *image;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        // The b and r overlap horizontally. Keep the two closed contours
        // of the b before rendering, so no part of the r reaches the icon.
        NSXMLDocument *svg = [[NSXMLDocument alloc] initWithData:BLBrandSource() options:0 error:NULL];
        NSXMLElement *root = svg.rootElement;
        NSXMLElement *path = [root elementsForName:@"path"].firstObject;
        NSXMLNode *outline = [path attributeForName:@"d"];
        NSArray *parts = [outline.stringValue componentsSeparatedByString:@"Z"];
        if (parts.count < 3) return;
        outline.stringValue = [NSString stringWithFormat:@"%@Z%@Z",parts[0],parts[1]];
        [root attributeForName:@"width"].stringValue = @"37.5938";
        [root attributeForName:@"height"].stringValue = @"52.8281";
        [root attributeForName:@"viewBox"].stringValue = @"0 0 37.5938 52.8281";
        image = [[NSImage alloc] initWithData:svg.XMLData];
    });
    return image;
}

static inline void BLDrawMark(NSRect frame) {
    CGFloat radius = NSWidth(frame)*0.23;
    [BLPrimary() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:frame xRadius:radius yRadius:radius] fill];

    NSImage *initial = BLInitial();
    CGFloat height = NSHeight(frame)*0.68;
    NSSize size = NSMakeSize(height*37.5938/52.8281,height);
    NSRect dest = NSMakeRect(NSMidX(frame)-size.width/2,NSMidY(frame)-size.height/2,size.width,size.height);
    [initial drawInRect:dest fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1
        respectFlipped:YES hints:@{NSImageHintInterpolation:@(NSImageInterpolationHigh)}];
}

static inline NSImage *BLMark(CGFloat size, CGFloat inset) {
    return [NSImage imageWithSize:NSMakeSize(size, size) flipped:NO drawingHandler:^BOOL(NSRect frame) {
        BLDrawMark(NSInsetRect(frame, inset, inset));
        return YES;
    }];
}
