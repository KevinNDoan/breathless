// A session keeps counters and one previous text value in memory. Persist
// aggregate numbers only when the writer explicitly saves the summary.
- (void)quietSignal:(NSString *)message {
    if (!self.window || !self.inEntry) return;
    [self.hintTimer invalidate]; [self.sessionHint removeFromSuperview];
    NSTextField *v=[NSTextField labelWithString:message]; v.font=[NSFont systemFontOfSize:12*BLInterfaceScale()];
    v.alignment=NSTextAlignmentCenter; v.textColor=BLPrimaryForeground(); v.wantsLayer=YES;
    v.layer.backgroundColor=[BLPrimary() colorWithAlphaComponent:.91].CGColor; v.layer.cornerRadius=11;
    CGFloat width=MIN(NSWidth(self.editor.bounds)-20,MAX(180,v.intrinsicContentSize.width+30));
    v.frame=NSMakeRect(MAX(5,(NSWidth(self.editor.bounds)-width)/2),MAX(0,NSHeight(self.editor.bounds)-53),width,26);
    [self.editor addSubview:v]; self.sessionHint=v;
    BLReveal(v,0,4);
    NSAccessibilityPostNotificationWithUserInfo(self.window,NSAccessibilityAnnouncementRequestedNotification,
        @{NSAccessibilityAnnouncementKey:message,NSAccessibilityPriorityKey:@(NSAccessibilityPriorityMedium)});
    self.hintTimer=[NSTimer scheduledTimerWithTimeInterval:3.2 repeats:NO block:^(NSTimer *timer){ (void)timer; [v removeFromSuperview]; }];
}
- (void)feedback:(NSString *)event {
    if (![self.libraryPreferences[event] boolValue]) return;
    NSSoundName name=[event isEqual:@"saveChime"] ? @"Tink" : [event isEqual:@"failChime"] ? @"Basso" : @"Pop";
    self.feedbackSound=[[NSSound soundNamed:name] copy];
    self.feedbackSound.volume=self.libraryPreferences[@"chimeVolume"] ? [self.libraryPreferences[@"chimeVolume"] floatValue] : .28;
    if (self.feedbackSound.volume>0) [self.feedbackSound play];
}
- (void)beginClock:(NSTimeInterval)seconds {
    [self.writingClock invalidate];
    self.sessionEnd=[NSDate dateWithTimeIntervalSinceNow:seconds];
    __weak BLController *owner=self;
    self.writingClock=[NSTimer timerWithTimeInterval:seconds repeats:NO block:^(NSTimer *timer){
        BLController *c=owner;
        if (!c || c.writingClock!=timer) return;
        c.writingClock=nil; c.sessionEnd=nil;
        if (c.onBreak) { c.onBreak=NO; [c quietSignal:@"Break finished"]; }
        else if ([c.libraryPreferences[@"addBreak"] boolValue]) { c.onBreak=YES; [c quietSignal:@"Writing complete  ·  Five-minute break"]; [c beginClock:300]; }
        else [c quietSignal:@"Writing time complete"];
    }];
    [NSRunLoop.mainRunLoop addTimer:self.writingClock forMode:NSRunLoopCommonModes];
}
- (NSString *)sessionIdentifier {
    NSString *scope=self.isBook ? self.book.discussionSection : self.isTeX ? self.tex.discussionPath : self.writing.pageDiscussionScope;
    return [NSString stringWithFormat:@"%llu/%@",self.editingID,scope ?: @"body"];
}
- (void)startSession:(NSTimeInterval)seconds {
    self.sessionStart=NSDate.date; self.onBreak=NO; self.sessionAdded=self.sessionRemoved=0;
    self.sessionLocations=[NSMutableSet set]; self.revisited=[NSMutableSet set]; self.lastLocation=nil;
    self.sessionView=self.discussionSource; self.sessionPrevious=self.sessionView.string.copy; self.sessionScope=self.sessionIdentifier;
    [self beginClock:seconds];
}
static NSArray *changedWords(NSString *text) {
    NSMutableArray *words=[NSMutableArray array];
    [text enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByWords usingBlock:^(NSString *word,NSRange range,NSRange all,BOOL *stop){
        (void)range; (void)all; (void)stop;
        [words addObject:word];
    }];
    return words;
}
- (void)recordWritingChange:(NSNotification *)note {
    if (!self.sessionStart || self.onBreak || !self.inEntry || self.rendering) return;
    NSTextView *view=self.discussionSource;
    if (note.object!=view) return;
    NSString *now=view.string,*prior=self.sessionPrevious;
    if (view==self.sessionView && [self.sessionScope isEqual:self.sessionIdentifier] && prior) {
        NSUInteger i=0,n=now.length,p=prior.length;
        while (i<n && i<p && [now characterAtIndex:i]==[prior characterAtIndex:i]) i++;
        while (n>i && p>i && [now characterAtIndex:n-1]==[prior characterAtIndex:p-1]) { n--; p--; }
        BOOL replacement=p>i && n>i;
        // Count the changed words, including a partially typed word's edges.
        while (i && [NSCharacterSet.letterCharacterSet characterIsMember:[now characterAtIndex:i-1]]) i--;
        while (n<now.length && [NSCharacterSet.letterCharacterSet characterIsMember:[now characterAtIndex:n]]) { n++;p++; }
        NSString *before=[prior substringWithRange:NSMakeRange(i,p-i)], *after=[now substringWithRange:NSMakeRange(i,n-i)];
        if (replacement) {
            // Count both sides of a substitution. Bound work on very large
            // pasted blocks and avoid diffing the entire document per key.
            if (before.length+after.length<4096) {
                NSOrderedCollectionDifference *diff=[changedWords(after) differenceFromArray:changedWords(before)];
                self.sessionAdded+=diff.insertions.count;
                self.sessionRemoved+=diff.removals.count;
            } else {
                self.sessionAdded+=BLTextCount(after,0);
                self.sessionRemoved+=BLTextCount(before,0);
            }
        } else {
            NSInteger delta=(NSInteger)BLTextCount(after,0)-(NSInteger)BLTextCount(before,0);
            self.sessionAdded+=MAX(0,delta); self.sessionRemoved+=MAX(0,-delta);
        }
    }
    self.sessionScope=self.sessionIdentifier; self.sessionPrevious=now.copy; self.sessionView=view;
}
- (void)sessionSelection:(NSNotification *)note {
    if (!self.inEntry || self.rendering || (!self.sessionStart && ![self.libraryPreferences[@"braille"] boolValue])) return;
    NSTextView *v=self.discussionSource;
    if (v!=note.object || !v.string.length || v.selectedRange.location>v.string.length) return;
    NSString *scope=self.sessionIdentifier;
    NSRange p=[v.string paragraphRangeForRange:NSMakeRange(v.selectedRange.location,0)];
    if (self.sessionStart && !self.onBreak) {
        if (v!=self.sessionView || ![self.sessionScope isEqual:scope]) { self.sessionScope=scope; self.sessionPrevious=v.string.copy; self.sessionView=v; }
        NSString *key=[scope stringByAppendingFormat:@"/%lu",p.location];
        if (![self.lastLocation isEqual:key]) {
            if ([self.sessionLocations containsObject:key]) [self.revisited addObject:key];
            [self.sessionLocations addObject:key]; self.lastLocation=key;
        }
    }
    if (![self.libraryPreferences[@"braille"] boolValue]) return;
    NSUInteger index=MIN(v.string.length-1,v.selectedRange.location);
    NSDictionary *attrs=[v.textStorage attributesAtIndex:index effectiveRange:NULL];
    NSParagraphStyle *style=attrs[NSParagraphStyleAttributeName];
    NSMutableArray *parts=[NSMutableArray array];
    if (self.isBook) [parts addObject:[self.book.binder section:self.book.discussionSection].title ?: @"Scene"];
    if (style.textBlocks.count) [parts addObject:@"Table"];
    NSUInteger level=style.textLists.count;
    id list=p.location<v.string.length ? [v.textStorage attribute:@"BLList" atIndex:p.location effectiveRange:nil] : nil;
    if ([list isKindOfClass:NSDictionary.class] && [list[@"depth"] isKindOfClass:NSNumber.class]) level=[list[@"depth"] unsignedIntegerValue]+1;
    if (level) [parts addObject:[NSString stringWithFormat:@"List level %lu",level]];
    NSString *status=[parts componentsJoinedByString:@", "];
    if (![status isEqual:self.lastAnnouncement] && status.length)
        NSAccessibilityPostNotificationWithUserInfo(v,NSAccessibilityAnnouncementRequestedNotification,@{NSAccessibilityAnnouncementKey:status,NSAccessibilityPriorityKey:@(NSAccessibilityPriorityMedium)});
    self.lastAnnouncement=status;
}
- (NSString *)sessionSummary {
    return [NSString stringWithFormat:@"%.0f min · %ld words added · %ld removed · %lu passages revisited",
        MAX(0,-self.sessionStart.timeIntervalSinceNow/60),self.sessionAdded,self.sessionRemoved,self.revisited.count];
}
- (void)resetSession {
    [self.writingClock invalidate]; self.writingClock=nil; self.sessionStart=self.sessionEnd=nil;
    self.sessionScope=self.sessionPrevious=self.lastLocation=nil; self.sessionView=nil; self.onBreak=NO;
    self.sessionLocations=self.revisited=nil; self.hideProgress=NO; [self updateLayout];
}
- (void)timerChoice:(NSMenuItem *)i {
    if (!i.tag) {
        if (!self.sessionStart) { [self startSession:1500]; [self quietSignal:@"Writing session started"]; }
        else {
            NSString *summary=self.sessionSummary;
            BLChoice(self.window,@"Session summary",summary,@"Save & end",@"End",^(BOOL keep){
                if (keep) {
                    NSMutableArray *history=[self.libraryPreferences[@"sessionLog"] mutableCopy] ?: [NSMutableArray array];
                    [history insertObject:@[summary,NSDate.date.description] atIndex:0];
                    if (history.count>100) [history removeLastObject];
                    self.libraryPreferences[@"sessionLog"]=history; [self saveLibraryPreferences];
                }
                [self resetSession];
            });
        }
    } else if (i.tag==1) {
        if (!self.sessionStart) [self startSession:300];
        else { self.onBreak=NO; self.sessionPrevious=self.discussionSource.string.copy; [self beginClock:300+MAX(0,self.sessionEnd.timeIntervalSinceNow)]; }
        [self quietSignal:@"Five minutes added"];
    } else if (i.tag==2) {
        self.hideProgress=!self.hideProgress; [self updateLayout];
    } else if (i.tag==3) {
        BLReviewRows(self.window,@"Saved sessions",@"Only summaries you chose to save appear here.",self.libraryPreferences[@"sessionLog"] ?: @[],nil,NO,nil);
    } else if (i.tag==4) {
        BLTextPrompt(self.window,@"Writing timer",@"Set the length in minutes, from 1 to 480.",@"25",^(NSString *v){
            if (v.integerValue>0 && v.integerValue<=480) { [self startSession:v.integerValue*60]; [self quietSignal:@"Writing session started"]; }
        });
    } else if (i.tag==5) {
        [self.libraryPreferences removeObjectForKey:@"sessionLog"]; [self saveLibraryPreferences];
    }
}
- (NSMenu *)sessionMenu {
    NSMenu *m=[NSMenu new]; m.autoenablesItems=NO;
    if (self.sessionEnd && !self.hideProgress) {
        [m addItemWithTitle:[NSString stringWithFormat:@"%@  ·  %.0f min left",self.onBreak ? @"Break" : @"Writing",ceil(MAX(0,self.sessionEnd.timeIntervalSinceNow)/60)] action:nil keyEquivalent:@""].enabled=NO;
    }
    NSArray *titles=@[self.sessionStart ? @"End session…" : @"Start writing · 25 min",@"Add five minutes",@"Hide progress for this session",@"Saved summaries…",@"Set a timer…",@"Clear saved summaries…"];
    for (NSInteger n=0;n<6;n++) {
        NSMenuItem *item=[m addItemWithTitle:titles[n] action:@selector(timerChoice:) keyEquivalent:n==0 ? @"t" : n==1 ? @"e" : @""];
        item.tag=n; item.target=self;
        if (n<2) item.keyEquivalentModifierMask=NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagCommand;
        if (n==2) item.state=self.hideProgress;
        if (n==4) item.enabled=!self.sessionStart;
        if (n==5) { item.enabled=[self.libraryPreferences[@"sessionLog"] count]>0; item.action=@selector(clearSessionLog:); }
    }
    NSMenuItem *rest=[m addItemWithTitle:@"Five-minute break at the end" action:@selector(toggleWorkspaceOption:) keyEquivalent:@""];
    rest.target=self; rest.representedObject=@"addBreak"; rest.state=[self.libraryPreferences[@"addBreak"] boolValue];
    return m;
}
- (void)clearSessionLog:(NSMenuItem *)m {
    BLConfirmDeletion(self.window,@"Clear saved summaries?",@"The current session and documents stay intact.",@"Clear",^{ [self timerChoice:m]; });
}
