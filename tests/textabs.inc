static BOOL texTabKey(BLTeXEditor *editor,NSString *characters,unsigned short code,NSEventModifierFlags modifiers) {
    NSEvent *key=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers timestamp:0
        windowNumber:editor.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:code];
    return [editor handleShortcut:key];
}

static void checkFileTabs(BLTeXEditor *editor,NSWindow *window) {
    NSString *longFile=[@"One line\nTwo lines\n" stringByPaddingToLength:3300 withString:@"A line of LaTeX source\n" startingAtIndex:0];
    NSString *archive=packProject(@{@"main.tex":utf8(longFile),@"chapter/one.tex":utf8(longFile),@"refs.bib":utf8(@"@book{sample}\n")},@"main.tex",@"Automatic");
    [window setContentSize:NSMakeSize(1100,540)];
    [editor loadProject:archive body:@""];
    [editor focusSource];
    check([editor.openTabs isEqual:@[@"main.tex"]] && !editor.tabScroll.hidden,@"Main file gets a source tab");
    [editor.source insertText:@"Added " replacementRange:NSMakeRange(0,0)];
    [editor.source breakUndoCoalescing];
    NSRange mainSelection=NSMakeRange(1401,2);
    [editor.source setSelectedRange:mainSelection];
    [editor.source scrollRangeToVisible:mainSelection];
    NSPoint mainScroll=editor.sourceScroll.contentView.bounds.origin;
    check(mainScroll.y>0,@"Fixture scrolls the main source file");
    [editor openPath:@"chapter/one.tex"];
    [editor.source insertText:@"Child " replacementRange:NSMakeRange(4,0)];
    [editor.source breakUndoCoalescing];
    [editor.source setSelectedRange:NSMakeRange(16,3)];
    [editor openPath:@"refs.bib"];
    [editor focusSource];
    check([editor.openTabs isEqual:@[@"main.tex",@"chapter/one.tex",@"refs.bib"]] && editor.tabViews.count==3,
          @"Opening project files keeps each file in its own tab");

    [editor find:YES];
    [editor layoutSubtreeIfNeeded];
    check(NSMaxY(editor.tabScroll.frame)<NSMinY(editor.query.frame) && NSMaxY(editor.replacement.frame)<NSMinY(editor.sourceScroll.frame),
          @"Find and replace fits between the tab strip and the source");
    BLTeXTab *main=(BLTeXTab *)editor.tabViews[@"main.tex"];
    [main.nameButton performClick:nil];
    check([editor.active isEqual:@"main.tex"] && NSEqualRanges(editor.source.selectedRange,mainSelection) && nearOrigin(editor.sourceScroll,mainScroll),
          @"Clicking a tab restores the source selection and scroll position");
    check(texTabKey(editor,@"\t",48,NSEventModifierFlagControl) && [editor.active isEqual:@"chapter/one.tex"] &&
          NSEqualRanges(editor.source.selectedRange,NSMakeRange(16,3)),@"Control-Tab selects the next file and leaves its selection intact");
    check(editor.sourceUndo.canUndo,@"The chapter retains its own edit history");
    [editor.sourceUndo undo];
    check([editor.source.string isEqual:longFile] && [editor.mainSource hasPrefix:@"Added "],@"Undo in a chapter leaves the main file alone");
    [editor.sourceUndo redo];
    check([editor.source.string containsString:@"Child "],@"Redo returns the chapter edit");
    check(texTabKey(editor,@"\t",48,NSEventModifierFlagControl|NSEventModifierFlagShift) && [editor.active isEqual:@"main.tex"],
          @"Control-Shift-Tab selects the previous file");

    BLTeXTab *bibliography=(BLTeXTab *)editor.tabViews[@"refs.bib"];
    [bibliography.closeButton performClick:nil];
    check(![editor.openTabs containsObject:@"refs.bib"] && editor.files[@"refs.bib"] && [editor.active isEqual:@"main.tex"],
          @"Closing a background tab keeps the file and the active editor");
    [editor openPath:@"refs.bib"];
    check(texTabKey(editor,@"w",13,NSEventModifierFlagCommand|NSEventModifierFlagOption) &&
          [editor.active isEqual:@"chapter/one.tex"],@"Closing the active tab selects a neighboring source");
    check([editor updatePath:@"chapter/one.tex" to:@"chapter/first.tex" duplicate:NO] &&
          [editor.openTabs isEqual:@[@"main.tex",@"chapter/first.tex"]],@"Renaming a file updates its tab in place");
    [editor openPath:@"main.tex"];
    [editor removeProjectFile:@"chapter/first.tex"];
    check([editor.openTabs isEqual:@[@"main.tex"]] && !editor.files[@"chapter/first.tex"],@"Deleting a source removes its tab");
    [editor.sourceUndo undo];
    check([editor.openTabs isEqual:@[@"main.tex",@"chapter/first.tex"]] && editor.files[@"chapter/first.tex"],@"Undo restores the deleted source and its prior tab");

    [editor openPath:@"refs.bib"];
    [editor.source setSelectedRange:NSMakeRange(4,0)];
    NSMutableDictionary *state=editor.workspaceState.mutableCopy;
    state[@"tabs"]=@[@"chapter/first.tex",@"main.tex",@"missing.tex",@"refs.bib",@"main.tex",@9];
    NSString *edited=editor.serializedProject;
    [editor loadProject:edited body:@""];
    [editor restoreWorkspace:state];
    check([editor.openTabs isEqual:@[@"chapter/first.tex",@"main.tex",@"refs.bib"]] && [editor.active isEqual:@"refs.bib"] &&
          NSEqualRanges(editor.source.selectedRange,NSMakeRange(4,0)),@"Reopening restores tabs, their order and the active caret, ignoring stale paths");
    check([editor.workspaceState[@"tabs"] isEqual:editor.openTabs],@"The saved workspace contains the open tabs");
    for (NSNumber *width in @[@360,@720,@1100]) {
        [window setContentSize:NSMakeSize(width.doubleValue,445)];
        [editor layoutSubtreeIfNeeded];
        check(NSContainsRect(editor.bounds,editor.tabScroll.frame) && !NSIntersectsRect(editor.tabScroll.frame,editor.sourceScroll.frame) &&
              (editor.pdf.hidden || !NSIntersectsRect(editor.tabScroll.frame,editor.pdf.frame)),@"Tabs fit and scroll independently of the source and PDF panes");
    }
    [editor loadProject:@"" body:@"A different project"];
    check([editor.openTabs isEqual:@[@"main.tex"]] && editor.tabViews.count==1,@"Project tabs do not leak into another project");
    NSLog(@"LaTeX tabs, keyboard navigation, independent history, source scroll and workspace reopening passed.");
}
