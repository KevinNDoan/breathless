static void checkProjectNavigation(BLManuscriptEditor *book,ManuscriptWindow *window) {
    BLBinder *binder=BLBinder.starter;
    BLPart *scene=[binder section:binder.options[@"active"]];
    scene.data[@"title"]=@"Before sunrise";
    NSString *story=[@"Café in the opening.\n" stringByPaddingToLength:3800 withString:@"A still morning before the next paragraph.\n" startingAtIndex:0];
    scene.data[@"body"]=[story stringByAppendingString:@"\nA second café closes the scene."];
    scene.data[@"notes"]=@"Check the café's hours.";
    BLPart *chapter=[BLPart named:@"Later chapters" folder:YES];
    [binder.draft append:chapter];
    BLPart *later=[BLPart named:@"The evening ferry" folder:NO];
    [chapter append:later];
    later.data[@"body"]=@"The ferry stopped by the cafe.";
    later.data[@"notes"]=@"Verify the ferry schedule.";
    BLPart *deleted=[BLPart named:@"Discarded scene" folder:NO];
    deleted.data[@"notes"]=@"cafe in Trash";
    [binder.trash append:deleted];
    [window setContentSize:NSMakeSize(1240,640)];
    [book loadProject:binder.encoded body:@""];
    [book layoutSubtreeIfNeeded];
    BLPart *first=[book.binder section:scene.uid],*second=[book.binder section:later.uid];
    book.text.selectedRange=NSMakeRange(2100,4);
    [book.text scrollRangeToVisible:book.text.selectedRange];
    NSPoint point=book.scroll.documentVisibleRect.origin;
    check(point.y>20,@"The first scene has a scrolled, nonempty selection");
    [book select:second mode:BLWriting record:YES];
    book.text.selectedRange=NSMakeRange(4,5);
    [book run:@"back"];
    check(book.part==first && NSEqualRanges(book.text.selectedRange,NSMakeRange(2100,4)) &&
          fabs(book.scroll.documentVisibleRect.origin.y-point.y)<2,@"Returning to a scene restores its selection and scroll position");
    [book run:@"forward"];
    check(book.part==second && NSEqualRanges(book.text.selectedRange,NSMakeRange(4,5)),@"Forward restores the other scene's selection");
    NSDictionary *state=book.workspaceState;
    check([NSJSONSerialization isValidJSONObject:state] && [state[@"scenePlaces"] count]==2,@"Scene positions serialize with the project workspace");
    [book loadProject:binder.encoded body:@""]; [book restoreWorkspace:state];
    first=[book.binder section:scene.uid]; second=[book.binder section:later.uid];
    [book select:first mode:BLWriting record:YES];
    check(NSEqualRanges(book.text.selectedRange,NSMakeRange(2100,4)) && fabs(book.scroll.documentVisibleRect.origin.y-point.y)<2,
          @"Reopening the project keeps a previously visited scene's position");

    [book run:@"findProject"];
    book.search.stringValue=@"cafe";
    [book controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:book.search]];
    [book refreshProjectMatches]; [book layoutSubtreeIfNeeded];
    check(book.projectResults.rows.count==4 && !book.projectResults.hidden && book.tree.hidden,
          @"Project search shows each text occurrence and notes, omitting Trash");
    check([book.projectResults.rows[2][@"field"] isEqual:@"notes"] && [book.projectResults.rows[3][@"part"] isEqual:second],
          @"Results follow binder order and distinguish notes from manuscript text");
    [book openProjectMatch:1];
    check(book.part==first && [[book.text.string substringWithRange:book.text.selectedRange] isEqual:@"café"] &&
          book.text.selectedRange.location>3000,@"The second result goes to the second occurrence in a long scene");
    [book advanceProjectMatch:NO];
    check(book.part==first && !book.inspector.hidden && book.inspector.activePage==0,@"A notes result opens the scene's Inspector");
    [book advanceProjectMatch:NO];
    check(book.part==second && [[book.text.string substringWithRange:book.text.selectedRange] isEqual:@"cafe"],@"Next match crosses into another scene");
    [book.text insertText:@" And another café." replacementRange:NSMakeRange(book.text.string.length,0)];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.18]];
    check(book.projectResults.rows.count==5 && book.projectResults.table.selectedRow==3,
          @"Editing live results adds the new match and keeps the selected result");

    [book run:@"revealSection"];
    check(!book.findingProjectMatches && book.projectResults.hidden && !book.tree.hidden &&
        [book.tree.outline itemAtRow:book.tree.outline.selectedRow]==second,@"Reveal opens the containing folders and selects the scene in the Binder");
    [book run:@"focusBinderScope"];
    check([book.scopedFolder isEqual:second.parent.uid] && !book.binderScope.hidden && [book.tree.outline rowForItem:first]<0 &&
          [book.tree.outline rowForItem:second]>=0,@"Focusing the Binder displays the chapter's subtree");
    [book.binderScope performClick:nil];
    check(!book.scopedFolder && book.binderScope.hidden && [book.tree.outline rowForItem:first]>=0 && book.part==second,
          @"Returning to the full Binder keeps the active scene");
    check([book.sectionsWithNotes isEqual:@[first,second]],@"Scene notes follow binder order and omit deleted scenes");
    [book run:@"sceneNotes"];
    BOOL reportFound=NO;
    for (NSView *view in window.dialog.contentView.subviews) if ([view isKindOfClass:NSScrollView.class]) {
        NSTextView *report=((NSScrollView *)view).documentView;
        NSRange headline=[report.string rangeOfString:@"The evening ferry"];
        if (headline.location!=NSNotFound) {
            reportFound=[report.string containsString:@"Check the café's hours"] && [report.string containsString:@"Verify the ferry schedule"] &&
                ![report.string containsString:@"cafe in Trash"] && [report.textStorage attribute:NSLinkAttributeName atIndex:headline.location effectiveRange:NULL]!=nil;
        }
    }
    check(reportFound,@"The Scene Notes report displays both notes and links to their sections");
    [window respond:NSModalResponseCancel];
    puts("Manuscript exact search, per-scene workspace, reveal in Binder, and linked notes checks passed.");
}
