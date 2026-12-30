// Exercise the actual workspace offscreen. The two Rust callbacks are replaced
// by a tiny in-memory fixture so this test cannot open a user's library.
#import "../native/app.m"

@interface BLGlassMenu (WorkspaceTests)
- (NSEvent *)handleEvent:(NSEvent *)event;
@end

static void check(BOOL ok, NSString *test) {
    if (!ok) {
        fprintf(stderr,"Workspace test failed. %s\n",test.UTF8String);
        exit(1);
    }
}

@interface BLTestApplication : BLApplication
@property (nonatomic, weak) NSWindow *testWindow;
@end
@implementation BLTestApplication
- (NSWindow *)keyWindow { return self.testWindow ?: super.keyWindow; }
@end

static __weak BLController *fixture;
static NSString *typed;
// Rust search owns the backing index in the app. These symbols exercise the
// native fallback path in this offscreen fixture with no live library.
void *breathless_preview_snapshot(const void *p,BLText view) { (void)p;(void)view;return NULL; }
uint64_t breathless_cancel_preview(void) { return 0; }
void breathless_preview_destroy(void *p) { (void)p; }
void breathless_preview_free(char *p) { (void)p; }
char *breathless_preview_rank(const void *p,uint64_t v,BLText t){ (void)p;(void)v;(void)t;return NULL; }

bool breathless_action(void *context, BLAction action, uint64_t entry, BLText text) {
    (void)context;
    if (action == BLSelect) {
        [fixture showEditor:entry date:@"2026-01-01" title:entry == 1 ? @"Field notes" : @"Sketch"
                       body:@"Hello" archive:@"" tags:@"Example" favorite:NO trashed:NO kind:BLDocument];
    }
    if (action == BLWriteTitle) typed = BLString(text);
    return true;
}

bool breathless_ready(void *context, void *ui) {
    fixture = (__bridge BLController *)ui;
    for (int i=1;i<=2;i++) {
        BLListEntry *row = [BLListEntry new];
        row.entryID = i;
        row.title = i == 1 ? @"Field notes" : @"Sketch";
        row.modified = 10-i;
        [fixture.rows addObject:row];
    }
    [fixture finishList:1 hasEntries:YES];
    return breathless_action(context,BLSelect,1,(BLText){0});
}

static NSEvent *click(NSView *view, NSEventType type, NSInteger count) {
    return [NSEvent mouseEventWithType:type location:[view convertPoint:NSMakePoint(20,12) toView:nil]
        modifierFlags:0 timestamp:0 windowNumber:view.window.windowNumber context:nil eventNumber:count
        clickCount:count pressure:1];
}

static void key(NSString *letters, NSEventModifierFlags flags) {
    [NSApp sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags
        timestamp:1 windowNumber:0 context:nil characters:letters charactersIgnoringModifiers:letters isARepeat:NO keyCode:0]];
}

static BLGlassMenu *visibleMenu(void) {
    NSView *menu = fixture.window.contentView.subviews.lastObject;
    check([menu isKindOfClass:BLGlassMenu.class],@"Custom menu visible");
    return (BLGlassMenu *)menu;
}

static void checkMenuTracking(NSView *canvas) {
    NSMenu *top=[[NSMenu alloc] initWithTitle:@"Test"];
    NSMenu *sub=[[NSMenu alloc] initWithTitle:@"Styles"];
    top.autoenablesItems=NO; sub.autoenablesItems=NO;
    [top addItemWithTitle:@"Styles" action:NULL keyEquivalent:@""].submenu=sub;
    for (NSInteger i=0;i<8;i++) {
        NSString *name=[NSString stringWithFormat:@"Option %ld",i];
        [top addItemWithTitle:name action:@selector(copy:) keyEquivalent:@""];
        [sub addItemWithTitle:name action:@selector(copy:) keyEquivalent:@""];
    }
    for (NSUInteger side=0;side<2;side++) {
        NSPoint point=NSMakePoint(side ? NSWidth(canvas.bounds)-30 : 30,canvas.flipped ? 110 : NSHeight(canvas.bounds)-110);
        [BLGlassMenu show:top at:point inView:canvas];
        BLGlassMenu *root=visibleMenu();
        NSArray<NSButton *> *rows=[root valueForKey:@"items"];
        void (^move)(NSView *,CGFloat)=^(NSView *row,CGFloat x){
            NSPoint location=[row convertPoint:NSMakePoint(NSWidth(row.bounds)*x,NSMidY(row.bounds)) toView:nil];
            [root handleEvent:[NSEvent mouseEventWithType:NSEventTypeMouseMoved location:location modifierFlags:0
                timestamp:1 windowNumber:row.window.windowNumber context:nil eventNumber:1 clickCount:0 pressure:0]];
        };
        move(rows[0],.5);
        [rows[0] sendAction:rows[0].action to:rows[0].target];
        BLGlassMenu *child=visibleMenu();
        check(child!=root && !NSIntersectsRect(root.frame,child.frame) && NSContainsRect(canvas.bounds,child.frame),
            @"Cascading submenus stay in the window on either side");
        move(rows[1],side ? .2 : .8);
        check([root valueForKey:@"graceTimer"]!=nil && [[root valueForKey:@"selected"] integerValue]==0,
            @"Diagonal motion toward the submenu preserves its parent row");
        move([[child valueForKey:@"items"] objectAtIndex:3],.5);
        check([root valueForKey:@"graceTimer"]==nil && [[child valueForKey:@"selected"] integerValue]==3,
            @"Entering the submenu cancels deferred changes");
        move(rows[2],.5);
        check(visibleMenu()==root && [[root valueForKey:@"selected"] integerValue]==2,
            @"Moving back into the parent makes a new selection");
        [BLGlassMenu close];
    }
    NSWindow *window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,450,340) styleMask:NSWindowStyleMaskTitled
                                                  backing:NSBackingStoreBuffered defer:NO];
    [BLGlassMenu show:top at:NSMakePoint(10,300) inView:window.contentView];
    BLGlassMenu *narrow=(id)window.contentView.subviews.lastObject;
    NSButton *button=[[narrow valueForKey:@"items"] firstObject];
    [button sendAction:button.action to:button.target];
    check([[narrow valueForKey:@"stack"] count]==2 && ![narrow valueForKey:@"childMenu"],@"Narrow windows drill into a submenu");
    [BLGlassMenu close];
}
static void checkWindowStrip(BLController *controller) {
    NSView *bar=controller.windowBar;
    NSView *frame=controller.window.contentView.superview;
    check(NSHeight(bar.bounds)>=40 && !NSIntersectsRect(controller.workspace.frame,bar.frame),
          @"Title strip has room for the native lights without covering the editor");
    NSButton *zoom=[controller.window standardWindowButton:NSWindowZoomButton];
    NSRect light=[zoom convertRect:zoom.bounds toView:bar];
    check((controller.window.styleMask & NSWindowStyleMaskFullScreen) || NSMaxX(light)<NSMinX(controller.backButton.frame),@"Window controls do not overlap navigation");
    for (NSView *control in bar.subviews) {
        if (control.hidden || control==controller.headerDivider) continue;
        check(NSContainsRect(bar.bounds,control.frame),@"Every visible title bar action fits the window");
        for (NSView *other in bar.subviews) if (other!=control && !other.hidden)
            check(!NSIntersectsRect(control.frame,other.frame),@"No title bar controls overlap");
        // Exercise frame-level hit testing, including the system title bar.
        if (![control isKindOfClass:NSButton.class] && control!=controller.titleField) continue;
        NSPoint point=[bar convertPoint:NSMakePoint(NSMidX(control.frame),NSMidY(control.frame)) toView:frame];
        NSView *hit=[frame hitTest:point];
        check(hit==control || [hit isDescendantOf:control],@"Title bar actions receive clicks through the window frame");
    }
}

static void checkEditorMenus(BLController *c, NSArray<NSString *> *expected, BOOL compact) {
    NSMutableArray<NSString *> *names=[NSMutableArray array];
    for (NSButton *button in c.menuButtons) {
        if (button.hidden) continue;
        check(button.superview==c.windowBar && NSMidY(button.frame)==NSMidY(c.titleField.frame),
              @"Editor menus share the title row");
        [names addObject:button.title];
    }
    check(c.extraMenus.hidden!=compact,@"More menus appears only when needed");
    if (compact) {
        check(c.extraMenus.superview==c.windowBar && NSMidY(c.extraMenus.frame)==NSMidY(c.titleField.frame),
              @"More menus shares the title row");
        [c.extraMenus performClick:nil];
        NSMenu *overflow=[[visibleMenu() valueForKey:@"stack"] firstObject];
        for (NSMenuItem *item in overflow.itemArray) {
            check(item.submenu.numberOfItems>0,@"Overflow opens the original editor commands");
            [names addObject:item.title];
        }
        [BLGlassMenu close];
    }
    check([names isEqualToArray:expected],@"Every editor menu is available in the title row or its overflow");
}

#import "interface-scale.inc"

static void checkOutline(BLController *c) {
    [c.window setContentSize:NSMakeSize(1340,780)];
    [c.window.contentView layoutSubtreeIfNeeded];
    NSString *body=@"Morning at the harbor\nThe first ferry was still at the dock.\n\nCafé light\nOur table was closest to the water.\n\nThe crossing\nThe sun came through as we turned toward the bay.\n\nCafé light\nIt looked different from this side.";
    [c showEditor:50 date:@"2026-01-01" title:@"Field notes" body:body archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES];
    BLWritingView *writing=c.writing;
    [writing choosePaper:@"Letter"];
    NSRange last=[body rangeOfString:@"Café light" options:NSBackwardsSearch];
    NSRange first=[body rangeOfString:@"Café light"], crossing=[body rangeOfString:@"The crossing"];
    for (NSValue *p in @[[NSValue valueWithRange:NSMakeRange(0,0)],[NSValue valueWithRange:first],
                         [NSValue valueWithRange:crossing],[NSValue valueWithRange:last]]) {
        writing.selectedRange=NSMakeRange(p.rangeValue.location,0);
        [writing applyStyle:p.rangeValue.location==first.location || p.rangeValue.location==last.location ? 2 : 1];
    }
    NSRange bookmark=[body rangeOfString:@"ferry"];
    [writing.textStorage addAttribute:BLBookmarkAttribute value:@"First ferry" range:bookmark];
    BLDocumentOutline *outline=c.outline;
    [c.sidebarButton performClick:nil];
    [c.window.contentView layoutSubtreeIfNeeded];
    check(!outline.hidden && outline.table.numberOfRows==5,@"Open the live outline from the title bar");
    check(outline.destinations[1].level>outline.destinations[0].level &&
          outline.destinations[3].range.location==last.location,@"Hierarchy and duplicate headings");
    check(!NSIntersectsRect(outline.frame,c.writingScroll.frame) && !NSIntersectsRect(outline.frame,c.formatBar.frame),
          @"Outline stays outside the page and controls");
    [writing editPageElement:NO page:1];
    check(writing.pageElementEditor!=nil,@"Start editing a running header");
    [outline reload];
    check(outline.destinations.count==5,@"Outline still describes the body while editing the header");
    [outline.table selectRowIndexes:[NSIndexSet indexSetWithIndex:3] byExtendingSelection:NO];
    [outline.table sendAction:outline.table.action to:outline.table.target];
    check(!writing.pageElementEditor && NSEqualRanges(writing.selectedRange,NSMakeRange(last.location,0)),
          @"Clicking a heading exits header editing and navigates to its occurrence");
    [outline navigate:4];
    check(NSEqualRanges(writing.selectedRange,bookmark) && outline.table.selectedRow==4,@"Bookmark navigation selects its text");
    outline.filter.stringValue=@"cafe";
    [outline controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:outline.filter]];
    check(outline.table.numberOfRows==2 && outline.destinations.firstObject.range.location==first.location,
          @"Filter ignores accents and case");
    [outline control:outline.filter textView:writing doCommandBySelector:@selector(insertNewline:)];
    check(writing.selectedRange.location==first.location,@"Return opens the first match");
    [outline control:outline.filter textView:writing doCommandBySelector:@selector(cancelOperation:)];
    check(outline.table.numberOfRows==5 && !outline.filter.stringValue.length,@"Escape restores all headings");
    [writing insertText:@"early " replacementRange:NSMakeRange(bookmark.location,0)];
    [outline navigate:3];
    check(writing.selectedRange.location==last.location+6,@"Jump synchronizes with pending body changes");
    [c.discussionButton performClick:nil];
    [c.window.contentView layoutSubtreeIfNeeded];
    check(!outline.hidden && !c.discussionPanel.hidden && !NSIntersectsRect(outline.frame,c.discussionPanel.frame) &&
          !NSIntersectsRect(c.writingScroll.frame,c.discussionPanel.frame),@"Two sidebars each have their own column");
    [c.window setContentSize:NSMakeSize(630,480)];
    [c.window.contentView layoutSubtreeIfNeeded];
    check(outline.hidden,@"Narrow review avoids covering the outline");
    [c.discussionButton performClick:nil];
    [c.window setContentSize:NSMakeSize(545,480)];
    [c.window.contentView layoutSubtreeIfNeeded];
    [c.sidebarButton performClick:nil];
    NSMenu *menu=[[visibleMenu() valueForKey:@"stack"] firstObject];
    check(outline.hidden && [menu itemWithTitle:@"Document Outline"].submenu.numberOfItems==4 &&
          [menu itemWithTitle:@"Bookmarks"].submenu.numberOfItems==1,@"Narrow navigation uses a custom jump menu");
    [BLGlassMenu close];
    [c.window setContentSize:NSMakeSize(1340,780)];
    [c.window.contentView layoutSubtreeIfNeeded];
    check(!outline.hidden,@"Wide layout restores the requested sidebar");
    [outline.closeButton performClick:nil];
    check(outline.hidden && NSMinX(c.writingScroll.frame)==0,@"Close recovers the entire page area");
    NSMenu *view=[c commandsForName:@"View"];
    [view performActionForItemAtIndex:[view indexOfItemWithTitle:@"Show Outline Sidebar"]];
    check(!outline.hidden,@"Show outline from View");
    [c.sidebarButton performClick:nil];
    [c.saveTimer invalidate];
}

static void checkProjectWindowStrip(BLController *c) {
    [c.window setContentSize:NSMakeSize(1340,710)];
    for (NSNumber *kind in @[@(BLManuscript),@(BLLatex)]) {
        BOOL book=kind.integerValue==BLManuscript;
        [c showEditor:60+kind.integerValue date:@"2026-01-01" title:book ? @"Scenes" : @"Article"
                   body:book ? @"" : @"Short article." archive:book ? BLBinder.starter.encoded : @""
                   tags:@"" favorite:NO trashed:NO kind:kind.integerValue];
        [c.window.contentView layoutSubtreeIfNeeded];
        checkWindowStrip(c);
        NSArray *expected=book ? @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Project",@"Help"] :
            @[@"File",@"Edit",@"Project",@"Compiler"];
        checkEditorMenus(c,expected,NO);
        check(NSMinY(book ? c.book.frame : c.tex.frame)==0,@"Project controls start directly below the title row");
        [c placeWindowStripForFullScreen:YES];
        check(!c.window.toolbar && c.stripSafeTop.active && !c.stripTop.active &&
            !c.titleField.hiddenOrHasHiddenAncestor && !c.backButton.hiddenOrHasHiddenAncestor &&
            NSContainsRect(c.window.contentView.safeAreaRect,c.windowBar.frame),
            @"Full-screen project strip clears the system safe area");
        checkWindowStrip(c);
        [c placeWindowStripForFullScreen:NO];
        checkWindowStrip(c);
        check(!c.discussionButton.hidden && c.outline.hidden && [c.window.title isEqual:book ? @"Scenes" : @"Article"],
              @"Manuscript and LaTeX titles retain accessible review actions");
        NSView *side=book ? [c.book valueForKey:@"tree"] : [c.tex valueForKey:@"filesScroll"];
        BOOL hidden=side.hidden;
        [c.sidebarButton performClick:nil];
        [c.window.contentView layoutSubtreeIfNeeded];
        check(side.hidden!=hidden,@"Window sidebar button toggles project navigation");
        [c.sidebarButton performClick:nil];
        [c.window.contentView layoutSubtreeIfNeeded];
        check(side.hidden==hidden,@"Restore project navigation");
        for (NSButton *button in @[c.viewButton,c.titleDisclosure,c.exportButton]) {
            [button performClick:nil];
            NSMenu *menu=[[visibleMenu() valueForKey:@"stack"] firstObject];
            check(menu.numberOfItems>0,@"Project window actions open populated menus");
            [BLGlassMenu close];
        }
        [c.window setContentSize:NSMakeSize(360,470)];
        [c.window.contentView layoutSubtreeIfNeeded];
        checkWindowStrip(c);
        checkEditorMenus(c,expected,YES);
        [c.window setContentSize:NSMakeSize(1340,710)];
        [c.window.contentView layoutSubtreeIfNeeded];
    }
    [c.tex stop];
}

#import "review.inc"
#import "workspace8.inc"
#import "workspace9.inc"
#import "scholar.inc"
#import "library.inc"
#import "library9.inc"
#import "editions.inc"
#import "workspace10.inc"

static void checkDocumentFormats(BLController *c) {
    BLWritingView *view=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,760,425)];
    view.entryUndoManager=[NSUndoManager new];
    view.richText=YES;
    NSString *body=@"Professor Álvarez\nResearch and field notes.";
    [view loadBody:body archive:@""];
    NSRange title=[body rangeOfString:@"Professor Álvarez"];
    view.selectedRange=title;
    [view changeFamily:@"Georgia"];
    [view changePointSize:17];
    [view toggleItalic:nil];
    [view setParagraphAlignment:NSTextAlignmentCenter];
    NSAttributedString *document=[view flowingNotesForText:view.textStorage];
    for (NSArray<NSString *> *format in @[@[@"docx",NSOfficeOpenXMLTextDocumentType],@[@"rtf",NSRTFTextDocumentType]]) {
        NSError *error=nil;
        NSMutableDictionary *attributes=view.paperAttributes.mutableCopy;
        attributes[NSDocumentTypeDocumentAttribute]=format[1];
        NSData *bytes=[document dataFromRange:NSMakeRange(0,document.length) documentAttributes:attributes error:&error];
        check(bytes.length>0,error.localizedDescription ?: @"The document can be written to an interchange format");
        __block NSAttributedString *returned=nil;
        __block NSFileWrapper *archive=nil;
        BLReadFormattedImport(c.window,nil,bytes,format[1],^(NSAttributedString *rich,NSFileWrapper *package,NSError *problem) {
            (void)problem;
            returned=rich;
            archive=package;
        });
        check([returned.string containsString:body] && archive.isDirectory,
              [NSString stringWithFormat:@"%@ reopens through native document import",format[0]]);
        NSFont *font=[returned attribute:NSFontAttributeName atIndex:title.location effectiveRange:NULL];
        NSParagraphStyle *paragraph=[returned attribute:NSParagraphStyleAttributeName atIndex:title.location effectiveRange:NULL];
        check(fabs(font.pointSize-17)<.1 && (font.fontDescriptor.symbolicTraits&NSFontDescriptorTraitItalic) && paragraph.alignment==NSTextAlignmentCenter,
              [NSString stringWithFormat:@"%@ preserves font size, italic and centered paragraphs",format[0]]);
    }
    puts("Document DOCX and RTF import and export round trips passed.");
}

// Optional WindowServer check uses only the fixture above. No library on disk.
static int exerciseSpace(BLController *c) {
    [c showEditor:92 date:@"2026-12-01" title:@"The crossing" body:@"" archive:BLBinder.starter.encoded
              tags:@"" favorite:NO trashed:NO kind:BLManuscript];
    [c setWritingScreen:YES];
    [c updateStatus:BLSaved words:0 detail:@""];
    [NSApp finishLaunching];
    [c.window center]; [c.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    __block int step=1,ticks=0;
    [NSTimer scheduledTimerWithTimeInterval:.25 repeats:YES block:^(NSTimer *timer){
        ticks++;
        BOOL full=(c.window.styleMask & NSWindowStyleMaskFullScreen)!=0;
        BOOL ready=(step==7) ? full && c.stripSafeTop.active : !full && c.stripTop.active;
        if (ticks>80) {
            [timer invalidate];
            NSString *state=[NSString stringWithFormat:@"Space transition timed out (active %d, key %d, full screen %d, safe top %d)",
                NSApp.active,c.window.keyWindow,full,c.stripSafeTop.active];
            [c.window orderOut:nil];
            check(NO,state);
        }
        if (ticks>=4 && ready) {
            [c.window.contentView layoutSubtreeIfNeeded];
            check(!c.windowBar.hiddenOrHasHiddenAncestor && c.titleField.stringValue.length && !c.titleField.hidden,
                  @"Title and navigation remain visible during full screen");
            checkWindowStrip(c);
            checkEditorMenus(c,@[@"File",@"Edit",@"View",@"Insert",@"Format",@"Project",@"Help"],!c.extraMenus.hidden);
            NSString *dir=NSProcessInfo.processInfo.environment[@"BREATHLESS_PREVIEWS"];
            if (dir.length) {
                NSView *view=c.window.contentView;
                NSRect top=[view convertRect:c.windowBar.bounds fromView:c.windowBar];
                top.origin.y-=85; top.size.height+=85;
                top=NSIntersectionRect(view.bounds,top);
                NSBitmapImageRep *img=[view bitmapImageRepForCachingDisplayInRect:top];
                [view cacheDisplayInRect:top toBitmapImageRep:img];
                NSData *png=[img representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                NSString *name=[NSString stringWithFormat:@"strip-%d.png",step];
                check([png writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES],@"Capture test window title bar");
            }
            NSLog(@"Verified %@, title bar %@, workspace %@",full ? @"full screen" : @"window",NSStringFromRect(c.windowBar.frame),NSStringFromRect(c.workspace.frame));
            if (step==14) { [timer invalidate]; [c.window orderOut:nil]; exit(0); }
            else {
                ticks=0; step=step==1 ? 7 : 14;
                dispatch_async(dispatch_get_main_queue(),^{ [c.window toggleFullScreen:nil]; });
            }
        }
    }];
    [NSApp run];
    return 0;
}

int main(void) {
    @autoreleasepool {
        BLTestApplication *app = [BLTestApplication sharedApplication];
        BOOL live=[NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_SPACE"] boolValue];
        [app setActivationPolicy:live ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyProhibited];
        BLController *controller = [BLController new];
        [controller buildWindow];
        app.testWindow = controller.window;
        NSView *content = controller.window.contentView;
        [content layoutSubtreeIfNeeded];
        if (live) return exerciseSpace(controller);
        if (getenv("BREATHLESS_TEST_REOPEN")) { checkDialogLayout(); checkReopening(controller); return 0; }
        NSImageView *logo = [controller.browser valueForKey:@"logo"];
        check(logo.image.isValid && logo.image.template && logo.image.size.width > 5 * logo.image.size.height,
              @"The library uses the complete SVG wordmark");
        check(BLInitial().isValid && BLInitial().size.width < BLInitial().size.height, @"Isolated icon initial");
        check(!controller.inEntry && controller.editor.hidden && !controller.browser.hidden,@"Library at launch");
        check([controller.window.title isEqual:@"breathless"] && [controller.creationMenu itemWithTitle:@"Manuscript"],
              @"Library title and manuscript creation");
        check([app.mainMenu itemWithTitle:@"File"].submenu.numberOfItems &&
              [app.mainMenu itemWithTitle:@"Window"].submenu.numberOfItems,@"Library has macOS menus");
        checkWindowStrip(controller);
        check(!controller.libraryTitle.hidden && controller.titleField.hidden && controller.discussionButton.hidden,
              @"Library has its own non-editable title and contextual actions");
        for (NSButton *button in controller.menuButtons) check(button.hidden,@"Editor menus are hidden in the library");
        check(controller.extraMenus.hidden,@"The library does not show editor menu overflow");
        [controller.sidebarButton performClick:nil];
        check(controller.browser.sidebarCollapsed && logo.hidden,@"Collapse the library sidebar");
        [controller.sidebarButton performClick:nil];
        check(!controller.browser.sidebarCollapsed && !logo.hidden,@"Restore the library sidebar");
        [controller.titleDisclosure performClick:nil];
        visibleMenu();
        [BLGlassMenu close];
        [app sendEvent:click(controller.browser.search,NSEventTypeRightMouseDown,1)];
        visibleMenu();
        [BLGlassMenu close];
        checkMenuTracking(content);
        testLibraryTools(controller);
        testLibraryNine(controller);
        testEditionTools(controller);
        NSTableView *table = controller.browser.table;
        [table selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:NO];
        [table sendAction:table.action to:table.target];
        check(!controller.inEntry && controller.editingID == 2,@"Single click only selects");
        check(table.doubleAction && table.action != table.doubleAction,@"Distinct double click action");
        [controller.browser openSelection];
        check(controller.inEntry && controller.browser.hidden && !controller.editor.hidden,@"Open selected file");
        [controller.window setContentSize:NSMakeSize(1160,710)];
        [content layoutSubtreeIfNeeded];
        [controller updateStatus:BLSaved words:1 detail:@""];
        checkWindowStrip(controller);
        NSArray *documentMenus=@[@"File",@"Edit",@"View",@"Insert",@"Format",@"Tools",@"Help"];
        checkEditorMenus(controller,documentMenus,NO);
        check(!controller.saveIcon.hidden && NSMidY(controller.saveIcon.frame)==NSMidY(controller.titleField.frame) &&
              NSMinY(controller.formatBar.frame)==0,@"Save status shares the title row and formatting starts below it");
        check(controller.backButton.enabled && !controller.forwardButton.enabled && !controller.discussionButton.hidden,
              @"Document window has a review action and navigation history");
        [controller.backButton performClick:nil];
        check(!controller.inEntry && controller.forwardButton.enabled,@"Back returns to the library");
        [controller.forwardButton performClick:nil];
        check(controller.inEntry && controller.editingID==2 && !controller.forwardButton.enabled,
              @"Forward reopens the previous document");
        for (NSButton *button in @[controller.titleFolder,controller.titleDisclosure,
                                   controller.exportButton,controller.viewButton]) {
            [button performClick:nil];
            BLGlassMenu *popup=visibleMenu();
            NSMenu *menu=[[popup valueForKey:@"stack"] firstObject];
            check(menu.numberOfItems>0,@"Window actions open populated glass menus");
            if (button==controller.titleDisclosure)
                check([menu itemWithTitle:@"Add to Favorites"] && [menu itemWithTitle:@"Version History…"] &&
                      [menu itemWithTitle:@"Move to Trash"],@"Document options include the former file actions");
            [BLGlassMenu close];
        }
        BLDocumentTitle *title = controller.titleField;
        check([app.mainMenu itemWithTitle:@"Format"].submenu.numberOfItems &&
              [[app.mainMenu itemWithTitle:@"View"].submenu itemWithTitle:@"Page Layout"],@"Document menu bar");
        check(fabs(NSMidX(title.frame)-NSMidX(controller.editor.bounds))<1,@"Title is centered");
        [title mouseEntered:click(title,NSEventTypeMouseMoved,1)];
        check(title.hover,@"Hover highlights the title");
        [title mouseExited:click(title,NSEventTypeMouseMoved,1)];
        [title mouseDown:click(title,NSEventTypeLeftMouseDown,1)];
        NSTextView *editor = (NSTextView *)title.currentEditor;
        check(editor.editable && editor.selectedRange.length == 6,@"One click selects the editable name");
        [editor insertText:@"Draft" replacementRange:NSMakeRange(NSNotFound,0)];
        check([typed isEqual:@"Draft"] && [controller.window.title isEqual:@"Draft"] &&
              controller.window.titleVisibility == NSWindowTitleHidden && !controller.titleField.hidden,@"Rename updates the stored title and window");
        key(@"a",NSEventModifierFlagCommand);
        check(editor.selectedRange.length == 5,@"Select all in a title");
        [controller.window makeFirstResponder:controller.writing];
        check(!title.editable,@"Return to read-only title");
        [controller.writing.undoManager undo];
        check([title.stringValue isEqual:@"Sketch"] && [typed isEqual:@"Sketch"],@"Undo committed document title");
        [controller.writing.undoManager redo];
        check([title.stringValue isEqual:@"Draft"] && [typed isEqual:@"Draft"],@"Redo committed document title");
        [controller openMenu:controller.menuButtons.firstObject];
        BLGlassMenu *file = visibleMenu();
        NSEvent *move = click(controller.menuButtons[2],NSEventTypeMouseMoved,1);
        [file handleEvent:move];
        check([[visibleMenu() valueForKey:@"trigger"] isEqual:controller.menuButtons[2]],@"Moving to View opens its menu");
        [BLGlassMenu close];
        check([controller.writing.paperName isEqual:@"Letter"] &&
              [controller.writing.bodyAttributes[NSFontAttributeName] pointSize]==11 &&
              controller.writingScroll.magnification > 1.4,@"Letter and readable 11 point text at 100%");
        checkInterfaceType(controller);
        NSMenu *view = [app.mainMenu itemWithTitle:@"View"].submenu;
        NSMenu *paper = [view itemWithTitle:@"Page Layout"].submenu;
        [paper performActionForItemAtIndex:[paper indexOfItemWithTitle:@"A4"]];
        check([controller.writing.paperName isEqual:@"A4"],@"Change paper via the macOS menu bar");
        [controller menuNeedsUpdate:view];
        paper = [view itemWithTitle:@"Page Layout"].submenu;
        check([paper itemWithTitle:@"A4"].state == NSControlStateValueOn,@"Paper selection refreshes on reopen");
        [paper performActionForItemAtIndex:[paper indexOfItemWithTitle:@"Letter"]];
        check([controller.writing.paperName isEqual:@"Letter"],@"Restore Letter via refreshed menu");
        [controller.formatBar run:@"fold"];
        check(controller.formatBar.hidden && !controller.showToolbar.hidden &&
              NSContainsRect(controller.windowBar.bounds,controller.showToolbar.frame),@"The collapsed toolbar has a visible restore button");
        [controller.showToolbar performClick:nil];
        check(!controller.formatBar.hidden && controller.showToolbar.hidden,@"Show Toolbar restores formatting controls");
        BOOL previous=controller.counter.shown;
        if (previous) [controller.formatBar run:@"liveCount"];
        [controller menuNeedsUpdate:view];
        check([view itemWithTitle:@"Show Word Count"]!=nil,@"Live counter available from View");
        [view performActionForItemAtIndex:[view indexOfItemWithTitle:@"Show Word Count"]];
        check(!controller.counter.hidden && controller.counter.title.length &&
              !NSIntersectsRect(controller.writingScroll.frame,controller.counter.frame),@"Counter stays clear of the page");
        check(BLTextCount(@"e\u0301 👩‍🔬",2)==2 && BLTextCount(@"one two",0)==2,@"Count graphemes and words");
        if (!previous) [controller.formatBar run:@"liveCount"];
        key(@"/",NSEventModifierFlagOption);
        BLGlassMenu *menu = visibleMenu();
        check([[menu valueForKey:@"selected"] integerValue]>=0,@"Tool finder selects an action");
        [BLGlassMenu close];
        [controller.window makeFirstResponder:controller.writing];
        [controller.formatBar showFonts:nil];
        menu = visibleMenu();
        check([[menu valueForKey:@"stack"] count]==1,@"Font selector uses a glass menu");
        [BLGlassMenu close];
        for (NSUInteger width=360;width<=1024;width+=23) {
            [controller.window setContentSize:NSMakeSize(width,470)];
            [content layoutSubtreeIfNeeded];
            checkWindowStrip(controller);
            check(fabs(NSWidth(controller.writing.frame)-NSWidth(controller.writingScroll.contentView.bounds)) < 1.1,
                  @"Text fits the available width");
            check(fabs(NSMidX(title.frame)-NSMidX(controller.editor.bounds))<1,@"Title stays centered on compact windows");
        }
        [controller.window setContentSize:NSMakeSize(360,470)];
        [content layoutSubtreeIfNeeded];
        checkEditorMenus(controller,documentMenus,YES);
        [controller.formatBar run:@"fold"];
        check(!controller.showToolbar.hidden,@"Collapsed formatting can be restored in a compact window");
        checkWindowStrip(controller);
        [controller.showToolbar performClick:nil];
        [controller.window setContentSize:NSMakeSize(1016,470)];
        [content layoutSubtreeIfNeeded];
        [controller setZoom:1.25];
        check(controller.formatBar.zoomPercent == 125 && controller.writingScroll.magnification == 1.875,
              @"Document zoom keeps its display scale");
        [controller.writing choosePaper:@"Pageless"];
        check(fabs(NSWidth(controller.writing.frame)-NSWidth(controller.writingScroll.contentView.bounds))<1,
              @"Pageless view reflows after zooming");
        BLWritingView *writing=controller.writing;
        NSString *sample=@"Café Cafe cafe cafeteria";
        [writing loadBody:sample archive:@""];
        [writing.textStorage addAttribute:NSFontAttributeName value:[NSFont systemFontOfSize:16] range:NSMakeRange(5,4)];
        [writing.entryUndoManager removeAllActions];
        [writing.layoutManager addTemporaryAttribute:NSBackgroundColorAttributeName value:BLRGB(0xFFF0B2) forCharacterRange:NSMakeRange(5,2)];
        [controller findInDocument:nil];
        controller.findField.stringValue=@"Cafe";
        [controller controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:controller.findField]];
        check(controller.documentMatches.count==3 && NSEqualRanges(writing.selectedRange,NSMakeRange(5,4)),@"Live find");
        NSMenuItem *option=[NSMenuItem new]; option.tag=1;
        [controller changeDocumentSearchOption:option];
        check(controller.documentMatches.count==2,@"Whole word");
        option.tag=0;
        [controller changeDocumentSearchOption:option];
        check(controller.documentMatches.count==1,@"Case sensitive");
        option.tag=2;
        [controller changeDocumentSearchOption:option];
        check(controller.documentMatches.count==2 && [controller.findStatus.stringValue isEqual:@"2 / 2"],@"Ignore accents and current count");
        [controller findNext:YES];
        check(NSEqualRanges(writing.selectedRange,NSMakeRange(0,4)),@"Wrap to first match");
        [controller toggleReplaceRow:nil];
        for (NSNumber *width in @[@360,@550,@1100]) {
            [controller.window setContentSize:NSMakeSize(width.doubleValue,520)];
            [content layoutSubtreeIfNeeded];
            for (NSView *view in controller.findView.subviews) if (!view.hidden)
                check(NSContainsRect(controller.findView.bounds,view.frame),@"Find controls within bounds");
        }
        controller.replaceField.stringValue=@"Shop";
        [controller replaceFound:controller.replaceAll];
        check([writing.string isEqual:@"Shop Shop cafe cafeteria"],@"Replace All honors options");
        check([[writing.textStorage attribute:NSFontAttributeName atIndex:5 effectiveRange:NULL] pointSize]==16,@"Replace All retains formatting");
        [writing.entryUndoManager undo];
        check([writing.string isEqual:sample],@"Single Undo restores all");
        [controller closeFind:nil];
        check(![writing.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:0 effectiveRange:NULL],@"Find highlights clear");
        [controller findInDocument:nil];
        [controller closeFind:nil];
        check([writing.string isEqual:sample],@"Search alone does not edit the text");
        [controller.saveTimer invalidate];
        checkOutline(controller);
        checkProjectWindowStrip(controller);
        checkDiscussion(controller);
        checkNewWorkspace(controller);
        checkExchange(controller);
        checkDocumentFormats(controller);
        checkSessions(controller);
        checkRevisionIntegration(controller);
        checkScholar(controller);
        if ([NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_PDF"] boolValue])
            checkTeXZoomWithComments(controller);
        checkReopening(controller);
        checkDialogLayout();
        puts("Workspace navigation, rename, command routing, menus and resizing passed.");
    }
    return 0;
}
