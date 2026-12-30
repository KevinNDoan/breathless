// Rules live on a cell's paragraph terminator. Replacement of the visible
// contents leaves its identity, constraints and dependent formulas intact.
NSArray *BLInvalidDataCells(NSAttributedString *content) {
    NSMutableArray *issues=[NSMutableArray array];
    [content enumerateAttribute:@"BLValidation" inRange:NSMakeRange(0,content.length) options:0 usingBlock:^(NSString *rule, NSRange r, BOOL *stop) {
        (void)stop;
        if (!rule.length) return;
        NSUInteger end=NSMaxRange(r);
        for (NSUInteger i=r.location;i<end;) {
            NSParagraphStyle *p=[content attribute:NSParagraphStyleAttributeName atIndex:i effectiveRange:NULL];
            NSTextTableBlock *cell=(NSTextTableBlock *)p.textBlocks.lastObject;
            if (![cell isKindOfClass:NSTextTableBlock.class]) break;
            NSRange range=[content rangeOfTextBlock:cell atIndex:i];
            if (!range.length || range.location==NSNotFound || NSMaxRange(range)<=i) break;
            i=NSMaxRange(range);
            NSString *value=[[content.string substringWithRange:range] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            NSArray *bounds=[rule componentsSeparatedByString:@":"];
            BOOL valid=value.length>0;
            if (bounds.count==2) {
                NSScanner *scan=[NSScanner scannerWithString:value]; double x;
                valid=[scan scanDouble:&x] && scan.isAtEnd && isfinite(x) && x>=[bounds[0] doubleValue] && x<=[bounds[1] doubleValue];
            }
            if (!valid) [issues addObject:@[[NSString stringWithFormat:@"Cell %C%ld",(unichar)('A'+cell.startingColumn),cell.startingRow+1],
                bounds.count==2 ? [NSString stringWithFormat:@"Expected a number between %@ and %@",bounds[0],bounds[1]] : @"A value is required.",[NSValue valueWithRange:range]]];
        }
    }];
    return issues;
}

- (NSTextAttachment *)dataChart:(NSArray<NSNumber *> *)values labels:(NSArray<NSString *> *)labels title:(NSString *)title {
    if (!values.count || values.count>40) return nil;
    CGFloat w=400,h=48+values.count*24;
    NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(w,h)];
    [image lockFocusFlipped:YES];
    [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(0,0,w,h));
    NSDictionary *label=@{NSFontAttributeName:[NSFont systemFontOfSize:13],NSForegroundColorAttributeName:ink()};
    [title drawInRect:NSMakeRect(9,8,w-18,24) withAttributes:label];
    double maximum=1;
    for (NSNumber *n in values) maximum=MAX(maximum,fabs(n.doubleValue));
    BOOL signedAxis=[[values valueForKeyPath:@"@min.self"] doubleValue]<0;
    CGFloat zero=signedAxis ? 180 : 48, scale=signedAxis ? 130 : 262;
    for (NSUInteger i=0;i<values.count;i++) {
        CGFloat y=36+i*24;
        [labels[i] drawAtPoint:NSMakePoint(8,y) withAttributes:label];
        double value=values[i].doubleValue;
        [value<0 ? BLRGB(0xBF6540) : BLRGB(0x3C739D) setFill];
        NSRectFill(NSMakeRect(zero+MIN(0,value/maximum)*scale,y+2,fabs(value/maximum)*scale,13));
        [[NSString stringWithFormat:@"%.5g",value] drawAtPoint:NSMakePoint(316,y) withAttributes:label];
    }
    [image unlockFocus];
    return imageAttachment(image.TIFFRepresentation,@"tiff",260);
}
