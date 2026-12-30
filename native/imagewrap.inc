// Keep floating bounds in container coordinates. A screen layout and a print
// layout can share an attachment while having different paper dimensions.
@interface BLWrappedPicture : NSObject
@property NSRect frame;
@property CGFloat margin;
@property (nonatomic,weak) NSTextAttachment *attachment;
@end
@implementation BLWrappedPicture
@end

static BOOL startsPicture(NSAttributedString *text,NSUInteger index) {
    if (index>=text.length || [text.string characterAtIndex:index]!=NSAttachmentCharacter ||
        (index && ![NSCharacterSet.newlineCharacterSet characterIsMember:[text.string characterAtIndex:index-1]])) return NO;
    NSDictionary *attributes=[text attributesAtIndex:index effectiveRange:NULL];
    NSParagraphStyle *style=attributes[NSParagraphStyleAttributeName];
    NSString *mode=attributes[@"BLImageWrap"];
    return !style.textBlocks.count && ([mode isEqual:@"square"] || [mode isEqual:@"block"]) &&
        [[attributes[NSAttachmentAttributeName] attachmentCell] isKindOfClass:NSClassFromString(@"BLImageCell")];
}

@implementation BLPageContainer (ImageFlow)
- (BLWrappedPicture *)pictureAtIndex:(NSUInteger)index {
    BLWrappedPicture *picture=self.floatFrames[@(index)];
    if (!picture) return nil;
    NSTextStorage *text=self.layoutManager.textStorage;
    if (!startsPicture(text,index) || !picture.attachment ||
        [text attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL]!=picture.attachment) {
        [self.floatFrames removeObjectForKey:@(index)];
        return nil;
    }
    return picture;
}
- (NSRect)flowLine:(NSRect)line atIndex:(NSUInteger)index {
    NSTextStorage *text=self.layoutManager.textStorage;
    BOOL newImage=startsPicture(text,index);
    if (!newImage && !self.floatFrames.count) return line;
    CGFloat bottom=0,edge=0;
    for (NSNumber *anchor in self.floatFrames.allKeys) {
        if (anchor.unsignedIntegerValue>=index) continue;
        BLWrappedPicture *other=[self pictureAtIndex:anchor.unsignedIntegerValue];
        if (!other) continue;
        CGFloat end=NSMaxY(other.frame)+other.margin;
        if (end>NSMinY(line) && NSMinY(other.frame)-other.margin<NSMaxY(line)) {
            bottom=MAX(bottom,end);
            edge=MAX(edge,NSMaxX(other.frame)+other.margin);
        }
    }
    if (newImage) {
        NSDictionary *attributes=[text attributesAtIndex:index effectiveRange:NULL];
        NSTextAttachment *attachment=attributes[NSAttachmentAttributeName];
        CGFloat gap=MAX(0,MIN(36,[attributes[@"BLImageGap"] doubleValue]));
        gap=MIN(gap,MAX(0,(self.size.width-24)/2));
        if (self.sheetHeight) gap=MIN(gap,MAX(0,(self.printableHeight-32)/2));
        NSSize size=attachment.attachmentCell.cellSize;
        CGFloat scale=MIN(1,(self.size.width-2*gap)/MAX(1,size.width));
        if (self.sheetHeight) scale=MIN(scale,(self.printableHeight-2*gap-24)/MAX(1,size.height));
        size.width=MAX(1,floor(size.width*scale)); size.height=MAX(1,round(size.height*scale));
        CGFloat top=MAX(bottom,NSMinY(line)),stride=self.sheetHeight+pageGap;
        if (self.sheetHeight && fmod(top,stride)+size.height+2*gap+NSHeight(line)>self.printableHeight && fmod(top,stride)>.01)
            top+=stride-fmod(top,stride);
        BOOL square=[attributes[@"BLImageWrap"] isEqual:@"square"] && self.size.width-size.width-2*gap>=64;
        BLWrappedPicture *picture=[BLWrappedPicture new];
        picture.attachment=attachment; picture.margin=gap;
        picture.frame=NSMakeRect(square ? gap : floor((self.size.width-size.width)/2),top+gap,size.width,size.height);
        if (!self.floatFrames) self.floatFrames=[NSMutableDictionary dictionary];
        self.floatFrames[@(index)]=picture;
        bottom=NSMaxY(picture.frame)+gap;
        edge=square ? NSMaxX(picture.frame)+gap : self.size.width;
        line.origin.y=top;
    }
    if (edge>NSMinX(line)) {
        if (NSMaxX(line)-edge<64) line.origin.y=bottom;
        else { line.size.width=NSMaxX(line)-edge; line.origin.x=edge; }
    }
    return line;
}
- (void)drawPicturesInView:(NSView *)view rect:(NSRect)rect origin:(NSPoint)origin {
    for (NSNumber *anchor in self.floatFrames.allKeys) {
        BLWrappedPicture *picture=[self pictureAtIndex:anchor.unsignedIntegerValue];
        if (!picture) continue;
        NSRect frame=NSOffsetRect(picture.frame,origin.x,origin.y);
        if (NSIntersectsRect(rect,frame)) [picture.attachment.attachmentCell drawWithFrame:frame inView:view];
    }
}
- (CGFloat)pictureBottom {
    CGFloat height=0;
    for (NSNumber *anchor in self.floatFrames.allKeys) {
        BLWrappedPicture *picture=[self pictureAtIndex:anchor.unsignedIntegerValue];
        if (picture) height=MAX(height,NSMaxY(picture.frame)+picture.margin);
    }
    return height;
}
@end
