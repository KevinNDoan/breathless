// Represent a contiguous edit by its unchanged prefix and suffix. Enumerate
// composed characters so the markings never divide a user-perceived symbol.
static NSRange BLChangedPassage(NSString *s,NSString *other) {
    NSUInteger prefix=[s commonPrefixWithString:other options:NSLiteralSearch].length;
    NSUInteger end=s.length,otherEnd=other.length;
    if (prefix<end) prefix=[s rangeOfComposedCharacterSequenceAtIndex:prefix].location;
    while (end>prefix && otherEnd>prefix) {
        NSRange a=[s rangeOfComposedCharacterSequenceAtIndex:end-1],b=[other rangeOfComposedCharacterSequenceAtIndex:otherEnd-1];
        if (a.location<prefix || b.location<prefix || ![[s substringWithRange:a] isEqual:[other substringWithRange:b]]) break;
        end=a.location; otherEnd=b.location;
    }
    return NSMakeRange(prefix,end-prefix);
}
- (void)closeComparison:(NSButton *)sender {
    [sender.window.sheetParent endSheet:sender.window returnCode:sender.tag];
}
- (void)compare:(NSArray<NSString *> *)values labels:(NSArray<NSString *> *)labels title:(NSString *)title
         action:(NSString *)action apply:(void (^)(void))apply {
    [self compare:values labels:labels title:title action:action apply:apply reject:nil];
}
- (void)compare:(NSArray<NSString *> *)values labels:(NSArray<NSString *> *)labels title:(NSString *)title
         action:(NSString *)action apply:(void (^)(void))apply reject:(void (^)(void))reject {
    if (!self.window || self.window.attachedSheet) return;
    CGFloat w=MIN(values.count==2 ? 800 : 1040,NSWidth(self.window.frame)-22);
    CGFloat h=MIN(410,NSHeight(self.window.frame)-76);
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.title=title; sheet.backgroundColor=sidebarColor();
    CGFloat col=floor((w-36-10*(values.count-1))/values.count);
    for (NSUInteger i=0;i<values.count;i++) {
        CGFloat x=18+i*(col+10);
        NSTextField *label=[NSTextField labelWithString:labels[i]];
        label.frame=NSMakeRect(x,h-38,col,21); label.textColor=muted();
        [sheet.contentView addSubview:label];
        NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(x,62,col,h-106)];
        scroll.wantsLayer=YES; scroll.layer.cornerRadius=9; scroll.layer.borderWidth=1; scroll.layer.borderColor=lineColor().CGColor;
        scroll.hasVerticalScroller=YES;
        BLReviewInput *text=[[BLReviewInput alloc] initWithFrame:NSMakeRect(0,0,col,NSHeight(scroll.bounds))];
        text.autoresizingMask=NSViewWidthSizable; text.verticallyResizable=YES;
        text.maxSize=NSMakeSize(col,CGFLOAT_MAX); text.textContainer.widthTracksTextView=YES;
        text.textContainerInset=NSMakeSize(9,12); text.editable=NO; text.selectable=YES;
        text.font=[NSFont systemFontOfSize:14]; text.textColor=values[i].length ? ink() : muted();
        text.string=values[i].length ? values[i] : @"(Empty)";
        [text setAccessibilityLabel:labels[i]];
        scroll.documentView=text; [sheet.contentView addSubview:scroll];
        NSRange diff=BLChangedPassage(values[i],values[i ? 0 : 1]);
        if (diff.length) {
            [text.textStorage addAttribute:NSBackgroundColorAttributeName value:BLRGB(i ? 0xD9F3E5 : 0xFCE3D9) range:diff];
            [text scrollRangeToVisible:NSMakeRange(diff.location,1)];
        }
    }
    NSButton *done=BLActionButton(action ?: @"Done",self,@selector(closeComparison:),YES);
    done.frame=NSMakeRect(w-128,15,110,32); done.tag=NSModalResponseOK; done.keyEquivalent=@"\r";
    [sheet.contentView addSubview:done];
    if (action) {
        NSButton *cancel=BLActionButton(@"Cancel",self,@selector(closeComparison:),NO);
        cancel.frame=NSMakeRect(w-228,15,90,32); cancel.tag=NSModalResponseCancel; cancel.keyEquivalent=@"\e";
        [sheet.contentView addSubview:cancel];
    }
    const NSModalResponse rejectResponse=2;
    if (reject) {
        NSButton *revert=BLActionButton(@"Reject",self,@selector(closeComparison:),NO);
        revert.frame=NSMakeRect(18,15,88,32); revert.tag=rejectResponse;
        [sheet.contentView addSubview:revert];
    }
    [self.window beginSheet:sheet completionHandler:^(NSModalResponse r){
        if (apply && r==NSModalResponseOK) apply();
        else if (reject && r==rejectResponse) reject();
    }];
}
