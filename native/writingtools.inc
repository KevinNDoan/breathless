// Document commands share the editor's standard undo and save notifications.
// Reading preferences never alter the print view or the stored body.
@interface BLReadingLine : NSView
@end
@implementation BLReadingLine
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
- (void)drawRect:(NSRect)rect {
    [[NSColor.whiteColor colorWithAlphaComponent:.44] setFill];
    NSRectFillUsingOperation(rect,NSCompositingOperationSourceOver);
}
@end

@interface BLGuideOverlay : NSView
@end
@implementation BLGuideOverlay
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
@end

static NSMenuItem *writingItem(NSMenu *menu,id view,NSString *title,NSString *key,id value,BOOL checked) {
    NSMenuItem *item=[menu addItemWithTitle:title action:@selector(writingCommand:) keyEquivalent:@""];
    item.target=view; item.identifier=key; item.representedObject=value; item.state=checked;
    return item;
}

static NSMenu *writingSubmenu(NSMenu *menu,NSString *title) {
    NSMenu *sub=[[NSMenu alloc] initWithTitle:title];
    sub.autoenablesItems=NO;
    [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu=sub;
    return sub;
}

static NSString *passage(NSString *text) {
    NSString *summary=[[text componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] componentsJoinedByString:@" "];
    if (summary.length<=54) return summary;
    return [[summary substringToIndex:NSMaxRange([summary rangeOfComposedCharacterSequenceAtIndex:51])] stringByAppendingString:@"…"];
}

static NSArray *sessionClips(void) {
    static NSMutableArray *history;
    if (!history) history=[NSMutableArray array];
    while (history.count && [history.lastObject[@"until"] timeIntervalSinceNow]<=0) [history removeLastObject];
    return history;
}

static NSString *cleanPaste(NSString *text) {
    text=[text stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"];
    text=[text stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
    // ZWJ and ZWNJ are significant in many scripts and emoji sequences.
    for (NSString *s in @[@"\u200B",@"\uFEFF",@"\u2060"]) text=[text stringByReplacingOccurrencesOfString:s withString:@""];
    return text;
}

static NSString *expandSnippet(NSString *source, NSString *selection, NSString *title) {
    NSDate *today=NSDate.date;
    NSDictionary *values=@{@"date":[NSDateFormatter localizedStringFromDate:today dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterNoStyle],
        @"time":[NSDateFormatter localizedStringFromDate:today dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterShortStyle],
        @"name":NSFullUserName() ?: @"", @"title":title ?: @"", @"selection":selection ?: @""};
    NSMutableString *text=source.mutableCopy;
    NSRegularExpression *tokens=[NSRegularExpression regularExpressionWithPattern:@"\\{(date|time|name|title|selection)\\}" options:0 error:NULL];
    for (NSTextCheckingResult *token in [tokens matchesInString:source options:0 range:NSMakeRange(0,source.length)].reverseObjectEnumerator)
        [text replaceCharactersInRange:token.range withString:values[[source substringWithRange:[token rangeAtIndex:1]]]];
    return text;
}

static NSDictionary *styleRecord(NSDictionary *attributes) {
    NSFont *font=attributes[NSFontAttributeName] ?: bodyFont();
    NSParagraphStyle *p=attributes[NSParagraphStyleAttributeName];
    NSColor *c=[attributes[NSForegroundColorAttributeName] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return @{@"font":font.fontName,@"size":@(font.pointSize),@"spacing":@(p.lineHeightMultiple),
        @"line":@(p.lineSpacing),@"before":@(p.paragraphSpacingBefore),@"after":@(p.paragraphSpacing),
        @"align":@(p.alignment),@"red":@(c.redComponent),@"green":@(c.greenComponent),@"blue":@(c.blueComponent),
        @"underline":attributes[NSUnderlineStyleAttributeName] ?: @0,@"strike":attributes[NSStrikethroughStyleAttributeName] ?: @0};
}

static void applyStyleValues(NSDictionary *record,NSMutableDictionary *attrs,NSInteger level) {
    NSFont *font=[NSFont fontWithName:record[@"font"] size:[record[@"size"] doubleValue]];
    if (font) attrs[NSFontAttributeName]=font;
    attrs[NSForegroundColorAttributeName]=[NSColor colorWithSRGBRed:[record[@"red"] doubleValue]
        green:[record[@"green"] doubleValue] blue:[record[@"blue"] doubleValue] alpha:1];
    attrs[NSUnderlineStyleAttributeName]=record[@"underline"];
    attrs[NSStrikethroughStyleAttributeName]=record[@"strike"];
    if (level<0) return;
    NSMutableParagraphStyle *p=[attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [NSMutableParagraphStyle new];
    p.headerLevel=level;
    p.lineHeightMultiple=[record[@"spacing"] doubleValue];
    p.lineSpacing=[record[@"line"] doubleValue];
    p.paragraphSpacingBefore=[record[@"before"] doubleValue]; p.paragraphSpacing=[record[@"after"] doubleValue];
    p.alignment=[record[@"align"] integerValue];
    attrs[NSParagraphStyleAttributeName]=p;
}

static NSDictionary *writingDefaults(NSString *key) {
    return [NSUserDefaults.standardUserDefaults dictionaryForKey:key] ?: @{};
}

static void setWritingDefault(NSString *key,NSString *name,id value) {
    NSMutableDictionary *options=writingDefaults(key).mutableCopy;
    options[name]=value;
    [NSUserDefaults.standardUserDefaults setObject:options forKey:key];
}

// Query the selected typeface first. Features that aren't present should
// not become no-op toggles or silently select a different typeface.
static NSArray *typeFeatures(NSFont *font) {
    if (!font) return @[];
    NSArray *available=CFBridgingRelease(CTFontCopyFeatures((__bridge CTFontRef)font));
    NSMutableArray *output=[NSMutableArray array];
    for (NSDictionary *group in available) {
        NSNumber *type=group[(__bridge NSString *)kCTFontFeatureTypeIdentifierKey];
        if (![type isKindOfClass:NSNumber.class]) continue;
        for (NSDictionary *option in group[(__bridge NSString *)kCTFontFeatureTypeSelectorsKey]) {
            NSNumber *n=option[(__bridge NSString *)kCTFontFeatureSelectorIdentifierKey];
            NSString *title=option[(__bridge NSString *)kCTFontFeatureSelectorNameKey];
            if (![n isKindOfClass:NSNumber.class] || ![title isKindOfClass:NSString.class] || !title.length) continue;
            if (type.integerValue==kNumberSpacingType || type.integerValue==kLigaturesType ||
                type.integerValue==kNumberCaseType || type.integerValue==kFractionsType ||
                type.integerValue==kLowerCaseType || type.integerValue==kUpperCaseType)
                [output addObject:@[title,type,n]];
        }
    }
    return output;
}
static NSDictionary *opticalAxis(NSFont *font) {
    if (!font) return nil;
    NSArray *axes=CFBridgingRelease(CTFontCopyVariationAxes((__bridge CTFontRef)font));
    for (NSDictionary *axis in axes) {
        NSNumber *key=axis[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
        if (key.unsignedIntValue==0x6F70737A) return axis; // 'opsz'
    }
    return nil;
}


@implementation BLWritingView

- (instancetype)initWithFrame:(NSRect)frame textContainer:(NSTextContainer *)container {
    if ((self=[super initWithFrame:frame textContainer:container])) balanceLineSpacing(self.layoutManager);
    return self;
}

- (void)applyPreferences {
    NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
    self.caretThickness=[defaults doubleForKey:@"BLCaretWidth"] ?: 1.5;
    self.steadyCaret=[defaults boolForKey:@"BLCaretSteady"];
    self.darkCaret=[defaults boolForKey:@"BLCaretDark"];
    self.readingGuide=[defaults boolForKey:@"BLReadingLine"];
    self.linePosition=[defaults doubleForKey:@"BLTypewriterPosition"];
    self.pageTint=[defaults boolForKey:@"BLWarmPaper"] ? BLRGB(0xFCF7EA) : nil;
    [self.lineGuide removeFromSuperview]; self.lineGuide=nil;
    [self stopCaretMotion];
    self.needsDisplay=YES;
}

- (void)trackReadingLine:(NSRect)line typing:(BOOL)typing {
    if (!self.viewport.width || self.hasMarkedText) return;
    if (self.linePosition>0 && typing && !self.adjustingScroll) {
        self.adjustingScroll=YES;
        NSPoint p=self.visibleRect.origin;
        p.y=MAX(0,NSMidY(line)-self.linePosition*NSHeight(self.visibleRect));
        [self scrollPoint:p];
        self.adjustingScroll=NO;
    }
    if (!self.readingGuide) return;
    if (!self.lineGuide) {
        self.lineGuide=[BLGuideOverlay new];
        [self.lineGuide setAccessibilityElement:NO];
        for (NSUInteger i=0;i<2;i++) {
            BLReadingLine *shade=[BLReadingLine new];
            [shade setAccessibilityElement:NO]; [self.lineGuide addSubview:shade];
        }
        [self addSubview:self.lineGuide positioned:NSWindowBelow relativeTo:nil];
    }
    self.lineGuide.hidden=NO;
    self.lineGuide.frame=self.visibleRect;
    NSRect bounds=self.lineGuide.bounds;
    CGFloat y=NSMinY(line)-NSMinY(self.visibleRect), x=self.textContainerOrigin.x-NSMinX(self.visibleRect);
    // Overlay is non-flipped. Its upper and lower shades leave the active line clear.
    self.lineGuide.subviews[0].frame=NSMakeRect(x,NSHeight(bounds)-y+1,self.textContainer.size.width,MAX(0,y-1));
    self.lineGuide.subviews[1].frame=NSMakeRect(x,0,self.textContainer.size.width,MAX(0,NSHeight(bounds)-y-NSHeight(line)-1));
}

- (BLPrintedPages *)galleryLayout {
    [self finishIdlePagination];
    BLPrintedPages *print=[BLPrintedPages new];
    print.pages=(BLPageContainer *)self.textContainer;
    print.content=self.textStorage;
    print.margins=self.paperMargins;
    print.running=self.running.count ? self.running : @{rootSection:@{}};
    print.sections=self.currentSections;
    NSUInteger count=print.pages.pageCount;
    print.frame=NSMakeRect(0,0,self.paperSize.width,count*(self.paperSize.height+pageGap));
    if (!self.pageCache) self.pageCache=[[BLThumbnailCache alloc] initWithStorage:self.textStorage];
    [self.pageCache prepare:self pages:count];
    return print;
}
- (NSImage *)thumbnailForPage:(NSUInteger)page {
    BLPrintedPages *layout=[self galleryLayout];
    return [self.pageCache thumbnail:page layout:layout];
}
- (void)showGallery:(BOOL)facing {
    [self finishIdlePagination];
    NSSize paper=self.paperSize;
    if (!self.window || !paper.width) return;
    [self.gallery close];
    BLPageGallery *gallery=[BLPageGallery new];
    BLPrintedPages *print=[self galleryLayout];
    gallery.printed=print; gallery.paper=paper; gallery.editor=self;
    gallery.facing=facing;
    gallery.cover=![NSUserDefaults.standardUserDefaults boolForKey:@"BLNoBookCover"];
    gallery.gutter=MIN(MAX(0,MIN(print.margins.left,print.margins.right)-4),[NSUserDefaults.standardUserDefaults doubleForKey:@"BLBookGutter"]);
    CGFloat height=MIN(760,MAX(145,NSHeight(self.window.contentView.bounds)-148));
    CGFloat width=MIN(facing ? 940 : 145,MAX(130,NSWidth(self.window.contentView.bounds)-148));
    gallery.scale=MIN((width-32)/(facing ? 2 : 1)/paper.width,(height-40)/paper.height);
    NSUInteger count=print.pages.pageCount;
    NSUInteger rows=facing ? (count+1+gallery.cover)/2 : count;
    CGFloat h=rows*gallery.rowHeight+6;
    gallery.frame=NSMakeRect(0,0,width,h);
    gallery.current=MIN(count,MAX(1,1+floor(NSMidY(self.visibleRect)/(paper.height+pageGap))));
    [gallery setAccessibilityLabel:facing ? @"Facing pages" : @"Page thumbnails"];
    [gallery setAccessibilityHelp:@"Use arrow keys to navigate and press Return to close."];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,width,MIN(h,height))];
    scroll.documentView=gallery;
    scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES;
    NSViewController *vc=[NSViewController new]; vc.view=scroll;
    self.gallery=[NSPopover new]; self.gallery.behavior=NSPopoverBehaviorTransient;
    self.gallery.contentViewController=vc; self.gallery.animates=BLMotionEnabled();
    gallery.popover=self.gallery;
    NSRect area=self.visibleRect;
    [self.gallery showRelativeToRect:NSMakeRect(NSMinX(area)+6,NSMidY(area),1,1) ofView:self preferredEdge:NSMaxXEdge];
    [gallery scrollRectToVisible:[gallery frameForPage:gallery.current]];
    [gallery.window makeFirstResponder:gallery];
}

- (NSArray<NSString *> *)headingNumbersWithContents:(NSAttributedString *)contents range:(NSRange)range {
    NSTextStorage *body=[[NSTextStorage alloc] initWithAttributedString:self.textStorage];
    [body replaceCharactersInRange:range withAttributedString:contents];
    if (self.usesSectionLayout) {
        NSMutableArray *sections=[NSMutableArray array];
        NSArray *pages=[self compose:body size:self.paperSize margins:self.paperMargins sections:sections];
        NSMutableArray *numbers=[NSMutableArray array];
        BLEnumerateHeadings(body,^(NSString *heading, NSRange p, NSInteger level, NSUInteger occurrence, BOOL *stop){
            (void)heading; (void)level; (void)occurrence; (void)stop;
            NSUInteger page=[self printedPage:p.location inSheets:pages];
            [numbers addObject:pageNumber(self.running,sections,page)];
        });
        return numbers;
    }
    NSLayoutManager *layout=[NSLayoutManager new];
    [body addLayoutManager:layout];
    BLPageContainer *pages=[[BLPageContainer alloc] initWithSize:NSMakeSize(self.textContainer.size.width,CGFLOAT_MAX)];
    pages.sheetHeight=self.paperSize.height;
    pages.printableHeight=pages.sheetHeight-self.paperMargins.top-self.paperMargins.bottom;
    pages.lineFragmentPadding=0;
    [layout addTextContainer:pages];
    [pages paginateNotes];
    [layout ensureLayoutForTextContainer:pages];
    CGFloat stride=pages.sheetHeight+pageGap;
    NSArray *sections=pageSections(layout,stride,self.running);
    NSMutableArray *numbers=[NSMutableArray array];
    BLEnumerateHeadings(body,^(NSString *heading, NSRange p, NSInteger level, NSUInteger occurrence, BOOL *stop){
        (void)heading; (void)level; (void)occurrence; (void)stop;
        NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:p.location];
        CGFloat y=NSMinY([layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL]);
        NSUInteger page=1+floor(y/stride);
        [numbers addObject:pageNumber(self.running,sections,page)];
    });
    return numbers;
}

- (void)applyNewDocumentDefaults {
    NSDictionary *settings=writingDefaults(@"BLNewDocument");
    if (self.string.length || !self.editable || !settings.count) return;
    self.documentDefaults=settings;
    self.typingAttributes=self.bodyAttributes;
    NSString *paper=settings[@"paper"];
    if (paper && ([BLWritingView.paperNames containsObject:paper] || customPaper(paper).width)) self.storedPaper=paper;
    [self didChangeText];
    if (self.formatChanged) self.formatChanged();
}

- (void)applyStyleRecord:(NSDictionary *)record toRange:(NSRange)range level:(NSInteger)level {
    [self transformRange:range name:level<0 ? @"Character Style" : @"Paragraph Style" transform:^(NSMutableDictionary *attrs) {
        if (!attrs[NSAttachmentAttributeName]) applyStyleValues(record,attrs,level);
    }];
}
- (void)applyFollowingStyle:(NSInteger)level {
    NSInteger next=[writingDefaults(@"BLFollowingHeading")[@(level).stringValue] integerValue];
    self.typingAttributes=self.bodyAttributes;
    if (next<1 || next>6) return;
    NSDictionary *record=writingDefaults(@"BLParagraphStyles")[@(next).stringValue];
    NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
    if (record) applyStyleValues(record,attrs,next);
    else {
        NSMutableParagraphStyle *p=[attrs[NSParagraphStyleAttributeName] mutableCopy];
        p.headerLevel=next; p.paragraphSpacingBefore=10; p.paragraphSpacing=8;
        attrs[NSParagraphStyleAttributeName]=p;
        attrs[NSFontAttributeName]=[NSFontManager.sharedFontManager convertFont:bodyFont()
            toSize:[@[@0,@21,@17,@14,@13,@12,@11][next] doubleValue]];
    }
    self.typingAttributes=attrs;
}

// Move a parent and its descendants as a unit. A child moving upward may
// pass a sibling's subtree, but may not become an orphan above its parent.
- (NSRange)includingListChildren:(NSRange)range depth:(NSInteger)depth {
    while (NSMaxRange(range)<self.string.length) {
        NSUInteger at=NSMaxRange(range);
        NSDictionary *meta=listMetadata(self.textStorage,at);
        if (!meta || [meta[@"depth"] integerValue]<=depth) break;
        range.length+=[self.string paragraphRangeForRange:NSMakeRange(at,0)].length;
    }
    return range;
}
// After the exact permutation has relocated the discussion anchors, change
// only generated prefixes. This lets TextKit shift the anchors normally even
// if a marker grows or shrinks (for example ix → x).
- (void)renumberMovedRows:(NSRange)range {
    BLListBlock *block=[[BLListBlock alloc] initWithView:self selection:range];
    NSUInteger counters[BLLevels]={0};
    NSUInteger offset=block.region.location;
    NSRange selection=self.selectedRange;
    for (BLListLine *row in block.rows) {
        NSInteger level=row.style ? row.depth : 0;
        for (NSInteger j=level+1;j<BLLevels;j++) counters[j]=0;
        NSUInteger length=row.prefixLength+row.body.length+row.ending.length;
        if (ordered(row.style)) {
            if (!counters[level] && row.legacy>1 && !row.start) row.start=row.legacy;
            NSUInteger number=counters[level]=row.start ?: counters[level]+1;
            NSString *prefix=marker(row.style,number);
            if (![prefix isEqual:[self.string substringWithRange:NSMakeRange(offset,row.prefixLength)]]) {
                NSMutableAttributedString *fresh=[NSMutableAttributedString new];
                NSUInteger head=[row appendTo:fresh ordinal:number];
                NSAttributedString *replacement=[fresh attributedSubstringFromRange:NSMakeRange(0,head)];
                if (![self replaceRange:NSMakeRange(offset,row.prefixLength) with:replacement name:@"Renumber List"]) return;
                NSInteger delta=(NSInteger)head-(NSInteger)row.prefixLength;
                if (offset<selection.location) selection.location+=delta;
                else if (offset<NSMaxRange(selection)) selection.length+=delta;
                length+=delta;
                NSParagraphStyle *style=[fresh attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
                [self transformRange:NSMakeRange(offset,length) name:@"Renumber List" transform:^(NSMutableDictionary *attributes){
                    attributes[NSParagraphStyleAttributeName]=style;
                }];
            }
        } else counters[level]=0;
        offset+=length;
    }
    self.selectedRange=selection;
    [self scrollRangeToVisible:selection];
}
- (void)moveParagraphs:(BOOL)down {
    NSRange selected=self.paragraphRange;
    NSString *s=self.string;
    if (!self.editable || !selected.length || (down ? NSMaxRange(selected)>=s.length : !selected.location)) return;
    NSDictionary *root=listMetadata(self.textStorage,selected.location);
    NSInteger depth=[root[@"depth"] integerValue];
    if (root) {
        // A mixed selection can include an ancestor of its starting row.
        for (NSUInteger i=selected.location;i<NSMaxRange(selected);i=NSMaxRange([s paragraphRangeForRange:NSMakeRange(i,0)]))
            depth=MIN(depth,[listMetadata(self.textStorage,i)[@"depth"] integerValue]);
        selected=[self includingListChildren:selected depth:depth];
        if (down && NSMaxRange(selected)>=s.length) return;
    }
    NSRange adjacent=[s paragraphRangeForRange:NSMakeRange(down ? NSMaxRange(selected) : selected.location-1,0)];
    NSDictionary *neighbor=listMetadata(self.textStorage,adjacent.location);
    if (neighbor && down) adjacent=[self includingListChildren:adjacent depth:[neighbor[@"depth"] integerValue]];
    if (!down) while (neighbor && [neighbor[@"depth"] integerValue]>depth && adjacent.location) {
        NSRange previous=[s paragraphRangeForRange:NSMakeRange(adjacent.location-1,0)];
        if (!listMetadata(self.textStorage,previous.location)) break;
        adjacent=NSUnionRange(previous,adjacent);
        neighbor=listMetadata(self.textStorage,adjacent.location);
    }
    if (depth>0 && (!neighbor || [neighbor[@"depth"] integerValue]<depth)) return;
    NSRange span=NSUnionRange(selected,adjacent);
    if (!adjacent.length || [s rangeOfString:@"\f" options:0 range:span].length || [s rangeOfString:@"\u2063" options:0 range:span].length) return;
    for (NSUInteger i=span.location;i<NSMaxRange(span);i=NSMaxRange([s paragraphRangeForRange:NSMakeRange(i,0)])) {
        if ([self tableCellAt:i]) { NSBeep(); return; }
    }
    NSRange first=down ? selected : adjacent, second=down ? adjacent : selected;
    // Numbered siblings keep the markers in their original positions. Only
    // their bodies move, even across a 9 → 10 width change.
    NSDictionary *left=listMetadata(self.textStorage,first.location), *right=listMetadata(self.textStorage,second.location);
    if (ordered(left[@"style"]) && [left[@"style"] isEqual:right[@"style"]] && [left[@"depth"] isEqual:right[@"depth"]] &&
        NSEqualRanges(adjacent,[s paragraphRangeForRange:NSMakeRange(adjacent.location,0)]) &&
        NSEqualRanges(selected,[s paragraphRangeForRange:NSMakeRange(selected.location,0)])) {
        NSUInteger l=first.location+[left[@"marker"] length], r=second.location+[right[@"marker"] length], endL,endR;
        [s getParagraphStart:NULL end:NULL contentsEnd:&endL forRange:first];
        [s getParagraphStart:NULL end:NULL contentsEnd:&endR forRange:second];
        NSMutableArray *parts=[NSMutableArray array];
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        for (NSValue *source in @[[NSValue valueWithRange:NSMakeRange(first.location,l-first.location)],
                                  [NSValue valueWithRange:NSMakeRange(r,endR-r)],
                                  [NSValue valueWithRange:NSMakeRange(endL,r-endL)],
                                  [NSValue valueWithRange:NSMakeRange(l,endL-l)],
                                  [NSValue valueWithRange:NSMakeRange(endR,NSMaxRange(second)-endR)]]) {
            if (!source.rangeValue.length) continue;
            [parts addObject:source];
            [out appendAttributedString:[self.textStorage attributedSubstringFromRange:source.rangeValue]];
        }
        void (^applyList)(void)=^{
            if ([self replaceRange:span with:out name:@"Move List Item"]) {
                NSUInteger at=down ? l+(endR-r)+(r-endL) : l;
                self.selectedRange=NSMakeRange(at,down ? endL-l : endR-r);
            }
        };
        if (self.reorderText) self.reorderText(parts,span,applyList);
        else applyList();
        return;
    }
    NSMutableAttributedString *a=[[self.textStorage attributedSubstringFromRange:first] mutableCopy];
    NSMutableAttributedString *b=[[self.textStorage attributedSubstringFromRange:second] mutableCopy];
    NSMutableArray *sources=[@[[NSValue valueWithRange:second],[NSValue valueWithRange:first]] mutableCopy];
    if (![b.string hasSuffix:@"\n"] && [a.string hasSuffix:@"\n"]) {
        [sources removeLastObject];
        [sources addObject:[NSValue valueWithRange:NSMakeRange(NSMaxRange(first)-1,1)]];
        if (first.length>1) [sources addObject:[NSValue valueWithRange:NSMakeRange(first.location,first.length-1)]];
        NSDictionary *attributes=[b attributesAtIndex:b.length-1 effectiveRange:NULL];
        [b appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attributes]];
        [a deleteCharactersInRange:NSMakeRange(a.length-1,1)];
    }
    NSUInteger position=span.location+(down ? b.length : 0), length=down ? a.length : b.length;
    [b appendAttributedString:a];
    void (^apply)(void)=^{
        if ([self replaceRange:span with:b name:down ? @"Move Paragraph Down" : @"Move Paragraph Up"])
            self.selectedRange=NSMakeRange(position,length);
    };
    BOOL list=root || neighbor || (span.location && listMetadata(self.textStorage,[s paragraphRangeForRange:NSMakeRange(span.location-1,0)].location)) ||
        (NSMaxRange(span)<s.length && listMetadata(self.textStorage,NSMaxRange(span)));
    if (list) [self.undoManager beginUndoGrouping];
    if (self.reorderText) self.reorderText(sources,span,apply);
    else apply();
    if (list) {
        [self renumberMovedRows:span];
        [self.undoManager setActionName:down ? @"Move Paragraph Down" : @"Move Paragraph Up"];
        [self.undoManager endUndoGrouping];
    }
}

- (void)selectOccurrence:(BOOL)skip {
    NSRange first=self.selectedRange;
    if (!first.length) {
        if (first.location>=self.string.length) return;
        first=[self selectionRangeForProposedRange:first granularity:NSSelectByWord];
        if (first.length) self.selectedRange=first;
        return;
    }
    NSMutableArray<NSValue *> *ranges=self.selectedRanges.mutableCopy;
    NSString *term=[self.string substringWithRange:first];
    if ([term containsString:@"\uFFFC"] || [term containsString:@"\u2063"] || [term containsString:@"\n"]) return;
    NSUInteger start=NSMaxRange(ranges.lastObject.rangeValue);
    NSRange match=[self.string rangeOfString:term options:NSLiteralSearch range:NSMakeRange(start,self.string.length-start)];
    if (!match.length) { NSBeep(); return; }
    if (skip) [ranges removeLastObject];
    [ranges addObject:[NSValue valueWithRange:match]];
    self.selectedRanges=ranges;
    self.occurrences=self.selectedRanges; self.occurrenceTerm=term;
    [self scrollRangeToVisible:match];
}

- (void)captureClipboardSelection {
    if (![NSUserDefaults.standardUserDefaults boolForKey:@"BLClipShelf"] || !self.selectedRange.length || self.selectedRange.length>200000) return;
    NSMutableArray *clips=(NSMutableArray *)sessionClips();
    NSAttributedString *clip=[self.textStorage attributedSubstringFromRange:self.selectedRange];
    if ([clip.string containsString:@"\uFFFC"] || [clip.string containsString:@"\u2063"]) return;
    if (clips.count && [clips.firstObject[@"text"] isEqual:clip]) [clips removeObjectAtIndex:0];
    [clips insertObject:@{@"text":clip,@"until":[NSDate dateWithTimeIntervalSinceNow:600]} atIndex:0];
    if (clips.count>12) [clips removeLastObject];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,601*NSEC_PER_SEC),dispatch_get_main_queue(),^{ (void)sessionClips(); });
}
- (void)copy:(id)sender { [self captureClipboardSelection]; [super copy:sender]; }
- (void)cut:(id)sender {
    if (self.editable) [self captureClipboardSelection];
    NSDictionary *cut=[self.auditOptions[@"keepCuts"] boolValue] ? [self captureCut] : nil;
    NSUInteger length=self.string.length;
    [super cut:sender];
    if (cut && self.string.length<length) [self storeCut:cut];
}

- (void)clearPasteChoices {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(clearPasteChoices) object:nil];
    [self.pasteButton removeFromSuperview]; self.pasteButton=nil;
    self.lastRichPaste=nil; self.pasteDestination=nil;
}
- (void)offerPasteChoices:(NSRange)range attributes:(NSDictionary *)attrs {
    if (!range.length || NSMaxRange(range)>self.string.length || !self.viewport.width) return;
    NSString *text=[self.string substringWithRange:range];
    if ([text containsString:@"\uFFFC"] || [self tableCellAt:range.location] || [self tableCellAt:NSMaxRange(range)-1]) return;
    [self clearPasteChoices];
    self.lastRichPaste=[self.textStorage attributedSubstringFromRange:range];
    self.pasteDestination=attrs;
    self.pastedRange=range;
    NSRect pos=[self convertRect:[self.window convertRectFromScreen:[self firstRectForCharacterRange:NSMakeRange(NSMaxRange(range),0) actualRange:NULL]] fromView:nil];
    NSButton *button=[BLHoverButton new];
    button.image=[NSImage imageWithSystemSymbolName:@"doc.on.clipboard" accessibilityDescription:@"Paste options"];
    button.contentTintColor=BLAccent();
    button.target=self; button.action=@selector(showPasteOptions:);
    button.toolTip=@"Paste options (⌥⌘V)";
    CGFloat size=24/MAX(.25,self.enclosingScrollView.magnification ?: 1);
    button.frame=NSMakeRect(MIN(NSMaxX(pos)+3,NSMaxX(self.visibleRect)-size),NSMaxY(pos)+1,size,size);
    button.wantsLayer=YES; button.layer.cornerRadius=6; button.layer.backgroundColor=NSColor.whiteColor.CGColor;
    self.pasteButton=button; [self addSubview:button]; BLReveal(button,0,3);
    [self performSelector:@selector(clearPasteChoices) withObject:nil afterDelay:7];
}
- (NSMenu *)pasteChoices {
    NSMenu *menu=[NSMenu new];
    for (NSString *name in @[@"Keep Source Formatting",@"Match Destination Style",@"Plain Text"])
        writingItem(menu,self,name,@"pasteChoice",@(menu.numberOfItems),NO);
    return menu;
}
- (void)showPasteOptions:(NSButton *)sender { [BLGlassMenu show:self.pasteChoices below:sender]; }

- (void)changePaste:(NSInteger)index {
    NSRange r=self.pastedRange;
    NSAttributedString *source=self.lastRichPaste;
    if (!source || NSMaxRange(r)>self.string.length || ![[self.string substringWithRange:r] isEqual:source.string]) return;
    NSMutableDictionary *attrs=[(index==1 ? self.pasteDestination : self.bodyAttributes) mutableCopy];
    for (NSString *key in @[NSAttachmentAttributeName,@"BLEquation",NSLinkAttributeName,BLBookmarkAttribute,NSToolTipAttributeName])
        [attrs removeObjectForKey:key];
    NSAttributedString *result=index==0 ? source : [[NSAttributedString alloc] initWithString:source.string attributes:attrs];
    [self replaceRange:r with:result name:@"Paste Formatting"];
}

- (void)previewPlainPaste {
    NSString *text=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if (!text.length) { NSBeep(); return; }
    NSString *visible=text;
    for (NSArray *pair in @[@[@"\r",@"␍"],@[@"\n",@"↵\n"],@[@"\t",@"⇥"],@[@"\u200B",@"⟨ZWSP⟩"],@[@"\uFEFF",@"⟨BOM⟩"],@[@"\u2060",@"⟨WJ⟩"]])
        visible=[visible stringByReplacingOccurrencesOfString:pair[0] withString:pair[1]];
    BLChoice(self.window,@"Paste text",passage(visible),@"Clean & paste",@"Paste as is",^(BOOL clean){
        [self insertText:clean ? cleanPaste(text) : text replacementRange:self.selectedRange];
    });
}



- (NSMenu *)writingTools:(NSString *)group {
    NSMenu *m=[[NSMenu alloc] initWithTitle:group]; m.autoenablesItems=NO;
    NSUserDefaults *preferences=NSUserDefaults.standardUserDefaults;
    BOOL rich=self.editable;
    if ([group isEqual:@"Writing"]) {
        [m addItemWithTitle:@"Revise" action:nil keyEquivalent:@""].submenu=self.revisionMenu;
        [m addItemWithTitle:@"Language checks" action:nil keyEquivalent:@""].submenu=self.auditMenu;
        [m addItem:NSMenuItem.separatorItem];
        writingItem(m,self,@"Move Paragraph Up",@"moveUp",nil,NO).enabled=rich;
        writingItem(m,self,@"Move Paragraph Down",@"moveDown",nil,NO).enabled=rich;
        NSMenu *shortcuts=writingSubmenu(m,@"Move Paragraph Shortcut");
        NSInteger current=[preferences integerForKey:@"BLMoveParagraphShortcut"];
        for (NSString *name in @[@"Control-Option ↑ / ↓",@"Command-Option ↑ / ↓",@"Control-Shift ↑ / ↓",@"Off"]) {
            NSInteger i=shortcuts.numberOfItems;
            writingItem(shortcuts,self,name,@"BLMoveParagraphShortcut",@(i),i==current);
        }
        [m addItem:NSMenuItem.separatorItem];
        writingItem(m,self,@"Select Next Occurrence",@"selectNext",nil,NO);
        writingItem(m,self,@"Skip Occurrence",@"skipNext",nil,NO);
        writingItem(m,self,@"Preview & Clean Paste…",@"cleanPaste",nil,NO).enabled=rich;
        writingItem(m,self,@"Paste PDF Page…",@"pdfPaste",nil,NO).enabled=rich;
        NSArray *figures=self.figureKeys;
        if (figures.count) {
            NSMenu *links=writingSubmenu(m,@"Figure References");
            for (NSString *key in figures) writingItem(links,self,[NSString stringWithFormat:@"Figure %ld",links.numberOfItems+1],@"linkFigure",key,NO);
            [links addItem:NSMenuItem.separatorItem];
            writingItem(links,self,@"Refresh Numbering",@"renumberFigures",nil,NO);
        }
        NSMenu *shelf=writingSubmenu(m,@"Clipboard Shelf");
        BOOL enabled=[preferences boolForKey:@"BLClipShelf"];
        writingItem(shelf,self,@"Keep Recent Text for 10 Minutes",@"shelf",nil,enabled);
        if (enabled) {
            [shelf addItem:NSMenuItem.separatorItem];
            for (NSDictionary *clip in sessionClips()) {
                NSAttributedString *s=clip[@"text"];
                writingItem(shelf,self,passage(s.string),@"clip",s,NO).enabled=rich;
            }
            writingItem(shelf,self,@"Clear Clipboard Shelf",@"clearShelf",nil,NO).enabled=sessionClips().count>0;
        }
        NSMenu *snippets=writingSubmenu(m,@"Text Snippets");
        writingItem(snippets,self,@"New Snippet…",@"newSnippet",nil,NO);
        NSDictionary *values=writingDefaults(@"BLSnippets");
        if (values.count) {
            NSMenu *remove=writingSubmenu(snippets,@"Delete");
            [snippets addItem:NSMenuItem.separatorItem];
            for (NSString *name in [values.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
                writingItem(snippets,self,name,@"snippet",values[name],NO).enabled=rich;
                writingItem(remove,self,name,@"deleteSnippet",name,NO);
            }
        }
        [m addItem:NSMenuItem.separatorItem];
        NSMenu *language=writingSubmenu(m,@"Spelling Language");
        writingItem(language,self,@"System Language",@"spellLanguage",nil,!self.spellingLanguage);
        for (NSString *name in NSSpellChecker.sharedSpellChecker.availableLanguages) {
            NSString *title=[NSLocale.currentLocale localizedStringForLocaleIdentifier:name] ?: name;
            writingItem(language,self,title,@"spellLanguage",name,[name isEqual:self.spellingLanguage]);
        }
        writingItem(m,self,@"Check Document Spelling…",@"spellDocument",nil,NO);
        writingItem(m,self,@"Exclude Passage from Spelling Check",@"spellExclude",nil,
            self.currentAttributes[@"BLSpellingExclude"]!=nil).enabled=rich && self.selectedRange.length>0;
        writingItem(m,self,@"Ignore Selected Spelling",@"ignoreWord",nil,NO).enabled=self.selectedRange.length>0;
        writingItem(m,self,@"Reset Ignored Words",@"resetIgnored",nil,NO);
    } else if ([group isEqual:@"Reading & Caret"]) {
        if (self.supportsPageElements && self.paperSize.width) {
            writingItem(m,self,@"Page Thumbnails",@"gallery",nil,NO);
            writingItem(m,self,@"Facing Pages Preview",@"facing",nil,NO);
            NSMenu *book=writingSubmenu(m,@"Facing Pages Options");
            writingItem(book,self,@"Separate Cover",@"BLNoBookCover",@(![preferences boolForKey:@"BLNoBookCover"]),![preferences boolForKey:@"BLNoBookCover"]);
            for (NSNumber *n in @[@0,@9,@18,@27,@36]) writingItem(book,self,[NSString stringWithFormat:@"%@ pt binding gutter",n],@"BLBookGutter",n,[preferences integerForKey:@"BLBookGutter"]==n.integerValue);
            [m addItem:NSMenuItem.separatorItem];
        }
        writingItem(m,self,@"Warm Paper",@"BLWarmPaper",nil,self.pageTint!=nil);
        writingItem(m,self,@"Preview Print Colors",@"truePaper",nil,NO).enabled=self.pageTint!=nil;
        writingItem(m,self,@"Reading Guide",@"BLReadingLine",nil,self.readingGuide);
        NSMenu *position=writingSubmenu(m,@"Keep Writing Line at");
        for (NSArray *choice in @[@[@"Natural position",@0],@[@"Upper third",@.33],@[@"Center",@.5],@[@"Lower third",@.67]])
            writingItem(position,self,choice[0],@"BLTypewriterPosition",choice[1],fabs([choice[1] doubleValue]-self.linePosition)<.001);
        [m addItem:NSMenuItem.separatorItem];
        writingItem(m,self,@"Steady Caret",@"BLCaretSteady",nil,self.steadyCaret);
        writingItem(m,self,@"High Contrast Caret",@"BLCaretDark",nil,self.darkCaret);
        for (NSArray *choice in @[@[@"Fine",@1],@[@"Regular",@1.5],@[@"Wide",@2.5],@[@"Extra Wide",@3.5]])
            writingItem(m,self,choice[0],@"BLCaretWidth",choice[1],self.caretThickness==[choice[1] doubleValue]);
    } else if ([group isEqual:@"Style Studio"]) {
        writingItem(m,self,@"Inspect Formatting…",@"inspect",nil,NO);
        writingItem(m,self,@"Typography Audit…",@"audit",nil,NO);
        if (self.supportsPageElements && self.paperSize.width) {
            NSMenu *flow=writingSubmenu(m,@"Page Breaks");
            for (NSArray *pair in @[@[@"Keep with Next",@"BLKeepNext"],@[@"Keep Lines Together",@"BLKeepTogether"],@[@"Prevent Widows & Orphans",@"BLWidowControl"]])
                writingItem(flow,self,pair[0],@"paragraphFlow",pair[1],self.currentAttributes[pair[1]]!=nil);
        }
        NSFont *font=self.currentAttributes[NSFontAttributeName];
        NSArray *features=typeFeatures(font);
        NSDictionary *axis=opticalAxis(font);
        if (features.count || axis) {
            NSMenu *variants=writingSubmenu(m,@"Typeface Features");
            NSArray *settings=[font.fontDescriptor objectForKey:NSFontFeatureSettingsAttribute];
            if (axis) writingItem(variants,self,@"Optical Size…",@"optical",axis,NO);
            for (NSArray *feature in features) {
                NSDictionary *choice=@{NSFontFeatureTypeIdentifierKey:feature[1],NSFontFeatureSelectorIdentifierKey:feature[2]};
                writingItem(variants,self,feature[0],@"typeFeature",choice,[settings containsObject:choice]);
            }
        }
        [m addItem:NSMenuItem.separatorItem];
        NSParagraphStyle *para=self.currentAttributes[NSParagraphStyleAttributeName];
        NSInteger level=para.headerLevel;
        NSString *title=level>0 ? [NSString stringWithFormat:@"Heading %ld",level] : @"Normal Text";
        NSString *key=@(level).stringValue;
        writingItem(m,self,[NSString stringWithFormat:@"Update %@ from Selection…",title],@"defineStyle",key,NO).enabled=rich;
        if (writingDefaults(@"BLParagraphStyles")[key])
            writingItem(m,self,[NSString stringWithFormat:@"Reset %@ for Future Use",title],@"forgetStyle",key,NO);
        if (level>0) {
            NSMenu *after=writingSubmenu(m,[title stringByAppendingString:@" Followed by"]);
            NSInteger choice=[writingDefaults(@"BLFollowingHeading")[key] integerValue];
            for (NSInteger i=0;i<=6;i++) writingItem(after,self,i ? [NSString stringWithFormat:@"Heading %ld",i] : @"Normal Text",
                @"nextHeading",@[key,@(i)],choice==i);
        }
        NSMenu *characters=writingSubmenu(m,@"Character Styles");
        writingItem(characters,self,@"Save Current Formatting…",@"saveCharacter",nil,NO);
        NSDictionary *styles=writingDefaults(@"BLCharacterStyles");
        if (styles.count) {
            NSMenu *remove=writingSubmenu(characters,@"Delete");
            [characters addItem:NSMenuItem.separatorItem];
            for (NSString *name in [styles.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
                writingItem(characters,self,name,@"useCharacter",styles[name],NO).enabled=rich;
                writingItem(remove,self,name,@"deleteCharacter",name,NO);
            }
        }
        [m addItem:NSMenuItem.separatorItem];
        writingItem(m,self,@"Use Current Font, Spacing & Paper for New Documents",@"setBody",nil,NO);
        writingItem(m,self,@"Restore New Document Defaults",@"resetBody",nil,NO).enabled=writingDefaults(@"BLNewDocument").count>0;
    }
    return m;
}

- (void)updateStyle:(NSInteger)level {
    NSDictionary *record=styleRecord(self.currentAttributes);
    NSMutableArray *snippets=[NSMutableArray array];
    for (NSUInteger i=0;i<self.string.length;) {
        NSRange line=[self.string paragraphRangeForRange:NSMakeRange(i,0)];
        NSParagraphStyle *p=[self.textStorage attribute:NSParagraphStyleAttributeName atIndex:i effectiveRange:NULL];
        if (p.headerLevel==level && !p.textBlocks.count && !listMetadata(self.textStorage,i))
            [snippets addObject:[NSValue valueWithRange:line]];
        i=NSMaxRange(line);
    }
    NSString *title=level ? [NSString stringWithFormat:@"Heading %ld",level] : @"Normal Text";
    NSMutableArray *preview=[NSMutableArray array];
    for (NSValue *line in snippets) {
        NSFont *font=[self.textStorage attribute:NSFontAttributeName atIndex:line.rangeValue.location effectiveRange:NULL];
        NSString *detail=[NSString stringWithFormat:@"%@ · %.2f pt  →  %@ · %@ pt",font.displayName,font.pointSize,record[@"font"],record[@"size"]];
        [preview addObject:@[[self.string substringWithRange:line.rangeValue],detail]];
    }
    if (!preview.count) {
        setWritingDefault(@"BLParagraphStyles",@(level).stringValue,record); return;
    }
    BLReviewRows(self.window,[@"Update " stringByAppendingString:title],
        @"Review every affected paragraph. Clear individual rows to keep their existing formatting.",
        preview,@"Update",YES,^(NSIndexSet *chosen){
        setWritingDefault(@"BLParagraphStyles",@(level).stringValue,record);
        NSRange old=self.selectedRange;
        [self.undoManager beginUndoGrouping];
        [chosen enumerateIndexesUsingBlock:^(NSUInteger index,BOOL *stop){
            (void)stop;
            [self applyStyleRecord:record toRange:[snippets[index] rangeValue] level:level];
        }];
        [self.undoManager endUndoGrouping];
        self.selectedRange=old;
    });
}

#import "formatinspection.inc"
- (void)inspectStyle:(BOOL)audit {
    if (!audit) {
        BLReviewRows(self.window,@"Formatting inspector",self.selectedRange.length ?
            @"First character of the selection. Differences appear first." :
            @"At the caret. Differences appear first. Imported text can omit its original style definition.",
            self.formatInspection,nil,NO,nil);
        return;
    }
    NSMutableDictionary *counts=[NSMutableDictionary dictionary];
    [self.textStorage enumerateAttribute:NSFontAttributeName inRange:NSMakeRange(0,self.string.length) options:0
        usingBlock:^(NSFont *font,NSRange range,BOOL *stop) {
            (void)stop; if (!font) return;
            NSString *key=[NSString stringWithFormat:@"%@ · %.2f pt",font.displayName,font.pointSize];
            NSDictionary *old=counts[key];
            counts[key]=@{@"font":font,@"range":old[@"range"] ?: [NSValue valueWithRange:range],
                          @"count":@([old[@"count"] unsignedIntegerValue]+range.length)};
        }];
    NSMutableArray *summary=[NSMutableArray array],*ranges=[NSMutableArray array];
    NSArray *keys=[counts.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    for (NSString *key in keys) {
        NSDictionary *entry=counts[key];
        NSFont *font=entry[@"font"];
        NSMutableArray *near=[NSMutableArray array];
        for (NSString *other in keys) {
            NSFont *peer=counts[other][@"font"];
            if (![other isEqual:key] && [peer.fontName isEqual:font.fontName] && fabs(font.pointSize-peer.pointSize)<=.5)
                [near addObject:[NSString stringWithFormat:@"%.2f",peer.pointSize]];
        }
        NSString *detail=[NSString stringWithFormat:@"%@ characters",entry[@"count"]];
        if (near.count) detail=[detail stringByAppendingFormat:@" · Similar sizes %@ pt",[near componentsJoinedByString:@", "]];
        [summary addObject:@[key,detail]];
        [ranges addObject:entry[@"range"]];
    }
    BLReviewRows(self.window,@"Typography audit",@"Sizes within half a point of each other are flagged. Select a row to inspect its first use.",
        summary,@"Show text",NO,^(NSIndexSet *selected) {
            NSRange r=[ranges[selected.firstIndex] rangeValue];
            self.selectedRange=r; [self scrollRangeToVisible:r]; [self showFindIndicatorForRange:r];
        });
}

- (BOOL)spellingExcluded:(NSRange)range {
    if (range.location==NSNotFound || NSMaxRange(range)>self.string.length || !range.length) return YES;
    __block BOOL excluded=NO;
    [self.textStorage enumerateAttribute:@"BLSpellingExclude" inRange:range options:0 usingBlock:^(id value,NSRange part,BOOL *stop) {
        (void)part;
        if (value) excluded=*stop=YES;
    }];
    return excluded || (self.ignoredSpelling.count && [self.ignoredSpelling containsObject:[self.string substringWithRange:range]]);
}
- (void)checkTextInRange:(NSRange)range types:(NSTextCheckingTypes)types options:(NSDictionary *)options {
    if (self.spellingLanguage.length && (types & (NSTextCheckingTypeSpelling|NSTextCheckingTypeCorrection|NSTextCheckingTypeGrammar))) {
        NSMutableDictionary *local=options.mutableCopy ?: [NSMutableDictionary dictionary];
        local[NSTextCheckingOrthographyKey]=[NSOrthography defaultOrthographyForLanguage:self.spellingLanguage];
        options=local;
        types &= ~NSTextCheckingTypeOrthography;
    }
    [super checkTextInRange:range types:types options:options];
}
- (void)handleTextCheckingResults:(NSArray<NSTextCheckingResult *> *)results forRange:(NSRange)range types:(NSTextCheckingTypes)types
                         options:(NSDictionary *)options orthography:(NSOrthography *)orthography wordCount:(NSInteger)wordCount {
    NSMutableArray *kept=[NSMutableArray arrayWithCapacity:results.count];
    for (NSTextCheckingResult *result in results) {
        if ((result.resultType & (NSTextCheckingTypeSpelling|NSTextCheckingTypeCorrection|NSTextCheckingTypeGrammar)) &&
            [self spellingExcluded:result.range]) continue;
        [kept addObject:result];
    }
    [super handleTextCheckingResults:kept forRange:range types:types options:options orthography:orthography wordCount:wordCount];
}
- (void)ignoreDocumentWord:(NSString *)word {
    if (!word.length) return;
    NSSpellChecker *checker=NSSpellChecker.sharedSpellChecker;
    [checker ignoreWord:word inSpellDocumentWithTag:self.spellCheckerDocumentTag];
    self.ignoredSpelling=[checker ignoredWordsInSpellDocumentWithTag:self.spellCheckerDocumentTag];
    [self checkTextInDocument:nil]; [self didChangeText];
}
- (NSRange)nextDocumentSpellingError:(NSUInteger)start {
    NSUInteger pos=start;
    while (pos<self.string.length) {
        NSRange r=[NSSpellChecker.sharedSpellChecker checkSpellingOfString:self.string startingAt:pos language:self.spellingLanguage
            wrap:NO inSpellDocumentWithTag:self.spellCheckerDocumentTag wordCount:NULL];
        if (r.location==NSNotFound || !r.length || NSMaxRange(r)<=pos || NSMaxRange(r)>self.string.length) break;
        if (![self spellingExcluded:r]) return r;
        pos=NSMaxRange(r);
    }
    return NSMakeRange(NSNotFound,0);
}
- (void)checkSpelling:(id)sender {
    (void)sender;
    NSRange r=[self nextDocumentSpellingError:NSMaxRange(self.selectedRange)];
    if (r.location==NSNotFound && NSMaxRange(self.selectedRange)) r=[self nextDocumentSpellingError:0];
    if (r.location==NSNotFound) { NSBeep(); return; }
    self.selectedRange=r;
    [self setSpellingState:NSSpellingStateSpellingFlag range:r];
    [self scrollRangeToVisible:r];
}
- (void)checkDocumentSpelling {
    NSString *text=self.string;
    NSMutableArray *issues=[NSMutableArray array], *ranges=[NSMutableArray array];
    NSUInteger pos=0;
    while (pos<text.length && issues.count<400) {
        NSRange r=[self nextDocumentSpellingError:pos];
        if (r.location==NSNotFound || !r.length || NSMaxRange(r)<=pos || NSMaxRange(r)>text.length) break;
        pos=NSMaxRange(r);
        [ranges addObject:[NSValue valueWithRange:r]];
        [issues addObject:@[[text substringWithRange:r],passage([text substringWithRange:[text paragraphRangeForRange:r]])]];
    }
    BLReviewRows(self.window,@"Check document spelling",issues.count ?
        @"Select a possible misspelling to see it in context. Up to 400 results are shown." : @"No spelling issues found.",
        issues,@"Show word",NO,^(NSIndexSet *chosen) {
            NSRange r=[ranges[chosen.firstIndex] rangeValue];
            self.selectedRange=r; [self scrollRangeToVisible:r]; [self showFindIndicatorForRange:r];
        });
}

- (void)writingCommand:(NSMenuItem *)item {
    NSString *key=item.identifier;
    id value=item.representedObject;
    NSUserDefaults *options=NSUserDefaults.standardUserDefaults;
    if ([key hasPrefix:@"BL"]) {
        [options setObject:value ?: @(!item.state) forKey:key];
        [self applyPreferences]; [self fitDocumentToSize:self.viewport]; [self syncCaret];
    } else if ([key isEqual:@"gallery"] || [key isEqual:@"facing"]) [self showGallery:[key isEqual:@"facing"]];
    else if ([key isEqual:@"truePaper"]) {
        self.pageTint=nil; self.needsDisplay=YES;
        __weak BLWritingView *owner=self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
            if ([options boolForKey:@"BLWarmPaper"]) { owner.pageTint=BLRGB(0xFCF7EA); owner.needsDisplay=YES; }
        });
    } else if ([key isEqual:@"inspect"] || [key isEqual:@"audit"]) [self inspectStyle:[key isEqual:@"audit"]];
    else if ([key isEqual:@"paragraphFlow"]) {
        NSRange range=self.paragraphRange;
        NSArray *before=[self breakAnchors:range];
        [self transformRange:range name:item.title transform:^(NSMutableDictionary *attrs) {
            attrs[value]=item.state ? nil : @"yes";
        }];
        if (range.length) {
            [self.layoutManager invalidateLayoutForCharacterRange:range actualCharacterRange:NULL];
            [self fitDocumentToSize:self.viewport];
            NSRange focus=[self movedBreak:before range:range];
            [self scrollRangeToVisible:focus]; [self showFindIndicatorForRange:focus];
        }
    } else if ([key isEqual:@"typeFeature"]) {
        [self changeFontRuns:@"Typeface Features" using:^NSFont *(NSFont *font){
            NSFontDescriptor *desc=font.fontDescriptor;
            NSNumber *type=value[NSFontFeatureTypeIdentifierKey];
            NSMutableArray *choices=[[desc objectForKey:NSFontFeatureSettingsAttribute] mutableCopy] ?: [NSMutableArray array];
            for (NSDictionary *choice in [choices copy])
                if ([choice[NSFontFeatureTypeIdentifierKey] isEqual:type]) [choices removeObject:choice];
            if (!item.state) [choices addObject:value];
            desc=[desc fontDescriptorByAddingAttributes:@{NSFontFeatureSettingsAttribute:choices}];
            return [NSFont fontWithDescriptor:desc size:font.pointSize] ?: font;
        }];
    } else if ([key isEqual:@"optical"]) {
        NSNumber *min=value[(__bridge NSString *)kCTFontVariationAxisMinimumValueKey];
        NSNumber *max=value[(__bridge NSString *)kCTFontVariationAxisMaximumValueKey];
        NSNumber *axis=value[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
        NSString *initial=[value[(__bridge NSString *)kCTFontVariationAxisDefaultValueKey] stringValue];
        BLTextPrompt(self.window,@"Optical size",[NSString stringWithFormat:@"Enter a value between %@ and %@.",min,max],initial,^(NSString *text){
            CGFloat x=text.doubleValue;
            if (!isfinite(x) || x<min.doubleValue || x>max.doubleValue) { NSBeep(); return; }
            [self changeFontRuns:@"Optical Size" using:^NSFont *(NSFont *font){
                if (!opticalAxis(font)) return font;
                NSMutableDictionary *axes=[[font.fontDescriptor objectForKey:NSFontVariationAttribute] mutableCopy] ?: [NSMutableDictionary dictionary];
                axes[axis]=@(x);
                return [NSFont fontWithDescriptor:[font.fontDescriptor fontDescriptorByAddingAttributes:@{NSFontVariationAttribute:axes}] size:font.pointSize] ?: font;
            }];
        });
    } else if ([key isEqual:@"setBody"]) {
        NSMutableDictionary *settings=styleRecord(self.currentAttributes).mutableCopy;
        settings[@"paper"]=self.paperName;
        [options setObject:settings forKey:@"BLNewDocument"];
    } else if ([key isEqual:@"resetBody"]) [options removeObjectForKey:@"BLNewDocument"];
    else if ([key isEqual:@"nextHeading"]) setWritingDefault(@"BLFollowingHeading",value[0],value[1]);
    else if ([key isEqual:@"defineStyle"]) [self updateStyle:[value integerValue]];
    else if ([key isEqual:@"forgetStyle"]) setWritingDefault(@"BLParagraphStyles",value,nil);
    else if ([key isEqual:@"saveCharacter"] || [key isEqual:@"newSnippet"]) {
        BOOL snippet=[key isEqual:@"newSnippet"];
        NSDictionary *record=styleRecord(self.currentAttributes);
        BLTextPrompt(self.window,snippet ? @"New snippet" : @"Character style",@"Enter a name. Using an existing name will update it.",@"",^(NSString *name){
            name=[name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (!name.length) return;
            if (!snippet) { setWritingDefault(@"BLCharacterStyles",name,record); return; }
            BLTextPrompt(self.window,name,@"Use {date}, {time}, {title}, {name} or {selection} to insert changing text.",writingDefaults(@"BLSnippets")[name] ?: @"",^(NSString *body){
                if (body.length) setWritingDefault(@"BLSnippets",name,body);
            });
        });
    } else if ([key isEqual:@"deleteCharacter"]) setWritingDefault(@"BLCharacterStyles",value,nil);
    else if ([key isEqual:@"deleteSnippet"]) setWritingDefault(@"BLSnippets",value,nil);
    else if ([key isEqual:@"useCharacter"]) [self applyStyleRecord:value toRange:self.selectedRange level:-1];
    else if ([key isEqual:@"snippet"]) [self insertText:expandSnippet(value,[self.string substringWithRange:self.selectedRange],self.window.title) replacementRange:self.selectedRange];
    else if ([key isEqual:@"moveUp"] || [key isEqual:@"moveDown"]) [self moveParagraphs:[key isEqual:@"moveDown"]];
    else if ([key isEqual:@"selectNext"] || [key isEqual:@"skipNext"]) [self selectOccurrence:[key isEqual:@"skipNext"]];
    else if ([key isEqual:@"cleanPaste"]) [self previewPlainPaste];
    else if ([key isEqual:@"pasteChoice"]) [self changePaste:[value integerValue]];
    else if ([key isEqual:@"clip"]) [self replaceRange:self.selectedRange with:value name:@"Paste from Shelf"];
    else if ([key isEqual:@"shelf"] || [key isEqual:@"clearShelf"]) {
        [(NSMutableArray *)sessionClips() removeAllObjects];
        if ([key isEqual:@"shelf"]) [options setBool:!item.state forKey:@"BLClipShelf"];
    } else if ([key isEqual:@"spellLanguage"]) {
        self.spellingLanguage=value;
        [self checkTextInDocument:nil]; [self didChangeText];
    } else if ([key isEqual:@"spellDocument"]) [self checkDocumentSpelling];
    else if ([key isEqual:@"spellExclude"]) {
        [self transformRange:self.selectedRange name:@"Spelling Exception" transform:^(NSMutableDictionary *a){
            a[@"BLSpellingExclude"]=item.state ? nil : @"yes";
        }];
        [self setSpellingState:0 range:self.selectedRange];
        [self checkTextInDocument:nil];
    } else if ([key isEqual:@"ignoreWord"]) {
        [self ignoreDocumentWord:[self.string substringWithRange:self.selectedRange]];
    } else if ([key isEqual:@"resetIgnored"]) {
        [NSSpellChecker.sharedSpellChecker setIgnoredWords:@[] inSpellDocumentWithTag:self.spellCheckerDocumentTag];
        self.ignoredSpelling=nil;
        [self checkTextInDocument:nil]; [self didChangeText];
    } else if ([key isEqual:@"paperPreset"]) {
        BLTextPromptWithAction(self.window,@"Custom paper",@"Width × height in points (72 points per inch). Use dimensions between 144 and 3600.",@"432 × 648",@"Next",^(NSString *spec){
            NSString *dimensions=[[[spec stringByReplacingOccurrencesOfString:@"x" withString:@"×"] stringByReplacingOccurrencesOfString:@"X" withString:@"×"] stringByAppendingString:@" pt"];
            NSSize size=customPaper(dimensions);
            if (!size.width) { BLMessage(self.window,@"Invalid dimensions",@"Enter a width and height, for example 432 × 648."); return; }
            BLTextPromptWithAction(self.window,@"Save paper preset",@"Choose a name to display in Page Layout.",@"Trade paperback",@"Save & apply",^(NSString *title){
                if (!title.length) return;
                NSString *name=[NSString stringWithFormat:@"%@ · %g × %g pt",title,size.width,size.height];
                NSMutableArray *presets=[[options stringArrayForKey:@"BLPaperPresets"] mutableCopy] ?: [NSMutableArray array];
                if (![presets containsObject:name]) [presets addObject:name];
                [options setObject:presets forKey:@"BLPaperPresets"]; [self choosePaper:name];
            });
        });
    } else if ([key isEqual:@"deletePaper"]) {
        NSMutableArray *presets=[[options stringArrayForKey:@"BLPaperPresets"] mutableCopy];
        [presets removeObject:value]; [options setObject:presets forKey:@"BLPaperPresets"];
    } else [self runImageCommand:item];
}

