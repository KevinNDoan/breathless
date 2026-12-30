#import <AppKit/AppKit.h>

// Plain text composers can opt into the field editor’s compact command set.
@protocol BLPlainTextMenu <NSObject>
@end

@interface BLApplication : NSApplication
@end

// In-window popovers use the same commands as the macOS menu bar.
@interface BLGlassMenu : NSView
+ (void)show:(NSMenu *)commands at:(NSPoint)point inView:(NSView *)anchor;
+ (void)show:(NSMenu *)commands below:(NSView *)button;
+ (void)show:(NSMenu *)commands below:(NSButton *)button trackingButtons:(NSArray<NSButton *> *)buttons;
// The caret is in the text view's coordinates. Typing stays in the editor.
+ (void)showCompletions:(NSMenu *)commands caret:(NSRect)caret inTextView:(NSTextView *)view;
+ (void)closeCompletionsInTextView:(NSTextView *)view;
+ (void)close;
@end

@interface BLCommandWindow : NSWindow
@property (nonatomic) NSTimeInterval popoverDelay;
@property (nonatomic) BOOL persistentControls;
@property (nonatomic, copy) BOOL (^shortcut)(NSEvent *event);
@end

static inline NSTimeInterval BLPopoverDelay(NSWindow *w, NSTimeInterval fallback) {
    if (![w isKindOfClass:BLCommandWindow.class]) return fallback;
    NSTimeInterval delay=[(BLCommandWindow *)w popoverDelay];
    return delay>0 ? MIN(2.5,MAX(.25,delay)) : fallback;
}
