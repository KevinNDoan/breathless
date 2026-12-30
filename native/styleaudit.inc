// Each suggestion keeps the source range and requires an explicit decision.
// These local heuristics never change a passage while the report is open.
static NSString *auditContext(NSString *s,NSRange r) {
    NSRange p=[s paragraphRangeForRange:r];
    NSUInteger start=MAX(p.location,r.location-MIN(r.location,70));
    NSRange clip=NSMakeRange(start,MIN(190,NSMaxRange(p)-start));
    return revisionTrim([s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:clip]]);
}
static NSArray *auditWords(NSString *s) {
    return revisionMatches(s,@"\\p{L}+(?:[’']\\p{L}+)*");
}
static NSArray *auditSentences(NSString *s) {
    NSMutableArray *parts=[NSMutableArray array];
    [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationBySentences usingBlock:^(NSString *v,NSRange x,NSRange y,BOOL *end){
        (void)y; (void)end;
        NSUInteger count=auditWords(v).count;
        if (count) [parts addObject:@[@(count),v,[NSValue valueWithRange:x]]];
    }];
    return parts;
}
static NSDictionary *auditVocabulary(NSString *s) {
    NSMutableDictionary *freq=[NSMutableDictionary dictionary];
    for (NSTextCheckingResult *m in auditWords(s)) {
        NSString *word=[s substringWithRange:m.range].lowercaseString;
        if (word.length>2) freq[word]=@([freq[word] integerValue]+1);
    }
    return freq;
}
- (NSArray *)distinctWordsIn:(NSString *)second {
    NSString *first=self.comparisonChapter;
    if (!first.length || !second.length) return @[];
    NSDictionary *a=auditVocabulary(first),*b=auditVocabulary(second);
    NSMutableSet *keys=[NSMutableSet setWithArray:a.allKeys]; [keys addObjectsFromArray:b.allKeys];
    NSMutableArray *rows=[NSMutableArray array];
    double n=MAX(1,[[a.allValues valueForKeyPath:@"@sum.self"] doubleValue]),m=MAX(1,[[b.allValues valueForKeyPath:@"@sum.self"] doubleValue]);
    for (NSString *word in keys) {
        double f=[a[word] doubleValue],g=[b[word] doubleValue];
        if (f/n==g/m) continue;
        [rows addObject:@[word,[NSString stringWithFormat:@"%@   ·   %.0f in A   ·   %.0f in B",f/n>g/m ? @"A" : @"B",f,g],@(fabs(f/n-g/m))]];
    }
    return [rows sortedArrayUsingComparator:^NSComparisonResult(NSArray *x,NSArray *y){
        NSComparisonResult r=[y[2] compare:x[2]]; return r ?: [x[0] localizedCompare:y[0]];
    }];
}
static NSArray *readingScores(NSTextStorage *storage) {
    NSString *s=storage.string;
    NSMutableArray *headings=[NSMutableArray array],*rows=[NSMutableArray array];
    BLEnumerateHeadings(storage,^(NSString *title,NSRange r,NSInteger level,NSUInteger occurrence,BOOL *stop){
        (void)level;(void)occurrence;(void)stop; [headings addObject:@[title,@(r.location)]];
    });
    if (!headings.count || [headings[0][1] unsignedIntegerValue]) [headings insertObject:@[@"Opening",@0] atIndex:0];
    NSRegularExpression *vowels=[NSRegularExpression regularExpressionWithPattern:@"[aeiouy]+" options:NSRegularExpressionCaseInsensitive error:nil];
    for (NSUInteger i=0;i<headings.count;i++) {
        NSUInteger start=[headings[i][1] unsignedIntegerValue],end=i+1<headings.count ? [headings[i+1][1] unsignedIntegerValue] : s.length;
        NSRange r=NSMakeRange(start,end-start); NSString *v=[s substringWithRange:r];
        NSArray *words=auditWords(v); NSUInteger sentences=auditSentences(v).count;
        if (!words.count || !sentences) continue;
        double syllables=0;
        for (NSTextCheckingResult *word in words) {
            NSInteger count=[vowels numberOfMatchesInString:v options:0 range:word.range];
            if ([[v substringWithRange:word.range].lowercaseString hasSuffix:@"e"]) count--;
            syllables+=MAX(1,count);
        }
        double grade=.39*words.count/sentences+11.8*syllables/words.count-15.59;
        [rows addObject:@[headings[i][0],[NSString stringWithFormat:@"Estimated grade %.1f · %lu sentences · %lu words",MAX(0.,grade),sentences,words.count],[NSValue valueWithRange:r]]];
    }
    return rows;
}
static NSArray *sentenceReport(NSString *s) {
    NSArray *sentences=auditSentences(s); NSMutableArray *rows=[NSMutableArray array]; NSInteger bins[5]={0}; NSInteger prev=0;
    for (NSArray *sentence in sentences) {
        NSInteger length=[sentence[0] integerValue]; bins[MIN(4,(length-1)/10)]++;
        NSString *flag=prev && labs(length-prev)>=15 ? @"Abrupt change · " : @"";
        [rows addObject:@[[NSString stringWithFormat:@"%@%ld words",flag,length],sentence[1],sentence[2],sentence[0]]];
        prev=length;
    }
    [rows sortUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){ return [b[3] compare:a[3]]; }];
    if (rows.count) {
        NSInteger max=1; for (NSInteger i=0;i<5;i++) max=MAX(max,bins[i]);
        for (NSInteger i=4;i>=0;i--) if (bins[i]) {
            NSString *bar=[@"" stringByPaddingToLength:MAX(1,24*bins[i]/max) withString:@"▰" startingAtIndex:0];
            for (NSArray *sentence in sentences) if (MIN(4,([sentence[0] integerValue]-1)/10)==i) {
                NSString *label=i==4 ? @"41+" : [NSString stringWithFormat:@"%ld–%ld",i*10+1,i*10+10];
                [rows insertObject:@[[label stringByAppendingString:@" words"],[NSString stringWithFormat:@"%@   %ld",bar,bins[i]],sentence[2]] atIndex:0]; break;
            }
        }
    }
    return rows;
}
// Punctuation is often outside a selected word. Consult its language first,
// then the last non-space character of the preceding word on this line.
- (BOOL)frenchPunctuationAt:(NSUInteger)position wordEnd:(NSUInteger)end {
    NSDictionary *at=[self.textStorage attributesAtIndex:position effectiveRange:NULL];
    NSDictionary *before=end ? [self.textStorage attributesAtIndex:end-1 effectiveRange:NULL] : nil;
    NSString *language=nil;
    for (NSString *key in @[@"BLPassageLanguage",(__bridge NSString *)kCTLanguageAttributeName,@"NSLanguage"]) {
        id value=at[key] ?: before[key];
        if ([value isKindOfClass:NSString.class] && [value length]) { language=value; break; }
    }
    language=(language ?: self.spellingLanguage ?: NSLocale.preferredLanguages.firstObject).lowercaseString;
    return [language isEqual:@"fr"] || [language hasPrefix:@"fr-"] || [language hasPrefix:@"fr_"];
}

- (void)setAuditLanguage:(NSMenuItem *)item {
    if (!self.selectedRange.length) return;
    [self transformRange:self.selectedRange name:@"Passage Language" transform:^(NSMutableDictionary *attrs) {
        attrs[@"BLPassageLanguage"]=item.representedObject;
    }];
}

- (NSArray *)auditRows:(NSInteger)kind {
    NSString *s=self.string; NSMutableArray *rows=[NSMutableArray array];
    void (^add)(NSString *,NSRange,NSString *)=^(NSString *title,NSRange r,NSString *alternative){
        if (rows.count<2500) [rows addObject:@[title,auditContext(s,r),[NSValue valueWithRange:r],alternative ?: @""]];
    };
    if (kind==0) {
        NSMutableDictionary *last=[NSMutableDictionary dictionary]; NSUInteger i=0;
        for (NSTextCheckingResult *m in auditWords(s)) {
            NSString *word=[s substringWithRange:m.range],*key=word.lowercaseString; i++;
            BOOL proper=![word isEqual:key];
            NSInteger max=[self.auditOptions[proper ? @"names" : @"ordinary"] integerValue] ?: (proper ? 24 : 7);
            if (last[key] && i-[last[key] unsignedIntegerValue]<=(NSUInteger)max && (word.length>3 || i==[last[key] unsignedIntegerValue]+1))
                add([NSString stringWithFormat:@"%@ · %lu words apart",word,i-[last[key] unsignedIntegerValue]],m.range,nil);
            last[key]=@(i);
        }
    } else if (kind==1) {
        for (NSArray *pair in @[@[@"“",@"”"],@[@"«",@"»"],@[@"\"",@"\""]]) {
            __block NSInteger start=-1;
            [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationByParagraphs usingBlock:^(NSString *p,NSRange x,NSRange full,BOOL *stop){
                (void)full;(void)stop;
                NSUInteger first=[p rangeOfCharacterFromSet:NSCharacterSet.whitespaceCharacterSet.invertedSet].location;
                for (NSUInteger i=0;i<p.length;i++) {
                    unichar c=[p characterAtIndex:i];
                    if (i && [p characterAtIndex:i-1]=='\\') continue;
                    if (start>=0 && i==first && c==[pair[0] characterAtIndex:0]) continue;
                    if (start>=0 && c==[pair[1] characterAtIndex:0]) start=-1;
                    else if (c==[pair[0] characterAtIndex:0]) {
                        if (start>=0) add(@"Check closing quotation",NSMakeRange(start,1),nil);
                        start=x.location+i;
                    }
                }
            }];
            if (start>=0) add(@"Missing closing quotation?",NSMakeRange(start,1),nil);
        }
    } else if (kind==2) {
        NSMutableDictionary *variants=[NSMutableDictionary dictionary];
        NSArray *words=auditWords(s); NSUInteger end=0; NSString *prev=nil;
        for (NSTextCheckingResult *hit in words) {
            NSString *word=[s substringWithRange:hit.range].lowercaseString;
            if (word.length>=4) {
                if (!variants[word]) variants[word]=[NSMutableDictionary dictionary];
                variants[word][word]=[NSValue valueWithRange:hit.range];
            }
            if (prev.length>=2 && word.length>=2 && hit.range.location==end+1 && [@" ‑-" containsString:[s substringWithRange:NSMakeRange(end,1)]]) {
                NSString *key=[prev.lowercaseString stringByAppendingString:word];
                NSRange span=NSMakeRange(end-prev.length,prev.length+1+hit.range.length);
                if (!variants[key]) variants[key]=[NSMutableDictionary dictionary];
                variants[key][[s substringWithRange:span].lowercaseString]=[NSValue valueWithRange:span];
            }
            prev=[s substringWithRange:hit.range]; end=NSMaxRange(hit.range);
        }
        for (NSDictionary *set in variants.allValues) if (set.count>1)
            for (NSValue *v in set.allValues) add([set.allKeys componentsJoinedByString:@" / "],v.rangeValue,nil);
    } else if (kind==3 || kind==8) {
        NSArray *pairs=kind==3 ? @[@"color colour",@"colors colours",@"favor favour",@"honor honour",@"behavior behaviour",@"labor labour",@"center centre",@"theater theatre",@"analyze analyse",@"organize organise",@"traveling travelling",@"defense defence",@"gray grey",@"catalog catalogue",@"license licence",@"recognize recognise",@"neighbor neighbour",@"program programme",@"meter metre",@"realize realise",@"apologize apologise",@"favorite favourite"] :
            @[@"there their they’re",@"your you’re",@"its it’s",@"to too two",@"here hear",@"peace piece",@"affect effect",@"break brake",@"weather whether",@"site sight cite",@"principal principle",@"then than",@"compliment complement",@"stationary stationery",@"accept except",@"led lead",@"write right rite",@"sea see",@"buy by bye",@"lose loose"];
        NSMutableDictionary *lookup=[NSMutableDictionary dictionary],*hits=[NSMutableDictionary dictionary];
        for (NSString *pair in pairs) for (NSString *word in [pair componentsSeparatedByString:@" "]) lookup[word]=pair;
        for (NSTextCheckingResult *m in auditWords(s)) {
            NSString *word=[[[s substringWithRange:m.range] lowercaseString] stringByReplacingOccurrencesOfString:@"'" withString:@"’"];
            if (!lookup[word]) continue;
            if (!hits[word]) hits[word]=[NSMutableArray array];
            [hits[word] addObject:[NSValue valueWithRange:m.range]];
        }
        for (NSString *word in hits) {
            NSMutableArray *other=[[lookup[word] componentsSeparatedByString:@" "] mutableCopy]; [other removeObject:word];
            if (kind==3 && !hits[other.firstObject]) continue;
            for (NSValue *v in hits[word]) {
                if (kind==3) {
                    NSString *para=revisionTrim([s substringWithRange:[s paragraphRangeForRange:v.rangeValue]]);
                    BOOL skip=NO;
                    for (NSString *name in [self.auditOptions[@"speakers"] componentsSeparatedByString:@","])
                        if (revisionTrim(name).length && [para.localizedLowercaseString hasPrefix:[revisionTrim(name).localizedLowercaseString stringByAppendingString:@":"]]) skip=YES;
                    if (skip) continue;
                }
                add(lookup[word],v.rangeValue,kind==8 ? [other componentsJoinedByString:@" / "] : @"");
            }
        }
    } else if (kind==4) {
        NSMutableDictionary *definitions=[NSMutableDictionary dictionary]; NSMutableSet *seen=[NSMutableSet set];
        for (NSTextCheckingResult *m in revisionMatches(s,@"\\(([A-Z]{2,10})\\)")) {
            NSString *key=[s substringWithRange:[m rangeAtIndex:1]];
            if (!definitions[key]) definitions[key]=[NSValue valueWithRange:m.range];
        }
        for (NSTextCheckingResult *m in revisionMatches(s,@"\\b[A-Z]{2,10}\\b")) {
            NSString *key=[s substringWithRange:m.range]; NSValue *definition=definitions[key];
            if ([seen containsObject:key]) continue;
            [seen addObject:key];
            if (!definition || definition.rangeValue.location>m.range.location) {
                add([key stringByAppendingString:definition ? @" · defined later" : @" · no definition found"],m.range,nil);
                if (definition) add([@"Definition of " stringByAppendingString:key],definition.rangeValue,nil);
            }
        }
    } else if (kind==5) {
        for (NSTextCheckingResult *m in revisionMatches(s,@"(?<![\\w.])\\d+(?:[.,]\\d+)?([ \u00a0\u202f]*)(?:kg|g|mg|cm|mm|km|m|mL|L|mph|km/h|ms|s|Hz|kHz|°C|°F|ft|in|lb|kW|W|V|MB|GB)\\b")) {
            NSString *p=[s substringWithRange:[s paragraphRangeForRange:m.range]];
            if ([p rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"=+×÷$\\{}"]].length ||
                [[self.textStorage attribute:NSFontAttributeName atIndex:m.range.location effectiveRange:NULL] isFixedPitch]) continue;
            NSString *space=@[@" ",@"\u00a0",@"",@"\u202f"][[self.auditOptions[@"units"] unsignedIntegerValue]%4];
            if (![[s substringWithRange:[m rangeAtIndex:1]] isEqual:space]) add(@"Check unit spacing",m.range,nil);
        }
    } else if (kind==6) {
        for (NSTextCheckingResult *m in revisionMatches(s,@"\\b(\\d+)\\s*[-−–—]\\s*(\\d+)\\b|(?<!\\w)[-–—]\\d+\\b")) {
            NSString *part=[s substringWithRange:m.range];
            if ([m rangeAtIndex:1].location==NSNotFound) add(@"Check minus sign · −",m.range,nil);
            else if (![part containsString:@"–"] || [part containsString:@" "]) add([m rangeAtIndex:1].length==4 ? @"Year span · use an en dash" : @"Range · use an en dash",m.range,nil);
        }
    } else if (kind==7) {
        NSCharacterSet *spaces=NSCharacterSet.whitespaceCharacterSet, *letters=NSCharacterSet.letterCharacterSet;
        NSCharacterSet *high=[NSCharacterSet characterSetWithCharactersInString:@";!?:"];
        for (NSTextCheckingResult *m in revisionMatches(s,@"[,.;:!?]")) {
            NSUInteger i=m.range.location, left=i, right=i+1;
            while (left && [spaces characterIsMember:[s characterAtIndex:left-1]]) left--;
            while (right<s.length && [spaces characterIsMember:[s characterAtIndex:right]]) right++;
            unichar mark=[s characterAtIndex:i], prev=left ? [s characterAtIndex:left-1] : 0;
            // A colon inside a time or ratio is not sentence punctuation.
            if (mark==':' && left==i && i+1<s.length &&
                [NSCharacterSet.decimalDigitCharacterSet characterIsMember:prev] &&
                [NSCharacterSet.decimalDigitCharacterSet characterIsMember:[s characterAtIndex:i+1]]) continue;
            BOOL fr=[self frenchPunctuationAt:i wordEnd:left];
            BOOL followsWord=[NSCharacterSet.alphanumericCharacterSet characterIsMember:prev];
            BOOL needsSpace=fr && [high characterIsMember:mark];
            BOOL badBefore=followsWord && (needsSpace ? i-left!=1 : i!=left);
            BOOL badAfter=right<s.length && [letters characterIsMember:[s characterAtIndex:right]] &&
                (right>i+2 || (right==i+1 && (mark!='.' || [letters characterIsMember:prev])));
            if (badBefore || badAfter)
                add(fr ? @"French punctuation spacing" : @"Punctuation spacing",NSMakeRange(left,right-left),nil);
        }
    } else if (kind==9) return sentenceReport(s);
    else if (kind==10) return readingScores(self.textStorage);
    return rows;
}

- (NSMenu *)auditMenu {
    NSMenu *menu=[NSMenu new];
    NSArray *labels=@[@"Nearby Repetitions",@"Unclosed Quotations",@"Compound Variants",@"US & UK Spellings",@"Acronyms Before Definition",@"Number & Unit Spacing",@"Ranges & Minus Signs",@"Punctuation Spacing",@"Homophones",@"Sentence Lengths",@"Reading Level by Section",@"Remember Selection A",@"Compare Selection with A",@"Repetition Distances…",@"Speaker Exceptions…"];
    for (NSInteger i=0;i<(NSInteger)labels.count;i++) {
        if (i==9 || i==11 || i==13) [menu addItem:NSMenuItem.separatorItem];
        NSMenuItem *m=[menu addItemWithTitle:labels[i] action:@selector(auditCommand:) keyEquivalent:@""];
        m.tag=i; m.target=self;
    }
    NSMenu *languages=[NSMenu new]; languages.autoenablesItems=NO;
    [menu addItemWithTitle:@"Passage Language" action:nil keyEquivalent:@""].submenu=languages;
    NSRange selected=self.selectedRange, run=NSMakeRange(0,0);
    NSString *current=selected.length ? [self.textStorage attribute:@"BLPassageLanguage" atIndex:selected.location
        longestEffectiveRange:&run inRange:selected] : nil;
    BOOL mixed=run.length!=selected.length;
    for (NSString *label in @[@"Automatic",@"English",@"French"]) {
        NSMenuItem *item=[languages addItemWithTitle:label action:@selector(setAuditLanguage:) keyEquivalent:@""];
        item.target=self; item.enabled=self.editable && selected.length;
        item.representedObject=@{@"English":@"en",@"French":@"fr"}[label];
        if (!mixed && (current==item.representedObject || [current isEqual:item.representedObject])) item.state=NSControlStateValueOn;
    }
    NSMenu *units=[NSMenu new];
    [menu addItemWithTitle:@"Unit Spacing" action:nil keyEquivalent:@""].submenu=units;
    for (NSString *label in @[@"Regular space",@"Nonbreaking space",@"No space",@"Narrow nonbreaking space"]) {
        NSMenuItem *item=[units addItemWithTitle:label action:@selector(auditCommand:) keyEquivalent:@""];
        item.target=self; item.tag=19+units.numberOfItems; item.state=item.tag-20==[self.auditOptions[@"units"] integerValue];
    }
    return menu;
}
- (void)auditCommand:(NSMenuItem *)item {
    NSInteger k=item.tag; NSString *s=self.string.copy; NSRange selection=self.selectedRange;
    if (k>=20) { self.auditOptions[@"units"]=@(k-20); [self didChangeText]; return; }
    if (k==13 || k==14) {
        BOOL speaker=k==14;
        BLTextPrompt(self.window,item.title,speaker ? @"Skip lines starting with these speaker names followed by a colon. Separate names with commas." : @"Maximum distance in words for ordinary words, then capitalized names. Separate with a comma.",
            speaker ? self.auditOptions[@"speakers"] ?: @"" : [NSString stringWithFormat:@"%@, %@",self.auditOptions[@"ordinary"] ?: @7,self.auditOptions[@"names"] ?: @24],^(NSString *result){
                NSArray *values=[result componentsSeparatedByString:@","];
                if (speaker) self.auditOptions[@"speakers"]=result;
                else if (values.count==2 && [values[0] integerValue]>0 && [values[1] integerValue]>0) {
                    self.auditOptions[@"ordinary"]=@(MIN(5000,[values[0] integerValue]));
                    self.auditOptions[@"names"]=@(MIN(5000,[values[1] integerValue]));
                } else { BLMessage(self.window,item.title,@"Use two positive word counts."); return; }
                [self didChangeText];
            }); return;
    }
    if (k==11 || k==12) {
        if (!selection.length || (k==12 && !self.comparisonChapter)) { BLMessage(self.window,item.title,@"Select a passage and remember it as A. Then select a second passage to compare."); return; }
        if (k==11) self.comparisonChapter=[s substringWithRange:selection];
        else {
            NSArray *rows=[self distinctWordsIn:[s substringWithRange:selection]];
            BLReviewRows(self.window,@"Distinctive vocabulary",@"Ranked by the difference in relative frequency for words of three letters or more.",rows,nil,NO,nil);
        }
        return;
    }
    NSArray *rows=[self auditRows:k];
    if (!rows.count) { BLMessage(self.window,item.title,@"No matches using this check."); return; }
    NSString *hint=k==10 ? @"English Flesch–Kincaid grade estimates. Syllables are approximated from vowel groups." :
        k==9 ? @"Distribution and longest sentences. Changes of at least 15 words are marked." :
        k==7 ? @"Choose Passage Language for English or French text. Automatic uses imported language, then the document language." :
        k==8 ? @"Inspect one word at a time. Nothing changes until you confirm." : @"Review suggested locations in context. Up to 2,500 matches.";
    BLReviewRows(self.window,item.title,hint,rows,k==8 ? @"Review" : @"Show",NO,^(NSIndexSet *chosen){
        if (![s isEqual:self.string]) return;
        NSArray *row=rows[chosen.firstIndex]; NSRange r=[row[2] rangeValue];
        [self.window makeFirstResponder:self]; self.selectedRange=r; [self scrollRangeToVisible:r];
        if (k==8 && self.editable) BLTextPromptWithAction(self.window,@"Review homophone",
            [NSString stringWithFormat:@"%@\n\nOther spellings   %@",row[1],row[3]],[s substringWithRange:r],@"Replace",^(NSString *replacement){
                if ([s isEqual:self.string] && replacement.length && ![replacement isEqual:[s substringWithRange:r]]) [self insertText:replacement replacementRange:r];
            });
    });
}
