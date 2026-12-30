static void checkScholar(BLController *controller) {
    [controller showEditor:82 date:@"2026-01-01" title:@"Academic" body:@"Harbor side, harbour." archive:@"" tags:@"" favorite:NO trashed:NO kind:BLDocument];
    [controller setWritingScreen:YES];
    NSMenu *menu=controller.scholarMenu;
    check([menu itemWithTitle:@"Generate Index…"].action==@selector(scholarAction:) && [menu itemWithTitle:@"Insert Citation…"].enabled,@"Sources and index menu connects to the document editor");
    NSString *ris=@"TY  - BOOK\nTI  - Tide atlas\nAU  - Smith, Ines\nAU  - Li, Ada\nPY  - 2024\nPB  - Sea\nDO  - 10.example/local\nSP  - 2\nEP  - 5\nER  -\n";
    NSArray *input=readRIS(ris);
    NSDictionary *one=input.firstObject;
    check(input.count==1 && [one[@"author"] isEqual:@"Smith, Ines; Li, Ada"] && [one[@"page"] isEqual:@"2–5"],@"Read author order and page span from RIS");
    NSString *xml=@"<xml><records><record><titles><title><style>Tide atlas</style></title></titles><dates><year>2024</year></dates><contributors><authors><author>Ines Smith</author></authors></contributors><electronic-resource-num>https://doi.org/10.example/local</electronic-resource-num></record></records></xml>";
    NSDictionary *two=readEndNote(xml).firstObject;
    check([two[@"title"] isEqual:@"Tide atlas"] && [scholarKey(one) isEqual:scholarKey(two)],@"EndNote styled title and normalized DOI align for merge");
    check(sourceProblems(@[one,two]).count==3,@"Detect missing details, duplicate DOI and mixed author order");
    NSString *style=@"<style xmlns='http://purl.org/net/xbiblio/csl'><macro name='book'><text variable='title' text-case='uppercase'/></macro><bibliography><layout suffix='.'><group delimiter=' — '><text macro='book'/><names variable='author'><name delimiter=' &amp; '/></names><date variable='issued' prefix='(' suffix=')'/></group></layout></bibliography></style>";
    check([sourceBibliography(input,style) isEqual:@"TIDE ATLAS — Smith, Ines & Li, Ada — (2024)."],@"Apply local CSL variables, macros, names and punctuation");
    NSString *advanced=@"<style><bibliography><sort><key variable='issued' sort='descending'/></sort><layout><group delimiter=' / '><names variable='author'><name name-as-sort-order='all' initialize-with='. ' and='text'/></names><date variable='issued'><date-part name='year'/></date></group></layout></bibliography></style>";
    NSString *styled=sourceBibliography(@[one,@{@"author":@"Jane Doe",@"issued":@"2025-03-11"}],advanced);
    check([styled hasPrefix:@"Doe, J. / 2025"] && [styled containsString:@"Smith, I. and Li, A. / 2024"],@"CSL sort keys, date parts, author inversion, initials and conjunctions");
    check(!sourceBibliography(input,@"<!DOCTYPE style SYSTEM 'file:///unknown'><style/>") &&
          !sourceBibliography(input,@"<style><macro name='x'><text macro='x'/></macro><bibliography><layout><text macro='x'/></layout></bibliography></style>"),
          @"Reject external XML and cyclic CSL macros");
    NSDictionary *locator=@{@"pages":@"2–5",@"vol":@"IV",@"chapter":@"7",@"verse":@"2",@"time":@"01:12"};
    check([sourceCitation(one,locator) containsString:@"vol. IV, ch. 7, v. 2, p. 2–5, at 01:12"],@"Format compound citation locator");
    NSMutableDictionary *edition=one.mutableCopy; edition[@"id"]=NSUUID.UUID.UUIDString; edition[@"parent"]=one[@"id"]; edition[@"pages"]=@"47";
    edition[@"useTranslation"]=@"1"; edition[@"original"]=@"Original"; edition[@"translation"]=@"Translated";
    NSMutableDictionary *shelf=scholarDecode(nil);
    [shelf[@"sources"] addObjectsFromArray:@[one,edition]];
    NSDictionary *term=@{@"id":@"x",@"title":@"Harbor",@"variants":@"harbour",@"kind":@"index",@"sub":@"South",@"see":@"Wharf"};
    [shelf[@"terms"] addObject:term]; shelf[@"style"]=style;
    [controller saveScholar:shelf];
    [controller.writing.textStorage addAttribute:@"BLIndexMark" value:@"x" range:NSMakeRange(0,6)];
    NSString *archive=[controller.writing encodedDocument:NULL];
    BLWritingView *copy=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,640,560)];
    check([copy loadBody:controller.writing.string archive:archive],@"Reopen bibliography document");
    NSDictionary *saved=scholarDecode(copy.publicationOptions[@"scholar"]);
    NSDictionary *newer=saved[@"sources"][1];
    check([newer[@"parent"] isEqual:one[@"id"]] && [newer[@"pages"] isEqual:@"47"] && [sourceQuotation(newer) isEqual:@"Translated"] &&
          [[copy.textStorage attribute:@"BLIndexMark" atIndex:1 effectiveRange:NULL] isEqual:@"x"],@"Restore source edition, translation choice, page record and inline index metadata");
    NSArray *columns=sourceDifferences(@"The swift fox",@"The red fox");
    check([columns[0] attribute:NSBackgroundColorAttributeName atIndex:4 effectiveRange:NULL] &&
          [columns[1] attribute:NSBackgroundColorAttributeName atIndex:4 effectiveRange:NULL] &&
          ![columns[0] attribute:NSBackgroundColorAttributeName atIndex:0 effectiveRange:NULL],@"Highlight omitted and inserted words independently");
    NSData *bytes=BLSubmissionData(@[@{@"text":[[NSAttributedString alloc] initWithString:@"Harbor authority\nAda Li\n"]}],@"Metadata title",@"pdf",nil);
    PDFDocument *paper=[[PDFDocument alloc] initWithData:bytes];
    NSDictionary *meta=readPDFRecord(paper);
    check([meta[@"title"] isEqual:@"Metadata title"] && [meta[@"first"] isEqual:@"Harbor authority"],@"Extract title metadata separately from title-page wording");
    [paper insertPage:[paper pageAtIndex:0].copy atIndex:1]; [paper insertPage:[paper pageAtIndex:0].copy atIndex:2];
    NSArray *list=buildTermList(saved[@"terms"],@"index",paper,copy.string);
    check(list.count==1 && [list[0][@"label"] containsString:@"1–3"] && [list[0][@"label"] containsString:@"See Wharf"] &&
          [list[0][@"positions"] count]==2,@"Combine consecutive pages and highlight variant spellings");
    NSMutableArray *terms=[NSMutableArray array];
    for (NSString *kind in @[@"abbr",@"figure",@"table"]) [terms addObject:@{@"id":kind,@"kind":kind,@"title":kind}];
    for (NSString *kind in @[@"abbr",@"figure",@"table"]) check(buildTermList(terms,kind,nil,copy.string).count==1,@"Generate independent lists by tag");
    NSMutableAttributedString *text=[[NSMutableAttributedString alloc] initWithString:@"harbor dock creek"];
    [text addAttribute:BLBookmarkAttribute value:@"harbor" range:NSMakeRange(0,6)];
    [text addAttribute:BLBookmarkAttribute value:@"creek" range:NSMakeRange(12,5)];
    [text addAttribute:NSLinkAttributeName value:@"#harbor_dock" range:NSMakeRange(7,4)];
    NSArray *broken=referenceIssues(text);
    check(broken.count==1 && [broken[0][1][0][0][@"name"] isEqual:@"harbor"],@"Rank bookmark replacements by prior destination");
    [text addAttribute:NSLinkAttributeName value:@"#harbor" range:NSMakeRange(7,4)];
    check(!referenceIssues(text).count,@"Repaired reference no longer blocks printing");
    [controller.saveTimer invalidate];
    NSURL *work=[[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    __block BOOL background=NO;
    NSUInteger pending=controller.pendingLibraryExports;
    [controller writeBookDirectory:work operation:^BOOL(NSError **error) {
        background=!NSThread.isMainThread;
        return [NSFileManager.defaultManager createDirectoryAtURL:work withIntermediateDirectories:NO attributes:nil error:error];
    }];
    check(controller.pendingLibraryExports==pending+1,@"A manuscript folder export joins the application’s quit barrier");
    NSDate *timeout=[NSDate dateWithTimeIntervalSinceNow:4];
    while (controller.pendingLibraryExports>pending && timeout.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    check(controller.pendingLibraryExports==pending && background &&
        [NSFileManager.defaultManager removeItemAtURL:work error:NULL],@"Folder operation runs off the UI thread and completes on the host queue");
    BLController *copyHost=[BLController new];
    BLMarkerFixtureWindow *review=[[BLMarkerFixtureWindow alloc] initWithContentRect:NSMakeRect(0,0,800,660)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    copyHost.window=(id)review; copyHost.kind=BLManuscript; copyHost.archiveReadable=YES;
    copyHost.book=[[BLManuscriptEditor alloc] initWithFrame:review.contentView.bounds];
    review.contentView=copyHost.book;
    check([copyHost.book loadProject:BLManuscriptEditor.starterProject body:@""],@"Prepare Scrivener preflight fixture");
    __block BOOL approved=NO;
    [copyHost presentScrivenerCompatibility:^{ approved=YES; }];
    check([review.testSheet.title isEqual:@"Review Scrivener copy"] && !approved,@"Scrivener package review occurs before choosing the destination");
    review.reply(NSModalResponseCancel); review.reply=nil;
    check(!approved,@"Dismissing a Scrivener conversion never writes the project");
    [copyHost presentScrivenerCompatibility:^{ approved=YES; }];
    [review.testSheet setValue:@"accept" forKey:@"result"]; review.reply(NSModalResponseOK); review.reply=nil;
    check(approved,@"Only explicit acceptance proceeds to a Scrivener copy");
    check(![copyHost checkScrivenerDestination:[work URLByAppendingPathComponent:@"Source.scriv/Files/Nested.scriv"]],@"Never create an export in a Scrivener package");
    if (review.reply) { review.reply(NSModalResponseCancel); review.reply=nil; }
    puts("Manuscript host export queue and Scrivener project preflight checks passed.");
    puts("Bibliography, CSL, PDF metadata, index, quotation comparison and internal reference checks passed.");
}
