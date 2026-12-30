- (void)setPublicationValue:(NSString *)value key:(NSString *)key {
    if (!self.editable || !key.length || [self.publicationOptions[key] isEqual:value]) return;
    [[self.undoManager prepareWithInvocationTarget:self] setPublicationValue:self.publicationOptions[key] key:key];
    NSMutableDictionary *settings=self.publicationOptions.mutableCopy ?: [NSMutableDictionary dictionary];
    settings[key]=value;
    self.publicationOptions=settings;
    [self didChangeText]; [self.undoManager setActionName:@"Publication Settings"];
    self.needsDisplay=YES;
}
- (void)inspectRanges:(NSArray *)results title:(NSString *)title {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *item in results) [rows addObject:@[item[0],item[1]]];
    BLReviewRows(self.window,title,results.count ? @"Select a result to locate it in the document." : @"Nothing to review.",rows,@"Locate",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=results.count) return;
        NSRange range=[results[chosen.firstIndex][2] rangeValue];
        if (NSMaxRange(range)>self.string.length) return;
        self.selectedRange=range; [self scrollRangeToVisible:range]; [self showFindIndicatorForRange:range];
    });
}
- (NSArray *)glyphsForFont:(NSFont *)font query:(NSString *)query {
    NSCharacterSet *coverage=font.coveredCharacterSet;
    NSMutableArray *rows=[NSMutableArray array];
    NSString *term=query.uppercaseString;
    for (UTF32Char plane=0;plane<=16;plane++) if ([coverage hasMemberInPlane:plane]) {
        for (UTF32Char c=plane<<16;c<(plane+1)<<16;c++) {
            if (![coverage longCharacterIsMember:c] || (c>=0xd800 && c<=0xdfff)) continue;
            @autoreleasepool {
                NSString *s=[[NSString alloc] initWithBytes:&c length:4 encoding:NSUTF32LittleEndianStringEncoding];
                if (!s.length) continue;
                NSString *code=[NSString stringWithFormat:@"U+%04X",c];
                NSString *name=glyphName(s);
                if (term.length && ![name containsString:term] && ![code containsString:term] && ![s isEqual:query]) continue;
                [rows addObject:@[s,[NSString stringWithFormat:@"%@   %@",code,name]]];
            }
        }
    }
    return rows;
}
- (NSArray *)fallbackRuns {
    NSMutableArray *list=[NSMutableArray array];
    NSString *s=self.string;
    NSRange scope=self.selectedRange.length ? self.selectedRange : NSMakeRange(0,s.length);
    [s enumerateSubstringsInRange:scope options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *glyph,NSRange range,NSRange outer,BOOL *stop){
        (void)outer; (void)stop;
        NSDictionary *attrs=[self.textStorage attributesAtIndex:range.location effectiveRange:NULL];
        if (attrs[NSAttachmentAttributeName] || [glyph rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].location!=NSNotFound) return;
        NSFont *font=attrs[NSFontAttributeName] ?: bodyFont();
        NSString *requested=attrs[@"BLRequestedFont"];
        NSFont *actual=font;
        NSFont *preferred=requested.length ? [NSFont fontWithName:requested size:font.pointSize] : nil;
        BOOL inferred=NO;
        if (!preferred) {
            // Older RTFD may already contain substituted font runs. Only
            // infer a base face when nearby text needs a different font.
            NSRange p=[s paragraphRangeForRange:range];
            if (p.location<range.location) preferred=[self.textStorage attribute:NSFontAttributeName atIndex:p.location effectiveRange:NULL];
            inferred=preferred!=nil;
        }
        font=preferred ?: actual;
        NSFont *provider=CFBridgingRelease(CTFontCreateForString((__bridge CTFontRef)font,(__bridge CFStringRef)s,CFRangeMake(range.location,range.length)));
        if (!provider || [provider.fontName isEqual:font.fontName]) return;
        // Resolve the actual shaped cluster, including emoji variation
        // selectors, rather than presenting only a cascade recommendation.
        NSAttributedString *cluster=[[NSAttributedString alloc] initWithString:glyph attributes:@{NSFontAttributeName:actual}];
        CTLineRef line=CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)cluster);
        NSMutableOrderedSet *resolved=[NSMutableOrderedSet orderedSet];
        for (id run in (__bridge NSArray *)CTLineGetGlyphRuns(line)) {
            NSDictionary *info=(__bridge NSDictionary *)CTRunGetAttributes((__bridge CTRunRef)run);
            NSFont *used=info[(__bridge NSString *)kCTFontAttributeName];
            if (used.displayName && ![used.fontName isEqual:font.fontName]) [resolved addObject:used.displayName];
        }
        CFRelease(line);
        if (!resolved.count) return;
        NSRange sentence=[s paragraphRangeForRange:range];
        NSString *label=[NSString stringWithFormat:@"%@   %@%@ → %@",glyph,font.displayName,inferred ? @" (inferred)" : @"",[resolved.array componentsJoinedByString:@", "]];
        [list addObject:@[label,[s substringWithRange:sentence],[NSValue valueWithRange:range]]];
    }];
    return list;
}
- (void)applyAxes:(NSString *)encoded {
    [self transformRange:self.selectedRange name:@"Type Axes" transform:^(NSMutableDictionary *a){
        if (a[NSAttachmentAttributeName]) return;
        a[NSFontAttributeName]=variedFont(a[NSFontAttributeName] ?: bodyFont(),encoded);
        a[@"BLVariations"]=encoded;
    }];
}
- (void)axisAction:(NSMenuItem *)sender {
    NSFont *font=self.currentAttributes[NSFontAttributeName] ?: bodyFont();
    if (sender.tag==1) {
        NSString *encoded=self.currentAttributes[@"BLVariations"];
        if (!encoded.length) { NSBeep(); return; }
        BLTextPrompt(self.window,@"Save axis combination",@"Name these settings for reuse in this document.",@"",^(NSString *s){
            if (s.length) [self setPublicationValue:encoded key:[@"Axes/" stringByAppendingString:s]];
        });
    } else if (sender.tag==2) {
        [self applyAxes:self.publicationOptions[sender.representedObject]];
    } else {
        NSDictionary *axis=sender.representedObject;
        NSNumber *identifier=axis[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
        NSNumber *min=axis[(__bridge NSString *)kCTFontVariationAxisMinimumValueKey],*max=axis[(__bridge NSString *)kCTFontVariationAxisMaximumValueKey];
        NSDictionary *old=[font.fontDescriptor objectForKey:NSFontVariationAttribute];
        NSNumber *current=old[identifier] ?: axis[(__bridge NSString *)kCTFontVariationAxisDefaultValueKey];
        BLTextPrompt(self.window,sender.title,[NSString stringWithFormat:@"Set a value from %@ to %@.",min,max],current.stringValue,^(NSString *s){
            NSScanner *scanner=[NSScanner scannerWithString:s]; double n;
            if (![scanner scanDouble:&n] || !scanner.isAtEnd || !isfinite(n) || n<min.doubleValue || n>max.doubleValue) { NSBeep(); return; }
            NSMutableDictionary *options=[NSMutableDictionary dictionary];
            for (NSNumber *key in old) options[key.stringValue]=old[key];
            options[identifier.stringValue]=@(n);
            NSData *json=[NSJSONSerialization dataWithJSONObject:options options:0 error:NULL];
            if (json) [self applyAxes:[[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding]];
        });
    }
}
- (NSMenu *)typeMenu {
    NSMenu *menu=[NSMenu new];
    NSFont *font=self.currentAttributes[NSFontAttributeName] ?: bodyFont();
    NSArray *items=@[@"Browse Glyphs…",@"Inspect Fallback Fonts…",@"Variable Axes",@"Hanging Punctuation",@"Drop Cap…",@"Baseline Grid…",@"Inspect Baselines…",@"Discretionary Breaks…",@"Review Hyphenation…",@"Ruby & Translation…",@"Isolate Mixed Text",@"Edit Vertical Text…"];
    for (NSUInteger i=0;i<items.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:items[i] action:@selector(typeAction:) keyEquivalent:@""];
        item.target=self; item.tag=i;
        if (i==2) {
            NSMenu *axes=[NSMenu new]; axes.autoenablesItems=NO;
            for (NSDictionary *axis in CFBridgingRelease(CTFontCopyVariationAxes((__bridge CTFontRef)font))) {
                NSString *name=axis[(__bridge NSString *)kCTFontVariationAxisNameKey] ?: @"Axis";
                NSMenuItem *entry=[axes addItemWithTitle:name action:@selector(axisAction:) keyEquivalent:@""];
                entry.target=self; entry.representedObject=axis;
            }
            if (!axes.numberOfItems) [axes addItemWithTitle:@"No axes for this font" action:nil keyEquivalent:@""].enabled=NO;
            NSMenuItem *save=[axes addItemWithTitle:@"Save Combination…" action:@selector(axisAction:) keyEquivalent:@""];
            save.target=self; save.tag=1; save.enabled=self.currentAttributes[@"BLVariations"]!=nil;
            for (NSString *key in [self.publicationOptions.allKeys sortedArrayUsingSelector:@selector(compare:)]) if ([key hasPrefix:@"Axes/"]) {
                NSMenuItem *entry=[axes addItemWithTitle:[key substringFromIndex:5] action:@selector(axisAction:) keyEquivalent:@""];
                entry.target=self; entry.tag=2; entry.representedObject=key;
            }
            item.submenu=axes;
        }
        if (i==3) item.state=self.currentAttributes[@"BLHanging"]!=nil;
        if (i==7 || i==9 || i==10) item.enabled=self.selectedRange.length>0;
    }
    NSMenuItem *orientation=[menu addItemWithTitle:@"Vertical Typesetting for Text" action:@selector(toggleVertical:) keyEquivalent:@""];
    orientation.target=self; orientation.state=[self.publicationOptions[@"orientation"] isEqual:@"vertical"];
    orientation.toolTip=@"Use Edit Vertical Text to compose top-to-bottom. Print and PDF follow the orientation in text-only documents.";
    NSMenuItem *save=[menu addItemWithTitle:@"Save Word Exception…" action:@selector(showWordExceptions:) keyEquivalent:@""];
    save.target=self; save.tag=1; save.enabled=self.selectedRange.length>0 && self.selectedRange.length<=160;
    [menu addItemWithTitle:@"Saved Word Exceptions…" action:@selector(showWordExceptions:) keyEquivalent:@""].target=self;
    return menu;
}
- (void)applyDrop:(NSInteger)lines {
    if (lines<0 || lines>8 || lines==1) { NSBeep(); return; }
    NSRange p=[self.string paragraphRangeForRange:NSMakeRange(self.selectedRange.location,0)];
    if (!p.length || [self.textStorage attribute:NSAttachmentAttributeName atIndex:p.location effectiveRange:NULL]) return;
    NSMutableAttributedString *s=[[self.textStorage attributedSubstringFromRange:p] mutableCopy];
    NSRange head=[s.string rangeOfComposedCharacterSequenceAtIndex:0];
    NSFont *font=[s attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] ?: bodyFont();
    NSArray *saved=[[s attribute:@"BLDrop" atIndex:0 effectiveRange:NULL] componentsSeparatedByString:@"/"];
    NSMutableParagraphStyle *style=[[s attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL] mutableCopy] ?: [NSMutableParagraphStyle new];
    if (saved.count==4) {
        font=[NSFontManager.sharedFontManager convertFont:font toSize:MAX(4,MIN(400,[saved[0] doubleValue]))];
        style.headIndent=[saved[1] doubleValue]; style.maximumLineHeight=[saved[2] doubleValue];
        [s removeAttribute:NSBaselineOffsetAttributeName range:head];
        [s removeAttribute:@"BLDrop" range:head];
        [s removeAttribute:@"BLDropSpan" range:NSMakeRange(0,s.length)];
    }
    if (lines) {
        NSString *record=[NSString stringWithFormat:@"%f/%f/%f/%ld",font.pointSize,style.headIndent,style.maximumLineHeight,lines];
        [s addAttribute:@"BLDrop" value:record range:head];
        CGFloat line=ceil([self.layoutManager defaultLineHeightForFont:font]);
        CGFloat offset=(lines-1)*line;
        CGFloat size=font.pointSize*(1+offset/MAX(1,font.capHeight));
        font=[NSFontManager.sharedFontManager convertFont:font toSize:MIN(400,size)];
        [s addAttribute:NSBaselineOffsetAttributeName value:@(-offset) range:head];
        style.maximumLineHeight=line;
        CGFloat span=style.firstLineHeadIndent-style.headIndent+[[s.string substringWithRange:head] sizeWithAttributes:@{NSFontAttributeName:font}].width+4;
        [s addAttribute:@"BLDropSpan" value:@(span).stringValue range:NSMakeRange(0,s.length)];
    }
    [s addAttribute:NSFontAttributeName value:font range:head];
    [s addAttribute:NSParagraphStyleAttributeName value:style range:NSMakeRange(0,s.length)];
    [self replaceRange:p with:s name:@"Drop Cap"];
}
- (NSArray *)typeReport:(BOOL)grid {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSUInteger i=0;i<self.string.length;) {
        NSRange p=[self.string paragraphRangeForRange:NSMakeRange(i,0)];
        NSString *line=[self.string substringWithRange:p];
        if (grid) {
            CGFloat step=[[self.textStorage attribute:@"BLGrid" atIndex:i effectiveRange:NULL] doubleValue];
            if (step>=4 && step<=144) {
                NSRange glyphs=[self.layoutManager glyphRangeForCharacterRange:p actualCharacterRange:NULL];
                CGFloat drift=0;
                for (NSUInteger j=glyphs.location;j<NSMaxRange(glyphs);) {
                    NSRange fragment;
                    [self.layoutManager lineFragmentRectForGlyphAtIndex:j effectiveRange:&fragment];
                    drift=MAX(drift,fabs(gridDrift(self.layoutManager,j,step)));
                    if (NSMaxRange(fragment)<=j) break;
                    j=NSMaxRange(fragment);
                }
                if (drift>.75) [rows addObject:@[[NSString stringWithFormat:@"%.1f pt drift · %.1f pt grid",drift,step],line,[NSValue valueWithRange:p]]];
            }
        } else if ([line containsString:@"\u00ad"]) {
            [rows addObject:@[[line stringByReplacingOccurrencesOfString:@"\u00ad" withString:@"·"],@"Each dot marks a discretionary break.",[NSValue valueWithRange:p]]];
        }
        i=NSMaxRange(p);
    }
    return rows;
}
- (void)applyDiscretionaryBreaks:(NSString *)input at:(NSRange)r {
    if (!r.length || NSMaxRange(r)>self.string.length) return;
    NSString *raw=[self.string substringWithRange:r];
    NSString *word=[raw stringByReplacingOccurrencesOfString:@"\u00ad" withString:@""];
    if (![[input stringByReplacingOccurrencesOfString:@"·" withString:@""] isEqual:word]) { NSBeep(); return; }
    NSMutableAttributedString *piece=[[self.textStorage attributedSubstringFromRange:r] mutableCopy];
    for (NSInteger i=piece.length-1;i>=0;i--) if ([piece.string characterAtIndex:i]==0xad) [piece deleteCharactersInRange:NSMakeRange(i,1)];
    for (NSUInteger i=0;i<input.length;i++) if ([input characterAtIndex:i]==0xb7) {
        if (!i || i>=piece.length || [piece.string rangeOfComposedCharacterSequenceAtIndex:i].location!=i) return;
        [piece replaceCharactersInRange:NSMakeRange(i,0) withString:@"\u00ad"];
    }
    [self replaceRange:r with:piece name:@"Discretionary Hyphens"];
}
- (void)applyRuby:(NSString *)pronunciation translation:(NSString *)translation range:(NSRange)r {
    if (!r.length || NSMaxRange(r)>self.string.length) return;
    NSMutableAttributedString *s=[[self.textStorage attributedSubstringFromRange:r] mutableCopy];
    [s removeAttribute:@"BLRuby" range:NSMakeRange(0,s.length)];
    [s removeAttribute:@"BLTranslation" range:NSMakeRange(0,s.length)];
    if (pronunciation.length) [s addAttribute:@"BLRuby" value:pronunciation range:NSMakeRange(0,s.length)];
    if (translation.length) [s addAttribute:@"BLTranslation" value:translation range:NSMakeRange(0,s.length)];
    [self replaceRange:r with:s name:@"Ruby Text"];
    self.selectedRange=r;
    if (pronunciation.length) [self updateParagraph:@"Ruby Clearance" change:^(NSMutableParagraphStyle *style) {
        style.lineSpacing=MAX(style.lineSpacing,8); style.paragraphSpacingBefore=MAX(8,style.paragraphSpacingBefore);
    }];
}
- (void)typeAction:(NSMenuItem *)sender {
    NSRange r=self.selectedRange;
    switch (sender.tag) {
        case 0: {
            NSFont *font=self.currentAttributes[NSFontAttributeName] ?: bodyFont();
            BLTextPromptWithAction(self.window,@"Glyph browser",@"Search by Unicode name or code, such as U+03B1. Leave empty to see every character.",@"",@"Search",^(NSString *s){
                NSArray *rows=[self glyphsForFont:font query:s];
                BLReviewRows(self.window,font.displayName,[NSString stringWithFormat:@"%lu available glyphs",rows.count],rows,@"Insert",NO,^(NSIndexSet *set){
                    if (set.firstIndex<rows.count) [self insertText:rows[set.firstIndex][0] replacementRange:r];
                });
            }); break;
        }
        case 1: [self inspectRanges:self.fallbackRuns title:@"Fallback fonts"]; break;
        case 3: {
            BOOL enable=!sender.state;
            [self transformRange:self.paragraphRange name:sender.title transform:^(NSMutableDictionary *a){
                a[@"BLHanging"]=enable ? @"1" : nil;
            }]; break;
        }
        case 4: { BLTextPrompt(self.window,@"Drop cap",@"Span 2 to 8 lines. Enter 0 to restore the original initial.",@"3",^(NSString *s){ [self applyDrop:s.integerValue]; }); break; }
        case 5: {
            NSRange p=self.paragraphRange;
            BLTextPrompt(self.window,@"Baseline grid",@"Choose 4 to 144 points for these paragraphs, or 0 to remove. Orange marks show drift.",self.currentAttributes[@"BLGrid"] ?: @"14",^(NSString *s){
                CGFloat n=s.doubleValue;
                if (isfinite(n) && (n==0 || (n>=4 && n<=144))) [self transformRange:p name:@"Baseline Grid" transform:^(NSMutableDictionary *a){ a[@"BLGrid"]=n ? @(n).stringValue : nil; }];
            }); break;
        }
        case 6: [self inspectRanges:[self typeReport:YES] title:@"Baseline drift"]; break;
        case 7: { BLTextPrompt(self.window,@"Hyphenation",@"Insert a middle dot (·) at each allowed break. The letters must stay unchanged.",[[self.string substringWithRange:r] stringByReplacingOccurrencesOfString:@"\u00ad" withString:@"·"],^(NSString *s){ [self applyDiscretionaryBreaks:s at:r]; }); break; }
        case 8: [self inspectRanges:[self typeReport:NO] title:@"Discretionary breaks"]; break;
        case 9: { BLTextPromptWithAction(self.window,@"Ruby text",@"Pronunciation above this selection.",self.currentAttributes[@"BLRuby"] ?: @"",@"Next",^(NSString *s){
            BLTextPrompt(self.window,@"Translation",@"Store the meaning separately. Reopen Ruby & Translation to review it.",self.currentAttributes[@"BLTranslation"] ?: @"",^(NSString *meaning){ [self applyRuby:s translation:meaning range:r]; });
        }); break; }
        case 10: {
            if (!r.length) return;
            NSMutableAttributedString *piece=[[self.textStorage attributedSubstringFromRange:r] mutableCopy];
            [piece replaceCharactersInRange:NSMakeRange(piece.length,0) withString:@"\u2069"];
            [piece replaceCharactersInRange:NSMakeRange(0,0) withString:@"\u2068"];
            [self replaceRange:r with:piece name:@"Directional Isolation"]; break;
        }
        case 11: [self presentColumnEditor:YES]; break;
    }
}

// An exception is matched on unhyphenated whole words, with the original
// UTF-16 ranges retained so hyperlinks and character styles are preserved.
- (NSUInteger)applyWordPattern:(NSString *)pattern {
    NSString *word=[pattern stringByReplacingOccurrencesOfString:@"·" withString:@""];
    if (!word.length || word.length>160 || [word containsString:@"\u00ad"]) return 0;
    NSCharacterSet *letters=NSCharacterSet.alphanumericCharacterSet;
    NSMutableArray<NSValue *> *hits=[NSMutableArray array];
    NSMutableString *token=[NSMutableString string];
    NSString *text=self.string;
    NSUInteger start=0;
    for (NSUInteger i=0;i<=text.length;i++) {
        unichar c=i<text.length ? [text characterAtIndex:i] : 0;
        if (c==0xad) continue;
        if ([letters characterIsMember:c] || [NSCharacterSet.nonBaseCharacterSet characterIsMember:c]) {
            if (!token.length) start=i;
            [token appendFormat:@"%C",c]; continue;
        }
        if ([word isEqualToString:token]) [hits addObject:[NSValue valueWithRange:NSMakeRange(start,i-start)]];
        [token setString:@""];
    }
    [self.undoManager beginUndoGrouping];
    for (NSValue *v in hits.reverseObjectEnumerator) {
        NSRange r=v.rangeValue;
        NSString *current=[[self.string substringWithRange:r] stringByReplacingOccurrencesOfString:@"\u00ad" withString:@"·"];
        if (![current isEqual:pattern]) [self applyDiscretionaryBreaks:pattern at:r];
    }
    [self.undoManager endUndoGrouping];
    return hits.count;
}
- (void)showWordExceptions:(NSMenuItem *)sender {
    if (sender.tag==1) {
        NSRange r=self.selectedRange;
        if (!r.length || r.length>160) return;
        NSString *source=[[self.string substringWithRange:r] stringByReplacingOccurrencesOfString:@"\u00ad" withString:@"·"];
        BLTextPromptWithAction(self.window,@"Hyphenation exception",@"Insert · at allowed breaks. This applies to every exact occurrence in this document.",source,@"Apply to All",^(NSString *pattern){
            NSString *word=[source stringByReplacingOccurrencesOfString:@"·" withString:@""];
            if (![[pattern stringByReplacingOccurrencesOfString:@"·" withString:@""] isEqual:word] || [pattern hasPrefix:@"·"] || [pattern hasSuffix:@"·"] || [pattern containsString:@"··"]) { NSBeep(); return; }
            [self.undoManager beginUndoGrouping];
            if ([self applyWordPattern:pattern]) [self setPublicationValue:pattern key:[@"Hyphen/" stringByAppendingString:word]];
            [self.undoManager endUndoGrouping];
        });
        return;
    }
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *key in [self.publicationOptions.allKeys sortedArrayUsingSelector:@selector(compare:)]) if ([key hasPrefix:@"Hyphen/"])
        [rows addObject:@[self.publicationOptions[key],@"Apply to words added since the last check."]];
    BLReviewRows(self.window,@"Saved hyphenation exceptions",@"Review the spelling and all allowed breaks before printing.",rows,@"Reapply",YES,^(NSIndexSet *set){
        [self.undoManager beginUndoGrouping];
        [set enumerateIndexesUsingBlock:^(NSUInteger i,BOOL *stop){ (void)stop; [self applyWordPattern:rows[i][0]]; }];
        [self.undoManager endUndoGrouping];
    });
}
