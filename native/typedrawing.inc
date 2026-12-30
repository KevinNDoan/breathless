// Measure the actual line fragments, not a point-size estimate. Both the
// drift report and editing guides use the same page-relative coordinates.
static CGFloat gridDrift(NSLayoutManager *layout,NSUInteger glyph,CGFloat step) {
    if (!isfinite(step) || step<4) return 0;
    NSRect line=[layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
    CGFloat y=NSMinY(line)+[layout locationForGlyphAtIndex:glyph].y;
    NSTextContainer *container=[layout textContainerForGlyphAtIndex:glyph effectiveRange:NULL];
    if ([container isKindOfClass:BLPageContainer.class] && [(BLPageContainer *)container sheetHeight]>0)
        y=fmod(y,[(BLPageContainer *)container sheetHeight]+pageGap);
    return y-round(y/step)*step;
}
static void drawTypeDetails(NSLayoutManager *layout,NSTextContainer *container,NSPoint origin,NSRect dirty,BOOL editing) {
    if (!layout.textStorage.length) return;
    NSRange glyphs=[layout glyphRangeForBoundingRect:NSOffsetRect(dirty,-origin.x,-origin.y) inTextContainer:container];
    NSRange range=[layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    [layout.textStorage enumerateAttributesInRange:range options:0 usingBlock:^(NSDictionary *a, NSRange run, BOOL *stop){
        (void)stop;
        if (!a[@"BLRuby"] && !(editing && (a[@"BLGrid"] || a[@"BLHanging"]))) return;
        NSRange g=[layout glyphRangeForCharacterRange:run actualCharacterRange:NULL];
        for (NSUInteger i=g.location;i<NSMaxRange(g);) {
            NSRange line;
            NSRect rect=[layout lineFragmentRectForGlyphAtIndex:i effectiveRange:&line];
            rect=NSOffsetRect(rect,origin.x,origin.y);
            if (editing && a[@"BLHanging"]) {
                [[BLAccent() colorWithAlphaComponent:0.5] setFill];
                NSParagraphStyle *style=a[NSParagraphStyleAttributeName];
                NSRectFill(NSMakeRect(origin.x+style.headIndent,NSMinY(rect),0.6,NSHeight(rect)));
                NSRectFill(NSMakeRect(origin.x+container.size.width+MIN(0,style.tailIndent),NSMinY(rect),0.6,NSHeight(rect)));
            }
            if (editing && a[@"BLGrid"]) {
                CGFloat delta=gridDrift(layout,i,[a[@"BLGrid"] doubleValue]);
                CGFloat y=NSMinY(rect)+[layout locationForGlyphAtIndex:i].y-delta;
                [[BLAccent() colorWithAlphaComponent:0.2] setFill];
                NSRectFill(NSMakeRect(NSMinX(rect),y,NSWidth(rect),0.5));
                if (fabs(delta)>0.75) { [BLRGB(0xC17631) setFill]; NSRectFill(NSMakeRect(NSMinX(rect)-5,y-2,2.5,4)); }
            }
            if (a[@"BLRuby"] && i==g.location) {
                NSRect r=[layout boundingRectForGlyphRange:NSIntersectionRange(line,g) inTextContainer:container];
                NSFont *font=a[NSFontAttributeName];
                NSDictionary *attr=@{NSFontAttributeName:[NSFont systemFontOfSize:MAX(6,font.pointSize*0.5)],NSForegroundColorAttributeName:a[NSForegroundColorAttributeName] ?: ink()};
                NSString *s=a[@"BLRuby"];
                NSSize size=[s sizeWithAttributes:attr];
                [s drawAtPoint:NSMakePoint(origin.x+NSMidX(r)-size.width/2,origin.y+NSMinY(r)-size.height) withAttributes:attr];
            }
            if (NSMaxRange(line)<=i) break;
            i=NSMaxRange(line);
        }
    }];
    if (!editing) return;
    NSString *s=layout.textStorage.string;
    for (NSUInteger i=range.location;i<NSMaxRange(range);i++) {
        unichar c=[s characterAtIndex:i];
        if (c<0x2066 || c>0x2069) continue;
        NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:i];
        NSRect r=[layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
        CGFloat x=origin.x+NSMinX(r)+[layout locationForGlyphAtIndex:glyph].x;
        [c==0x2069 ? @"⌝" : @"⌜" drawAtPoint:NSMakePoint(x-2,origin.y+NSMinY(r)-3)
            withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:8],NSForegroundColorAttributeName:BLAccent()}];
    }
}

// Unicode scalar names are cached per lookup to avoid one transform per
// character during scrolling. Supplementary characters use UTF-32 directly.
static NSString *glyphName(NSString *glyph) {
    NSMutableString *name=glyph.mutableCopy;
    CFStringTransform((__bridge CFMutableStringRef)name,NULL,kCFStringTransformToUnicodeName,NO);
    if ([name hasPrefix:@"\\N{"] && [name hasSuffix:@"}"]) return [name substringWithRange:NSMakeRange(3,name.length-4)];
    return name;
}
static NSFont *variedFont(NSFont *font, NSString *encoded) {
    if (!encoded.length) return font;
    id raw=[NSJSONSerialization JSONObjectWithData:[encoded dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![raw isKindOfClass:NSDictionary.class]) return font;
    NSMutableDictionary *settings=[NSMutableDictionary dictionary];
    for (NSDictionary *axis in CFBridgingRelease(CTFontCopyVariationAxes((__bridge CTFontRef)font))) {
        NSNumber *key=axis[(__bridge NSString *)kCTFontVariationAxisIdentifierKey];
        id n=raw[key.stringValue];
        if (![n isKindOfClass:NSNumber.class]) continue;
        CGFloat lo=[axis[(__bridge NSString *)kCTFontVariationAxisMinimumValueKey] doubleValue];
        CGFloat hi=[axis[(__bridge NSString *)kCTFontVariationAxisMaximumValueKey] doubleValue];
        settings[key]=@(MAX(lo,MIN(hi,[n doubleValue])));
    }
    if (!settings.count) return font;
    NSFontDescriptor *desc=[font.fontDescriptor fontDescriptorByAddingAttributes:@{NSFontVariationAttribute:settings}];
    return [NSFont fontWithDescriptor:desc size:font.pointSize] ?: font;
}
