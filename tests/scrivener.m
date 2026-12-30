#import "scrivener.h"
#import "importprogress.h"
#import "scrivrtf.h"
#import "editor.h"

#define check(ok,label) checkResult((ok),(label),error)
static void checkResult(BOOL ok,NSString *label,NSError *error) {
    if (!ok) { NSLog(@"Scrivener test failed. %@. %@",label,error.localizedDescription ?: @""); exit(1); }
}
static NSData *bytes(NSURL *dir,NSString *path) {
    return [NSData dataWithContentsOfURL:[dir URLByAppendingPathComponent:path]];
}
static void put(NSURL *dir,NSString *path,NSString *s) {
    NSError *error=nil;
    NSURL *file=[dir URLByAppendingPathComponent:path];
    [NSFileManager.defaultManager createDirectoryAtURL:file.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:NULL];
    check([s writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:&error],path);
}
static BLPart *firstScene(BLBinder *b) {
    for (BLPart *p in b.draft.subtree) if (!p.folder && !p.asset && p.body.length) return p;
    return nil;
}
static void change(BLPart *p) {
    NSError *error=nil;
    BLWritingView *v=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,550,500)];
    check([v loadBody:p.body archive:p.data[@"rtfd"]],@"Load the scene as a writing view");
    [v insertText:@" New words 🍵." replacementRange:NSMakeRange(v.string.length,0)];
    p.data[@"body"]=v.string.copy;
    p.data[@"rtfd"]=[v encodedDocument:&error];
    check([p.body hasSuffix:@" New words 🍵."] && [p.data[@"rtfd"] length],@"Commit rich text");
}
static void verifyFixture(NSURL *folder,NSURL *sample) {
    NSError *error=nil;
    NSString *name=sample.lastPathComponent;
    NSURL *out=[folder URLByAppendingPathComponent:name isDirectory:YES];
    BLBinder *book=BLReadScrivener(sample,NULL,&error);
    check(book!=nil,@"Read public sample");
    book=[BLBinder decode:book.encoded];
    check(book!=nil,@"Library save and reopen");
    NSString *token=BLWriteScrivener(book,out,nil,NULL,&error);
    check(token!=nil,@"Create untouched copy");
    NSArray *paths=[NSFileManager.defaultManager subpathsAtPath:sample.path];
    for (NSString *path in paths) {
        NSData *a=bytes(sample,path);
        if (a) check([a isEqual:bytes(out,path)],path);
    }
    BLPart *p=firstScene(book);
    check(p!=nil,@"Locate text");
    NSString *scene=p.uid;
    change(p);
    p.data[@"title"]=@"Revised café & waterfront";
    p.data[@"status"]=@"Revised draft";
    p.data[@"label"]=@"Review";
    p.data[@"synopsis"]=@"Two birds.";
    p.data[@"notes"]=[(p.data[@"notes"] ?: @"") stringByAppendingString:@" Check detail."];
    NSString *notes=p.data[@"notes"];
    NSURL *backup=nil;
    NSString *updated=BLWriteScrivener(book,out,token,&backup,&error);
    check(updated && backup && ![token isEqual:updated],@"Atomic save back to test copy");
    for (NSString *path in paths) {
        NSData *a=bytes(sample,path);
        if (!a) continue;
        check([a isEqual:bytes(backup,path)],@"Backup matches original");
        if ([path.pathExtension isEqual:@"scrivx"] || ([path containsString:scene] &&
            [@[@"notes.rtf",@"content.rtf",@"synopsis.txt"] containsObject:path.lastPathComponent])) continue;
        check([a isEqual:bytes(out,path)],path);
    }
    BLBinder *reopen=BLReadScrivener(out,NULL,&error);
    BLPart *q=[reopen section:scene];
    check([q.title isEqual:p.title] && [q.body isEqual:p.body] && [q.data[@"notes"] isEqual:notes] &&
        [q.data[@"label"] isEqual:@"Review"] && [q.data[@"synopsis"] isEqual:@"Two birds."],@"Native text and metadata on reopen");
    check(book.all.count==reopen.all.count,@"All sections retained");
    printf("Verified %s (%lu sections, %lu paths).\n",name.UTF8String, (unsigned long)book.all.count,(unsigned long)paths.count);
}
static void localProject(NSURL *folder) {
    NSError *error=nil;
    BLBinder *localDraft=BLBinder.starter;
    BLPart *before=[localDraft section:localDraft.options[@"active"]];
    before.data[@"body"]=@"Lake fog stays in the west.";
    before.data[@"notes"]=@"Do not lose this note";
    BLBinder *externalDraft=[BLBinder decode:localDraft.encoded];
    BLPart *after=[externalDraft section:before.uid];
    after.data[@"body"]=@"Sea fog stays in the east.";
    NSArray *spans=BLScrivenerSpans(BLScrivenerSceneText(before),BLScrivenerSceneText(after));
    check(spans.count==2,@"Two distant edits stay separate");
    BLBinder *single=BLScrivenerPatchCopy(localDraft,after,spans,[NSIndexSet indexSetWithIndex:1]);
    BLPart *patched=[single section:before.uid];
    check([patched.body isEqual:@"Lake fog stays in the east."] && [patched.data[@"notes"] isEqual:before.data[@"notes"]] &&
          [patched.data[@"snapshots"][0][@"body"] isEqual:before.body] && [before.body isEqual:@"Lake fog stays in the west."] &&
          [after.body isEqual:@"Sea fog stays in the east."],@"Apply one edit to a fresh draft and retain the original text, notes and snapshots");
    BLBinder *both=BLScrivenerPatchCopy(localDraft,after,spans,[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0,2)]);
    check([[both section:before.uid].body isEqual:after.body],@"Apply disjoint unequal-length edits in reverse order");
    NSMutableAttributedString *styled=[[NSMutableAttributedString alloc] initWithString:@"Two words here"];
    NSAttributedString *plain=styled.copy;
    [styled addAttribute:NSUnderlineStyleAttributeName value:@1 range:NSMakeRange(0,3)];
    [styled addAttribute:NSUnderlineStyleAttributeName value:@1 range:NSMakeRange(10,4)];
    check(BLScrivenerSpans(plain,styled).count==2,@"Find independent formatting-only changes");
    check(!BLScrivenerPatchCopy(localDraft,after,spans,[NSIndexSet indexSetWithIndex:9]),@"Reject out-of-range choices");
    after.data[@"scrivComments"]=@"External annotation";
    check(!BLScrivenerPatchCopy(localDraft,after,spans,[NSIndexSet indexSetWithIndex:1]),@"Never splice text across different native comment catalogs");
    BLBinder *safe=BLScrivenerSelectivePatch(localDraft,after,spans,[NSIndexSet indexSetWithIndex:1]);
    check([[safe section:before.uid].body isEqual:@"Lake fog stays in the east."] &&
          ![[safe section:before.uid].data[@"scrivComments"] length],@"Take unlinked words without replacing the comment catalog");
    [after.data removeObjectForKey:@"scrivComments"];
    after.data[@"body"]=@"An unrelated replacement";
    check(!BLScrivenerPatchCopy(localDraft,after,spans,[NSIndexSet indexSetWithIndex:0]),@"Reject stale diff ranges");
    NSURL *out=[folder URLByAppendingPathComponent:@"Example.scriv" isDirectory:YES];
    BLBinder *book=BLBinder.starter;
    BLPart *p=[book section:book.options[@"active"]];
    p.data[@"body"]=@"Salt water.";
    p.data[@"notes"]=@"Keep this.";
    p.data[@"synopsis"]=@"A quiet evening.";
    p.data[@"snapshots"]=@[@{@"title":@"Early",@"body":@"First thought",@"rtfd":@"",@"capturedAt":@"1704067200.8"}];
    NSString *scene=p.uid;
    BLPart *photo=[BLPart named:@"Harbor" folder:NO];
    NSBitmapImageRep *image=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:4 pixelsHigh:3
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    [image setColor:NSColor.greenColor atX:1 y:1];
    NSData *imageData=[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    photo.data[@"asset"]=[imageData base64EncodedStringWithOptions:0];
    photo.data[@"extension"]=@"png";
    photo.data[@"notes"]=@"Source for the landscape.";
    [[book group:@"research"] append:photo];
    NSString *imagePath=[NSString stringWithFormat:@"Files/Data/%@/content.png",photo.uid];
    NSString *token=BLWriteScrivener(book,out,nil,NULL,&error);
    check(token!=nil,@"Export a new manuscript to Scrivener");
    check(!BLWriteScrivener(book,out,nil,NULL,&error),@"Never overwrite a project without its fingerprint");
    NSString *path=[NSString stringWithFormat:@"Files/Data/%@/content.rtf",scene];
    NSString *history=[NSString stringWithFormat:@"Snapshots/%@.snapshots/",scene];
    NSString *index=[history stringByAppendingString:@"index.xml"];
    NSString *firstFile=[history stringByAppendingString:@"2024-01-01-00-00-00-0000.rtf"];
    NSString *unknown=[history stringByAppendingString:@"2023-12-31-00-00-00-0000.rtf"];
    NSData *firstBytes=bytes(out,firstFile);
    check(firstBytes.length,@"Snapshot date comes from its capture time");
    NSString *indexXML=[[NSString alloc] initWithData:bytes(out,index) encoding:NSUTF8StringEncoding];
    put(out,index,[indexXML stringByReplacingOccurrencesOfString:@"</Snapshots>" withString:
        @"<Snapshot Storage=\"opaque\"><Date>2023-12-31 00:00:00 +0000</Date><Title>Legacy</Title></Snapshot></Snapshots>"]);
    put(out,unknown,@"Unreadable native payload");
    put(out,path,@"{\\rtf1\\ansi Salt {\\i water}. {\\*\\Scrv_meta preserve me}}");
    NSString *commentPath=[NSString stringWithFormat:@"Files/Data/%@/content.comments",scene];
    put(out,commentPath,@"<Comments><Comment ID='ABC'><Text>Check the tide</Text></Comment></Comments>");
    put(out,@"Settings/custom.opaque",@"unknown settings");
    put(out,@"Files/Data/unused/content.pdf",@"research");
    put(out,@"Files/user.lock",@"locked");
    check(!BLReadScrivener(out,NULL,&error),@"Reject locked project");
    [NSFileManager.defaultManager removeItemAtURL:[out URLByAppendingPathComponent:@"Files/user.lock"] error:NULL];
    book=BLReadScrivener([out URLByAppendingPathComponent:@"Example.scrivx"],&token,&error);
    check(book!=nil,@"Open by inner .scrivx file");
    __block BOOL readAsync=NO,stopped=NO;
    NSProgress *progress=[NSProgress progressWithTotalUnitCount:-1];
    NSOperationQueue *queue=[NSOperationQueue new];
    [queue addOperationWithBlock:^{
        NSThread.currentThread.threadDictionary[BLImportTrackingKey]=progress;
        NSString *snapshot=nil;
        readAsync=BLReadScrivener(out,&snapshot,NULL)!=nil && [snapshot isEqual:token] && progress.completedUnitCount==progress.totalUnitCount && progress.totalUnitCount>1024;
        [progress cancel]; stopped=!BLReadScrivener(out,NULL,NULL);
        [NSThread.currentThread.threadDictionary removeObjectForKey:BLImportTrackingKey];
    }];
    [queue waitUntilAllOperationsAreFinished];
    check(readAsync && stopped,@"Worker read reports all member bytes and honors cancellation");
    check([[book section:scene].data[@"scrivComments"] containsString:@"Check the tide"],@"Read the annotation catalog without rewriting the XML");
    check(BLScrivenerInspection(book,@"identity",nil).count>=4 &&
          [BLScrivenerInspection(book,@"tree",nil).description containsString:@"custom.opaque"],@"Identity card and unrecognized file browser");
    check(BLScrivenerInspection(book,@"links",scene).count>0,@"List package references for a scene");
    check(BLScrivenerConversion(out,&error).count>0,@"Inspect binder format without migrating");
    check((BLScrivenerCollisions(@[@"Data/a.rtf",@"data/b.rtf",@"Data/B.rtf"]).count==2),@"Detect case collisions in ancestor and leaf paths");
    BLBinder *partial=BLScrivenerSelection(book,[NSSet setWithObject:scene]);
    check(!partial.options[@"scrivPackage"] && firstScene(partial) && ![partial section:scene] &&
          [firstScene(partial).body isEqual:[book section:scene].body] && ![partial section:photo.uid],@"Detach selected branches using fresh identities");
    BLBinder *example=BLScrivenerSample(book);
    check(firstScene(example).body.length && ![example.searchableText containsString:@"Salt"] && !example.options[@"scrivPackage"],@"Formatting sample excludes source text and package");
    NSDictionary *receipt=BLScrivenerReceipt(out,nil,token);
    check([receipt[@"changes"] count] && [receipt[@"bytes"] integerValue]>0 && ![receipt.description containsString:@"Salt"] &&
          !BLScrivenerReceipt(out,nil,@"stale"),@"Verify receipt byte totals without scene text and reject stale fingerprints");
    NSURL *archive=[folder URLByAppendingPathComponent:@"backup.zip"];
    NSTask *zip=[NSTask new]; zip.executableURL=[NSURL fileURLWithPath:@"/usr/bin/zip"];
    zip.currentDirectoryURL=folder; zip.arguments=@[@"-qr",archive.path,out.lastPathComponent];
    check([zip launchAndReturnError:&error],@"Create a temporary backup"); [zip waitUntilExit];
    BLBinder *zipped=BLScrivenerBackup(archive,&error);
    check(!zip.terminationStatus && BLScrivenerSameProject(book,zipped) && [[zipped section:scene].body isEqual:[book section:scene].body],@"Read a ZIP backup as a protected in-memory copy");
    put(folder,@"broken.zip",@"No binder here");
    check(!BLScrivenerBackup([folder URLByAppendingPathComponent:@"broken.zip"],NULL),@"Invalid ZIP must never appear valid");
    BLBinder *conflict=[BLBinder decode:book.encoded];
    BLWritingView *editor=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,500,400)];
    BLPart *candidate=[conflict section:scene];
    [editor.textStorage setAttributedString:BLScrivenerSceneText(candidate)];
    [editor.textStorage replaceCharactersInRange:NSMakeRange(0,1) withString:@"M"];
    [editor.textStorage addAttribute:NSLinkAttributeName value:@"https://example.test" range:NSMakeRange(5,5)];
    candidate.data[@"body"]=editor.string; candidate.data[@"rtfd"]=[editor encodedDocument:NULL];
    NSArray *ranges=BLScrivenerSpans(BLScrivenerSceneText(candidate),BLScrivenerSceneText([book section:scene]));
    NSInteger failed=BLScrivenerBlockedChange(conflict,book,scene,ranges);
    check(failed!=NSNotFound && NSLocationInRange(6,[ranges[failed][0] rangeValue]),@"Replay isolates a protected formatting edit despite a smaller unrelated edit");
    BLPart *embedded=[book section:photo.uid];
    check(embedded.asset && [embedded.data[@"asset"] isEqual:photo.data[@"asset"]] &&
          [embedded.data[@"notes"] isEqual:photo.data[@"notes"]],@"Reopen embedded research with its notes");
    BLPart *unavailable=[BLPart named:@"Legacy reference" folder:NO];
    unavailable.data[@"scrivOpaque"]=@"LegacyItem";
    [[book group:@"research"] append:unavailable];
    NSDictionary *groups=BLScrivenerCompatibility(book);
    check([groups[@"Editable"] containsObject:[book section:scene]] &&
          [groups[@"Preserved research"] containsObject:embedded] &&
          [groups[@"Scrivener only"] containsObject:unavailable] &&
          ![groups[@"Editable"] containsObject:unavailable] &&
          [BLScrivenerLocation(unavailable) containsString:unavailable.parent.title],
          @"Compatibility groups distinguish editable scenes, preserved media and unsupported binder locations");
    [unavailable.parent.children removeObjectIdenticalTo:unavailable];
    embedded.data[@"title"]=@"Harbor at dawn";
    p=[book section:scene];
    check([p.data[@"snapshots"] count]==1 && [p.data[@"snapshots"][0][@"body"] isEqual:@"First thought"],@"Read snapshots");
    NSMutableDictionary *renamed=[p.data[@"snapshots"][0] mutableCopy];
    renamed[@"title"]=@"Earlier & better";
    p.data[@"snapshots"]=@[renamed];
    token=BLWriteScrivener(book,out,token,NULL,&error);
    check(token && [firstBytes isEqual:bytes(out,firstFile)],@"Rename snapshot without regenerating its RTF");
    BLBinder *renamedBook=BLReadScrivener(out,NULL,&error);
    check([[[renamedBook section:scene].data[@"snapshots"][0] objectForKey:@"title"] isEqual:@"Earlier & better"],@"Rename saved in snapshot XML");
    p.data[@"snapshots"]=@[@{@"title":@"Second",@"body":@"Later",@"rtfd":@"",@"capturedAt":@"1704067202.66"},
        @{@"title":@"First",@"body":@"Earlier",@"rtfd":@"",@"capturedAt":@"1704067202.12"},renamed];
    change(p);
    BLPart *second=[BLPart named:@"Opening" folder:NO]; second.data[@"body"]=@"Opening line.";
    [p.parent append:second]; [second moveTo:p.parent at:0];
    BLPart *section=[BLPart named:@"New chapter" folder:YES];
    [book.draft append:section]; [p moveTo:section at:0];
    [p.data setObject:@"Revised notes" forKey:@"notes"];
    BLBinder *other=BLReadScrivener(out,NULL,&error);
    check(BLScrivenerSameProject(book,other),@"Match native project identifiers");
    NSArray *changes=[BLScrivenerChanges(book,other) valueForKey:@"group"];
    check([changes containsObject:@"Moved sections"] && [changes containsObject:@"Edited scenes"] &&
        [changes containsObject:@"Metadata"] && [changes containsObject:@"Sections"],@"Group pending changes by kind");
    BLBinder *merged=BLScrivenerSceneCopy(book,[other section:scene]);
    check([[merged section:scene].body isEqual:[other section:scene].body] && ![p.body isEqual:[other section:scene].body],@"Scene comparison only modifies a fresh working copy");
    NSDictionary *proof=BLScrivenerPreflight(book,YES,&error);
    check([proof[@"validated"] boolValue] && [proof[@"stage"] integerValue]>0 && BLScrivenerMatches(out,token,&error),@"Validate a complete temporary package without writing the original");
    check(BLScrivenerBackups(out,&error).count>0,@"Find only sibling backups");
    other.options[@"scrivIdentifier"]=@"wrong";
    check(!BLScrivenerSameProject(book,other),@"Reject relinking to a different project");
    put(out,@"Settings/custom.opaque",@"external changes");
    check(!BLWriteScrivener(book,out,token,NULL,&error),@"Reject stale save");
    check([bytes(out,@"Settings/custom.opaque") isEqual:[@"external changes" dataUsingEncoding:NSUTF8StringEncoding]],@"Keep conflicting change");
    put(out,@"Settings/custom.opaque",@"unknown settings");
    NSString *next=BLWriteScrivener(book,out,token,NULL,&error);
    check(next!=nil,@"Save reordered and edited manuscript");
    NSString *src=[[NSString alloc] initWithData:bytes(out,path) encoding:NSISOLatin1StringEncoding];
    check([src containsString:@"\\i water"] && [src containsString:@"Scrv_meta preserve me"],@"Preserve formatting and unknown RTF data");
    BLBinder *reopen=BLReadScrivener(out,NULL,&error);
    check([[reopen section:scene].parent.uid isEqual:section.uid] && [[reopen section:scene].data[@"notes"] isEqual:@"Revised notes"] &&
        [firstScene(reopen).uid isEqual:second.uid],@"Reopen structure and notes");
    check([bytes(out,imagePath) isEqual:imageData] && [[reopen section:photo.uid].title isEqual:@"Harbor at dawn"] &&
        [[reopen section:photo.uid].data[@"notes"] isEqual:photo.data[@"notes"]],@"Keep research bytes and annotations across edits");
    NSArray *snaps=[reopen section:scene].data[@"snapshots"];
    check(snaps.count==3 && [snaps[0][@"body"] isEqual:@"Later"] && [snaps[1][@"body"] isEqual:@"Earlier"] &&
        ![snaps[0][@"scrivDate"] isEqual:snaps[1][@"scrivDate"]],@"Keep two captures made in one second in chronological order");
    NSData *savedIndex=bytes(out,index);
    next=BLWriteScrivener(book,out,next,NULL,&error);
    check(next && [savedIndex isEqual:bytes(out,index)],@"Snapshot dates stay fixed on repeated writes");
    [reopen section:scene].data[@"snapshots"]=@[snaps[0],snaps[1]];
    next=BLWriteScrivener(reopen,out,next,NULL,&error);
    check(next && !bytes(out,firstFile),@"Deleting a snapshot removes only its native payload");
    indexXML=[[NSString alloc] initWithData:bytes(out,index) encoding:NSUTF8StringEncoding];
    check([indexXML containsString:@"opaque"] && [bytes(out,unknown) isEqual:[@"Unreadable native payload" dataUsingEncoding:NSUTF8StringEncoding]],
          @"Retain unreadable snapshot XML and payload when editing other captures");
    check([[BLReadScrivener(out,NULL,&error) section:scene].data[@"snapshots"] count]==2,@"Reopen after deleting a snapshot");
    NSURL *link=[out URLByAppendingPathComponent:@"External"];
    [NSFileManager.defaultManager createSymbolicLinkAtURL:link withDestinationURL:folder error:&error];
    check(!BLReadScrivener(out,NULL,&error),@"Never follow symlinks");
}
static void projectFields(NSURL *folder) {
    NSError *error=nil;
    NSURL *out=[folder URLByAppendingPathComponent:@"Metadata.scriv" isDirectory:YES];
    NSString *name=@"OriginalName.scrivx";
    NSString *source=@"<ScrivenerProject Version='2.0'><Keywords><Keyword ID='3' Color='0 0 0'><Title>Three</Title>"
      "<Keyword ID='5'><Title>Five</Title></Keyword></Keyword></Keywords><Collections>"
      "<Collection Type='Arbitrary' ID='A'><Title>Group</Title><BinderUUIDs>BBC87BD1-EEA7-4397-BA87-16CD0BAB36E8,82B8D8B9-00D4-4C7E-8BD2-923153C18805</BinderUUIDs></Collection>"
      "<Collection Type='SavedSearch'><Title>Saved</Title><Query>Test</Query></Collection></Collections>"
      "<CustomMetaDataSettings><MetaDataField ID='pov' Type='Text'><Title>Viewpoint</Title></MetaDataField>"
      "<MetaDataField ID='date' Type='Date'><Title>Date</Title></MetaDataField></CustomMetaDataSettings>"
      "<Binder><BinderItem UUID='50C4EB7B-B480-4A46-8278-9F21387B75CD' Type='DraftFolder'><Title>Draft</Title><Children>"
      "<BinderItem Type='Text' UUID='BBC87BD1-EEA7-4397-BA87-16CD0BAB36E8'><Keywords><KeywordID>3</KeywordID><KeywordID>42</KeywordID></Keywords>"
      "<MetaData><CustomMetaData><MetaDataItem><FieldID>pov</FieldID><Value>Jill</Value><Other>keep</Other></MetaDataItem>"
      "<MetaDataItem><FieldID>date</FieldID><Value>2025</Value></MetaDataItem></CustomMetaData></MetaData></BinderItem></Children></BinderItem>"
      "<BinderItem Type='ResearchFolder' UUID='09C071D5-95A3-4F4C-B637-AAD3F8128934'><Title>Research</Title></BinderItem>"
      "<BinderItem Type='TrashFolder' UUID='66FC1D40-0977-406A-AD52-3F2B112736A1'><Title>Trash</Title></BinderItem></Binder></ScrivenerProject>";
    source=[source stringByReplacingOccurrencesOfString:@"<Binder>" withString:@"<ProjectBookmarks><Bookmark BinderUUID='BBC87BD1-EEA7-4397-BA87-16CD0BAB36E8'/></ProjectBookmarks><Binder>"];
    put(out,name,source);
    put(out,@"Settings/compile.xml",@"<Compile><Format>Paperback</Format></Compile>");
    NSString *token=nil;
    BLBinder *book=BLReadScrivener(out,&token,&error);
    BLPart *p=book.draft.children.firstObject;
    NSString *impact=BLScrivenerLinkPreview(book,p,nil,0,NO).string;
    check([impact containsString:@"Bookmark    ·    Project"] && [impact containsString:@"Collection    ·    Group"] && [impact containsString:@"fresh identifier"],@"Identify specific bookmark and collection destinations before splitting");
    BLPart *leading=[BLPart named:@"Leading scene" folder:NO];
    [book.draft append:leading];
    NSString *mergeImpact=BLScrivenerLinkPreview(book,leading,p,0,YES).string;
    check([mergeImpact containsString:@"inherits this membership"] && [mergeImpact containsString:@"Still points to the section in Trash"],@"Show link and metadata outcomes leading merge");
    [book.draft.children removeObjectIdenticalTo:leading];
    check(BLScrivenerInspection(book,@"fields",nil).count==2 && [BLScrivenerInspection(book,@"fields",nil).description containsString:@"Jill"],@"Read field types and samples");
    check([BLScrivenerInspection(book,@"formats",nil).description containsString:@"Paperback"],@"Inspect local compile format values");
    check(BLScrivenerMapField(book,@"pov",@"viewpoint")==1 && [p.data[@"viewpoint"] isEqual:@"Jill"] &&
          !BLScrivenerMapField(book,@"date",@"viewpoint"),@"Map fields without overwriting values");
    check([p.data[@"keywords"] isEqual:@"Three"] && [p.data[@"collection"] isEqual:@"Group"],@"Resolve tags and collections");
    NSString *before=BLScrivenerDraftID(book);
    p.data[@"position"]=@12;
    check([before isEqual:BLScrivenerDraftID(book)] && BLScrivenerMatches(out,token,&error),@"Ignoring cursor movement");
    p.data[@"keywords"]=@"Five, Six, Seven";
    p.data[@"collection"]=@"Revisions";
    p.data[@"metadata"]=@"Viewpoint  Jane & Jill\nDate  2026";
    check(![before isEqual:BLScrivenerDraftID(book)],@"Edits change the draft identifier");
    NSString *updated=BLWriteScrivener(book,out,token,NULL,&error);
    check(updated && !BLScrivenerMatches(out,token,NULL),@"Metadata saved and old fingerprint invalidated");
    NSString *text=[[NSString alloc] initWithData:bytes(out,name) encoding:NSUTF8StringEncoding];
    check([text containsString:@"<KeywordID>42</KeywordID>"] && [text containsString:@"<Query>Test</Query>"] &&
        [text containsString:@"<Other>keep</Other>"] && [text containsString:@"<Value>2025</Value>"] &&
        [text containsString:@"<BinderUUIDs>82B8D8B9-00D4-4C7E-8BD2-923153C18805</BinderUUIDs>"],
        @"Preserve unknown fields, typed dates, other collection members and original manifest name");
    BLBinder *reopen=BLReadScrivener(out,NULL,&error);
    BLPart *q=[reopen section:p.uid];
    check([p.data[@"keywords"] isEqual:q.data[@"keywords"]] && [p.data[@"collection"] isEqual:q.data[@"collection"]] &&
          [p.data[@"metadata"] isEqual:q.data[@"metadata"]],@"Reopen keywords, collections, native and local fields");
    put(out,name,[text stringByReplacingOccurrencesOfString:@"Jane &amp; Jill" withString:@"Dana"]);
    q=[BLReadScrivener(out,NULL,&error) section:p.uid];
    check([q.data[@"metadata"] isEqual:@"Viewpoint  Dana\nDate  2025"],@"External native changes supersede local overrides");
    puts("Scrivener metadata checks passed.");
}
int main(int argc,const char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSURL *root=[NSURL fileURLWithPath:@(argv[1]) isDirectory:YES];
        localProject(root);
        projectFields(root);
        for (int i=2;i<argc;i++) verifyFixture(root,[NSURL fileURLWithPath:@(argv[i]) isDirectory:YES]);
        puts("Scrivener package creation, round trips, backups, conflict detection and preservation checks passed.");
    }
    return 0;
}

