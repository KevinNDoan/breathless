@interface BLFrozenBookHost : NSObject <BLBookExportHost,NSWindowDelegate>
@property (copy) BOOL (^write)(NSError **error);
@property (strong) NSData *bytes;
@end
@implementation BLFrozenBookHost
- (void)writeLibrarySnapshot:(NSData *)data toURL:(NSURL *)url package:(BOOL)package {
    (void)url; (void)package; self.bytes=data;
}
- (void)writeBookDirectory:(NSURL *)url operation:(BOOL (^)(NSError **error))operation {
    (void)url; self.write=operation;
}
@end

static void checkNarrative(BLManuscriptEditor *book) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Start a blank narrative");
    BLPart *a=book.part,*b=[BLPart named:@"Crossing" folder:NO], *chapter=[BLPart named:@"Outpost" folder:YES];
    [book.binder.draft append:chapter]; [chapter append:b];
    BLPart *ada=[BLPart named:@"Ada" folder:NO],*ivo=[BLPart named:@"Ivo" folder:NO];
    [[book.binder group:@"characters"] append:ada]; [[book.binder group:@"characters"] append:ivo];
    ada.data[@"aliases"]=@"The scout"; ivo.data[[@"relation." stringByAppendingString:ada.uid]]=@"Child of";
    [a.data addEntriesFromDictionary:@{@"title":@"Gate",@"viewpoint":@"Ada",@"promise":@"Where is Lio?;Who knew?",@"thread":@"River",@"tension":@"4",
        @"plotBeat":@"The flood",@"storyDate":@"1942-04-01",@"sceneTime":@"21:30",@"sceneDuration":@"120",@"cast":ada.uid,@"places":@"gate",
        @"depends":@"Ada | Lio is alive",@"whereProps":@"Key with Ada",@"propsChecked":@"1",@"synopsis":@"She arrives."}];
    [b.data addEntriesFromDictionary:@{@"viewpoint":@"Ada",@"clue":@"Where is Lio?",@"resolved":@"Where is Lio?",@"thread":@"Lio",@"tension":@"7",
        @"plotBeat":@"The raft",@"storyDate":@"1942-04-01",@"sceneTime":@"23:29",@"sceneDuration":@"45",@"cast":ada.uid,@"places":@"inn",
        @"learns":@"Ada | Lio is alive",@"memoryDate":@"1928",@"synopsis":@"He returns.",@"spoiler":@"1",@"body":@"He stirs.\nFrom the north.\nFire."}];
    check([[[book commandsForName:@"Project"] itemWithTitle:@"Story Development"].submenu itemWithTitle:@"Plan This Scene…"].enabled,@"Scene menu is reachable");
    check([[book narrativeReport:@"view" options:nil].string containsString:@"Chapter One  →  Outpost"],@"Viewpoint runs span consecutive chapters");
    check([[[book narrativeReport:@"promise" options:nil].string componentsSeparatedByString:@"Unresolved question"] count]==2,@"Only one promise is unresolved");
    check([[book narrativeReport:@"thread" options:nil].string containsString:@"The raft"] && [book exchangeBeat:a destination:b] &&
          [b.data[@"promise"] hasPrefix:@"Where"] && [a.data[@"thread"] isEqual:@"Lio"] && [a.data[@"places"] isEqual:@"gate"],@"Beat moves related links, not setting");
    check([book exchangeBeat:b destination:a],@"Restore beat order");
    check(book.sceneOverlaps.count==1 && [[book narrativeReport:@"time" options:nil].string containsString:@"Flashback to 1928"],@"Overlap and flashback report");
    b.data[@"sceneTime"]=@"23:30"; check(!book.sceneOverlaps.count,@"Adjacent scenes do not overlap");
    NSDictionary *opts=@{@"fantasyMonths":@"Frost=10, Dawn=25",@"fantasyEras":@"Old, New"};
    NSString *display=nil;
    NSNumber *d1=storyStamp(@{@"fictionDate":@"2/1/10/New"},opts,&display);
    NSNumber *d2=storyStamp(@{@"fictionDate":@"2/2/1/New"},opts,NULL);
    check([display containsString:@"10 Frost 2 New"] && d2.integerValue-d1.integerValue==1440 &&
          !storyStamp(@{@"fictionDate":@"2/1/11/New"},opts,NULL),@"Custom month lengths, eras and boundary dates");
    check([[book narrativeReport:@"family" options:nil].string containsString:@"↳  Ivo"] && [[book narrativeReport:@"family" options:nil].string containsString:@"The scout"],@"Family links and aliases");
    check([[book narrativeReport:@"facts" options:nil].string containsString:@"Before the character learns"],@"Detect a fact used before disclosure");
    check([[book narrativeReport:@"edges" options:nil].string containsString:@"Closing      Fire."],@"Expose chapter edges");
    check([[book narrativeReport:@"tension" options:nil].string containsString:@"Orange"] && tensionChart(book.storyScenes,@[@"River",@"Lio"]).TIFFRepresentation.length>0,@"Render two tension traces");
    check([[book narrativeReport:@"handoffs" options:nil].string containsString:@"✓   Props    Key with Ada"],@"Display checklist state and prop location");
    check([[book narrativeReport:@"summary" options:@{@"omit":@YES}].string isEqual:@"She arrives."] &&
          [[book narrativeReport:@"summary" options:nil].string isEqual:@"She arrives.\n\nHe returns."],@"Synopsis preserves order and can omit spoilers");
    BLBinder *copy=[BLBinder decode:book.binder.encoded];
    check([[[copy section:b.uid] data][@"learns"] containsString:@"alive"],@"Preserve story planning on reload");
    puts("Story development, continuity and scene planning passed.");
}

static void checkProduction(BLManuscriptEditor *book) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Start a production manuscript");
    BLPart *a=book.part,*b=[BLPart named:@"Crossing" folder:NO],*c=[BLPart named:@"Inside" folder:NO];
    [a.parent append:b]; lockSceneNumbers(book.storyScenes);
    [a.parent append:c]; [c moveTo:a.parent at:1]; lockSceneNumbers(book.storyScenes);
    check([a.data[@"productionNumber"] isEqual:@"1"] && [b.data[@"productionNumber"] isEqual:@"2"] &&
          [c.data[@"productionNumber"] isEqual:@"1A"] && [sceneSuffix(27) isEqual:@"AA"],@"Lettered production scenes preserve later numbers");
    NSString *line=[@"" stringByPaddingToLength:2077 withString:@"Long enough. " startingAtIndex:0];
    a.data[@"body"]=[NSString stringWithFormat:@"INT. INN - NIGHT\n\nADA\n%@\n\nIVO ^\n%@\n\nLX: Blue\nSFX: Wave\nPROP: Gate\nVFX: Smoke\n[Stage left]",line,line];
    NSArray *blocks=scriptBlocks(book.storyScenes);
    NSArray *pages=productionPages(blocks,NO),*tv=productionPages(blocks,YES);
    check(pages.count>=2 && [pages[0] containsString:@"IVO"] && [pages[0] containsString:@"(MORE)"] && [pages[1] containsString:@"IVO (CONT’D)"] &&
          [tv[1] containsString:@"ADA (CONTINUED)"],@"Split dual dialogue with per-column continuation markers for both conventions");
    NSMutableArray *updated=pages.mutableCopy; updated[1]=@"Revised page.";
    NSIndexSet *selection=revisedPages(updated,pages);
    NSData *pdf=scriptPDF(updated,selection,@"pink",@"First round");
    CGDataProviderRef source=CGDataProviderCreateWithCFData((__bridge CFDataRef)pdf);
    CGPDFDocumentRef doc=CGPDFDocumentCreateWithProvider(source);
    check(selection.count==1 && selection.firstIndex==1 && doc && CGPDFDocumentGetNumberOfPages(doc)==1,@"Export only the affected script page");
    CGPDFDocumentRelease(doc); CGDataProviderRelease(source);
    NSMutableDictionary *links=[NSMutableDictionary dictionary];
    NSString *report=[book scriptReport:blocks mode:@"breakdown" options:@{} links:links].string;
    for (NSString *text in @[@"INT. INN",@"NIGHT",@"ADA",@"Gate",@"Smoke"]) check([report containsString:text],@"Production breakdown includes locations, timing, actors and props");
    NSString *cues=[book scriptReport:blocks mode:@"cues" options:@{} links:links].string;
    check([cues containsString:@"Blue"] && [cues containsString:@"Wave"] && [cues containsString:@"Stage left"],@"Stage cue report");
    NSDictionary *voices=productionCast(blocks,nil);
    check(voices.count==2 && (AVSpeechSynthesisVoice.speechVoices.count<2 || ![voices[@"ADA"][@"voice"] isEqual:voices[@"IVO"][@"voice"]]),@"Assign separate installed voices when available");
    check(fabs(dialogueSeconds(@"Go now [pause] sit down",120,1.5)-3.5)<.001,@"Dialogue timing uses pace and explicit pauses");
    puts("Production pages, breakdown, revisions, cast and script timing passed.");
}

static void checkPoetry(BLManuscriptEditor *book) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Open poetry draft");
    append(book,@"To sea\nwe go\n\nTo land\n\n\nHome\n");
    [book configureVerse:YES];
    NSParagraphStyle *para=[book.text.textStorage attribute:NSParagraphStyleAttributeName atIndex:2 effectiveRange:NULL];
    check(book.text.layoutManager.showsInvisibleCharacters && para.headIndent>para.firstLineHeadIndent,@"Mark intentional breaks and indent continuations");
    [book configureVerse:NO]; check(!book.text.layoutManager.showsInvisibleCharacters,@"Turn off verse markings");
    check([book canNavigate],@"Commit poem"); BLPart *p=book.part;
    p.data[@"scansion"]=bookJSON(@{@"3":@{@"word":@"sea",@"stress":@"/",@"syllables":@"1"}});
    check([scansion(p).string containsString:@"/ 1"] && ![p.body containsString:@"/ 1"],@"Word stresses are separate from publishable verse");
    NSMutableAttributedString *text=book.text.textStorage.mutableCopy;
    [text addAttribute:NSUnderlineStyleAttributeName value:@1 range:[text.string rangeOfString:@"Home"]];
    BLStanzaBoard *board=[[BLStanzaBoard alloc] initWithContentRect:NSMakeRect(0,0,400,300) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    board.order=[@[@0,@1,@2] mutableCopy]; check([board moveRow:2 to:0],@"Drag stanza to front");
    NSAttributedString *out=rearrangedVerse(text,board.order);
    check([out.string isEqual:@"Home\n\nTo sea\nwe go\n\n\nTo land\n"] && [out attribute:NSUnderlineStyleAttributeName atIndex:1 effectiveRange:NULL],
          @"Original stanza separators and formatting survive the reorder");
    NSFont *other=[NSFont systemFontOfSize:16];
    NSArray *columns=facingVerse(@"One\nTwo\n\nNext",@"Uno\n\nSigue",bookFont(),other);
    check([[[columns[0] string] componentsSeparatedByString:@"\n"] count]==[[[columns[1] string] componentsSeparatedByString:@"\n"] count] &&
          [[columns[1] string] containsString:@"\n\n\nSigue"] && [[columns[1] attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] isEqual:other],@"Bilingual stanzas align with separate typography");
    puts("Poetry, scansion, drag reorder and facing translation passed.");
}

static void checkEvidence(BLManuscriptEditor *book,NSString *dir) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Open research draft");
    BLPart *a=[BLPart named:@"Report" folder:NO],*b=[BLPart named:@"Analysis" folder:NO];
    [[book.binder group:@"research"] append:a]; [[book.binder group:@"research"] append:b];
    a.data[@"reliability"]=@"1"; b.data[@"reliability"]=@"2";
    check([reliabilityLabel(a) isEqual:@"Primary evidence"] && [reliabilityLabel(b) isEqual:@"Commentary"] && [reliabilityLabel(book.part) isEqual:@"Unverified"],@"Reliability levels are distinct");
    a.data[@"expires"]=@"2030-01-01"; b.data[@"expires"]=@"2030-01-02";
    check([expiredRights(book.researchItems,@"2030-01-02") isEqual:@[a]],@"Identify permissions expiring before publication");
    a.data[@"evidence"]=bookJSON(@[@{@"claim":@"Was the mill open?",@"finding":@"Open",@"passage":@"Open all day",@"page":@"2"}]);
    a.data[@"citation"]=@"The mill, page 2";
    b.data[@"evidence"]=bookJSON(@[@{@"claim":@"Was the mill open?",@"finding":@"Closed",@"passage":@"The lock was rusted",@"page":@"6"}]);
    NSArray *cells=book.matrixCells;
    check(cells.count==2 && [cells[0][1][@"claim"] isEqual:cells[1][1][@"claim"]] && ![cells[0][1][@"finding"] isEqual:cells[1][1][@"finding"]],@"Compare conflicting findings under one claim");
    NSDictionary *files=packetMembers(cells);
    NSString *citations=[[NSString alloc] initWithData:files[@"Citations.txt"] encoding:NSUTF8StringEncoding];
    check(files.count==3 && [citations containsString:@"The mill, page 2"] && [citations containsString:@"Open all day"],@"Evidence packet includes passages and citations");
    NSURL *dest=[[NSURL fileURLWithPath:dir] URLByAppendingPathComponent:@"Evidence"];
    check(writeBookFolder(files,dest,NULL) && !writeBookFolder(files,dest,NULL),@"Safely stage a new packet that cannot replace an existing folder");
    check(!writeBookFolder(@{@"../Escape":[NSData data]},[dest URLByAppendingPathExtension:@"unevaluated"],NULL),@"Reject ambiguous support filenames");
    BLFrozenBookHost *host=[BLFrozenBookHost new];
    NSWindow *window=book.window;
    id<NSWindowDelegate> delegate=window.delegate; window.delegate=host;
    NSMutableData *data=[files[@"Citations.txt"] mutableCopy];
    NSMutableDictionary *mutableFiles=[@{@"one.txt":data} mutableCopy];
    NSURL *snapshot=[dest URLByAppendingPathExtension:@"copy"];
    queueBookFolder(window,mutableFiles,snapshot);
    BLWriteBookData(window,data,[snapshot URLByAppendingPathExtension:@"txt"]);
    [mutableFiles removeAllObjects]; data.length=0;
    check(host.write && [host.bytes isEqual:files[@"Citations.txt"]],@"Flat and directory exports capture the original bytes before writing");
    __block BOOL success=NO;
    dispatch_group_t group=dispatch_group_create();
    dispatch_group_async(group,dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{ success=host.write(NULL); });
    check(!dispatch_group_wait(group,dispatch_time(DISPATCH_TIME_NOW,5*NSEC_PER_SEC)) && success &&
        [[NSData dataWithContentsOfURL:[snapshot URLByAppendingPathComponent:@"one.txt"]] isEqual:files[@"Citations.txt"]] &&
        !host.write(NULL),@"Working copy can change while an exclusive directory export runs in the background");
    window.delegate=delegate;
    a.data[@"confidential"]=@"1"; append(book,@"Open all day");
    check([book.sections.lastObject[@"restricted"] isEqual:@[a.title]],@"Named confidential quotations require a decision");
    NSAttributedString *link=[[NSAttributedString alloc] initWithString:@"a short quote" attributes:@{NSLinkAttributeName:[NSURL URLWithString:[NSString stringWithFormat:@"breathless-source://ref/%@/2.00",a.uid]]}];
    check([[book confidentialSources:link part:book.part] isEqual:@[a.title]],@"Protect citations even if the label changes");
    NSString *vtt=@"WEBVTT\r\n\r\n1\r\n00:00.300 --> 00:02.500 align:start\r\n<v Ada>Local line</v>\r\n\r\n00:00:03.200 --> 00:00:04.002\r\nFinal line\r\n";
    NSArray *cues=transcriptCues(vtt); NSMutableDictionary *cue=[cues.firstObject mutableCopy]; cue[@"topic"]=@"Travel";
    NSString *quote=transcriptExport(@[cue],YES);
    check(cues.count==2 && [cue[@"speaker"] isEqual:@"Ada"] && [quote containsString:@"Travel"] && [quote containsString:@"00:00.300"] &&
          [transcriptCues(transcriptExport(cues,NO)) isEqual:cues],@"Round trip WebVTT speaker, ID, cue settings, marks and topic export");
    check(!transcriptCues(@"WEBVTT\n\n00:03.000 --> 00:01.000\nBad") && cueMilliseconds(cueStamp(4643123))==4643123,@"Reject invalid time intervals and preserve milliseconds");
    BLPlacesMap *map=[[BLPlacesMap alloc] initWithFrame:NSMakeRect(0,0,600,400)]; map.image=[[NSImage alloc] initWithSize:NSMakeSize(400,400)];
    a.data[@"pinX"]=@"0.25"; a.data[@"pinY"]=@"0.5";
    check(NSEqualPoints([map pin:a],NSMakePoint(200,200)),@"Map pins retain their image-relative position across letterboxing");
    BLBinder *external=[BLBinder decode:book.binder.encoded]; BLPart *other=[external section:a.uid];
    BLPart *copy=other.copySection; copy.data[@"citation"]=@"Independent";
    check(![copy.uid isEqual:a.uid] && [other.data[@"citation"] isEqual:a.data[@"citation"]],@"Private research copies are independent");
    NSArray *sections=@[@{@"text":[[NSAttributedString alloc] initWithString:@"One two three"]},
        @{@"front":@YES,@"title":@"Abstract",@"text":[[NSAttributedString alloc] initWithString:@"Introduction"]}];
    NSUInteger count=0;
    check(submissionIssues(sections,@{@"limit":@"2",@"front":@"Abstract, Summary",@"allowed":@"docx"},@[@"Draft.pdf"],&count).count==3 &&
        count==3,@"Enforce word, front matter and file extension rules");
    check(!submissionIssues(sections,@{@"limit":@"3",@"front":@"Abstract",@"allowed":@"pdf, rtf"},@[@"Draft.pdf",@"Cover.rtf"],NULL).count &&
        submissionIssues(sections,@{},@[@"Cover.pdf",@"COVER.pdf"],NULL).count,@"Accept eligible packages and detect duplicate names");
    puts("Evidence, source permissions, packet staging, confidentiality, map and transcript checks passed.");
}

static void acceptStoryDialog(ManuscriptWindow *window,NSDictionary *changes) {
    check(window.dialog!=nil,@"A project sheet is active");
    NSDictionary *input=[window.dialog valueForKey:@"fields"];
    for (NSString *key in changes) {
        check(input[key]!=nil,[NSString stringWithFormat:@"Field %@ is available in the sheet",key]);
        if ([changes[key] isKindOfClass:NSNumber.class]) [input[key] setState:[changes[key] boolValue]];
        else [input[key] setStringValue:changes[key]];
    }
    [window.dialog setValue:@"accept" forKey:@"result"]; [window respond:NSModalResponseOK];
}
static void checkStoryDialogs(BLManuscriptEditor *book,ManuscriptWindow *window) {
    check([book loadProject:BLManuscriptEditor.starterProject body:@""],@"Start a project for command tests");
    NSMenu *project=[book commandsForName:@"Project"];
    NSArray *groups=@[@"Story Development",@"Script Production",@"Poetry",@"Evidence & Rights",@"Interview Tools"];
    for (NSString *name in groups) {
        NSMenu *commands=[project itemWithTitle:name].submenu;
        check(commands.numberOfItems>1,@"New manuscript command group exists");
        for (NSMenuItem *item in commands.itemArray)
            if (!item.separatorItem) check(item.identifier.length && item.target==book && item.action==@selector(contextAction:),@"New commands have an owner, identifier and action");
    }
    [book run:@"arc:calendar"]; acceptStoryDialog(window,@{@"fantasyMonths":@"Mist=22, Fire=30",@"fantasyEras":@"Before, After"});
    [book run:@"arc:scene"]; acceptStoryDialog(window,@{@"viewpoint":@"Ana",@"thread":@"Coast",@"fictionDate":@"2/1/19/After",
        @"sceneDuration":@"80",@"tension":@"5",@"spoiler":@YES,@"promise":@"The seal"});
    check([book.part.data[@"viewpoint"] isEqual:@"Ana"] && [book.part.data[@"spoiler"] boolValue] &&
          [[book narrativeReport:@"time" options:nil].string containsString:@"19 Mist 2 After"],@"Calendar and scene forms persist their values");
    [book run:@"arc:handoff"]; acceptStoryDialog(window,@{@"whereCast":@"Ana at home",@"castChecked":@YES});
    check([book.part.data[@"castChecked"] boolValue],@"Handoff checkbox persists");
    for (NSString *cmd in @[@"arc:view",@"arc:thread",@"arc:tension",@"arc:promise",@"arc:facts",@"arc:family",@"arc:time",@"arc:handoffs",@"arc:edges",@"arc:summary"]) {
        [book run:cmd]; check(window.dialog.title.length>0,[@"Show report " stringByAppendingString:cmd]); [window respond:NSModalResponseCancel];
    }
    [book run:@"film:dual"]; acceptStoryDialog(window,@{@"a":@"Ada",@"b":@"Ines",@"lineA":@"Ready?",@"lineB":@"Always."});
    check([book.text.string containsString:@"INES ^"] && [book canNavigate],@"Dual-dialogue form inserts paired Fountain source");
    [book run:@"film:convention"]; acceptStoryDialog(window,@{@"tv":@YES});
    [book run:@"film:revision"]; acceptStoryDialog(window,@{@"name":@"Draft A",@"color":@"Pink"});
    check([book.binder.options[@"tv"] boolValue] && [book.binder.options[@"rounds"] containsString:@"Draft A"],@"Convention and revision settings persist");
    for (NSString *cmd in @[@"film:lock",@"film:pages",@"film:breakdown",@"film:cues",@"film:timing",@"film:read",@"film:changes"]) {
        [book run:cmd]; check(window.dialog.title.length>0,[@"Show report " stringByAppendingString:cmd]); [window respond:NSModalResponseCancel];
    }
    [book run:@"poem:mode"]; check(book.verseOn,@"Open verse mode using its command"); [book run:@"poem:mode"];
    book.text.selectedRange=[book.text.string rangeOfString:@"Ready"];
    [book run:@"poem:annotate"]; acceptStoryDialog(window,@{@"stress":@"/ ×",@"syllables":@"2"});
    check([book.part.data[@"scansion"] containsString:@"Ready"] && window.dialog,@"Annotation sheet opens a scansion proof"); [window respond:NSModalResponseCancel];
    [book run:@"poem:stanzas"]; check([window.dialog isKindOfClass:BLStanzaBoard.class],@"Show draggable stanza board"); [window respond:NSModalResponseCancel];
    [book run:@"submissionPackage"]; acceptStoryDialog(window,@{@"title":@"Story",@"letter":@"Dear editor,|My story.",@"limit":@"1"});
    check([window.dialog.title isEqual:@"Check submission"],@"Review word-limit issues before any output panel"); [window respond:NSModalResponseCancel];
    [book run:@"readerEdition"]; check([window.dialog.title isEqual:@"Reading edition"],@"Offer custom reader credits");
    acceptStoryDialog(window,@{@"title":@"Reader copy"});
    check([window.dialog.title isEqual:@"Review before exporting"],@"Reading edition checks conversion before rendering"); [window respond:NSModalResponseCancel];
    [book run:@"submissionPackage"]; acceptStoryDialog(window,@{@"title":@"Story",@"letter":@"Please read."});
    acceptStoryDialog(window,@{});
    check([window.dialog.title isEqual:@"Review before exporting"],@"Submission preflight follows successful package validation"); [window respond:NSModalResponseCancel];
    [book run:@"film:pages"]; acceptStoryDialog(window,@{});
    check([window.dialog.title isEqual:@"Review before exporting"],@"Script checks formatting losses after reviewing production pages"); [window respond:NSModalResponseCancel];
    BLPart *scene=book.part;
    [book.text.textStorage addAttribute:NSLinkAttributeName value:@"#local" range:NSMakeRange(1,2)];
    [book reviewBookConversion:@"txt" sections:@[@{@"text":book.text.textStorage.copy,@"uid":scene.uid,@"notes":@"not included"}]
        proceed:^{ check(NO,@"Inspection must not write an export"); }];
    [window.dialog setValue:@"item-0" forKey:@"result"]; [window respond:NSModalResponseOK];
    check(book.part==scene && NSEqualRanges(book.text.selectedRange,NSMakeRange(1,2)),@"A conversion warning locates its original source span");
    BLPart *source=[BLPart named:@"Journal" folder:NO]; [book addPart:source parent:[book.binder group:@"research"]];
    [book run:@"source:details"]; acceptStoryDialog(window,@{@"citation":@"Journal 1",@"confidential":@YES,@"reliability":@"1",@"expires":@"2031-01-02"});
    [book run:@"source:claim"]; acceptStoryDialog(window,@{@"claim":@"Door",@"finding":@"Locked",@"passage":@"The door stuck."});
    check([source.data[@"confidential"] boolValue] && book.matrixCells.count==1,@"Source form and evidence record are saved");
    [book run:@"source:matrix"]; check(window.dialog!=nil,@"Research matrix opens"); [window respond:NSModalResponseCancel];
    [book run:@"cue:new"]; acceptStoryDialog(window,@{@"start":@"00:00:01.004",@"end":@"00:00:02.500",@"topic":@"Door",@"speaker":@"Ana",@"text":@"The door stuck."});
    check(storedCues(source).count==1,@"Manual timed passage and topic are saved");
    [book run:@"cue:export"];
    check([window.dialog.title isEqual:@"Include confidential material?"],@"Private interview requires explicit approval");
    acceptStoryDialog(window,@{});
    check([window.dialog.title isEqual:@"Transcript proof"],@"WebVTT proof precedes the file prompt"); [window respond:NSModalResponseCancel];
    [book reviewTranscript:storedCues(source) source:source quotes:YES]; acceptStoryDialog(window,@{});
    check([window.dialog.title isEqual:@"Transcript proof"],@"Quotation proof precedes the file prompt"); [window respond:NSModalResponseCancel];
    [book reviewEvidencePacket:book.matrixCells];
    check([window.dialog.title isEqual:@"Evidence packet proof"],@"Packet inventory is reviewable");
    [window.dialog setValue:@"source-0" forKey:@"result"]; [window respond:NSModalResponseOK];
    check(book.part==source,@"Evidence file opens the original binder item");
    BLPart *attachment=[BLPart named:@"Private source" folder:NO];
    attachment.data[@"confidential"]=@"1";
    attachment.data[@"asset"]=@"YWJj"; attachment.data[@"extension"]=@"bin";
    NSView *material=BLPreviewMaterial(attachment); [window.contentView addSubview:material];
    NSButton *save=[material valueForKey:@"save"]; [save sendAction:save.action to:save.target];
    check([window.dialog.title isEqual:@"Export original research"],@"Research original warns about metadata and confidentiality");
    [window respond:NSModalResponseCancel]; [material removeFromSuperview];
    [book backup:nil];
    check([window.dialog.title isEqual:@"Back Up Manuscript"],@"Manual archive warns about private sources"); [window respond:NSModalResponseCancel];
    __block BOOL continued=NO;
    BLConfirmSourceExport(window,@[@{@"restricted":@[source.title]}],^{ continued=YES; });
    check(!continued && window.dialog,@"Private quotation pauses the export process");
    [window respond:NSModalResponseCancel]; check(!continued,@"Cancel prevents export");
    BLConfirmSourceExport(window,@[@{@"restricted":@[source.title]}],^{ continued=YES; });
    acceptStoryDialog(window,@{}); check(continued,@"Explicit approval resumes export");
    puts("Manuscript menu routing, interactive forms, report sheets and export approval passed.");
}
