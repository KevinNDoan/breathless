static CGFloat lineBaseline(NSLayoutManager *layout,NSUInteger glyph) {
    return NSMinY([layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL])+
        [layout locationForGlyphAtIndex:glyph].y;
}

static void centeredLine(NSLayoutManager *layout,NSUInteger glyph,CGFloat ascent,CGFloat descent,NSString *fixture) {
    NSRect used=[layout lineFragmentUsedRectForGlyphAtIndex:glyph effectiveRange:NULL];
    CGFloat baseline=lineBaseline(layout,glyph);
    CGFloat above=baseline-NSMinY(used)-ascent;
    CGFloat below=NSMaxY(used)-baseline-descent;
    // AppKit rounds some unscaled font metrics to whole points and leaves
    // other metrics fractional in the rendered fragment.
    check(fabs(above-below)<.51 && above>=-.51 && below>=-.51,
        [NSString stringWithFormat:@"Balanced line space for %@ at glyph %lu (%.2f above, %.2f below, height %.2f, font %@)",
            fixture,glyph,above,below,NSHeight(used),[layout.textStorage attribute:NSFontAttributeName
            atIndex:[layout characterIndexForGlyphAtIndex:glyph] effectiveRange:NULL]]);
}

static void checkLineLayout(BLWritingView *view,BLFormatBar *bar) {
    NSArray *fonts=@[@"Georgia",@"Helvetica Neue",@"Menlo"];
    NSString *sample=[@"Professor Álvarez" stringByPaddingToLength:140 withString:@" has several words to wrap across the writing column." startingAtIndex:0];
    NSString *body=[sample stringByAppendingString:@"\nAnother paragraph.\n\nThe end."];
    for (NSString *paper in @[@"Letter",@"Pageless"]) {
        for (NSString *family in fonts) for (NSNumber *factor in @[@1,@1.15,@1.5,@2]) {
            [view loadBody:body archive:@""];
            [view choosePaper:paper];
            [view fitDocumentToSize:NSMakeSize(395,485)];
            view.selectedRange=NSMakeRange(0,body.length);
            [view changeFamily:family];
            [view changePointSize:11];
            NSFont *font=fontAt(view,0);
            [view setLineSpacingFactor:factor.doubleValue];
            NSLayoutManager *layout=view.layoutManager;
            [layout ensureLayoutForTextContainer:view.textContainer];
            CGFloat ascent=[layout defaultBaselineOffsetForFont:font], descent=[layout defaultLineHeightForFont:font]-ascent;
            NSUInteger lines=0;
            CGFloat priorEnd=0;
            NSString *fixture=[NSString stringWithFormat:@"%@ %.2fx · %@",family,factor.doubleValue,paper];
            for (NSUInteger g=0;g<layout.numberOfGlyphs;) {
                NSRange range;
                NSRect selection=[layout lineFragmentRectForGlyphAtIndex:g effectiveRange:&range];
                check(NSMinY(selection)>=priorEnd-.2,@"Line fragments preserve separate, ordered selection bands");
                NSRange characters=[layout characterRangeForGlyphRange:range actualGlyphRange:NULL];
                NSString *text=[view.string substringWithRange:characters];
                if ([text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
                    centeredLine(layout,g,ascent,descent,fixture);
                check(NSMaxRange(range)>g,@"Line layout advances through the text");
                g=NSMaxRange(range);
                priorEnd=NSMaxY(selection);
                lines++;
            }
            check(lines>=5,@"Wrapped paragraphs and a blank line take separate line fragments");
            check(NSEqualRanges(view.selectedRange,NSMakeRange(0,body.length)),@"Line spacing keeps the active text selection");
        }
    }

    [view loadBody:@"Professor\nProfessors\nSmall and BIG descenders" archive:@""];
    [view choosePaper:@"Letter"];
    [view fitDocumentToSize:NSMakeSize(810,510)];
    view.selectedRange=NSMakeRange(0,view.string.length);
    [view changeFamily:@"Georgia"];
    [view changePointSize:11];
    NSFont *small=fontAt(view,0);
    NSRange title=[view.string rangeOfString:@"BIG"];
    view.selectedRange=title;
    [view changePointSize:22];
    NSFont *big=fontAt(view,title.location);
    view.selectedRange=NSMakeRange(0,view.string.length);
    [view setLineSpacingFactor:1];
    [view.undoManager removeAllActions];
    NSMenu *spacing=[bar.formatMenu itemWithTitle:@"Line & Paragraph Spacing"].submenu;
    choose(spacing,@"Double");
    CGFloat ascent=[view.layoutManager defaultBaselineOffsetForFont:small];
    CGFloat descent=[view.layoutManager defaultLineHeightForFont:small]-ascent;
    centeredLine(view.layoutManager,0,ascent,descent,@"double spacing via toolbar");
    CGFloat doubleBaseline=lineBaseline(view.layoutManager,0);
    [view.undoManager undo];
    check(fabs(lineBaseline(view.layoutManager,0)-ascent)<.21,@"Undo double spacing restores the original baseline");
    [view.undoManager redo];
    check(fabs(lineBaseline(view.layoutManager,0)-doubleBaseline)<.21,@"Redo double spacing restores centered text");
    spacing=[bar.formatMenu itemWithTitle:@"Line & Paragraph Spacing"].submenu;
    choose([spacing itemWithTitle:@"Space Before Paragraph"].submenu,@"18 pt");
    choose([spacing itemWithTitle:@"Space After Paragraph"].submenu,@"6 pt");
    NSUInteger second=[view.layoutManager glyphIndexForCharacterAtIndex:10];
    NSRect fragment=[view.layoutManager lineFragmentRectForGlyphAtIndex:second effectiveRange:NULL];
    NSRect used=[view.layoutManager lineFragmentUsedRectForGlyphAtIndex:second effectiveRange:NULL];
    check(fabs(NSMinY(used)-NSMinY(fragment)-18)<.27 && fabs(NSMaxY(fragment)-NSMaxY(used)-6)<.27,
        @"Centering stays inside the line and preserves paragraph gaps");
    centeredLine(view.layoutManager,second,ascent,descent,@"paragraph margins");
    CGFloat bigAscent=[view.layoutManager defaultBaselineOffsetForFont:big];
    CGFloat bigDescent=[view.layoutManager defaultLineHeightForFont:big]-bigAscent;
    NSUInteger mixed=[view.layoutManager glyphIndexForCharacterAtIndex:21];
    centeredLine(view.layoutManager,mixed,MAX(ascent,bigAscent),MAX(descent,bigDescent),@"mixed font sizes on one line");

    NSString *draft=view.string.copy, *archive=[view encodedDocument:NULL];
    check([view loadBody:draft archive:archive],@"Spacing and font runs reopen from the native archive");
    centeredLine(view.layoutManager,second,ascent,descent,@"reopened archive");
    NSView *print=[view printViewWithInfo:[NSPrintInfo new]];
    NSTextStorage *printed=[print valueForKey:@"content"];
    centeredLine(printed.layoutManagers.firstObject,second,ascent,descent,@"print layout");

    NSRect glyph=[view.layoutManager boundingRectForGlyphRange:NSMakeRange(second,1) inTextContainer:view.textContainer];
    NSPoint origin=view.textContainerOrigin;
    NSPoint click=NSMakePoint(origin.x+NSMinX(glyph)+NSWidth(glyph)*.15,origin.y+NSMidY(glyph));
    check([view characterIndexForInsertionAtPoint:click]==10,@"Clicking the second line places the caret at its first character");
}
