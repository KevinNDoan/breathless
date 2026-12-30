#import "appearance.h"

static void appendLength(NSMutableData *data, NSUInteger length) {
    uint32_t bigEndian = CFSwapInt32HostToBig((uint32_t)length);
    [data appendBytes:&bigEndian length:sizeof(bigEndian)];
}

int main(int argc, const char *argv[]) {
    if (argc != 2) return 1;
    @autoreleasepool {
        if (!BLWordmark().isValid || !BLInitial().isValid) {
            fprintf(stderr,"Could not load the breathless wordmark.\n");
            return 1;
        }
        // An ICNS file contains a length followed by sized PNG records.
        const struct { NSInteger size; const char *type; } records[] = {
            {16, "icp4"}, {32, "icp5"}, {64, "ic12"}, {128, "ic07"},
            {256, "ic08"}, {512, "ic09"}, {1024, "ic10"},
        };
        NSMutableData *images = [[NSMutableData alloc] init];
        for (NSUInteger i = 0; i < sizeof(records) / sizeof(records[0]); i++) {
            NSInteger size = records[i].size;
            NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc]
                initWithBitmapDataPlanes:NULL pixelsWide:size pixelsHigh:size bitsPerSample:8
                samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
                bytesPerRow:0 bitsPerPixel:0];
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
            [[NSColor clearColor] setFill];
            NSRectFillUsingOperation(NSMakeRect(0, 0, size, size), NSCompositingOperationCopy);
            CGFloat padding = size * 0.075;
            BLDrawMark(NSInsetRect(NSMakeRect(0, 0, size, size), padding, padding));
            [NSGraphicsContext restoreGraphicsState];

            NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            if (!png.length) return 1;
            [images appendBytes:records[i].type length:4];
            appendLength(images, png.length + 8);
            [images appendData:png];
        }
        NSMutableData *icon = [NSMutableData dataWithBytes:"icns" length:4];
        appendLength(icon, images.length + 8);
        [icon appendData:images];
        return [icon writeToFile:@(argv[1]) atomically:YES] ? 0 : 1;
    }
}
