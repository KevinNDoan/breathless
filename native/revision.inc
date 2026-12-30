// Operate in TextKit's UTF-16 coordinates. Keep character attributes on
// untouched runs and reject stale sheet actions if their source has changed.
static NSString *const revisionLock=@"BLParagraphLock";
static NSArray *revisionMatches(NSString *s,NSString *expression) {
    NSRegularExpression *re=[NSRegularExpression regularExpressionWithPattern:expression options:NSRegularExpressionAnchorsMatchLines error:nil];
    return [re matchesInString:s options:0 range:NSMakeRange(0,s.length)];
}
static NSString *revisionTrim(NSString *s) {
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSRange revisionNext(NSString *s,NSRange r) {
    if (!s.length || NSMaxRange(r)>s.length) return r;
    NSRange area=[s paragraphRangeForRange:r];
    __block NSRange next=NSMakeRange(0,s.length);
    void (^include)(NSRange)=^(NSRange x){
        if (x.length>r.length && x.length<next.length && r.location>=x.location && NSMaxRange(r)<=NSMaxRange(x)) next=x;
    };
    include(area);
    [s enumerateSubstringsInRange:area options:NSStringEnumerationBySentences|NSStringEnumerationSubstringNotRequired usingBlock:^(NSString *v,NSRange x,NSRange full,BOOL *stop){
        (void)v; (void)full; (void)stop; include(x);
    }];
    NSString *line=[s substringWithRange:area];
    for (NSTextCheckingResult *pair in revisionMatches(line,@"“[^”]*”|‘[^’]*’|«[^»]*»|„[^“]*“|\"[^\"]*\"|'[^'\\n]*'"))
        include(NSMakeRange(area.location+pair.range.location,pair.range.length));
    return next;
}
- (void)expandRevision:(BOOL)shrink {
    NSRange r=self.selectedRange;
    if (!self.expansions || !NSEqualRanges(self.expansions.lastObject.rangeValue,r)) self.expansions=[NSMutableArray arrayWithObject:[NSValue valueWithRange:r]];
    if (shrink) { if (self.expansions.count>1) [self.expansions removeLastObject]; }
    else { NSRange next=revisionNext(self.string,r); if (!NSEqualRanges(next,r)) [self.expansions addObject:[NSValue valueWithRange:next]]; }
    self.selectedRange=self.expansions.lastObject.rangeValue; [self scrollRangeToVisible:self.selectedRange];
}
static NSArray *columnSelections(NSString *s,NSRange range) {
    if (!range.length || NSMaxRange(range)>s.length) return @[];
    NSRange a=[s lineRangeForRange:NSMakeRange(range.location,0)], b=[s lineRangeForRange:NSMakeRange(NSMaxRange(range),0)];
    NSUInteger x=range.location-a.location,y=NSMaxRange(range)-b.location;
    NSMutableArray *ranges=[NSMutableArray array];
    for (NSUInteger i=a.location;i<=b.location && i<s.length;) {
        NSUInteger end,content; [s getLineStart:NULL end:&end contentsEnd:&content forRange:NSMakeRange(i,0)];
        NSUInteger low=MIN(content,i+MIN(x,y)),high=MIN(content,i+MAX(x,y));
        if (high>low) [ranges addObject:[NSValue valueWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(low,high-low)]]];
        if (end<=i) break; i=end;
    }
    return ranges;
}
static void joinProse(NSMutableAttributedString *text) {
    NSString *s=text.string.copy;
    for (NSTextCheckingResult *hit in revisionMatches(s,@"[ \\t]*\\r?\\n(?=\\p{Ll})").reverseObjectEnumerator) {
        NSRange line=[s lineRangeForRange:NSMakeRange(hit.range.location,0)];
        if (hit.range.location<line.location+38) continue;
        NSString *previous=[s substringWithRange:NSMakeRange(line.location,hit.range.location-line.location)];
        NSDictionary *a=[text attributesAtIndex:line.location effectiveRange:nil];
        NSParagraphStyle *style=a[NSParagraphStyleAttributeName];
        if ([a[NSFontAttributeName] isFixedPitch] || style.textLists.count || style.textBlocks.count || style.headerLevel ||
            [previous rangeOfString:@"^(\\s|[-*•>#]|\\d+[.)])|[\\t{}]|[.!?;:\\-–—]$" options:NSRegularExpressionSearch].length) continue;
        [text replaceCharactersInRange:hit.range withString:@" "];
    }
}
static void revisionQuotes(NSMutableAttributedString *text,NSInteger style) {
    NSArray *pairs=@[@[@"\"",@"\"",@"'",@"'"],@[@"“",@"”",@"‘",@"’"],@[@"«\u202f",@"\u202f»",@"‹\u202f",@"\u202f›"],@[@"„",@"“",@"‚",@"‘"]];
    NSString *s=text.string.copy;
    for (NSTextCheckingResult *m in revisionMatches(s,@"[«‹]\u202f?|\u202f?[»›]|[‘’‚“”„\"']").reverseObjectEnumerator) {
        NSString *mark=[s substringWithRange:m.range];
        BOOL single=[mark rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"‘’‚'‹›"]].length;
        BOOL open=!m.range.location || [[NSCharacterSet characterSetWithCharactersInString:@" \t\r\n([{:—–“"] characterIsMember:[s characterAtIndex:m.range.location-1]];
        BOOL apostrophe=single && !open && NSMaxRange(m.range)<s.length && [NSCharacterSet.letterCharacterSet characterIsMember:[s characterAtIndex:NSMaxRange(m.range)]];
        [text replaceCharactersInRange:m.range withString:apostrophe && style ? @"’" : pairs[style][(single ? 2 : 0)+(open ? 0 : 1)]];
    }
}
- (NSArray *)sentenceSplitAt:(NSUInteger)at {
    NSString *s=self.string;
    if (!at || at>=s.length) return nil;
    NSUInteger i=at,j=at;
    while (i>0 && [NSCharacterSet.whitespaceCharacterSet characterIsMember:[s characterAtIndex:i-1]]) i--;
    while (j<s.length && [NSCharacterSet.whitespaceCharacterSet characterIsMember:[s characterAtIndex:j]]) j++;
    if (!i || j>=s.length || [s characterAtIndex:i-1]=='\n' || [s characterAtIndex:j]=='\n') return nil;
    unichar c=[s characterAtIndex:i-1];
    if (c==',' || c==';' || c==':') i--;
    NSRange first=[s rangeOfComposedCharacterSequenceAtIndex:j];
    NSString *punctuation=c=='.'||c=='!'||c=='?' ? @" " : @". ";
    return @[[NSValue valueWithRange:NSMakeRange(i,NSMaxRange(first)-i)],[punctuation stringByAppendingString:[s substringWithRange:first].uppercaseString]];
}
- (void)transposeRevision {
    NSRange caret=self.selectedRange;
    NSRange old=[self.string paragraphRangeForRange:NSMakeRange(caret.location,0)];
    BOOL down=NSMaxRange(old)<self.string.length;
    if ((!old.location && !down) || !old.length) return;
    NSUInteger offset=caret.location-old.location;
    self.selectedRange=NSMakeRange(caret.location,0);
    [self moveParagraphs:down];
    if (self.selectedRange.length) self.selectedRange=NSMakeRange(self.selectedRange.location+MIN(self.selectedRange.length,offset),0);
}
- (void)wrapRevision:(NSString *)pair {
    NSRange r=self.selectedRange; if (!r.length || pair.length!=2) return;
    NSMutableAttributedString *v=[[self.textStorage attributedSubstringFromRange:r] mutableCopy];
    [v replaceCharactersInRange:NSMakeRange(r.length,0) withString:[pair substringFromIndex:1]];
    [v replaceCharactersInRange:NSMakeRange(0,0) withString:[pair substringToIndex:1]];
    if ([self replaceRange:r with:v name:@"Wrap Selection"]) self.selectedRange=NSMakeRange(r.location+1,r.length);
}
- (NSDictionary *)captureCut {
    NSRange r=self.selectedRange;
    if (!r.length || !self.editable || r.length>100000) return nil;
    NSString *s=self.string;
    NSRange before=NSMakeRange(r.location-MIN(1000,r.location),MIN(1000,r.location));
    NSRange after=NSMakeRange(NSMaxRange(r),MIN(1000,s.length-NSMaxRange(r)));
    __block NSString *left=@"",*right=@"";
    [s enumerateSubstringsInRange:before options:NSStringEnumerationBySentences usingBlock:^(NSString *v,NSRange x,NSRange y,BOOL *end){ (void)x;(void)y;(void)end; left=v; }];
    [s enumerateSubstringsInRange:after options:NSStringEnumerationBySentences usingBlock:^(NSString *v,NSRange x,NSRange y,BOOL *end){ (void)x;(void)y; right=v; *end=YES; }];
    return @{@"before":left,@"after":right,@"text":[self.textStorage attributedSubstringFromRange:r]};
}
- (void)storeCut:(NSDictionary *)cut {
    if (!cut) return;
    if (!self.passages) self.passages=[NSMutableArray array];
    [self.passages insertObject:cut atIndex:0];
    if (self.passages.count>50) [self.passages removeLastObject];
}
- (void)restoreCut:(NSUInteger)index {
    if (index>=self.passages.count) return;
    if ([self replaceRange:self.selectedRange with:self.passages[index][@"text"] name:@"Restore Cut Passage"]) [self.passages removeObjectAtIndex:index];
}
- (void)toggleLock:(NSRange)r {
    if (!r.length || !self.editable) return;
    if ([self.textStorage attribute:revisionLock atIndex:r.location effectiveRange:nil]) [self.textStorage removeAttribute:revisionLock range:r];
    else { [self.textStorage addAttribute:revisionLock value:@YES range:r]; self.hasLocks=YES; }
    self.needsDisplay=YES; [self didChangeText];
}
- (BOOL)canReviseRanges:(NSArray<NSValue *> *)ranges {
    if (!self.hasLocks) return YES;
    if (self.undoManager.isUndoing || self.undoManager.isRedoing || !self.string.length) return YES;
    for (NSValue *value in ranges) {
        NSRange r=value.rangeValue; if (r.location>self.string.length || r.length>self.string.length-r.location) continue;
        NSRange p=[self.string paragraphRangeForRange:r]; if (!p.length) continue;
        __block BOOL blocked=NO;
        [self.textStorage enumerateAttribute:revisionLock inRange:p options:0 usingBlock:^(id v,NSRange x,BOOL *end){ (void)x; if (v) { blocked=YES; *end=YES; } }];
        if (!blocked) continue;
        if (self.window && !self.window.attachedSheet) {
            NSString *current=self.string.copy;
            BLChoice(self.window,@"Locked paragraph",@"Unlock this passage, then repeat the edit.",@"Unlock",@"Cancel",^(BOOL yes){
                if (yes && [current isEqual:self.string]) { [self.textStorage removeAttribute:revisionLock range:p]; self.needsDisplay=YES; [self didChangeText]; }
            });
        }
        return NO;
    }
    return YES;
}
- (void)drawParagraphLocks:(NSRect)rect {
    if (!self.hasLocks) return;
    NSPoint o=self.textContainerOrigin;
    NSRange glyph=[self.layoutManager glyphRangeForBoundingRect:NSOffsetRect(rect,-o.x,-o.y) inTextContainer:self.textContainer];
    NSRange visible=[self.layoutManager characterRangeForGlyphRange:glyph actualGlyphRange:nil];
    if (!visible.length) return;
    [self.textStorage enumerateAttribute:revisionLock inRange:visible options:0 usingBlock:^(id value,NSRange r,BOOL *stop){
        (void)stop; if (!value) return;
        NSUInteger g=[self.layoutManager glyphIndexForCharacterAtIndex:r.location];
        NSRect line=[self.layoutManager lineFragmentRectForGlyphAtIndex:g effectiveRange:nil];
        NSImage *img=[NSImage imageWithSystemSymbolName:@"lock" accessibilityDescription:@"Locked paragraph"];
        [img drawInRect:NSMakeRect(MAX(1,o.x+line.origin.x-19),o.y+line.origin.y,13,13) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:.65 respectFlipped:YES hints:nil];
    }];
}

- (void)resetRevisions {
    if (self.stepManager) [NSNotificationCenter.defaultCenter removeObserver:self name:NSUndoManagerWillCloseUndoGroupNotification object:self.stepManager];
    self.expansions=nil; self.steps=[NSMutableArray array]; self.passages=[NSMutableArray array];
    self.pendingRevisions=nil; self.pendingSource=nil; self.hasLocks=NO;
    self.comparisonChapter=nil; self.auditOptions=[NSMutableDictionary dictionary];
    self.stepManager=self.entryUndoManager;
    if (self.stepManager) [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(checkpointRevision:) name:NSUndoManagerWillCloseUndoGroupNotification object:self.stepManager];
}
- (void)checkpointRevision:(NSNotification *)note {
    NSUndoManager *u=note.object;
    if (u.groupingLevel>1 || self.string.length>500000 || self.hasMarkedText) return;
    if (self.lastStep && ![self.lastStep isEqualToAttributedString:self.textStorage]) {
        NSString *label=u.undoActionName;
        [self.steps insertObject:@{@"text":self.lastStep,@"title":label.length ? label : @"Typing"} atIndex:0];
        while (self.steps.count>MIN(40,3000000/MAX(1,self.string.length))) [self.steps removeLastObject];
    }
    self.lastStep=self.textStorage.copy;
}
- (void)restoreRevisions:(NSFileWrapper *)file document:(NSMutableAttributedString *)text {
    if (!file.isRegularFile) return;
    id data=[NSPropertyListSerialization propertyListWithData:file.regularFileContents options:NSPropertyListImmutable format:nil error:nil];
    if (![data isKindOfClass:NSDictionary.class]) return;
    if ([data[@"locks"] isKindOfClass:NSArray.class]) for (id value in data[@"locks"]) {
        if (![value isKindOfClass:NSString.class]) continue;
        NSRange r=NSRangeFromString(value);
        if (r.length && r.location<text.length && r.length<=text.length-r.location) {
            [text addAttribute:revisionLock value:@YES range:r]; self.hasLocks=YES;
        }
    }
    if ([data[@"settings"] isKindOfClass:NSDictionary.class]) for (NSString *k in data[@"settings"]) {
        id v=data[@"settings"][k];
        if ([v isKindOfClass:NSString.class] || [v isKindOfClass:NSNumber.class]) self.auditOptions[k]=v;
    }
    if ([data[@"cuts"] isKindOfClass:NSArray.class]) for (id v in data[@"cuts"]) {
        if (![v isKindOfClass:NSDictionary.class] || ![v[@"before"] isKindOfClass:NSString.class] ||
            ![v[@"after"] isKindOfClass:NSString.class] || ![v[@"text"] isKindOfClass:NSData.class] || self.passages.count>=50) continue;
        NSAttributedString *t=[[NSAttributedString alloc] initWithRTFD:v[@"text"] documentAttributes:NULL];
        if (t) [self.passages addObject:@{@"before":v[@"before"],@"after":v[@"after"],@"text":t}];
    }
}
- (BOOL)encodeRevisions:(NSFileWrapper *)package error:(NSError **)error {
    if (!self.auditOptions.count && !self.passages.count && !self.hasLocks) return YES;
    NSMutableArray *cuts=[NSMutableArray array],*locks=[NSMutableArray array];
    [self.textStorage enumerateAttribute:revisionLock inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(id value,NSRange r,BOOL *stop){
        (void)stop; if (value) [locks addObject:NSStringFromRange(r)];
    }];
    for (NSDictionary *cut in self.passages) {
        NSAttributedString *t=cut[@"text"];
        NSData *bytes=[t dataFromRange:NSMakeRange(0,t.length) documentAttributes:@{NSDocumentTypeDocumentAttribute:NSRTFDTextDocumentType} error:error];
        if (!bytes) return NO;
        [cuts addObject:@{@"before":cut[@"before"],@"after":cut[@"after"],@"text":bytes}];
    }
    NSData *data=[NSPropertyListSerialization dataWithPropertyList:@{@"locks":locks,@"settings":self.auditOptions ?: @{},@"cuts":cuts}
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:error];
    if (data) [package addRegularFileWithContents:data preferredFilename:@"breathless-revision.plist"];
    return data!=nil;
}
- (BOOL)queueRevision:(NSRange)range value:(NSString *)value {
    if (!range.length || NSMaxRange(range)>self.string.length || !self.editable) return NO;
    if (!self.pendingRevisions.count) { self.pendingSource=self.string.copy; self.pendingRevisions=[NSMutableArray array]; }
    if (![self.pendingSource isEqual:self.string]) return NO;
    for (NSArray *row in self.pendingRevisions) if (NSIntersectionRange([row[0] rangeValue],range).length) return NO;
    [self.pendingRevisions addObject:@[[NSValue valueWithRange:range],value]];
    return YES;
}
- (void)applyQueuedRevisions {
    if (!self.pendingRevisions.count || ![self.string isEqual:self.pendingSource] || !self.editable) return;
    NSArray *ordered=[self.pendingRevisions sortedArrayUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){
        return [a[0] rangeValue].location<[b[0] rangeValue].location ? NSOrderedAscending : NSOrderedDescending;
    }];
    NSMutableArray *ranges=[NSMutableArray array],*values=[NSMutableArray array];
    for (NSArray *row in ordered) { [ranges addObject:row[0]]; [values addObject:row[1]]; }
    [self breakUndoCoalescing];
    if (![self shouldChangeTextInRanges:ranges replacementStrings:values]) return;
    [self.textStorage beginEditing];
    for (NSArray *row in ordered.reverseObjectEnumerator) [self.textStorage replaceCharactersInRange:[row[0] rangeValue] withString:row[1]];
    [self.textStorage endEditing]; [self didChangeText]; [self.undoManager setActionName:@"Apply Revision Set"];
    self.pendingRevisions=nil; self.pendingSource=nil;
}
- (NSMenu *)revisionMenu {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    NSArray *titles=@[@"Expand Selection",@"Shrink Selection",@"Select Columns",@"Join Wrapped Prose",@"Transpose Paragraphs",@"Split Sentence…",@"Paragraph Lock",
        @"Keep Cut Passages in Document",@"Cut Passages…",@"Clear Cut Passages",@"Undo History…",@"Queue Replacement…",@"Apply Queued Replacements",@"Clear Queue"];
    for (NSInteger i=0;i<(NSInteger)titles.count;i++) {
        if (i==3 || i==7 || i==10) [menu addItem:NSMenuItem.separatorItem];
        NSMenuItem *m=[menu addItemWithTitle:titles[i] action:@selector(revisionAction:) keyEquivalent:@""];
        m.tag=i; m.target=self; m.enabled=self.editable || i<3;
        if (i<2) { m.keyEquivalent=i ? @"," : @"."; m.keyEquivalentModifierMask=NSEventModifierFlagControl|NSEventModifierFlagCommand; }
        if (i==7) m.state=[self.auditOptions[@"keepCuts"] boolValue];
        if (i==8 || i==9) m.enabled=self.passages.count>0 && self.editable;
        if (i==10) m.enabled=self.steps.count>0 && self.editable;
        if (i==12) m.enabled=self.pendingRevisions.count && [self.pendingSource isEqual:self.string] && self.editable;
        if (i==13) m.enabled=self.pendingRevisions.count>0;
    }
    NSMenu *quotes=[NSMenu new],*pairs=[NSMenu new];
    [menu addItemWithTitle:@"Convert Quotes" action:nil keyEquivalent:@""].submenu=quotes;
    [menu addItemWithTitle:@"Wrap Selection" action:nil keyEquivalent:@""].submenu=pairs;
    for (NSString *q in @[@"Straight",@"English  “ ”",@"French  « »",@"German  „ “"]) {
        NSMenuItem *m=[quotes addItemWithTitle:q action:@selector(revisionAction:) keyEquivalent:@""];
        m.target=self; m.tag=19+quotes.numberOfItems;
    }
    for (NSString *p in @[@"“”",@"‘’",@"()",@"[]",@"{}",@"«»"]) {
        NSMenuItem *m=[pairs addItemWithTitle:p action:@selector(revisionAction:) keyEquivalent:@""];
        m.target=self; m.tag=30;
        if ([p isEqual:self.auditOptions[@"pair"] ?: @"“”"]) {
            m.keyEquivalent=@"'"; m.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption;
        }
    }
    return menu;
}
- (void)revisionAction:(NSMenuItem *)m {
    NSInteger i=m.tag; NSRange r=self.selectedRange;
    if (i<2) { [self expandRevision:i==1]; return; }
    if (i==2) { NSArray *ranges=columnSelections(self.string,r); if (ranges.count) self.selectedRanges=ranges; return; }
    if (!self.editable) return;
    NSString *s=self.string.copy;
    if (i==3 || (i>=20 && i<24)) {
        if (!r.length) { BLMessage(self.window,m.title,@"Select the passage first."); return; }
        NSMutableAttributedString *a=[[self.textStorage attributedSubstringFromRange:r] mutableCopy];
        if (i==3) joinProse(a); else revisionQuotes(a,i-20);
        if (![a.string isEqual:[s substringWithRange:r]] && [self replaceRange:r with:a name:m.title]) self.selectedRange=NSMakeRange(r.location,a.length);
    } else if (i==4) [self transposeRevision];
    else if (i==5) {
        NSArray *split=[self sentenceSplitAt:r.location];
        if (!split) return;
        NSRange part=[split[0] rangeValue]; NSString *preview=[s stringByReplacingCharactersInRange:part withString:split[1]];
        BLChoice(self.window,@"Split sentence",[preview substringWithRange:[preview paragraphRangeForRange:NSMakeRange(part.location,0)]],@"Split",@"Cancel",^(BOOL yes){
            if (yes && [s isEqual:self.string]) [self insertText:split[1] replacementRange:part];
        });
    } else if (i==6) [self toggleLock:[s paragraphRangeForRange:r]];
    else if (i==7) { self.auditOptions[@"keepCuts"]=@(![self.auditOptions[@"keepCuts"] boolValue]); [self didChangeText]; }
    else if (i==8 || i==10) {
        NSArray *items=i==8 ? self.passages.copy : self.steps.copy;
        NSMutableArray *rows=[NSMutableArray array];
        for (NSDictionary *v in items) {
            NSString *body=revisionTrim([v[@"text"] string]);
            [rows addObject:i==8 ? @[body,[NSString stringWithFormat:@"%@  …  %@",v[@"before"],v[@"after"]]] : @[v[@"title"],passage(body)]];
        }
        if (rows.count) BLReviewRows(self.window,m.title,i==8 ? @"Restore at the selection without changing the clipboard." : @"Preview the text before a recent edit.",rows,i==8 ? @"Restore" : @"Preview",NO,^(NSIndexSet *chosen){
            if (![s isEqual:self.string]) return;
            NSDictionary *v=items[chosen.firstIndex];
            if (i==8) [self restoreCut:[self.passages indexOfObjectIdenticalTo:v]];
            else {
                NSAttributedString *original=self.textStorage.copy;
                BLRevisionPreview(self.window,v[@"title"],v[@"text"],^{
                    if ([original isEqualToAttributedString:self.textStorage])
                        [self replaceRange:NSMakeRange(0,s.length) with:v[@"text"] name:@"Restore Revision"];
                });
            }
        });
    } else if (i==9) { [self.passages removeAllObjects]; [self didChangeText]; }
    else if (i==11 && r.length) BLTextPrompt(self.window,m.title,@"Add a non-overlapping selection. Apply all queued changes together before editing elsewhere.",[s substringWithRange:r],^(NSString *value){
        if (![s isEqual:self.string] || ![self queueRevision:r value:value]) BLMessage(self.window,m.title,@"Selections overlap or the source changed. Clear the queue and try again.");
    });
    else if (i==12) [self applyQueuedRevisions];
    else if (i==13) { self.pendingRevisions=nil; self.pendingSource=nil; }
    else if (i==30 && r.length) { self.auditOptions[@"pair"]=m.title; [self wrapRevision:m.title]; }
}
