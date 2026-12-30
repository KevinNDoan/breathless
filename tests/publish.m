// Exercise the same formatter used by the sheet without showing a save panel
// or touching an existing project.
#import "../native/publish.m"

static void check(BOOL pass, NSString *message) {
    if (!pass) { fprintf(stderr,"Manuscript compilation failed. %s\n",message.UTF8String); exit(1); }
}

@interface CaptureWindow : NSWindow
@property (strong) BLPublishSheet *captured;
@end
@implementation CaptureWindow
- (void)beginSheet:(NSWindow *)sheet completionHandler:(void (^)(NSModalResponse))handler {
    (void)handler;
    self.captured = (BLPublishSheet *)sheet;
}
@end

static BLSections *sample(void) {
    NSAttributedString *body = [[NSAttributedString alloc] initWithString:
        @"INT. LIBRARY - NIGHT\n\nLENA\n(whispering)\nHello, world.\n\nThe book costs $20 & is 50% off. A_B {#1} ~ ^ \\ End."
        attributes:@{NSFontAttributeName:[NSFont fontWithName:@"Palatino" size:15]}];
    return @[@{@"title":@"Chapter One",@"level":@1,@"folder":@YES,@"text":[NSAttributedString new]},
             @{@"title":@"First <scene>",@"level":@2,@"folder":@NO,@"text":body,
               @"notes":@"NEVER_PUBLIC",@"footnotes":@"Source & detail."},
             @{@"title":@"Final scene",@"level":@2,@"folder":@NO,
               @"text":[[NSAttributedString alloc] initWithString:@"At dawn, the ferry departs."]}];
}

static NSString *readText(NSData *data) {
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
}

static void checkMenu(NSString *output) {
    CaptureWindow *window = [[CaptureWindow alloc] initWithContentRect:NSMakeRect(0,0,360,340)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    __block NSInteger calls = 0;
    __block BLSections *sections = nil;
    NSMenu *menu = BLPublishMenu(window,@"The City & the Sea", ^BLSections *{ calls++; return sections; });
    sections = sample();
    check(calls == 0, @"do not freeze the manuscript at menu creation");
    for (NSMenuItem *item in menu.itemArray) {
        if (item.separatorItem) continue;
        [menu performActionForItemAtIndex:[menu indexOfItem:item]];
        BLPublishSheet *sheet = window.captured;
        check(sheet && sheet.notes.state == NSControlStateValueOff && sheet.headings.state == NSControlStateValueOn,
              @"publish options start with private notes excluded");
        [sheet.notes performClick:nil];
        check(sheet.notes.state == NSControlStateValueOn, @"private notes require a positive action");
        [sheet.notes performClick:nil];
        [sheet.contentView layoutSubtreeIfNeeded];
        for (NSView *v in sheet.contentView.subviews) check(NSContainsRect(sheet.contentView.bounds,v.frame),@"compact panel");
        if ([item.identifier isEqual:@"docx"]) {
            sheet.contentView.wantsLayer = YES;
            sheet.contentView.layer.backgroundColor = sheet.backgroundColor.CGColor;
            NSView *view = sheet.contentView;
            NSBitmapImageRep *bitmap = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
            [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
            [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                writeToFile:[output stringByAppendingPathComponent:@"options.png"] atomically:YES];
        }
    }
    check(calls == 10, @"each format reads the current binder");
}

int main(int argc, char **argv) {
    @autoreleasepool {
        check(argc == 2, @"test output directory");
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSString *output = [NSString stringWithUTF8String:argv[1]];
        checkMenu(output);
        BLPublication *book = [BLPublication new];
        book.title = @"The City & the Sea";
        book.headings = YES;
        book.sections = sample();
        NSDictionary *types = @{@"rtf":NSRTFTextDocumentType,@"docx":NSOfficeOpenXMLTextDocumentType,
                                @"odt":NSOpenDocumentTextDocumentType};
        for (NSString *ext in @[@"docx",@"rtf",@"odt",@"pdf",@"print",@"md",@"tex",@"txt",@"fdx",@"epub"]) {
            book.format = ext;
            NSError *error = nil;
            NSData *data = [book dataWithError:&error];
            check(data.length && !error,error.localizedDescription ?: ext);
            check([data writeToFile:[output stringByAppendingPathComponent:[@"book." stringByAppendingString:ext]]
                         options:NSDataWritingAtomic error:&error], error.localizedDescription ?: ext);
            NSString *s;
            if (types[ext]) {
                NSAttributedString *read = [[NSAttributedString alloc] initWithData:data
                    options:@{NSDocumentTypeDocumentOption:types[ext]} documentAttributes:NULL error:&error];
                check(read && !error,error.localizedDescription ?: ext);
                s = read.string;
            } else if ([@[@"pdf",@"print"] containsObject:ext]) {
                PDFDocument *pdf = [[PDFDocument alloc] initWithData:data];
                check(pdf.pageCount == 1 && NSEqualSizes([[pdf pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox].size,
                    NSMakeSize(612,792)),@"single Letter sheet");
                PDFOutline *first = [pdf.outlineRoot childAtIndex:0];
                check([first.label isEqual:@"Chapter One"] && first.numberOfChildren == 2 &&
                      [[first childAtIndex:0].label isEqual:@"First <scene>"] && first.destination.page == [pdf pageAtIndex:0],
                      @"binder hierarchy becomes navigable PDF bookmarks");
                s = pdf.string;
            } else if ([ext isEqual:@"epub"]) continue;
            else s = readText(data);
            check(s && [s containsString:@"Chapter One"] && [s containsString:@"Source"] &&
                  ![s containsString:@"NEVER"] && [s rangeOfString:@"LENA"].location < [s rangeOfString:@"ferry"].location, ext);
        }
        book.format=@"epub"; book.author=@"A & B"; book.publisher=@"Book <House>";
        book.identifier=@"urn:isbn:1234"; book.language=@"fr-CA";
        book.cover=[[NSData alloc] initWithBase64EncodedString:@"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=" options:0];
        check([[book dataWithError:NULL] writeToFile:[output stringByAppendingPathComponent:@"credits.epub"] atomically:YES],
            @"EPUB cover and credits");
        NSData *proofData=[book dataWithError:NULL];
        NSDictionary *members=proofMembers(proofData);
        book.finishedData=proofData;
        CaptureWindow *previewWindow=[[CaptureWindow alloc] initWithContentRect:NSMakeRect(0,0,920,700) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLEpubReader *reader=[[BLEpubReader alloc] initFor:book window:previewWindow];
        check(reader.viewer.string.length && [reader.viewer.string containsString:@"ferry"],@"Native EPUB proof includes chapter text");
        NSButton *phone=[NSButton new]; phone.tag=0; [reader pressed:phone];
        NSButton *larger=[NSButton new]; larger.tag=4; [reader pressed:larger];
        check(reader.pointSize==18 && reader.widthIndex==0 && NSWidth(reader.viewer.frame)==320,@"Phone simulation and reader type controls update the native proof");
        for (NSNumber *w in @[@320,@480,@768]) {
            NSMutableOrderedSet *warnings=[NSMutableOrderedSet orderedSet];
            NSAttributedString *proof=ebookProof(members,w.doubleValue,18,warnings);
            check([proof.string containsString:@"Chapter One"] && [proof.string containsString:@"ferry"] && ![proof.string containsString:@"NEVER"] &&
                  [proof attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL],@"Open actual EPUB chapter and cover bytes at a reader width");
        }
        NSMutableData *corrupt=proofData.mutableCopy;
        ((unsigned char *)corrupt.mutableBytes)[42]^=3;
        check(!proofMembers(corrupt),@"Reject damaged EPUB entries by CRC");
        NSData *beta=BLSubmissionData(book.sections,book.title,@"pdf",@[book.title,@"Reader copy",@"An Author"]);
        PDFDocument *betaDoc=[[PDFDocument alloc] initWithData:beta];
        check(betaDoc.pageCount==2 && [[betaDoc pageAtIndex:0].string containsString:@"Reader copy"] &&
              [betaDoc.outlineRoot childAtIndex:0].destination.page==[betaDoc pageAtIndex:1] && ![betaDoc.string containsString:@"NEVER"],@"Reading edition adds a separate title page and moves outline destinations");
        check(book.navigation.count==3 && [book.navigation[1][@"level"] integerValue]==2,@"Nested EPUB navigation");
        book.cover=nil;
        book.format=@"pdf"; book.a4=YES; book.pattern=@"{title}-{format}";
        check([outputName(book) isEqual:@"The City & the Sea-pdf"],@"Export filename pattern");
        NSData *a4=[book dataWithError:NULL];
        PDFDocument *page=[[PDFDocument alloc] initWithData:pdfPageRange(a4,@"1-1")];
        check(page.pageCount==1 && NSEqualSizes([[page pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox].size,NSMakeSize(595,842)) &&
            !pdfPageRange(a4,@"2-3") && !pdfPageRange(a4,@"-1"),@"A4 proof and bounded page selection");
        check([bookletOrder(5) isEqual:(@[@[@0,@1],@[@2,@0],@[@0,@3],@[@4,@5]])],@"Booklet imposes front and back pairs with blank padding");
        check([bookletOrder(8) isEqual:(@[@[@8,@1],@[@2,@7],@[@6,@3],@[@4,@5]])],@"Eight-page printer order");
        PDFDocument *imposed=[[PDFDocument alloc] initWithData:imposeBooklet(a4)];
        check(imposed.pageCount==2 && [imposed.string containsString:@"LIBRARY"] &&
            NSEqualSizes([[imposed pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox].size,NSMakeSize(1190,842)),@"Vector booklet uses landscape spreads");
        NSMutableAttributedString *sensitive=[[NSMutableAttributedString alloc] initWithString:@"Private"];
        [sensitive addAttributes:@{NSForegroundColorAttributeName:NSColor.clearColor,@"BLAuthor":@"Sample",NSLinkAttributeName:@"file:///private/file"}
            range:NSMakeRange(0,7)];
        NSArray *findings=exportFindings(@[@{@"uid":@"scene",@"text":sensitive,@"notes":@"Confidential"}],@"txt",
            @"{\"threads\":[{\"scope\":\"scene\",\"start\":0,\"length\":3}]}",nil,nil);
        check(findings.count==5 && [findings[0][@"scope"] isEqual:@"scene"] && [findings[0][@"range"] rangeValue].length==7,
            @"Privacy review locates concealed text, local paths, author metadata, notes and annotations");
        NSString *tex=[utf8(@"\\author{Someone}\n% Private note\n") base64EncodedStringWithOptions:0];
        NSArray *texItems=exportFindings(nil,@"pdf",nil,[NSString stringWithFormat:@"{\"files\":{\"main.tex\":\"%@\"}}",tex],nil);
        check(texItems.count==2 && [texItems[1][@"scope"] isEqual:@"main.tex"] && [texItems[1][@"range"] rangeValue].location>0,
            @"TeX preflight locates author and source comments");
        book.a4=NO;
        book.headings = NO;
        book.notes = YES;
        book.format = @"txt";
        NSString *plainExport = readText([book dataWithError:NULL]);
        check(![plainExport containsString:@"Chapter One"] && [plainExport containsString:@"NEVER_PUBLIC"],@"optional notes and titles");
        book.format = @"pdf";
        book.submission = YES;
        NSAttributedString *draft = book.sections[1][@"text"];
        NSFont *before = [draft attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
        NSAttributedString *formatted = [book document];
        NSFont *after = [formatted attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
        NSParagraphStyle *style = [formatted attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
        check(before.pointSize == 15 && after.pointSize == 12 && style.lineHeightMultiple == 2,
              @"submission formatting preserves the original");
        NSMutableString *body = [NSMutableString string];
        for (int i=0; i<210; i++) [body appendFormat:@"Line %03d. The tide reached the first step.\n",i];
        book.sections = @[@{@"text":[[NSAttributedString alloc] initWithString:body]}];
        PDFDocument *pdf = [[PDFDocument alloc] initWithData:[book dataWithError:NULL]];
        check(pdf.pageCount > 5 && [pdf.string containsString:@"Line 209."],@"long PDF paginates to the last line");
        for (int i=0; i<210; i++) {
            NSString *match = [NSString stringWithFormat:@"Line %03d.",i];
            check([pdf.string componentsSeparatedByString:match].count == 2,@"each paragraph was printed once");
        }
        NSImage *image = [NSImage imageWithSize:NSMakeSize(32,32) flipped:NO drawingHandler:^BOOL(NSRect r) {
            [NSColor.orangeColor setFill]; NSRectFill(r); return YES;
        }];
        image.size = NSMakeSize(200,2000);
        NSTextAttachment *attachment = [NSTextAttachment new];
        attachment.attachmentCell = [[NSTextAttachmentCell alloc] initImageCell:image];
        NSAttributedString *illustration = [NSAttributedString attributedStringWithAttachment:attachment];
        book.sections = @[@{@"text":illustration}];
        PDFDocument *illustrated = [[PDFDocument alloc] initWithData:[book dataWithError:NULL]];
        check(illustrated.pageCount == 1 && image.size.height == 2000,@"tall image fits the output without resizing the original");
        book.format = @"epub";
        check([[book dataWithError:NULL] writeToFile:[output stringByAppendingPathComponent:@"illustrated.epub"] atomically:YES],
              @"EPUB with inline image");
        puts("Manuscript menu, all output formats, headings, private notes and PDF pagination passed.");
    }
    return 0;
}
