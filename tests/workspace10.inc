static void waitForLayout(BLController *c) {
    [c.window.contentView layoutSubtreeIfNeeded];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.08]];
    [c.window.contentView layoutSubtreeIfNeeded];
}

static void checkTeXZoomWithComments(BLController *c) {
    [c.window setContentSize:NSMakeSize(1460,720)];
    [c showEditor:1019 date:@"2026-01-01" title:@"Preview zoom" body:@"LaTeX source" archive:@""
            tags:@"" favorite:NO trashed:NO kind:BLLatex];
    [c setWritingScreen:YES];
    [c.tex stop];
    NSView *paper=[[NSView alloc] initWithFrame:NSMakeRect(0,0,612,792)];
    NSData *output=[paper dataWithPDFInsideRect:paper.bounds];
    PDFView *pdf=[c.tex valueForKey:@"pdf"];
    [c.tex setValue:output forKey:@"renderedPDF"];
    pdf.document=[[PDFDocument alloc] initWithData:output];
    waitForLayout(c);
    [[c.tex valueForKey:@"zoomIn"] performClick:nil];
    CGFloat zoom=pdf.scaleFactor;
    CGFloat width=NSWidth(pdf.frame);
    NSTextField *percent=[c.tex valueForKey:@"zoomPercent"];
    NSString *readout=percent.stringValue;
    check(pdf.document.pageCount==1 && !pdf.autoScales && !percent.hidden,@"Manual preview zoom with the comments panel closed");
    [c setDiscussionVisible:YES];
    waitForLayout(c);
    check(!pdf.hidden && NSWidth(pdf.frame)<width && fabs(pdf.scaleFactor-zoom)<.0001 &&
          [percent.stringValue isEqual:readout],@"Opening comments narrows the PDF without scaling it");
    [c setDiscussionVisible:NO];
    waitForLayout(c);
    check(fabs(NSWidth(pdf.frame)-width)<1 && fabs(pdf.scaleFactor-zoom)<.0001 &&
          [percent.stringValue isEqual:readout],@"Closing comments restores the pane width at the same zoom");
    [c leaveEntry];
    puts("LaTeX preview zoom holds while opening and closing comments.");
}

static void checkReopening(BLController *c) {
    [c setWritingScreen:NO];
    NSString *prior=c.libraryDirectory;
    NSMutableDictionary *prefs=c.libraryPreferences;
    NSString *dir=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    check([NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:NO attributes:nil error:NULL],@"Temporary workspace");
    c.libraryDirectory=dir; c.libraryPreferences=[NSMutableDictionary dictionary];
    [c.window setContentSize:NSMakeSize(1170,735)];
    NSString *body=[@"First line\n" stringByPaddingToLength:12000 withString:@"Writing at the water’s edge.\n" startingAtIndex:0];
    void (^show)(uint64_t,NSString *,BLFileKind)=^(uint64_t uid,NSString *archive,BLFileKind kind) {
        [c showEditor:uid date:@"2026-01-01" title:@"Test" body:kind==BLDocument ? body : @"" archive:archive tags:@"" favorite:NO trashed:NO kind:kind];
        [c setWritingScreen:YES]; waitForLayout(c);
        check([[c commandsForName:@"Edit"] itemWithTitle:@"Suggesting"].target==c.discussionPanel,@"Edit menu enables Suggesting");
    };
    show(1010,@"",BLDocument);
    [c setZoom:1.1]; [c setDiscussionVisible:YES]; waitForLayout(c);
    BLWritingView *w=c.writing;
    NSRange range=NSMakeRange(6728,7); w.selectedRange=range;
    [w scrollRangeToVisible:range]; waitForLayout(c);
    CGFloat y=NSMinY(c.writingScroll.documentVisibleRect);
    check(y>100,@"Document scrolled away from first page");
    show(1011,@"",BLDocument);
    check(c.discussionPanel.hidden,@"Unrelated document does not inherit an open panel");
    w.selectedRange=NSMakeRange(32,4);
    show(1010,@"",BLDocument);
    check(NSEqualRanges(range,w.selectedRange) && fabs(NSMinY(c.writingScroll.documentVisibleRect)-y)<2 &&
          !c.discussionPanel.hidden && fabs(c.writingScroll.magnification-1.65)<.01,@"Direct file switch restores selection, scroll, zoom and discussion");
    [c leaveEntry];
    NSString *file=[dir stringByAppendingPathComponent:@"Library preferences.json"];
    c.libraryPreferences=[NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfFile:file] options:NSJSONReadingMutableContainers error:NULL];
    check([c.libraryPreferences[@"workspace-1010"][@"selection"] isEqual:NSStringFromRange(range)],@"Selection persisted on disk");
    show(1011,@"",BLDocument);
    check(NSEqualRanges(w.selectedRange,NSMakeRange(32,4)),@"The second document kept its own selection");
    [c leaveEntry];
    [c.window setContentSize:NSMakeSize(960,610)]; show(1010,@"",BLDocument);
    check(NSEqualRanges(w.selectedRange,range) && NSMinY(c.writingScroll.documentVisibleRect)>100,@"Reopen after resize");
    [c leaveEntry];
    BLBinder *book=BLBinder.starter;
    BLPart *scene=[BLPart named:@"A late chapter" folder:NO];
    scene.data[@"body"]=body; [book.draft append:scene];
    NSString *archive=book.encoded;
    show(1012,archive,BLManuscript);
    check([c.book openDiscussionSection:scene.uid],@"Open a second scene");
    BLWritingView *sceneText=c.book.activeWriting;
    check(sceneText.string.length>NSMaxRange(range),@"Scene body loaded");
    sceneText.selectedRange=range; [sceneText scrollRangeToVisible:range]; waitForLayout(c);
    CGFloat before=[c.book.workspaceState[@"scrollY"] doubleValue];
    [c leaveEntry]; show(1011,@"",BLDocument); show(1012,archive,BLManuscript);
    check([c.book.discussionSection isEqual:scene.uid] && NSEqualRanges(c.book.activeWriting.selectedRange,range) &&
        before>0 && fabs([c.book.workspaceState[@"scrollY"] doubleValue]-before)<2,@"Manuscript returns to the previous scene and position");
    [c leaveEntry];
    c.libraryPreferences=prefs; c.libraryDirectory=prior;
    check([NSFileManager.defaultManager removeItemAtPath:dir error:NULL],@"Remove private workspace fixture");
    puts("Workspace round trips passed for direct switches, saved selections, zoom, comments and manuscript scenes.");
}
static void checkDialogLayout(void) {
    BLScaleHost *host=[[BLScaleHost alloc] initWithContentRect:NSMakeRect(0,0,880,710) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    NSData *src=[@"% Notes for a coauthor\n\\author{Alex}\n" dataUsingEncoding:NSUTF8StringEncoding];
    NSString *json=[NSString stringWithFormat:@"{\"files\":{\"main.tex\":\"%@\"}}",[src base64EncodedStringWithOptions:0]];
    BLReviewExport(host,@"tex-project",nil,nil,json,nil,^(NSString *scope,NSRange r){(void)scope;(void)r;},nil);
    NSView *content=host.captured.contentView;
    check(content && NSHeight(content.bounds)<470,@"Review report fits its content");
    BOOL found=NO;
    for (NSView *v in content.subviews) if ([v isKindOfClass:NSScrollView.class]) {
        NSTextView *report=((NSScrollView *)v).documentView;
        found=[report.string containsString:@"main.tex, line 2"] && [report.string containsString:@"Alex"] && [report.string containsString:@"Notes for a coauthor"];
    }
    check(found,@"Export review identifies file, line and the quoted source");
    NSString *dir=NSProcessInfo.processInfo.environment[@"BREATHLESS_PREVIEWS"];
    if (dir.length) {
        [content layoutSubtreeIfNeeded];
        NSBitmapImageRep *img=[content bitmapImageRepForCachingDisplayInRect:content.bounds];
        [content cacheDisplayInRect:content.bounds toBitmapImageRep:img];
        NSData *png=[img representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        check([png writeToFile:[dir stringByAppendingPathComponent:@"export-review10.png"] atomically:YES],@"Capture report layout");
    }
    [host setContentSize:NSMakeSize(360,470)];
    NSString *detail=[@"A sentence with a fairly long description. " stringByPaddingToLength:2100 withString:@"A second line and a third. " startingAtIndex:0];
    BLMessage(host,@"A longer error message that should be readable",detail);
    BOOL full=NO;
    for (NSView *v in host.captured.contentView.subviews) if ([v isKindOfClass:NSScrollView.class]) {
        NSTextField *body=((NSScrollView *)v).documentView;
        full=NSHeight(body.frame)>NSHeight(v.frame) && [body.stringValue isEqual:detail];
    }
    check(full && NSHeight(host.captured.contentView.bounds)<440,@"Long details remain available in a scroll view");
    BLReviewRows(host,@"Review selected changes",@"Choose which changes to keep in the new copy.",
        @[@[@"Chapter 1", [detail substringToIndex:115]],@[@"Final chapter",@"No changes."]],@"Keep Selected Changes",YES,^(NSIndexSet *result){(void)result;});
    NSView *sheet=host.captured.contentView;
    NSTableView *list=[sheet valueForKey:@"list"];
    check(NSHeight([list rectOfRow:0])>NSHeight([list rectOfRow:1]),@"Review rows adapt to their details");
    for (NSView *a in sheet.subviews) {
        check(NSContainsRect(sheet.bounds,a.frame),@"Review controls fit in a compact sheet");
        for (NSView *b in sheet.subviews) if (a!=b) check(!NSIntersectsRect(a.frame,b.frame),@"Review controls do not overlap");
    }
    puts("Compact export reviews, readable messages and variable-height action rows passed.");
}
