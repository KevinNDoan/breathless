@interface BLWritingView (PerformanceChecks)
- (NSImage *)thumbnailForPage:(NSUInteger)page;
- (BOOL)pendingPagination;
@end
// In-process data transfer keeps the editor suite independent of the
// system pasteboard daemon and never reads or overwrites a user clipboard.
@interface BLImagePasteboardProbe : NSObject
@property (nonatomic,strong) NSData *png;
@end
@implementation BLImagePasteboardProbe
- (NSArray *)types { return @[NSPasteboardTypePNG]; }
- (NSData *)dataForType:(NSString *)type { return [type isEqual:NSPasteboardTypePNG] || [type isEqual:NSPasteboardTypeRTFD] ? self.png : nil; }
@end

static void checkPerformancePaths(BLWritingView *view) {
    [view fitDocumentToSize:NSMakeSize(800,450)];
    NSMutableString *book=[NSMutableString string];
    for (NSInteger i=1;i<=80;i++)
        [book appendFormat:@"Sheet %ld\nA short line on this page.%@",i,i==80 ? @"" : @"\n\f\n"];
    [view loadBody:book archive:@""];
    NSImage *early=[view thumbnailForPage:1],*late=[view thumbnailForPage:80];
    check(early && late && early.size.width>100,@"Thumbnail renderer produces the requested sheets");
    check([view thumbnailForPage:1]==early && [view thumbnailForPage:80]==late,@"Thumbnails are reused within a revision");
    view.selectedRange=NSMakeRange(view.string.length,0);
    type(view,@"!");
    check([view thumbnailForPage:1]==early,@"An edit on page 80 leaves page 1 cached");
    check([view thumbnailForPage:80]!=late,@"The edited page is redrawn");
    [view choosePaper:@"A4"];
    check([view thumbnailForPage:1]!=early,@"Changing paper geometry invalidates the thumbnail cache");
    [view loadBody:@"A different document" archive:@""];
    check([view thumbnailForPage:1]!=early,@"Switching documents resets thumbnail state");

    NSBitmapImageRep *bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:2048 pixelsHigh:1100
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    memset(bitmap.bitmapData,0x99,bitmap.bytesPerRow*bitmap.pixelsHigh);
    NSData *png=[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    BLImagePasteboardProbe *board=[BLImagePasteboardProbe new]; board.png=png;
    NSPasteboard *privateBoard=nil;
    if (NSProcessInfo.processInfo.environment[@"BL_TEST_PRIVATE_PASTEBOARD"]) {
        privateBoard=[NSPasteboard pasteboardWithUniqueName];
        [privateBoard declareTypes:@[NSPasteboardTypePNG] owner:nil];
        [privateBoard setData:png forType:NSPasteboardTypePNG];
        check([[privateBoard dataForType:NSPasteboardTypePNG] isEqual:png],@"Read the private test pasteboard");
    }
    [view loadBody:@"" archive:@""];
    check([view readSelectionFromPasteboard:privateBoard ?: (NSPasteboard *)board type:NSPasteboardTypePNG],@"Paste a large PNG from an isolated pasteboard");
    [privateBoard releaseGlobally];
    NSTextAttachment *attachment=[view.textStorage attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL];
    NSSize size=attachment.attachmentCell.cellSize;
    check([[(NSCell *)attachment.attachmentCell valueForKey:@"loading"] boolValue] &&
          size.width>0 && fabs(size.height/size.width-1100.0/2048)<.004,@"Paste immediately reserves the correct aspect ratio");
    check([attachment.fileWrapper.regularFileContents isEqual:png],@"Original bytes are available before decoding");
    NSString *saved=[view encodedDocument:NULL];
    check(saved.length>0,@"Saving before decode completes is safe");
    NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:5];
    while ([[(NSCell *)attachment.attachmentCell valueForKey:@"loading"] boolValue] && deadline.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    check(![[(NSCell *)attachment.attachmentCell valueForKey:@"loading"] boolValue] &&
          [(NSCell *)attachment.attachmentCell image].isValid && NSEqualSizes(size,attachment.attachmentCell.cellSize),
          @"Background decode finishes without changing layout");
    [view loadBody:@"" archive:saved];
    NSTextAttachment *restored=[view.textStorage attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL];
    check([restored.fileWrapper.regularFileContents isEqual:png],@"Saving the placeholder round trips the original, never a thumbnail");
    board.png=[[NSData alloc] initWithBase64EncodedString:saved options:0];
    [view loadBody:@"Replacement" archive:@""];
    check([view readSelectionFromPasteboard:(NSPasteboard *)board type:NSPasteboardTypeRTFD],@"Paste rich text with a staged image");
    NSTextAttachment *pasted=[view.textStorage attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL];
    check([pasted.fileWrapper.regularFileContents isEqual:png] && [[(id)pasted.attachmentCell valueForKey:@"loading"] boolValue],
        @"Rich paste attaches original bytes before the background decode finishes");


    NSString *body=[@"" stringByPaddingToLength:60000 withString:@"A longer manuscript paragraph for pagination.\n" startingAtIndex:0];
    [view loadBody:body archive:@""];
    CGFloat previousHeight=NSHeight(view.frame);
    view.selectedRange=NSMakeRange(10,0); type(view,@"1"); type(view,@"2");
    check(view.pendingPagination && NSHeight(view.frame)==previousHeight,@"Visible-first typing preserves the previous scroll extent");
    NSRange caret=view.selectedRange;
    deadline=[NSDate dateWithTimeIntervalSinceNow:6];
    while (view.pendingPagination && deadline.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    check(!view.pendingPagination && NSEqualRanges(caret,view.selectedRange) &&
          view.layoutManager.firstUnlaidCharacterIndex>=view.string.length,@"Idle pagination completes without moving the insertion point");
    type(view,@"3"); check(view.pendingPagination,@"A subsequent keystroke schedules fresh idle work");
    [view choosePaper:@"Pageless"]; type(view,@"4");
    check(view.pendingPagination,@"Pageless documents defer offscreen layout while typing");
    [view choosePaper:@"Letter"];
    [view editPageElement:NO page:1];
    [view.pageElementEditor insertText:@"A running header" replacementRange:NSMakeRange(0,0)];
    [view endPageElementEditing];
    [view setValue:@0.4 forKey:@"linePosition"];
    view.selectedRange=NSMakeRange(8,0); type(view,@"5");
    check(view.pendingPagination,@"Headers and typewriter scrolling retain visible-first typing");
    [view setValue:@0 forKey:@"linePosition"];
    [view setMarkedText:@"かな" selectedRange:NSMakeRange(2,0) replacementRange:view.selectedRange];
    check(view.hasMarkedText && view.pendingPagination,@"Composition keeps text marked while distant pages wait");
    [view unmarkText];
    [view loadBody:@"Short draft" archive:@""];
    check(!view.pendingPagination && NSHeight(view.frame)==824,@"Switching documents cancels pending layout work");
}
