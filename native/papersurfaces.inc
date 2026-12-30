// Screen and print share geometry, with separate paper colors and borders.
// Proof marks are deliberately excluded from final output unless opted in.
static NSColor *paperInk(NSString *hex) {
    if (hex.length!=6) return nil;
    NSScanner *scanner=[NSScanner scannerWithString:hex]; unsigned color;
    if (![scanner scanHexInt:&color] || !scanner.isAtEnd) return nil;
    return BLRGB(color);
}
static NSArray *paperParameters(NSString *s,NSUInteger count) {
    NSArray *a=[s componentsSeparatedByString:@","];
    if (a.count!=count) return nil;
    for (NSString *part in a) {
        NSScanner *scanner=[NSScanner scannerWithString:part]; double value;
        if (![scanner scanDouble:&value] || !scanner.isAtEnd || !isfinite(value)) return nil;
    }
    return a;
}
static void decoratePaper(NSDictionary *options,NSString *watermark,NSRect paper,BOOL screen,BOOL proof) {
    NSArray *art=[options[screen ? @"screenPaper" : @"printPaper"] componentsSeparatedByString:@","];
    if (art.count==2) {
        NSColor *paperColor=paperInk(art[0]),*edge=paperInk(art[1]);
        if (paperColor) { [paperColor setFill]; NSRectFill(paper); }
        if (edge) { [edge setStroke]; [[NSBezierPath bezierPathWithRect:NSInsetRect(paper,12,12)] stroke]; }
    }
    NSArray *crop=paperParameters(options[@"guides"],2);
    if ((screen || proof) && crop) {
        for (NSUInteger i=0;i<2;i++) {
            CGFloat inset=MAX(0,MIN(144,[crop[0] doubleValue]-(i ? [crop[1] doubleValue] : 0)));
            NSBezierPath *line=[NSBezierPath bezierPathWithRect:NSInsetRect(paper,inset,inset)];
            CGFloat dashes[]={4,3}; [line setLineDash:dashes count:2 phase:0]; line.lineWidth=.7;
            [i ? BLRGB(0xD05953) : BLRGB(0x298782) setStroke]; [line stroke];
        }
    }
    NSArray *fields=[watermark componentsSeparatedByString:@"\n"];
    if (fields.count==4 && (screen || proof || [fields[2] boolValue])) {
        CGFloat opacity=[fields[0] doubleValue],angle=[fields[1] doubleValue];
        if (!isfinite(opacity) || !isfinite(angle)) return;
        [NSGraphicsContext saveGraphicsState];
        NSRectClip(paper);
        NSAffineTransform *t=[NSAffineTransform transform]; [t translateXBy:NSMidX(paper) yBy:NSMidY(paper)]; [t rotateByDegrees:angle]; [t concat];
        NSDictionary *style=@{NSFontAttributeName:[NSFont systemFontOfSize:MIN(62,NSWidth(paper)*1.2/MAX(1,[fields[3] length]))],
                              NSForegroundColorAttributeName:[BLRGB(0x415673) colorWithAlphaComponent:MAX(.01,MIN(1,opacity/100))]};
        NSSize size=[fields[3] sizeWithAttributes:style];
        [fields[3] drawAtPoint:NSMakePoint(-size.width/2,-size.height/2) withAttributes:style];
        [NSGraphicsContext restoreGraphicsState];
    }
}
static NSUInteger marginNumbers(NSLayoutManager *layout,NSTextContainer *container,NSRect source,NSPoint target,NSUInteger last,BOOL skip) {
    NSRange glyphs=[layout glyphRangeForBoundingRect:source inTextContainer:container];
    NSDictionary *style=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:8 weight:NSFontWeightRegular],NSForegroundColorAttributeName:muted()};
    for (NSUInteger i=glyphs.location;i<NSMaxRange(glyphs);) {
        NSRange line;
        NSRect rect=[layout lineFragmentUsedRectForGlyphAtIndex:i effectiveRange:&line];
        if (NSMaxRange(line)<=i) break;
        i=NSMaxRange(line);
        if (NSMinY(rect)<NSMinY(source) || NSMinY(rect)>=NSMaxY(source)) continue;
        if (skip) {
            NSRange chars=[layout characterRangeForGlyphRange:line actualGlyphRange:NULL];
            NSString *s=[layout.textStorage.string substringWithRange:chars];
            if (![s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) continue;
        }
        NSString *number=@(++last).stringValue;
        [number drawAtPoint:NSMakePoint(target.x-[number sizeWithAttributes:style].width-5,target.y+NSMinY(rect)-NSMinY(source)+1) withAttributes:style];
    }
    return last;
}
// Each placement is a page, left, top, width, height tuple. Coordinates
// are independent, so a sidebar can continue in a wider box pages later.
static NSArray *chainBoxes(NSString *spec) {
    if (!spec.length) return nil;
    NSArray *items=[spec componentsSeparatedByString:@";"];
    if (items.count>256) return nil;
    NSMutableArray *result=[NSMutableArray array];
    NSInteger previous=0;
    for (NSString *part in items) {
        NSArray *a=paperParameters([part stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet],5);
        if (!a || [a[0] integerValue]<=previous || [a[0] integerValue]>100000 || [a[1] doubleValue]<0 || [a[2] doubleValue]<0 ||
            [a[3] doubleValue]<24 || [a[4] doubleValue]<14 || [a[3] doubleValue]>3600 || [a[4] doubleValue]>3600) return nil;
        [result addObject:a]; previous=[a[0] integerValue];
    }
    return result;
}
static NSUInteger drawChain(NSString *s,NSArray *boxes,NSUInteger page,NSRect frame,BOOL warn) {
    if (!s.length || !boxes.count) return 0;
    NSUInteger slot=[boxes indexOfObjectPassingTest:^BOOL(NSArray *a,NSUInteger i,BOOL *stop){ (void)i; (void)stop; return (NSUInteger)MAX(0,[a[0] integerValue])==page; }];
    if (slot==NSNotFound) return 0;
    NSTextStorage *source=[[NSTextStorage alloc] initWithString:s attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:10]}];
    NSLayoutManager *layout=[NSLayoutManager new]; [source addLayoutManager:layout];
    NSTextContainer *container=nil;
    NSRect box=NSZeroRect;
    for (NSUInteger n=0;n<=slot;n++) {
        NSArray *a=boxes[n];
        CGFloat w=MIN(NSWidth(frame),MAX(24,[a[3] doubleValue])),h=MIN(NSHeight(frame),MAX(14,[a[4] doubleValue]));
        box=NSMakeRect(NSMinX(frame)+MIN(NSWidth(frame)-w,MAX(0,[a[1] doubleValue])),
                       NSMinY(frame)+MIN(NSHeight(frame)-h,MAX(0,[a[2] doubleValue])),w,h);
        container=[[NSTextContainer alloc] initWithSize:box.size];
        [layout addTextContainer:container];
    }
    [layout ensureLayoutForTextContainer:container];
    NSRange glyphs=[layout glyphRangeForTextContainer:container];
    NSUInteger remaining=source.length-NSMaxRange([layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL]);
    [layout drawGlyphsForGlyphRange:glyphs atPoint:box.origin];
    if (warn) {
        BOOL over=remaining && slot==boxes.count-1;
        [over ? BLRGB(0xC14C31) : BLAccent() setStroke];
        [[NSBezierPath bezierPathWithRect:box] stroke];
        if (over) [[NSString stringWithFormat:@"+%lu",remaining] drawAtPoint:NSMakePoint(NSMaxX(box)-36,NSMaxY(box)+1)
            withAttributes:@{NSForegroundColorAttributeName:BLRGB(0xC14C31),NSFontAttributeName:[NSFont systemFontOfSize:10]}];
    }
    return remaining;
}
static NSUInteger flowBoxes(NSDictionary *options,NSUInteger page,NSRect frame,BOOL warn) {
    NSUInteger left=0;
    NSArray *a=paperParameters(options[@"boxes"],6);
    if (a && page>=(NSUInteger)MAX(0,[a[0] integerValue]) && page<=(NSUInteger)MAX(0,[a[1] integerValue]) && page-(NSUInteger)MAX(0,[a[0] integerValue])<=1000) {
        NSMutableArray *boxes=[NSMutableArray array];
        for (NSUInteger i=MAX(1,(NSUInteger)MAX(0,[a[0] integerValue]));i<=MIN(page+1,(NSUInteger)MAX(0,[a[1] integerValue]));i++)
            [boxes addObject:@[@(i),a[2],a[3],a[4],a[5]]];
        left+=drawChain(options[@"boxText"],boxes,page,frame,warn);
    }
    for (NSString *key in options) if ([key hasPrefix:@"Chain/"]) {
        NSString *value=options[key];
        NSRange split=[value rangeOfString:@"\n"];
        if (split.location==NSNotFound) continue;
        left+=drawChain([value substringFromIndex:NSMaxRange(split)],chainBoxes([value substringToIndex:split.location]),page,frame,warn);
    }
    return left;
}
