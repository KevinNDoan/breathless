// RTF may supply flattened formatting without a named style. Compare values
// with the closest available definition and distinguish inference from identity.
static NSString *inspectionColor(NSColor *color) {
    if (!color) return @"None";
    NSColor *rgb=[color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!rgb) return @"Custom color";
    return [NSString stringWithFormat:@"#%02lX%02lX%02lX",lround(rgb.redComponent*255),
            lround(rgb.greenComponent*255),lround(rgb.blueComponent*255)];
}
static NSString *inspectionPoints(CGFloat value) {
    return [NSString stringWithFormat:@"%.4g pt",value];
}
static NSDictionary *inspectionValues(NSDictionary *a) {
    NSFont *f=a[NSFontAttributeName] ?: bodyFont();
    NSParagraphStyle *p=a[NSParagraphStyleAttributeName] ?: NSParagraphStyle.defaultParagraphStyle;
    NSDictionary *align=@{@(NSTextAlignmentLeft):@"Left",@(NSTextAlignmentRight):@"Right",
        @(NSTextAlignmentCenter):@"Centered",@(NSTextAlignmentJustified):@"Justified"};
    return @{@"Typeface":f.displayName ?: f.fontName,@"Font size":inspectionPoints(f.pointSize),
        @"Text color":inspectionColor(a[NSForegroundColorAttributeName] ?: ink()),
        @"Highlight":inspectionColor(a[NSBackgroundColorAttributeName]),
        @"Underline":[a[NSUnderlineStyleAttributeName] integerValue] ? @"On" : @"Off",
        @"Strikethrough":[a[NSStrikethroughStyleAttributeName] integerValue] ? @"On" : @"Off",
        @"Baseline offset":inspectionPoints([a[NSBaselineOffsetAttributeName] doubleValue]),
        @"Alignment":align[@(p.alignment)] ?: @"Natural",
        @"Line height":[NSString stringWithFormat:@"%.3g×",p.lineHeightMultiple ?: 1],
        @"Extra line spacing":inspectionPoints(p.lineSpacing),
        @"Space before":inspectionPoints(p.paragraphSpacingBefore),@"Space after":inspectionPoints(p.paragraphSpacing),
        @"First line":inspectionPoints(p.firstLineHeadIndent),@"Left indent":inspectionPoints(p.headIndent),
        @"Right indent":p.tailIndent>0 ? [inspectionPoints(p.tailIndent) stringByAppendingString:@" from left"] : inspectionPoints(fabs(p.tailIndent))};
}
- (NSArray<NSArray<NSString *> *> *)formatInspection {
    NSUInteger at=self.selectedRange.location;
    NSDictionary *a=self.currentAttributes;
    if (at<self.string.length) {
        if (!self.selectedRange.length && at && [self.string characterAtIndex:at]=='\n' && [self.string characterAtIndex:at-1]!='\n') at--;
        a=[self.textStorage attributesAtIndex:at effectiveRange:NULL];
    }
    NSParagraphStyle *p=a[NSParagraphStyleAttributeName];
    NSFont *f=a[NSFontAttributeName];
    NSInteger level=p.headerLevel;
    NSMutableDictionary *base=self.bodyAttributes.mutableCopy;
    NSMutableParagraphStyle *paragraph=[base[NSParagraphStyleAttributeName] mutableCopy];
    NSString *name=@"Normal text", *source=@"No stored style name. Compared with the document defaults.";
    BOOL known=level>=1 && level<=6;
    NSDictionary *saved=writingDefaults(@"BLParagraphStyles")[@(level).stringValue];
    if (known) name=[NSString stringWithFormat:@"Heading %ld",level];
    if (!level && [f.fontName isEqual:@"Georgia-Italic"] && p.headIndent==24) {
        name=@"Quote"; source=@"Inferred from the typeface and indentation.";
        base[NSFontAttributeName]=[NSFont fontWithName:@"Georgia-Italic" size:12] ?: base[NSFontAttributeName];
        paragraph.headIndent=24; paragraph.firstLineHeadIndent=24;
    } else if (!level && p.paragraphSpacing==12 && [@[@26,@36,@15,@21] containsObject:@(f.pointSize)]) {
        BOOL title=f.pointSize==26 || f.pointSize==36;
        name=title ? @"Title" : @"Subtitle"; source=@"Inferred from the size and paragraph spacing.";
        base[NSFontAttributeName]=[NSFontManager.sharedFontManager convertFont:base[NSFontAttributeName] toSize:title ? 26 : 15];
        paragraph.paragraphSpacing=12; paragraph.paragraphSpacingBefore=8;
    } else if (saved) {
        source=@"Saved paragraph style"; known=YES;
        applyStyleValues(saved,base,level);
        paragraph=base[NSParagraphStyleAttributeName];
    } else if (known) {
        source=@"Built-in heading style";
        CGFloat size=[@[@0,@21,@17,@14,@13,@12,@11][level] doubleValue];
        base[NSFontAttributeName]=level<=3 ? ([NSFont fontWithName:@"Helvetica Neue" size:size] ?: [NSFont systemFontOfSize:size])
            : [NSFontManager.sharedFontManager convertFont:base[NSFontAttributeName] toSize:size];
        paragraph.paragraphSpacingBefore=level<=3 ? 10 : 8;
        paragraph.paragraphSpacing=level<=3 ? 8 : 7;
    } else if (level) {
        name=@"Unknown style"; source=@"No matching definition. Compared with the document defaults.";
    }
    base[NSParagraphStyleAttributeName]=paragraph;
    NSDictionary *reference=inspectionValues(base), *actual=inspectionValues(a);
    NSMutableArray *rows=[NSMutableArray arrayWithObject:@[[@"Base style  ·  " stringByAppendingString:name],source]];
    NSMutableArray *inherited=[NSMutableArray array];
    for (NSString *key in @[@"Typeface",@"Font size",@"Text color",@"Highlight",@"Underline",@"Strikethrough",
         @"Baseline offset",@"Alignment",@"Line height",@"Extra line spacing",@"Space before",@"Space after",@"First line",@"Left indent",@"Right indent"]) {
        if ([reference[key] isEqual:actual[key]]) {
            [inherited addObject:@[[key stringByAppendingString:known ? @"  ·  Inherited" : @"  ·  Matches base"],actual[key]]];
        } else {
            [rows addObject:@[[key stringByAppendingString:known ? @"  ·  Local override" : @"  ·  Differs from base"],
                [NSString stringWithFormat:@"Base %@    →    Current %@",reference[key],actual[key]]]];
        }
    }
    if (rows.count==1) [rows addObject:@[known ? @"No local overrides" : @"No differences", @"All inspected properties match the base."]];
    [rows addObjectsFromArray:inherited];
    return rows;
}
