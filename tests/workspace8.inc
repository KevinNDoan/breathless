@interface BLMarkerFixtureWindow : NSWindow
@property (nonatomic,strong) NSWindow *testSheet;
@property (nonatomic,copy) void (^reply)(NSModalResponse);
@end
@implementation BLMarkerFixtureWindow
- (void)beginSheet:(NSWindow *)sheet completionHandler:(void (^)(NSModalResponse))handler {
    self.testSheet=sheet; self.reply=handler;
}
@end
@interface BLDiscussionPanel (ReviewExtensionTests)
- (void)reviewOption:(NSMenuItem *)item;
- (NSArray *)decisionTexts:(NSDictionary *)thread;
- (void)resolve:(NSMutableDictionary *)thread;
- (void)replacePassage:(NSMutableDictionary *)thread with:(NSString *)value;
- (void)cancelDraft;
- (NSString *)report;
- (NSArray *)orderedThreads;
@end
static void checkNewWorkspace(BLController *c) {
    [c showEditor:107 date:@"2026-01-01" title:@"Changes" body:@"alpha 10 beta 20" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES]; BLWritingView *w=c.writing;
    BLWritingView *layout=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,612,792)];
    NSString *run=[@"Second passage and more words here. " stringByPaddingToLength:5100 withString:@"Continuity of the chapter. " startingAtIndex:0];
    NSString *story=[NSString stringWithFormat:@"First page\n%@\nLast page",run];
    [layout loadBody:story archive:@""];
    layout.selectedRange=[story rangeOfString:run];
    for (NSString *name in @[@"Landscape",@"Two Columns"]) {
        NSMenuItem *item=[layout.sectionLayoutMenu itemWithTitle:name];
        check(item && [NSApp sendAction:item.action to:item.target from:item],@"Set section geometry");
    }
    check(layout.usesSectionLayout,@"Section layout exists");
    NSString *archive=[layout encodedDocument:NULL];
    check(archive && [layout loadBody:story archive:archive] && layout.usesSectionLayout,@"Section layout reload");
    NSData *bytes=layout.sectionPDF;
    PDFDocument *proof=[[PDFDocument alloc] initWithData:bytes];
    check(proof.pageCount>=3 && [[proof pageAtIndex:0].string containsString:@"First page"] &&
          [[proof pageAtIndex:1].string containsString:@"Second passage"] &&
          [[proof pageAtIndex:proof.pageCount-1].string containsString:@"Last page"],@"Section output preserves body order");
    check(NSWidth([[proof pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox])==612 &&
          NSWidth([[proof pageAtIndex:1] boundsForBox:kPDFDisplayBoxMediaBox])==792 &&
          NSHeight([[proof pageAtIndex:proof.pageCount-1] boundsForBox:kPDFDisplayBoxMediaBox])==792,@"Landscape between portrait sheets");
    BOOL rightColumn=NO;
    for (PDFSelection *result in [proof findString:@"Continuity" withOptions:0])
        if (NSMinX([result boundsForPage:result.pages.firstObject])>396) rightColumn=YES;
    check(rightColumn,@"Text flows into a second column");
    NSString *original=w.string.copy;
    [w loadBody:[@"A line before a break.\n" stringByPaddingToLength:6500 withString:@"A page of sample text.\n" startingAtIndex:0] archive:@""];
    [c applyZoom:1.5]; [c.writingScroll fitDocument]; [w.layoutManager ensureLayoutForTextContainer:w.textContainer];
    NSUInteger second=0;
    for (NSUInteger i=0;i<w.string.length;i+=23) {
        NSRect line=[w.layoutManager lineFragmentRectForGlyphAtIndex:[w.layoutManager glyphIndexForCharacterAtIndex:i] effectiveRange:NULL];
        if (line.origin.y>760) { second=i; break; }
    }
    check(second>0,@"Found a line on the next page");
    [w scrollRangeToVisible:NSMakeRange(second,6)];
    NSRect frame=[w firstRectForCharacterRange:NSMakeRange(second,0) actualRange:NULL];
    NSPoint anchor=[c.window convertPointFromScreen:NSMakePoint(NSMidX(frame),NSMidY(frame))];
    c.writingScroll.pointerZoom(anchor,1.8);
    NSRect zoomed=[w firstRectForCharacterRange:NSMakeRange(second,0) actualRange:NULL];
    check(fabs(c.writingScroll.magnification-1.8)<.01 && fabs(frame.origin.y-zoomed.origin.y)<3,@"Pointer zoom anchors text at a page turn");
    [w loadBody:original archive:@""]; [c applyZoom:1.5];
    w.selectedRange=NSMakeRange(9,4);
    NSDictionary *snapshot=c.workspaceSnapshot;
    check([NSJSONSerialization isValidJSONObject:snapshot],@"Serializable workspace");
    w.selectedRange=NSMakeRange(0,0); [c applyWorkspace:snapshot layoutOnly:NO];
    check(NSEqualRanges(w.selectedRange,NSMakeRange(9,4)),@"Caret restored");
    [c focusWorkspace:nil]; check(c.quietWriting && c.formatBar.hidden && c.menuButtons.firstObject.hidden && c.extraMenus.hidden,@"Focus hides controls");
    [c focusWorkspace:nil]; check(!c.quietWriting && !c.menuButtons.firstObject.hidden && !c.historyButton.hidden,@"Focus restores controls");
    [c findInDocument:nil]; c.findWholeWords=NO; c.findIgnoreAccents=NO; c.searchRegex=YES;
    c.findField.stringValue=@"(\\w+) (\\d+)"; [c refreshDocumentSearch];
    check(c.documentMatches.count==2 && [[c replacementFor:c.documentMatches.lastObject template:@"$2 $1"] isEqual:@"20 beta"],@"Capture groups");
    c.fixedSearchRange=[NSValue valueWithRange:NSMakeRange(9,7)]; [c refreshDocumentSearch];
    check(c.documentMatches.count==1,@"Selection only"); c.fixedSearchRange=nil;
    c.findField.stringValue=@"[a"; [c refreshDocumentSearch]; check(c.patternError.length && !c.documentMatches.count,@"Invalid regex");
    c.findField.stringValue=@"(\\w+) (\\d+)"; [c refreshDocumentSearch];
    [c applyHits:c.documentMatches values:@[@"one",@"two and three"] all:YES];
    check([w.string isEqual:@"one two and three"],@"Variable replacement lengths");
    c.searchRegex=NO; [c closeFind:nil]; [c setDiscussionVisible:YES];
    BLDiscussionPanel *panel=c.discussionPanel;
    w.selectedRange=NSMakeRange(4,3); [panel compose];
    NSTextView *field=[panel valueForKey:@"input"]; [field insertText:@"Review two" replacementRange:NSMakeRange(0,0)];
    NSString *draft=panel.encoded; [panel loadJSON:draft]; [panel observeSource:w];
    check([field.string isEqual:@"Review two"] && !panel.openCount,@"An unposted draft survives a reopen");
    [panel cancelDraft]; check(!panel.encoded,@"Discard unposted comment");
    w.selectedRange=NSMakeRange(4,3); [panel compose]; postReview(panel,@"Is this correct?");
    NSMutableDictionary *t=thread(panel); t[@"expected"]=@"two";
    [panel replacePassage:t with:@"second"];
    check([w.string isEqual:@"one second and three"] && [t[@"after"] isEqual:@"second"] && [panel.report containsString:@"Is this correct?"],@"Apply a proposal and export the resolved text");
    NSMenuItem *track=[NSMenuItem new]; track.title=@"Track prose edits"; [panel reviewOption:track];
    [w insertText:@"first" replacementRange:NSMakeRange(0,3)];
    t=thread(panel); check([t[@"was"] isEqual:@"one"] && [t[@"quote"] isEqual:@"first"],@"Track replacement");
    NSArray *markers=c.reviewOutlineRows;
    check([c.workspaceMenu itemWithTitle:@"Review outline…"].target==c && markers.count==2,@"Workspace reveals both resolved and open review markers");
    check([markers[0][@"heading"] containsString:@"Tracked edit"] && [markers[0][@"text"] containsString:@"first"] &&
          [markers[1][@"text"] containsString:@"Is this correct?"],@"Accessible marker text is in source order");
    BLMarkerFixtureWindow *host=[[BLMarkerFixtureWindow alloc] initWithContentRect:NSMakeRect(0,0,620,400)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    __block NSDictionary *activation=nil;
    BLPresentReviewOutline(host,markers,^(NSDictionary *row){ activation=row; });
    NSView *outline=host.testSheet.contentView;
    NSTableView *markerTable=[outline valueForKey:@"list"];
    NSTextView *markerDetail=[outline valueForKey:@"detail"];
    check(markerTable.numberOfRows==2 && markerTable==host.testSheet.initialFirstResponder && markerTable.accessibilityLabel.length &&
          markerDetail.selectable && !markerDetail.editable,@"Text-only marker list starts with keyboard focus and accessible detail");
    NSTextField *filter=[outline valueForKey:@"search"]; filter.stringValue=@"Is this correct?";
    [filter.delegate controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:filter]];
    check(markerTable.numberOfRows==1 && [markerDetail.string containsString:@"Is this correct?"],@"Restrict the outline to matching comment text");
    host.reply(NSModalResponseOK); host.reply=nil;
    check([activation isEqual:markers[1]],@"Activate the filtered marker, not a row from the unfiltered list");
    [panel openReviewMarker:markers[0][@"id"]];
    check(NSEqualRanges(w.selectedRange,NSMakeRange(0,5)),@"Marker jump selects the changed text");
    [panel replacePassage:t with:t[@"was"]]; check([w.string hasPrefix:@"one "],@"Reject an individual change");
    [c applyHits:@[[NSValue valueWithRange:[w.string rangeOfString:@"one"]],[NSValue valueWithRange:[w.string rangeOfString:@"three"]]]
          values:@[@"first",@"third"] all:YES];
    t=thread(panel);
    check([t[@"was"] isEqual:@"three"] && [t[@"quote"] isEqual:@"third"] && [w.string hasPrefix:@"first "],@"Track both replacements");
    [panel replacePassage:t with:t[@"was"]];
    check([w.string hasPrefix:@"first "] && [w.string hasSuffix:@"three"],@"Reject one variable-length replacement");
    check([[panel decisionTexts:t] isEqual:@[@"three",@"third",@"three"]],@"Reject keeps both proposal and original text in history");
    NSMutableDictionary *keep=[panel valueForKey:@"threads"][1];
    check([[panel decisionTexts:keep] isEqual:@[@"one",@"first",@"first"]],@"Proposal preview uses the actual resulting text");
    [panel resolve:keep];
    NSString *reviewed=panel.encoded;
    [panel loadJSON:reviewed]; [panel observeSource:w];
    check([[[panel valueForKey:@"threads"][1] objectForKey:@"after"] isEqual:@"first"] &&
        [[panel decisionTexts:thread(panel)] isEqual:@[@"three",@"third",@"three"]],@"Accepted and rejected revisions survive reopening");
    [w insertText:@"" replacementRange:[w.string rangeOfString:@"three"]];
    NSMutableDictionary *deleted=thread(panel);
    [w insertText:@"Before " replacementRange:NSMakeRange(0,0)];
    [panel replacePassage:deleted with:deleted[@"was"]];
    check([w.string hasSuffix:@"three"] && [w.string hasPrefix:@"Before "],@"Deleted passage anchors follow earlier edits");
    [panel reviewOption:track]; [c setDiscussionVisible:NO];
    BLWritingView *import=BLReadMarkdown(@"# Harbor\n\n- A *dawn* [map](https://example.org)\n1. **Moon**");
    NSString *encoded=[import encodedDocument:NULL];
    check(encoded && [w loadBody:import.string archive:encoded],@"Markdown becomes a rich document");
    NSMutableDictionary *images=[NSMutableDictionary dictionary];
    NSString *round=BLMarkdownBody(w.textStorage,@"test-assets",images);
    check([round containsString:@"# Harbor"] && [round containsString:@"- A *dawn*"] && [round containsString:@"[map](<https://example.org>)"] && [round containsString:@"**Moon**"],round);
    NSImage *picture=[NSImage imageWithSize:NSMakeSize(5,5) flipped:NO drawingHandler:^BOOL(NSRect rect){ [NSColor.blueColor setFill]; NSRectFill(rect); return YES; }];
    NSTextAttachment *att=[NSTextAttachment new]; att.image=picture;
    [w.textStorage appendAttributedString:[NSAttributedString attributedStringWithAttachment:att]];
    round=BLMarkdownBody(w.textStorage,@"test-assets",images);
    check([round containsString:@"![Image](<test-assets/image-"] && images.count==1,@"Relative image assets");
    check([round isEqual:BLMarkdownBody(w.textStorage,@"test-assets",images)] && images.count==1,@"Stable image name");
    BLTeXEditor *diagnostics=[[BLTeXEditor alloc] initWithFrame:NSMakeRect(0,0,900,530)];
    [diagnostics loadProject:@"" body:@"first line\nsecond line\nthird line\n"];
    [diagnostics setValue:@[@{@"file":@"main.tex",@"line":@2,@"message":@"Missing delimiter"}] forKey:@"issues"];
    [diagnostics setValue:@[@{@"path":@"main.tex",@"line":@3,@"kind":@"Warning",@"detail":@"Undefined reference"}] forKey:@"buildWarnings"];
    NSArray *buildRows=diagnostics.reviewDiagnostics;
    check(buildRows.count==2 && [buildRows[0][@"heading"] containsString:@"line 2"] && [buildRows[1][@"text"] isEqual:@"Undefined reference"],@"Build markers expose line and message");
    [diagnostics openReviewDiagnostic:buildRows.firstObject];
    check(diagnostics.source.selectedRange.location==11,@"Error marker selects its source line");
    [diagnostics openReviewDiagnostic:buildRows.lastObject];
    check(diagnostics.source.selectedRange.location==23,@"Warning marker selects its source line");
    [diagnostics stop];
    [c.saveTimer invalidate]; puts("Workspace state, accessible review outline, focus, regex, proposals, review drafts, edit tracking and Markdown round trips passed.");
}
