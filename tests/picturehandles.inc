@interface BLWritingView (PictureHandleTests)
- (void)editPicture:(NSInteger)degrees crop:(NSString *)edges;
- (BOOL)insertImageData:(NSData *)data extension:(NSString *)extension;
- (NSRect)pictureGrip:(NSInteger)index frame:(NSRect)frame;
- (NSInteger)pictureHandleAt:(NSPoint)p;
- (NSPoint)pictureGuidesFor:(NSRect)image previous:(NSRect)previous;
@end
static BLHoverButton *pictureButton(BLWritingView *view,NSString *key) {
    NSView *bar=[view valueForKey:@"pictureBar"];
    for (BLHoverButton *b in bar.subviews) if ([b.identifier isEqual:key] && !b.hidden) return b;
    check(NO,[@"Missing picture control " stringByAppendingString:key]);
    return nil;
}
static NSData *selectedPixels(BLWritingView *view) {
    NSTextAttachment *picture=view.currentAttributes[NSAttachmentAttributeName];
    return picture.fileWrapper.regularFileContents;
}
static void checkPicturePixels(BLWritingView *view) {
    [view loadBody:@"" archive:@""];
    NSBitmapImageRep *test=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:160 pixelsHigh:80
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    for (NSUInteger y=0;y<80;y++) for (NSUInteger x=0;x<160;x++) {
        NSUInteger pixel[]={y<40 ? 255 : 0, x<80 ? 0 : 255, y<40 ? 0 : 255, 255};
        [test setPixel:pixel atX:x y:y];
    }
    NSData *png=[test representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    check([view insertImageData:png extension:@"png"],@"Insert a colored test chart");
    [view selectImageAtIndex:0]; [view setImageWidth:240];
    [view.entryUndoManager removeAllActions];
    NSPoint origin=view.selectedImageRect.origin;
    NSPoint smaller=NSMakePoint(origin.x+30,origin.y+15);
    [view mouseDown:mouse(view,NSEventTypeLeftMouseDown,origin)];
    [view mouseDragged:mouse(view,NSEventTypeLeftMouseDragged,smaller)];
    check(press(view,@"\e",0) && NSWidth(view.selectedImageRect)==240 && !view.undoManager.canUndo,
          @"Escape cancels a live corner resize without creating an edit");
    [view editPicture:0 crop:@"50,0,0,0"];
    NSData *cropped=selectedPixels(view);
    NSBitmapImageRep *rep=[NSBitmapImageRep imageRepWithData:cropped];
    NSUInteger channels[4]={0};
    [rep getPixel:channels atX:10 y:10];
    check(rep.pixelsWide==160 && rep.pixelsHigh==40 && channels[0]<8 && channels[2]>245,
          @"Trimming the top retains the blue bottom left at native resolution");
    [view.entryUndoManager removeAllActions];
    [pictureButton(view,@"turn") performClick:nil];
    rep=[NSBitmapImageRep imageRepWithData:selectedPixels(view)];
    [rep getPixel:channels atX:10 y:10];
    check(rep.pixelsWide==40 && rep.pixelsHigh==160 && channels[1]<8 && channels[2]>245 &&
          NSEqualSizes(view.selectedImageRect.size,NSMakeSize(60,240)),@"Clockwise rotation swaps dimensions without rescaling");
    [rep getPixel:channels atX:10 y:150];
    check(channels[1]>245 && channels[2]>245,@"Clockwise rotation keeps the right side at the bottom");
    [view.undoManager undo]; [view selectImageAtIndex:0];
    check([selectedPixels(view) isEqual:cropped],@"Undo a turn without undoing the crop");
    [view.undoManager redo]; [view selectImageAtIndex:0];
    check(NSWidth(view.selectedImageRect)==60,@"Redo a turn");
    NSString *archive=[view encodedDocument:NULL];
    check([view loadBody:view.string.copy archive:archive],@"Reopen a cropped and rotated picture");
    [view selectImageAtIndex:0];
    choose(view.imageMenu,@"Rotate Left");
    check([selectedPixels(view) isEqual:cropped],@"Reverse a turn after reopening without resampling");
    [view editPicture:35 crop:nil]; [view editPicture:-35 crop:nil];
    check([selectedPixels(view) isEqual:cropped],@"Opposite arbitrary rotations do not compound transparent margins");
    choose(view.imageMenu,@"Reset Crop & Rotation");
    check([selectedPixels(view) isEqual:png] && NSWidth(view.selectedImageRect)==240,@"Reset recovers source bytes and size");
    view.selectedRange=NSMakeRange(1,0);
    check(![view valueForKey:@"pictureBar"],@"Deselecting the picture removes floating controls");
}
static void checkMagnifiedPicture(void) {
    NSWindow *window=[[BLPageFixtureWindow alloc] initWithContentRect:NSMakeRect(0,0,760,480)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:window.contentView.bounds];
    scroll.minMagnification=.5; scroll.maxMagnification=3;
    [window.contentView addSubview:scroll];
    BLWritingView *v=[[BLWritingView alloc] initWithFrame:scroll.bounds];
    v.entryUndoManager=[NSUndoManager new];
    v.richText=YES; v.allowsUndo=YES; v.importsGraphics=YES;
    v.verticallyResizable=YES; v.horizontallyResizable=YES;
    v.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    (void)v.layoutManager;
    scroll.documentView=v;
    [window makeFirstResponder:v];
    for (NSNumber *zoom in @[@.75,@1.75]) {
        [scroll setMagnification:zoom.doubleValue centeredAtPoint:NSZeroPoint];
        [v fitDocumentToSize:scroll.contentView.bounds.size];
        [v loadBody:@"One\f" archive:@""];
        v.selectedRange=NSMakeRange(4,0);
        check([v insertImage:BLMark(160,0)],@"Add an image on sheet two");
        [v selectImageAtIndex:4];
        NSRect frame=v.selectedImageRect;
        check(NSMinY(frame)>800 && NSWidth(frame)==160,
            [NSString stringWithFormat:@"Image rectangle belongs to sheet two at %@ zoom (%@)",zoom,NSStringFromRect(frame)]);
        [v scrollRectToVisible:NSInsetRect(frame,-36,-50)];
        v.selectedRange=NSMakeRange(5,0);
        NSPoint center=NSMakePoint(NSMidX(frame),NSMidY(frame));
        [v mouseDown:mouse(v,NSEventTypeLeftMouseDown,center)];
        check(v.hasSelectedImage && v.selectedRange.location==4,@"Window click selects the correct sheet-two picture at zoom");
        BLHoverButton *crop=pictureButton(v,@"crop");
        check(!crop.superview.hidden && NSContainsRect(v.visibleRect,crop.superview.frame),@"Image controls fit inside the magnified viewport");
        NSPoint point=[crop convertPoint:NSMakePoint(NSMidX(crop.bounds),NSMidY(crop.bounds)) toView:window.contentView];
        check([window.contentView hitTest:point]==crop,@"The crop button receives clicks in a magnified document");
        NSRect grip=[v pictureGrip:4 frame:frame];
        check([v pictureHandleAt:NSMakePoint(NSMidX(grip),NSMidY(grip))]==4,@"Rotate control stays with the picture");
        NSPoint start=NSMakePoint(NSMaxX(frame),NSMaxY(frame));
        NSPoint smaller=NSMakePoint(start.x-40,start.y-40);
        [v mouseDown:mouse(v,NSEventTypeLeftMouseDown,start)];
        [v mouseDragged:mouse(v,NSEventTypeLeftMouseDragged,smaller)];
        [v mouseUp:mouse(v,NSEventTypeLeftMouseUp,smaller)];
        check(NSWidth(v.selectedImageRect)==120 && NSMinY(v.selectedImageRect)>800,
              @"Resize converts pointer movement to document units on sheet two");
        [crop performClick:nil];
        frame=v.selectedImageRect;
        start=NSMakePoint(NSMaxX(frame),NSMaxY(frame));
        NSPoint trim=NSMakePoint(start.x-30,start.y-60);
        [v mouseDown:mouse(v,NSEventTypeLeftMouseDown,start)];
        [v mouseDragged:mouse(v,NSEventTypeLeftMouseDragged,trim)];
        [v mouseUp:mouse(v,NSEventTypeLeftMouseUp,trim)];
        check(press(v,@"\r",0) && NSEqualSizes(v.selectedImageRect.size,NSMakeSize(90,60)),
              @"Confirm a two-edge crop with Return at different zoom levels");
    }
}
static void checkPictureHandles(BLWritingView *view) {
    checkMagnifiedPicture();
    checkPicturePixels(view);
    [view loadBody:@"" archive:@""];
    check([view insertImage:BLMark(240,0)],@"Add raster for direct editing");
    [view selectImageAtIndex:0];
    [view.entryUndoManager removeAllActions];
    NSRect box=view.selectedImageRect;
    check(NSEqualSizes(box.size,NSMakeSize(240,240)),@"Image frame excludes line spacing and descenders");
    check(pictureButton(view,@"inline").emphasized,@"Inline is the initial flow option");
    // The rotate handle is above line one, outside NSTextView's body clip.
    // Check rendered pixels, not just the geometry used for hit testing.
    NSRect snap=NSInsetRect([view pictureGrip:4 frame:box],-2,-2);
    NSBitmapImageRep *probe=[view bitmapImageRepForCachingDisplayInRect:snap];
    [view cacheDisplayInRect:snap toBitmapImageRep:probe];
    BOOL blue=NO;
    for (NSInteger y=0;y<probe.pixelsHigh && !blue;y++) for (NSInteger x=0;x<probe.pixelsWide;x++) {
        NSColor *color=[[probe colorAtX:x y:y] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        if (color.blueComponent-color.redComponent>.25) { blue=YES; break; }
    }
    check(blue,@"First-line rotation control is drawn outside the body margin");
    for (NSInteger i=0;i<4;i++) {
        NSRect grip=[view pictureGrip:i frame:box];
        check([view pictureHandleAt:NSMakePoint(NSMidX(grip),NSMidY(grip))]<0,@"Selecting the picture does not enable crop grips");
    }
    [pictureButton(view,@"square") performClick:nil];
    check([view.currentAttributes[@"BLImageWrap"] isEqual:@"square"] && pictureButton(view,@"square").emphasized,
          @"Switch to wrapping from the selection bar");
    [pictureButton(view,@"block") performClick:nil];
    check([view.currentAttributes[@"BLImageWrap"] isEqual:@"block"],@"Break text above and below");
    [pictureButton(view,@"inline") performClick:nil];
    check(!view.currentAttributes[@"BLImageWrap"],@"Switch back to inline");
    box=view.selectedImageRect;
    [view.entryUndoManager removeAllActions];
    [pictureButton(view,@"crop") performClick:nil];
    for (int i=0;i<=8;i++) if (i!=4) {
        NSRect grip=[view pictureGrip:i frame:box];
        check([view pictureHandleAt:NSMakePoint(NSMidX(grip),NSMidY(grip))]==i,@"Hit each explicit crop handle");
    }
    NSPoint start=NSMakePoint(NSMaxX(box)-4,NSMidY(box)), drag=NSMakePoint(start.x-NSWidth(box)*.25,start.y);
    [view mouseDown:mouse(view,NSEventTypeLeftMouseDown,start)];
    [view mouseDragged:mouse(view,NSEventTypeLeftMouseDragged,drag)];
    check(!view.currentAttributes[@"BLImageOriginal"],@"Live crop preview has no document mutations");
    [view mouseUp:mouse(view,NSEventTypeLeftMouseUp,drag)];
    check(!view.currentAttributes[@"BLImageOriginal"],@"Releasing the mouse keeps the crop adjustable until applied");
    check(press(view,@"\e",0) && !view.undoManager.canUndo,@"Cancel the crop without modifying the document");
    choose(view.imageMenu,@"Crop Image");
    [view mouseDown:mouse(view,NSEventTypeLeftMouseDown,start)];
    [view mouseDragged:mouse(view,NSEventTypeLeftMouseDragged,drag)];
    [view mouseUp:mouse(view,NSEventTypeLeftMouseUp,drag)];
    [pictureButton(view,@"apply") performClick:nil];
    NSTextAttachment *edited=view.currentAttributes[NSAttachmentAttributeName];
    check(NSWidth(view.selectedImageRect)==180 && NSHeight(view.selectedImageRect)==240,
          @"Crop preserves the visible scale instead of stretching the remaining pixels");
    check(view.currentAttributes[@"BLImageOriginal"] && fabs(edited.attachmentCell.cellSize.height/edited.attachmentCell.cellSize.width-4./3)<.012,
        @"Crop one quarter off the right edge");
    [view.undoManager undo]; [view selectImageAtIndex:0];
    check(!view.currentAttributes[@"BLImageOriginal"],@"One undo removes a direct crop");
    box=view.selectedImageRect;
    NSRect rotation=[view pictureGrip:4 frame:box];
    start=NSMakePoint(NSMidX(rotation),NSMidY(rotation));
    check([view pictureHandleAt:start]==4,@"Rotation handle remains active after undo");
    drag=NSMakePoint(NSMidX(box)+40,NSMidY(box)-40);
    [view mouseDown:mouse(view,NSEventTypeLeftMouseDown,start)];
    [view mouseDragged:mouse(view,NSEventTypeLeftMouseDragged,drag)];
    [view mouseUp:mouse(view,NSEventTypeLeftMouseUp,drag)];
    edited=view.currentAttributes[NSAttachmentAttributeName];
    NSBitmapImageRep *rep=[NSBitmapImageRep imageRepWithData:edited.fileWrapper.regularFileContents];
    check(view.currentAttributes[@"BLImageOriginal"] && rep.pixelsWide>240 && rep.pixelsWide==rep.pixelsHigh,@"Rotate 45 degrees without clipping any corner");
    choose(view.imageMenu,@"Reset Crop & Rotation");
    check(!view.currentAttributes[@"BLImageOriginal"],@"Remove the rotation");
    CGFloat origin=view.textContainerOrigin.x, width=view.textContainer.size.width;
    box=NSMakeRect(origin,30,40,60);
    NSPoint middle=[view pictureGuidesFor:NSMakeRect(origin,30,width/2-1,60) previous:box];
    check(fabs(middle.x-origin-width/2)<.01,@"Aligned near the text center");
    NSPoint edge=[view pictureGuidesFor:NSMakeRect(origin,30,width-1,60) previous:box];
    check(fabs(edge.x-origin-width)<.01,@"Aligned near right text edge");
    NSPoint unchanged=[view pictureGuidesFor:box previous:box];
    check(isnan(unchanged.x) && isnan(unchanged.y),@"Fixed edges do not activate guides");
}
