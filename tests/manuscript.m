// Exercise the real editor, including its internal binder, scene codec and
// compile input. The test never opens a window or a production library.
#import "../native/manuscript.m"

static void check(BOOL ok, NSString *why) {
    if (!ok) { NSLog(@"Manuscript test failed. %@",why); exit(1); }
}

@interface ManuscriptWindow : BLCommandWindow
@property (nonatomic,strong) NSWindow *dialog;
@property (nonatomic,copy) void (^response)(NSModalResponse);
@end
@implementation ManuscriptWindow
- (void)beginSheet:(NSWindow *)sheet completionHandler:(void (^)(NSModalResponse))handler {
    check(!self.dialog,@"Only one confirmation should be active");
    self.dialog = sheet;
    self.response = handler;
}
- (void)respond:(NSModalResponse)choice {
    check(self.response!=nil,@"A confirmation appeared");
    void (^response)(NSModalResponse) = self.response;
    self.response = nil;
    self.dialog = nil;
    response(choice);
}
@end

static void append(BLManuscriptEditor *book, NSString *text) {
    [book focusEditor];
    [book.text insertText:text replacementRange:NSMakeRange(book.text.string.length,0)];
    check([book.text.string hasSuffix:text],@"AppKit inserted the scene text");
}

static void checkStyle(NSAttributedString *text) {
    check(text.length>0,@"The rich text is present");
    NSFont *font = [text attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
    check(fabs(font.pointSize-17)<0.01 &&
        ([NSFontManager.sharedFontManager traitsOfFont:font] & NSItalicFontMask),@"Scene retains its font size and italic text");
}

static void checkEditing(BLManuscriptEditor *book, ManuscriptWindow *window) {
    __block NSInteger edits = 0;
    book.changed = ^{ edits++; };
    NSString *starter = BLManuscriptEditor.starterProject;
    check([book loadProject:starter body:@""] && !book.readOnly && book.text.editable,@"Open starter manuscript");
    check(!edits && !book.part.folder && book.mode==BLWriting,@"Start in an editable scene without dirtying the library");
    BLPart *first = book.part;
    first.data[@"title"] = @"The jetty";
    first.data[@"notes"] = @"Review setting.";
    first.data[@"footnotes"] = @"Author's log.";
    NSString *draft = @"The tide was low at noon.";
    append(book,draft);
    check([first.body isEqual:draft] && edits>0 && [book.searchableText containsString:draft],@"Search and save callbacks observe edits");
    book.text.selectedRange = NSMakeRange(0,8);
    [book.text changePointSize:17];
    [book.text toggleItalic:nil];
    checkStyle(book.text.textStorage);
    [book run:@"snapshot"];
    check([book.inspector.selectedSnapshot[@"body"] isEqual:draft] &&
          [book.inspector.selectedSnapshot[@"rtfd"] length]>0,@"Snapshot flushes pending formatting");
    append(book,@" The ferry was late.");
    NSString *newer = first.body;
    [book run:@"compare"];
    check(book.references.count==1 && [book.references.firstObject.snapshot[@"body"] isEqual:draft],@"Open the selected snapshot alongside the draft");
    [book run:@"restore"];
    NSMutableSet *titles = [NSMutableSet set];
    for (NSView *v in window.dialog.contentView.subviews)
        if ([v isKindOfClass:NSButton.class]) [titles addObject:[(NSButton *)v title]];
    check([titles containsObject:@"Restore"] && [titles containsObject:@"Compare"] && [titles containsObject:@"Cancel"],
          @"Restore offers distinct confirm, compare and cancel actions");
    [window respond:NSModalResponseCancel];
    check([book.text.string isEqual:newer],@"Cancel leaves the new draft intact");
    [book run:@"restore"];
    [window respond:NSModalResponseOK];
    check([first.body isEqual:draft] && [book.text.string isEqual:draft] &&
          [book.inspector.selectedSnapshot[@"body"] isEqual:newer],@"Restore saves the displaced draft");
    checkStyle(book.text.textStorage);

    BLPart *next = [BLPart named:@"Crossing" folder:NO];
    [book addPart:next parent:first.parent];
    check(book.part==next && !book.text.string.length && !book.text.undoManager.canUndo,@"New scene clears the previous scene's undo stack");
    append(book,@"The next ship arrived at sunset.");
    [book run:@"back"];
    check(book.part==first && [book.text.string isEqual:draft],@"Back restores the first scene");
    checkStyle(book.text.textStorage);
    [book.text choosePaper:@"A4"];
    book.text.paperMargins=NSEdgeInsetsMake(54,72,45,54);
    [book run:@"forward"];
    check(book.part==next && [book.text.string isEqual:next.body],@"Forward restores the next scene");
    [book select:first.parent mode:BLWriting record:YES];
    check(book.loaded.count==2 && [book.text.string containsString:separator],@"Read sibling scenes as one draft");
    check(![book textView:book.text shouldChangeTextInRange:[book.text.string rangeOfString:separator] replacementString:@""],
          @"A selection spanning scenes cannot overwrite the divider");
    append(book,@" All quiet.");
    [book select:next mode:BLWriting record:NO];
    check([next.body hasSuffix:@"All quiet."] && [first.body isEqual:draft],@"Continuous editing saves into the correct child");
    [book run:@"cards"]; [book layoutSubtreeIfNeeded];
    check(!book.cards.hidden && book.scroll.hidden,@"Corkboard hides the text editor");
    [book run:@"outline"]; [book layoutSubtreeIfNeeded];
    check(!book.outline.hidden && book.cards.hidden,@"Outliner replaces the corkboard");
    [book run:@"edit"]; [book layoutSubtreeIfNeeded];
    check(!book.scroll.hidden && [book.text.string isEqual:next.body],@"Return to the edited scene");
    first.data[@"collection"]=@"Flashback, Coastal";
    next.data[@"collection"]=@"Coastal epilogue";
    next.data[@"notes"]=@"Coastal";
    [book run:@"collection:Coastal"];
    check([book.matchingParts isEqual:@[first]],@"A named collection matches membership, not incidental search hits");
    book.binder.options[@"queries"]=@{@"Coast":@"Coastal"};
    check(![book.collectionMenu itemWithTitle:@"Coast"] && ![book.collectionMenu itemWithTitle:@"Save Search as Collection…"],
          @"Legacy queries remain private and are absent from Collections");
    book.collection=nil; book.query=book.search.stringValue=@"Coastal";
    [book updateTree];
    check([book.matchingParts containsObject:first] && [book.matchingParts containsObject:next],
          @"Search includes notes and partial matches");
    [book run:@"all"];
    [book run:@"remove"];
    check(next.discarded && ![book.searchableText containsString:next.body],@"Trash excludes scene from draft search");
    [book select:next mode:BLWriting record:NO];
    check(!book.text.editable,@"Discarded scenes are locked");
    [book run:@"recover"];
    check(next.parent==first.parent && book.text.editable,@"Recover restores original parent and editability");

    NSString *archive = book.serializedProject;
    check(archive.length && [[BLManuscriptEditor textForProject:archive] containsString:next.body],@"Serialized manuscript can be indexed");
    [book run:@"focus"];
    check(book.composition,@"Open composition mode");
    book.hidden = YES;
    [book leave];
    check(!book.references.count && !book.composition && !book.asset,@"Leaving clears composition, comparisons and research previews");
    NSInteger oldEdits = edits;
    check([book loadProject:archive body:@""] && edits==oldEdits,@"Reopen while hidden without posting edits");
    book.hidden = NO;
    [book focusEditor];
    check([book.part.uid isEqual:next.uid] && [book.text.string isEqual:next.body],@"Active scene and text restore on reopening");
    first = [book.binder section:first.uid];
    [book select:first mode:BLWriting record:NO];
    checkStyle(book.text.textStorage);
    check([book.text.paperName isEqual:@"A4"] && book.text.paperMargins.left==72 &&
          book.text.paperMargins.bottom==45,@"Continuous editing preserves each scene's original paper size and margins");
    check([first.data[@"snapshots"] count]==2 && [book.inspector.selectedSnapshot[@"body"] isEqual:newer],
          @"Both snapshot versions survive reopening");
    [book run:@"focus"];
    [book layoutSubtreeIfNeeded];
    NSSize sheet=[book.text.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue];
    check(!book.text.paperSize.width && sheet.width>590 && sheet.width<600 && sheet.height>840,
          @"Composition reflows text without changing the physical A4 paper");
    [book run:@"focus"];
    book.changed = nil;
}

static void checkCompile(BLManuscriptEditor *book) {
    BLPart *first = book.part, *chapter = first.parent;
    BLPart *front = [BLPart named:@"Title page" folder:NO];
    front.data[@"body"] = @"A short novel";
    [[book.binder group:@"front"] append:front];
    BLPart *research = [BLPart named:@"Private research" folder:NO];
    research.data[@"body"] = @"Private material";
    [[book.binder group:@"research"] append:research];
    BLPart *omitted = [BLPart named:@"Unused chapter" folder:YES];
    omitted.data[@"exclude"] = @YES;
    [omitted append:[BLPart named:@"Hidden child" folder:NO]];
    [book.binder.draft append:omitted];
    chapter.children.lastObject.data[@"exclude"] = @YES;
    append(book,@" A late addition.");
    NSArray<NSDictionary *> *sections = book.sections;
    check([[sections valueForKey:@"title"] isEqual:@[front.title,chapter.title,first.title]],
        @"Compile uses front matter then draft order and skips excluded subtrees and research");
    NSDictionary *scene = sections.lastObject;
    check([scene[@"level"] integerValue]==2 && [sections[1][@"folder"] boolValue] &&
          [[scene[@"text"] string] hasSuffix:@"A late addition."] && [scene[@"notes"] isEqual:first.data[@"notes"]] &&
          [scene[@"footnotes"] isEqual:first.data[@"footnotes"]],@"Compile flushes pending edits and passes metadata");
    checkStyle(scene[@"text"]);
    check(book.compileMenu.numberOfItems>2,@"Compile menu has output options");
}

static void checkBackups(BLManuscriptEditor *book) {
    if (![book.binder.options[@"autoBackup"] boolValue]) [book run:@"automaticBackup"];
    [book backupOnClose:11];
    [book backupOnClose:11];
    NSArray<NSURL *> *files = [NSFileManager.defaultManager contentsOfDirectoryAtURL:BLBackupDirectory()
        includingPropertiesForKeys:nil options:0 error:NULL];
    check(files.count==1,@"Repeated backup of an unchanged project stores one copy");
    NSString *backup = [NSString stringWithContentsOfURL:files.firstObject encoding:NSUTF8StringEncoding error:NULL];
    check([backup isEqual:book.serializedProject] && [book loadProject:backup body:@""],@"The automatic backup reopens intact");
    checkStyle(book.text.textStorage);
    book.readOnly = YES;
    check(!book.text.editable,@"Read-only documents lock the editor");
    [book run:@"remove"];
    check(!book.part.discarded,@"Read-only navigation cannot trash a scene");
}

static void checkSplit(BLManuscriptEditor *book, ManuscriptWindow *window) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Load a clean project for splitting");
    book.readOnly = NO;
    BLPart *original = book.part;
    append(book,@"First passage.\nSecond passage.");
    [book.text choosePaper:@"Legal"];
    book.text.paperMargins = NSEdgeInsetsMake(54,72,45,54);
    NSRange second = [book.text.string rangeOfString:@"Second"];
    book.text.selectedRange = second;
    [book.text changePointSize:17];
    [book.text toggleItalic:nil];
    book.text.selectedRange = NSMakeRange(book.text.string.length,0);
    NSImage *image = [NSImage imageWithSize:NSMakeSize(16,12) flipped:NO drawingHandler:^BOOL(NSRect rect) {
        [NSColor.blueColor setFill];
        NSRectFill(rect);
        return YES;
    }];
    check([book.text insertImage:image],@"Insert a picture before splitting");
    NSString *whole = book.text.string.copy;
    book.text.selectedRange = NSMakeRange(second.location,0);
    [book run:@"slice"];
    [window respond:NSModalResponseOK];
    BLPart *next = book.part;
    check(next!=original && next.parent==original.parent && original.parent.children[1]==next,
          @"Split places the new scene immediately after the original");
    check([original.body isEqual:@"First passage.\n"] && [next.body isEqual:[whole substringFromIndex:second.location]] &&
          [[original.data[@"snapshots"] firstObject][@"body"] isEqual:whole],@"Split preserves the full original in a snapshot");
    check([book loadProject:book.serializedProject body:@""] && [book.part.uid isEqual:next.uid],
          @"Reopen the new scene after splitting");
    checkStyle(book.text.textStorage);
    check(book.text.textStorage.containsAttachments && [book.text.paperName isEqual:@"Legal"] &&
          book.text.paperMargins.left==72,@"New scene retains the image and page settings");
    [book select:[book.binder section:original.uid] mode:BLWriting record:NO];
    check(!book.text.textStorage.containsAttachments && [book.text.paperName isEqual:@"Legal"] &&
          book.text.paperMargins.bottom==45,@"Original scene keeps its page settings and only its own content");
}

static void checkBackupSchema(void) {
    BLBinder *model = BLBinder.starter;
    [model.options addEntriesFromDictionary:@{@"column":@"metadata", @"theme":@"Sand", @"layout":@2,
        @"autoBackup":@YES, @"session":@750, @"sessionUnit":@NO, @"target":@1200, @"targetUnit":@YES,
        @"queries":@{@"Harbor":@"jetty"}, @"history":@{@"2026-01-01":@75}}];
    check([[BLBinder decode:model.encoded].options isEqual:model.options],@"Valid options survive backup and restore");
    NSDictionary *malformed = @{@"column":@1, @"theme":@0, @"active":@2, @"layout":@"grid", @"autoBackup":@"yes",
        @"session":@"750", @"sessionUnit":@"words", @"target":@"1200", @"targetUnit":@"characters",
        @"queries":@{@"Harbor":@0}, @"history":@{@"2026-01-01":@"75"}};
    for (NSString *key in malformed) {
        id original = model.options[key];
        model.options[key] = malformed[key];
        check(![BLBinder decode:model.encoded],[NSString stringWithFormat:@"Reject invalid type for %@",key]);
        model.options[key] = original;
    }
    model.options[@"column"] = @"folder";
    check(![BLBinder decode:model.encoded],@"Outliner must not display non-text properties as a column");
    model.options[@"column"] = @"label";
    BLPart *research = [BLPart named:@"Sketch" folder:NO];
    [[model group:@"research"] append:research];
    research.data[@"asset"] = @"YWJj";
    check(![BLBinder decode:model.encoded],@"Reject an asset with a missing extension");
    research.data[@"extension"] = @" ";
    check(![BLBinder decode:model.encoded],@"Reject an asset with a blank extension");
    research.data[@"extension"] = @"png";
    check([[BLBinder decode:model.encoded] section:research.uid].asset,@"Accept an asset with an extension");
}

static void checkAuthoring(BLManuscriptEditor *book, ManuscriptWindow *window) {
    [book loadProject:BLManuscriptEditor.starterProject body:@""];
    BLPart *p=book.part;
    append(book,@"The first line.");
    BLPart *q=[BLPart named:@"At sea" folder:NO]; q.data[@"body"]=@"Then we sailed.";
    q.data[@"notes"]=@"Look up the tides."; q.data[@"status"]=@"Needs Revision";
    [q moveTo:p.parent at:[p.parent.children indexOfObject:p]+1];
    p.data[@"storyDate"]=@"2027-04-04"; q.data[@"storyDate"]=@"2027-02-11";
    check([book.timeline indexOfObject:q]<[book.timeline indexOfObject:p] && book.followingScene==q,@"Date sorting leaves binder order intact");
    [book run:@"author:binderCounts"]; [book run:@"author:binderProgress"];
    [book run:@"author:filter:revision"];
    check(book.tree.showCounts && book.tree.showProgress && [book.matchingParts isEqual:@[q]],@"Review filter and binder metrics");
    [book run:@"author:filter:all"];
    book.text.selectedRange=NSMakeRange(2,4); book.left=244; book.zoom=1.48; book.manualZoom=YES;
    NSDictionary *workspace=book.workspaceState;
    check([NSJSONSerialization isValidJSONObject:workspace],@"Workspace is JSON safe");
    [book select:q mode:BLCorkboard record:NO]; [book restoreWorkspace:workspace];
    check(book.part==p && book.mode==BLWriting && book.left==244 && book.zoom==1.48 && NSEqualRanges(book.text.selectedRange,NSMakeRange(2,4)),@"Workspace restores the selected scene and caret");
    [book focusEditor]; [book cyclePane:NO];
    check(window.firstResponder!=book.text,@"Move focus out of the writing pane");
    [book cyclePane:YES]; check(window.firstResponder==book.text,@"Move focus back to writing");
    [book run:@"author:paneSize"];
    NSDictionary *sizes=[window.dialog valueForKey:@"fields"];
    [sizes[@"left"] setStringValue:@"286"]; [sizes[@"right"] setStringValue:@"301"]; [sizes[@"split"] setStringValue:@"42"];
    [window.dialog setValue:@"accept" forKey:@"result"]; [window respond:NSModalResponseOK];
    check(book.left==286 && book.right==301 && fabs(book.split-.42)<.001,@"Set precise manuscript pane dimensions");
    NSEvent *(^click)(NSInteger)=^NSEvent *(NSInteger count) {
        return [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:NSZeroPoint modifierFlags:0 timestamp:0
            windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:count pressure:1];
    };
    [book.leftGrip mouseDown:click(1)];
    check(book.left==286,@"Single click leaves a divider unchanged");
    [book.leftGrip mouseDown:click(2)];
    check(book.left==232 && book.right==301 && fabs(book.split-.42)<.001,@"Double click resets only the binder");
    [book.rightGrip mouseDown:click(2)]; [book.splitGrip mouseDown:click(2)];
    check(book.right==260 && fabs(book.split-.54)<.001,@"Double click resets inspector and reference split");
    book.left=302; book.right=344; book.split=.71;
    NSMenu *viewMenu=[book commandsForName:@"View"];
    NSMenuItem *reset=[viewMenu itemWithTitle:@"Reset Pane Sizes"];
    check([reset.keyEquivalent isEqual:@"0"] && reset.keyEquivalentModifierMask==(NSEventModifierFlagCommand|NSEventModifierFlagOption),@"View shows the pane reset shortcut");
    NSEvent *key=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:reset.keyEquivalentModifierMask
        timestamp:0 windowNumber:window.windowNumber context:nil characters:@"0" charactersIgnoringModifiers:@"0" isARepeat:NO keyCode:29];
    check([book handleShortcut:key] && book.left==232 && book.right==260 && fabs(book.split-.54)<.001,@"Keyboard resets all pane sizes");
    book.left=337;
    [viewMenu performActionForItemAtIndex:[viewMenu indexOfItem:reset]];
    check(book.left==232,@"View action restores default widths");
    [book run:@"layout:1"]; [book layoutSubtreeIfNeeded];
    [book run:@"author:cardPosition"];
    NSDictionary *coords=[window.dialog valueForKey:@"fields"];
    [coords[@"x"] setStringValue:@"388"]; [coords[@"y"] setStringValue:@"202"];
    [window.dialog setValue:@"accept" forKey:@"result"]; [window respond:NSModalResponseOK];
    check([p.data[@"cardX"] integerValue]==388 && [p.data[@"cardY"] integerValue]==202,@"Numeric sheet moves the visible card");
    [book run:@"layout:0"]; [book select:p mode:BLWriting record:NO];
    [book run:@"author:timeline"]; check(window.dialog!=nil,@"Story timeline opens in a project sheet"); [window respond:NSModalResponseCancel];
    book.binder.options[@"scrivPackage"]=@"test";
    p.data[@"scrivComments"]=@"{\"abcd\":\"Check the tide\"}";
    [book.text.textStorage addAttribute:NSLinkAttributeName value:@"scrivcmt://ABCD" range:NSMakeRange(0,3)];
    [book inspectPart];
    check([book.nativeAnnotations.firstObject[@"text"] isEqual:@"Check the tide"],@"Resolve a native annotation against the comment catalog");
    [book run:@"author:annotation:abcd"];
    check(NSEqualRanges(book.text.selectedRange,NSMakeRange(0,3)),@"Select the current comment anchor");
    [book.text.textStorage removeAttribute:NSLinkAttributeName range:NSMakeRange(0,3)];
    [book.binder.options removeObjectForKey:@"scrivPackage"];
    [book run:@"author:pace"]; check(window.dialog!=nil,@"Pacing chart presents a report"); [window respond:NSModalResponseCancel];
    [book run:@"author:merge"]; check(window.dialog!=nil,@"Merge presents options before changing anything"); [window respond:NSModalResponseCancel];
    check(!q.discarded,@"Cancel preserves scenes");
    NSAttributedString *text=[book combineWith:q separator:@"\n*\n"];
    check([book mergeScene:q text:text options:@{@"notes":@YES}] && [p.body isEqual:@"The first line.\n*\nThen we sailed."] &&
        [p.data[@"notes"] isEqual:q.data[@"notes"]] && q.discarded && [p.data[@"snapshots"] count],@"Merge previews exact text, preserves notes and retains original scenes");
    BLPart *chapter=[BLPart named:@"Another chapter" folder:YES]; [book.binder.draft append:chapter];
    NSArray *order=book.chapterIds;
    [book run:@"author:saveOrder"]; [book applyChapterOrder:order.reverseObjectEnumerator.allObjects];
    check(book.sequenceUndo.canUndo && book.binder.draft.children.firstObject==chapter,@"Reorder chapters as a unit");
    [book run:@"author:undoOrder"]; check([book.chapterIds isEqual:order],@"Undo restores the complete chapter order");
    [book run:@"author:redoOrder"]; check(book.binder.draft.children.firstObject==chapter,@"Redo restores the alternate sequence");
    NSDateFormatter *f=[NSDateFormatter new]; f.dateFormat=@"yyyy-MM-dd";
    check([book remainingDays:@"2026-12-27" weekdays:@"1,3,5" from:[f dateFromString:@"2026-12-21"]]==3,@"Weekly writing schedule includes the start day");
    BLPart *ref=[BLPart named:@"Source One" folder:NO]; ref.data[@"citation"]=@"field-notes";
    [[book.binder group:@"research"] append:ref];
    [book select:p mode:BLWriting record:NO];
    check([book insertSource:ref.uid at:0] && [book.text.string hasPrefix:@"[field-notes]"],@"Insert a linked citation");
    BLBinder *restored=[BLBinder decode:book.serializedProject];
    check([restored.options[@"binderCounts"] boolValue] && [[[restored section:p.uid] data][@"notes"] isEqual:q.data[@"notes"]],@"Authoring settings and merged text survive reopen");
    [book loadProject:restored.encoded body:@""];
    [book select:[book.binder section:p.uid] mode:BLWriting record:NO];
    NSURL *url=[book sourceURL:[book.text.textStorage attribute:NSLinkAttributeName atIndex:0 effectiveRange:NULL]];
    check([url.pathComponents[1] isEqual:ref.uid] && [book followResearchLink:url] && [book.part.uid isEqual:ref.uid],@"Source link survives the RTFD round trip and opens its reference");
}

static void checkRecovery(BLManuscriptEditor *book) {
    BLBinder *invalid = BLBinder.starter;
    invalid.draft.data[@"id"] = invalid.trash.uid;
    check(![BLManuscriptEditor textForProject:invalid.encoded],@"Reject backup with duplicated binder IDs");
    invalid = BLBinder.starter;
    [invalid section:invalid.options[@"active"]].data[@"snapshots"] = @[@{@"body":@"truncated"}];
    check(![BLManuscriptEditor textForProject:invalid.encoded],@"Reject backup with an incomplete section snapshot");
    NSString *damaged = @"{\"version\":1,\"root\":{\"id\":\"incomplete\"}}";
    NSString *plain = @"Recoverable text";
    check(![book loadProject:damaged body:plain],@"Malformed archive is rejected");
    book.readOnly = NO;
    check(book.readOnly && !book.text.editable && [book.text.string isEqual:plain] &&
          [book.serializedProject isEqual:damaged] && book.sections==nil,@"Recovery preserves the unreadable archive without compiling it");
    BLBinder *model = BLBinder.starter;
    BLPart *scene = [model section:model.options[@"active"]];
    scene.data[@"rtfd"] = @"unexpected rich text";
    scene.data[@"body"] = plain;
    [book loadProject:model.encoded body:plain];
    book.readOnly = NO;
    check([book.text.string isEqual:plain] && !book.text.editable,@"An unreadable rich text section remains read-only");
    check([[[BLBinder decode:book.serializedProject] section:scene.uid].data[@"rtfd"] isEqual:scene.data[@"rtfd"]],
          @"Fallback display keeps the original bytes");
    check([book loadProject:BLManuscriptEditor.starterProject body:@""] && book.text.editable,
          @"A fresh project opens normally after recovery");
}

static void checkAnnotationJumps(BLManuscriptEditor *book) {
    [book loadProject:BLManuscriptEditor.starterProject body:@""];
    BLPart *first=book.part, *second=[BLPart named:@"Next scene" folder:NO];
    first.data[@"body"]=@"First note here";
    second.data[@"body"]=@"Later note here";
    [first.parent append:second];
    [book select:first.parent mode:BLWriting record:NO];
    NSArray<NSValue *> *ranges=book.ranges;
    check(ranges.count==2,@"Joined manuscript has two readable sections");
    NSRange one=NSMakeRange(ranges[0].rangeValue.location,5), two=NSMakeRange(ranges[1].rangeValue.location,5);
    [book.text.textStorage addAttribute:NSLinkAttributeName value:@"scrivcmt://ABCD" range:one];
    [book.text.textStorage addAttribute:NSLinkAttributeName value:@"scrivcmt://ABCD" range:two];
    check(!book.nativeAnnotations.count,@"A default draft never gains Scrivener controls from a pasted link");
    book.binder.options[@"scrivPackage"]=@"test";
    first.data[@"scrivComments"]=@"{\"abcd\":\"Opening comment\"}";
    second.data[@"scrivComments"]=@"{\"abcd\":\"Closing comment\"}";
    [book inspectPart];
    NSArray *rows=book.nativeAnnotations;
    check(rows.count==2 && [rows[0][@"text"] isEqual:@"Opening comment"] && [rows[1][@"text"] isEqual:@"Closing comment"] &&
        ![rows[0][@"id"] isEqual:rows[1][@"id"]],@"Annotation IDs are scoped to their own scene and passage");
    NSRange origin=NSMakeRange(7,2);
    book.text.selectedRange=origin;
    NSAttributedString *baseline=book.text.textStorage.copy;
    [book.text.layoutManager addTemporaryAttribute:NSBackgroundColorAttributeName value:NSColor.greenColor forCharacterRange:NSMakeRange(two.location,1)];
    check([book textView:book.text clickedOnLink:@"scrivcmt://ABCD" atIndex:two.location] &&
        NSEqualRanges(book.text.selectedRange,two) && book.inspector.activePage==4,@"Clicking the second link opens its exact source and card");
    NSScrollView *list=[book.inspector valueForKey:@"annotationList"];
    NSButton *next=(NSButton *)list.documentView.subviews[1].subviews.firstObject;
    NSButton *back=[book.inspector valueForKey:@"returnToWriting"];
    check(!back.hidden && [next.identifier isEqual:rows[1][@"id"]] &&
        [[book.text.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:two.location effectiveRange:NULL] isEqual:NSColor.greenColor] &&
        [book.text.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:two.location+1 effectiveRange:NULL],
        @"A temporary source highlight coexists with other search highlights");
    NSButton *previous=(NSButton *)list.documentView.subviews.firstObject.subviews.firstObject;
    [previous sendAction:previous.action to:previous.target];
    check(NSEqualRanges(book.text.selectedRange,one) &&
        ![book.text.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:two.location+1 effectiveRange:NULL],
        @"Changing cards moves the highlight");
    [back sendAction:back.action to:back.target];
    check(back.hidden && !book.annotationOrigin && NSEqualRanges(book.text.selectedRange,origin) &&
          ![book.text.layoutManager temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:one.location effectiveRange:NULL] &&
          [baseline isEqualToAttributedString:book.text.textStorage],@"Return restores the original selection without changing rich text");
    [book run:[@"author:annotation:" stringByAppendingString:rows[0][@"id"]]];
    [book select:second mode:BLWriting record:NO];
    check(!book.annotationOrigin && back.hidden,@"Moving to another section clears the return location");
}

#import "storytools.inc"
#import "manuscriptnavigation.inc"
int main(int argc, char **argv) {
    @autoreleasepool {
        check(argc==2 && [NSProcessInfo.processInfo.environment[@"BREATHLESS_DATA_DIR"] isEqual:@(argv[1])],
              @"Tests require an isolated backup directory");
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        ManuscriptWindow *window = [[ManuscriptWindow alloc] initWithContentRect:NSMakeRect(0,0,1240,760)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        window.title = @"Harbor";
        BLManuscriptEditor *book = [[BLManuscriptEditor alloc] initWithFrame:window.contentView.bounds];
        window.contentView = book;
        book.text.continuousSpellCheckingEnabled = NO;
        checkNarrative(book);
        checkProduction(book);
        checkPoetry(book);
        checkEvidence(book,@(argv[1]));
        checkStoryDialogs(book,window);
        checkEditing(book,window);
        checkCompile(book);
        checkBackups(book);
        checkSplit(book,window);
        checkBackupSchema();
        checkAuthoring(book,window);
        checkAnnotationJumps(book);
        checkProjectNavigation(book,window);
        checkRecovery(book);
        BLPart *original=book.part;
        BLPart *old=[BLPart named:@"Earlier draft" folder:NO];
        old.data[@"body"]=@"Lanterns on the water";
        old.data[@"synopsis"]=@"Harbor opening";
        old.data[@"notes"]=@"Check tide times";
        old.data[@"scrivID"]=@"old-project";
        NSUInteger count=book.binder.all.count;
        check([book recoverHistoricalScene:old] && book.binder.all.count==count+1 &&
              [book.binder section:original.uid]==original && book.part==book.binder.draft.children.lastObject &&
              ![book.part.uid isEqual:old.uid] && !book.part.data[@"scrivID"] &&
              [book.part.data[@"notes"] isEqual:old.data[@"notes"]] && [book.part.data[@"synopsis"] isEqual:old.data[@"synopsis"]] &&
              [book.text.string isEqual:old.body],@"Recover only the selected scene under a fresh identity");
        old.data[@"rtfd"]=@"invalid scene archive";
        check(![book recoverHistoricalScene:old] && book.binder.all.count==count+1,@"Unreadable scene recovery leaves the binder intact");
        puts("Manuscript editing, navigation, snapshots, compile, backup and recovery passed.");
    }
    return 0;
}
