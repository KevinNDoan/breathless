// Keep the row handles out of the document and its print layout.
- (NSArray *)visibleRows {
    NSUInteger caret=self.selectedRange.location;
    NSTextTableBlock *active=[self tableCellAt:caret];
    if (!self.editable || !active || !self.moveTableRow) return nil;
    NSRange range=[self.textStorage rangeOfTextTable:active.table atIndex:caret];
    if (range.location==NSNotFound) return nil;
    NSRect visible=NSOffsetRect(self.visibleRect,-self.textContainerOrigin.x,-self.textContainerOrigin.y);
    NSRange glyphs=[self.layoutManager glyphRangeForBoundingRect:visible inTextContainer:self.textContainer];
    NSRange text=[self.layoutManager characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    NSRange show=NSIntersectionRange(range,text);
    if (!show.length) return nil;
    NSTextTableBlock *start=[self tableCellAt:show.location];
    if (!start) return nil;
    NSUInteger pos=[self.textStorage rangeOfTextBlock:start atIndex:show.location].location;
    NSMutableArray *handles=[NSMutableArray array];
    while (pos<NSMaxRange(show)) {
        NSTextTableBlock *cell=[self tableCellAt:pos];
        if (!cell || cell.table!=active.table || cell.rowSpan!=1 || cell.columnSpan!=1) return nil;
        NSRange r=[self.textStorage rangeOfTextBlock:cell atIndex:pos];
        if (!r.length || r.location!=pos) return nil;
        if (cell.startingColumn==0) {
            NSUInteger glyph=[self.layoutManager glyphIndexForCharacterAtIndex:pos];
            NSRect b=[self.layoutManager boundsRectForTextBlock:cell atIndex:glyph effectiveRange:NULL];
            b=NSOffsetRect(b,self.textContainerOrigin.x,self.textContainerOrigin.y);
            NSRect hit=NSMakeRect(MAX(0,NSMinX(b)-15),NSMidY(b)-8,13,16);
            [handles addObject:@[@(cell.startingRow),@(pos),[NSValue valueWithRect:hit],[NSValue valueWithRect:b]]];
        }
        pos=NSMaxRange(r);
    }
    return handles;
}
- (void)drawRowHandles {
    NSArray *rows=self.visibleRows;
    for (NSArray *row in rows) {
        NSRect b=[row[2] rectValue];
        if ([row[0] isEqual:self.dropRow] && ![row[0] isEqual:self.grabRow]) {
            NSRect cell=[row[3] rectValue];
            CGFloat y=[row[0] integerValue]>self.grabRow.integerValue ? NSMaxY(cell) : NSMinY(cell);
            [BLAccent() setFill];
            NSRectFill(NSMakeRect(NSMinX(cell),y-1,self.textContainer.size.width,2));
        }
        [([row[0] isEqual:self.grabRow] ? BLAccent() : BLRGB(0x9FA8B5)) setFill];
        for (int x=0;x<2;x++) for (int y=0;y<3;y++)
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(NSMinX(b)+3+x*4,NSMinY(b)+3+y*4,1.7,1.7)] fill];
    }
}
- (BOOL)beginRowDragAt:(NSPoint)point {
    if (point.x>self.textContainerOrigin.x+4 || !self.moveTableRow) return NO;
    for (NSArray *row in self.visibleRows) if (NSPointInRect(point,[row[2] rectValue])) {
        self.grabRow=self.dropRow=row[0];
        NSUInteger start=[row[1] unsignedIntegerValue],end=start;
        NSTextTableBlock *base=[self tableCellAt:start];
        while (end<self.string.length) {
            NSTextTableBlock *cell=[self tableCellAt:end];
            if (!cell || cell.table!=base.table || cell.startingRow!=base.startingRow) break;
            NSRange range=[self.textStorage rangeOfTextBlock:cell atIndex:end];
            if (!range.length || range.location!=end) break;
            end=NSMaxRange(range);
        }
        self.selectedRange=NSMakeRange(start,end-start);
        self.needsDisplay=YES;
        [NSCursor.closedHandCursor set];
        return YES;
    }
    return NO;
}
- (void)dragRow:(NSEvent *)event {
    [self autoscroll:event];
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    CGFloat distance=CGFLOAT_MAX;
    for (NSArray *row in self.visibleRows) {
        CGFloat candidate=fabs(NSMidY([row[3] rectValue])-p.y);
        if (candidate<distance) { distance=candidate; self.dropRow=row[0]; }
    }
    self.needsDisplay=YES;
}
- (void)placeRow {
    if (![self.grabRow isEqual:self.dropRow] && self.moveTableRow) self.moveTableRow(self.dropRow.integerValue);
    self.dropRow=nil; self.grabRow=nil; self.needsDisplay=YES;
    [NSCursor.arrowCursor set];
}
