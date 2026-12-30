// Integration against the actual workspace, using the test's in-memory library.
@interface BLTeXEditor (ReviewFileTests)
- (BOOL)updatePath:(NSString *)old to:(NSString *)path duplicate:(BOOL)duplicate;
- (void)removeProjectFile:(NSString *)path;
@end
@interface BLDiscussionPanel (ReviewTests)
- (void)begin:(NSMutableDictionary *)t editing:(NSMutableDictionary *)m;
- (void)resolve:(NSMutableDictionary *)t;
- (void)decideSuggestion:(NSMutableDictionary *)thread accept:(BOOL)accept;
- (void)option:(NSMenuItem *)item;
- (void)showThread:(NSMutableDictionary *)t jump:(BOOL)jump;
- (void)filterChosen:(NSMenuItem *)item;
@end

static NSMutableDictionary *thread(BLDiscussionPanel *panel) {
    return [[panel valueForKey:@"threads"] firstObject];
}
static void postReview(BLDiscussionPanel *panel,NSString *text) {
    NSTextView *input=[panel valueForKey:@"input"];
    check(panel.window.firstResponder==input,@"Comment field has focus");
    check(input.undoManager!=panel.source.undoManager && !input.undoManager.canUndo,@"Independent, clean comment undo history");
    [input insertText:text replacementRange:NSMakeRange(0,input.string.length)];
    check([[panel valueForKey:@"post"] isEnabled],@"Nonempty comment is ready to post");
    NSEvent *event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand
        timestamp:1 windowNumber:0 context:nil characters:@"\r" charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:36];
    [NSApp sendEvent:event];
    check(![panel valueForKey:@"draft"],@"Command Return posts the comment");
    // Close the Command-Return event's undo group before the next user action.
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
}
static void reviewPreview(BLController *c, NSString *file) {
    NSString *dir=NSProcessInfo.processInfo.environment[@"BREATHLESS_PREVIEWS"];
    if (!dir.length) return;
    NSView *view=c.window.contentView.superview;
    [view layoutSubtreeIfNeeded];
    [CATransaction flush];
    NSBitmapImageRep *bitmap=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
    [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[dir stringByAppendingPathComponent:file] atomically:YES];
}
static NSButton *reviewButton(NSView *parent,NSString *title) {
    if ([parent isKindOfClass:NSButton.class] && [[(NSButton *)parent title] isEqual:title]) return (NSButton *)parent;
    for (NSView *child in parent.subviews) {
        NSButton *match=reviewButton(child,title);
        if (match) return match;
    }
    return nil;
}
static void checkSuggestions(BLController *c) {
    BLDiscussionPanel *panel=c.discussionPanel;
    [c showEditor:506 date:@"2026-01-01" title:@"Proof" body:@"The winter ferry left at dawn." archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    BLWritingView *w=c.writing;
    [c.window makeFirstResponder:w];
    [w.textStorage addAttribute:NSUnderlineStyleAttributeName value:@(NSUnderlineStyleSingle) range:NSMakeRange(4,3)];
    NSMenuItem *mode=[c.standardEditMenu itemWithTitle:@"Suggesting"];
    check(mode && [NSApp sendAction:mode.action to:mode.target from:mode],@"Enable suggestions from Edit");
    check(panel.suggesting && !panel.hidden,@"Suggesting opens Comments");
    w.selectedRange=NSMakeRange(4,6);
    [w insertText:@"early" replacementRange:w.selectedRange];
    [panel refresh]; [c.window.contentView layoutSubtreeIfNeeded];
    check([thread(panel)[@"was"] isEqual:@"winter"] && [thread(panel)[@"quote"] isEqual:@"early"] && panel.openCount==1,
          @"Suggest a replacement without swallowing adjacent text");
    check([w.layoutManager temporaryAttribute:NSUnderlineColorAttributeName atCharacterIndex:4 effectiveRange:NULL] &&
          ![w.textStorage attribute:NSUnderlineColorAttributeName atIndex:4 effectiveRange:NULL],@"Inline review marks stay out of the printed text");
    NSString *proposed=w.string.copy;
    [w.undoManager undo];
    check(!panel.openCount && [w.string containsString:@"winter"],@"Undo proposed text and its thread together");
    [w.undoManager redo];
    check(panel.openCount==1 && [w.string isEqual:proposed],@"Redo restores the proposal");
    [reviewButton(panel,@"Accept") performClick:nil];
    check(!panel.openCount && [w.string isEqual:proposed],@"Accept keeps the proposal");
    [w.undoManager undo]; check(panel.openCount==1 && [w.string isEqual:proposed],@"Undo acceptance");
    [w.undoManager redo]; check(!panel.openCount,@"Redo acceptance");
    [w.undoManager undo];
    [reviewButton(panel,@"Reject") performClick:nil];
    check(!panel.openCount && [w.string containsString:@"winter"],@"Reject restores the original");
    check([[w.textStorage attribute:NSUnderlineStyleAttributeName atIndex:4 effectiveRange:NULL] integerValue]==NSUnderlineStyleSingle &&
          ![[w.textStorage attribute:NSUnderlineStyleAttributeName atIndex:8 effectiveRange:NULL] integerValue],
          @"Rejecting a suggestion restores mixed formatting");
    [w.undoManager undo];
    check(panel.openCount==1 && [w.string isEqual:proposed] && [thread(panel)[@"quote"] isEqual:@"early"],@"Undo rejection restores both text and discussion");
    [w.undoManager redo];
    check(!panel.openCount && [w.string containsString:@"winter"],@"Redo rejection");
    [w.undoManager undo];
    w.selectedRange=[w.string rangeOfString:@"at dawn"];
    [w insertText:@"" replacementRange:w.selectedRange];
    [panel refresh]; [c.window.contentView layoutSubtreeIfNeeded];
    check(panel.openCount==2 && [thread(panel)[@"was"] isEqual:@"at dawn"] && ![thread(panel)[@"length"] integerValue],
          @"Zero-length deletion retains its original text");
    reviewPreview(c,@"breathless-suggestions.png");
    NSString *archive=[w encodedDocument:NULL];
    [c showEditor:507 date:@"2026-01-01" title:@"New" body:@"" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    check(!panel.openCount && !panel.suggesting,@"Review state stays with the document");
    [c showEditor:506 date:@"2026-01-01" title:@"Proof" body:@"" archive:archive tags:@"" favorite:NO trashed:NO kind:BLDocument];
    check(panel.suggesting && panel.openCount==2 && [thread(panel)[@"was"] isEqual:@"at dawn"],@"Suggestions survive reopening a document");
    [panel decideSuggestion:thread(panel) accept:NO];
    check([w.string isEqual:proposed] && panel.openCount==1,@"Reject a deletion after reopening the document");
    w.selectedRange=NSMakeRange(w.string.length,0);
    [w insertText:@"OK" replacementRange:w.selectedRange];
    [w insertText:@"" replacementRange:NSMakeRange(w.string.length-1,1)];
    check(panel.openCount==2 && [thread(panel)[@"quote"] isEqual:@"O"],@"Backspace revises a pending insertion in place");
    [w insertText:@"" replacementRange:NSMakeRange(w.string.length-1,1)];
    check(panel.openCount==1 && [w.string isEqual:proposed],@"Erasing the entire pending insertion clears its card");
    [panel toggleSuggesting:nil];
    check(!panel.suggesting && panel.openCount==1,@"Return to editing while leaving suggestions open");
}
static void checkDiscussion(BLController *c) {
    BLDiscussionPanel *panel=c.discussionPanel;
    [c.window setContentSize:NSMakeSize(1360,795)];
    [c.window.contentView layoutSubtreeIfNeeded];
    NSString *sample=@"The tide had just turned\n\nFrom the edge of the pier, I could see the ferry rounding the point. It was earlier than usual. The lights in the windows on the far shore were still on.\n\nI waited for the first bell. A soft wind moved from the water toward the town.";
    [c showEditor:51 date:@"2026-01-01" title:@"Notes from the bay" body:sample archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c setWritingScreen:YES]; [c setZoom:1.0];
    BLWritingView *w=c.writing;
    w.selectedRange=NSMakeRange(0,1); [w applyStyle:1];
    w.selectedRange=NSMakeRange(0,0);
    [w editPageElement:NO page:1];
    [w.pageElementEditor insertText:@"Field journal     /     Coast" replacementRange:NSMakeRange(0,0)];
    reviewPreview(c,@"breathless-header.png");
    [w endPageElementEditing];
    NSRange r=[w.string rangeOfString:@"ferry rounding the point"];
    w.selectedRange=r;
    key(@"m",NSEventModifierFlagOption|NSEventModifierFlagCommand);
    check(!panel.hidden && !NSIntersectsRect(c.writingScroll.frame,panel.frame),@"Comments get a dedicated column");
    postReview(panel,@"Did the ferry always take this route? Check the old map.");
    check([thread(panel)[@"quote"] isEqual:@"ferry rounding the point"] && panel.openCount==1,@"Create quote anchor");
    check([w.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:r.location effectiveRange:NULL]!=nil,@"Temporary highlight");
    [panel begin:thread(panel) editing:nil]; postReview(panel,@"Yes. The winter crossing went past the lighthouse.");
    check([thread(panel)[@"messages"] count]==2,@"Thread has a reply");
    key(@"z",NSEventModifierFlagCommand);
    check([thread(panel)[@"messages"] count]==1,@"Command-Z removes only the posted reply");
    key(@"z",NSEventModifierFlagCommand|NSEventModifierFlagShift);
    check([thread(panel)[@"messages"] count]==2,@"Shift-Command-Z restores the reply");
    w.selectedRange=[w.string rangeOfString:@"first bell"]; [c.formatBar run:@"comment"];
    postReview(panel,@"Mention the sound in the opening paragraph.");
    check(panel.openCount==2,@"Second independent comment");
    w.selectedRange=NSMakeRange(w.string.length,0);
    [panel showThread:thread(panel) jump:NO]; [c.window.contentView layoutSubtreeIfNeeded];
    reviewPreview(c,@"breathless-comments.png");
    NSMenuItem *option=[NSMenuItem new]; option.identifier=@"task";
    option.representedObject=@[thread(panel),[thread(panel)[@"messages"] firstObject]];
    [panel option:option]; check([thread(panel)[@"task"] boolValue],@"Mark a task");
    [panel resolve:thread(panel)]; check(panel.openCount==1,@"Resolve thread without losing it");
    [w.undoManager undo]; check(panel.openCount==2 && [thread(panel)[@"task"] boolValue],@"Undo resolves only the last comment action");
    [w.undoManager redo]; check(panel.openCount==1 && [thread(panel)[@"resolved"] boolValue],@"Redo resolves the comment again");
    [panel resolve:thread(panel)]; check(panel.openCount==2,@"Reopen thread");
    option.identifier=@"react"; option.title=@"💡"; [panel option:option];
    check([thread(panel)[@"messages"][0][@"reaction"] isEqual:@"💡"],@"Save a reaction");
    option.identifier=@"edit"; [panel option:option]; postReview(panel,@"Mention the bell at the beginning.");
    check([thread(panel)[@"messages"][0][@"edited"] boolValue],@"Edit a comment in place");
    NSSearchField *search=[panel valueForKey:@"search"];
    search.stringValue=@"lighthouse"; [panel refresh];
    check([[panel valueForKey:@"visibleThreads"] count]==1,@"Search inside a reply");
    search.stringValue=@""; [panel refresh];
    [c setDiscussionVisible:NO]; [panel openAt:r.location+2];
    check(!panel.hidden && [[[panel valueForKey:@"selected"] valueForKey:@"quote"] isEqual:@"ferry rounding the point"],@"Highlight opens its thread");
    NSRange initial=[w.string rangeOfString:@"first bell"];
    [w insertText:@"Dawn. " replacementRange:NSMakeRange(0,0)];
    check([thread(panel)[@"start"] unsignedIntegerValue]==initial.location+6,@"Anchor moves with inserted text");
    [w insertText:@"" replacementRange:[w.string rangeOfString:@"first bell"]];
    check([thread(panel)[@"lost"] boolValue],@"Deleted anchor keeps discussion");
    [w insertText:@"first bell" replacementRange:NSMakeRange(initial.location+6,0)];
    check(![thread(panel)[@"lost"] boolValue],@"Restored text reconnects orphan");
    NSFileWrapper *export=[w exportDocumentWithTitle:@"Notes" date:@"" error:NULL];
    check(export && !export.fileWrappers[@"breathless-discussions.json"],@"Keep local review out of RTFD exports");
    NSString *archive=[w encodedDocument:NULL];
    [c showEditor:52 date:@"2026-01-01" title:@"Other" body:@"" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    check(!panel.openCount && panel.hidden,@"Blank document isolation");
    [c showEditor:51 date:@"2026-01-01" title:@"Notes" body:@"" archive:archive tags:@"" favorite:NO trashed:NO kind:BLDocument];
    check(panel.openCount==2 && [thread(panel)[@"task"] boolValue],@"Document threads survive reload");
    [c.discussionButton performClick:nil];
    check(!panel.hidden,@"Comments button reopens panel");
    for (NSNumber *width in @[@360,@690,@1360]) {
        [c.window setContentSize:NSMakeSize(width.doubleValue,650)];
        [c.window.contentView layoutSubtreeIfNeeded];
        check(NSContainsRect(c.editor.bounds,panel.frame),@"Responsive panel fits window");
    }
    [w editPageElement:NO page:1];
    w.pageElementEditor.selectedRange=[w.pageElementEditor.string rangeOfString:@"Coast"];
    [c.formatBar run:@"comment"]; postReview(panel,@"Check this running title.");
    check([thread(panel)[@"quote"] isEqual:@"Coast"] && [thread(panel)[@"scope"] hasPrefix:@"header:"],@"Running header has a separate scope");
    [w endPageElementEditing];
    [panel showThread:thread(panel) jump:YES];
    check(w.pageElementEditor && panel.source==w.pageElementEditor,@"Jump back to the header");
    [w endPageElementEditing];
    check(panel.source==w,@"Rebind body after leaving a header");
    [c showEditor:502 date:@"2026-01-01" title:@"Blank" body:@"" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [c newDiscussion:nil]; postReview(panel,@"Remember to check the schedule.");
    NSString *blank=[w encodedDocument:NULL];
    [c showEditor:503 date:@"2026-01-01" title:@"Blank" body:@"" archive:blank tags:@"" favorite:NO trashed:NO kind:BLDocument];
    check(panel.openCount==1 && !w.string.length,@"Empty drafts keep comments without inserting text");
    [c showEditor:504 date:@"2026-01-01" title:@"Legacy" body:@"Old note" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [w.textStorage addAttribute:NSToolTipAttributeName value:@"Original comment" range:NSMakeRange(4,4)];
    [panel observeSource:w]; [panel observeSource:w];
    check(panel.openCount==1 && [thread(panel)[@"quote"] isEqual:@"note"] && [panel.encoded containsString:@"Original comment"],@"Read an old annotation once");
    [c showEditor:505 date:@"2026-01-01" title:@"Repeated" body:@"red bay red bay red" archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    w.selectedRange=NSMakeRange(12,3);
    [c newDiscussion:nil]; postReview(panel,@"Only the second bay.");
    [c findInDocument:nil]; c.findField.stringValue=@"red"; c.replaceField.stringValue=@"orange";
    [c refreshDocumentSearch]; [c replaceFound:c.replaceAll]; [c closeFind:nil];
    check([w.string isEqual:@"orange bay orange bay orange"] && [thread(panel)[@"start"] integerValue]==18 &&
          [thread(panel)[@"quote"] isEqual:@"bay"],@"Replace All keeps the second repeated passage");
    [w.entryUndoManager undo];
    check([w.string isEqual:@"red bay red bay red"] && [thread(panel)[@"start"] integerValue]==12 &&
          [thread(panel)[@"quote"] isEqual:@"bay"],@"Undo keeps a repeated passage linked");
    [w.entryUndoManager redo];
    check([w.string isEqual:@"orange bay orange bay orange"] && [thread(panel)[@"start"] integerValue]==18 &&
          [thread(panel)[@"quote"] isEqual:@"bay"],@"Redo keeps a repeated passage linked");
    checkSuggestions(c);
    BLBinder *book=BLBinder.starter;
    BLPart *p=[book section:book.options[@"active"]];
    p.data[@"body"]=@"The tide was rising.";
    BLPart *q=[BLPart named:@"Interlude" folder:NO]; q.data[@"body"]=@"A second day.";
    [p.parent append:q];
    [c showEditor:53 date:@"2026-01-01" title:@"Manuscript" body:@"" archive:book.encoded tags:@"" favorite:NO trashed:NO kind:BLManuscript];
    c.book.activeWriting.selectedRange=NSMakeRange(4,4);
    [c newDiscussion:nil]; postReview(panel,@"Verify this scene against the chart.");
    check([thread(panel)[@"scope"] isEqual:p.uid],@"Manuscript anchors use stable IDs");
    [panel toggleSuggesting:nil]; [panel.source insertText:@"sea" replacementRange:NSMakeRange(4,4)];
    check([thread(panel)[@"scope"] isEqual:p.uid] && [thread(panel)[@"was"] isEqual:@"tide"],@"Propose text in a manuscript scene");
    [panel decideSuggestion:thread(panel) accept:NO];
    check([panel.source.string containsString:@"tide"] && panel.openCount==1,@"Reject a manuscript suggestion");
    [panel.source.undoManager undo]; check([panel.source.string containsString:@"sea"] && panel.openCount==2,@"Undo manuscript rejection");
    [panel.source.undoManager redo]; check([panel.source.string containsString:@"tide"] && panel.openCount==1,@"Redo manuscript rejection");
    [panel toggleSuggesting:nil];
    [c.book openDiscussionSection:q.uid];
    check([thread(panel)[@"quote"] isEqual:@"tide"] && ![thread(panel)[@"lost"] boolValue],@"Switching scenes preserves quote");
    [panel showThread:thread(panel) jump:YES];
    check([c.book.discussionSection isEqual:p.uid],@"Comment navigates to its scene");
    check([BLBinder decode:c.book.serializedProject].options[@"discussion"]!=nil,@"Discussion in manuscript archive");
    [c showEditor:54 date:@"2026-01-01" title:@"Article" body:@"A short article." archive:@"" tags:@"" favorite:NO trashed:NO kind:BLLatex];
    c.tex.source.selectedRange=NSMakeRange(2,5);
    [c newDiscussion:nil]; postReview(panel,@"TeX review");
    check([thread(panel)[@"scope"] isEqual:@"main.tex"] && [c.tex.mainSource isEqual:@"A short article."],@"TeX discussion stays outside source");
    NSString *texArchive=c.tex.serializedProject;
    [c showEditor:55 date:@"2026-01-01" title:@"Article copy" body:@"" archive:texArchive tags:@"" favorite:NO trashed:NO kind:BLLatex];
    check([thread(panel)[@"quote"] isEqual:@"short"] && panel.openCount==1,@"Discussion survives TeX reload");
    [c.tex.source insertText:@"Preface. " replacementRange:NSMakeRange(0,0)];
    check([thread(panel)[@"start"] integerValue]==11,@"Source anchor tracks edits");
    [panel toggleSuggesting:nil];
    [c.tex.source insertText:@"long" replacementRange:[c.tex.source.string rangeOfString:@"short"]];
    check(panel.openCount==2 && [thread(panel)[@"was"] isEqual:@"short"] && [thread(panel)[@"scope"] isEqual:@"main.tex"],
          @"TeX suggestion is anchored to its project file");
    [panel decideSuggestion:thread(panel) accept:NO];
    check([c.tex.mainSource containsString:@"short"] && panel.openCount==1,@"Reject a TeX suggestion");
    [c.tex.source.undoManager undo];
    check([c.tex.mainSource containsString:@"long"] && panel.openCount==2,@"Undo a TeX rejection");
    [c.tex.source.undoManager redo];
    check([c.tex.mainSource containsString:@"short"] && panel.openCount==1,@"Redo a TeX rejection");
    [panel toggleSuggesting:nil];
    check([c.tex updatePath:@"main.tex" to:@"appendix.tex" duplicate:YES],@"Duplicate source for project history");
    c.tex.source.selectedRange=[c.tex.source.string rangeOfString:@"short"];
    [c newDiscussion:nil]; postReview(panel,@"Check the appendix.");
    check([thread(panel)[@"scope"] isEqual:@"appendix.tex"],@"Review belongs to the duplicate");
    [c.tex removeProjectFile:@"appendix.tex"];
    check([thread(panel)[@"lost"] boolValue],@"Deleting a source leaves its discussion available");
    [c.tex.source.undoManager undo];
    check([thread(panel)[@"scope"] isEqual:@"appendix.tex"] && ![thread(panel)[@"lost"] boolValue] &&
          [c.tex.discussionJSON containsString:@"Check the appendix."],@"Undo file deletion relinks the saved discussion");
    [c.tex.source.undoManager redo];
    check([thread(panel)[@"lost"] boolValue],@"Redo deletion detaches only its own discussion");
    [c.tex.source.undoManager undo];
    check([c.tex openDiscussionPath:@"appendix.tex"] && [thread(panel)[@"quote"] isEqual:@"short"],@"Restored discussion navigates to its source");
    [c.tex stop]; [c.saveTimer invalidate];
    puts("Review threads, replies, anchoring, manuscript navigation, source isolation and persistence passed.");
}
