// All records here are synthetic. No login, import panel, disk library or
// compiler is needed to exercise the controllers and cover rendering.
@interface BLCoverGallery (LibraryTests)
- (NSImage *)coverFor:(NSDictionary *)record;
@end
@interface BLFilePicker (LibraryTests)
- (void)controlTextDidChange:(NSNotification *)note;
@end
@interface BLHistory (LibraryTests)
- (void)controlTextDidChange:(NSNotification *)note;
- (void)performOption:(NSMenuItem *)sender;
- (void)restoreSelected:(id)sender;
@end
@interface BLTeXEditor (LibraryTests)
- (NSArray *)recoverableSources:(NSString *)archive;
- (BOOL)recoverSource:(NSString *)path bytes:(NSData *)bytes;
- (void)undo:(id)sender;
@end
static void testLibraryTools(BLController *owner) {
    BLController *receipt=[BLController new];
    receipt.saveLabel=[NSTextField labelWithString:@""]; receipt.saveIcon=[NSImageView new];
    receipt.archiveReadable=YES; receipt.editingID=7;
    const char *filePath="/Volumes/Library Fixture/journal.json";
    BLText fileLocation={(const uint8_t *)filePath,strlen(filePath)};
    void *saveUI=(__bridge void *)receipt;
    bl_status(saveUI,BLSaving,0,(BLText){0},fileLocation,0,BLPendingTitle);
    check([receipt.saveLabel.toolTip containsString:@"No verified"] && [receipt.saveLabel.toolTip containsString:@"title"],
        @"Pending title reports the absence of a verified save");
    bl_status(saveUI,BLSaved,0,(BLText){0},fileLocation,1703264220,0);
    NSString *stamp=receipt.libraryVerifiedStamp;
    check(stamp.length && [receipt.saveLabel.toolTip containsString:stamp] && [receipt.saveIcon.toolTip containsString:@"Library Fixture/journal.json"],
        @"The save receipt uses the verified Rust timestamp and destination");
    receipt.pendingRichText=YES;
    bl_status(saveUI,BLSaving,0,(BLText){0},fileLocation,1703264220,BLPendingTitle|BLPendingBody);
    check([receipt.saveLabel.toolTip containsString:@"title"] && [receipt.saveLabel.toolTip containsString:@"formatting"] &&
        [receipt.saveLabel.toolTip containsString:@"text"],@"Combined writes include native changes awaiting encoding");
    bl_status(saveUI,BLSaveFailed,0,(BLText){(const uint8_t *)"Disk full",9},fileLocation,1703264220,BLPendingArchive);
    check([receipt.saveIcon.toolTip containsString:@"Disk full"] && [receipt.saveIcon.toolTip containsString:@"retry"] &&
         [receipt.saveLabel.toolTip isEqual:receipt.saveIcon.toolTip] && [receipt.saveIcon.toolTip containsString:stamp],
        @"Failures keep the last verified receipt, error and retry details on both controls");
    receipt.pendingRichText=NO;
    bl_status(saveUI,BLSaved,0,(BLText){0},fileLocation,1703264600,0);
    check(![receipt.saveLabel.toolTip containsString:@"retry"] && ![receipt.libraryVerifiedStamp isEqual:stamp],
        @"A successful retry replaces the old receipt and clears the error");
    BLFilePicker *picker=[BLFilePicker new];
    NSSearchField *search=[NSSearchField new];
    [picker setValue:search forKey:@"query"];[picker setValue:@YES forKey:@"quick"];
    [picker setValue:@[
        @{@"id":@1,@"title":@"Pacific", @"active":@NO,@"opened":@0,@"folder":@"Travel/Japanese coast"},
        @{@"id":@2,@"title":@"Port of Call",@"active":@NO,@"opened":@91,@"folder":@"Trips"},
        @{@"id":@3,@"title":@"Pack list",@"active":@YES,@"opened":@19,@"folder":@"Trips"}] forKey:@"all"];
    NSNotification *change=[NSNotification notificationWithName:NSControlTextDidChangeNotification object:search];
    search.stringValue=@"pc";[picker controlTextDidChange:change];
    check([[[picker valueForKey:@"visible"] valueForKey:@"id"] isEqual:@[@3,@2,@1]],@"Switcher ranks active, recent and fuzzy matches");
    search.stringValue=@"coast";[picker controlTextDidChange:change];
    check([[[picker valueForKey:@"visible"] valueForKey:@"id"] isEqual:@[@1]],@"Switcher finds the nested folder");
    BLListEntry *a=owner.rows[0],*b=owner.rows[1];
    a.folder=@"Draft/Poems";b.folder=@"Drafts";
    owner.browser.folderPath=@"Draft";
    check([owner.libraryVisibleRows isEqual:@[a]],@"Folder ancestry uses whole path components");
    owner.browser.folderPath=nil;a.folder=nil;b.folder=nil;
    check([owner.libraryMenu itemWithTitle:@"Cover gallery…"] && [owner.libraryMenu itemWithTitle:@"Settings…"],@"Library actions and Settings visible");
    BLCoverGallery *covers=[BLCoverGallery new];
    NSImage *page=[covers coverFor:@{@"kind":@"Document",@"body":@"Field notes"}];
    check(page.isValid && page.size.height>page.size.width,@"Portrait document cover preview");
    NSImage *actual=[owner documentCover:@{@"kind":@"Document",@"body":@"Sample page"}];
    check(actual.isValid && fabs(actual.size.width/actual.size.height-612./792)<.01,@"Cover uses physical Letter print proportions");
    check([covers coverFor:@{@"pdf":page}]==page,@"Use cached PDF preview without recompilation");
    BLHistory *history=[BLHistory new];
    [history addVersion:1 captured:100 title:@"Older"]; [history addVersion:2 captured:110 title:@"Later"];
    __block uint64_t selected=0;
    history.search=^NSArray *(NSString *q) { return [q isEqual:@"match"] ? @[@2] : @[]; };
    history.preview=^(uint64_t key){ selected=key; };
    NSSearchField *q=[history valueForKey:@"query"];q.stringValue=@"match";
    [history controlTextDidChange:[NSNotification notificationWithName:NSControlTextDidChangeNotification object:q]];
    check(selected==2 && [[history valueForKey:@"matches"] count]==1,@"History search preserves the underlying revision index");
    [history displayTitle:@"" date:@"" tags:@"" body:@"Previous words" archive:@""];
    NSMenuItem *compare=[NSMenuItem new];compare.tag=0;
    [history performOption:compare];
    check(![[history valueForKey:@"comparison"] isHidden],@"Comparison keeps an independent reference pane");
    [history performOption:compare];
    NSString *big=[@"B" stringByPaddingToLength:120001 withString:@"XYZ" startingAtIndex:0];
    [history displayTitle:@"" date:@"" tags:@"" body:big archive:@""];
    NSTextView *preview=[history valueForKey:@"document"];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.18]];
    check(preview.string.length<=1502 && [history valueForKey:@"deferredBody"]!=nil,@"Long revisions remain excerpts until explicitly requested");
    [history restoreSelected:nil];
    check([preview.string isEqual:big] && ![history valueForKey:@"deferredBody"],@"First click loads the full revision without restoring");
    [history displayTitle:@"" date:@"" tags:@"" body:big archive:@""];
    [history displayTitle:@"" date:@"" tags:@"" body:@"Other" archive:@""];
    check(![history valueForKey:@"deferredBody"] && [preview.string isEqual:@"Other"],@"Selecting another revision discards a deferred preview");
    NSString *archive=@"{\"version\":1,\"main\":\"main.tex\",\"engine\":\"Automatic\",\"files\":{\"main.tex\":\"SGVsbG8=\",\"part.tex\":\"T2xk\",\"lost.tex\":\"R29uZQ==\",\"image.pdf\":\"AQID\"}}";
    history.latexHistory=YES;
    [history displayTitle:@"" date:@"" tags:@"" body:@"Hello" archive:archive];
    check([[history valueForKey:@"sourceProject"] isEqual:archive] && [preview.string isEqual:@"Hello"],@"TeX history keeps source data outside the rich text reader");
    {
    BLTeXEditor *tex=[[BLTeXEditor alloc]initWithFrame:NSMakeRect(0,0,900,540)];
    [tex loadProject:@"{\"version\":1,\"main\":\"main.tex\",\"engine\":\"Automatic\",\"files\":{\"main.tex\":\"SGVsbG8=\",\"part.tex\":\"TmV3\"}}" body:@"Hello"];
    NSArray *choices=[tex recoverableSources:archive];
    check(choices.count==2 && [choices[0][0] isEqual:@"lost.tex"] && [choices[1][0] isEqual:@"part.tex"],@"Only changed and missing TeX sources qualify");
    check([tex recoverSource:choices[1][0] bytes:choices[1][2]] && [tex.source.string isEqual:@"Old"] && [tex.mainSource isEqual:@"Hello"],@"Recover just one included source");
    [tex undo:nil]; check([tex.source.string isEqual:@"New"],@"Source restoration is one undoable edit");
    check([tex recoverSource:choices[0][0] bytes:choices[0][2]] && [tex.source.string isEqual:@"Gone"],@"Deleted TeX source can be recovered");
    check(![tex recoverSource:@"../bad.tex" bytes:choices[0][2]] && ![tex recoverSource:@"image.pdf" bytes:choices[0][2]],@"Only project-relative sources can be recovered");
    [tex stop];
    }
    NSDictionary *media=[owner measureLibrary:@{@"entries":@[@{@"kind":@"Latex",@"archive":@"{\"version\":1,\"main\":\"main.tex\",\"engine\":\"pdflatex\",\"files\":{\"main.tex\":\"SGVsbG8=\",\"image.pdf\":\"AQID\"}}"}]}];
    check([media[@"attachments"] intValue]==1 && [media[@"bytes"] intValue]==3,@"Archive verification measures the supporting files");
    NSString *rawRTF=@"{\\rtf1\\ansi{\\fonttbl{\\f0\\fnil MissingFixtureFont;}{\\f1\\fnil Helvetica;}}\\f0\\fs26 MissingFixtureFont \\b draft\\b0 \\f1 end}";
    NSData *rtf=[rawRTF dataUsingEncoding:NSISOLatin1StringEncoding];
    NSMutableSet *missing=[NSMutableSet set];
    BLApplyImportFonts(rtf,NO,missing,nil);
    check([missing isEqual:[NSSet setWithObject:@"MissingFixtureFont"]],@"Inspect missing RTF family before the native reader");
    NSData *changed=BLApplyImportFonts(rtf,NO,missing,@"Georgia");
    NSString *newRTF=[[NSString alloc]initWithData:changed encoding:NSISOLatin1StringEncoding];
    check([newRTF containsString:@"Georgia;"] && [newRTF containsString:@"MissingFixtureFont "] && [newRTF containsString:@"\\f1\\fnil Helvetica;"],
        @"RTF substitutes only missing font declarations and leaves prose and other fonts alone");
    NSAttributedString *decoded=[[NSAttributedString alloc]initWithRTF:changed documentAttributes:NULL];
    NSFont *textFont=[decoded attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
    check([textFont.familyName isEqual:@"Georgia"] && textFont.pointSize==13,@"Replacement and body point size survive AppKit import");
    NSRange emphasis=[decoded.string rangeOfString:@"draft"];
    NSFont *strong=[decoded attribute:NSFontAttributeName atIndex:emphasis.location effectiveRange:NULL];
    check(([NSFontManager.sharedFontManager traitsOfFont:strong]&NSBoldFontMask)!=0,@"Independent emphasis survives import");
    NSString *xml=@"<w:document><w:rFonts w:ascii=\"MissingFixtureFont\" w:hAnsi=\"Helvetica\"/><w:t>MissingFixtureFont</w:t></w:document>";
    NSData *xmlData=[xml dataUsingEncoding:NSUTF8StringEncoding];
    NSData *asset=[@"fixture" dataUsingEncoding:NSUTF8StringEncoding];
    NSData *docx=BLPackOpenXML(@{@"word/document.xml":xmlData,@"word/media/still.jpg":asset});
    NSDictionary *files=BLUnpackOpenXML(docx);
    [missing removeAllObjects];
    BLImportFontMembers(files,YES,missing,nil);
    check([missing isEqual:[NSSet setWithObject:@"MissingFixtureFont"]],@"Read missing DOCX fonts from XML");
    NSDictionary *updated=BLUnpackOpenXML(BLPackOpenXML(BLImportFontMembers(files,YES,missing,@"Georgia")));
    NSString *newXML=[[NSString alloc]initWithData:updated[@"word/document.xml"] encoding:NSUTF8StringEncoding];
    check([newXML containsString:@"w:ascii=\"Georgia\""] && [newXML containsString:@"<w:t>MissingFixtureFont</w:t>"] &&
          [updated[@"word/media/still.jpg"] isEqual:asset] && [files[@"word/document.xml"] isEqual:xmlData],
          @"DOCX keeps image bytes and text and does not mutate the original");
    NSFileWrapper *rtfd=[[NSFileWrapper alloc]initDirectoryWithFileWrappers:@{}];
    [rtfd addRegularFileWithContents:rtf preferredFilename:@"TXT.rtf"];
    [rtfd addRegularFileWithContents:asset preferredFilename:@"notes.json"];
    [rtfd addRegularFileWithContents:asset preferredFilename:@"photo.png"];
    NSFileWrapper *privateCopy=[[NSFileWrapper alloc]initWithSerializedRepresentation:rtfd.serializedRepresentation];
    check(BLInstallRTFMember(privateCopy,@"TXT.rtf",changed),@"Replace only the imported rich text member");
    NSFileWrapper *roundtrip=[[NSFileWrapper alloc]initWithSerializedRepresentation:privateCopy.serializedRepresentation];
    NSAttributedString *roundtripText=[[NSAttributedString alloc]initWithRTFDFileWrapper:roundtrip documentAttributes:NULL];
    NSFont *retained=[roundtripText attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
    check([retained.familyName isEqual:@"Georgia"] && [roundtrip.fileWrappers[@"photo.png"].regularFileContents isEqual:asset] &&
          [roundtrip.fileWrappers[@"notes.json"].regularFileContents isEqual:asset] && [rtfd.fileWrappers[@"TXT.rtf"].regularFileContents isEqual:rtf],
          @"The selected substitution persists in the RTFD copy while preserving the original and other members");
    puts("Font import declarations, formatting and OpenXML and RTFD archive preservation passed.");
    NSURL *testDir=[[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    NSFileManager *fm=NSFileManager.defaultManager;
    check([fm createDirectoryAtURL:testDir withIntermediateDirectories:YES attributes:nil error:NULL],@"Create isolated transfer fixture");
    NSURL *source=[testDir URLByAppendingPathComponent:@"article.tex"];
    NSString *tex=[BLTeXEditor.starterSource stringByPaddingToLength:1100000 withString:@" " startingAtIndex:0];
    NSData *file=[tex dataUsingEncoding:NSUTF8StringEncoding];
    check([file writeToURL:source atomically:YES],@"Fixture created");
    NSProgress *tracking=[NSProgress progressWithTotalUnitCount:-1];
    NSThread.currentThread.threadDictionary[BLImportTrackingKey]=tracking;
    NSError *readError=nil;
    NSString *project=[BLTeXEditor projectForURL:testDir error:&readError];
    if (![[BLTeXEditor mainSourceForProject:project] isEqualToString:tex] || tracking.completedUnitCount!=(int64_t)file.length)
        NSLog(@"Transfer check %@, bytes %lld of %lu, source %lu, target %lu",readError,tracking.completedUnitCount,file.length,tex.length,[BLTeXEditor mainSourceForProject:project].length);
    check([[BLTeXEditor mainSourceForProject:project] isEqualToString:tex] && tracking.completedUnitCount==(int64_t)file.length,
          @"Import counts bytes and preserves TeX content");
    [tracking cancel];
    check(![BLTeXEditor projectForURL:testDir error:NULL] && !BLReadImportBytes(source,@"file",NSUIntegerMax,NULL),@"Cancel returns no partial source or project");
    [NSThread.currentThread.threadDictionary removeObjectForKey:BLImportTrackingKey];
    NSURL *destination=[testDir URLByAppendingPathComponent:@"output.txt"];
    NSMutableData *bytes=file.mutableCopy;
    [owner writeLibrarySnapshot:bytes toURL:destination package:NO];
    bytes.length=0;
    NSDate *until=[NSDate dateWithTimeIntervalSinceNow:3];
    while (owner.pendingLibraryExports && until.timeIntervalSinceNow>0) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    check(!owner.pendingLibraryExports && [[NSData dataWithContentsOfURL:destination] isEqual:file],@"Export writes the frozen revision on a background queue");
    [fm removeItemAtURL:testDir error:NULL];
    puts("Import byte counts, cancellation and frozen export bytes passed.");
    puts("Library switcher, nested folders, cover previews, history and attachment checks passed.");
}
