- (BOOL)suggesting { return self.tracking; }
- (void)toggleSuggesting:(id)sender {
    (void)sender;
    if (self.locked || (!self.tracking && !self.source.editable)) return;
    [self separateReviewAction];
    self.tracking=!self.tracking;
    self.latestEdit=nil;
    [self resetSuggestionSource];
    if (self.tracking) {
        self.filterName=@"Open"; self.search.stringValue=@""; self.category=nil;
        if (self.hidden && self.command && NSWidth(self.superview.bounds)>=680) self.command(@"open");
    }
    [self saveReview:nil withText:NO];
    [self.window makeFirstResponder:self.source];
}
- (void)decideSuggestion:(NSMutableDictionary *)thread accept:(BOOL)accept {
    if (self.locked || [thread[@"resolved"] boolValue] || ![self.threads containsObject:thread]) return;
    if ([thread[@"lost"] boolValue] || (thread[@"expected"] && ![thread[@"expected"] isEqual:thread[@"quote"]])) {
        BLMessage(self.window,@"The passage changed",@"Compare this suggestion with the current text before deciding. Your writing hasn’t been replaced.");
        return;
    }
    if (thread[@"was"] ? !accept : accept) [self replacePassage:thread with:accept ? thread[@"proposal"] : thread[@"was"]];
    else [self resolve:thread];
}
- (CGFloat)addSuggestion:(NSDictionary *)thread to:(NSView *)card at:(CGFloat)y width:(CGFloat)w {
    NSString *before=thread[@"was"] ?: thread[@"expected"] ?: thread[@"quote"];
    NSString *after=thread[@"proposedText"] ?: thread[@"proposal"] ?: thread[@"quote"];
    for (NSUInteger side=0;side<2;side++) {
        NSString *value=side ? after : before;
        if (!value.length) continue;
        NSColor *color=BLRGB(side ? 0x166747 : 0xA73C41);
        caption(card,side ? @"+" : @"−",15,color,NSMakeRect(14,y-2,18,20));
        NSString *text=[value stringByReplacingOccurrencesOfString:@"\n" withString:@"↵\n"];
        if (!clean(text).length) text=[text stringByReplacingOccurrencesOfString:@" " withString:@"·"];
        NSTextField *line=[NSTextField wrappingLabelWithString:text];
        BLUseInterfaceType(line,13); line.textColor=color;
        line.maximumNumberOfLines=6; line.preferredMaxLayoutWidth=MAX(1,w-46);
        line.toolTip=value;
        if (!side) line.attributedStringValue=[[NSAttributedString alloc] initWithString:text attributes:@{
            NSFontAttributeName:line.font, NSForegroundColorAttributeName:color, NSStrikethroughStyleAttributeName:@(NSUnderlineStyleSingle)}];
        CGFloat h=MAX(18,ceil(line.intrinsicContentSize.height)+1);
        line.frame=NSMakeRect(32,y,w-46,h);
        [line setAccessibilityLabel:[NSString stringWithFormat:@"%@ %@",side ? @"Insert" : @"Delete",text]];
        [card addSubview:line]; y+=h+6;
    }
    return y+4;
}
- (void)clearSuggestionMarks {
    for (NSView *mark in self.suggestionMarks) [mark removeFromSuperview];
    [self.suggestionMarks removeAllObjects];
}
// Deleted text occupies no glyphs in the current draft. Mark the exact cut
// with a notch and put the old text in the free space alongside that line.
// These are view decorations only, so they can't enter exports or a TeX build.
- (void)placeSuggestionMarks {
    [self clearSuggestionMarks];
    NSTextView *source=self.source;
    if (!source.window || source.hiddenOrHasHiddenAncestor || !self.threads.count) return;
    NSDictionary *ranges=self.ranges();
    NSLayoutManager *layout=source.layoutManager;
    NSPoint origin=source.textContainerOrigin;
    NSRect visible=source.visibleRect;
    NSRange glyphs=[layout glyphRangeForBoundingRectWithoutAdditionalLayout:NSOffsetRect(visible,-origin.x,-origin.y) inTextContainer:source.textContainer];
    NSRange chars=[layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    for (NSMutableDictionary *t in self.threads) {
        if ([t[@"resolved"] boolValue] || [t[@"lost"] boolValue] || [self hiddenPass:t]) continue;
        BOOL deleted=t[@"was"]!=nil;
        NSString *value=deleted ? t[@"was"] : t[@"proposal"];
        NSValue *v=ranges[t[@"scope"]];
        NSRange r=anchor(t);
        if (!value.length || !v || !validRange(r,v.rangeValue.length)) continue;
        r.location+=v.rangeValue.location;
        if (r.location<chars.location || r.location>NSMaxRange(chars) || !validRange(r,source.string.length)) continue;
        NSRect caret=[source convertRect:[source.window convertRectFromScreen:
            [source firstRectForCharacterRange:NSMakeRange(r.location,0) actualRange:NULL]] fromView:nil];
        if (!NSPointInRect(NSMakePoint(caret.origin.x,NSMidY(caret)),visible)) continue;
        if (!self.suggestionMarks) self.suggestionMarks=[NSMutableArray array];
        NSColor *color=BLRGB(deleted ? 0xBD4049 : 0x147A51);
        __weak BLDiscussionPanel *me=self;
        void (^open)(NSButton *)=^(NSButton *b){
            (void)b;
            if (me.hidden) me.command(@"open");
            me.filterName=@"Open"; me.search.stringValue=@""; me.category=nil;
            [me showThread:t jump:NO];
        };
        NSString *hint=[NSString stringWithFormat:@"%@ %@",deleted ? @"Delete" : @"Insert",value];
        BLReviewButton *notch=button(hint,nil,open);
        notch.title=@""; notch.frame=NSMakeRect(floor(caret.origin.x)-4,NSMaxY(caret)-2,8,4);
        notch.wantsLayer=YES; notch.layer.cornerRadius=2; notch.layer.backgroundColor=color.CGColor;
        [source addSubview:notch]; [self.suggestionMarks addObject:notch];
        NSRect line=NSZeroRect;
        if (source.string.length) {
            NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:MIN(r.location,source.string.length-1)];
            line=NSOffsetRect([layout lineFragmentUsedRectForGlyphAtIndex:glyph effectiveRange:NULL],origin.x,origin.y);
        }
        CGFloat left=NSWidth(line)>0 ? MIN(NSMinX(line),NSMinX(caret)) : NSMinX(caret);
        CGFloat right=MAX(NSMaxX(line),NSMinX(caret));
        for (NSView *existing in self.suggestionMarks) {
            if (NSWidth(existing.frame)<10 || NSMidY(caret)<NSMinY(existing.frame) || NSMidY(caret)>NSMaxY(existing.frame)) continue;
            left=MIN(left,NSMinX(existing.frame)); right=MAX(right,NSMaxX(existing.frame));
        }
        BOOL trailing=NSMaxX(visible)-right >= left-NSMinX(visible);
        CGFloat room=MIN(150,(trailing ? NSMaxX(visible)-right : left-NSMinX(visible))-14);
        if (room<33) continue;
        NSString *text=compact(value);
        if (!clean(text).length) text=[value containsString:@"\n"] ? @"↵" : @"·";
        NSFont *font=[NSFont systemFontOfSize:11];
        CGFloat width=MIN(room,ceil([text sizeWithAttributes:@{NSFontAttributeName:font}].width)+16);
        NSRect frame=NSMakeRect(trailing ? right+6 : left-width-6,round(NSMidY(caret)-8),width,16);
        BLReviewButton *chip=button(hint,nil,open);
        chip.frame=frame; chip.font=font; chip.cell.lineBreakMode=NSLineBreakByTruncatingTail;
        chip.attributedTitle=[[NSAttributedString alloc] initWithString:text attributes:@{NSForegroundColorAttributeName:color,
            NSFontAttributeName:font, NSStrikethroughStyleAttributeName:@(deleted ? NSUnderlineStyleSingle : NSUnderlineStyleNone)}];
        chip.wantsLayer=YES; chip.layer.backgroundColor=[color colorWithAlphaComponent:.09].CGColor;
        [source addSubview:chip]; [self.suggestionMarks addObject:chip];
    }
}
