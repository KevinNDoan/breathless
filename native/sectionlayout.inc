// Keep the text editor continuous while composing. The proof, PDF and
// printer share one fixed-width TextKit container per physical column.
- (NSArray<NSNumber *> *)outputLayoutAt:(NSUInteger)index {
    NSString *key=index<self.textStorage.length ? [self.textStorage attribute:@"BLSectionLayout" atIndex:index effectiveRange:NULL] : self.typingAttributes[@"BLSectionLayout"];
    return [self decodeSectionLayout:key];
}
- (NSArray<NSNumber *> *)decodeSectionLayout:(NSString *)key {
    NSArray *values=[key componentsSeparatedByString:@"/"];
    if (values.count!=3) return @[@0,@1,@18];
    return @[@([values[0] boolValue]),@(MAX(1,MIN(3,[values[1] integerValue]))),@(MAX(4,MIN(72,[values[2] integerValue])))];
}
- (BOOL)usesSectionLayout {
    for (NSString *key in self.publicationOptions) if ([key hasPrefix:@"Chain/"]) return YES;
    if (self.verticalComposition || self.publicationOptions[@"printPaper"] || self.publicationOptions[@"boxes"] || self.publicationOptions[@"lineNumbers"]) return YES;
    __block BOOL found=NO;
    for (NSString *key in @[@"BLSectionLayout",@"BLOddPage",@"BLWatermark",@"BLTableHeader"]) [self.textStorage enumerateAttribute:key inRange:NSMakeRange(0,self.string.length) options:NSAttributedStringEnumerationLongestEffectiveRangeNotRequired usingBlock:^(id v,NSRange r,BOOL *stop) {
        (void)r;
        if (v) found=*stop=YES;
    }];
    return found;
}
- (NSRange)layoutSelection {
    NSRange range=self.paragraphRange;
    if (!self.selectedRange.length && range.length) {
        NSRange effective;
        if ([self.textStorage attribute:@"BLSectionLayout" atIndex:range.location longestEffectiveRange:&effective inRange:NSMakeRange(0,self.string.length)])
            range=[self.string paragraphRangeForRange:effective];
    }
    // Never detach a cell from the rest of a TextKit table.
    if (range.length) {
        NSUInteger start=range.location,end=NSMaxRange(range);
        NSTextTable *left=[self tableCellAt:start].table,*right=[self tableCellAt:end-1].table;
        while (left && start && [self tableCellAt:start-1].table==left)
            start=[self.string paragraphRangeForRange:NSMakeRange(start-1,0)].location;
        while (right && end<self.string.length && [self tableCellAt:end].table==right)
            end=NSMaxRange([self.string paragraphRangeForRange:NSMakeRange(end,0)]);
        range=NSMakeRange(start,end-start);
    }
    return range;
}
- (void)setOutputLayout:(NSArray<NSNumber *> *)values range:(NSRange)range {
    if (NSMaxRange(range)>self.string.length) return;
    NSString *key=(!values[0].boolValue && values[1].integerValue==1) ? nil : [values componentsJoinedByString:@"/"];
    [self transformRange:range name:@"Section Layout" transform:^(NSMutableDictionary *attrs){ attrs[@"BLSectionLayout"]=key; }];
}
- (void)changeOutputLayout:(NSMenuItem *)sender {
    if (sender.tag==6) { if (self.previewSections) self.previewSections(); return; }
    NSMutableArray *values=[[self outputLayoutAt:self.paragraphRange.location] mutableCopy];
    NSRange range=self.layoutSelection;
    if (sender.tag==5) {
        BLTextPromptWithAction(self.window,@"Column gap",@"Choose a distance from 4 to 72 points, or drag a gap on the horizontal ruler.",[values[2] stringValue],@"Apply",^(NSString *input){
            if (input.integerValue<4 || input.integerValue>72) { NSBeep(); return; }
            values[2]=@(input.integerValue);
            [self setOutputLayout:values range:range];
        });
        return;
    }
    if (sender.tag<2) values[0]=@(sender.tag);
    else if (sender.tag<=4) values[1]=@(sender.tag-1);
    else values=[@[@0,@1,@18] mutableCopy];
    [self setOutputLayout:values range:range];
}
- (NSMenu *)sectionLayoutMenu {
    NSMenu *menu=[NSMenu new];
    NSArray *v=[self outputLayoutAt:self.paragraphRange.location];
    NSArray *names=@[@"Document Orientation",@"Landscape",@"One Column",@"Two Columns",@"Three Columns",
                     [NSString stringWithFormat:@"Column Gap · %@ pt…",v[2]],@"Preview Print Layout…",@"Clear Section Layout"];
    for (NSInteger i=0;i<(NSInteger)names.count;i++) {
        if (i==2 || i==6) [menu addItem:NSMenuItem.separatorItem];
        NSMenuItem *item=[menu addItemWithTitle:names[i] action:@selector(changeOutputLayout:) keyEquivalent:@""];
        item.tag=i; item.target=self;
        item.toolTip=@"Applies to selected paragraphs in print and PDF. A new layout starts a new sheet.";
        if (i==[v[0] integerValue] || i==[v[1] integerValue]+1) item.state=NSControlStateValueOn;
        if (i==5 && [v[1] integerValue]==1) item.enabled=NO;
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSArray *actions=@[@"Edit in Columns…",@"Start on Odd Page",@"Balance Final Columns",@"Inspect Page Breaks…",@"Preview Binding Margin…"];
    for (NSUInteger i=0;i<actions.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:actions[i] action:@selector(changeComposition:) keyEquivalent:@""];
        item.target=self; item.tag=i;
        if (i==1 || i==2) {
            NSUInteger at=self.paragraphRange.location;
            item.state=at<self.string.length && [self.textStorage attribute:(i==1 ? @"BLOddPage" : @"BLBalance") atIndex:at effectiveRange:NULL]!=nil;
            item.enabled=at<self.string.length && (i==1 || [v[1] integerValue]>1);
        }
    }
    return menu;
}
- (NSData *)sectionPDF { return [self composedPDF:NO]; }
- (NSData *)proofPDF { return [self composedPDF:YES]; }
- (NSData *)composedPDF:(BOOL)proof {
    [self commitRunningText];
    if (self.verticalComposition && self.string.length) return [self verticalPDF:proof];
    NSAttributedString *content=self.portableDocument;
    NSSize base=[self.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue];
    NSMutableArray *sections=[NSMutableArray array];
    NSArray *pages=[self compose:content size:base margins:self.paperMargins sections:sections];
    return [self renderSheets:pages size:base sections:sections proof:proof];
}
- (NSArray *)compose:(NSAttributedString *)content size:(NSSize)base margins:(NSEdgeInsets)margins sections:(NSMutableArray *)sections {
    NSMutableArray *pages=[NSMutableArray array], *chapters=[NSMutableArray array];
    [sections addObject:@{@"id":rootSection,@"page":@1,@"chapters":chapters}];
    NSArray *(^geometry)(NSUInteger)=^NSArray *(NSUInteger i) {
        return [self decodeSectionLayout:i<content.length ? [content attribute:@"BLSectionLayout" atIndex:i effectiveRange:NULL] : nil];
    };
    NSMutableArray<BLCountCell *> *counts=[NSMutableArray array];
    NSArray *noteTargets=noteSources(content);
    NSUInteger start=0;
    do {
        NSArray *values=geometry(start);
        NSSize size=[values[0] boolValue] ? NSMakeSize(MAX(base.width,base.height),MIN(base.width,base.height)) : base;
        NSEdgeInsets m=constrainedMargins(margins,size);
        if (pages.count%2 && start<content.length && [content attribute:@"BLOddPage" atIndex:start effectiveRange:NULL])
            [pages addObject:@[NSNull.null,@[],[NSValue valueWithSize:size],[NSValue valueWithRange:NSMakeRange(start,0)]]];
        NSInteger cols=[values[1] integerValue];
        CGFloat gap=MIN([values[2] doubleValue], (size.width-m.left-m.right)/(2*cols));
        CGFloat width=(size.width-m.left-m.right-gap*(cols-1))/cols;
        CGFloat height=size.height-m.top-m.bottom;
        NSUInteger end=start;
        NSString *nextSection=nil;
        BOOL forced=NO;
        while (end<content.length && (end==start || [geometry(end) isEqual:values])) {
            if (end!=start && [content attribute:@"BLOddPage" atIndex:end effectiveRange:NULL]) break;
            NSRange p=[content.string paragraphRangeForRange:NSMakeRange(end,0)];
            NSRange br=[content.string rangeOfString:@"\f" options:0 range:NSMakeRange(end,NSMaxRange(p)-end)];
            if (br.location!=NSNotFound) {
                end=br.location; forced=YES;
                nextSection=[content attribute:sectionKey atIndex:end effectiveRange:NULL];
                break;
            }
            end=NSMaxRange(p);
        }
        NSTextStorage *storage=[[NSTextStorage alloc] initWithAttributedString:[content attributedSubstringFromRange:NSMakeRange(start,end-start)]];
        [storage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,storage.length) options:0 usingBlock:^(NSTextAttachment *attachment,NSRange run,BOOL *stop){
            (void)stop;
            if (![attachment.attachmentCell isKindOfClass:BLCountCell.class]) return;
            NSTextAttachment *copy=[[NSTextAttachment alloc] initWithFileWrapper:attachment.fileWrapper];
            prepareAttachment(copy);
            if (![copy.attachmentCell isKindOfClass:BLCountCell.class]) return;
            [counts addObject:(BLCountCell *)copy.attachmentCell];
            [storage addAttribute:NSAttachmentAttributeName value:copy range:run];
        }];
        NSLayoutManager *layout=[NSLayoutManager new];
        balanceLineSpacing(layout);
        [storage addLayoutManager:layout];
        // Reuse the screen paginator. Treat a column as a short, narrow
        // page so keep rules, table headers and image wrapping still apply.
        BLPageContainer *flow=[[BLPageContainer alloc] initWithSize:NSMakeSize(width,CGFLOAT_MAX)];
        flow.sheetHeight=flow.printableHeight=height; flow.lineFragmentPadding=0;
        [layout addTextContainer:flow];
        NSMutableArray *inSection=[NSMutableArray array];
        for (NSArray *entry in noteTargets) {
            NSUInteger target=[entry[2] unsignedIntegerValue];
            if (target>=start && (target<end || (forced && target==end)))
                [inSection addObject:@[entry[0],entry[1],@(target-start)]];
        }
        flow.notePlan=inSection;
        [flow paginateNotes];
        [layout ensureLayoutForTextContainer:flow];
        if (cols>1 && start<end && [content attribute:@"BLBalance" atIndex:start effectiveRange:NULL] && !flow.noteRuns.count) {
            NSUInteger total=flow.pageCount;
            flow.balanceFrom=((total-1)/cols)*cols;
            // Binary search the minimum height that fits the remaining
            // paragraphs in the last sheet without adding a new sheet.
            CGFloat lo=1, hi=height;
            while (hi-lo>1) {
                flow.balanceHeight=floor((lo+hi)/2);
                [layout textContainerChangedGeometry:flow];
                [layout ensureLayoutForTextContainer:flow];
                if (flow.pageCount<=flow.balanceFrom+cols) hi=flow.balanceHeight;
                else lo=flow.balanceHeight;
            }
            flow.balanceHeight=hi;
            [layout textContainerChangedGeometry:flow];
            [layout ensureLayoutForTextContainer:flow];
        }
        BLPrintedPages *view=[BLPrintedPages new]; view.content=storage; view.pages=flow;
        NSUInteger first=pages.count;
        CGFloat stride=height+pageGap;
        NSUInteger count=MAX(flow.pageCount,(NSUInteger)ceil(flow.pictureBottom/stride));
        for (NSUInteger i=0;i<count;i+=cols) {
            NSMutableArray *columns=[NSMutableArray array];
            for (NSInteger j=0;j<cols && i+j<count;j++) {
                NSRect source=NSMakeRect(0,(i+j)*stride,width,height);
                NSPoint target=NSMakePoint(m.left+j*(width+gap),m.top);
                [columns addObject:@[[NSValue valueWithRect:source],[NSValue valueWithPoint:target]]];
            }
            [pages addObject:@[view,columns,[NSValue valueWithSize:size],[NSValue valueWithRange:NSMakeRange(start,end-start)]]];
        }
        if (usesChapters(self.running)) for (NSArray *heading in headingPages(layout,stride))
            [chapters addObject:@[@(first+1+([heading[0] unsignedIntegerValue]-1)/cols),heading[1]]];
        if (nextSection.length) [sections addObject:@{@"id":nextSection,@"page":@(pages.count+1)}];
        start=end+forced;
    } while (start<content.length);
    for (BLCountCell *cell in counts) cell.proofCount=pages.count;
    return pages;
}
- (NSUInteger)printedPage:(NSUInteger)at inSheets:(NSArray *)pages {
    NSUInteger n=0;
    for (NSArray *page in pages) {
        n++;
        NSRange range=[page[3] rangeValue];
        if (!NSLocationInRange(at,range)) continue;
        BLPrintedPages *proof=page[0];
        NSUInteger column=[proof.pages bodyPageForIndex:at-range.location];
        CGFloat y=column*(proof.pages.sheetHeight+pageGap);
        for (NSArray *c in page[1]) if (fabs(NSMinY([c[0] rectValue])-y)<0.1) return n;
    }
    return MAX(1,pages.count);
}
- (NSData *)renderSheets:(NSArray *)pages size:(NSSize)base sections:(NSArray *)sections proof:(BOOL)proof {
    NSMutableData *bytes=[NSMutableData data];
    CGDataConsumerRef out=CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)bytes);
    if (!out) return nil;
    CGRect media=CGRectMake(0,0,base.width,base.height);
    CGContextRef ctx=CGPDFContextCreate(out,&media,NULL);
    CGDataConsumerRelease(out);
    if (!ctx) return nil;
    NSUInteger n=0, lastLine=0;
    NSArray *lineOptions=paperParameters(self.publicationOptions[@"lineNumbers"],2);
    for (NSArray *page in pages) @autoreleasepool {
        NSSize size=[page[2] sizeValue];
        CGRect rect=CGRectMake(0,0,size.width,size.height);
        NSDictionary *box=@{(__bridge NSString *)kCGPDFContextMediaBox:[NSData dataWithBytes:&rect length:sizeof(rect)]};
        CGPDFContextBeginPage(ctx,(__bridge CFDictionaryRef)box);
        CGContextTranslateCTM(ctx,0,size.height);
        CGContextScaleCTM(ctx,1,-1);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
        BLPrintedPages *view=page[0];
        if ([page[1] count]) {
            view.tagged=YES;
            NSRect first=[page[1][0][0] rectValue];
            NSRange glyphs=[view.pages.layoutManager glyphRangeForBoundingRect:first inTextContainer:view.pages];
            NSUInteger at=glyphs.length ? [view.pages.layoutManager characterIndexForGlyphAtIndex:glyphs.location] : NSNotFound;
            NSString *mark=at<view.content.length ? [view.content attribute:@"BLWatermark" atIndex:at effectiveRange:NULL] : nil;
            decoratePaper(self.publicationOptions,mark,rect,NO,proof);
            flowBoxes(self.publicationOptions,n+1,rect,proof);
        }
        if (lineOptions && [lineOptions[0] integerValue]>0 && n%[lineOptions[0] integerValue]==0) lastLine=0;
        for (NSArray *column in page[1]) {
            NSRect source=[column[0] rectValue];
            NSPoint target=[column[1] pointValue];
            if (lineOptions) lastLine=marginNumbers(view.pages.layoutManager,view.pages,source,target,lastLine,[lineOptions[1] boolValue]);
            [NSGraphicsContext saveGraphicsState];
            CGContextTranslateCTM(ctx,target.x,target.y-NSMinY(source));
            NSRectClip(source);
            [view drawRect:source];
            [NSGraphicsContext restoreGraphicsState];
        }
        n++;
        if (page[1] && [page[1] count] && self.running.count) drawRunningText(self.running,sections,n,pages.count,rect,constrainedMargins(self.paperMargins,size),0,NO,YES);
        [NSGraphicsContext restoreGraphicsState];
        CGPDFContextEndPage(ctx);
    }
    CGPDFContextClose(ctx);
    CGContextRelease(ctx);
    return bytes;
}

- (BLColumnWriting *)writingInColumns:(NSRange)range vertical:(BOOL)vertical {
    BLColumnWriting *v=[BLColumnWriting new];
    v.source=[[NSTextStorage alloc] initWithAttributedString:[self.textStorage attributedSubstringFromRange:range]];
    NSArray *geometry=[self outputLayoutAt:range.location];
    NSSize paper=self.paperSize.width ? self.paperSize : sizeForPaper(@"Letter");
    v.sheet=[geometry[0] boolValue] ? NSMakeSize(MAX(paper.width,paper.height),MIN(paper.height,paper.width)) : paper;
    v.edges=constrainedMargins(self.paperMargins,v.sheet);
    v.vertical=vertical;
    v.count=vertical ? 1 : [geometry[1] integerValue];
    v.gap=MIN([geometry[2] doubleValue],(v.sheet.width-v.edges.left-v.edges.right)/(2*v.count));
    return v;
}
- (void)presentColumnEditor:(BOOL)vertical {
    NSRange range=vertical ? NSMakeRange(0,self.string.length) : self.layoutSelection;
    BLColumnWriting *v=[self writingInColumns:range vertical:vertical];
    NSAttributedString *before=v.source.copy;
    [v present:self.window commit:^(NSAttributedString *body){
        if (NSMaxRange(range)>self.string.length || ![[self.textStorage attributedSubstringFromRange:range] isEqualToAttributedString:before]) {
            BLMessage(self.window,@"The document changed",@"Reopen the column editor to edit this section."); return;
        }
        if (![body isEqualToAttributedString:before]) [self replaceRange:range with:body name:@"Edit Composition"];
    }];
}
- (NSArray *)layoutReport:(NSArray *)pages {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *page in pages) {
        CGFloat fill=0, largestGap=0;
        if ([page[1] count]) {
            BLPrintedPages *proof=page[0];
            NSLayoutManager *layout=proof.pages.layoutManager;
            for (NSArray *col in page[1]) {
                NSRect bounds=[col[0] rectValue];
                NSRange glyphs=[layout glyphRangeForBoundingRect:bounds inTextContainer:proof.pages];
                CGFloat bottom=NSMinY(bounds);
                for (NSUInteger i=glyphs.location;i<NSMaxRange(glyphs);) {
                    NSRange line;
                    NSRect r=[layout lineFragmentUsedRectForGlyphAtIndex:i effectiveRange:&line];
                    if (NSMinY(r)>=NSMinY(bounds)) {
                        largestGap=MAX(largestGap,NSMinY(r)-bottom);
                        bottom=NSMaxY(r);
                    }
                    if (!line.length) break;
                    i=NSMaxRange(line);
                }
                fill+=MIN(1,(bottom-NSMinY(bounds))/NSHeight(bounds));
            }
            fill/=[page[1] count];
        }
        NSString *flag=![page[1] count] ? @"Blank · next chapter starts on an odd page" :
            fill<0.35 ? @"Sparse" : largestGap>=40 ? @"Large gap" : @"Regular";
        NSString *detail=[NSString stringWithFormat:@"%.0f%% filled · %.0f pt largest gap",100*fill,largestGap];
        [rows addObject:@[[NSString stringWithFormat:@"Page %lu · %@",rows.count+1,flag],detail]];
    }
    return rows;
}
- (void)changeComposition:(NSMenuItem *)item {
    if (item.tag==0) { [self presentColumnEditor:NO]; return; }
    if (item.tag<=2) {
        NSRange range=item.tag==1 ? [self.string paragraphRangeForRange:NSMakeRange(self.selectedRange.location,0)] : self.layoutSelection;
        if (item.tag==1 && !item.state && range.length) range.length=1;
        if (range.length) [self transformRange:range name:item.title transform:^(NSMutableDictionary *attrs){
            attrs[item.tag==1 ? @"BLOddPage" : @"BLBalance"]=item.state ? nil : @"1";
        }];
        return;
    }
    NSAttributedString *content=self.portableDocument;
    NSSize size=self.paperSize.width ? self.paperSize : sizeForPaper(@"Letter");
    NSArray *pages=[self compose:content size:size margins:self.paperMargins sections:[NSMutableArray array]];
    if (item.tag==3) {
        BLReviewRows(self.window,@"Page inspection",@"Choose a sheet to locate its text. Fill excludes running text and notes.",[self layoutReport:pages],@"Locate",NO,^(NSIndexSet *set){
            if (set.firstIndex>=pages.count) return;
            NSArray *page=pages[set.firstIndex];
            NSUInteger at=[page[3] rangeValue].location;
            if ([page[1] count]) {
                BLPrintedPages *proof=page[0];
                NSRange glyphs=[proof.pages.layoutManager glyphRangeForBoundingRect:[page[1][0][0] rectValue] inTextContainer:proof.pages];
                at+=[proof.pages.layoutManager characterRangeForGlyphRange:glyphs actualGlyphRange:NULL].location;
            }
            self.selectedRange=NSMakeRange(MIN(at,self.string.length),0); [self scrollRangeToVisible:self.selectedRange];
        });
        return;
    }
    BLTextPromptWithAction(self.window,@"Binding allowance",@"Set the left margin including binding, in points.",@(self.paperMargins.left).stringValue,@"Preview",^(NSString *s){
        NSEdgeInsets m=self.paperMargins; m.left=s.doubleValue;
        if (!isfinite(m.left) || m.left<minimumMargin || m.left>size.width-m.right-minimumColumn) { NSBeep(); return; }
        NSArray *after=[self compose:content size:size margins:m sections:[NSMutableArray array]];
        NSString *detail=[NSString stringWithFormat:@"%lu sheets → %lu sheets at a %.1f pt margin.",pages.count,after.count,m.left];
        BLChoice(self.window,@"Review binding",detail,@"Apply",@"Cancel",^(BOOL apply){ if (apply) self.paperMargins=m; });
    });
}

- (BOOL)verticalComposition {
    return [self.publicationOptions[@"orientation"] isEqual:@"vertical"] && ![self.string containsString:@"\ufffc"];
}
- (void)toggleVertical:(NSMenuItem *)sender {
    if (sender.state) { [self setPublicationValue:nil key:@"orientation"]; return; }
    if ([self.string containsString:@"\ufffc"]) {
        BLMessage(self.window,@"Vertical composition",@"Vertical composition requires a text document. Keep horizontal layout to include pictures and notes."); return;
    }
    [self setPublicationValue:@"vertical" key:@"orientation"];
    [self presentColumnEditor:YES];
}
// Core Text chooses script-specific vertical glyph variants, including
// Japanese punctuation, while flowing columns from the right edge.
- (NSData *)verticalPDF:(BOOL)proof {
    NSMutableAttributedString *body=self.portableDocument;
    NSSize size=[self.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue];
    NSEdgeInsets m=self.paperMargins;
    NSRange all=NSMakeRange(0,body.length);
    if (body.length) [body addAttribute:(__bridge NSString *)kCTVerticalFormsAttributeName value:@YES range:all];
    NSDictionary *frameOptions=@{(__bridge NSString *)kCTFrameProgressionAttributeName:@(kCTFrameProgressionRightToLeft)};
    CGRect region=CGRectMake(m.left,m.bottom,size.width-m.left-m.right,size.height-m.top-m.bottom);
    CGPathRef path=CGPathCreateWithRect(region,NULL);
    CTFramesetterRef setter=CTFramesetterCreateWithAttributedString((__bridge CFAttributedStringRef)body);
    NSMutableArray *frames=[NSMutableArray array];
    CFIndex offset=0;
    BOOL complete=YES;
    do {
        NSRange search=NSMakeRange(offset,body.length-offset);
        NSRange stop=[body.string rangeOfString:@"\f" options:0 range:search];
        CFIndex limit=stop.location==NSNotFound ? (CFIndex)body.length : (CFIndex)stop.location+1;
        CTFrameRef frame=CTFramesetterCreateFrame(setter,CFRangeMake(offset,limit-offset),path,(__bridge CFDictionaryRef)frameOptions);
        if (!frame) { complete=NO; break; }
        CFRange visible=CTFrameGetVisibleStringRange(frame);
        [frames addObject:CFBridgingRelease(frame)];
        if (body.length && !visible.length) { complete=NO; break; }
        offset+=visible.length;
    } while (offset<(CFIndex)body.length);
    CFRelease(setter); CGPathRelease(path);
    if (!complete) return nil;
    CGRect paper=CGRectMake(0,0,size.width,size.height);
    NSMutableData *bytes=[NSMutableData data];
    CGDataConsumerRef out=CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)bytes);
    if (!out) return nil;
    CGContextRef context=CGPDFContextCreate(out,&paper,NULL);
    CGDataConsumerRelease(out);
    if (!context) return nil;
    NSUInteger page=0;
    for (id entry in frames) @autoreleasepool {
        page++;
        CTFrameRef frame=(__bridge CTFrameRef)entry;
        CGPDFContextBeginPage(context,NULL);
        CGContextSaveGState(context);
        CGContextTranslateCTM(context,0,size.height); CGContextScaleCTM(context,1,-1);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:context flipped:YES];
        CFIndex first=CTFrameGetVisibleStringRange(frame).location;
        NSString *mark=first<(CFIndex)body.length ? [body attribute:@"BLWatermark" atIndex:first effectiveRange:NULL] : nil;
        decoratePaper(self.publicationOptions,mark,paper,NO,proof);
        flowBoxes(self.publicationOptions,page,paper,proof);
        if (self.running.count) drawRunningText(self.running,self.sections,page,frames.count,paper,m,0,NO,YES);
        [NSGraphicsContext restoreGraphicsState];
        CGContextRestoreGState(context);
        CGContextSetTextMatrix(context,CGAffineTransformIdentity);
        CTFrameDraw(frame,context);
        CGPDFContextEndPage(context);
    }
    CGPDFContextClose(context); CGContextRelease(context);
    return bytes;
}
