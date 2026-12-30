// A draft can be a reply, an edit or a new discussion with no posted message.
- (void)resumeDraft:(NSDictionary *)data {
    if (![data[@"text"] isKindOfClass:NSString.class] || ![data[@"thread"] isKindOfClass:NSDictionary.class]) return;
    NSMutableDictionary *thread=[data[@"thread"] mutableCopy];
    if (![thread[@"messages"] isKindOfClass:NSArray.class]) return;
    BOOL fresh=![thread[@"messages"] count];
    if (fresh) thread[@"messages"]=[NSMutableArray arrayWithObject:message(@"")];
    if (!validThread(thread)) return;
    if (fresh) [thread[@"messages"] removeAllObjects];
    for (NSMutableDictionary *t in self.threads) if ([thread[@"id"] isEqual:t[@"id"]]) thread=t;
    NSInteger i=[data[@"editing"] isKindOfClass:NSNumber.class] ? [data[@"editing"] integerValue] : -1;
    self.editing=i>=0 && (NSUInteger)i<[thread[@"messages"] count] ? thread[@"messages"][i] : nil;
    self.draft=thread; self.input.string=data[@"text"]; self.post.enabled=clean(self.input.string).length>0;
    self.draftLabel.stringValue=@"Unfinished draft";
    self.post.title=self.editing ? @"Save" : fresh ? @"Comment" : @"Reply";
}
- (NSDateFormatter *)dueFormatter {
    NSDateFormatter *f=[NSDateFormatter new]; f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; f.dateFormat=@"yyyy-MM-dd"; return f;
}
- (NSString *)dueGroup:(NSDictionary *)t {
    if (!t[@"due"] || ![t[@"task"] boolValue]) return nil;
    NSComparisonResult result=[t[@"due"] compare:[self.dueFormatter stringFromDate:NSDate.date]];
    return result==NSOrderedSame ? @"Today" : result==NSOrderedAscending ? @"Overdue" : @"Later";
}
- (NSArray *)orderedThreads {
    if (![self.filterName isEqual:@"Queue"] && !self.marginLayout && ![self.filterName isEqual:@"Tasks"]) return self.threads;
    NSArray *order=self.scopeOrder ? self.scopeOrder() : @[];
    return [self.threads sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
        if ([self.filterName isEqual:@"Tasks"]) {
            NSComparisonResult sort=[a[@"due"] ?: @"~" compare:b[@"due"] ?: @"~"];
            if (sort) return sort;
        }
        NSUInteger i=[order indexOfObject:a[@"scope"]], j=[order indexOfObject:b[@"scope"]];
        if (i!=j) return i<j ? NSOrderedAscending : NSOrderedDescending;
        return [a[@"start"] compare:b[@"start"]];
    }];
}
- (CGFloat)marginY:(NSDictionary *)t {
    NSValue *v=self.ranges()[t[@"scope"]]; NSRange r=anchor(t);
    if (!self.source.window || !v || !r.length || [t[@"lost"] boolValue] || !validRange(r,v.rangeValue.length)) return 0;
    r.location+=v.rangeValue.location;
    NSRect rect=[self.source firstRectForCharacterRange:r actualRange:NULL];
    if (NSIsEmptyRect(rect)) return 0;
    CGFloat y=NSMinY([self convertRect:[self.window convertRectFromScreen:rect] fromView:nil])-NSMinY(self.scroll.frame);
    return MIN(NSHeight(self.scroll.bounds),MAX(0,y));
}
- (void)reviewOption:(NSMenuItem *)sender {
    if ([sender.title hasPrefix:@"Align"]) {
        self.marginLayout=!self.marginLayout; [self renderCards]; return;
    }
    if ([sender.title hasPrefix:@"Track"]) {
        [self toggleSuggesting:sender]; return;
    }
    NSSavePanel *p=NSSavePanel.savePanel;
    p.nameFieldStringValue=@"Review.md"; NSString *report=self.report;
    [p beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSError *error=nil;
        if (![report writeToURL:p.URL atomically:YES encoding:NSUTF8StringEncoding error:&error]) BLMessage(self.window,@"Couldn’t save report",error.localizedDescription);
    }];
}
- (NSString *)report {
    NSMutableString *out=[NSMutableString stringWithString:@"# Review\n\n"];
    for (NSDictionary *t in self.orderedThreads) {
        [out appendFormat:@"## %@ · %@ · character %lu\n\n",self.scopeName(t[@"scope"]) ?: t[@"scope"],[t[@"resolved"] boolValue] ? @"Resolved" : @"Open",anchor(t).location+1];
        if (t[@"due"]) [out appendFormat:@"Due %@\n\n",t[@"due"]];
        if ([t[@"lost"] boolValue]) [out appendString:@"Unlinked passage\n\n"];
        [out appendFormat:@"> %@\n\n",compact(t[@"quote"])];
        for (NSDictionary *link in t[@"links"]) [out appendFormat:@"Also linked in %@\n\n> %@\n\n",self.scopeName(link[@"scope"]) ?: link[@"scope"],compact(link[@"quote"])];
        for (NSDictionary *m in t[@"messages"]) [out appendFormat:@"%@  %@%@\n\n",[NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:[m[@"date"] doubleValue]] dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle],m[@"text"],m[@"reaction"] ?: @""];
        if (t[@"was"]) [out appendFormat:@"Proposed edit\n\n> %@\n\n",compact(t[@"proposedText"] ?: t[@"expected"] ?: t[@"quote"])];
        if (t[@"proposal"]) [out appendFormat:@"Suggestion\n\n> %@\n\n",compact(t[@"proposal"])];
        if (t[@"after"]) [out appendFormat:@"At resolution\n\n> %@\n\n",compact(t[@"after"])];
    }
    return out;
}
- (void)resetSuggestionSource {
    self.lastText=self.tracking ? self.source.string : nil;
    self.richSource=self.tracking && self.source.richText ?
        [[NSMutableAttributedString alloc] initWithAttributedString:self.source.textStorage] : nil;
}
- (void)keepOriginal:(NSAttributedString *)run thread:(NSMutableDictionary *)t {
    if (!run.length || ![run.string isEqual:t[@"was"]]) return;
    NSData *data=[run RTFFromRange:NSMakeRange(0,run.length) documentAttributes:@{}];
    if (data.length && data.length<1024*1024) t[@"oldRTF"]=[data base64EncodedStringWithOptions:0];
}
- (NSAttributedString *)originalRun:(NSDictionary *)t {
    if (![t[@"oldRTF"] length] || [t[@"oldRTF"] length]>1400000) return nil;
    NSData *data=[[NSData alloc] initWithBase64EncodedString:t[@"oldRTF"] options:0];
    NSAttributedString *run=data ? [[NSAttributedString alloc] initWithRTF:data documentAttributes:NULL] : nil;
    return [run.string isEqual:t[@"was"]] ? run : nil;
}
- (BOOL)recordEdit:(NSRange)edited old:(NSString *)prior current:(NSString *)now delta:(NSInteger)delta
            blocks:(NSDictionary *)blocks previous:(NSDictionary *)previous formatted:(NSAttributedString *)run {
    NSRange old=NSMakeRange(edited.location,(NSInteger)edited.length-delta);
    if (!validRange(old,prior.length) || !self.source.editable || self.source.hasMarkedText || old.length>50000 || edited.length>50000) return NO;
    NSString *was=[prior substringWithRange:old], *newText=[now substringWithRange:edited];
    if ([was isEqual:newText] || [was containsString:@"\uFFFC"] || [newText containsString:@"\uFFFC"]) return NO;
    for (NSString *scope in blocks) {
        NSRange block=[blocks[scope] rangeValue];
        if (!validRange(block,now.length) || edited.location<block.location || NSMaxRange(edited)>NSMaxRange(block)) continue;
        NSString *text=[now substringWithRange:block]; edited.location-=block.location; old.location=edited.location;
        NSTimeInterval time=NSProcessInfo.processInfo.systemUptime;
        NSMutableDictionary *t=self.latestEdit; NSRange last=anchor(previous);
        BOOL active=t && [self.threads containsObject:t] && ![previous[@"resolved"] boolValue] && ![previous[@"lost"] boolValue] &&
            [scope isEqual:previous[@"scope"]] && [previous[@"expected"] isEqual:previous[@"quote"]];
        BOOL recent=active && time-self.lastChange<3;
        if (active && old.location>=last.location && NSMaxRange(old)<=NSMaxRange(last) &&
            (recent || old.length || (old.location>last.location && old.location<NSMaxRange(last)))) {
            // Typing over or backspacing a pending insertion revises that
            // proposal. It must not create a suggestion to delete a suggestion.
            edited=NSMakeRange(last.location,(NSInteger)last.length+delta);
        } else if (recent && !last.length && !edited.length &&
                   (NSMaxRange(old)==last.location || old.location==last.location)) {
            BOOL backwards=NSMaxRange(old)==last.location;
            NSAttributedString *removed=[self originalRun:previous];
            was=backwards ? [was stringByAppendingString:t[@"was"]] : [t[@"was"] stringByAppendingString:was];
            t[@"was"]=t[@"original"]=was;
            if (removed && run) {
                NSMutableAttributedString *whole=removed.mutableCopy;
                [whole insertAttributedString:run atIndex:backwards ? 0 : whole.length];
                [self keepOriginal:whole thread:t];
            }
            t[@"messages"][0][@"text"]=[@"Original text\n" stringByAppendingString:was];
        } else {
            t=[@{@"id":NSUUID.UUID.UUIDString,@"original":was,@"was":was,@"messages":[NSMutableArray arrayWithObject:message(was.length ? [@"Original text\n" stringByAppendingString:was] : @"Inserted text")]} mutableCopy];
            [self keepOriginal:run thread:t];
            [self.threads insertObject:t atIndex:0];
        }
        attach(t,scope,text,edited);
        t[@"expected"]=t[@"quote"]; t[@"proposedText"]=t[@"quote"]; self.latestEdit=t; self.lastChange=time; self.needsCards=YES;
        if ([t[@"quote"] isEqual:t[@"was"]]) {
            if ([t[@"messages"] count]==1 && self.draft!=t) [self.threads removeObjectIdenticalTo:t];
            else { t[@"resolved"]=@YES; t[@"after"]=t[@"quote"]; }
            if (self.selected==t) self.selected=nil;
            self.latestEdit=nil;
        }
        return YES;
    }
    return NO;
}
- (void)replacePassage:(NSMutableDictionary *)t with:(NSString *)value {
    if (self.locked || [t[@"lost"] boolValue] || [t[@"resolved"] boolValue] || ![self.threads containsObject:t]) return;
    NSValue *v=self.ranges()[t[@"scope"]];
    if (!v && self.navigate(t[@"scope"])) v=self.ranges()[t[@"scope"]];
    NSRange r=anchor(t);
    if (v && self.source.editable && validRange(r,v.rangeValue.length)) {
        r.location+=v.rangeValue.location;
        if (validRange(r,self.source.string.length) && [[self.source.string substringWithRange:r] isEqual:t[@"expected"] ?: t[@"quote"]]) {
            NSString *before=self.source.string.copy;
            [self separateReviewAction];
            self.reviewing=YES;
            @try {
                NSAttributedString *original=self.source.richText && [value isEqual:t[@"was"]] ? [self originalRun:t] : nil;
                if (original) {
                    if (![self.source shouldChangeTextInRange:r replacementString:value]) return;
                    [self.source.textStorage replaceCharactersInRange:r withAttributedString:original];
                    self.source.selectedRange=NSMakeRange(r.location+value.length,0);
                    [self.source didChangeText];
                } else [self.source insertText:value replacementRange:r];
                if (![self.source.string isEqual:[before stringByReplacingCharactersInRange:r withString:value]]) return;
                t[@"quote"]=value; t[@"length"]=@(value.length); t[@"lost"]=@NO;
                [self resolve:t];
            } @finally { self.reviewing=NO; [self.source breakUndoCoalescing]; self.typingReview=nil; }
            return;
        }
    }
    BLMessage(self.window,@"The passage has changed",@"Review the current text before making a new suggestion.");
}
#import "passageproof.inc"
// Keep all three snapshots independent. Reverting or subsequently editing
// the live quote must not erase a proposed change from the review history.
- (NSArray<NSString *> *)decisionTexts:(NSDictionary *)t {
    NSString *result=[t[@"resolved"] boolValue] ? t[@"after"] : nil;
    return @[t[@"was"],t[@"proposedText"] ?: t[@"expected"] ?: t[@"quote"],result ?: t[@"quote"]];
}
- (BOOL)handleReview:(NSString *)key thread:(NSMutableDictionary *)t {
    if (t[@"was"] && ([key isEqual:@"compare"] || [key isEqual:@"decision"])) {
        BOOL closed=[t[@"resolved"] boolValue];
        BOOL decide=[key isEqual:@"decision"] && !closed && !self.locked && ![t[@"lost"] boolValue];
        NSArray *values=[self decisionTexts:t];
        NSArray *labels=@[@"Original",@"Proposed",closed ? @"Text kept" : @"If accepted"];
        if (!decide) [self compare:values labels:labels title:@"Compare edit" action:nil apply:nil];
        else [self compare:values labels:labels title:@"Review edit" action:@"Accept" apply:^{
            if ([self.threads containsObject:t] && ![t[@"resolved"] boolValue] && ![t[@"lost"] boolValue] &&
                [values isEqual:[self decisionTexts:t]]) [self resolve:t];
        } reject:^{
            if ([values isEqual:[self decisionTexts:t]]) [self replacePassage:t with:t[@"was"]];
        }];
        return YES;
    }
    if ([key isEqual:@"area"]) [self inspectArea:t editing:YES];
    else if ([key isEqual:@"due"]) {
        BLDatePrompt(self.window,@"Task due date",@"Set date",self.dueFormatter,t[@"due"] ?: [self.dueFormatter stringFromDate:NSDate.date],^(NSString *date){
            t[@"task"]=@YES; t[@"due"]=date; [self save];
        });
    } else if ([key isEqual:@"undue"]) { [t removeObjectForKey:@"due"]; [self save]; }
    else if ([key isEqual:@"link"]) {
        NSMutableDictionary *link=[@{@"id":NSUUID.UUID.UUIDString} mutableCopy]; [self updateSourceAnchor:link];
        if (!t[@"links"]) t[@"links"]=[NSMutableArray array];
        [t[@"links"] addObject:link]; [self save];
    } else if ([key isEqual:@"cycle"]) {
        NSArray *links=[@[t] arrayByAddingObjectsFromArray:t[@"links"]];
        NSUInteger next=([t[@"cursor"] unsignedIntegerValue]+1)%links.count; t[@"cursor"]=@(next);
        [self showThread:links[next] jump:YES]; self.selected=t; [self refresh];
    } else if ([key isEqual:@"compare"]) {
        NSMutableArray *labels=[@[@"Original",@"Current"] mutableCopy];
        NSMutableArray *texts=[@[t[@"original"] ?: t[@"quote"],t[@"quote"]] mutableCopy];
        if (t[@"after"]) { [labels addObject:@"At resolution"]; [texts addObject:t[@"after"]]; }
        [self compare:texts labels:labels title:@"Compare passages" action:nil apply:nil];
    } else if ([key isEqual:@"suggest"]) {
        BLTextPrompt(self.window,@"Suggest replacement",@"The original stays in place until you accept the change in Comments.",t[@"proposal"] ?: t[@"quote"],^(NSString *v){
            if (![self.threads containsObject:t] || [t[@"resolved"] boolValue] || [v isEqual:t[@"quote"]]) return;
            t[@"proposal"]=v; t[@"expected"]=t[@"quote"];
            [t[@"messages"] addObject:message([@"Suggested text\n" stringByAppendingString:v])]; [self save];
        });
    } else if ([key isEqual:@"apply"] || [key isEqual:@"reject"]) {
        BOOL revert=[key isEqual:@"reject"]; NSString *value=revert ? t[@"was"] : t[@"proposal"];
        [self compare:@[t[@"quote"],value] labels:@[@"Current",revert ? @"Original" : @"Suggested"] title:revert ? @"Reject this edit?" : @"Apply suggestion?"
                 action:revert ? @"Revert" : @"Apply" apply:^{ [self replacePassage:t with:value]; }];
    } else return NO;
    return YES;
}

- (void)composeOnPage:(NSUInteger)page {
    if (self.locked || !self.pagePicture || self.draft) return;
    BLMarkReviewArea(self.window,self.pagePicture(page),nil,^(NSString *area){
        NSMutableDictionary *t=[@{@"id":NSUUID.UUID.UUIDString,@"messages":[NSMutableArray array],@"area":area,@"pdfPage":@(page)} mutableCopy];
        attach(t,[NSString stringWithFormat:@"pdf:%lu",page],@"",NSMakeRange(0,0)); [self begin:t editing:nil];
        self.draftLabel.stringValue=[NSString stringWithFormat:@"PDF page %lu · Marked area",page];
    });
}
- (void)inspectArea:(NSMutableDictionary *)t editing:(BOOL)editing {
    NSImage *image=nil;
    if (t[@"pdfPage"] && self.pagePicture) image=self.pagePicture([t[@"pdfPage"] unsignedIntegerValue]);
    else {
        NSValue *v=self.ranges()[t[@"scope"]];
        if (!v && self.navigate(t[@"scope"])) v=self.ranges()[t[@"scope"]];
        NSRange r=anchor(t);
        if (v && r.length && validRange(r,v.rangeValue.length)) {
            r.location+=v.rangeValue.location;
            if (r.location>=self.source.string.length) return;
            NSTextAttachment *a=[self.source.textStorage attribute:NSAttachmentAttributeName atIndex:r.location effectiveRange:NULL];
            image=a.image ?: (a.fileWrapper.isRegularFile ? [[NSImage alloc] initWithData:a.fileWrapper.regularFileContents] : nil);
            [self.source scrollRangeToVisible:r];
        }
    }
    void (^save)(NSString *)=^(NSString *area){ t[@"area"]=area; [self save]; };
    BLMarkReviewArea(self.window,image,t[@"area"],editing ? save : nil);
}
