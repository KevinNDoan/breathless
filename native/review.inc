// One local review model across all three editors. Its serialized value travels
// with the document's version history and never enters printed or compiled text.
- (NSTextView *)discussionSource {
    if (self.isBook) return self.book.activeWriting;
    if (self.isTeX) return self.tex.discussionPath ? self.tex.source : nil;
    return self.writing.pageElementEditor ?: self.writing;
}
- (NSDictionary *)discussionRanges {
    if (self.isBook) return self.book.discussionScopes;
    NSString *key=self.isTeX ? self.tex.discussionPath : (self.writing.pageDiscussionScope ?: @"body");
    if (!key) return @{};
    return @{key:[NSValue valueWithRange:NSMakeRange(0,self.discussionSource.string.length)]};
}
- (void)updateDiscussionIcon {
    NSUInteger count=self.discussionPanel.openCount;
    self.discussionButton.emphasized=!self.discussionPanel.hidden;
    self.discussionButton.contentTintColor=self.discussionPanel.suggesting ? BLRGB(0x147A51) :
        count || !self.discussionPanel.hidden ? BLAccent() : BLRGB(0x303842);
    self.discussionButton.toolTip=count ? [NSString stringWithFormat:@"%lu open comment%@ (⌥⌘M to add)",count,count==1 ? @"" : @"s"]
        : @"Comments (⌥⌘M to add)";
    if (self.discussionPanel.suggesting)
        self.discussionButton.toolTip=[@"Suggesting · " stringByAppendingString:self.discussionButton.toolTip];
    [self.discussionButton setAccessibilityLabel:self.discussionButton.toolTip];
}
- (void)initializeDiscussions {
    BLDiscussionPanel *panel=[BLDiscussionPanel new];
    self.discussionPanel=panel;
    [self.editor addSubview:panel];
    __weak BLController *owner=self;
    self.writing.reorderText=^(NSArray<NSValue *> *ranges, NSRange dest, void (^apply)(void)){
        if (owner.discussionPanel.source==owner.discussionSource)
            [owner.discussionPanel trackReorder:ranges destination:dest perform:apply];
        else apply();
    };
    // The running header/footer has its own TextKit storage. Observe it
    // only while that editor is open, and keep its comments out of the body.
    void (^updateFormat)(void)=self.writing.formatChanged;
    self.writing.formatChanged=^{
        if (updateFormat) updateFormat();
        if (owner.rendering || owner.isTeX || owner.isBook) return;
        NSTextView *source=owner.discussionSource;
        if (owner.discussionPanel.source!=source) [owner.discussionPanel observeSource:source];
    };
    panel.pagePicture=^NSImage *(NSUInteger page){ return owner.isTeX ? [owner.tex reviewImageForPage:page] : nil; };
    panel.ranges=^NSDictionary *{ return owner.discussionRanges; };
    panel.writeReview=^(NSData *data,NSURL *url) { [owner writeLibrarySnapshot:data toURL:url package:NO]; };
    panel.reviewSources=^NSDictionary *{
        if (owner.isTeX) return owner.tex.reviewSources;
        if (!owner.isBook) return @{@"body":owner.writing.string ?: @""};
        NSMutableDictionary *texts=[NSMutableDictionary dictionary];
        for (BLPart *part in owner.book.binder.all)
            if (!part.discarded && !part.asset && part.body.length) texts[part.uid]=part.body;
        return texts;
    };
    panel.scopeOrder=^NSArray *{
        if (owner.isTeX) return owner.tex.sourceOrder;
        if (owner.isBook) return [owner.book.binder.all valueForKey:@"uid"];
        return @[@"header:first",@"header:default",@"body",@"footer:first",@"footer:default"];
    };
    panel.defaultScope=^NSString *{
        return owner.isBook ? owner.book.discussionSection : owner.isTeX ? owner.tex.discussionPath : (owner.writing.pageDiscussionScope ?: @"body");
    };
    panel.scopeName=^NSString *(NSString *scope){
        if (owner.isTeX) return [scope hasPrefix:@"deleted:"] ? [scope substringFromIndex:8] : scope;
        if (owner.isBook) return [owner.book.binder section:scope].title ?: @"Missing section";
        if ([scope hasPrefix:@"header:"]) return @"Header";
        if ([scope hasPrefix:@"footer:"]) return @"Footer";
        return nil;
    };
    panel.navigate=^BOOL(NSString *scope){
        if (owner.isBook) return [owner.book openDiscussionSection:scope];
        if (owner.isTeX) return [owner.tex openDiscussionPath:scope];
        if (![scope isEqual:@"body"]) return [owner.writing openPageDiscussionScope:scope];
        [owner.writing endPageElementEditing];
        return YES;
    };
    panel.command=^(NSString *action){
        if ([action isEqual:@"comment"]) [owner newDiscussion:nil];
        else [owner setDiscussionVisible:[action isEqual:@"open"]];
    };
    panel.change=^(NSString *json){
        if (!owner || !owner.archiveReadable || owner.trashed || !owner.editingID) return;
        if (owner.isBook) owner.book.binder.options[@"discussion"]=json;
        else if (owner.isTeX) owner.tex.discussionJSON=json;
        else owner.writing.discussionJSON=json;
        owner.pendingRichText=YES;
        [owner updateDiscussionIcon];
        [owner scheduleSave];
    };
    self.tex.reviewPanel=panel;
    self.tex.discussionAction=^(NSString *action){
        if ([action hasPrefix:@"page:"]) {
            [owner setDiscussionVisible:YES]; [owner.discussionPanel composeOnPage:[[action substringFromIndex:5] integerValue]];
        } else [owner ribbonAction:action];
    };
    self.tex.discussionScopeChanged=^(NSString *oldPath, NSString *newPath){
        if (!owner.isTeX || owner.rendering) return;
        if (oldPath) [owner.discussionPanel renameScope:oldPath to:newPath];
        else [owner.discussionPanel observeSource:owner.discussionSource];
    };
}
- (void)loadDiscussions {
    if (self.isBook) self.book.activeWriting.reorderText=self.writing.reorderText;
    NSString *json=self.isBook ? self.book.binder.options[@"discussion"] :
        self.isTeX ? self.tex.discussionJSON : self.writing.discussionJSON;
    self.discussionPanel.hidden=YES;
    [self.discussionPanel loadJSON:[json isKindOfClass:NSString.class] ? json : nil];
    [self.discussionPanel observeSource:self.discussionSource];
    [self updateDiscussionIcon];
}
- (CGFloat)layoutDiscussionWithWidth:(CGFloat)width {
    if (!self.discussionPanel || self.discussionPanel.hidden) return width;
    CGFloat side=MIN(width,MAX(300,MIN(354,round(width*.25))));
    self.discussionPanel.frame=NSMakeRect(width-side,0,side,NSHeight(self.editor.bounds));
    return width<680 ? width : width-side;
}
- (void)setDiscussionVisible:(BOOL)visible {
    if (!self.inEntry || self.discussionPanel.hidden==!visible) return;
    if (visible && self.composing) [self.editor addSubview:self.discussionPanel positioned:NSWindowAbove relativeTo:nil];
    self.discussionPanel.hidden=!visible;
    [self updateDiscussionIcon];
    [self updateLayout];
    [self.discussionPanel refresh];
    [self.editor layoutSubtreeIfNeeded];
    if (visible) BLReveal(self.discussionPanel,10,0);
    else if (self.discussionSource) [self.window makeFirstResponder:self.discussionSource];
}
- (void)toggleDiscussion:(id)sender {
    (void)sender; [self setDiscussionVisible:self.discussionPanel.hidden];
}
- (void)newDiscussion:(id)sender {
    (void)sender;
    if (!self.inEntry || !self.archiveReadable || self.trashed) return;
    [self setDiscussionVisible:YES];
    [self.discussionPanel compose];
}
