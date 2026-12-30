#import "inspector.h"
#import "binder.h"
#import "glass.h"

static void check(BOOL ok, NSString *message) {
    if (!ok) { NSLog(@"Inspector test failed. %@",message); exit(1); }
}
static void click(NSButton *button) {
    check(button.enabled && [button sendAction:button.action to:button.target],@"Action enabled");
}
static void snapshot(NSView *view, NSString *name) {
    [view layoutSubtreeIfNeeded];
    NSString *folder = NSProcessInfo.processInfo.environment[@"BL_INSPECTOR_TEST_OUTPUT"];
    if (!folder) return;
    NSBitmapImageRep *bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
    [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[folder stringByAppendingPathComponent:name] atomically:YES];
}

int main(void) {
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,254,620)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLInspector *inspector = [[BLInspector alloc] initWithFrame:window.contentView.bounds];
        window.contentView = inspector;
        BLBinder *book = BLBinder.starter;
        BLPart *scene = [book section:book.options[@"active"]];
        scene.data[@"title"] = @"The first ferry";
        scene.data[@"body"] = @"The ferry pulled in just as we arrived. On the far side of the water, a flock of birds wheeled out to sea.";
        __block NSInteger edits = 0;
        __block NSString *request;
        inspector.changed = ^{ edits++; };
        inspector.action = ^(NSString *event) {
            request = event;
            if ([event isEqual:@"snapshot"]) {
                NSDictionary *version = @{@"body":scene.body,@"rtfd":@"",@"title":@"Before the second draft"};
                scene.data[@"snapshots"] = @[version];
            }
        };
        [inspector inspect:scene readOnly:NO];
        [inspector layoutSubtreeIfNeeded];
        NSArray *tabs = [inspector valueForKey:@"tabs"];
        NSDictionary<NSString *,NSScrollView *> *areas = [inspector valueForKey:@"areas"];
        NSDictionary<NSString *,NSTextField *> *fields = [inspector valueForKey:@"fields"];
        NSTextView *summary = areas[@"synopsis"].documentView, *notes = areas[@"notes"].documentView;
        [window makeFirstResponder:summary];
        [summary insertText:@"Mira meets her brother at the pier. Both of them have a different reason for coming home." replacementRange:NSMakeRange(0,0)];
        [window makeFirstResponder:notes];
        [notes insertText:@"Keep the opening quiet. Leave room for the reader to notice the name on the ticket.\n\nCheck the crossing time before the next draft." replacementRange:NSMakeRange(0,0)];
        check(edits>=2 && [scene.data[@"synopsis"] isEqual:summary.string] && [scene.data[@"notes"] isEqual:notes.string],@"Notes sync immediately");
        snapshot(inspector,@"notes.png");
        click([inspector valueForKey:@"notes"]);
        [inspector layoutSubtreeIfNeeded];
        check(areas[@"notes"].hidden,@"Notes disclosure");
        click([inspector valueForKey:@"notes"]);
        click(tabs[1]);
        [inspector layoutSubtreeIfNeeded];
        [window makeFirstResponder:fields[@"keywords"]];
        [(NSTextView *)fields[@"keywords"].currentEditor insertText:@"family, coast, travel" replacementRange:NSMakeRange(0,0)];
        check([scene.data[@"keywords"] isEqual:@"family, coast, travel"],@"Keyword field syncs");
        [window makeFirstResponder:areas[@"metadata"].documentView];
        [(NSTextView *)areas[@"metadata"].documentView insertText:@"Point of view   Mira" replacementRange:NSMakeRange(0,0)];
        click([inspector valueForKey:@"exclude"]);
        check([scene.data[@"exclude"] boolValue],@"Exclude from compile");
        snapshot(inspector,@"meta.png");
        click([[inspector valueForKey:@"choices"] firstObject]);
        check([window.contentView.subviews.lastObject isKindOfClass:BLGlassMenu.class],@"Status uses a custom menu");
        [BLGlassMenu close];
        click(tabs[2]);
        click([inspector valueForKey:@"save"]);
        check([inspector.selectedSnapshot[@"body"] isEqual:scene.body],@"Save section snapshot");
        click([inspector valueForKey:@"compare"]);
        check([request isEqual:@"compare"],@"Compare selected snapshot");
        click([inspector valueForKey:@"restore"]);
        check([request isEqual:@"restore"],@"Restore selected snapshot");
        snapshot(inspector,@"snapshots.png");
        click(tabs[3]);
        [window makeFirstResponder:areas[@"footnotes"].documentView];
        [(NSTextView *)areas[@"footnotes"].documentView insertText:@"Summer crossing schedule." replacementRange:NSMakeRange(0,0)];
        check([scene.data[@"footnotes"] isEqual:@"Summer crossing schedule."],@"Footnote saved");
        BLBinder *restored = [BLBinder decode:book.encoded];
        check([[restored section:scene.uid].data isEqual:scene.data],@"All annotations reopen");
        [inspector inspect:book.draft readOnly:YES];
        check(!notes.editable && !notes.string.length && !fields[@"keywords"].editable &&
              !inspector.selectedSnapshot && ![(NSButton *)[inspector valueForKey:@"save"] isEnabled],@"Read-only section");
        [window setContentSize:NSMakeSize(202,256)];
        for (NSButton *button in tabs) {
            click(button);
            [inspector layoutSubtreeIfNeeded];
            check(NSContainsRect(inspector.bounds,button.frame),@"Inspector tabs fit a small window");
        }
        puts("Inspector notes, metadata, snapshots, footnotes and read-only mode passed.");
    }
    return 0;
}
