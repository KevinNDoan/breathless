@interface BLDiscussionPanel (ExchangeTests)
- (NSData *)reviewData:(NSString *)author;
- (NSArray *)reviewDelta:(NSData *)data;
- (void)applyReviewRows:(NSArray *)rows choices:(NSIndexSet *)choices;
- (NSString *)worksheet;
- (NSArray *)questionRows;
- (NSArray *)referenceRows:(NSString *)group;
- (void)setReference:(NSString *)name group:(NSString *)group;
- (NSMenu *)roundMenu;
- (void)combineDiscussion:(NSMutableDictionary *)other into:(NSMutableDictionary *)t;
- (void)locateImported:(NSMutableDictionary *)t;
- (BOOL)matches:(NSDictionary *)t;
- (void)reviewRoundCommand:(NSMenuItem *)i;
- (NSArray *)pdfReviewRows:(PDFDocument *)doc;
@end
static void checkExchange(BLController *c) {
    [c showEditor:901 date:@"2026-01-01" title:@"Review" body:@"Some text. Bridge ahead.\nAnother Bridge.\nPrivate paragraph" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES]; [c setDiscussionVisible:YES];
    BLDiscussionPanel *panel=c.discussionPanel; BLWritingView *w=c.writing;
    w.selectedRange=[w.string rangeOfString:@"Some text"]; [panel compose]; postReview(panel,@"Fact check?");
    NSMutableDictionary *original=thread(panel);
    original[@"category"]=@"Facts"; original[@"pass"]=@"Dates"; original[@"question"]=@YES;
    [panel setReference:@"Original" group:@"baseline"]; [panel setReference:@"Check" group:@"signoffs"];
    check([panel.questionRows[0][1] containsString:@"Bridge ahead"] && [panel.worksheet containsString:@"¶00002"],@"Reader context and numbered worksheet");
    NSMenu *pass=[panel.roundMenu itemWithTitle:@"Dates"].submenu;
    check(pass.numberOfItems==7 && [panel.roundMenu itemWithTitle:@"Categories"],@"Pass colors and categories");
    [panel reviewRoundCommand:[pass itemAtIndex:0]]; check(![panel matches:original],@"Hide a review pass");
    [panel reviewRoundCommand:[pass itemAtIndex:0]]; check([panel matches:original],@"Reveal a review pass");
    NSString *local=panel.encoded; NSData *data=[panel reviewData:@"RG"];
    check(![[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] containsString:@"Private paragraph"] && ![panel reviewDelta:data].count,@"Exchange omits private paragraphs, baseline and duplicates");
    [panel loadJSON:nil]; [panel observeSource:w];
    NSArray *rows=[panel reviewDelta:data]; check(rows.count==1,@"Preview exchange");
    [panel applyReviewRows:rows choices:[NSIndexSet indexSetWithIndex:0]];
    check([thread(panel)[@"messages"][0][@"initials"] isEqual:@"RG"] && ![panel reviewDelta:data].count,@"Idempotent exchange with initials");
    [thread(panel)[@"messages"] addObject:[@{@"text":@"Found it",@"date":@7} mutableCopy]];
    thread(panel)[@"resolved"]=@YES; thread(panel)[@"decision"]=@"Already covered";
    NSData *replies=[panel reviewData:@"RD"];
    [panel loadJSON:local]; [panel observeSource:w];
    check([[panel referenceRows:@"signoffs"][0][0] containsString:@"Signed off"],@"Approval persisted");
    rows=[panel reviewDelta:replies]; check(rows.count==2,@"Preview new reply and decision");
    [panel applyReviewRows:rows choices:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0,2)]];
    check([thread(panel)[@"messages"] count]==2 && [thread(panel)[@"resolved"] boolValue] && ![panel reviewDelta:replies].count,@"Merge decisions exactly once");
    NSMutableDictionary *ambiguous=[@{@"scope":@"PDF",@"quote":@"Bridge"} mutableCopy]; [panel locateImported:ambiguous];
    check([ambiguous[@"lost"] boolValue],@"Ambiguous highlights stay unlinked");
    ambiguous[@"quote"]=@"Another Bridge"; [panel locateImported:ambiguous];
    check(!ambiguous[@"lost"] && [ambiguous[@"scope"] isEqual:@"body"],@"Unique highlight mapped");
    NSDictionary *(^originalSources)(void)=panel.reviewSources;
    panel.reviewSources=^NSDictionary *{return @{@"scene2":@"An office    near the waterfront."};};
    NSMutableDictionary *wrapped=[@{@"scope":@"PDF",@"quote":@"ofﬁce near\nthe water- front"} mutableCopy];
    [panel locateImported:wrapped];
    check([wrapped[@"scope"] isEqual:@"scene2"] && [wrapped[@"quote"] isEqual:@"office    near the waterfront"],@"Link multi-line PDF highlights with ligatures and hyphenation to other scenes");
    panel.reviewSources=originalSources;
    PDFDocument *doc=[[PDFDocument alloc] initWithData:w.sectionPDF];
    PDFSelection *hit=[doc findString:@"Another Bridge" withOptions:0].firstObject; PDFPage *p=hit.pages.firstObject;
    check(p!=nil,@"Proof has searchable text");
    PDFAnnotation *mark=[[PDFAnnotation alloc] initWithBounds:[hit boundsForPage:p] forType:PDFAnnotationSubtypeHighlight withProperties:nil];
    mark.contents=@"Double check"; [p addAnnotation:mark];
    NSArray *highlights=[panel pdfReviewRows:doc]; check(highlights.count && !highlights[0][2][@"lost"],@"Returned PDF annotation maps to source");
    [panel applyReviewRows:highlights choices:[NSIndexSet indexSetWithIndex:0]];
    [panel combineDiscussion:highlights[0][2] into:thread(panel)];
    check([thread(panel)[@"messages"] count]==3 && [thread(panel)[@"links"] count]==1,@"Merge keeps quotations and replies");
    [w insertText:@" changed" replacementRange:NSMakeRange(w.string.length,0)];
    check([[panel referenceRows:@"signoffs"][0][0] containsString:@"Review again"] && [[panel referenceRows:@"baseline"][0][0] containsString:@"1 changed"],@"Edited section needs reapproval");
    check(![panel reviewDelta:[@"{}" dataUsingEncoding:NSUTF8StringEncoding]],@"Invalid exchange rejected");
    [c setDiscussionVisible:NO];
    puts("Review exchange, PDF highlights, sign-offs, passes and reader brief passed.");
}

static void checkSessions(BLController *c) {
    [c showEditor:902 date:@"2026-01-01" title:@"Session" body:@"Part one\nA quiet sentence. A second sentence." archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES]; BLWritingView *view=c.writing;
    check([c.workspaceMenu itemWithTitle:@"Writing session"].submenu && [c.accessMenu itemWithTitle:@"Pronunciations"].submenu,@"Session and accessibility command routing");
    [c startSession:600]; NSDate *target=c.sessionEnd;
    check(c.writingClock.valid && !c.onBreak,@"Writing timer starts");
    [c timerChoice:[c.sessionMenu itemWithTitle:@"Add five minutes"]];
    check([c.sessionEnd timeIntervalSinceDate:target]>299,@"Extend writing interval");
    [view insertText:@" Blue sky" replacementRange:NSMakeRange(view.string.length,0)];
    check(c.sessionAdded==2 && c.sessionRemoved==0,@"Count newly inserted words");
    [view insertText:@"" replacementRange:[view.string rangeOfString:@" sky"]];
    check(c.sessionAdded==2 && c.sessionRemoved==1,@"Count deleted words");
    view.selectedRange=NSMakeRange(0,0); view.selectedRange=NSMakeRange(15,0); view.selectedRange=NSMakeRange(0,0);
    check(c.revisited.count>0 && [c.sessionSummary containsString:@"2 words added"],@"Count revisited passages");
    [view insertText:@"Green" replacementRange:[view.string rangeOfString:@"Blue"]];
    check(c.sessionAdded==3 && c.sessionRemoved==2,@"A substitution counts one removal and one addition");
    [c timerChoice:[c.sessionMenu itemWithTitle:@"Hide progress for this session"]];
    check(c.counter.hidden && c.tex.hideProgress && c.book.hideProgress && view.editable,@"Suppress progress without disabling editing");
    [c resetSession]; check(!c.sessionPrevious && !c.writingClock && !c.hideProgress,@"Session reset drops draft memory");
    check([[c sentenceForLens:12] containsString:@"quiet"] && ![[c sentenceForLens:12] containsString:@"second"],@"Lens shows only the target sentence");
    check([readPronunciation(@"A+B and RTA, not RTAS",@{@"A+B":@"A plus B",@"RTA":@"R T A"}) isEqual:@"A plus B and R T A, not RTAS"],@"Local pronunciation boundaries and formula escaping");
    view.selectedRange=NSMakeRange(0,1); [view applyStyle:1];
    NSDictionary *marks=[c placesInProof:view.textStorage]; check([marks[@"h"] count]==1,@"Proof headings follow real style metadata");
    NSArray *inventory=c.accessibilityInventory; check(inventory.count>=6 && [inventory[0][0] length],@"Visible control names and order");
    NSView *container=[[NSView alloc] initWithFrame:NSMakeRect(0,0,240,50)];
    NSButton *first=[NSButton buttonWithTitle:@"One" target:nil action:nil], *second=[NSButton buttonWithTitle:@"Two" target:nil action:nil];
    first.frame=NSMakeRect(0,0,90,30); second.frame=NSMakeRect(100,0,90,30);
    [container addSubview:first]; [container addSubview:second];
    container.accessibilityChildrenInNavigationOrder=@[second,first];
    NSMutableArray *custom=[NSMutableArray array]; controlOrder(container,custom);
    check(custom.count==2 && custom[0][2]==second,@"Honor custom accessibility navigation order");
    NSMutableDictionary *prefs=c.libraryPreferences;
    c.libraryPreferences=[NSMutableDictionary dictionary];
    c.window.popoverDelay=1.5;
    check(BLPopoverDelay(c.window,.29)==1.5,@"Share dwell delay with glass menus and formatting examples");
    c.window.popoverDelay=0;
    c.libraryPreferences[@"steadyControls"]=@YES;
    [c focusWorkspace:nil];
    check(c.peekTools && !c.titleField.hidden && !c.menuButtons.firstObject.hidden,@"Keep controls visible without edge hover in Focus");
    [c focusWorkspace:nil];
    c.libraryPreferences[@"saveChime"]=@YES; c.libraryPreferences[@"chimeVolume"]=@0;
    [c feedback:@"saveChime"];
    check(c.feedbackSound && c.feedbackSound.volume==0,@"Mute saved feedback without changing the system volume");
    c.libraryPreferences=prefs;
    puts("Timed writing, session privacy, accessibility order, proof and speech checks passed.");
}

@interface BLWritingView (ParagraphSwapTests)
- (void)moveParagraphs:(BOOL)down;
@end
static void checkRevisionIntegration(BLController *c) {
    NSString *body=@"ABC one\nDEF two\nGHI three";
    [c showEditor:903 date:@"2026-01-01" title:@"Reordering" body:body archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES]; [c setDiscussionVisible:YES]; BLWritingView *w=c.writing;
    BLDiscussionPanel *p=c.discussionPanel;
    w.selectedRange=[body rangeOfString:@"one\nDEF"]; [p compose]; postReview(p,@"Crossing the boundary");
    w.selectedRange=NSMakeRange(3,0); [w moveParagraphs:YES];
    check([w.string hasPrefix:@"DEF two"] && ![thread(p)[@"lost"] boolValue] && [thread(p)[@"links"] count]==1 &&
          [thread(p)[@"quote"] isEqual:@"DEF"],@"Disjoint anchors follow a paragraph swap");
    [w.undoManager undo];
    check([w.string isEqual:body] && [thread(p)[@"quote"] isEqual:@"one\nDEF"] && ![thread(p)[@"links"] count],@"Undo rejoins the original range");
    [w.undoManager redo];
    check([thread(p)[@"links"] count]==1 && ![thread(p)[@"lost"] boolValue],@"Redo restores the split range");
    NSDictionary *primary=[c dragSnapshot:NO],*plain=[c dragSnapshot:YES];
    check([primary[@"name"] hasSuffix:@".rtfd"] && [plain[@"name"] hasSuffix:@".txt"],@"Both title drop representations exist");
    check([c.fileMenu itemWithTitle:@"Review before exporting"].submenu.numberOfItems==3 &&
          [c copyDragPreview:primary alternate:plain].TIFFRepresentation.length>0,@"Show copy contents and alternate format in Finder drag preview");
    NSFilePromiseProvider *promise=[[NSFilePromiseProvider alloc] initWithFileType:primary[@"type"] delegate:c];
    promise.userInfo=@{@"primary":primary,@"alternate":plain};
    NSString *name=[c filePromiseProvider:promise fileNameForType:primary[@"type"]];
    check([name isEqual:promise.userInfo[@"name"]] && [promise.userInfo[@"data"] length],@"File promise fixes type and name together");
    check([[c parseKey:@"Cmd+Option+'"] isEqual:@"⌥⌘'"] && [c.currentCommands.allKeys filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF CONTAINS %@",@"Writing session"]].count,@"Workspace shortcut registry and punctuation");
    [c setDiscussionVisible:NO];
    puts("Reorder, undo and redo, file promises and shortcut inventory passed.");
}
