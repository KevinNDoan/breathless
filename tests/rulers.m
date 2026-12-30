#import "editor.h"
#import "glass.h"

static void check(BOOL ok, NSString *message) {
    if (!ok) { NSLog(@"Ruler test failed. %@",message); exit(1); }
}

static void mouse(NSView *ruler, NSEventType type, NSPoint p) {
    NSEvent *event = [NSEvent mouseEventWithType:type location:[ruler convertPoint:p toView:nil]
        modifierFlags:0 timestamp:0 windowNumber:ruler.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
    if (type == NSEventTypeLeftMouseDown) [ruler mouseDown:event];
    else if (type == NSEventTypeLeftMouseUp) [ruler mouseUp:event];
    else [ruler mouseDragged:event];
}

static void drag(NSView *ruler, NSPoint start, NSPoint end) {
    mouse(ruler,NSEventTypeLeftMouseDown,start);
    mouse(ruler,NSEventTypeLeftMouseDragged,end);
    mouse(ruler,NSEventTypeLeftMouseUp,end);
}

static void snapshot(NSView *view, NSString *name) {
    NSString *folder = NSProcessInfo.processInfo.environment[@"BL_RULER_TEST_OUTPUT"];
    if (!folder) return;
    NSBitmapImageRep *bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
    [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[folder stringByAppendingPathComponent:name] atomically:YES];
}

static NSParagraphStyle *style(BLWritingView *v) {
    return [v.textStorage attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
}

int main(void) {
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1160,700)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:window.contentView.bounds];
        scroll.hasVerticalScroller = YES;
        scroll.hasHorizontalScroller = YES;
        scroll.autohidesScrollers = YES;
        scroll.scrollerStyle = NSScrollerStyleOverlay;
        [window.contentView addSubview:scroll];
        BLWritingView *view = [[BLWritingView alloc] initWithFrame:scroll.bounds];
        view.entryUndoManager = [NSUndoManager new];
        view.allowsUndo = YES;
        view.richText = YES;
        view.drawsBackground = NO;
        view.verticallyResizable = view.horizontallyResizable = YES;
        view.minSize = NSZeroSize;
        view.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
        (void)view.layoutManager;
        scroll.documentView = view;
        view.documentRulersVisible = YES;
        scroll.magnification = 1.5;
        [view fitDocumentToSize:scroll.contentView.bounds.size];
        NSString *sample = @"I went down to the waterfront just before sunrise. The coffee shop was still closed, so I sat on the low wall and watched the ferries come in.\n\nI had forgotten how quiet the bay can be.\fA second page.";
        [view loadBody:sample archive:@""];
        [window makeFirstResponder:view];
        [window.contentView layoutSubtreeIfNeeded];
        [scroll tile];
        [view fitDocumentToSize:scroll.contentView.bounds.size];
        NSRulerView *h = scroll.horizontalRulerView, *v = scroll.verticalRulerView;
        check(view.documentRulersVisible && h.superview && v.superview && !h.hidden && !v.hidden,@"Both rulers are visible");
        check(NSHeight(h.frame)==16 && NSWidth(v.frame)==16,@"Both rulers use the compact screen-space track");
        snapshot(scroll,@"initial.png");
        [view editPageElement:NO page:1];
        BLWritingView *running=view.pageElementEditor;
        [running insertText:@"Field notes\t\tDecember" replacementRange:NSMakeRange(0,0)];
        [window.contentView layoutSubtreeIfNeeded];
        snapshot(scroll,@"header.png");
        NSPoint tap=[running convertPoint:NSMakePoint(10,7) toView:window.contentView];
        check([[window.contentView hitTest:tap] isDescendantOf:running],@"Header editor receives pointer events");
        [view endPageElementEditing];
        [view editPageElement:YES page:1];
        NSMenu *numbers=view.pageNumberMenu;
        [numbers performActionForItemAtIndex:[numbers indexOfItemWithTitle:@"Bottom right"]];
        [window.contentView layoutSubtreeIfNeeded];
        snapshot(scroll,@"footer.png");
        [view endPageElementEditing];
        [view loadBody:sample archive:@""];
        [scroll tile];
        [view fitDocumentToSize:scroll.contentView.bounds.size];
        NSPoint origin = [h convertPoint:view.textContainerOrigin fromView:view];
        CGFloat scale = scroll.magnification;
        CGFloat x = origin.x;
        CGFloat y = [v convertPoint:view.textContainerOrigin fromView:view].y;
        NSEvent *hover = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
            location:[h convertPoint:NSMakePoint(x,8) toView:nil] modifierFlags:0 timestamp:0
            windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:0 pressure:0];
        [h mouseEntered:hover];
        check([[h valueForKey:@"emphasis"] doubleValue]==1 && [[h valueForKey:@"hotHandle"] integerValue],
              @"Hover reveals the active margin without changing text");
        snapshot(scroll,@"hover.png");
        [h mouseExited:hover];
        check(![[h valueForKey:@"emphasis"] doubleValue] && ![[h valueForKey:@"hotHandle"] integerValue],
              @"Ruler returns to its quiet state");
        mouse(h,NSEventTypeLeftMouseDown,NSMakePoint(x,8));
        mouse(h,NSEventTypeLeftMouseDragged,NSMakePoint(x+18*scale,8));
        snapshot(scroll,@"horizontal-drag.png");
        mouse(h,NSEventTypeLeftMouseUp,NSMakePoint(x+18*scale,8));
        check(view.paperMargins.left == 72 && view.textContainer.size.width == 486,@"Left margin changes width");
        check(fabs(view.textContainerOrigin.x-((NSWidth(view.bounds)-612)/2+72))<1.0,@"Asymmetric left margin aligns");
        [view.undoManager undo];
        check(view.paperMargins.left==54 && view.textContainer.size.width==504,@"Undo margin change");
        [view.undoManager redo];
        CGFloat right = [h convertPoint:view.textContainerOrigin fromView:view].x + 486*scale;
        drag(h,NSMakePoint(right,8),NSMakePoint(right+9*scale,8));
        check(view.paperMargins.right==45 && view.textContainer.size.width==495,@"Right margin moves independently");
        mouse(v,NSEventTypeLeftMouseDown,NSMakePoint(12,y));
        mouse(v,NSEventTypeLeftMouseDragged,NSMakePoint(12,y+36*scale));
        snapshot(scroll,@"vertical-drag.png");
        mouse(v,NSEventTypeLeftMouseUp,NSMakePoint(12,y+36*scale));
        check(view.paperMargins.top==90 && view.textContainerOrigin.y==106,@"Top margin moves the first line");
        [view scrollPoint:NSMakePoint(0,660)];
        CGFloat bottom = [v convertPoint:NSMakePoint(0,16+792-54) fromView:view].y;
        drag(v,NSMakePoint(10,bottom),NSMakePoint(10,bottom-18*scale));
        check(view.paperMargins.bottom==72,@"Bottom margin tracks scrolled viewport");
        [view scrollPoint:NSZeroPoint];
        x = [h convertPoint:view.textContainerOrigin fromView:view].x;
        drag(h,NSMakePoint(x,4),NSMakePoint(x+18*scale,4));
        check(style(view).firstLineHeadIndent==18 && !style(view).headIndent,@"First line indent");
        drag(h,NSMakePoint(x,12),NSMakePoint(x+36*scale,12));
        check(style(view).headIndent==36 && style(view).firstLineHeadIndent==54,@"Left indent moves the first line");
        right = x+view.textContainer.size.width*scale;
        drag(h,NSMakePoint(right,12),NSMakePoint(right-36*scale,12));
        check(style(view).tailIndent==-36,@"Right indent is relative to margin");
        NSPoint tab = NSMakePoint(x+126*scale,12);
        mouse(h,NSEventTypeLeftMouseDown,tab);
        mouse(h,NSEventTypeLeftMouseUp,tab);
        check(style(view).tabStops.count==1 && style(view).tabStops[0].location==126,@"Click adds a tab");
        drag(h,tab,NSMakePoint(x+180*scale,12));
        check(style(view).tabStops.count==1 && style(view).tabStops[0].location==180,@"Drag moves a tab");
        snapshot(scroll,@"changed.png");
        NSString *archive = [view encodedDocument:NULL];
        [view loadBody:@"" archive:@""];
        check(view.paperMargins.top==54,@"New document resets margins");
        [view loadBody:sample archive:archive];
        check(NSEdgeInsetsEqual(view.paperMargins,NSEdgeInsetsMake(90,72,72,45)),@"All four margins reopen");
        check(style(view).tabStops.count==1 && style(view).tabStops[0].location==180 &&
              style(view).firstLineHeadIndent==54 && style(view).headIndent==36 && style(view).tailIndent==-36,
              @"Indents and tab stops reopen");
        NSPrintInfo *info = [NSPrintInfo.sharedPrintInfo copy];
        NSView *print = [view printViewWithInfo:info];
        check(info.leftMargin==72 && info.rightMargin==45 && info.bottomMargin==72 && info.topMargin==90 &&
              NSEqualSizes([print rectForPage:1].size,NSMakeSize(495,630)),@"Print layout uses the same margins");
        x = [h convertPoint:view.textContainerOrigin fromView:view].x;
        drag(h,NSMakePoint(x+180*scale,12),NSMakePoint(x+180*scale,78));
        check(style(view).tabStops.count==0,@"Drag off ruler removes tab stop");
        NSEvent *rightClick = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown
            location:[h convertPoint:NSMakePoint(x+90*scale,14) toView:nil] modifierFlags:0 timestamp:0
            windowNumber:window.windowNumber context:nil eventNumber:2 clickCount:1 pressure:1];
        [h rightMouseDown:rightClick];
        NSView *glass = window.contentView.subviews.lastObject;
        check([glass isKindOfClass:BLGlassMenu.class],@"Tab alignment uses a custom context menu");
        NSMenu *menu = [[glass valueForKey:@"stack"] lastObject];
        [BLGlassMenu close];
        [menu performActionForItemAtIndex:[menu indexOfItemWithTitle:@"Decimal tab stop"]];
        check(style(view).tabStops.count==1 && style(view).tabStops[0].location==90 &&
              style(view).tabStops[0].options[NSTabColumnTerminatorsAttributeName],@"Locale-aware decimal tab stop");
        for (NSNumber *factor in @[@0.75,@2.25]) {
            [view loadBody:@"A scene by the water" archive:@""];
            scroll.magnification = factor.doubleValue;
            [scroll tile];
            [view fitDocumentToSize:scroll.contentView.bounds.size];
            [view scrollPoint:NSMakePoint(factor.doubleValue > 2 ? 24 : 0,0)];
            scale = scroll.magnification;
            check(NSHeight(h.frame)==16 && NSWidth(v.frame)==16,@"Zooming preserves the compact ruler size");
            x = [h convertPoint:view.textContainerOrigin fromView:view].x;
            drag(h,NSMakePoint(x-6,12),NSMakePoint(x-6+9*scale,12));
            check(view.paperMargins.left==63 && style(view).headIndent==0,@"Grabbing the shaded edge moves the margin");
            x = [h convertPoint:view.textContainerOrigin fromView:view].x;
            drag(h,NSMakePoint(x+5,3),NSMakePoint(x+5+72*scale,3));
            check(style(view).firstLineHeadIndent==72,@"The first-line handle is wider than its visible marker");
            drag(h,NSMakePoint(x+5,13),NSMakePoint(x+5+72*scale,13));
            check(style(view).headIndent==72 && style(view).firstLineHeadIndent==144,@"Precise head indent after zoom and scroll");
            snapshot(scroll,factor.doubleValue>2 ? @"enlarged.png" : @"reduced.png");
        }
        scroll.magnification = 1.5;
        scale = scroll.magnification;
        [view fitDocumentToSize:scroll.contentView.bounds.size];
        [view scrollPoint:NSZeroPoint];
        [view loadBody:@"" archive:@""];
        view.paperMargins = NSEdgeInsetsMake(110,90,118,40);
        NSString *blank = [view encodedDocument:NULL];
        check(blank.length && [view loadBody:@"" archive:blank] &&
              NSEdgeInsetsEqual(view.paperMargins,NSEdgeInsetsMake(110,90,118,40)),@"Blank documents retain adjusted margins");
        x = [h convertPoint:view.textContainerOrigin fromView:view].x;
        drag(h,NSMakePoint(x,4),NSMakePoint(x+9*scale,4));
        check([view.typingAttributes[NSParagraphStyleAttributeName] firstLineHeadIndent]==9,
              @"Dragging an indent before writing sets the typing style");
        NSString *longText = [@"" stringByPaddingToLength:4500 withString:@"Another line.\n" startingAtIndex:0];
        [view insertText:longText replacementRange:NSMakeRange(0,0)];
        check(style(view).firstLineHeadIndent==9,@"Typing honors an indent on an empty paragraph");
        NSLayoutManager *layout = view.layoutManager;
        check(NSHeight(view.frame) > 2*view.paperSize.height,@"Text flows across multiple pages");
        for (NSUInteger i = 0; i<layout.numberOfGlyphs;) {
            NSRange line;
            NSRect rect = [layout lineFragmentRectForGlyphAtIndex:i effectiveRange:&line];
            check(fmod(NSMinY(rect),808)+NSHeight(rect) <= 564.01,@"No text spills into the bottom margin");
            i = NSMaxRange(line);
        }
        [view choosePaper:@"Pageless"];
        snapshot(scroll,@"pageless.png");
        view.documentRulersVisible = NO;
        check(!scroll.rulersVisible,@"Hide rulers");
        view.documentRulersVisible = YES;
        check(h == scroll.horizontalRulerView && v == scroll.verticalRulerView,@"Show rulers again");
        puts("Interactive rulers, document margins, indent markers, tabs and print geometry passed.");
    }
    return 0;
}
