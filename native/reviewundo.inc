// The same undo manager owns the passage and its discussion. A draft has
// its own text undo stack and view preferences don't belong in this history.
- (NSData *)reviewSnapshot {
    return [NSJSONSerialization dataWithJSONObject:@{@"threads":self.threads,@"round":self.round}
        options:NSJSONWritingSortedKeys error:NULL];
}
- (void)separateReviewAction {
    [self.source breakUndoCoalescing];
    self.typingReview=nil;
    NSUndoManager *manager=self.source.undoManager;
    if (manager.groupsByEvent && manager.groupingLevel==1 && !manager.isUndoing && !manager.isRedoing) {
        [manager endUndoGrouping];
        [manager beginUndoGrouping];
    }
}
- (void)restoreReview:(NSArray *)change {
    if (![change[2] isEqual:self.reviewSession]) return;
    NSUndoManager *manager=self.source.undoManager;
    [[manager prepareWithInvocationTarget:self] restoreReview:change];
    // TextKit can run before or after our invocation. Reconcile the model
    // only when all text and anchor edits in this undo group have finished.
    if (!self.pendingReviews) self.pendingReviews=[NSMutableArray array];
    [self.pendingReviews addObject:@[change[manager.isUndoing ? 1 : 0],change[manager.isUndoing ? 0 : 1]]];
}
- (void)checkpointReview:(NSString *)title withText:(BOOL)withText {
    NSData *old=self.reviewBaseline, *now=self.reviewSnapshot;
    self.reviewBaseline=now;
    NSUndoManager *manager=self.source.undoManager;
    if (!title || !old || !now || [old isEqual:now] || self.locked || manager.isUndoing ||
        manager.isRedoing || !manager.undoRegistrationEnabled) return;
    // While typing, AppKit extends its previous undo item without opening
    // another group. Extend the matching discussion item with it.
    if (withText && !manager.groupingLevel && self.source.isCoalescingUndo && self.typingReview) {
        self.typingReview[1]=now;
        return;
    }
    if (!withText) [self separateReviewAction];
    if (!manager.groupingLevel && !manager.groupsByEvent) return;
    NSMutableArray *change=[@[old,now,self.reviewSession] mutableCopy];
    [[manager prepareWithInvocationTarget:self] restoreReview:change];
    [manager setActionName:title];
    self.typingReview=withText && self.source.isCoalescingUndo ? change : nil;
}
- (void)finishReviewChanges {
    self.typingReview=nil;
    self.latestEdit=nil;
    // A project can have different undo managers in different scenes. Apply
    // only threads touched by this action, leaving other scenes intact.
    for (NSArray *pair in self.pendingReviews) {
        NSDictionary *from=[NSJSONSerialization JSONObjectWithData:pair[0] options:0 error:NULL];
        NSDictionary *to=[NSJSONSerialization JSONObjectWithData:pair[1] options:NSJSONReadingMutableContainers error:NULL];
        if (![from[@"round"] isEqual:to[@"round"]]) self.round=to[@"round"];
        NSMutableDictionary *old=[NSMutableDictionary dictionary];
        for (NSDictionary *t in from[@"threads"]) old[t[@"id"]]=t;
        NSUInteger index=0;
        for (NSMutableDictionary *t in to[@"threads"]) {
            NSString *key=t[@"id"];
            if (![old[key] isEqual:t]) {
                NSUInteger i=[self.threads indexOfObjectPassingTest:^BOOL(NSDictionary *row, NSUInteger n, BOOL *stop){
                    (void)n; (void)stop; return [row[@"id"] isEqual:key];
                }];
                if (i==NSNotFound) [self.threads insertObject:t atIndex:MIN(index,self.threads.count)];
                else {
                    NSMutableDictionary *existing=self.threads[i];
                    NSUInteger edit=existing==self.draft && self.editing ? [existing[@"messages"] indexOfObjectIdenticalTo:self.editing] : NSNotFound;
                    // The selected card, reply field and its menu can still
                    // refer to a live message. Preserve its object identity.
                    NSMutableArray *messages=t[@"messages"];
                    for (NSUInteger j=0;j<MIN(messages.count,[existing[@"messages"] count]);j++) {
                        NSMutableDictionary *live=existing[@"messages"][j];
                        if (![live[@"date"] isEqual:messages[j][@"date"]]) continue;
                        [live setDictionary:messages[j]];
                        messages[j]=live;
                    }
                    [existing setDictionary:t];
                    if (edit!=NSNotFound) self.editing=edit<[t[@"messages"] count] ? t[@"messages"][edit] : nil;
                }
            }
            [old removeObjectForKey:key];
            index++;
        }
        for (NSMutableDictionary *t in self.threads.copy) if (old[t[@"id"]]) {
            if (self.selected==t) self.selected=nil;
            [self.threads removeObjectIdenticalTo:t];
        }
    }
    self.pendingReviews=nil;
}
- (void)saveReview:(NSString *)title withText:(BOOL)withText {
    [self checkpointReview:title withText:withText];
    if (self.change) self.change(self.encoded);
    [self refresh];
}
