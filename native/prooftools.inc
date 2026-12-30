- (NSRange)chapterAt:(NSUInteger)location {
    NSString *s=self.string;
    NSUInteger start=0,end=s.length;
    for (NSUInteger i=0;i<s.length;) {
        NSRange p=[s paragraphRangeForRange:NSMakeRange(i,0)];
        NSParagraphStyle *style=[self.textStorage attribute:NSParagraphStyleAttributeName atIndex:i effectiveRange:NULL];
        if (style.headerLevel==1 || (i && [s characterAtIndex:i-1]=='\f')) {
            if (i<=location) start=i;
            else { end=i; break; }
        }
        if (NSMaxRange(p)<=i) break;
        i=NSMaxRange(p);
    }
    return NSMakeRange(start,end-start);
}
- (void)setWatermark:(NSString *)s {
    NSArray *a=[s componentsSeparatedByString:@","];
    if (s.length && (a.count!=4 || [a[1] doubleValue]<=0 || [a[1] doubleValue]>100 || fabs([a[2] doubleValue])>360 || ![a[0] length])) {
        BLMessage(self.window,@"Watermark",@"Enter text, opacity from 1 to 100, angle and final-output flag, separated by commas."); return;
    }
    NSString *encoded=s.length ? [@[a[1],a[2],a[3],a[0]] componentsJoinedByString:@"\n"] : nil;
    [self transformRange:[self chapterAt:self.selectedRange.location] name:@"Watermark" transform:^(NSMutableDictionary *attrs){
        attrs[@"BLWatermark"]=encoded;
    }];
}
- (NSArray *)bleedIssues {
    NSArray *a=paperParameters(self.publicationOptions[@"guides"],2);
    if (!a || !self.paperSize.width) return @[];
    NSMutableArray *rows=[NSMutableArray array];
    [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(NSTextAttachment *at,NSRange r,BOOL *stop){
        (void)stop;
        if (!at || isFootnoteAttachment(at)) return;
        NSRange g=[self.layoutManager glyphRangeForCharacterRange:r actualCharacterRange:NULL];
        NSRect bounds=[self.layoutManager boundingRectForGlyphRange:g inTextContainer:self.textContainer];
        NSSize size=self.paperSize;
        CGFloat x=NSMinX(bounds)+self.paperMargins.left, y=fmod(NSMinY(bounds),size.height+pageGap)+self.paperMargins.top;
        CGFloat gap=MIN(MIN(x,size.width-x-NSWidth(bounds)),MIN(y,size.height-y-NSHeight(bounds)));
        CGFloat missing=gap-[a[0] doubleValue]+[a[1] doubleValue];
        if (missing>.5) [rows addObject:@[at.fileWrapper.preferredFilename ?: @"Image",[NSString stringWithFormat:@"%.1f pt short of the nearest bleed edge",missing],[NSValue valueWithRange:r]]];
    }];
    return rows;
}
- (void)insertTitlePage:(NSString *)spec {
    NSArray *fields=[spec componentsSeparatedByString:@"|"];
    if (fields.count!=5) { BLMessage(self.window,@"Title page",@"Supply all five blocks, separated by |. Leave optional blocks empty."); return; }
    NSMutableAttributedString *page=[NSMutableAttributedString new];
    NSArray *sizes=@[@29,@17,@14,@11,@11],*spacings=@[@112,@12,@53,@32,@84];
    for (NSUInteger i=0;i<fields.count;i++) {
        NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
        NSMutableParagraphStyle *style=[attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [NSMutableParagraphStyle new];
        style.alignment=NSTextAlignmentCenter; style.paragraphSpacingBefore=[spacings[i] doubleValue];
        attrs[NSParagraphStyleAttributeName]=style;
        attrs[NSFontAttributeName]=[NSFontManager.sharedFontManager convertFont:attrs[NSFontAttributeName] toSize:[sizes[i] doubleValue]];
        NSString *block=[fields[i] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        [page appendAttributedString:[[NSAttributedString alloc] initWithString:[block stringByAppendingString:i==4 ? @"\f" : @"\n"] attributes:attrs]];
    }
    if ([self replaceRange:NSMakeRange(0,0) with:page name:@"Insert Title Page"]) [self setPublicationValue:spec key:@"titlePage"];
}
- (NSMenu *)paperTools {
    NSMenu *menu=[NSMenu new];
    NSArray *titles=@[@"Chapter Watermark…",@"Crop & Bleed Guides…",@"Review Bleed…",@"Screen Paper…",@"Printed Paper…",@"Design Title Page…",@"Marginal Line Numbers…",@"Linked Text Boxes…",@"Proof Layout…"];
    for (NSUInteger i=0;i<titles.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:titles[i] action:@selector(paperCommand:) keyEquivalent:@""];
        item.target=self; item.tag=i;
        if (i==2) item.enabled=self.publicationOptions[@"guides"]!=nil;
        if (i==8) item.enabled=self.previewSections!=nil;
    }
    NSMenu *chains=[NSMenu new];
    [chains addItemWithTitle:@"New Chain…" action:@selector(editChain:) keyEquivalent:@""].target=self;
    for (NSString *key in [self.publicationOptions.allKeys sortedArrayUsingSelector:@selector(compare:)]) if ([key hasPrefix:@"Chain/"]) {
        NSString *value=self.publicationOptions[key];
        NSRange split=[value rangeOfString:@"\n"];
        if (split.location==NSNotFound) continue;
        NSString *caption=[value substringFromIndex:NSMaxRange(split)];
        NSMenuItem *item=[chains addItemWithTitle:caption.length ? passage(caption) : @"Empty text boxes" action:@selector(editChain:) keyEquivalent:@""];
        item.target=self; item.representedObject=key;
    }
    [menu addItemWithTitle:@"Individual Box Positions" action:nil keyEquivalent:@""].submenu=chains;
    return menu;
}
- (void)paperCommand:(NSMenuItem *)sender {
    NSInteger tag=sender.tag;
    if (tag==2) { [self inspectRanges:self.bleedIssues title:@"Objects short of bleed"]; return; }
    if (tag==8) { if (self.previewSections) self.previewSections(); return; }
    NSArray *keys=@[@"watermark",@"guides",@"",@"screenPaper",@"printPaper",@"titlePage",@"lineNumbers",@"boxes"];
    NSArray *details=@[@"Text, opacity %, angle in degrees, include in final PDF (1 or 0). Applies to this chapter.",
        @"Trim distance from sheet edge and bleed allowance, in points.",@"",
        @"Hex colors for screen background and border. Use – to omit one.",
        @"Hex colors for printed background and border. Use – to omit one.",
        @"Title | subtitle | author | edition | imprint. Insert editable blocks before the first page.",
        @"Restart every N pages (0 for continuous), skip blank lines (1 or 0). Shown in print and proof.",
        @"First page, last page, x, y, width, height in points. Boxes flow across existing pages. Red marks overset text."];
    NSArray *defaults=@[@"Draft,12,-32,0",@"18,9",@"",@"FFFCF5,D8C8B4",@"FFFFFF,6E6C69",@"Title | Subtitle | Author | First edition | Imprint",@"1,1",@"1,2,22,43,75,128"];
    NSString *key=keys[tag], *initial=self.publicationOptions[key] ?: defaults[tag];
    if (!tag) {
        NSArray *a=[self.currentAttributes[@"BLWatermark"] componentsSeparatedByString:@"\n"];
        if (a.count==4) initial=[@[a[3],a[0],a[1],a[2]] componentsJoinedByString:@","];
    }
    NSString *detail=[details[tag] stringByAppendingString:tag==5 ? @"" : @" Clear to remove."];
    BLTextPromptWithAction(self.window,sender.title,detail,initial,tag==7 ? @"Next" : @"Apply",^(NSString *s){
        if (!tag) { [self setWatermark:s]; return; }
        if (tag==5) { [self insertTitlePage:s]; return; }
        if (!s.length) { [self setPublicationValue:nil key:key]; return; }
        NSArray *a=[s componentsSeparatedByString:@","];
        if (tag==7 && paperParameters(s,6) && [a[0] integerValue]>=1 && [a[1] integerValue]>=[a[0] integerValue] && [a[1] integerValue]-[a[0] integerValue]<=1000) {
            BLTextPrompt(self.window,@"Text box chain",@"Text flows into the next page’s box. Check the final box for overflow.",self.publicationOptions[@"boxText"] ?: @"",^(NSString *text){
                [self.undoManager beginUndoGrouping];
                [self setPublicationValue:s key:key]; [self setPublicationValue:text key:@"boxText"];
                [self.undoManager endUndoGrouping];
            }); return;
        }
        if ((tag==1 && paperParameters(s,2) && [a[0] doubleValue]>=[a[1] doubleValue] && [a[1] doubleValue]>=0 && [a[0] doubleValue]<=144) ||
            (tag==6 && paperParameters(s,2) && [a[0] integerValue]>=0) ||
            ((tag==3 || tag==4) && a.count==2 && (paperInk(a[0]) || paperInk(a[1]))))
            [self setPublicationValue:s key:key];
        else BLMessage(self.window,@"Check the settings",details[tag]);
    });
}

// Every paragraph rule reports the *line that actually moved*. Looking at
// the first character of each fragment handles runs with different fonts,
// inline graphics and the final two lines moved by widow control.
- (NSArray *)breakAnchors:(NSRange)range {
    if (!self.paperSize.width || !range.length) return @[];
    NSUInteger end=NSMaxRange(range);
    if (end<self.string.length) end=NSMaxRange([self.string paragraphRangeForRange:NSMakeRange(end,0)]);
    NSLayoutManager *layout=self.layoutManager;
    NSRange glyphs=[layout glyphRangeForCharacterRange:NSMakeRange(range.location,end-range.location) actualCharacterRange:NULL];
    NSMutableArray *anchors=[NSMutableArray array];
    for (NSUInteger i=glyphs.location;i<NSMaxRange(glyphs);) {
        NSRange line;
        NSRect rect=[layout lineFragmentRectForGlyphAtIndex:i effectiveRange:&line];
        if (NSMaxRange(line)<=i) break;
        NSRange chars=[layout characterRangeForGlyphRange:line actualGlyphRange:NULL];
        [anchors addObject:@[[NSValue valueWithRange:chars],@(floor(NSMinY(rect)/(self.paperSize.height+pageGap)))]];
        i=NSMaxRange(line);
    }
    return anchors;
}
- (NSRange)movedBreak:(NSArray *)anchors range:(NSRange)range {
    for (NSArray *entry in anchors) {
        NSRange chars=[entry[0] rangeValue];
        if (chars.location>=self.string.length) continue;
        NSUInteger glyph=[self.layoutManager glyphIndexForCharacterAtIndex:chars.location];
        NSRect rect=[self.layoutManager lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
        if (floor(NSMinY(rect)/(self.paperSize.height+pageGap))!=[entry[1] doubleValue]) return chars;
    }
    return range;
}

- (void)editChain:(NSMenuItem *)sender {
    NSString *key=sender.representedObject ?: [@"Chain/" stringByAppendingString:NSUUID.UUID.UUIDString];
    NSString *value=self.publicationOptions[key] ?: @"1,24,20,150,26;2,340,20,180,26\n";
    NSRange split=[value rangeOfString:@"\n"];
    if (split.location==NSNotFound) return;
    NSString *spec=[value substringToIndex:split.location],*text=[value substringFromIndex:NSMaxRange(split)];
    BLTextPromptWithAction(self.window,@"Linked text boxes",@"For each box enter page, x, y, width and height. Separate boxes with ; in page order. Clear the field to remove the chain.",spec,@"Next",^(NSString *s){
        if (!s.length) {
            if (self.publicationOptions[key]) BLConfirmDeletion(self.window,@"Remove text boxes?",@"This removes this chain and its text.",@"Remove",^{ [self setPublicationValue:nil key:key]; });
            return;
        }
        NSArray *boxes=chainBoxes(s);
        NSArray *sheets=[self compose:self.textStorage size:[self.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue] margins:self.paperMargins sections:[NSMutableArray array]];
        for (NSArray *a in boxes) {
            NSUInteger n=(NSUInteger)MAX(0,[a[0] integerValue]);
            NSSize sheet=n<=sheets.count ? [sheets[n-1][2] sizeValue] : NSZeroSize;
            if ([a[1] doubleValue]+[a[3] doubleValue]>sheet.width || [a[2] doubleValue]+[a[4] doubleValue]>sheet.height || ![sheets[n-1][1] count]) {
                BLMessage(self.window,@"Box outside the page",@"Place each box within an existing, nonblank sheet."); return;
            }
        }
        if (!boxes.count) { BLMessage(self.window,@"Check box coordinates",@"Example for two pages\n1,24,24,100,24;2,30,20,160,30"); return; }
        BLTextPrompt(self.window,@"Flowing text",@"Text continues into the following boxes. A red number at the final box shows any characters left over.",text,^(NSString *body){
            [self setPublicationValue:[NSString stringWithFormat:@"%@\n%@",s,body] key:key];
        });
    });
}
