#import "material.h"
#import "editor.h"
#import <AVFoundation/AVFoundation.h>
#import <PDFKit/PDFKit.h>

static void check(BOOL condition, NSString *message) {
    if (!condition) {
        NSLog(@"Material test failed. %@",message);
        exit(1);
    }
}

static BLPart *material(NSURL *directory, NSString *name, NSData *data) {
    NSURL *url = [directory URLByAppendingPathComponent:name];
    NSError *error;
    check([data writeToURL:url options:0 error:&error],error.localizedDescription);
    BLPart *part = BLReadMaterial(url,&error);
    check(part != nil,error.localizedDescription ?: name);
    check([NSFileManager.defaultManager removeItemAtURL:url error:&error],error.localizedDescription);
    return part;
}

static NSData *utf8(NSString *s) { return [s dataUsingEncoding:NSUTF8StringEncoding]; }

static NSData *silence(void) {
    // One second of silent 8-bit PCM at 8 kHz.
    const unsigned char header[] = {
        'R','I','F','F',0x64,0x1F,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
        1,0,1,0,0x40,0x1F,0,0,0x40,0x1F,0,0,1,0,8,0,'d','a','t','a',0x40,0x1F,0,0
    };
    NSMutableData *wave = [NSMutableData dataWithBytes:header length:sizeof(header)];
    [wave increaseLengthBy:8000];
    memset((char *)wave.mutableBytes+sizeof(header),128,8000);
    return wave;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        check(argc==2,@"Temporary directory");
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSURL *folder = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]] isDirectory:YES];
        check(BLMaterialTypes().count>12,@"Supported file types");
        // Use a large uncompressed TIFF to exercise the asynchronous path.
        NSBitmapImageRep *bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:820 pixelsHigh:440
            bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        memset(bitmap.bitmapData,0xC7,bitmap.bytesPerRow*bitmap.pixelsHigh);
        BLPart *large=material(folder,@"Landscape.tiff",[bitmap TIFFRepresentationUsingCompression:NSTIFFCompressionNone factor:0]);
        NSCache *cache=[NSCache new]; NSView *original=BLPreviewWithCache(large,cache);
        NSDate *timeout=[NSDate dateWithTimeIntervalSinceNow:5];
        NSImageView *largeView=[original valueForKey:@"picture"];
        while ((!largeView.image || ![cache objectForKey:large.uid] || largeView.image.size.width<800) && timeout.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.03]];
        check(largeView.image.size.width>=800 && [cache objectForKey:large.uid],@"Full resolution image and thumbnail cache");
        NSView *again=BLPreviewWithCache(large,cache);
        NSImageView *cached=[again valueForKey:@"picture"];
        check(cached.image==[cache objectForKey:large.uid],@"Warm thumbnail is available before full resolution decoding");
        while (cached.image.size.width<800 && timeout.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.03]];
        check(cached.image.size.width>=800,@"Full image replaces the cached preview");
        BLPart *plain = material(folder,@"Notes.txt",utf8(@"Line 1\r\nLine 2"));
        check([plain.body isEqual:@"Line 1\nLine 2"] && [plain.title isEqual:@"Notes"],@"Plain notes");
        BLWritingView *view = [[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,540,320)];
        BLPart *md = material(folder,@"Research.md",utf8(@"# Humpbacks\n\n*North* of the **sound**.\n- autumn"));
        check([view loadBody:md.body archive:md.data[@"rtfd"]] && [view.string isEqual:@"Humpbacks\n\nNorth of the sound.\n• autumn"],
            @"Markdown paragraphs and list");
        NSFont *face = [view.textStorage attribute:NSFontAttributeName atIndex:[view.string rangeOfString:@"North"].location effectiveRange:NULL];
        check(face.fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic,@"Markdown italics");
        NSParagraphStyle *style = [view.textStorage attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
        check(style.headerLevel == 1,@"Heading level retained in document");
        BLPart *script = material(folder,@"Script.fdx",utf8(@"<FinalDraft><Content><Paragraph Type='Character'><Text>MIRA</Text></Paragraph>"
            "<Paragraph Type='Dialogue'><Text Style='Italic'>Goodbye.</Text></Paragraph></Content></FinalDraft>"));
        check([script.body isEqual:@"MIRA\nGoodbye.\n"] && [view loadBody:script.body archive:script.data[@"rtfd"]],@"FDX screenplay");
        style = [view.textStorage attribute:NSParagraphStyleAttributeName atIndex:5 effectiveRange:NULL];
        check(style.headIndent==72 && style.tailIndent==-72,@"Dialogue margins");
        BLPart *web = material(folder,@"Page.html",utf8(@"<html><body><p>Local &amp; safe</p><script>Ignore me</script></body></html>"));
        check([web.body isEqual:@"Local & safe"] && [web.data[@"captured"] length] && [web.data[@"webCapture"] length],@"Web text without script contents");
        BLPart *canonical=material(folder,@"Saved.html",utf8(@"<html><head><link rel='canonical' href='https://example.test/river'/></head><body>Harbor</body></html>"));
        check([canonical.data[@"sourceAddress"] isEqual:@"https://example.test/river"],@"Remember source address without opening it");
        NSAttributedString *sample = [[NSAttributedString alloc] initWithString:@"Rich notes"
            attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:18]}];
        NSDictionary *formats = @{@"docx":NSOfficeOpenXMLTextDocumentType,@"rtf":NSRTFTextDocumentType,@"odt":NSOpenDocumentTextDocumentType};
        for (NSString *ext in formats) {
            NSError *error;
            NSData *raw = [sample dataFromRange:NSMakeRange(0,sample.length)
                documentAttributes:@{NSDocumentTypeDocumentAttribute:formats[ext]} error:&error];
            check(raw.length>0,error.localizedDescription ?: ext);
            BLPart *section = material(folder,[@"Section." stringByAppendingString:ext],raw);
            check([section.body containsString:@"Rich notes"] && [view loadBody:section.body archive:section.data[@"rtfd"]],ext);
        }
        NSImage *image = [NSImage imageWithSize:NSMakeSize(100,80) flipped:NO drawingHandler:^BOOL(NSRect r) {
            [NSColor.greenColor setFill]; NSRectFill(r); return YES;
        }];
        BLPart *photo = material(folder,@"River.tiff",image.TIFFRepresentation);
        NSData *pdf = [view dataWithPDFInsideRect:view.bounds];
        BLPart *paper = material(folder,@"Research.pdf",pdf);
        PDFDocument *collection=[[PDFDocument alloc] initWithData:pdf];
        PDFPage *page=[collection pageAtIndex:0]; [collection insertPage:page.copy atIndex:1]; [collection insertPage:page.copy atIndex:2];
        BLPart *scan=material(folder,@"Scan.pdf",collection.dataRepresentation);
        NSString *originalScan=scan.data[@"asset"];
        BLPart *edit=BLScanCopy(scan,@"3+90,1-90");
        PDFDocument *result=[[PDFDocument alloc] initWithData:[[NSData alloc] initWithBase64EncodedString:edit.data[@"asset"] options:0]];
        check(result.pageCount==2 && [result pageAtIndex:0].rotation==90 && [result pageAtIndex:1].rotation==270 &&
            [originalScan isEqual:scan.data[@"asset"]] && !BLScanCopy(scan,@"1,4") && !BLScanCopy(scan,@"1+5"),@"Scanned working copy can rotate, reorder and remove pages");
        BLPart *audio = material(folder,@"Recording.wav",silence());
        BLBinder *binder = [BLBinder starter];
        for (BLPart *part in @[paper,photo,audio,script,web]) [[binder group:@"research"] append:part];
        BLBinder *restored = [BLBinder decode:binder.encoded];
        check(restored != nil,@"Binder reload");
        for (BLPart *part in @[paper,photo,audio]) {
            NSView *preview = BLPreviewMaterial([restored section:part.uid]);
            check(preview!=nil,@"Embedded material preview");
            for (NSNumber *w in @[@224,@330,@780]) {
                [preview setFrameSize:NSMakeSize(w.doubleValue,330)];
                [preview layoutSubtreeIfNeeded];
                for (NSView *child in preview.subviews)
                    check(child.hidden || NSContainsRect(preview.bounds,child.frame),@"Preview controls fit the frame");
            }
            if (part==photo) {
                NSImageView *picture = [preview valueForKey:@"picture"];
                check(picture.image.isValid && NSMidX(picture.frame)==390,@"Image centered in zoomable canvas");
            } else if (part==paper) {
                PDFView *reader = [preview valueForKey:@"pdf"];
                check(reader.document.pageCount>0,@"PDF data after original is gone");
            } else if ([NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_MEDIA"] boolValue]) {
                AVPlayer *player = [preview valueForKey:@"player"];
                NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:10];
                while (player.currentItem.status==AVPlayerItemStatusUnknown && limit.timeIntervalSinceNow>0)
                    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
                check(player.currentItem.status==AVPlayerItemStatusReadyToPlay,player.currentItem.error.description ?: @"Audio ready");
                check(fabs(CMTimeGetSeconds(player.currentItem.duration)-1)<0.01,@"Correct duration");
                __block BOOL ready=NO;
                BLAudioPeaks(preview,^(NSArray *values,double duration) { ready=values.count==512 && fabs(duration-1)<.01; });
                while (!ready && limit.timeIntervalSinceNow>0)
                    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
                check(ready,@"Generate 512 audio peaks from the local recording");
                check(BLMaterialLoop(preview,.15,.72,YES) && [preview valueForKey:@"loopToken"] &&
                    BLMaterialLoop(preview,0,0,NO) && ![preview valueForKey:@"loopToken"] && !BLMaterialLoop(preview,1,2,YES),@"Trim and release bounded playback loops");
            }
        }
        NSLog(@"Manuscript import, rich text, screenplay, saved web text, image, PDF and audio previews passed.");
    }
    return 0;
}
