// Include the implementation to exercise private ZIP helpers and view state
// without exporting test-only selectors from the desktop app.
#import "../native/latex.m"

static void check(BOOL passed, NSString *why) {
    if (!passed) { NSLog(@"LaTeX editor test failed: %@", why); exit(1); }
}
static NSData *utf8(NSString *text) { return [text dataUsingEncoding:NSUTF8StringEncoding]; }

// Hold the completion so a test can pan, scroll and zoom while building.
@interface BLDelayedCompiler : BLTeXCompiler
@property (nonatomic,copy) void (^complete)(NSData *, NSString *);
@end
@implementation BLDelayedCompiler
- (void)compileFiles:(BLFiles *)files main:(NSString *)main engine:(NSString *)engine
           completion:(void (^)(NSData *, NSString *))completion {
    (void)files; (void)main; (void)engine;
    self.complete = completion;
}
@end

static NSData *pages(NSUInteger count, NSSize size) {
    NSTextView *canvas = [[NSTextView alloc] initWithFrame:(NSRect){NSZeroPoint,size}];
    canvas.string = @"Test article with selectable text.";
    NSData *one = [canvas dataWithPDFInsideRect:canvas.bounds];
    PDFDocument *doc = [PDFDocument new];
    for (NSUInteger i=0; i<count; i++) {
        PDFDocument *page = [[PDFDocument alloc] initWithData:one];
        [doc insertPage:[page pageAtIndex:0] atIndex:i];
    }
    return doc.dataRepresentation;
}
static void settle(BLTeXEditor *e) {
    [e layoutSubtreeIfNeeded];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.08]];
    [e layoutSubtreeIfNeeded];
}
static BOOL nearOrigin(NSScrollView *scroll,NSPoint p) {
    NSPoint origin = scroll.contentView.bounds.origin;
    return fabs(origin.x-p.x)<=1 && fabs(origin.y-p.y)<=1;
}
#import "textabs.inc"
#import "texsyntax.inc"
static void checkPreviewRebuild(BLTeXEditor *e, NSWindow *window) {
    BLTeXCompiler *original = e.compiler;
    BLDelayedCompiler *delayed = [BLDelayedCompiler new];
    e.compiler = delayed;
    NSData *article = pages(9,NSMakeSize(612,792));
    NSString *source = [@"Heading\n" stringByPaddingToLength:3200 withString:@"Long source\n" startingAtIndex:0];
    [e loadProject:@"" body:source];
    [window setContentSize:NSMakeSize(1290,695)];
    [e openProject]; delayed.complete(article,@"Success");
    settle(e);
    check(e.pdf.document.pageCount==9 && e.pdf.autoScales,@"Open in fit mode");
    CGFloat fit=e.pdf.scaleFactor;
    [e.zoomIn performClick:nil];
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-fit*M_SQRT2)<.001 &&
          [e.zoomPercent.stringValue isEqual:previewPercentage(e.pdf)],@"Zoom buttons choose a persistent percentage");
    [e.zoomPercent selectText:nil];
    NSTextView *zoomField=(NSTextView *)e.zoomPercent.currentEditor;
    check(zoomField!=nil,@"Zoom percentage can be edited");
    NSString *percent=[NSNumberFormatter localizedStringFromNumber:@137.5 numberStyle:NSNumberFormatterDecimalStyle];
    zoomField.string=[percent stringByAppendingString:@"%"];
    check([e control:e.zoomPercent textView:zoomField doCommandBySelector:@selector(insertNewline:)] &&
          fabs(e.pdf.scaleFactor-1.375)<.0001 && [e.zoomPercent.stringValue isEqual:previewPercentage(e.pdf)],
          @"Return applies a precise zoom percentage");
    [e.zoomPercent selectText:nil];
    zoomField=(NSTextView *)e.zoomPercent.currentEditor;
    zoomField.string=@"225%";
    check([e control:e.zoomPercent textView:zoomField doCommandBySelector:@selector(cancelOperation:)] &&
          fabs(e.pdf.scaleFactor-1.375)<.0001 && [e.zoomPercent.stringValue isEqual:previewPercentage(e.pdf)],
          @"Escape keeps the current zoom");
    CGFloat scale;
    check(!parsePreviewScale(@"225 garbage",&scale) && !parsePreviewScale(@"1%",&scale) &&
          !parsePreviewScale(@"NaN",&scale) && parsePreviewScale(@" 225 % ",&scale) && scale==2.25,
          @"Zoom validates the whole percentage and its range");
    check(parsePreviewScale(previewPercentageForScale(10),&scale) && scale==10,@"The maximum zoom percentage can be submitted as displayed");
    for (NSNumber *width in @[@980,@760,@360,@1290]) {
        [window setContentSize:NSMakeSize(width.doubleValue,695)];
        [e showPDF];
        settle(e);
        check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-1.375)<.0001 &&
              NSContainsRect(e.bounds,e.zoomPercent.frame) && NSMaxX(e.zoomOut.frame)<NSMinX(e.zoomPercent.frame) &&
              NSMaxX(e.zoomPercent.frame)<NSMinX(e.zoomIn.frame) && !e.zoomPercent.hidden,
              @"Resizing retains zoom and fits the percentage between the controls");
    }
    BLPreviewAnchor beforeTab=previewAnchor(e.pdf);
    check([e updatePath:nil to:@"notes.tex" duplicate:NO] && [e.openTabs containsObject:@"notes.tex"],@"New source opens a tab beside the PDF");
    [e activateFileTab:@"main.tex"];
    settle(e);
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-beforeTab.zoom)<.0001 && previewAnchor(e.pdf).page==beforeTab.page,
          @"Opening and switching source tabs preserves the PDF zoom and current page");
    [e.fit performClick:nil];
    check(e.pdf.autoScales,@"Fit follows the preview width again when requested");
    for (NSNumber *manual in @[@NO,@YES]) {
        e.automatic=!manual.boolValue;
        [e compile:manual.boolValue ? e.compileButton : nil];
        if (manual.boolValue) {
            e.pdf.autoScales=NO;
            e.pdf.scaleFactor=1.89;
        }
        [e.pdf layoutSubtreeIfNeeded];
        NSScrollView *scroll=e.pdf.documentView.enclosingScrollView;
        scrollPane(scroll,NSMakePoint(134,1857));
        e.source.selectedRange=NSMakeRange(7,0);
        scrollPane(e.sourceScroll,NSMakePoint(0,678));
        NSPoint pdf=scroll.contentView.bounds.origin, text=e.sourceScroll.contentView.bounds.origin;
        CGFloat zoom=e.pdf.scaleFactor;
        check(pdf.y>200 && text.y>200 && (!manual.boolValue || pdf.x>100),@"Fixture reaches a nontrivial scroll position");
        delayed.complete(article,@"Typeset");
        settle(e);
        check(nearOrigin(e.pdf.documentView.enclosingScrollView,pdf) && fabs(e.pdf.scaleFactor-zoom)<.0001 &&
              e.pdf.autoScales!=manual.boolValue,@"Rebuild holds the latest viewport and zoom");
        check(NSEqualRanges(e.source.selectedRange,NSMakeRange(7,0)) && nearOrigin(e.sourceScroll,text),@"Keep source selection and independent scroll");
    }
    NSPoint last=e.pdf.documentView.enclosingScrollView.contentView.bounds.origin;
    [e compile:nil];
    delayed.complete(nil,@"./main.tex:2: Control sequence.\n");
    settle(e);
    check(e.showLogs && e.pdf.hidden && e.pdf.document.pageCount==9,@"Keep last good PDF behind an error");
    [e compile:nil]; delayed.complete(article,@"Success");
    settle(e);
    check(!e.showLogs && nearOrigin(e.pdf.documentView.enclosingScrollView,last),@"Successful retry restores the preview");
    NSMenuItem *mode=[NSMenuItem new];
    for (NSNumber *layout in @[@2,@0,@1,@0]) {
        mode.tag = layout.integerValue;
        [e setLayoutAction:mode];
        settle(e);
        last=e.pdf.documentView.enclosingScrollView.contentView.bounds.origin;
        [e compile:nil]; delayed.complete(article,@"Success");
        settle(e);
        check(nearOrigin(e.pdf.documentView.enclosingScrollView,last) && e.layoutMode==mode.tag,@"Keep viewport in PDF-only, split and editor-only modes");
    }
    NSScrollView *scroll=e.pdf.documentView.enclosingScrollView;
    scrollPane(scroll, NSMakePoint(0,scroll.contentView.isFlipped ? NSHeight(scroll.documentView.bounds) : 0));
    settle(e);
    check(previewAnchor(e.pdf).page==8,@"Reach last page before shortening");
    [e compile:nil]; delayed.complete(pages(2,NSMakeSize(595,842)),@"Shorter output");
    settle(e);
    check(previewAnchor(e.pdf).page==1 && [e.pages.stringValue isEqual:@"2 / 2"] &&
          !e.next.enabled && e.previous.enabled,[NSString stringWithFormat:@"Shorter PDF clamps to last page and updates navigation (page %lu, status %@)",
          previewAnchor(e.pdf).page+1,e.pages.stringValue]);
    NSDictionary *saved=e.workspaceState;
    CGFloat beforeReopen=e.pdf.scaleFactor;
    [e loadProject:@"" body:source];
    [e openProject];
    [e restoreWorkspace:saved];
    delayed.complete(article,@"Reopened");
    settle(e);
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-beforeReopen)<.001 &&
          [e.zoomPercent.stringValue isEqual:previewPercentage(e.pdf)],@"The saved workspace restores exact zoom after reopening");
    [e loadProject:@"" body:source];
    [e openProject]; delayed.complete(article,@"Success");
    settle(e);
    check(e.pdf.currentPage==[e.pdf.document pageAtIndex:0] && e.pdf.autoScales,@"Do not leak viewport into next project");
    NSString *longLine = [@"This is a long line involving multiple words. "
        stringByPaddingToLength:176 withString:@"The figure floats on this page. " startingAtIndex:0];
    NSString *wrapped = [@"" stringByPaddingToLength:11200 withString:[longLine stringByAppendingString:@"\n"] startingAtIndex:0];
    [e loadProject:@"" body:wrapped];
    mode.tag = 1;
    [e setLayoutAction:mode];
    settle(e);
    scrollPane(e.sourceScroll,NSMakePoint(0,705));
    NSRect bounds = e.sourceScroll.contentView.bounds;
    NSPoint point = NSMakePoint(e.source.textContainerOrigin.x+1, NSMinY(bounds)+1);
    NSUInteger character = [e.source characterIndexForInsertionAtPoint:point];
    CGFloat offset = sourceLineY(e.source,character)-NSMinY(bounds);
    [e compile:nil]; delayed.complete(nil,@"./main.tex:2: Undefined control sequence.\n");
    settle(e);
    NSRect adjusted = e.sourceScroll.contentView.bounds;
    check(NSWidth(adjusted)<NSWidth(bounds) && NSMinY(bounds)>100 &&
          fabs(sourceLineY(e.source,character)-NSMinY(adjusted)-offset)<1,
          @"Error pane rewrap preserves the source at the top of the viewport");
    e.compiler=original;
}

static void checkDiscussion(BLTeXEditor *e) {
    BLFiles *files=@{@"main.tex":utf8(@"Seaside"),@"chapters/one.tex":utf8(@"Blue"),
                     @"picture.png":utf8(@"No source")};
    [e loadProject:packProject(files,@"main.tex",@"Automatic") body:@""];
    __block NSString *action=nil,*oldFile=nil,*newFile=nil;
    __block NSUInteger loads=0;
    e.discussionAction=^(NSString *command){ action=command; };
    e.discussionScopeChanged=^(NSString *old, NSString *newPath){
        if (!old && !newPath) loads++;
        else { oldFile=old; newFile=newPath; }
    };
    NSString *discussion=@"[{\"path\":\"chapters/one.tex\",\"text\":\"Verify the color\"}]";
    e.discussionJSON=discussion;
    check([e.discussionPath isEqual:@"main.tex"],@"Discussion scope starts in the main file");
    [e loadProject:e.serializedProject body:@""];
    check([e.discussionJSON isEqual:discussion] && [files isEqual:e.files],@"Discussion stays out of source files across save and reload");
    check([e openDiscussionPath:@"chapters/one.tex"] && [e.source.string isEqual:@"Blue"] && loads==2,@"Open correct file for a comment");
    NSMenuItem *add=[e.sourceMenu itemWithTitle:@"Add Comment…"];
    check(add.enabled && [add.keyEquivalent isEqual:@"m"] && add.keyEquivalentModifierMask==(NSEventModifierFlagCommand|NSEventModifierFlagOption),@"Comment shortcut in source menu");
    [NSApp sendAction:add.action to:add.target from:add];
    check([action isEqual:@"comment"],@"Source menu opens a comment composer");
    NSMenuItem *list=[e.projectMenu itemWithTitle:@"Comments"];
    [NSApp sendAction:list.action to:list.target from:list];
    check([action isEqual:@"comments"],@"Project menu opens discussion list");
    NSColor *color=BLRGB(0xE8DABB);
    [e.source.layoutManager addTemporaryAttribute:NSBackgroundColorAttributeName value:color forCharacterRange:NSMakeRange(1,1)];
    [e find:NO]; e.query.stringValue=@"Blue"; [e updateMatches:YES];
    [e findAction:e.findClose];
    check([[e.source.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:1 effectiveRange:NULL] isEqual:color],
          @"Find retains review highlights");
    check(![e openDiscussionPath:@"gone.tex"] && ![e openDiscussionPath:@"picture.png"],@"Do not open missing or binary comment targets");
    [e retirePath:@"chapters/one.tex" replacingWith:@"chapters/two.tex"];
    check([oldFile isEqual:@"chapters/one.tex"] && [newFile isEqual:@"chapters/two.tex"],@"Rename sends the old and new paths");
    [e openPath:@"picture.png"];
    check(!e.discussionPath && ![e.projectMenu itemWithTitle:@"Add Comment…"].enabled,@"Binary files cannot acquire source comments");
    [e loadProject:@"" body:@"Another project"];
    check(!e.discussionJSON,@"No discussion leaks across projects");
    e.discussionAction=nil; e.discussionScopeChanged=nil;
}

static void checkTreeMenu(BLTeXEditor *editor, NSWindow *window, NSPoint point) {
    NSPoint location = [editor.tree convertPoint:point toView:nil];
    NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:location
        modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
    [editor.tree rightMouseDown:event];
    NSView *menu = window.contentView.subviews.lastObject;
    NSPoint expected = [editor convertPoint:location fromView:nil];
    check([menu isKindOfClass:BLGlassMenu.class] && fabs(NSMinX(menu.frame)-expected.x)<1 &&
        fabs(NSMinY(menu.frame)-expected.y)<1, @"file tree menu opens at pointer");
    [BLGlassMenu close];
}

static void checkMenu(BLTeXEditor *editor, NSWindow *window) {
    [editor layoutSubtreeIfNeeded];
    NSInteger folder = [editor.fileRows indexOfObjectPassingTest:^BOOL(NSDictionary *entry, NSUInteger i, BOOL *stop) {
        (void)i; (void)stop; return [entry[@"folder"] boolValue];
    }];
    check(folder != NSNotFound, @"test project contains folder");
    checkTreeMenu(editor,window,NSMakePoint(75,NSMidY([editor.tree rectOfRow:0])));
    checkTreeMenu(editor,window,NSMakePoint(92,NSMidY([editor.tree rectOfRow:folder])));
    checkTreeMenu(editor,window,NSMakePoint(107,NSMaxY([editor.tree rectOfRow:editor.tree.numberOfRows-1])+12));
    check([editor.projectMenu itemWithTitle:@"New file…"] && [editor.compilerMenu itemWithTitle:@"Auto compile"]
          && [editor.layoutMenu itemWithTitle:@"Editor only"], @"header menus are available to the system menu bar");
    NSData *pdf = [editor.source dataWithPDFInsideRect:editor.source.bounds];
    editor.pdf.document = [[PDFDocument alloc] initWithData:pdf];
    editor.renderedPDF = pdf;
    [editor setNeedsLayout:YES];
    [editor layoutSubtreeIfNeeded];
    check(editor.pdf.document.pageCount != 0, @"offscreen test PDF");
    NSEvent *event = [NSEvent mouseEventWithType:NSEventTypeRightMouseDown
        location:[editor.pdf convertPoint:NSMakePoint(45,60) toView:nil] modifierFlags:0 timestamp:0
        windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
    check([editor.pdf menuForEvent:event] == nil, @"PDFKit context menu suppressed");
    [editor.pdf rightMouseDown:event];
    check([window.contentView.subviews.lastObject isKindOfClass:BLGlassMenu.class], @"custom PDF commands");
    [BLGlassMenu close];
}

static void finishBuild(BLTeXEditor *editor) {
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:195];
    while (editor.busy && deadline.timeIntervalSinceNow > 0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.015]];
    check(!editor.busy,@"compiler timeout");
    [editor layoutSubtreeIfNeeded];
}

static void checkCommandDiagnosis(BLTeXEditor *editor) {
    NSString *log = @"./main.tex:3: Paragraph ended before \\@newcommand was complete.\n";
    for (NSArray *sample in @[
        @[@"\\newcommand{\\heading}[1", @"]{%"],
        @[@"  \\renewcommand{\\heading}[2{%", @"]"],
        @[@"\\providecommand{\\heading}[1% comment", @"]{"],
        @[@"% \\newcommand{\\heading}[1", @""],
        @[@"\\newcommand{\\heading}[1]{%", @""],
        @[@"\\newcommand{\\heading}[1][default]{%", @""]
    ]) {
        NSString *text = [NSString stringWithFormat:@"%% Test\r\n%@\r\n  \\par #1}\r\n",sample[0]];
        [editor loadProject:@"" body:text];
        NSDictionary *issue = [editor issuesForLog:log].firstObject;
        check([(issue[@"insert"] ?: @"") isEqual:sample[1]],@"only incomplete argument counts offer a repair");
        if (issue[@"insert"]) {
            check([issue[@"line"] integerValue] == 2 && [issue[@"message"] containsString:@"\\heading"],
                  @"point to the declaration above the reported line");
            NSString *fixed = [text stringByReplacingCharactersInRange:NSMakeRange([issue[@"offset"] unsignedIntegerValue],0)
                                                            withString:issue[@"insert"]];
            check([fixed containsString:@"]{%"],@"repair preserves comments and line endings");
        }
        check([editor.mainSource isEqual:text],@"diagnostics never modify source");
    }
}

#import "texnavigation.inc"
static void checkBuilds(BLTeXEditor *editor, NSWindow *window, NSString *article) {
    NSMutableString *longSource=[@"\\documentclass{article}\n\\begin{document}\n" mutableCopy];
    for (NSUInteger i=0;i<6;i++)
        [longSource appendFormat:@"Page %lu.\\newpage\n%% More source\n%% A note\n%% B note\n%% C note\n%% D note\n%% E note\n%% F note\n%% G note\n%% H note\n%% I note\n%% J note\n",i+1];
    [longSource appendString:@"\\end{document}\n"];
    [editor loadProject:@"" body:longSource];
    [editor openProject];
    finishBuild(editor);
    check(editor.pdf.document.pageCount==6,editor.log.string);
    [editor.source insertText:@"Revised " replacementRange:[longSource rangeOfString:@"Page "]];
    [editor compile:nil];
    editor.pdf.autoScales=NO;
    editor.pdf.scaleFactor=1.55;
    [editor.pdf layoutSubtreeIfNeeded];
    NSScrollView *scroll=editor.pdf.documentView.enclosingScrollView;
    scrollPane(scroll,NSMakePoint(30,1480));
    scrollPane(editor.sourceScroll,NSMakePoint(0,403));
    NSPoint expected=scroll.contentView.bounds.origin, source=editor.sourceScroll.contentView.bounds.origin;
    finishBuild(editor); settle(editor);
    check([editor.pdf.document.string containsString:@"Revised"] && expected.y>0 && source.y>0 &&
          nearOrigin(editor.pdf.documentView.enclosingScrollView,expected) && nearOrigin(editor.sourceScroll,source) &&
          fabs(editor.pdf.scaleFactor-1.55)<.001,@"Real TeX recompile preserves source, PDF scroll and manual zoom");
    [editor loadProject:article body:@""];
    [editor openProject];
    finishBuild(editor);
    check(editor.pdf.document.pageCount && [editor.pdf.document.string containsString:@"Overview"],editor.log.string);
    check([editor.pdfSummary hasPrefix:@"1 page"] && [editor.pdfSummary containsString:@"word"] &&
          ![editor.pdfSummary containsString:@"not been compiled"],@"PDF statistics use the current output");
    [editor findPDFText:@"Overview" backwards:NO];
    check([editor.pdf.currentSelection.string containsString:@"Overview"],@"Find text in the compiled output");
    [editor findPDFText:@"Overview" backwards:YES];
    check([editor.pdf.currentSelection.string containsString:@"Overview"],@"Previous PDF result wraps");
    [editor.pdf clearSelection];
    [editor focusSource];
    NSString *snapshot = NSProcessInfo.processInfo.environment[@"BREATHLESS_TEX_SCREENSHOT"];
    if (snapshot.length) {
        [window setContentSize:NSMakeSize(1280,740)];
        [editor searchProject:nil];
        editor.projectQuery.stringValue = @"section";
        [editor scheduleProjectSearch];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.35]];
        [editor find:YES];
        editor.query.stringValue = @"document";
        [editor updateMatches:YES];
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.12]];
        [editor layoutSubtreeIfNeeded];
        NSBitmapImageRep *image = [editor bitmapImageRepForCachingDisplayInRect:editor.bounds];
        [editor cacheDisplayInRect:editor.bounds toBitmapImageRep:image];
        check([[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:snapshot atomically:YES],@"Save preview");
    }
    NSDictionary *files = @{@"main.tex":utf8(@"\\documentclass{article}\n\\begin{document}\n\\input{parts/child}\n\\end{document}\n"),
                            @"parts/child.tex":utf8(@"Welcome\n\\missingCommand\n")};
    [editor loadProject:packProject(files,@"main.tex",@"Automatic") body:@""];
    [editor openProject];
    editor.layoutMode = 1;
    finishBuild(editor);
    check([editor.errorDetail.stringValue containsString:@"Undefined control sequence"] &&
          [editor.errorLocation.stringValue containsString:@"parts/child.tex"] &&
          [editor.errorLocation.stringValue containsString:@"Line 2"],editor.log.string);
    for (NSNumber *width in @[@1240,@705,@640,@360]) {
        [window setContentSize:NSMakeSize(width.doubleValue,520)];
        [editor layoutSubtreeIfNeeded];
        check(!editor.errorButton.hidden && !editor.errorDetail.hidden && !editor.logScroll.hidden,@"failure shown in narrow window");
        for (NSView *view in editor.subviews) if (!view.hidden)
            check(NSContainsRect(editor.bounds,view.frame), @"diagnostic fits in window");
    }
    [editor nextIssue:nil];
    check([editor.active isEqual:@"parts/child.tex"] && !editor.sourceScroll.hidden && !editor.logs.hidden &&
          [[editor.source.string substringWithRange:editor.source.selectedRange] containsString:@"\\missingCommand"],
          @"error action selects offending line in the correct file");
    [editor.source insertText:@"Fixed.\n" replacementRange:editor.source.selectedRange];
    [editor compile:nil];
    finishBuild(editor);
    check(!editor.showLogs && !editor.issues.count && [editor.pdf.document.string containsString:@"Fixed."],editor.log.string);

    NSString *broken = @"\\documentclass{article}\n\\newcommand{\\heading}[1\n  \\par #1\\par}\n"
        @"\\begin{document}\\heading{Heading}\\end{document}\n";
    [editor loadProject:@"" body:broken];
    [editor openProject];
    finishBuild(editor);
    check([editor.mainSource isEqual:broken] && [editor.errorLocation.stringValue containsString:@"Line 2"] &&
          [editor.errorDetail.stringValue containsString:@"]{%"],editor.log.string);
    for (NSNumber *width in @[@360,@704,@1280]) {
        [window setContentSize:NSMakeSize(width.doubleValue,520)];
        [editor layoutSubtreeIfNeeded];
        check(!editor.repairButton.hidden && !editor.errorButton.hidden &&
              !NSIntersectsRect(editor.repairButton.frame,editor.errorDetail.frame) &&
              !NSIntersectsRect(editor.repairButton.frame,editor.errorButton.frame) &&
              NSContainsRect(editor.bounds,editor.repairButton.frame),@"repair and navigation fit alongside diagnostic");
    }
    [editor.repairButton performClick:nil];
    finishBuild(editor);
    check(editor.repairButton.hidden && !editor.issues.count && [editor.pdf.document.string containsString:@"Heading"],
          editor.log.string);
    [editor undo:nil];
    check([editor.mainSource isEqual:broken],@"command repair is a single undoable edit");
}

static void checkSearchAndNavigation(BLTeXEditor *editor, NSWindow *window) {
    NSString *text = @"Ink ink Inkwell ink\n\\input{parts/a}\n\\ref{h:1} \\cite{xx,galilei}\n\\greeting{}\n\\newcommand{\\greeting}{Hello}";
    BLFiles *files = @{@"main.tex":utf8(text),
                       @"parts/a.tex":utf8(@"% \\label{h:1}\n\\section{Title}\\label{h:1}\n"),
                       @"refs.bib":utf8(@"@book{galilei, title={Two sciences}}\n")};
    [editor loadProject:packProject(files,@"main.tex",@"Automatic") body:@""];
    [editor focusSource];
    [editor searchProject:nil];
    check(editor.liveSearch && !editor.projectQuery.hidden && editor.outline.rowHeight==44,@"Project search opens an inline sidebar");
    for (NSString *word in @[@"ink",@"missing",@"h:1"]) {
        editor.projectQuery.stringValue = word;
        [editor controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:editor.projectQuery]];
    }
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:3];
    while (editor.outlineRows.count!=3 && limit.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    check(editor.outlineRows.count==3 && [editor.outlineRows.firstObject[@"title"] isEqual:@"main.tex · 3"] &&
          [editor.outlineRows.lastObject[@"snippet"] containsString:@"\\label{h:1}"],@"Project search shows line and text previews for the latest query");
    [editor control:editor.projectQuery textView:(NSTextView *)editor.projectQuery.currentEditor doCommandBySelector:@selector(moveUp:)];
    [editor control:editor.projectQuery textView:(NSTextView *)editor.projectQuery.currentEditor doCommandBySelector:@selector(insertNewline:)];
    check([editor.active isEqual:@"parts/a.tex"] && editor.liveSearch &&
          [[editor.source.string substringWithRange:editor.source.selectedRange] isEqual:@"h:1"],@"Arrow keys and Return open a result without dismissing the other matches");
    [editor navigateBack:nil];
    [editor resetOutline:nil];
    check(!editor.liveSearch && editor.projectQuery.hidden && editor.outline.rowHeight==29,@"Close restores source outline");
    [editor find:NO];
    editor.query.stringValue = @"ink";
    [editor controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:editor.query]];
    check(editor.hits.count==4 && NSEqualRanges(editor.source.selectedRange,NSMakeRange(0,3)) &&
          [editor.matchCount.stringValue isEqual:@"1 / 4"],@"Live search counts case insensitive matches");
    check([editor.source.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:5 effectiveRange:NULL]!=nil,
        @"Search highlights matching text");
    NSMenuItem *option = [NSMenuItem new];
    option.tag = 1;
    [editor changeSearchOption:option];
    check(editor.hits.count==3,@"Whole word matches skip Inkwell");
    option.tag = 0;
    [editor changeSearchOption:option];
    check(editor.hits.count==2 && editor.source.selectedRange.location==4,@"Case sensitive live search");
    [editor findAction:editor.findPrevious];
    check(editor.source.selectedRange.location==16 && [editor.matchCount.stringValue isEqual:@"2 / 2"],@"Previous match wraps to end");
    [editor findAction:editor.findNext];
    check(editor.source.selectedRange.location==4,@"Next match wraps to start");
    [editor findAction:editor.findExpand];
    check(!editor.replacement.hidden,@"Expand Replace directly in Find");
    for (NSNumber *width in @[@360,@575,@704,@965,@1370]) {
        [window setContentSize:NSMakeSize(width.doubleValue,560)];
        [editor layoutSubtreeIfNeeded];
        for (NSView *view in editor.subviews) if (!view.hidden)
            check(NSContainsRect(editor.bounds,view.frame),@"Search controls fit every width");
        check(!NSIntersectsRect(editor.query.frame,editor.matchCount.frame) &&
              !NSIntersectsRect(editor.matchCount.frame,editor.findCase.frame) &&
              !NSIntersectsRect(editor.sourceCount.frame,editor.position.frame),@"Search and status stay separate");
    }
    editor.replacement.stringValue = @"\\emph{ink}";
    [editor findAction:editor.findReplaceAll];
    check([editor.mainSource hasPrefix:@"Ink \\emph{ink} Inkwell \\emph{ink}\n"],@"Literal LaTeX replacements honor search options");
    [editor findAction:editor.findClose];
    check(!editor.finding && ![editor.source.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:5 effectiveRange:NULL],
          @"Closing search removes temporary highlighting");
    [editor undo:nil];
    check([editor.mainSource isEqual:text],@"Replace all is one undoable edit");
    editor.source.selectedRange = NSMakeRange([text rangeOfString:@"parts/a"].location,0);
    [editor goToDefinition:nil];
    check([editor.active isEqual:@"parts/a.tex"],@"Jump to an extension-free included file");
    NSString *child = editor.source.string.copy;
    [editor.source insertText:@"child." replacementRange:NSMakeRange(child.length,0)];
    [editor navigateBack:nil];
    check([editor.active isEqual:@"main.tex"] && editor.source.selectedRange.location==[text rangeOfString:@"parts/a"].location,
          @"Go back returns to the original source location");
    [editor redo:nil];
    check([editor.mainSource hasPrefix:@"Ink \\emph{ink}"],@"File switching keeps the main file's redo stack");
    [editor undo:nil];
    [editor navigateForward:nil];
    check([editor.active isEqual:@"parts/a.tex"] && [editor.source.string hasSuffix:@"child."],@"Go forward restores edited file");
    [editor undo:nil];
    check([editor.source.string isEqual:child] && [editor.mainSource isEqual:text],@"Each source has its own undo stack");
    [editor openPath:@"main.tex"];
    editor.source.selectedRange = NSMakeRange([text rangeOfString:@"h:1"].location,0);
    [editor goToDefinition:nil];
    check([editor.active isEqual:@"parts/a.tex"] && editor.source.selectedRange.location==[child rangeOfString:@"h:1" options:NSBackwardsSearch].location,
          @"Jump to a real label, ignoring a commented copy");
    [editor navigateBack:nil];
    editor.source.selectedRange = NSMakeRange([text rangeOfString:@"galilei"].location,0);
    [editor goToDefinition:nil];
    check([editor.active isEqual:@"refs.bib"] && [[editor.source.string substringWithRange:editor.source.selectedRange] isEqual:@"galilei"],
          @"Multi-key citation opens its bibliography entry");
    [editor navigateBack:nil];
    editor.source.selectedRange = NSMakeRange([text rangeOfString:@"greeting"].location,0);
    [editor goToDefinition:nil];
    check(editor.source.selectedRange.location==[text rangeOfString:@"greeting" options:NSBackwardsSearch].location,
          @"Custom commands jump to their declaration");
    [editor navigateBack:nil];
    check(editor.source.selectedRange.location==[text rangeOfString:@"greeting"].location,@"Same-file navigation restores caret");
    [editor loadProject:@"" body:@"e\u0301 👩‍🔬\n"];
    check(!editor.sourceUndo.canUndo && !editor.back.count && !editor.forward.count,@"Navigation and undo never leak between projects");
    check([[editor sourceCountForMetric:2] hasPrefix:@"2 "],@"Counts composed characters instead of UTF-16 units");
    editor.source.selectedRange = NSMakeRange(0,2);
    check([[editor sourceCountForMetric:1] isEqual:@"1 character selected"],@"Metrics respect selection");
    [editor loadProject:@"" body:@"  \\begin{itemize}\\end{itemize}"];
    editor.source.selectedRange = NSMakeRange([editor.mainSource rangeOfString:@"\\end"].location,0);
    [editor smartReturn];
    check([editor.mainSource isEqual:@"  \\begin{itemize}\n    \n  \\end{itemize}"] &&
          editor.source.selectedRange.location==[editor.mainSource rangeOfString:@"\n  \\end"].location,@"Environment indentation positions the caret");
    [editor.source insertText:@"\\item hello" replacementRange:editor.source.selectedRange];
    [editor smartReturn];
    check([editor.mainSource containsString:@"\\item hello\n    \\item \n"],@"Return continues a list");
    [editor smartReturn];
    check([editor.mainSource containsString:@"\\item hello\n    \n"],@"Return leaves an empty item");
    [editor loadProject:@"" body:@"alpha\r\n  beta"];
    editor.source.selectedRange = NSMakeRange(editor.mainSource.length,0);
    [editor smartReturn];
    check([editor.mainSource hasSuffix:@"beta\r\n  "],@"Automatic indentation respects existing CRLF");
    [editor loadProject:@"" body:@"  beta\ngamma"];
    editor.source.selectedRange = NSMakeRange(4,0);
    [editor editLines:0];
    check(editor.source.selectedRange.location==6 && [editor.mainSource hasPrefix:@"%   beta"],@"Commenting preserves column relative to text");
    [editor editLines:0];
    check(editor.source.selectedRange.location==4 && [editor.mainSource hasPrefix:@"  beta"],@"Uncommenting restores caret");
    [window setContentSize:NSMakeSize(1240,730)];
}
#import "tex9.inc"
#import "texexports.inc"
#import "texundo.inc"
#import "texwriting.inc"
int main(int argc, char **argv) {
    @autoreleasepool {
        check(argc == 2, @"temporary test directory");
        BLTeXTestApplication *app=[BLTeXTestApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window = [[BLCommandWindow alloc] initWithContentRect:NSMakeRect(0,0,1240,730)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLTeXEditor *editor = [[BLTeXEditor alloc] initWithFrame:window.contentView.bounds];
        window.contentView = editor;
        app.testWindow=window;
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        __block NSUInteger changes = 0;
        editor.changed = ^{ changes++; };
        checkSearchAndNavigation(editor,window);
        checkDiscussion(editor);
        changes = 0;
        checkCommandDiagnosis(editor);

        NSURL *temp = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]] isDirectory:YES];
        checkExportActions(temp,[NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_COMPILE"] boolValue]);
        NSURL *project = [temp URLByAppendingPathComponent:@"article" isDirectory:YES];
        NSError *error = nil;
        NSString *main = @"\\documentclass{article}\n\\begin{document}\n\\input{parts/a}\n\\end{document}\n";
        NSString *latin = @"\\usepackage[latin1]{inputenc}\nCafé";
        NSString *wide = @"Résumé 文章";
        BLFiles *files = @{@"paper.ltx":utf8(main), @"parts/a.tex":utf8(@"\\section{Overview}\n"),
            @"figure.png":[NSData dataWithBytes:"\x89PNG\0\xff" length:6],
            @"parts/legacy.tex":[latin dataUsingEncoding:NSISOLatin1StringEncoding],
            @"wide.tex":[wide dataUsingEncoding:NSUTF16StringEncoding],
            @"references.bib":utf8(@"@article{example,title={Title}}\n")};
        NSMutableDictionary *wrapped = [NSMutableDictionary dictionary];
        for (NSString *path in files) {
            NSURL *file = [project URLByAppendingPathComponent:path];
            check([NSFileManager.defaultManager createDirectoryAtURL:file.URLByDeletingLastPathComponent
                withIntermediateDirectories:YES attributes:nil error:&error], error.localizedDescription);
            check([files[path] writeToURL:file atomically:YES], path);
            wrapped[[@"article" stringByAppendingPathComponent:path]] = files[path];
        }
        NSURL *zip = [temp URLByAppendingPathComponent:@"article.zip"];
        check([zipProject(wrapped) writeToURL:zip atomically:YES], @"create a wrapped project ZIP");
        NSString *folder = [BLTeXEditor projectForURL:project error:&error];
        NSString *zipped = [BLTeXEditor projectForURL:zip error:&error];
        check(folder && [folder isEqual:zipped], error.localizedDescription ?: @"folder and ZIP import match");
        check([[BLTeXEditor mainSourceForProject:folder] isEqual:main], @"pick the .ltx root by document class");
        [editor loadProject:zipped body:@""];
        [editor focusSource];
        check(changes == 0 && !editor.busy, @"loading and refocusing alone do not execute a project");
        check(editor.source.font.pointSize < 14, @"compact LaTeX source font");
        [editor openProject];
        check(changes == 0 && editor.busy && editor.openingPreview, @"entering a saved LaTeX project compiles without modifying it");
        [editor stop];
        editor.readOnly = YES;
        [editor openProject];
        check(!editor.busy,@"read-only projects do not start builds");
        editor.readOnly = NO;
        NSDictionary *issue = [editor issuesForLog:@"./parts/a.tex:9: Undefined control sequence.\nl.9 \\unknown\n"].firstObject;
        check([issue[@"file"] isEqual:@"parts/a.tex"] && [issue[@"line"] isEqual:@9] &&
              [issue[@"message"] isEqual:@"Undefined control sequence."], @"nested compiler errors resolve to project files");
        issue = [editor issuesForLog:@"Engine output\n!pdfTeX error: Missing font\nlatexmk exited with status 1."].firstObject;
        check([issue[@"message"] containsString:@"Missing font"] && ![issue[@"line"] integerValue],@"unlocated compiler errors");
        check([editor.files isEqual:files] && [editor.serializedProject isEqual:folder], @"all file bytes preserved");
        check([zipProject(editor.files) writeToURL:zip atomically:YES], @"export ZIP");
        check([[BLTeXEditor projectForURL:zip error:&error] isEqual:folder], @"ZIP round trip");
        checkMenu(editor,window);

        [editor openPath:@"parts/a.tex"];
        [editor.source insertText:@"More" replacementRange:NSMakeRange(editor.source.string.length,0)];
        check(changes > 0 && [editor.mainSource isEqual:main], @"editing a secondary file");
        [editor loadProject:editor.serializedProject body:@""];
        [editor openPath:@"parts/a.tex"];
        check([editor.source.string hasSuffix:@"More"], @"reload secondary file");
        [editor openPath:@"wide.tex"];
        check([editor.source.string isEqual:wide], @"decode UTF-16");
        [editor.source insertText:@"!" replacementRange:NSMakeRange(wide.length,0)];
        check([editor.files[@"wide.tex"] isEqual:[[wide stringByAppendingString:@"!"] dataUsingEncoding:NSUTF16StringEncoding]],
              @"keep UTF-16 byte order and marker");
        [editor openPath:@"parts/legacy.tex"];
        check([editor.source.string isEqual:latin], @"decode inputenc");
        [editor.source insertText:@"é" replacementRange:NSMakeRange(latin.length,0)];
        check([editor.files[editor.active] isEqual:[[latin stringByAppendingString:@"é"] dataUsingEncoding:NSISOLatin1StringEncoding]],
              @"keep Latin-1 on edit");
        [editor convertSource:nil];
        check([editor.files[editor.active] isEqual:utf8(@"\\usepackage[utf8]{inputenc}\nCaféé")], @"explicit conversion");

        for (NSString *path in @[@"../escape.tex",@"MAIN.tex",@"main.tex/file"]) {
            BLFiles *invalid = @{@"main.tex":utf8(main),path:utf8(@"x")};
            check([zipProject(invalid) writeToURL:zip atomically:YES], @"write malformed ZIP");
            check(![BLTeXEditor projectForURL:zip error:&error], @"traversing or ambiguous ZIP path rejected");
        }
        for (NSString *archive in @[@"not JSON", @"{\"version\":1,\"files\":{\"a.tex\":\"!!!\"},\"main\":\"a.tex\"}",
                                    packProject(@{@"a.txt":utf8(main)},@"a.txt",@"Automatic")]) {
            [editor loadProject:archive body:main];
            editor.readOnly = NO;
            [editor openProject];
            check(!editor.busy,@"unreadable projects do not auto-compile");
            check(!editor.projectReadable && !editor.source.editable && [editor.mainSource isEqual:main] &&
                [editor.serializedProject isEqual:archive], @"read-only recovery retains the original archive");
        }
        [editor loadProject:folder body:@""];
        check(editor.projectReadable && editor.source.editable, @"editing resumes for valid projects");
        for (NSNumber *width in @[@360,@475,@585,@704,@760,@910,@965,@1200,@1700]) {
            [window setContentSize:NSMakeSize(width.integerValue,520)];
            [editor layoutSubtreeIfNeeded];
            for (NSView *view in editor.subviews) if (!view.hidden)
                check(NSContainsRect(editor.bounds,view.frame), @"responsive layout");
        }
        [editor loadProject:@"" body:BLTeXEditor.starterSource];
        [editor openProject];
        check(editor.busy && editor.openingPreview, @"new project starts a preview");
        [editor.source insertText:main replacementRange:NSMakeRange(0,editor.source.string.length)];
        check(!editor.busy && [editor.compileButton.title isEqual:@"Compile"] &&
              [editor.files[@"main.tex"] isEqual:utf8(main)], @"pasting cancels the stale starter preview");
        [editor stop];
        checkProjectUndo(editor,temp);
        checkSourceTools(editor);
        checkStructuralCommands(editor);
        checkTypingAssistance(editor,window);
        checkSyntaxAndLint(editor);
        checkFileTabs(editor,window);
        if ([NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_COMPILE"] boolValue]) {
            // PDFKit may require access to macOS image analysis services.
            checkPreviewRebuild(editor,window);
            checkBuilds(editor,window,folder);
            checkSync(editor,window);
            checkCompletedProjectBuild(editor);
            checkPackageTrials(editor,window);
        }
        NSLog(@"LaTeX editor checks passed.");
    }
    return 0;
}
