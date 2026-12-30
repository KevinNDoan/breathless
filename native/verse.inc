static NSArray<NSValue *> *stanzaRanges(NSString *s) {
    NSMutableArray *ranges=[NSMutableArray array]; NSUInteger start=NSNotFound,end=0;
    for (NSUInteger i=0;i<s.length;) {
        NSUInteger lineEnd=0,contentEnd=0;
        [s getLineStart:NULL end:&lineEnd contentsEnd:&contentEnd forRange:NSMakeRange(i,0)];
        if (trim([s substringWithRange:NSMakeRange(i,contentEnd-i)]).length) {
            if (start==NSNotFound) start=i; end=contentEnd;
        } else if (start!=NSNotFound) {
            [ranges addObject:[NSValue valueWithRange:NSMakeRange(start,end-start)]]; start=NSNotFound;
        }
        i=lineEnd;
    }
    if (start!=NSNotFound) [ranges addObject:[NSValue valueWithRange:NSMakeRange(start,end-start)]];
    return ranges;
}
static NSAttributedString *rearrangedVerse(NSAttributedString *text,NSArray *order) {
    NSArray<NSValue *> *ranges=stanzaRanges(text.string);
    if (order.count!=ranges.count || [NSSet setWithArray:order].count!=ranges.count) return nil;
    NSMutableAttributedString *out=text.mutableCopy;
    for (NSUInteger i=order.count;i>0;i--) {
        NSUInteger index=[order[i-1] unsignedIntegerValue]; if (index>=ranges.count) return nil;
        [out replaceCharactersInRange:ranges[i-1].rangeValue withAttributedString:[text attributedSubstringFromRange:ranges[index].rangeValue]];
    }
    return out;
}
static NSAttributedString *scansion(BLPart *p) {
    NSMutableAttributedString *out=[NSMutableAttributedString new]; NSDictionary *notes=bookReadJSON(p.data[@"scansion"],NSDictionary.class);
    NSFont *font=[NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
    NSUInteger start=0;
    for (NSString *line in [p.body componentsSeparatedByString:@"\n"]) {
        NSMutableString *top=[NSMutableString string],*bottom=[NSMutableString string];
        void (^flush)(void)=^{
            [out appendAttributedString:[[NSAttributedString alloc] initWithString:[top stringByAppendingString:@"\n"] attributes:@{NSFontAttributeName:font,NSForegroundColorAttributeName:BLAccent()}]];
            [out appendAttributedString:[[NSAttributedString alloc] initWithString:[bottom stringByAppendingString:@"\n"] attributes:@{NSFontAttributeName:font,NSForegroundColorAttributeName:ink()}]];
            [top setString:@""]; [bottom setString:@""];
        };
        [line enumerateSubstringsInRange:NSMakeRange(0,line.length) options:NSStringEnumerationByWords usingBlock:^(NSString *word,NSRange r,NSRange outer,BOOL *stop){
            (void)outer; (void)stop;
            NSDictionary *v=notes[@(start+r.location).stringValue];
            NSString *mark=[v isKindOfClass:NSDictionary.class] && [v[@"word"] isEqual:word] ? [NSString stringWithFormat:@"%@ %@",v[@"stress"],v[@"syllables"]] : @"";
            NSUInteger width=MAX(mark.length,word.length)+2;
            if (top.length && top.length+width>61) flush();
            [top appendString:[mark stringByPaddingToLength:width withString:@" " startingAtIndex:0]];
            [bottom appendString:[word stringByPaddingToLength:width withString:@" " startingAtIndex:0]];
        }];
        flush(); start+=line.length+1;
    }
    return out;
}
// Measure each stanza before advancing either column. Explicit breaks start
// at the margin. Only continuations receive a hanging indent.
static NSArray *facingVerse(NSString *left,NSString *right,NSFont *a,NSFont *b) {
    NSArray *l=stanzaRanges(left),*r=stanzaRanges(right);
    NSMutableAttributedString *x=[NSMutableAttributedString new],*y=[NSMutableAttributedString new];
    CGFloat line=ceil(MAX(a.pointSize,b.pointSize)*1.55);
    for (NSUInteger i=0;i<MAX(l.count,r.count);i++) {
        NSString *one=i<l.count ? [left substringWithRange:[l[i] rangeValue]] : @"";
        NSString *two=i<r.count ? [right substringWithRange:[r[i] rangeValue]] : @"";
        NSMutableArray *lines=[NSMutableArray array];
        for (NSUInteger side=0;side<2;side++) {
            NSFont *f=side ? b : a; NSMutableString *wrapped=[NSMutableString string];
            for (NSString *s in [(side ? two : one) componentsSeparatedByString:@"\n"]) {
                NSString *part=s;
                while (part.length && [part sizeWithAttributes:@{NSFontAttributeName:f}].width>330) {
                    NSUInteger low=1,high=part.length;
                    while (low<high) {
                        NSUInteger mid=(low+high+1)/2;
                        if ([[part substringToIndex:mid] sizeWithAttributes:@{NSFontAttributeName:f}].width<=330) low=mid;
                        else high=mid-1;
                    }
                    NSRange cut=[part rangeOfString:@" " options:NSBackwardsSearch range:NSMakeRange(0,low)];
                    NSUInteger n=cut.location!=NSNotFound && cut.location>3 ? NSMaxRange(cut) : low;
                    n=NSMaxRange([part rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,n)]);
                    [wrapped appendFormat:@"%@\n",[part substringToIndex:n]];
                    part=n==part.length ? @"" : [@"   " stringByAppendingString:[part substringFromIndex:n]];
                }
                [wrapped appendFormat:@"%@\n",part];
            }
            [lines addObject:wrapped];
        }
        NSInteger extra=(NSInteger)[[lines[0] componentsSeparatedByString:@"\n"] count]-[[lines[1] componentsSeparatedByString:@"\n"] count];
        NSMutableString *shorter=lines[extra>0 ? 1 : 0];
        [shorter appendString:[@"" stringByPaddingToLength:labs(extra) withString:@"\n" startingAtIndex:0]];
        NSMutableParagraphStyle *style=[NSMutableParagraphStyle new]; style.minimumLineHeight=line; style.maximumLineHeight=line;
        for (NSUInteger side=0;side<2;side++) [(side ? y : x) appendAttributedString:[[NSAttributedString alloc] initWithString:[lines[side] stringByAppendingString:@"\n"]
            attributes:@{NSParagraphStyleAttributeName:style,NSFontAttributeName:side ? b : a,NSForegroundColorAttributeName:ink()}]];
    }
    return @[x,y];
}
- (void)addVerse:(NSMenu *)m {
    [self addWritingGroup:@"Poetry" menu:m prefix:@"poem:" rows:@[
        @[@"mode",self.verseOn ? @"Leave Verse Mode" : @"Edit in Verse Mode",@"scene"],
        @[@"annotate",@"Annotate Selected Word…",@"scene"],@[@"scan",@"Read Scansion…"],
        @[@"stanzas",@"Rearrange Stanzas…",@"scene"],@[@"parallel",@"Facing Translation…"]]];
}
- (void)configureVerse:(BOOL)enabled {
    self.verseOn=enabled;
    self.text.layoutManager.showsInvisibleCharacters=enabled;
    self.text.layoutManager.showsControlCharacters=enabled;
    if (!enabled || self.readOnly || !self.text.editable) return;
    NSRange all=NSMakeRange(0,self.text.string.length);
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.headIndent=26; style.firstLineHeadIndent=0;
    if (all.length && [self.text shouldChangeTextInRange:all replacementString:nil]) {
        [self.text.textStorage addAttribute:NSParagraphStyleAttributeName value:style range:all];
        [self.text didChangeText];
    }
    NSMutableDictionary *types=self.text.typingAttributes.mutableCopy; types[NSParagraphStyleAttributeName]=style; self.text.typingAttributes=types;
}
- (void)verseCommand:(NSString *)key {
    if (![self canNavigate]) return;
    BLPart *part=self.part;
    if ([key isEqual:@"parallel"]) {
        NSMutableArray *rows=[NSMutableArray array],*others=[NSMutableArray array];
        for (BLPart *p in self.storyScenes) if (p!=part) { [rows addObject:@[p.title,p.parent.title]]; [others addObject:p]; }
        if (!rows.count) { BLMessage(self.window,@"Add a translation",@"Keep the second language in another draft section first."); return; }
        BLReviewRows(self.window,@"Facing translation",@"Choose the translation to display on the right.",rows,@"Continue",NO,^(NSIndexSet *indexes){
            if (!indexes.count) return;
            BLPart *other=others[indexes.firstIndex];
            BLProjectForm(self.window,@"Facing-page typography",@[@[@"a",@"Left typeface",@"Palatino"],@[@"x",@"Left size",@"13"],
                @[@"b",@"Right typeface",@"Georgia"],@[@"y",@"Right size",@"13"]],@"Compare",^(NSDictionary *v) {
                NSInteger x=0,y=0;
                if (!plannerInteger(v[@"x"],6,32,&x) || !plannerInteger(v[@"y"],6,32,&y) || ![NSFont fontWithName:v[@"a"] size:x] || ![NSFont fontWithName:v[@"b"] size:y]) {
                    BLMessage(self.window,@"Check typography",@"Use installed font names and sizes from 6 to 32."); return;
                }
                NSArray *columns=facingVerse(part.body,other.body,[NSFont fontWithName:v[@"a"] size:x],[NSFont fontWithName:v[@"b"] size:y]);
                BLProjectReport(self.window,@"Facing translation",[NSString stringWithFormat:@"%@     /     %@",part.title,other.title],columns,nil,nil,nil);
            });
        }); return;
    }
    if ([key isEqual:@"scan"]) {
        BLProjectReport(self.window,part.title,@"Stresses and syllable counts stay outside the published poem.",@[scansion(part)],nil,nil,nil); return;
    }
    if (self.readOnly || !self.activeWriting || !self.text.editable || self.loaded.count!=1) { BLMessage(self.window,@"Open one poem",@"Choose a single editable section."); return; }
    if ([key isEqual:@"mode"]) { [self configureVerse:!self.verseOn]; [self focusEditor]; return; }
    if ([key isEqual:@"annotate"]) {
        NSRange selection=self.text.selectedRange;
        if (selection.location>=part.body.length) { NSBeep(); return; }
        __block NSRange word=NSMakeRange(NSNotFound,0);
        [part.body enumerateSubstringsInRange:NSMakeRange(0,part.body.length) options:NSStringEnumerationByWords usingBlock:^(NSString *s,NSRange r,NSRange container,BOOL *stop){
            (void)s; (void)container;
            if (NSLocationInRange(selection.location,r)) { word=r; *stop=YES; }
        }];
        if (!word.length) { BLMessage(self.window,@"Choose a word",@"Place the caret within the word you want to mark."); return; }
        NSString *token=@(word.location).stringValue,*s=[part.body substringWithRange:word];
        NSMutableDictionary *notes=[bookReadJSON(part.data[@"scansion"],NSDictionary.class) mutableCopy] ?: [NSMutableDictionary dictionary];
        NSDictionary *current=[notes[token] isKindOfClass:NSDictionary.class] ? notes[token] : @{};
        BLProjectForm(self.window,s,storyFields(current,@[@[@"stress",@"Stress pattern",@"× / ×"],@[@"syllables",@"Syllables",@"3"],@[@"remove",@"Remove annotation",@YES]]),@"Save",^(NSDictionary *v){
            if ([v[@"remove"] boolValue]) [notes removeObjectForKey:token];
            else notes[token]=@{@"word":s,@"stress":v[@"stress"],@"syllables":v[@"syllables"]};
            part.data[@"scansion"]=bookJSON(notes); [self notice]; [self verseCommand:@"scan"];
        });
    } else if ([key isEqual:@"stanzas"]) {
        NSAttributedString *original=self.text.textStorage.copy; NSMutableArray *texts=[NSMutableArray array];
        for (NSValue *r in stanzaRanges(original.string)) [texts addObject:[original.string substringWithRange:r.rangeValue]];
        if (texts.count<2) { BLMessage(self.window,@"Separate stanzas",@"Leave an empty line between two or more stanzas to rearrange them."); return; }
        BLStanzaBoard *panel=[[BLStanzaBoard alloc] initWithContentRect:NSMakeRect(0,0,MIN(530,NSWidth(self.window.frame)-24),MIN(520,NSHeight(self.window.frame)-70))
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        [panel present:self.window texts:texts done:^(NSArray *order) {
            if (self.part!=part || ![self.text.string isEqual:original.string]) return;
            NSAttributedString *next=rearrangedVerse(original,order);
            if (next && ![next isEqualToAttributedString:original]) [self.text insertText:next replacementRange:NSMakeRange(0,original.length)];
        }];
    }
}

