// In-window document search. Only temporary layout attributes are used, so
// searching cannot enter history or change formatting, printing or exports.
- (BLWritingView *)searchEditor {
    return self.isBook ? self.book.activeWriting : self.writing;
}
- (void)updateDocumentMatchLabel {
    if (self.findView.hidden || self.replacingMatches) return;
    NSUInteger total = self.documentMatches.count;
    NSUInteger index = self.searchEditor.selectedRange.length ?
        [self.documentMatches indexOfObject:[NSValue valueWithRange:self.searchEditor.selectedRange]] : NSNotFound;
    if (self.patternError) {
        self.findStatus.stringValue=@"Invalid regex"; self.findStatus.toolTip=self.patternError;
        self.findStatus.textColor=BLRGB(0xAC3926); return;
    }
    self.findStatus.stringValue = !self.documentNeedle.length && !self.filterHighlight && !self.filterFont ? @"" : !total ? @"No match" :
        index==NSNotFound ? [NSString stringWithFormat:@"%lu found",total] :
        [NSString stringWithFormat:@"%lu / %lu",index+1,total];
    self.findStatus.textColor = total ? muted() : BLRGB(0xA63B34);
    self.findStatus.toolTip = [NSString stringWithFormat:@"%lu matches in this document",total];
}

- (void)chooseDocumentMatch:(BOOL)forward includeCurrent:(BOOL)include {
    if (!self.documentMatches.count) return;
    NSRange selected = self.searchEditor.selectedRange;
    NSValue *chosen = forward ? self.documentMatches.firstObject : self.documentMatches.lastObject;
    NSEnumerator *ordered = forward ? self.documentMatches.objectEnumerator : self.documentMatches.reverseObjectEnumerator;
    for (NSValue *match in ordered) {
        NSRange r = match.rangeValue;
        if (forward ? r.location >= (include ? selected.location : NSMaxRange(selected)) : NSMaxRange(r)<=selected.location) {
            chosen = match;
            break;
        }
    }
    self.searchEditor.selectedRange = chosen.rangeValue;
    [self.searchEditor scrollRangeToVisible:chosen.rangeValue];
    if (!include && BLMotionEnabled()) [self.searchEditor showFindIndicatorForRange:chosen.rangeValue];
    [self updateDocumentMatchLabel];
}

- (void)refreshDocumentSearch {
    if (self.replacingMatches || (self.findView.hidden && !self.documentNeedle)) return;
    NSString *text = self.searchEditor.string;
    NSString *term = self.findView.hidden ? nil : self.findField.stringValue;
    BOOL changed = ![term isEqual:self.documentNeedle];
    self.documentNeedle = term;
    NSLayoutManager *layout = self.searchEditor.layoutManager;
    NSColor *mark = BLRGB(0xCDE6FF);
    // Look up the actual temporary runs, since edits can move earlier hits.
    // Never remove the editor's existing comment highlights.
    for (NSUInteger index=0; index<text.length;) {
        NSRange run;
        NSColor *old = [layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:index effectiveRange:&run];
        if (run.location==NSNotFound || NSMaxRange(run)<=index) break;
        if ([old isEqual:mark]) [layout removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:run];
        index = NSMaxRange(run);
    }
    NSMutableArray *matches = [NSMutableArray array];
    self.patternError=nil; self.searchPattern=nil; self.captures=[NSMutableDictionary dictionary];
    if (self.findView.hidden) { self.fixedSearchRange=nil; self.filterFont=nil; self.filterHighlight=NO; }
    NSRange scope=NSMakeRange(0,text.length);
    if (self.fixedSearchRange) scope=NSIntersectionRange(scope,self.fixedSearchRange.rangeValue);
    if (term.length && ![term containsString:@"\uFFFC"]) {
        NSStringCompareOptions options = self.findCaseSensitive ? 0 : NSCaseInsensitiveSearch;
        if (self.findIgnoreAccents) options |= NSDiacriticInsensitiveSearch;
        NSMutableCharacterSet *word = [NSCharacterSet.alphanumericCharacterSet mutableCopy];
        [word formUnionWithCharacterSet:NSCharacterSet.nonBaseCharacterSet];
        [word addCharactersInString:@"_"];
        NSRange remaining=scope;
        if (self.searchRegex) {
            NSError *error=nil;
            self.searchPattern=[NSRegularExpression regularExpressionWithPattern:term options:NSRegularExpressionAnchorsMatchLines |
                (self.findCaseSensitive ? 0 : NSRegularExpressionCaseInsensitive) error:&error];
            self.patternError=error.localizedFailureReason ?: error.localizedDescription;
        }
        while (remaining.length) {
            NSTextCheckingResult *capture=self.searchRegex ? [self.searchPattern firstMatchInString:text options:NSMatchingWithoutAnchoringBounds|NSMatchingWithTransparentBounds range:remaining] : nil;
            if (self.searchRegex && !capture) break;
            NSRange hit = capture ? capture.range : [text rangeOfString:term options:options range:remaining];
            if (hit.location==NSNotFound) break;
            NSUInteger finish=NSMaxRange(hit);
            if (!hit.length && finish<NSMaxRange(scope)) finish=NSMaxRange([text rangeOfComposedCharacterSequenceAtIndex:finish]);
            remaining=NSMakeRange(finish,NSMaxRange(scope)-MIN(finish,NSMaxRange(scope)));
            if (!hit.length || [text rangeOfString:@"\uFFFC" options:0 range:hit].location!=NSNotFound) continue;
            if (self.findWholeWords && ((hit.location && [word characterIsMember:[text characterAtIndex:hit.location-1]]) ||
                (NSMaxRange(hit)<text.length && [word characterIsMember:[text characterAtIndex:NSMaxRange(hit)]]))) continue;
            if (![self matchesStyle:hit]) continue;
            if (capture) self.captures[[NSValue valueWithRange:hit]]=capture;
            [matches addObject:[NSValue valueWithRange:hit]];
            // Highlight only unmarked parts of the hit so existing annotations
            // stay intact, even when they begin halfway through a word.
            if (matches.count <= 1000) for (NSUInteger i=hit.location; i<NSMaxRange(hit);) {
                NSRange run;
                id old = [layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&run];
                if (run.location==NSNotFound || NSMaxRange(run)<=i) break;
                if (!old) [layout addTemporaryAttribute:NSBackgroundColorAttributeName value:mark
                    forCharacterRange:NSIntersectionRange(run,hit)];
                i = NSMaxRange(run);
            }
        }
    }
    if (!self.findView.hidden && !term.length && (self.filterHighlight || self.filterFont)) {
        [self.searchEditor.textStorage enumerateAttributesInRange:scope options:0 usingBlock:^(NSDictionary *a, NSRange r,BOOL *stop){
            (void)a; (void)stop;
            if ([self matchesStyle:r] && [text rangeOfString:@"\uFFFC" options:0 range:r].location==NSNotFound)
                [matches addObject:[NSValue valueWithRange:r]];
        }];
    }
    self.documentMatches = matches;
    self.searchPrevious.enabled = self.searchNext.enabled = matches.count>0;
    self.replaceOne.enabled = self.replaceAll.enabled = matches.count>0 && self.searchEditor.editable;
    if (changed && matches.count) [self chooseDocumentMatch:YES includeCurrent:YES];
    [self updateDocumentMatchLabel];
}

- (void)setReplaceRowVisible:(BOOL)show {
    self.findDisclosure.hidden = !self.searchEditor.editable;
    show = show && self.searchEditor.editable;
    self.replaceField.hidden = self.replaceOne.hidden = self.replaceAll.hidden = !show;
    self.findDisclosure.image = [NSImage imageWithSystemSymbolName:show ? @"chevron.down" : @"chevron.right" accessibilityDescription:nil];
    self.findDisclosure.toolTip = show ? @"Hide Replace" : @"Show Replace";
    [self.findDisclosure setAccessibilityLabel:self.findDisclosure.toolTip];
    [self updateLayout];
    [self.findView layoutSubtreeIfNeeded];
    if (BLMotionEnabled() && self.window.visible) {
        CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
        fade.fromValue = @0.35;
        fade.toValue = @1;
        fade.duration = 0.14;
        [self.findView.layer addAnimation:fade forKey:@"openFind"];
    }
}

- (void)findInDocument:(NSControl *)sender {
    if (self.editor.hidden) return;
    BOOL replace = sender.tag == NSTextFinderActionShowReplaceInterface;
    if (self.isBook && !self.book.activeWriting) { [self.book find:replace]; return; }
    if (self.isTeX) { [self.tex find:replace]; return; }
    if (!self.isBook && self.writing.pageElementEditor) [self.writing endPageElementEditing];
    if (self.findView.hidden) self.fixedSearchRange=nil;
    self.findView.hidden = NO;
    NSRange selection = self.searchEditor.selectedRange;
    if (selection.length && selection.length<200 && NSMaxRange(selection)<=self.searchEditor.string.length) {
        NSString *term = [self.searchEditor.string substringWithRange:selection];
        if (![term containsString:@"\uFFFC"] && [term rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location==NSNotFound)
            self.findField.stringValue = term;
    }
    [self setReplaceRowVisible:replace];
    [self refreshDocumentSearch];
    [self.window makeFirstResponder:self.findField];
    [self.findField selectText:nil];
}

- (void)toggleReplaceRow:(id)sender {
    (void)sender;
    [self setReplaceRowVisible:self.replaceField.hidden];
    NSTextField *field = self.replaceField.hidden || !self.findField.stringValue.length ? self.findField : self.replaceField;
    [self.window makeFirstResponder:field];
    [field selectText:nil];
}
- (void)closeFind:(id)sender {
    (void)sender;
    self.findView.hidden = YES;
    [self refreshDocumentSearch];
    [self updateLayout];
    [self.window makeFirstResponder:self.searchEditor];
}
- (void)stepFind:(NSControl *)sender { [self findNext:sender.tag>=0]; }
- (void)findNext:(BOOL)forward {
    if (self.findView.hidden || (!self.findField.stringValue.length && !self.filterFont && !self.filterHighlight)) { [self findInDocument:nil]; return; }
    if (![self.documentNeedle isEqual:self.findField.stringValue]) [self refreshDocumentSearch];
    else [self chooseDocumentMatch:forward includeCurrent:NO];
}

- (BOOL)handleSearchCommand:(SEL)command inField:(NSControl *)control {
    if (command==@selector(insertNewline:) || command==@selector(insertNewlineIgnoringFieldEditor:)) {
        if (control==self.replaceField) [self replaceFound:self.replaceOne];
        else [self findNext:!(NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift)];
        return YES;
    }
    if (command==@selector(moveUp:) || command==@selector(moveDown:)) {
        [self findNext:command==@selector(moveDown:)];
        return YES;
    }
    if (!self.replaceField.hidden && (command==@selector(insertTab:) || command==@selector(insertBacktab:))) {
        NSTextField *field = control==self.findField ? self.replaceField : self.findField;
        [self.window makeFirstResponder:field];
        [field selectText:nil];
        return YES;
    }
    return NO;
}

- (void)showDocumentSearchOptions:(NSButton *)button {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Search options"];
    NSArray *titles = @[@"Match case",@"Whole words",@"Ignore accents",@"Regular expression",@"Only in selection",@"Highlighted text",@"Match selected font",@"Preview Replace All"];
    BOOL flags[] = {self.findCaseSensitive,self.findWholeWords,self.findIgnoreAccents,self.searchRegex,self.fixedSearchRange!=nil,self.filterHighlight,self.filterFont!=nil,self.reviewMatches};
    for (NSInteger i=0;i<(NSInteger)titles.count;i++) {
        NSMenuItem *item = [menu addItemWithTitle:titles[i] action:@selector(changeDocumentSearchOption:) keyEquivalent:@""];
        item.target = self;
        item.tag = i;
        item.state = flags[i];
        if (i==4 && !self.fixedSearchRange) item.enabled=self.searchEditor.selectedRange.length>0;
        if (i==6 && self.filterFont) item.title=[@"Font · " stringByAppendingString:self.filterFont];
    }
    [BLGlassMenu show:menu below:button];
}
- (void)changeDocumentSearchOption:(NSMenuItem *)sender {
    if (sender.tag==0) self.findCaseSensitive = !self.findCaseSensitive;
    else if (sender.tag==1) self.findWholeWords = !self.findWholeWords;
    else if (sender.tag==2) { self.findIgnoreAccents=!self.findIgnoreAccents; self.searchRegex=NO; }
    else if (sender.tag==3) { self.searchRegex=!self.searchRegex; self.findIgnoreAccents=NO; }
    else if (sender.tag==4) self.fixedSearchRange=self.fixedSearchRange ? nil : [NSValue valueWithRange:self.searchEditor.selectedRange];
    else if (sender.tag==5) self.filterHighlight=!self.filterHighlight;
    else if (sender.tag==6) {
        NSFont *font=self.searchEditor.string.length ? [self.searchEditor.textStorage attribute:NSFontAttributeName atIndex:MIN(self.searchEditor.selectedRange.location,self.searchEditor.string.length-1) effectiveRange:NULL] : nil;
        self.filterFont=self.filterFont ? nil : font.familyName;
    } else self.reviewMatches=!self.reviewMatches;
    ((BLHoverButton *)self.searchOptions).emphasized = self.findCaseSensitive || self.findWholeWords || self.findIgnoreAccents || self.searchRegex || self.fixedSearchRange || self.filterFont || self.filterHighlight || self.reviewMatches;
    self.documentNeedle = nil;
    [self refreshDocumentSearch];
}

- (void)replaceFound:(NSButton *)sender {
    if (!self.searchEditor.editable || self.findView.hidden || (!self.findField.stringValue.length && !self.filterFont && !self.filterHighlight)) return;
    if (![self.documentNeedle isEqual:self.findField.stringValue]) [self refreshDocumentSearch];
    BOOL all = sender==self.replaceAll;
    NSString *replacement = self.replaceField.stringValue;
    NSArray<NSValue *> *ranges = self.documentMatches;
    if (!all) {
        NSValue *selected = [NSValue valueWithRange:self.searchEditor.selectedRange];
        if (![ranges containsObject:selected]) { [self findNext:YES]; return; }
        ranges = @[selected];
    }
    if (!ranges.count || [replacement containsString:@"\uFFFC"]) return;
    NSMutableArray *values = [NSMutableArray arrayWithCapacity:ranges.count];
    for (NSValue *hit in ranges) {
        NSString *v=[self replacementFor:hit template:replacement];
        if ([v containsString:@"\uFFFC"] || [v containsString:@"\u2063"]) return;
        [values addObject:v];
    }
    if (all && (self.reviewMatches || self.searchRegex)) {
        NSMutableArray *rows=[NSMutableArray array];
        NSString *snapshot=self.searchEditor.string.copy;
        for (NSUInteger i=0;i<ranges.count;i++) {
            NSRange r=ranges[i].rangeValue;
            [rows addObject:@[[NSString stringWithFormat:@"%@  →  %@",[snapshot substringWithRange:r],values[i]],[self matchExcerpt:r]]];
        }
        BLReviewRows(self.window,@"Review replacements",@"Uncheck any match you want to leave unchanged.",rows,@"Replace",YES,^(NSIndexSet *indexes){
            if (![self.searchEditor.string isEqual:snapshot] || !self.searchEditor.editable) return;
            [self applyHits:[ranges objectsAtIndexes:indexes] values:[values objectsAtIndexes:indexes] all:YES];
        });
    } else [self applyHits:ranges values:values all:all];
}
- (void)applyHits:(NSArray<NSValue *> *)ranges values:(NSArray<NSString *> *)values all:(BOOL)all {
    if (!ranges.count) return;
    [self.searchEditor breakUndoCoalescing];
    // The combined manuscript editor owns its scene boundaries.
    if (self.isBook) {
        for (NSValue *hit in ranges) {
            NSRange line=[self.searchEditor.string paragraphRangeForRange:hit.rangeValue];
            if ([self.searchEditor.string rangeOfString:@"\u2063" options:0 range:line].location!=NSNotFound) {
                BLMessage(self.window,@"Section break",@"Open a single scene to replace text inside its boundaries.");
                return;
            }
        }
    }
    if (![self.searchEditor shouldChangeTextInRanges:ranges replacementStrings:values]) return;
    self.replacingMatches = YES;
    void (^apply)(void)=^{
        [self.searchEditor.textStorage beginEditing];
        for (NSUInteger i=ranges.count;i>0;i--)
            [self.searchEditor.textStorage replaceCharactersInRange:ranges[i-1].rangeValue withString:values[i-1]];
        [self.searchEditor.textStorage endEditing];
    };
    if (all && self.discussionPanel.source==self.searchEditor)
        [self.discussionPanel trackReplacements:ranges values:values perform:apply];
    else apply();
    if (self.fixedSearchRange) {
        NSRange scope=self.fixedSearchRange.rangeValue;
        for (NSUInteger i=0;i<ranges.count;i++) scope.length=scope.length-ranges[i].rangeValue.length+values[i].length;
        self.fixedSearchRange=[NSValue valueWithRange:scope];
    }
    self.searchEditor.selectedRange = NSMakeRange(ranges.firstObject.rangeValue.location+values.firstObject.length,0);
    [self.searchEditor didChangeText];
    [self.searchEditor breakUndoCoalescing];
    [self.searchEditor.undoManager setActionName:all ? @"Replace All" : @"Replace"];
    self.replacingMatches = NO;
    [self refreshDocumentSearch];
    if (!all) [self chooseDocumentMatch:YES includeCurrent:NO];
    else {
        self.findStatus.textColor = muted();
        self.findStatus.stringValue = [NSString stringWithFormat:@"%lu replaced",ranges.count];
    }
}

- (NSString *)replacementFor:(NSValue *)hit template:(NSString *)template {
    return self.captures[hit] ? [self.searchPattern replacementStringForResult:self.captures[hit] inString:self.searchEditor.string offset:0 template:template] : template;
}
- (BOOL)matchesStyle:(NSRange)r {
    if (!self.filterFont && !self.filterHighlight) return YES;
    __block BOOL ok=YES;
    [self.searchEditor.textStorage enumerateAttributesInRange:r options:0 usingBlock:^(NSDictionary *a,NSRange part,BOOL *stop) {
        (void)part;
        NSFont *font=a[NSFontAttributeName];
        if ((self.filterFont && ![font.familyName isEqual:self.filterFont]) || (self.filterHighlight && !a[NSBackgroundColorAttributeName])) {
            ok=NO; *stop=YES;
        }
    }];
    return ok;
}
- (NSString *)matchExcerpt:(NSRange)r {
    NSString *s=self.searchEditor.string;
    NSUInteger start=r.location>40 ? r.location-40 : 0;
    NSRange context=NSMakeRange(start,MIN(s.length,NSMaxRange(r)+55)-start);
    return [[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:context]] stringByReplacingOccurrencesOfString:@"\n" withString:@"  "];
}
- (void)inspectMatches:(NSPressGestureRecognizer *)gesture {
    if (gesture.state!=NSGestureRecognizerStateBegan || !self.documentMatches.count) return;
    NSMenu *menu=[NSMenu new]; BOOL previous=gesture.view==self.searchPrevious;
    NSArray *matches=self.documentMatches;
    NSInteger current=[matches indexOfObject:[NSValue valueWithRange:self.searchEditor.selectedRange]];
    if (current==NSNotFound) current=previous ? 0 : -1;
    for (NSInteger i=1;i<=MIN(9,(NSInteger)matches.count);i++) {
        NSValue *r=matches[(current+(previous ? -i : i)+(NSInteger)matches.count)%(NSInteger)matches.count];
        NSMenuItem *item=[menu addItemWithTitle:[self matchExcerpt:r.rangeValue] action:@selector(goToMatch:) keyEquivalent:@""];
        item.representedObject=r; item.target=self;
    }
    [BLGlassMenu show:menu below:gesture.view];
}
- (void)goToMatch:(NSMenuItem *)sender {
    NSRange r=[sender.representedObject rangeValue];
    if (NSMaxRange(r)>self.searchEditor.string.length) return;
    [self.searchEditor setSelectedRange:r]; [self.searchEditor scrollRangeToVisible:r]; [self.searchEditor showFindIndicatorForRange:r];
}
- (void)buildFindBar {
    self.findView = [BLWorkspaceView new];
    self.findView.hidden = YES;
    self.findView.wantsLayer = YES;
    self.findView.layer.backgroundColor = BLRGB(0xF8FAFC).CGColor;
    [self.editor addSubview:self.findView];
    self.findField = [NSTextField textFieldWithString:@""];
    self.findField.placeholderString = @"Find in document";
    self.replaceField = [NSTextField textFieldWithString:@""];
    self.replaceField.placeholderString = @"Replace with";
    for (NSTextField *field in @[self.findField,self.replaceField]) {
        field.delegate = self;
        field.font = [NSFont systemFontOfSize:13];
        BLStyleInput(field);
        field.usesSingleLineMode = YES;
        [field setAccessibilityLabel:field.placeholderString];
    }
    self.findStatus = label(@"",[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular],muted());
    self.findStatus.alignment = NSTextAlignmentCenter;
    self.replaceOne = BLActionButton(@"Replace",self,@selector(replaceFound:),NO);
    self.replaceAll = BLActionButton(@"Replace all",self,@selector(replaceFound:),YES);
    self.findDisclosure = [self iconButton:@"chevron.right" title:@"Show Replace" action:@selector(toggleReplaceRow:)];
    self.searchOptions = [self iconButton:@"slider.horizontal.3" title:@"Search options" action:@selector(showDocumentSearchOptions:)];
    self.searchPrevious = [self iconButton:@"chevron.up" title:@"Previous match (⇧⌘G)" action:@selector(stepFind:)];
    self.searchPrevious.tag = -1;
    self.searchNext = [self iconButton:@"chevron.down" title:@"Next match (⌘G)" action:@selector(stepFind:)];
    for (NSButton *button in @[self.searchPrevious,self.searchNext])
        [button addGestureRecognizer:[[NSPressGestureRecognizer alloc] initWithTarget:self action:@selector(inspectMatches:)]];
    NSButton *close = [self iconButton:@"xmark" title:@"Close (Esc)" action:@selector(closeFind:)];
    for (NSView *v in @[self.findField,self.replaceField,self.findStatus,self.replaceOne,self.replaceAll,self.findDisclosure,
                        self.searchOptions,self.searchPrevious,self.searchNext,close])
        [self.findView addSubview:v];
    __weak BLController *c = self;
    self.findView.arrange = ^{
        CGFloat w = NSWidth(c.findView.bounds);
        CGFloat group = MIN(w,790);
        CGFloat x = floor((w-group)/2), end = x+group-9;
        CGFloat start = x+(c.findDisclosure.hidden ? 10 : 38);
        CGFloat controls = group<410 ? 184 : 205;
        c.findDisclosure.frame = NSMakeRect(x+7,3,28,28);
        c.findField.frame = NSMakeRect(start,4,MAX(1,end-controls-start),26);
        c.findStatus.frame = NSMakeRect(end-controls+2,8,controls-125,19);
        c.searchOptions.frame = NSMakeRect(end-120,3,28,28);
        c.searchPrevious.frame = NSMakeRect(end-89,3,28,28);
        c.searchNext.frame = NSMakeRect(end-59,3,28,28);
        close.frame = NSMakeRect(end-28,3,28,28);
        c.replaceField.frame = NSMakeRect(start,37,MAX(1,end-controls-start),26);
        c.replaceOne.frame = NSMakeRect(end-175,36,78,28);
        c.replaceAll.frame = NSMakeRect(end-90,36,90,28);
    };
}

- (BOOL)textView:(NSTextView *)view clickedOnLink:(id)link atIndex:(NSUInteger)index {
    (void)index;
    return view == self.writing && ([self followLibraryLink:link] || [self.formatBar followDocumentLink:link]);
}
- (void)textViewDidChangeSelection:(NSNotification *)notification {
    if (!self.rendering && notification.object == self.writing) {
        [self.formatBar refresh];
        [self.writing syncCaret];
        [self.counter refresh];
        [self updateDocumentMatchLabel];
        self.writing.needsDisplay = YES;
    }
}
- (void)textViewDidChangeTypingAttributes:(NSNotification *)notification {
    if (!self.rendering && notification.object == self.writing) [self.formatBar refresh];
}
