static NSData *BLEditionFixturePDF(void) {
    NSMutableData *bytes=[NSMutableData data];
    CGDataConsumerRef consumer=CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)bytes);
    CGRect rect=CGRectMake(0,0,300,420);
    NSDictionary *metadata=@{(__bridge NSString *)kCGPDFContextTitle:@"Synthetic proof"};
    CGContextRef ctx=CGPDFContextCreate(consumer,&rect,(__bridge CFDictionaryRef)metadata);
    CGDataConsumerRelease(consumer);
    for (NSInteger i=0;i<3;i++) {
        CGPDFContextBeginPage(ctx,NULL);
        CGContextSetRGBFillColor(ctx,i==1 ? 1 : 0,0,0,1);
        CGContextFillRect(ctx,CGRectMake(0,0,150,420));CGPDFContextEndPage(ctx);
    }
    CGPDFContextClose(ctx);CGContextRelease(ctx);return bytes;
}
static void testEditionTools(BLController *controller) {
    check(controller.editionsMenu.numberOfItems>=8,@"Editions menu exports and production checks");
    NSData *pdfData=BLEditionFixturePDF();
    PDFDocument *document=[[PDFDocument alloc]initWithData:pdfData];
    NSArray *audit=BLEditionAccessibility(document);
    check(audit.count==4 && [audit[2][1] isEqual:@"Synthetic proof"] && [audit[0][1] containsString:@"No tagged"] &&
        [audit[1][1] containsString:@"No language"] && [audit[3][1] containsString:@"No navigation"],@"PDF catalog, bookmark, heading and title checks");
    check([BLCheckHeadingOrder(@[@1,@2,@3,@2]) containsString:@"in sequence"] && [BLCheckHeadingOrder(@[@1,@3]) containsString:@"skips"],@"Heading skips flagged independently");
    PDFOutline *root=[PDFOutline new];document.outlineRoot=root;
    for (NSUInteger i=0;i<2;i++) {
        PDFOutline *node=[PDFOutline new];node.label=i ? @"Two" : @"One";
        node.destination=[[PDFDestination alloc]initWithPage:[document pageAtIndex:i*2] atPoint:NSZeroPoint];[root insertChild:node atIndex:i];
    }
    NSDictionary *stats=BLEditionPrintEstimate(document,@[],YES);
    check([stats[@"pages"] isEqual:@3] && [stats[@"sheets"] isEqual:@2] && [stats[@"color"] isEqual:@1] &&
        [stats[@"coverage"] doubleValue]>40 && [stats[@"coverage"] doubleValue]<52 && [stats[@"chapters"] count]==2,@"Three-page color and ink proof, duplex sheets and chapter ranges");
    check([BLEditionPrintEstimate(document,@[],NO)[@"sheets"] isEqual:@3],@"Simplex print estimate");
    check(fabs(BLEditionSpine(201,.1,.4)-10.5)<.0001 && isnan(BLEditionSpine(0,.1,0)),@"Odd page spine and invalid page count");
    NSString *body=@"A <scene> & a thought — with café and 東京.";
    NSArray *parts=@[@{@"title":@"One",@"level":@1,@"text":[[NSAttributedString alloc]initWithString:body]},
        @{@"title":@"Two",@"level":@1,@"text":[[NSAttributedString alloc]initWithString:@"The crossing."]}];
    NSFileManager *manager=NSFileManager.defaultManager;
    NSURL *directory=[NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
    check([manager createDirectoryAtURL:directory withIntermediateDirectories:NO attributes:nil error:NULL],@"Create private publication fixture");
    BLLibraryFixture *c=[BLLibraryFixture new];c.libraryDirectory=directory.path;c.libraryPreferences=[NSMutableDictionary dictionary];c.editingID=11;
    NSData *html=BLReadingEdition(@"Safe </script>",parts);
    NSString *markup=[[NSString alloc]initWithData:html encoding:NSUTF8StringEncoding];
    check([markup containsString:@"&lt;/script&gt;"] && [markup containsString:@"href=\"#s2\""] &&
          [markup containsString:@"@media print"] && [markup containsString:@"ArrowLeft"],@"Reading edition escapes markup and has relative links, keyboard controls and print CSS");
    NSDictionary *packet=[c editionFiles:parts number:@"2.4" change:@"Corrections" pdf:pdfData];
    NSURL *output=[directory URLByAppendingPathComponent:@"Edition"];
    check(packet.count==4 && [c writeEditionFiles:packet destination:output error:NULL],@"Publish complete edition from staged files");
    check(![c writeEditionFiles:packet destination:output error:NULL] && ![c editionFiles:parts number:@"../bad" change:@"" pdf:pdfData],@"Existing folder is not overwritten and invalid names rejected");
    NSString *expected=[c editionText:parts includeHeadings:YES];
    for (NSString *path in packet) {
        if (![@[@"epub",@"html"] containsObject:path.pathExtension]) continue;
        NSURL *url=[output URLByAppendingPathComponent:path];
        NSDictionary *checkCopy=[c checkEditionURL:url expected:expected];
        check([checkCopy[@"same"] boolValue],[NSString stringWithFormat:@"Fresh %@ reader reproduces expected text",path.pathExtension]);
        check([[c checkEditionURL:url expected:@"Wrong copy"][@"offset"] integerValue]==1,@"Changed copy locates first difference");
    }
    check([c saveReleaseData:html filename:@"Reader.html" metadata:@{@"number":@"2.4",@"change":@"Copy edit"} error:NULL],@"Save verified exact release");
    NSDictionary *saved=c.libraryPreferences[@"releases"][0];
    NSString *relative=[NSString stringWithFormat:@"Release copies/%@/%@",saved[@"token"],saved[@"file"]];
    check([[NSData dataWithContentsOfURL:[directory URLByAppendingPathComponent:relative]] isEqual:html] && [saved[@"change"] isEqual:@"Copy edit"] && [saved[@"number"] isEqual:@"2.4"],@"History locates exact bytes with release number and changelog");
    check([manager removeItemAtURL:directory error:NULL],@"Remove publication test fixtures");
    puts("Edition checks, independent HTML and EPUB readers, PDF structure, release copies, print coverage and spine calculations passed.");
}
