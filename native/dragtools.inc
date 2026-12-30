// Column edits are committed once, on mouse-up. The text is left untouched
// during dragging so typing, table selection, and Undo remain in sync.
- (NSTextTableBlock *)borderAt:(NSPoint)point frame:(NSRect *)hit {
    if (!self.editable || !self.string.length) return nil;
    NSPoint p=NSMakePoint(point.x-self.textContainerOrigin.x,point.y-self.textContainerOrigin.y);
    for (NSInteger d=-1;d<=1;d+=2) {
        NSPoint probe=NSMakePoint(p.x+d*7,p.y);
        NSUInteger glyph=[self.layoutManager glyphIndexForPoint:probe inTextContainer:self.textContainer];
        if (glyph>=self.layoutManager.numberOfGlyphs) continue;
        NSUInteger index=[self.layoutManager characterIndexForGlyphAtIndex:glyph];
        NSTextTableBlock *cell=[self tableCellAt:index];
        if (!cell || cell.columnSpan!=1 || cell.rowSpan!=1 || cell.table.numberOfColumns<2) continue;
        NSRect frame=[self.layoutManager boundsRectForTextBlock:cell atIndex:glyph effectiveRange:NULL];
        if (NSWidth(frame)<=0 || p.y<NSMinY(frame) || p.y>NSMaxY(frame) || fabs(p.x-NSMaxX(frame))>4) continue;
        if (hit) *hit=NSOffsetRect(frame,self.textContainerOrigin.x,self.textContainerOrigin.y);
        return cell;
    }
    return nil;
}
// Compare only moving edges. A fixed left or top edge must not keep a
// permanent guide lit and hide the closer edge of a neighboring image.
- (NSPoint)pictureGuidesFor:(NSRect)image previous:(NSRect)previous {
    __block NSPoint guide=NSMakePoint(NAN,NAN);
    CGFloat tolerance=5/MAX(.25,self.enclosingScrollView ? self.enclosingScrollView.magnification : 1);
    __block CGFloat dx=tolerance,dy=tolerance;
    void (^consider)(NSRect,BOOL)=^(NSRect target,BOOL page) {
        CGFloat xs[]={NSMinX(image),NSMidX(image),NSMaxX(image)};
        CGFloat ys[]={NSMinY(image),NSMidY(image),NSMaxY(image)};
        CGFloat oldX[]={NSMinX(previous),NSMidX(previous),NSMaxX(previous)};
        CGFloat oldY[]={NSMinY(previous),NSMidY(previous),NSMaxY(previous)};
        CGFloat x[]={NSMinX(target),NSMidX(target),NSMaxX(target)};
        CGFloat y[]={NSMinY(target),NSMidY(target),NSMaxY(target)};
        // A center travels half as far as the dragged edge. Prefer the
        // edge when the same resize would simultaneously align both.
        for (int k=0;k<3;k++) for (int j=0;j<3;j++) {
            int i=k==0 ? 0 : k==1 ? 2 : 1;
            CGFloat sx=fabs(xs[i]-x[j])*(i==1 ? 2 : 1), sy=fabs(ys[i]-y[j])*(i==1 ? 2 : 1);
            if (fabs(xs[i]-oldX[i])>.1 && sx<dx) { dx=sx; guide.x=x[j]; }
            if (!page && fabs(ys[i]-oldY[i])>.1 && sy<dy) { dy=sy; guide.y=y[j]; }
        }
    };
    NSPoint o=self.textContainerOrigin;
    consider(NSMakeRect(o.x,0,self.textContainer.size.width,0),YES);
    if (self.paperSize.width>0) consider(NSMakeRect(NSMidX(self.bounds),0,0,0),YES);
    NSRect local=NSOffsetRect(self.visibleRect,-o.x,-o.y);
    NSRange glyphs=[self.layoutManager glyphRangeForBoundingRect:local inTextContainer:self.textContainer];
    NSRange range=[self.layoutManager characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:range options:0 usingBlock:^(NSTextAttachment *attachment,NSRange r,BOOL *stop){
        (void)stop;
        if (![attachment.attachmentCell isKindOfClass:BLImageCell.class] || r.location==self.selectedRange.location) return;
        NSRange run=[self.layoutManager glyphRangeForCharacterRange:r actualCharacterRange:NULL];
        NSRect other=[self.layoutManager boundingRectForGlyphRange:run inTextContainer:self.textContainer];
        if ([self.textContainer isKindOfClass:BLPageContainer.class]) {
            BLWrappedPicture *floating=[(BLPageContainer *)self.textContainer pictureAtIndex:r.location];
            if (floating) other=floating.frame;
        }
        if (!NSIsEmptyRect(other)) consider(NSOffsetRect(other,o.x,o.y),NO);
    }];
    return guide;
}
- (void)drawDragGuide {
    NSRect visible=self.visibleRect;
    CGFloat x=0;
    NSString *label=nil;
    if (self.dragColumn) {
        x=NSMinX(self.dragFrame)+self.columnPoints;
        label=[NSString stringWithFormat:@"%.1f pt",self.columnPoints];
    } else if (self.dragCell) {
        NSPoint guide=[self pictureGuidesFor:self.selectedImageRect previous:self.dragFrame];
        [BLAccent() setFill];
        if (isfinite(guide.y)) NSRectFill(NSMakeRect(NSMinX(visible),guide.y,NSWidth(visible),.7));
        if (!isfinite(guide.x)) return;
        x=guide.x;
    }
    if (x<=0) return;
    [BLAccent() setFill];
    NSRectFill(NSMakeRect(x,NSMinY(visible),.7,NSHeight(visible)));
    if (label) {
        NSDictionary *attrs=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:10 weight:NSFontWeightRegular],NSForegroundColorAttributeName:NSColor.whiteColor};
        CGFloat width=[label sizeWithAttributes:attrs].width+12;
        NSRect badge=NSMakeRect(MIN(NSMaxX(visible)-width-4,x+6),MAX(NSMinY(visible)+5,NSMinY(self.dragFrame)-22),width,18);
        [[NSBezierPath bezierPathWithRoundedRect:badge xRadius:5 yRadius:5] fill];
        [label drawAtPoint:NSMakePoint(NSMinX(badge)+6,NSMinY(badge)+2) withAttributes:attrs];
    }
}
- (void)finishColumnDrag:(NSEvent *)event {
    NSTextTableBlock *cell=self.dragColumn;
    self.dragColumn=nil; self.needsDisplay=YES;
    if (fabs(self.columnPoints-NSWidth(self.dragFrame))<1) return;
    CGFloat delta=self.columnPoints-NSWidth(self.dragFrame);
    NSUInteger columns=cell.table.numberOfColumns,index=cell.startingColumn;
    BOOL locked=(event.modifierFlags & NSEventModifierFlagOption)!=0;
    NSUInteger neighbor=(index+1)%columns;
    NSRange range=[self.textStorage rangeOfTextTable:cell.table atIndex:self.columnAnchor];
    if (range.location==NSNotFound) return;
    NSMutableArray *widths=[NSMutableArray array];
    for (NSUInteger pos=range.location;pos<NSMaxRange(range);) {
        NSTextTableBlock *b=[self tableCellAt:pos];
        if (!b || b.table!=cell.table || b.columnSpan!=1 || b.rowSpan!=1) { NSBeep(); return; }
        if (widths.count<columns) {
            NSUInteger glyph=[self.layoutManager glyphIndexForCharacterAtIndex:pos];
            CGFloat w=NSWidth([self.layoutManager boundsRectForTextBlock:b atIndex:glyph effectiveRange:NULL]);
            if (w<=0) return;
            [widths addObject:@(w)];
        }
        NSRange block=[self.textStorage rangeOfTextBlock:b atIndex:pos];
        if (block.location!=pos || !block.length) return;
        pos=NSMaxRange(block);
    }
    if (widths.count!=columns) return;
    if (locked) delta=MIN(delta,[widths[neighbor] doubleValue]-18);
    widths[index]=@(MAX(18,[widths[index] doubleValue]+delta));
    if (locked) widths[neighbor]=@(MAX(18,[widths[neighbor] doubleValue]-delta));
    CGFloat total=0;
    for (NSNumber *w in widths) total+=w.doubleValue;
    NSTextTable *table=cell.table.copy;
    table.layoutAlgorithm=NSTextTableFixedLayoutAlgorithm;
    if (!locked) [table setContentWidth:MIN(99.5,100*total/MAX(1,self.textContainer.size.width)) type:NSTextBlockPercentageValueType];
    NSMapTable *cache=[NSMapTable strongToStrongObjectsMapTable];
    [self transformRange:range name:@"Adjust Column Width" transform:^(NSMutableDictionary *attrs) {
        NSMutableParagraphStyle *p=[attrs[NSParagraphStyleAttributeName] mutableCopy];
        NSTextTableBlock *old=(NSTextTableBlock *)p.textBlocks.lastObject;
        NSTextTableBlock *updated=[cache objectForKey:old];
        if (!updated) {
            updated=[[NSTextTableBlock alloc] initWithTable:table startingRow:old.startingRow rowSpan:1 startingColumn:old.startingColumn columnSpan:1];
            for (NSRectEdge edge=NSMinXEdge;edge<=NSMaxYEdge;edge++) {
                for (NSTextBlockLayer layer=NSTextBlockPadding;layer<=NSTextBlockMargin;layer++)
                    [updated setWidth:[old widthForLayer:layer edge:edge] type:[old widthValueTypeForLayer:layer edge:edge] forLayer:layer edge:edge];
                [updated setBorderColor:[old borderColorForEdge:edge] forEdge:edge];
            }
            [updated setContentWidth:100*[widths[old.startingColumn] doubleValue]/total type:NSTextBlockPercentageValueType];
            updated.backgroundColor=old.backgroundColor; updated.verticalAlignment=old.verticalAlignment;
            [cache setObject:updated forKey:old];
        }
        p.textBlocks=@[updated];
        attrs[NSParagraphStyleAttributeName]=p;
    }];
}
