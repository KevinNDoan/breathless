static NSTextTableBlock *ordinaryCell(NSTextStorage *text,NSUInteger index) {
    if (index>=text.length) return nil;
    NSParagraphStyle *p=[text attribute:NSParagraphStyleAttributeName atIndex:index effectiveRange:NULL];
    NSTextTableBlock *cell=(NSTextTableBlock *)p.textBlocks.lastObject;
    if (![cell isKindOfClass:NSTextTableBlock.class]) return nil;
    return cell;
}
// Connected rows form one pagination unit. Never divide a vertically
// merged cell to make room for an unrelated row.
static NSRange rowExtent(NSTextStorage *text,NSUInteger at) {
    NSTextTableBlock *cell=ordinaryCell(text,at);
    if (!cell) return NSMakeRange(NSNotFound,0);
    NSRange table=[text rangeOfTextTable:cell.table atIndex:at];
    NSUInteger start=table.location;
    NSInteger horizon=0;
    for (NSUInteger pos=start;pos<NSMaxRange(table);) {
        NSTextTableBlock *part=ordinaryCell(text,pos);
        if (!part || part.table!=cell.table || part.rowSpan<1 || part.rowSpan>10000) return NSMakeRange(NSNotFound,0);
        if (part.startingRow>=horizon) {
            if (pos>at) return NSMakeRange(start,pos-start);
            start=pos;
        }
        horizon=MAX(horizon,part.startingRow+part.rowSpan);
        NSRange run=[text rangeOfTextBlock:part atIndex:pos];
        if (run.location!=pos || !run.length) return NSMakeRange(NSNotFound,0);
        pos=NSMaxRange(run);
    }
    return NSMakeRange(start,NSMaxRange(table)-start);
}
static CGFloat rowExtentHeight(NSTextStorage *text,NSRange range,CGFloat width) {
    NSMutableDictionary<NSNumber *,NSNumber *> *heights=[NSMutableDictionary dictionary];
    NSMutableArray *spans=[NSMutableArray array];
    if (range.length>64000) return CGFLOAT_MAX;
    for (NSUInteger pos=range.location;pos<NSMaxRange(range);) {
        NSTextTableBlock *cell=ordinaryCell(text,pos);
        if (!cell) return 0;
        NSRange part=[text rangeOfTextBlock:cell atIndex:pos];
        if (!part.length || part.location!=pos || NSMaxRange(part)>NSMaxRange(range)) return 0;
        CGFloat w=cell.contentWidth;
        if (cell.contentWidthValueType==NSTextBlockPercentageValueType) w*=width/100;
        if (w<=0) w=width*cell.columnSpan/MAX(1,cell.table.numberOfColumns);
        CGFloat y=0;
        for (NSRectEdge edge=NSMinXEdge;edge<=NSMaxYEdge;edge++)
            for (NSTextBlockLayer layer=NSTextBlockPadding;layer<=NSTextBlockMargin;layer++) {
                CGFloat inset=[cell widthForLayer:layer edge:edge];
                if (edge==NSMinXEdge || edge==NSMaxXEdge) w-=inset;
                else y+=inset;
            }
        NSRange body=NSMakeRange(part.location,MAX(1,part.length-1));
        NSMutableAttributedString *piece=[text attributedSubstringFromRange:body].mutableCopy;
        [piece enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,piece.length) options:0
          usingBlock:^(NSParagraphStyle *p,NSRange r,BOOL *stop){
            (void)stop;
            NSMutableParagraphStyle *standalone=p.mutableCopy; standalone.textBlocks=@[];
            [piece addAttribute:NSParagraphStyleAttributeName value:standalone range:r];
        }];
        NSRect rect=[piece boundingRectWithSize:NSMakeSize(MAX(1,w-1),CGFLOAT_MAX)
            options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading];
        CGFloat measured=ceil(NSHeight(rect))+y+2;
        for (NSUInteger a=0;a<piece.length;) {
            NSRange run;
            NSTextAttachment *picture=[piece attribute:NSAttachmentAttributeName atIndex:a effectiveRange:&run];
            if (picture) {
                NSSize size=picture.attachmentCell.cellSize;
                measured=MAX(measured,ceil(size.height*MIN(1,w/MAX(1,size.width)))+y+2);
            }
            a=NSMaxRange(run);
        }
        if (cell.rowSpan>1)
            [spans addObject:@[@(cell.startingRow),@(cell.rowSpan),@(measured)]];
        else heights[@(cell.startingRow)]=@(MAX(measured,heights[@(cell.startingRow)].doubleValue));
        pos=NSMaxRange(part);
    }
    for (NSArray<NSNumber *> *span in spans) {
        if (span[1].integerValue>10000) return CGFLOAT_MAX;
        CGFloat need=span[2].doubleValue;
        NSInteger end=span[0].integerValue+span[1].integerValue;
        for (NSInteger i=span[0].integerValue;i<end;i++) need-=heights[@(i)].doubleValue;
        if (need>0) heights[@(end-1)]=@(heights[@(end-1)].doubleValue+need);
    }
    CGFloat total=0;
    for (NSNumber *v in heights.allValues) total+=v.doubleValue;
    return total;
}
static NSRange markedTableHeader(NSTextStorage *text,NSTextTableBlock *cell,NSUInteger index) {
    if (!cell.table || cell.startingRow==0) return NSMakeRange(NSNotFound,0);
    NSRange full=[text rangeOfTextTable:cell.table atIndex:index];
    if (!full.length || full.location>=index) return NSMakeRange(NSNotFound,0);
    NSRange marked;
    id value=[text attribute:@"BLTableHeader" atIndex:full.location longestEffectiveRange:&marked inRange:full];
    return value && NSMaxRange(marked)<=index ? marked : NSMakeRange(NSNotFound,0);
}
static CGFloat reservedHeader(NSTextStorage *text,NSUInteger index,CGFloat available,CGFloat column) {
    NSTextTableBlock *cell=ordinaryCell(text,index);
    if (!cell) return 0;
    NSRange marked=markedTableHeader(text,cell,index);
    if (!marked.length) return 0;
    CGFloat total=8;
    for (NSUInteger at=marked.location;at<NSMaxRange(marked);) {
        NSRange row=rowExtent(text,at);
        if (!row.length || row.location!=at) return 0;
        total+=rowExtentHeight(text,row,column);
        if (total>available/2) return 0;
        at=NSMaxRange(row);
    }
    return total;
}
static BOOL moveTableRow(NSTextStorage *text,NSUInteger index,CGFloat remaining,CGFloat available,CGFloat column) {
    if (index>=text.length || ![text attribute:@"BLKeepRow" atIndex:index effectiveRange:NULL]) return NO;
    NSTextTableBlock *cell=ordinaryCell(text,index);
    if (!cell || [text rangeOfTextBlock:cell atIndex:index].location!=index) return NO;
    NSRange row=rowExtent(text,index);
    if (row.location!=index || !row.length) return NO;
    CGFloat height=rowExtentHeight(text,row,column);
    return height>remaining && height<=available;
}

// Only paint an additional header where the layout has reserved room.
// Drawing copies never enter the text stream, table selection or Undo.
static void drawTableHeaders(NSLayoutManager *layout,BLPageContainer *pages,NSRect dirty,NSPoint origin) {
    if (!pages.sheetHeight) return;
    NSTextStorage *text=layout.textStorage;
    CGFloat stride=pages.sheetHeight+pageGap;
    NSUInteger first=MAX(1,floor((NSMinY(dirty)-origin.y)/stride));
    NSUInteger last=MIN(pages.pageCount-1,ceil((NSMaxY(dirty)-origin.y)/stride));
    for (NSUInteger n=first;n<=last;n++) {
        NSRect area=NSMakeRect(0,n*stride,pages.size.width,pages.printableHeight);
        if (!NSIntersectsRect(dirty,NSOffsetRect(area,origin.x,origin.y))) continue;
        NSRange run=[layout glyphRangeForBoundingRect:area inTextContainer:pages];
        if (!run.length) continue;
        NSUInteger index=[layout characterIndexForGlyphAtIndex:run.location];
        NSTextTableBlock *cell=ordinaryCell(text,index);
        NSRange header=markedTableHeader(text,cell,index);
        if (!header.length) continue;
        NSRange headerGlyphs=[layout glyphRangeForCharacterRange:header actualCharacterRange:NULL];
        NSRect frame=[layout boundingRectForGlyphRange:headerGlyphs inTextContainer:pages];
        NSRect firstCell=[layout boundsRectForTextBlock:cell atIndex:run.location effectiveRange:NULL];
        if (NSMinY(firstCell)-NSMinY(area)<NSHeight(frame)+6 || NSMinY(frame)>=NSMinY(area)) continue;
        CGFloat shift=NSMinY(area)+6-NSMinY(frame);
        NSPoint at=NSMakePoint(origin.x,origin.y+shift);
        [NSGraphicsContext saveGraphicsState];
        NSRectClip(NSMakeRect(origin.x,origin.y+NSMinY(area),NSWidth(area),NSMinY(firstCell)-NSMinY(area)));
        [layout drawBackgroundForGlyphRange:headerGlyphs atPoint:at];
        [layout drawGlyphsForGlyphRange:headerGlyphs atPoint:at];
        [NSGraphicsContext restoreGraphicsState];
    }
}

// Restrict generated accessibility tags to explicit PDF contexts. A regular
// print preview can be backed by a screen or bitmap graphics context.
static void drawAccessibleRuns(NSLayoutManager *layout,NSRange glyphs,NSPoint origin) {
    if (!glyphs.length) return;
    CGContextRef pdf=NSGraphicsContext.currentContext.CGContext;
    NSTextStorage *text=layout.textStorage;
    NSRange characters=[layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    NSTextTable *table=nil;
    NSInteger row=-1;
    for (NSUInteger i=characters.location;i<NSMaxRange(characters);) {
        NSParagraphStyle *style=[text attribute:NSParagraphStyleAttributeName atIndex:i effectiveRange:NULL];
        NSTextTableBlock *cell=ordinaryCell(text,i);
        NSRange part=cell ? [text rangeOfTextBlock:cell atIndex:i] : [text.string paragraphRangeForRange:NSMakeRange(i,0)];
        part=NSIntersectionRange(part,characters);
        if (!part.length || NSMaxRange(part)<=i) break;
        if (table && (table!=cell.table || row!=cell.startingRow)) { CGPDFContextEndTag(pdf); row=-1; }
        if (table && table!=cell.table) { CGPDFContextEndTag(pdf); table=nil; }
        if (cell) {
            if (!table) { table=cell.table; CGPDFContextBeginTag(pdf,CGPDFTagTypeTable,NULL); }
            if (row<0) { row=cell.startingRow; CGPDFContextBeginTag(pdf,CGPDFTagTypeTableRow,NULL); }
            BOOL header=[text attribute:@"BLTableHeader" atIndex:i effectiveRange:NULL]!=nil;
            CGPDFContextBeginTag(pdf,header ? CGPDFTagTypeTableHeaderCell : CGPDFTagTypeTableDataCell,NULL);
        } else {
            NSInteger level=style.headerLevel;
            CGPDFContextBeginTag(pdf,level>=1 && level<=6 ? CGPDFTagTypeHeader1+level-1 : CGPDFTagTypeParagraph,NULL);
        }
        NSRange output=NSIntersectionRange(glyphs,[layout glyphRangeForCharacterRange:part actualCharacterRange:NULL]);
        [layout drawGlyphsForGlyphRange:output atPoint:origin];
        CGPDFContextEndTag(pdf);
        i=NSMaxRange(part);
    }
    if (row>=0) CGPDFContextEndTag(pdf);
    if (table) CGPDFContextEndTag(pdf);
}
