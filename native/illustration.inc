// Drawing an individual PDF page into an AppKit PDF context keeps paths and
// type as vectors. Only a single page is attached to the rendered document.
@interface BLIllustrationPage : NSView
@property (nonatomic,strong) NSPDFImageRep *page;
@end
@implementation BLIllustrationPage
- (void)drawRect:(NSRect)rect {
    (void)rect;
    [self.page drawInRect:self.bounds];
}
@end

static NSData *illustrationPage(NSPDFImageRep *pdf, NSInteger index) {
    if (index<0 || index>=pdf.pageCount) return nil;
    pdf.currentPage=index;
    NSSize size=pdf.size;
    if (!isfinite(size.width) || !isfinite(size.height) || size.width<=0 || size.height<=0 ||
        size.width>14400 || size.height>14400) return nil;
    BLIllustrationPage *view=[[BLIllustrationPage alloc] initWithFrame:NSMakeRect(0,0,size.width,size.height)];
    view.page=pdf;
    return [view dataWithPDFInsideRect:view.bounds];
}

// Crop in pixel coordinates, independently of the on-screen width and zoom.
// The untouched source stays in the private RTFD data for Reset Crop.
static NSData *changedPicture(NSImage *image, CGFloat degrees, NSString *edges) {
    if (!image.isValid || !isfinite(degrees) || image.size.width<=0 || image.size.height<=0) return nil;
    NSRect src=NSMakeRect(0,0,image.size.width,image.size.height);
    CGFloat w=0,h=0;
    for (NSImageRep *rep in image.representations) if (rep.pixelsWide>w) {
        w=rep.pixelsWide; h=rep.pixelsHigh;
    }
    if (w<=0 || h<=0) { w=round(image.size.width); h=round(image.size.height); }
    if (w<=0 || h<=0 || w*h>32000000 || w>20000 || h>20000) return nil;
    if (edges) {
        NSScanner *scanner = [NSScanner scannerWithString:edges];
        scanner.charactersToBeSkipped = [NSCharacterSet characterSetWithCharactersInString:@", %\t"];
        double cut[4];
        for (int i=0;i<4;i++)
            if (![scanner scanDouble:&cut[i]] || !isfinite(cut[i]) || cut[i]<0 || cut[i]>=100) return nil;
        if (!scanner.isAtEnd || cut[0]+cut[2]>=100 || cut[1]+cut[3]>=100) return nil;
        // Round each boundary once in the source pixel grid. AppKit's
        // unflipped image coordinates measure up from the bottom.
        CGFloat x=round(w*cut[3]/100),y=round(h*cut[2]/100);
        CGFloat width=w-x-round(w*cut[1]/100),height=h-y-round(h*cut[0]/100);
        if (width<1 || height<1) return nil;
        src=NSMakeRect(x*image.size.width/w,y*image.size.height/h,
                       width*image.size.width/w,height*image.size.height/h);
        w=width; h=height;
    }
    CGFloat radians=degrees*M_PI/180.0, c=fabs(cos(radians)), s=fabs(sin(radians));
    // Enclose all four corners without a spare pixel on exact quarter turns.
    CGFloat outW=ceil(w*c+h*s-1e-7), outH=ceil(w*s+h*c-1e-7);
    if (outW*outH>32000000 || outW>20000 || outH>20000) return nil;
    NSBitmapImageRep *bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:outW
        pixelsHigh:outH bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    if (!bitmap) return nil;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
    CGContextClearRect(NSGraphicsContext.currentContext.CGContext,CGRectMake(0,0,outW,outH));
    NSAffineTransform *turn = [NSAffineTransform transform];
    [turn translateXBy:outW/2 yBy:outH/2];
    [turn rotateByDegrees:degrees];
    [turn translateXBy:-w/2 yBy:-h/2];
    [turn concat];
    [image drawInRect:NSMakeRect(0,0,w,h) fromRect:src operation:NSCompositingOperationCopy fraction:1];
    [NSGraphicsContext restoreGraphicsState];
    return [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}
