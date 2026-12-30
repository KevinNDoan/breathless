@interface BLWritingView (RevisionTests)
- (NSArray *)sentenceSplitAt:(NSUInteger)at;
- (NSArray *)distinctWordsIn:(NSString *)second;
- (void)expandRevision:(BOOL)shrink;
- (void)transposeRevision;
- (void)wrapRevision:(NSString *)pair;
- (void)toggleLock:(NSRange)r;
- (BOOL)queueRevision:(NSRange)r value:(NSString *)v;
- (void)applyQueuedRevisions;
- (NSDictionary *)captureCut;
- (void)storeCut:(NSDictionary *)cut;
- (void)restoreCut:(NSUInteger)index;
- (void)revisionAction:(NSMenuItem *)item;
- (NSMenu *)revisionMenu;
- (NSArray *)auditRows:(NSInteger)kind;
- (NSMenu *)auditMenu;
@end
static void checkRevision(BLWritingView *view) {
    NSString *s=@"First. She called it “the station” at the time. Later on.\nA final line.";
    BLWritingView *detached=[[BLWritingView alloc] initWithFrame:view.frame];
    [detached loadBody:@"First, the next.\nFree." archive:@""];
    NSArray *split=[detached sentenceSplitAt:6];
    check([[detached.string stringByReplacingCharactersInRange:[split[0] rangeValue] withString:split[1]] isEqual:@"First. The next.\nFree."] &&
          ![detached sentenceSplitAt:0] && ![detached sentenceSplitAt:16],@"Split sentence preview and reject paragraph edges");
    [detached toggleLock:[detached.string paragraphRangeForRange:NSMakeRange(0,0)]];
    check(![detached shouldChangeTextInRange:NSMakeRange(2,1) replacementString:@"o"] &&
          [detached shouldChangeTextInRange:NSMakeRange(17,0) replacementString:@"Again. "],@"Paragraph locks block only protected edits");
    [detached setValue:@"Harbor harbor harbor wind" forKey:@"comparisonChapter"];
    NSArray *rank=[detached distinctWordsIn:@"Field shade light wind"];
    check(rank.count==4 && [rank[0][0] isEqual:@"harbor"] && [rank[0][1] hasPrefix:@"A"],@"Compare normalized chapter vocabulary and omit tied words");
    [view loadBody:s archive:@""];
    NSRange start=[s rangeOfString:@"station"]; view.selectedRange=start;
    [view expandRevision:NO]; check([[s substringWithRange:view.selectedRange] isEqual:@"“the station”"],@"Expand quotation");
    [view expandRevision:NO]; check([[s substringWithRange:view.selectedRange] hasPrefix:@"She called"],@"Expand sentence");
    [view expandRevision:YES]; [view expandRevision:YES]; check(NSEqualRanges(view.selectedRange,start),@"Restore exact boundaries");
    [view wrapRevision:@"[]"]; check([view.string containsString:@"[station]"],@"Wrap text");
    [view.undoManager undo];
    NSArray *history=[view valueForKey:@"steps"];
    check(history.count && [[history.firstObject[@"text"] string] isEqual:s] && [history.firstObject[@"title"] length],@"Named undo step retains the complete pre-edit draft");
    view.selectedRange=NSMakeRange(start.location,0); [view transposeRevision];
    check([view.string hasPrefix:@"A final"] && view.selectedRange.location==[view.string rangeOfString:@"station"].location,@"Transpose preserves caret");
    [view loadBody:@"abcdef\nABCDEF\n123456" archive:@""];
    view.selectedRange=NSMakeRange(1,17);
    [view revisionAction:[view.revisionMenu itemWithTitle:@"Select Columns"]];
    check(view.selectedRanges.count==3 && NSEqualRanges(view.selectedRanges[1].rangeValue,NSMakeRange(8,3)),@"Column ranges");
    [view loadBody:s archive:@""];
    check([view queueRevision:NSMakeRange(0,5) value:@"Start"] && [view queueRevision:start value:@"hill"] && ![view queueRevision:start value:@"again"],@"Queue separate changes");
    [view applyQueuedRevisions];
    check([view.string containsString:@"the hill"] && [view.string hasPrefix:@"Start"],@"Apply separate changes");
    [view.undoManager undo]; check([view.string isEqual:s],@"Undo staged replacements as one edit");
    view.selectedRange=start; [view storeCut:view.captureCut];
    [view toggleLock:[s paragraphRangeForRange:start]];
    NSString *archive=[view encodedDocument:nil];
    check(archive && [view loadBody:s archive:archive] && [view.textStorage attribute:@"BLParagraphLock" atIndex:0 effectiveRange:NULL],@"Paragraph lock restored");
    [view toggleLock:[view.string paragraphRangeForRange:start]]; view.selectedRange=NSMakeRange(s.length,0);
    [view restoreCut:0]; check([view.string hasSuffix:@"station"],@"Restore cut from document archive");
    [view loadBody:@"\"First\" and 'last'." archive:@""]; view.selectedRange=NSMakeRange(0,view.string.length);
    NSMenu *quotes=[view.revisionMenu itemWithTitle:@"Convert Quotes"].submenu;
    [view revisionAction:[quotes itemAtIndex:2]]; check([view.string hasPrefix:@"«\u202fFirst"],@"French quotation spacing");
    [view revisionAction:[quotes itemAtIndex:0]]; check([view.string isEqual:@"\"First\" and 'last'."],@"Restore straight quotes");
    [view loadBody:@"A broken line that has more than thirty-eight characters\ncontinues here.\n\n- Keep this.\n- And this." archive:@""];
    view.selectedRange=NSMakeRange(0,view.string.length); [view revisionAction:[view.revisionMenu itemWithTitle:@"Join Wrapped Prose"]];
    check([view.string containsString:@"characters continues"] && [view.string containsString:@"\n\n- Keep this.\n-"],@"Protect paragraph and list boundaries");
    [view loadBody:@"Early early. A notebook and note book. Color and colour. NASA says 1990-2000. This,went there.\nNational Aeronautics and Space Administration (NASA).\nHere is 15kg of food.\n“Continue\n“Now close.”\n“Open" archive:@""];
    for (NSInteger i=0;i<=10;i++) check([view auditRows:i].count>0,[NSString stringWithFormat:@"Language check %ld",i]);
    check([view auditRows:1].count==1 && [view auditRows:4].count==2,@"Dialogue continuation, unclosed quote and linked acronym definition");
    [view loadBody:@"Dana: color at the theater.\nPhil: colour at the theatre.\n2kg = 2000g" archive:@""];
    [view valueForKey:@"auditOptions"][@"speakers"]=@"Dana";
    check([view auditRows:3].count==2 && ![view auditRows:5].count,@"Skip speaker lines and calculations");
    NSString *mixed=@"Hello ! Bonjour\u202f! Salut! Hi! Wrong,next. Bon\u00a0jour\u00a0!";
    [view loadBody:mixed archive:@""];
    [view setValue:@"en_US" forKey:@"spellingLanguage"];
    NSRange french=[mixed rangeOfString:@"Bonjour\u202f! Salut"];
    view.selectedRange=french;
    choose([view.auditMenu itemWithTitle:@"Passage Language"].submenu,@"French");
    view.selectedRange=[mixed rangeOfString:@"Bon\u00a0jour\u00a0!"];
    choose([view.auditMenu itemWithTitle:@"Passage Language"].submenu,@"French");
    NSArray *spacing=[view auditRows:7];
    check(spacing.count==3 && [spacing[0][2] rangeValue].location==5 &&
        [spacing[1][2] rangeValue].location==NSMaxRange(french) && [spacing[1][0] hasPrefix:@"French"] &&
        [spacing[2][2] rangeValue].location==[mixed rangeOfString:@","].location,
        @"Detect leading and trailing punctuation errors in mixed English and French runs with Unicode spaces");
    archive=[view encodedDocument:NULL];
    check(archive.length && [view loadBody:mixed archive:archive] && [[view auditRows:7] isEqual:spacing],
        @"Preserve mixed passage overrides and document language in the archive");
    view.selectedRange=french;
    choose([view.auditMenu itemWithTitle:@"Passage Language"].submenu,@"Automatic");
    check(![view.textStorage attribute:@"BLPassageLanguage" atIndex:french.location effectiveRange:NULL] &&
        [[view auditRows:7][1][2] rangeValue].location==[mixed rangeOfString:@"\u202f"].location,
        @"Clear an override to use document English");
    [view loadBody:@"Hi! Salut\u202f! Allo! Bien\u00a0! Hello! 12:30." archive:@""];
    [view setValue:@"fr-FR" forKey:@"spellingLanguage"];
    view.selectedRange=[view.string rangeOfString:@"Hi!"];
    choose([view.auditMenu itemWithTitle:@"Passage Language"].submenu,@"English");
    [view.textStorage addAttribute:@"NSLanguage" value:@"en-GB" range:[view.string rangeOfString:@"Hello!"]];
    spacing=[view auditRows:7];
    check(spacing.count==1 && [spacing[0][2] rangeValue].location==[view.string rangeOfString:@"Allo!"].location+4,
        @"English selection and imported English metadata override French document punctuation");
    puts("Selection history, transpose, column selection, revision sets, lock and drawer round trips passed.");
}
