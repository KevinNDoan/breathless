// Read only the image header on the main thread. The file wrapper contains
// the complete original from the outset, even if Save, Undo, or PDF export
// happens before the screen preview is ready.
static BOOL prepareLargePicture(NSTextAttachment *attachment, NSFileWrapper *file) {
    NSString *ext=file.preferredFilename.pathExtension.lowercaseString;
    if (![@[@"png",@"jpg",@"jpeg",@"tiff",@"tif",@"heic",@"webp",@"gif",@"bmp"] containsObject:ext] || !file.isRegularFile) return NO;
    NSData *bytes=file.regularFileContents;
    if (!bytes.length) return NO;
    CGImageSourceRef source=CGImageSourceCreateWithData((__bridge CFDataRef)bytes,
        (__bridge CFDictionaryRef)@{(__bridge NSString *)kCGImageSourceShouldCache:@NO});
    if (!source) return NO;
    NSDictionary *info=CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source,0,NULL));
    CFRelease(source);
    CGFloat w=[info[(__bridge NSString *)kCGImagePropertyPixelWidth] doubleValue];
    CGFloat h=[info[(__bridge NSString *)kCGImagePropertyPixelHeight] doubleValue];
    if (w*h<2000000 || w<=0 || h<=0 || !isfinite(w*h)) return NO;
    NSInteger orientation=[info[(__bridge NSString *)kCGImagePropertyOrientation] integerValue];
    CGFloat dpi=[info[(__bridge NSString *)kCGImagePropertyDPIWidth] doubleValue];
    CGFloat unit=dpi>=18 && dpi<=2400 ? 72.0/dpi : 1;
    NSSize natural=orientation>=5 && orientation<=8 ? NSMakeSize(h*unit,w*unit) : NSMakeSize(w*unit,h*unit);
    BLImageCell *cell=[[BLImageCell alloc] initImageCell:nil];
    cell.loading=YES;
    cell.original=bytes;
    cell.imageSize=natural;
    attachment.attachmentCell=cell;
    static NSOperationQueue *queue;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        queue=[NSOperationQueue new];
        queue.qualityOfService=NSQualityOfServiceUserInitiated;
        queue.maxConcurrentOperationCount=2;
    });
    __weak BLImageCell *target=cell;
    [queue addOperationWithBlock:^{
        @autoreleasepool {
            if (!target) return;
            CGImageSourceRef decoder=CGImageSourceCreateWithData((__bridge CFDataRef)bytes,NULL);
            CGImageRef pixels=NULL;
            if (decoder) {
                // Preserve camera orientation. For exceptionally large input
                // cap the screen backing surface, never the archived original.
                CGFloat maximum=MIN(MAX(w,h),8192);
                NSDictionary *options=@{(__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform:@YES,
                    (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
                    (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize:@(maximum),
                    (__bridge NSString *)kCGImageSourceShouldCacheImmediately:@YES};
                pixels=CGImageSourceCreateThumbnailAtIndex(decoder,0,(__bridge CFDictionaryRef)options);
                CFRelease(decoder);
            }
            [NSOperationQueue.mainQueue addOperationWithBlock:^{
                BLImageCell *live=target;
                if (live) {
                    if (pixels) live.image=[[NSImage alloc] initWithCGImage:pixels size:natural];
                    live.loading=NO;
                    [live.displayView setNeedsDisplay:YES];
                    [[NSNotificationCenter defaultCenter] postNotificationName:@"BLPictureReady" object:live];
                }
                if (pixels) CGImageRelease(pixels);
            }];
        }
    }];
    return YES;
}
