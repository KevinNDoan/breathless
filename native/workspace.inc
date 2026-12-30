// Store view geometry separately from the content. A named layout never
// navigates to another file or overwrites the current text selection.
- (NSString *)workspaceKey { return [NSString stringWithFormat:@"workspace-%llu",self.editingID]; }
- (NSString *)layoutKey {
    NSRect screen=self.window.screen.visibleFrame;
    return [NSString stringWithFormat:@"layouts-%d-%ldx%ld",(int)self.kind,(long)screen.size.width,(long)screen.size.height];
}
- (NSDictionary *)workspaceSnapshot {
    NSMutableDictionary *s=[@{@"kind":@(self.kind),@"comments":@(!self.discussionPanel.hidden),
        @"outline":@(self.outlineVisible),@"collapsed":@(self.formatBar.collapsed),@"count":@(self.counter.shown),
        @"metric":@(self.counter.metric),@"rulers":@(self.writing.documentRulersVisible),
        @"zoom":@(self.writingScroll.magnification),@"explicit":@(self.explicitZoom)} mutableCopy];
    if (self.isTeX) s[@"tex"]=self.tex.workspaceState;
    else if (self.isBook) s[@"book"]=self.book.workspaceState;
    else {
        s[@"selection"]=NSStringFromRange(self.writing.selectedRange);
        NSRect visible=self.writingScroll.documentVisibleRect;
        s[@"scroll"]=NSStringFromPoint(visible.origin);
        s[@"width"]=@(NSWidth(visible));
        if (NSMinY(visible)>1 && self.writing.string.length) {
            NSPoint p=NSMakePoint(self.writing.textContainerOrigin.x+1,NSMinY(visible)+1);
            NSUInteger pos=[self.writing characterIndexForInsertionAtPoint:p];
            if (pos<self.writing.string.length) {
                NSLayoutManager *lm=self.writing.layoutManager;
                CGFloat y=NSMinY([lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:pos] effectiveRange:NULL]);
                s[@"line"]=@(pos);
                s[@"offset"]=@(NSMinY(visible)-y-self.writing.textContainerOrigin.y);
            }
        }
    }
    return s;
}
- (void)checkpointWorkspace {
    if (self.rendering || self.quietWriting || !self.inEntry || self.presentedEntry!=self.editingID ||
        !self.editingID || self.trashed || !self.libraryPreferences || !self.archiveReadable) return;
    NSDictionary *state=self.workspaceSnapshot;
    if (![state isEqual:self.libraryPreferences[self.workspaceKey]] && [NSJSONSerialization isValidJSONObject:state]) {
        self.libraryPreferences[self.workspaceKey]=state;
        [self saveLibraryPreferences];
    }
}
- (void)rememberWorkspace {
    if (!self.inEntry || !self.editingID || self.presentedEntry!=self.editingID || self.trashed || !self.libraryPreferences || !self.archiveReadable) return;
    NSString *place=self.isBook ? [self.book.binder section:self.book.discussionSection].title : self.isTeX ? self.tex.discussionPath : nil;
    if (self.kind==BLDocument) {
        __block NSString *heading=nil;
        BLEnumerateHeadings(self.writing.textStorage,^(NSString *title,NSRange r,NSInteger level,NSUInteger index,BOOL *stop){
            (void)level; (void)index;
            if (r.location>self.writing.selectedRange.location) { *stop=YES; return; }
            heading=title;
        });
        place=heading;
    }
    if (place.length && self.currentLocation) self.visitNames[self.currentLocation]=[NSString stringWithFormat:@"%@  ·  %@",self.displayName,place];
    NSDictionary *state=self.workspaceSnapshot;
    if ([NSJSONSerialization isValidJSONObject:state]) {
        self.libraryPreferences[self.workspaceKey]=state;
        [self saveLibraryPreferences];
    }
}
- (void)applyWorkspace:(NSDictionary *)s layoutOnly:(BOOL)layout {
    if (![s isKindOfClass:NSDictionary.class] || ![s[@"kind"] isEqual:@(self.kind)] || !self.inEntry) return;
    if ([s[@"comments"] boolValue]==self.discussionPanel.hidden) [self setDiscussionVisible:[s[@"comments"] boolValue]];
    [self updateLayout]; [self.workspace layoutSubtreeIfNeeded];
    if (self.isTeX) {
        if (![s[@"tex"] isKindOfClass:NSDictionary.class]) return;
        NSMutableDictionary *tex=[s[@"tex"] mutableCopy];
        if (layout) [tex removeObjectsForKeys:@[@"range",@"source",@"page",@"file",@"positions",@"folded",@"tabs"]];
        [self.tex restoreWorkspace:tex];
    } else if (self.isBook) {
        if (![s[@"book"] isKindOfClass:NSDictionary.class]) return;
        NSMutableDictionary *book=[s[@"book"] mutableCopy];
        if (layout) {
            NSDictionary *here=self.book.workspaceState;
            for (NSString *key in @[@"part",@"caret",@"length",@"scrollX",@"scrollY",@"treeState",@"cardState",@"outlineState",@"assetPosition",@"references",@"scenePlaces",@"binderScope"])
                book[key]=here[key];
        }
        [self.book restoreWorkspace:book];
    }
    else {
        self.outlineVisible=[s[@"outline"] boolValue]; self.formatBar.collapsed=[s[@"collapsed"] boolValue];
        self.counter.shown=[s[@"count"] boolValue]; self.counter.metric=[s[@"metric"] integerValue]; [self.counter refresh];
        self.writing.documentRulersVisible=[s[@"rulers"] boolValue];
        self.explicitZoom=[s[@"explicit"] boolValue];
        if (self.explicitZoom) [self applyZoom:[s[@"zoom"] doubleValue]];
    }
    [self updateLayout]; [self.workspace layoutSubtreeIfNeeded];
    if (!layout && self.kind==BLDocument && [s[@"selection"] isKindOfClass:NSString.class]) {
        [self.writingScroll fitDocument];
        NSRange r=NSRangeFromString(s[@"selection"]);
        r.location=MIN(r.location,self.writing.string.length);
        r.length=MIN(r.length,self.writing.string.length-r.location);
        self.writing.selectedRange=r;
        if ([s[@"scroll"] isKindOfClass:NSString.class]) {
            NSPoint p=NSPointFromString(s[@"scroll"]);
            if (fabs([s[@"width"] doubleValue]-NSWidth(self.writingScroll.documentVisibleRect))>1) {
                p.x=MAX(0,(NSWidth(self.writing.bounds)-NSWidth(self.writingScroll.documentVisibleRect))/2);
                NSUInteger pos=[s[@"line"] unsignedIntegerValue];
                if (s[@"line"] && pos<self.writing.string.length) {
                    NSLayoutManager *lm=self.writing.layoutManager;
                    CGFloat y=NSMinY([lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:pos] effectiveRange:NULL]);
                    p.y=y+self.writing.textContainerOrigin.y+[s[@"offset"] doubleValue];
                }
            }
            if (isfinite(p.x) && isfinite(p.y)) [self.writing scrollPoint:p];
        } else [self.writing scrollRangeToVisible:r];
        [self.writing syncCaret];
    }
}
- (void)saveWorkspaceLayout:(id)sender {
    (void)sender;
    BLTextPromptWithAction(self.window,@"Save layout",@"Named layouts are specific to this editor and display size.",@"Draft",@"Save",^(NSString *name){
        if (!name.length) return;
        NSMutableDictionary *layouts=[self.libraryPreferences[self.layoutKey] mutableCopy] ?: [NSMutableDictionary dictionary];
        layouts[name]=self.workspaceSnapshot; self.libraryPreferences[self.layoutKey]=layouts; [self saveLibraryPreferences];
    });
}
- (void)chooseLayout:(NSMenuItem *)sender { [self applyWorkspace:self.libraryPreferences[self.layoutKey][sender.title] layoutOnly:YES]; }
- (void)forgetLayout:(NSMenuItem *)sender {
    [self.libraryPreferences[self.layoutKey] removeObjectForKey:sender.title]; [self saveLibraryPreferences];
}
- (void)toggleWorkspaceOption:(NSMenuItem *)sender {
    NSString *key=sender.representedObject;
    self.libraryPreferences[key]=@(![self.libraryPreferences[key] boolValue]); [self saveLibraryPreferences];
    if ([key isEqual:@"energy"]) [NSUserDefaults.standardUserDefaults setBool:[self.libraryPreferences[key] boolValue] forKey:@"BLEconomize"];
}
- (void)focusWorkspace:(id)sender {
    (void)sender;
    if (!self.inEntry || self.isBook) return;
    self.quietWriting=!self.quietWriting; self.peekTools=self.quietWriting && [self.libraryPreferences[@"steadyControls"] boolValue];
    if (self.isTeX) [self.tex toggleFocusLayout:self.quietWriting];
    if (self.quietWriting) {
        self.showCommentsAfterFocus=!self.discussionPanel.hidden;
        if (self.showCommentsAfterFocus) [self setDiscussionVisible:NO];
        __weak BLController *owner=self;
        self.edgeMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskMouseMoved handler:^NSEvent *(NSEvent *event){
            if (event.window!=owner.window || !owner.quietWriting) return event;
            NSPoint p=[owner.editor convertPoint:event.locationInWindow fromView:nil];
            BOOL hover=[owner.libraryPreferences[@"steadyControls"] boolValue] || p.y<(owner.peekTools ? 105 : 12);
            if (hover!=owner.peekTools) { owner.peekTools=hover; [owner updateLayout]; }
            return event;
        }];
    } else {
        if (self.edgeMonitor) [NSEvent removeMonitor:self.edgeMonitor]; self.edgeMonitor=nil;
        if (self.showCommentsAfterFocus) [self setDiscussionVisible:YES];
    }
    [self updateLayout]; [self.workspace layoutSubtreeIfNeeded];
    if (!self.isTeX) [self.window makeFirstResponder:self.writing];
    BLReveal(self.isTeX ? (NSView *)self.tex : self.writingScroll,0,4);
}
- (void)cycleWorkspace:(NSMenuItem *)sender {
    BOOL reverse=sender.tag<0;
    if (self.isTeX && self.inEntry) { [self.tex cyclePane:reverse]; return; }
    if (self.isBook && self.inEntry) { [self.book cyclePane:reverse]; return; }
    NSMutableArray *panes=[NSMutableArray array];
    for (NSView *view in @[self.browser.search,self.browser.table,self.outline.filter,self.writing,self.findField,self.discussionButton])
        if (!view.hiddenOrHasHiddenAncestor) [panes addObject:view];
    if (!panes.count) return;
    id focus=self.window.firstResponder;
    if ([focus isKindOfClass:NSTextView.class] && [focus isFieldEditor]) focus=[focus delegate];
    NSInteger i=[panes indexOfObject:focus];
    if (i==NSNotFound) i=reverse ? 0 : -1;
    [self.window makeFirstResponder:panes[(i+(NSInteger)panes.count+(reverse ? -1 : 1))%(NSInteger)panes.count]];
}
- (void)showHistoryList:(NSPressGestureRecognizer *)gesture {
    if (gesture.state!=NSGestureRecognizerStateBegan) return;
    BOOL prior=gesture.view==self.backButton;
    NSArray *visits=prior ? self.priorLocations : self.nextLocations;
    NSMenu *m=[NSMenu new]; NSInteger offset=0;
    for (NSArray *pair in visits.reverseObjectEnumerator) {
        NSString *name=self.visitNames[pair] ?: @"Library";
        NSMenuItem *i=[m addItemWithTitle:name action:@selector(jumpHistory:) keyEquivalent:@""];
        i.target=self; i.tag=++offset; i.representedObject=@(prior);
    }
    if (m.numberOfItems) [BLGlassMenu show:m below:gesture.view];
}
- (void)jumpHistory:(NSMenuItem *)sender {
    BOOL prior=[sender.representedObject boolValue]; NSMutableArray *from=prior ? self.priorLocations : self.nextLocations;
    NSMutableArray *to=prior ? self.nextLocations : self.priorLocations;
    if (!from.count || (NSUInteger)sender.tag>from.count || self.window.attachedSheet) return;
    NSArray *skipped=[from subarrayWithRange:NSMakeRange(from.count-sender.tag+1,sender.tag-1)];
    [from removeObjectsInRange:NSMakeRange(from.count-skipped.count,skipped.count)];
    NSArray *old=self.currentLocation;
    [self travel:prior ? self.backButton : self.forwardButton];
    if ([old isEqual:self.currentLocation]) [from addObjectsFromArray:skipped];
    else [to addObjectsFromArray:skipped.reverseObjectEnumerator.allObjects];
}
- (void)applicationDidResignActive:(NSNotification *)notification {
    (void)notification;
    [self checkpointWorkspace];
    if (![self.libraryPreferences[@"mask"] boolValue]) return;
    [BLGlassMenu close]; self.privacyMasks=[NSMapTable weakToStrongObjectsMapTable];
    for (NSWindow *window in NSApp.windows) {
        if (!window.visible || !window.contentView || window.level>NSModalPanelWindowLevel) continue;
        NSView *view=window.contentView;
        NSView *mask=[[NSView alloc] initWithFrame:view.bounds];
        mask.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable; mask.wantsLayer=YES; mask.layer.backgroundColor=sidebarColor().CGColor;
        NSTextField *label=[NSTextField labelWithString:@"breathless"];
        label.textColor=muted(); label.font=[NSFont systemFontOfSize:16 weight:NSFontWeightRegular]; [label sizeToFit];
        [label setFrameOrigin:NSMakePoint(NSMidX(mask.bounds)-NSWidth(label.frame)/2,NSMidY(mask.bounds)-10)];
        label.autoresizingMask=NSViewMinXMargin|NSViewMaxXMargin|NSViewMinYMargin|NSViewMaxYMargin;
        [mask addSubview:label]; [view addSubview:mask positioned:NSWindowAbove relativeTo:nil];
        [self.privacyMasks setObject:mask forKey:window];
    }
}
- (void)applicationDidBecomeActive:(NSNotification *)notification {
    (void)notification;
    for (NSView *mask in self.privacyMasks.objectEnumerator) [mask removeFromSuperview];
    self.privacyMasks=nil;
}
- (void)applicationDidChangeScreenParameters:(NSNotification *)note {
    (void)note;
    NSScreen *main=self.window.screen ?: NSScreen.mainScreen; if (!main) return;
    NSInteger i=0;
    for (NSWindow *w in NSApp.orderedWindows.reverseObjectEnumerator) {
        if (w.screen || !w.visible || !(w.styleMask & NSWindowStyleMaskTitled)) continue;
        NSRect f=w.frame; f.size.width=MIN(f.size.width,NSWidth(main.visibleFrame)); f.size.height=MIN(f.size.height,NSHeight(main.visibleFrame));
        f.origin=NSMakePoint(NSMinX(main.visibleFrame)+20+i,NSMaxY(main.visibleFrame)-NSHeight(f)-20-i);
        [w setFrame:[w constrainFrameRect:f toScreen:main] display:YES]; i=(i+20)%120;
    }
}
- (void)diagnostics:(id)sender {
    (void)sender;
    struct mach_task_basic_info info={0}; mach_msg_type_number_t count=MACH_TASK_BASIC_INFO_COUNT;
    kern_return_t result=task_info(mach_task_self(),MACH_TASK_BASIC_INFO,(task_info_t)&info,&count);
    NSMutableArray *rows=[NSMutableArray arrayWithArray:@[
        @[@"Resident memory",result==KERN_SUCCESS ? [NSByteCountFormatter stringFromByteCount:info.resident_size countStyle:NSByteCountFormatterCountStyleMemory] : @"Unavailable"],
        @[@"Power mode",NSProcessInfo.processInfo.lowPowerModeEnabled ? @"Low Power Mode" : @"Normal"],
        @[@"Interface motion",BLMotionEnabled() ? @"On" : @"Reduced"]]];
    [rows addObjectsFromArray:self.recentOperations.reverseObjectEnumerator.allObjects ?: @[]];
    BLReviewRows(self.window,@"Local diagnostics",@"Recent operations over 100 ms. No file names or document text.",rows,nil,NO,nil);
}
- (void)timeOperation:(NSString *)kind start:(NSTimeInterval)start {
    double seconds=NSProcessInfo.processInfo.systemUptime-start;
    if (seconds<.1) return;
    if (!self.recentOperations) self.recentOperations=[NSMutableArray array];
    [self.recentOperations addObject:@[kind,[NSString stringWithFormat:@"%@ · %.2f seconds",[NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterMediumStyle],seconds]]];
    if (self.recentOperations.count>32) [self.recentOperations removeObjectAtIndex:0];
}
- (NSArray<NSDictionary *> *)reviewOutlineRows {
    NSMutableArray *items=[NSMutableArray array];
    if (self.isTeX) [items addObjectsFromArray:self.tex.reviewDiagnostics];
    [items addObjectsFromArray:self.discussionPanel.reviewMarkers];
    return items;
}
- (void)showReviewOutline:(id)sender {
    (void)sender;
    if (!self.inEntry) return;
    BLPresentReviewOutline(self.window,self.reviewOutlineRows,^(NSDictionary *row) {
        if (row[@"id"]) {
            [self setDiscussionVisible:YES];
            [self.discussionPanel openReviewMarker:row[@"id"]];
        } else if (self.isTeX) [self.tex openReviewDiagnostic:row];
    });
}
- (NSMenu *)interfaceSizeMenu {
    NSMenu *menu=[NSMenu new];
    for (NSNumber *factor in @[@.95,@1,@1.1,@1.2]) {
        NSMenuItem *size=[menu addItemWithTitle:[NSString stringWithFormat:@"%.0f%%",factor.doubleValue*100]
            action:@selector(interfaceSize:) keyEquivalent:@""];
        size.target=self; size.representedObject=factor; size.state=fabs(factor.doubleValue-BLInterfaceScale())<.001;
    }
    return menu;
}

- (NSMenu *)workspaceMenu {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    if (self.inEntry && !self.isBook) {
        NSMenuItem *focus=[menu addItemWithTitle:self.quietWriting ? @"Leave Focus" : @"Focus" action:@selector(focusWorkspace:) keyEquivalent:@"f"];
        focus.target=self; focus.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption;
    }
    [menu addItemWithTitle:@"Next pane" action:@selector(cycleWorkspace:) keyEquivalent:@""].target=self;
    if (self.inEntry) {
        NSMenuItem *outline=[menu addItemWithTitle:@"Review outline…" action:@selector(showReviewOutline:) keyEquivalent:@"m"];
        outline.target=self; outline.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagShift;
        [menu addItemWithTitle:@"Writing session" action:nil keyEquivalent:@""].submenu=self.sessionMenu;
        [menu addItemWithTitle:@"Sources & index" action:nil keyEquivalent:@""].submenu=self.scholarMenu;
        [menu addItemWithTitle:@"Read aloud" action:nil keyEquivalent:@""].submenu=self.speechMenu;
        [menu addItemWithTitle:@"Save layout…" action:@selector(saveWorkspaceLayout:) keyEquivalent:@""].target=self;
        NSDictionary *layouts=self.libraryPreferences[self.layoutKey];
        if (layouts.count) {
            NSMenu *forget=[NSMenu new];
            for (NSString *key in [layouts.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
                [menu addItemWithTitle:key action:@selector(chooseLayout:) keyEquivalent:@""].target=self;
                [forget addItemWithTitle:key action:@selector(forgetLayout:) keyEquivalent:@""].target=self;
            }
            [menu addItemWithTitle:@"Delete layout" action:nil keyEquivalent:@""].submenu=forget;
        }
    }
    [menu addItem:NSMenuItem.separatorItem];
    for (NSArray *pair in @[@[@"resume",@"Restore last workspace at launch"],@[@"mask",@"Hide drafts when switching apps"],@[@"energy",@"Reduce background work on battery or in Low Power Mode"]]) {
        NSMenuItem *i=[menu addItemWithTitle:pair[1] action:@selector(toggleWorkspaceOption:) keyEquivalent:@""];
        i.target=self; i.representedObject=pair[0]; i.state=[self.libraryPreferences[pair[0]] boolValue];
    }
    [menu addItemWithTitle:@"Interface text size" action:nil keyEquivalent:@""].submenu=self.interfaceSizeMenu;
    NSMenuItem *patterns=[menu addItemWithTitle:@"Patterned review marks" action:@selector(patterns:) keyEquivalent:@""];
    patterns.target=self; patterns.state=[NSUserDefaults.standardUserDefaults boolForKey:@"BLReviewPatterns"];
    [menu addItemWithTitle:@"Accessibility & sounds" action:nil keyEquivalent:@""].submenu=self.accessMenu;
    [menu addItemWithTitle:@"Editions" action:nil keyEquivalent:@""].submenu=self.editionsMenu;
    [menu addItemWithTitle:@"Custom shortcuts" action:nil keyEquivalent:@""].submenu=self.bindingMenu;
    [menu addItemWithTitle:@"Local diagnostics…" action:@selector(diagnostics:) keyEquivalent:@""].target=self;
    return menu;
}

- (NSMenu *)speechMenu {
    NSMenu *m=[NSMenu new]; m.autoenablesItems=NO;
    NSArray *titles=@[@"Read selection or from cursor",self.reader.paused ? @"Resume" : @"Pause",@"Previous sentence",@"Next sentence",@"Stop",@"Slower",@"Normal speed",@"Faster"];
    for (NSUInteger i=0;i<titles.count;i++) {
        if (i==5) [m addItem:NSMenuItem.separatorItem];
        NSMenuItem *item=[m addItemWithTitle:titles[i] action:@selector(readCommand:) keyEquivalent:@""];
        item.tag=i; item.target=self;
        if (i && i<5) item.enabled=self.reader!=nil;
        if (i>=5) item.state=i==(NSUInteger)(6+[self.libraryPreferences[@"speech"] integerValue]);
    }
    return m;
}
- (void)clearSpeechMark {
    NSRange r=self.spokenRange.rangeValue;
    if (r.length && NSMaxRange(r)<=self.readView.string.length)
        [self.readView.layoutManager removeTemporaryAttribute:NSUnderlineStyleAttributeName forCharacterRange:r];
    self.spokenRange=nil;
}
- (void)stopSpeech {
    [self clearSpeechMark]; self.reader.delegate=nil;
    [self.reader stopSpeakingAtBoundary:AVSpeechBoundaryImmediate]; self.reader=nil; self.utterance=nil;
    self.readView=nil; self.readText=nil; self.sentences=nil;
}
- (void)readSentence:(NSUInteger)i {
    [self clearSpeechMark];
    if (i>=self.sentences.count || ![self.readView.string isEqual:self.readText] || self.readView!=self.discussionSource) { [self stopSpeech]; return; }
    self.sentenceIndex=i;
    self.utterance=nil; [self.reader stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    NSRange r=self.sentences[i].rangeValue;
    self.spokenRange=self.sentences[i];
    [self.readView.layoutManager addTemporaryAttribute:NSUnderlineStyleAttributeName value:@(NSUnderlineStyleSingle|NSUnderlinePatternDot) forCharacterRange:r];
    [self.readView scrollRangeToVisible:r];
    self.utterance=[AVSpeechUtterance speechUtteranceWithString:readPronunciation([self.readText substringWithRange:r],self.libraryPreferences[@"phonetics"])];
    self.utterance.rate=AVSpeechUtteranceDefaultSpeechRate+[self.libraryPreferences[@"speech"] integerValue]*.12;
    [self.reader speakUtterance:self.utterance];
}
- (void)speechSynthesizer:(AVSpeechSynthesizer *)synthesizer didFinishSpeechUtterance:(AVSpeechUtterance *)utterance {
    dispatch_async(dispatch_get_main_queue(),^{
        if (synthesizer==self.reader && self.utterance==utterance) [self readSentence:self.sentenceIndex+1];
    });
}
- (void)readCommand:(NSMenuItem *)sender {
    if (sender.tag>=5) {
        self.libraryPreferences[@"speech"]=@(sender.tag-6); [self saveLibraryPreferences];
        if (self.reader) [self readSentence:self.sentenceIndex]; return;
    }
    if (sender.tag==4) { [self stopSpeech]; return; }
    if (sender.tag==1) {
        if (self.reader.paused) [self.reader continueSpeaking]; else [self.reader pauseSpeakingAtBoundary:AVSpeechBoundaryWord]; return;
    }
    if (sender.tag==2 || sender.tag==3) { [self readSentence:sender.tag==3 ? self.sentenceIndex+1 : self.sentenceIndex ? self.sentenceIndex-1 : 0]; return; }
    [self stopSpeech];
    self.readView=self.discussionSource; self.readText=self.readView.string;
    if (!self.readText.length) return;
    NSRange r=self.readView.selectedRange;
    if (!r.length) { if (r.location==self.readText.length) r.location=0; r.length=self.readText.length-r.location; }
    NSMutableArray *sentences=[NSMutableArray array];
    [self.readText enumerateSubstringsInRange:r options:NSStringEnumerationBySentences|NSStringEnumerationSubstringNotRequired usingBlock:^(NSString *s,NSRange sub,NSRange rest,BOOL *stop){
        (void)s; (void)rest; (void)stop; NSRange part=NSIntersectionRange(sub,r);
        if (part.length) [sentences addObject:[NSValue valueWithRange:part]];
    }];
    self.sentences=sentences; self.reader=[AVSpeechSynthesizer new]; self.reader.delegate=self;
    [self readSentence:0];
}
- (void)openFromWindow:(NSMenuItem *)sender { [self libraryOpenFile:[sender.representedObject unsignedLongLongValue]]; }
- (void)listWindowFiles:(NSMenu *)menu {
    if (!self.libraryPreferences) return;
    NSArray *catalog=[self libraryQuery:@{@"action":@"catalog"}][@"files"];
    NSCountedSet *counts=[NSCountedSet setWithArray:[catalog valueForKey:@"title"] ?: @[]];
    if (catalog.count) [menu addItem:NSMenuItem.separatorItem];
    for (NSDictionary *file in catalog) {
        NSString *name=file[@"title"];
        if ([counts countForObject:name]>1) name=[NSString stringWithFormat:@"%@   ·   All Files/%@   ·   %@",name,file[@"folder"] ?: @"",file[@"id"]];
        NSMenuItem *i=[menu addItemWithTitle:name action:@selector(openFromWindow:) keyEquivalent:@""];
        i.target=self; i.representedObject=file[@"id"]; i.state=self.inEntry && [file[@"id"] unsignedLongLongValue]==self.editingID;
    }
}
- (void)zoomAroundPoint:(NSPoint)window factor:(CGFloat)factor {
    if (!self.inEntry || self.kind!=BLDocument || !isfinite(factor)) return;
    NSPoint before=[self.writing convertPoint:window fromView:nil];
    NSUInteger index=[self.writing characterIndexForInsertionAtPoint:before];
    NSPoint edge=NSZeroPoint; BOOL has=index<self.writing.string.length;
    if (has) edge=[self.writing firstRectForCharacterRange:NSMakeRange(index,0) actualRange:NULL].origin;
    self.explicitZoom=YES;
    [self applyZoom:factor];
    NSPoint after=[self.writing convertPoint:window fromView:nil];
    if (has) {
        NSPoint newEdge=[self.writing firstRectForCharacterRange:NSMakeRange(index,0) actualRange:NULL].origin;
        if (!NSEqualPoints(edge,NSZeroPoint) && !NSEqualPoints(newEdge,NSZeroPoint)) {
            CGFloat scale=MAX(.01,self.writingScroll.magnification);
            before=NSMakePoint(after.x+(newEdge.x-edge.x)/scale,after.y-(newEdge.y-edge.y)/scale);
        }
    }
    NSPoint current=self.writingScroll.documentVisibleRect.origin;
    [self.writing scrollPoint:NSMakePoint(current.x+before.x-after.x,current.y+before.y-after.y)];
}

- (void)interfaceSize:(NSMenuItem *)sender {
    [NSUserDefaults.standardUserDefaults setDouble:[sender.representedObject doubleValue] forKey:@"BLInterfaceScale"];
    [self rescaleChrome]; [self updateLayout]; [self.discussionPanel refresh];
    self.settingsInterfaceSize.title=[NSString stringWithFormat:@"%.0f%%  ▾",BLInterfaceScale()*100];
    [self.settingsInterfaceSize setAccessibilityValue:[NSString stringWithFormat:@"%.0f percent",BLInterfaceScale()*100]];
}
- (void)patterns:(NSMenuItem *)sender {
    [NSUserDefaults.standardUserDefaults setBool:!sender.state forKey:@"BLReviewPatterns"];
    if (self.inEntry) [self.discussionPanel refresh];
    if (self.inEntry && self.isBook) [self.book refreshReviewPatterns];
}
