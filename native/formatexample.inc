// Inert hover cards use sample text so a preview never changes the document,
// its selection, the undo stack or the user's clipboard.
@interface BLFormatExample : NSView
@property (copy) NSString *key, *caption;
@end
@implementation BLFormatExample
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (void)drawSample:(BOOL)after inRect:(NSRect)box {
    NSString *k=self.key;
    BOOL style=[k isEqual:@"style"], paint=[k isEqual:@"paint"], plain=[k isEqual:@"clear"];
    BOOL title=(after && (style || paint)) || (!after && plain);
    BOOL link=after && [k isEqual:@"link"];
    BOOL tinted=(after && ([k isEqual:@"color"] || paint)) || (!after && plain) || link;
    NSString *sample=@"Harbor";
    NSFont *face=title ? [NSFont fontWithName:@"Georgia" size:17] : [NSFont systemFontOfSize:13];
    if (after && [k isEqual:@"font"]) face=[NSFont fontWithName:@"Georgia-Italic" size:14];
    if ([k isEqual:@"plus"] || [k isEqual:@"minus"])
        face=[NSFont systemFontOfSize:after ? ([k isEqual:@"plus"] ? 17 : 10) : 13];
    if ([k isEqual:@"checklist"] || [k isEqual:@"bullets"] || [k isEqual:@"numbers"]) {
        NSString *mark=[k isEqual:@"checklist"] ? @"☐" : [k isEqual:@"bullets"] ? @"•" : @"1.";
        if (after) sample=[NSString stringWithFormat:@"%@  %@",mark,sample];
    }
    if ([k isEqual:@"table"]) {
        if (!after) sample=@"A  B  C";
        else {
            [muted() setStroke];
            for (int i=0;i<3;i++) for (int j=0;j<2;j++) {
                NSRect cell=NSMakeRect(round(NSMidX(box))-36+i*24,NSMidY(box)-13+j*13,24,13);
                [NSBezierPath strokeRect:cell];
            }
            return;
        }
    }
    if ([@[@"align",@"indent",@"outdent",@"spacing"] containsObject:k]) {
        BOOL inset=after ? [k isEqual:@"indent"] : [k isEqual:@"outdent"];
        CGFloat gap=after && [k isEqual:@"spacing"] ? 10 : 6;
        for (int i=0;i<3;i++) {
            CGFloat width=NSWidth(box)-(i==2 ? 43 : 28);
            CGFloat offset=after && [k isEqual:@"align"] ? (NSWidth(box)-width)/2 : inset ? 23 : 5;
            [(after ? BLAccent() : muted()) setFill];
            [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(NSMinX(box)+offset,NSMidY(box)-1+(i-1)*gap,width,2.5)
                                            xRadius:1 yRadius:1] fill];
        }
        return;
    }
    NSMutableDictionary *attrs=[@{NSFontAttributeName:face ?: [NSFont systemFontOfSize:13],
                                  NSForegroundColorAttributeName:tinted ? BLAccent() : ink()} mutableCopy];
    if (after && [k isEqual:@"highlight"]) attrs[NSBackgroundColorAttributeName]=BLRGB(0xFFE68C);
    if (link) attrs[NSUnderlineStyleAttributeName]=@(NSUnderlineStyleSingle);
    NSSize size=[sample sizeWithAttributes:attrs];
    [sample drawAtPoint:NSMakePoint(round(NSMidX(box)-size.width/2),round(NSMidY(box)-size.height/2)) withAttributes:attrs];
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    NSBezierPath *panel=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,.5,.5) xRadius:11 yRadius:11];
    [pageColor() setFill]; [panel fill]; [lineColor() setStroke]; [panel stroke];
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.lineBreakMode=NSLineBreakByTruncatingTail;
    [self.caption drawInRect:NSMakeRect(12,9,230,20) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12*BLInterfaceScale()],
        NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:style}];
    for (int i=0;i<2;i++) {
        NSRect box=NSMakeRect(9+132*i,32,104,38);
        [sidebarColor() setFill];
        [[NSBezierPath bezierPathWithRoundedRect:box xRadius:6 yRadius:6] fill];
        [self drawSample:i inRect:box];
    }
    [@"→" drawAtPoint:NSMakePoint(120,41) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:15],NSForegroundColorAttributeName:muted()}];
}
@end
