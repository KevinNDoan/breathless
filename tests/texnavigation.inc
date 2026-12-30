static void waitSync(BOOL (^done)(void),NSString *message) {
    NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:5];
    while (!done() && deadline.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.016]];
    check(done(),message);
}
static NSEvent *doubleClick(NSView *v, NSPoint p) {
    return [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:[v convertPoint:p toView:nil] modifierFlags:0
        timestamp:1 windowNumber:v.window.windowNumber context:nil eventNumber:0 clickCount:2 pressure:1];
}
static void checkSync(BLTeXEditor *e,NSWindow *window) {
    [window setContentSize:NSMakeSize(1390,660)];
    e.requestedSideWidth=284; e.needsLayout=YES; settle(e);
    check(e.sideWidth==284 && [e.workspaceState[@"width"] integerValue]==284,@"Files width survives layout");
    [e resetSplit:nil]; settle(e); check(!e.requestedSideWidth,@"Reset pane width");
    [e adjustTools:[NSMenuItem new]];
    NSMenu *menu=[e.toolArrangement itemWithTitle:e.search.toolTip].submenu;
    check([menu itemWithTitle:@"Move to Start"]!=nil,@"Toolbar commands");
    [e adjustTools:[menu itemWithTitle:@"Move to Start"]];
    [e adjustTools:[menu itemWithTitle:@"Keep Visible Longer"]];
    check(e.sourceButtons.firstObject==e.search,@"Reorder individual LaTeX commands");
    [e placeSourceButtons:199 left:0 visible:YES];
    check(!e.search.hidden && e.undo.hidden && e.insert.hidden,@"LaTeX priority survives narrow layout");
    check(!e.sourceOverflow.hidden && e.sourceOverflow.image && e.sourceOverflowMenu.numberOfItems==4 &&
          [e.sourceOverflowMenu itemWithTitle:e.insert.toolTip].submenu.numberOfItems &&
          ![e.sourceOverflowMenu itemWithTitle:e.search.toolTip] && NSMaxX(e.search.frame)<NSMinX(e.sourceOverflow.frame),
          @"Narrow LaTeX toolbar exposes every displaced action exactly once");
    [e adjustTools:[NSMenuItem new]]; settle(e);
    check(e.sourceButtons.firstObject==e.undo,@"Restore LaTeX defaults");
    NSString *main=@"\\documentclass{article}\n\\begin{document}\n\\section{Harbor}\nRepeated sunlight here.\n\\newpage\n\\input{parts/coast}\n\\end{document}";
    NSString *coast=@"\\section{Horizon}\nRepeated sunlight here. The theatre and the harbour.\n";
    NSDictionary *files=@{@"paper.tex":utf8(main),@"parts/coast.tex":utf8(coast)};
    [e loadProject:packProject(files,@"paper.tex",@"Automatic") body:@""];
    [e openProject]; finishBuild(e); settle(e);
    check(e.map && e.pdf.document.pageCount==2,e.log.string);
    check(texPDFReport(e.renderedPDF,nil).count && !texPDFReport(e.renderedPDF,e.renderedPDF).count,@"Read font resources and compare pages");
    check([e recorderRows:0].count && [e recorderRows:1].count && [e recorderRows:2].count,@"Actual packages, dependencies, generated files");
    NSDictionary *kit=texKit(e.mappedInputs,e.successfulRecord,e.recordTree,e.root);
    check(kit[@"build.json"] && kit[@"README.txt"] && kit.count>e.files.count+2 && zipProject(kit).length,@"ZIP successful build with runtime inputs");
    // Reconstruct the project from the kit rather than reusing editor state.
    NSMutableDictionary *restored=[NSMutableDictionary dictionary];
    for (NSString *p in kit) if ([p hasPrefix:@"project/"]) restored[[p substringFromIndex:8]]=kit[p];
    NSDictionary *manifest=[NSJSONSerialization JSONObjectWithData:kit[@"build.json"] options:0 error:nil];
    check([manifest[@"versions"] count] && [manifest[@"version"] length] && [restored isEqual:files],@"Compiler versions and exact kit source bytes");
    BLTeXCompiler *other=[BLTeXCompiler new];
    __block BOOL finished=NO; __block NSData *rebuilt=nil;
    [other compileFiles:restored main:e.root engine:e.engine completion:^(NSData *pdf,NSString *log){ (void)log; rebuilt=pdf; finished=YES; }];
    NSDate *timeout=[NSDate dateWithTimeIntervalSinceNow:60];
    while (!finished && timeout.timeIntervalSinceNow>0) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    PDFDocument *copy=rebuilt ? [[PDFDocument alloc] initWithData:rebuilt] : nil;
    check([copy.string isEqual:e.pdf.document.string] && copy.pageCount==2,@"Recompiled kit source has the same page count and text");
    NSMenuItem *strip=[NSMenuItem new]; strip.tag=4;
    [e previewAction:strip]; settle(e);
    check(e.thumbs.list.frame.size.height==BLThumbStep*2,@"Thumbnails cover both pages");
    PDFPage *activePage=e.pdf.currentPage;
    NSRect boxRect=NSMakeRect(0,0,80,98);
    NSRect visibleBox=[e.thumbs.list viewport:activePage thumbnail:boxRect];
    check(!NSIsEmptyRect(visibleBox) && NSContainsRect(NSInsetRect(boxRect,-.1,-.1),visibleBox),@"Live viewport rectangle on thumbnail");
    [e previewAction:strip]; settle(e);
    setPreviewScale(e.pdf,1.65);
    [e openPath:@"parts/coast.tex"];
    [e.outline selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    [e rowAction:e.outline];
    PDFPage *second=[e.pdf.document pageAtIndex:1];
    waitSync(^BOOL{ return [e.pdf.currentSelection.pages containsObject:second] && [e.pdf.currentSelection.string containsString:@"Horizon"]; },@"Single outline click synchronizes section to page 2");
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-1.65)<.001,@"Forward SyncTeX preserves manual zoom");
    [e.pdf clearSelection];
    NSRange sun=[coast rangeOfString:@"sunlight"];
    NSRect glyph=[e.source.layoutManager boundingRectForGlyphRange:NSMakeRange(sun.location+2,1) inTextContainer:e.source.textContainer];
    NSPoint p=NSMakePoint(NSMidX(glyph)+e.source.textContainerOrigin.x,NSMidY(glyph)+e.source.textContainerOrigin.y);
    [e.source mouseDown:doubleClick(e.source,p)];
    waitSync(^BOOL{ return [e.pdf.currentSelection.pages containsObject:second] && [e.pdf.currentSelection.string containsString:@"sunlight"]; },@"Source double click picks the correct repeated passage");
    NSString *snapshot=NSProcessInfo.processInfo.environment[@"BREATHLESS_SYNC_SCREENSHOT"];
    if (snapshot.length) {
        [e previewAction:strip]; settle(e);
        NSBitmapImageRep *bitmap=[e bitmapImageRepForCachingDisplayInRect:e.bounds];
        [e cacheDisplayInRect:e.bounds toBitmapImageRep:bitmap];
        check([[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:snapshot atomically:YES],@"Save navigation preview");
        [e previewAction:strip]; settle(e);
    }
    [e openPath:@"paper.tex"];
    NSRect box=[[second selectionForRange:[second.string rangeOfString:@"sunlight"]] boundsForPage:second];
    NSPoint pdfPoint=[e.pdf convertPoint:NSMakePoint(NSMidX(box),NSMidY(box)) fromPage:second];
    [e.pdf mouseDown:doubleClick(e.pdf,pdfPoint)];
    waitSync(^BOOL{ return [e.active isEqual:@"parts/coast.tex"] && NSEqualRanges(e.source.selectedRange,sun); },@"PDF double click opens the included source at the word");
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-1.65)<.001,@"Reverse SyncTeX preserves manual zoom");
    NSRange last=[coast rangeOfString:@"the" options:NSBackwardsSearch];
    NSRange same=[second.string rangeOfString:@"the" options:NSBackwardsSearch];
    [e.pdf clearSelection];
    [e syncSource:last];
    waitSync(^BOOL{ return e.pdf.currentSelection && [e.pdf.currentSelection numberOfTextRangesOnPage:second] &&
        NSEqualRanges([e.pdf.currentSelection rangeAtIndex:0 onPage:second],same); },@"Multiple copies of a word on one line sync by occurrence");
    NSRect lastBox=[[second selectionForRange:same] boundsForPage:second];
    NSPoint lastPoint=[e.pdf convertPoint:NSMakePoint(NSMidX(lastBox),NSMidY(lastBox)) fromPage:second];
    [e.pdf mouseDown:doubleClick(e.pdf,lastPoint)];
    waitSync(^BOOL{ return NSEqualRanges(e.source.selectedRange,last); },@"Repeated word reverse sync");
    [e.source insertText:@"% added\n" replacementRange:NSMakeRange(0,0)];
    [e openPath:@"paper.tex"];
    [e.pdf mouseDown:doubleClick(e.pdf,pdfPoint)];
    waitSync(^BOOL{ return [e.active isEqual:@"parts/coast.tex"] && NSEqualRanges(e.source.selectedRange,[e.source.string rangeOfString:@"sunlight"]); },@"Reverse jump follows an unambiguous shifted source line");
    [e syncSource:[e.source.string rangeOfString:@"Horizon"]];
    check(e.busy,@"Forward jump from a stale preview starts a fresh build");
    finishBuild(e);
    waitSync(^BOOL{ return [e.pdf.currentSelection.string containsString:@"Horizon"]; },@"Delayed jump after rebuild");
    check(!e.pdf.autoScales && fabs(e.pdf.scaleFactor-1.65)<.001,@"A rebuilt SyncTeX map keeps the selected zoom");
    NSLog(@"Real SyncTeX outline, repeated text, reverse included-file and stale preview checks passed.");
}
static void checkSourceTools(BLTeXEditor *e) {
    NSString *body=@"\\begin{document}\n\\section{First}\n\\begin{quote}\nLove\nand\nlight\n\\end{quote}\n\\label{bay}\n\\input{part}\n\\input{missing}\n\\end{document}";
    NSDictionary *files=@{@"main.tex":utf8(body),@"part.tex":utf8(@"\\ref{bay}\n% \\ref{bay}\n\\input{main}"),@"outside.tex":utf8(@"A")};
    [e loadProject:packProject(files,@"main.tex",@"Automatic") body:@""];
    [e stop]; [e refreshSource];
    check(e.regions.count==3,@"Three fold regions");
    [e foldLevel:2]; [e.source.layoutManager ensureLayoutForTextContainer:e.source.textContainer];
    check([e.hiddenCharacters containsIndex:[body rangeOfString:@"Love"].location] && [e.source.string isEqual:body],@"Layout-only environment folding");
    [e expandEverything]; check(!e.hiddenCharacters.count,@"Expand all");
    check([e.projectStructure.description containsString:@"Circular"] && [e.projectStructure.description containsString:@"Missing"]
        && [e.projectStructure.description containsString:@"Outside"],@"Static include diagnostics");
    check([[e keyChanges:@"bay" newKey:@"coast"] count]==2,@"Only actionable references, never commented references");
    NSMenuItem *stage=[NSMenuItem new]; stage.tag=4; [e indentProject:stage];
    NSString *stored=e.serializedProject;
    [e loadProject:stored body:@""]; [e stop];
    check([e.indentString isEqual:@"    "],@"Project indentation survives reopen");
    [e captureBuild:@"This is pdfTeX\nOverfull \\hbox at lines 4--5\nOverfull \\hbox at lines 4--5\nLaTeX Warning: Label on input line 8" pdf:nil start:NSProcessInfo.processInfo.systemUptime partial:nil];
    check(e.buildWarnings.count==2 && [e.buildWarnings[0][@"count"] integerValue]==2,@"Collapsed repeat warnings");
    stage.title=@"Figure"; [e insertTemplate:stage];
    check([[e.source.string substringWithRange:e.source.selectedRange] isEqual:@"‹file›"] && [e expandMarker:NO] &&
        [[e.source.string substringWithRange:e.source.selectedRange] isEqual:@"‹caption›"],@"Snippet tab stops");
    NSString *authors=@"Doe, Zoë and {Institute of Arts and Letters} and van Rossum, Guido";
    NSArray *names=BLBibNames(authors);
    check(names.count==3 && [names[1] isEqual:@"{Institute of Arts and Letters}"],@"Corporate author is a single row");
    check(BLBibNames(@"Doe, Jane AnD\nNewton, Isaac").count==2 && !BLBibNames(@"{Missing end"),@"Multiline names and unbalanced braces");
    NSString *record=BLBibArticle(@"Cloud23",@"A {NASA} Story",authors);
    NSRange field=BLBibField(record,[record rangeOfString:@"Institute"].location);
    check(field.location!=NSNotFound && [[record substringWithRange:field] isEqual:authors] && [record containsString:@"title = {{A {NASA} Story}}"],@"Protected title and a precise author range");
    NSString *quoted=@"@book{year, Author = \"{Group and Sons} and John\", year = 1976}";
    NSRange qr=BLBibField(quoted,[quoted rangeOfString:@"John"].location);
    check(qr.location!=NSNotFound && BLBibNames([quoted substringWithRange:qr]).count==2 &&
        BLBibField(@"author = {Name} # suffix,",3).location==NSNotFound,@"Quoted author list and unsupported concatenation");
    [e loadProject:packProject(@{@"paper.tex":utf8(body),@"refs.bib":utf8(record)},@"paper.tex",@"Automatic") body:@""];
    [e stop]; [e openPath:@"refs.bib"];
    check([e bibKeyUsed:@"cloud23"] && ![e bibKeyUsed:@"Cloud2"],@"Project duplicate key check uses complete keys");
    NSScrollView *list=[[NSScrollView alloc]initWithFrame:NSMakeRect(0,0,420,160)];
    NSView *rows=[NSView new]; list.documentView=rows;
    for (NSString *value in names) [e appendAuthor:value toRows:rows];
    BLArrangeAuthors(rows);
    check([[BLCollectAuthors(rows,NO) componentsJoinedByString:@" and "] isEqual:authors],@"Round trip through separate editable author fields");
    [e removeAuthorRow:(id)rows.subviews.lastObject.subviews.lastObject];
    NSTextField *last=[e appendAuthor:@"Rivera, Bea" toRows:rows];
    BLArrangeAuthors(rows);
    NSString *changed=[BLCollectAuthors(rows,NO) componentsJoinedByString:@" and "];
    check([changed hasSuffix:@"and Rivera, Bea"] && ![changed containsString:@"Guido"],@"Add and remove authors");
    last.stringValue=@"Doe and Roe"; check(!BLCollectAuthors(rows,NO),@"Require a separate row for each unbraced author");
    [e.source insertText:changed replacementRange:field];
    check([e.source.string isEqual:[record stringByReplacingCharactersInRange:field withString:changed]],@"Author edits leave other fields alone");
    [e undo:nil]; check([e.source.string isEqual:record],@"Author edits undo together");
    NSPanel *sheet=[e bibAuthorPanel:names quoted:NO];
    NSView *sheetRows=BLBibRows(sheet);
    check(sheetRows.subviews.count==3,@"Edit sheet preloads existing authors");
    NSButton *save=nil,*append=nil;
    for (NSView *button in sheet.contentView.subviews) if ([button isKindOfClass:NSButton.class]) {
        if ([(NSButton *)button action]==@selector(addAuthorRow:)) append=(id)button;
        else if ([(NSButton *)button action]==@selector(finishAuthors:) && button.tag) save=(id)button;
    }
    check(save && append,@"Author actions available");
    [e addAuthorRow:append];
    NSTextField *newName=(id)sheetRows.subviews.lastObject.subviews.firstObject;
    newName.stringValue=@"Sato, Ken";
    check([BLCollectAuthors(sheetRows,NO).lastObject isEqual:@"Sato, Ken"],@"New author accepted in the actual editor panel");
    newName.stringValue=@"{Unbalanced";
    [e finishAuthors:save];
    check([[(NSTextField *)[sheet.contentView viewWithTag:71] stringValue] containsString:@"balance braces"],@"The panel reports invalid author syntax without committing");
    NSLog(@"BibTeX author rows, literal field editing, undo, duplicate keys and title protection passed.");
    [e stop];
    NSLog(@"Source tools, project structure, folding and warning checks passed.");
}
