// These display seams retain the AppKit fields and layout but skip the sheet
// animation, so no windows, credentials, indexing or user records are touched.
@interface BLCalendarFixture : BLDraftCalendar
@end
@implementation BLCalendarFixture
- (void)show:(NSWindow *)window completion:(void (^)(id))handler { (void)window;self.completion=handler; }
- (void)accept:(id)value { self.result=value; }
@end
@interface BLQueryFixture : BLVisualQuery
@end
@implementation BLQueryFixture
- (void)show:(NSWindow *)window completion:(void (^)(id))handler { (void)window;self.completion=handler; }
@end
@interface BLGroupsFixture : BLGroupedResults
@end
@implementation BLGroupsFixture
- (void)show:(NSWindow *)window completion:(void (^)(id))handler { (void)window;self.completion=handler; }
@end
@interface BLLibraryFixture : BLController
@property (strong) NSDictionary *lastRequest;
@end
@implementation BLLibraryFixture
- (BOOL)libraryEdit:(NSDictionary *)query { self.lastRequest=query;return YES; }
- (void)finishList:(uint64_t)entry hasEntries:(BOOL)hasEntries { (void)entry;(void)hasEntries; }
@end
#import "library10.inc"
static void testLibraryNine(BLController *parent) {
    testLibraryUndo();
    NSFileManager *fm=NSFileManager.defaultManager;
    NSString *dir=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    check([fm createDirectoryAtPath:dir withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:NULL],@"Create isolated library directory");
    BLLibraryFixture *c=[BLLibraryFixture new];
    c.libraryDirectory=dir;c.libraryPreferences=[NSMutableDictionary new];
    c.browser=[[BLBrowser alloc]initWithTarget:c];c.editingID=18;
    BLListEntry *a=[BLListEntry new],*b=[BLListEntry new],*d=[BLListEntry new];a.entryID=12;b.entryID=18;d.entryID=23;
    a.folder=@"Draft";b.folder=@"Books/Part 1";d.folder=@"Drafts";
    a.organization=@{@"inbox":@YES};b.organization=@{@"aliases":@[@"Draft/Notes"],@"archived":@YES};
    c.rows=[@[a,b,d] mutableCopy];c.browser.folderPath=@"Draft";
    check([c.libraryVisibleRows isEqual:@[a,b]],@"Aliases respect recursive folder boundaries");
    c.browser.rows=@[a,b];
    check([c removeAliasSelection:@[@18]] && [c.lastRequest[@"action"] isEqual:@"unalias"] && [c.lastRequest[@"value"] isEqual:@"Draft/Notes"],@"Deleting an alias targets only the shortcut");
    [c storeFolder:@"Draft" setting:@"note" value:@"Keep this private"];
    [c initializeLibraryRecord];
    check(!c.lastRequest[@"tags"] && [c.lastRequest[@"value"] isEqual:@"Draft"],@"New file inherits its folder only");
    [c sortFolder:@"Draft" move:@"top" keys:@[@18]];
    check(c.libraryVisibleRows.count==2 && [c.browser.folderRanks[@18] isEqual:@0] && [c.browser.folderNote isEqual:@"Keep this private"],@"Per-folder custom order and private note");
    c.browser.folderPath=@"";c.browser.special=@"Archived";check([c.libraryVisibleRows isEqual:@[b]],@"Read-only archive filter");
    c.browser.special=@"Inbox";check([c.libraryVisibleRows isEqual:@[a]],@"Unsorted inbox filter");
    c.browser.special=@"";c.libraryImportFormat=@"docx"; [c initializeLibraryRecord];
    check([c.lastRequest[@"format"] isEqual:@"docx"],@"Import provenance");
    [c.libraryUndo undo];
    check(!c.libraryPreferences[@"folders"][@"Draft"][@"order"],@"Undo manual folder order");
    [c.libraryUndo redo];
    check([c.libraryPreferences[@"folders"][@"Draft"][@"order"][0] isEqual:@18],@"Redo manual folder order");
    NSMenu *menu=[c libraryMenu];
    check(![menu itemWithTitle:@"Manage tags"] && ![menu itemWithTitle:@"Save current search…"] &&
        ![menu itemWithTitle:@"Recent searches"],@"Finder only offers live searches and folder organization");
    c.libraryPreferences[@"activity"]=@[@{@"event":@"expired",@"at":@0}];[c logLibraryEvent:@"restore" files:@[@12]];
    NSDictionary *logged=[c.libraryPreferences[@"activity"] firstObject];
    check([c.libraryPreferences[@"activity"] count]==1 && [logged[@"ids"] isEqual:@[@12]] && logged.count==3,@"Activity expires old entries and saves only operation, IDs and timestamp");
    c.libraryPreferences[@"activityDays"]=@0;[c logLibraryEvent:@"move" files:@[@18]];
    check(![c.libraryPreferences[@"activity"] count],@"Zero retention turns off activity");
    BLGroupsFixture *groups=[[BLGroupsFixture alloc]initWithTitle:@"Groups" parent:parent.window width:490 height:380];
    [groups display:@{@"June":@[@[@"May",@"12"]],@"July":@[@[@"June",@"18"]]} title:@"Results" window:parent.window pick:nil];
    NSButton *groupButton=[NSButton new];groupButton.tag=0;[groups toggleGroup:groupButton];
    check(groups.collapsed.count==1 && groups.scroll.documentView.subviews.count==3,@"Collapse one group independently");
    [groups toggleGroup:groupButton];check(groups.scroll.documentView.subviews.count==4,@"Reopen group");
    BLCalendarFixture *calendar=[[BLCalendarFixture alloc]initWithTitle:@"Dates" parent:parent.window width:408 height:400];
    [calendar display:@[@{@"id":@12,@"times":@[@1700000000,@1700000000]}] range:NO window:parent.window pick:nil];
    check(calendar.days.count==1 && [calendar.days.allValues.firstObject count]==1 && calendar.grid.subviews.count>=35,@"Calendar deduplicates saved changes per day and lays out ticked days");
    NSButton *day=[NSButton new];day.identifier=calendar.days.allKeys.firstObject;[calendar selectDay:day];
    check([calendar.result[1][0][@"id"] isEqual:@12],@"Selecting a marked day returns its files");
    calendar.range=YES;day.identifier=@"2026-06-27";[calendar selectDay:day];day.identifier=@"2026-06-01";[calendar selectDay:day];
    check([calendar.result isEqual:@[@"2026-06-01",@"2026-06-27"]],@"Reverse range selection normalizes both inclusive days");
    BLQueryFixture *builder=[[BLQueryFixture alloc]initWithTitle:@"Query" parent:parent.window width:500 height:380];
    [builder display:parent.window count:^NSNumber *(NSString *query){return @([query containsString:@"blue"] ? 4 : 2);} search:nil];
    [builder.terms[0] setStringValue:@"blue"];[builder.terms[1] setStringValue:@"red"];[builder.terms[2] setStringValue:@"-green"];[builder refresh];
    check([builder.built isEqual:@"(blue OR red) AND (-green)"] && [[builder.counts[0] stringValue] containsString:@"4"] &&
          [[builder.counts[2] stringValue] containsString:@"2"],@"Nested search builder displays group and global counts");
    NSArray *passages=[c libraryPassages:@{@"kind":@"Document",@"title":@"Test",@"body":@"# Spring\nSea spray.\n## Winter\nSEA seahorse, sea."} metadata:NO];
    check([c passageMatches:passages term:@"sea" mode:@"concordance"].count==3,@"Concordance excludes embedded word substrings");
    check([c passageMatches:passages term:@"sea" mode:@"map"].count==4,@"Phrase map keeps every occurrence");
    NSArray *paragraphs=[c passageMatches:passages term:@"sea" mode:@"headings"];
    check(paragraphs.count==2 && [paragraphs[1][@"heading"] isEqual:@"## Winter"],@"Heading and paragraph ordering");
    BLBinder *binder=[BLBinder starter];BLPart *part=[BLPart named:@"Secret" folder:NO];part.data[@"exclude"]=@YES;part.data[@"body"]=@"not for publication";[binder.draft append:part];
    NSArray *excluded=[c passageMatches:[c libraryPassages:@{@"kind":@"Manuscript",@"archive":binder.encoded} metadata:NO] term:@"publication" mode:@"excluded"];
    check(excluded.count==1 && [excluded.firstObject[@"path"] isEqual:part.uid] && [part.data[@"exclude"] boolValue],@"Excluded scene remains excluded and addressable");
    BLWritingView *view=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
    [view loadBody:@"Private material\nFigure 1  Blue hills" archive:@""];
    [view.textStorage addAttribute:@"BLImageDescription" value:@"A dark forest" range:NSMakeRange(0,1)];
    [view.textStorage addAttribute:@"BLFigureReference" value:@"fid" range:[view.string rangeOfString:@"Figure 1"]];
    NSString *encoded=[view encodedDocument:NULL];
    NSArray *media=[c libraryPassages:@{@"kind":@"Document",@"archive":encoded,@"body":view.string} metadata:YES];
    check([c passageMatches:media term:@"forest" mode:@"media"].count==1 && [c passageMatches:media term:@"hills" mode:@"media"].count==1,@"Rich description and figure-caption metadata");
    NSArray *branch=[c outlineBranch:@"Act one\n Opening\n  Child\n Another\nAct two" cursor:0];
    check(branch.count==4 && [branch[2][1] isEqual:@3],@"Promote only the selected outline branch");
    NSString *now=@"Winter\nIsland\nSea\nSea\nSpring";
    NSString *before=@"Island\nWinter\nSea";
    NSString *changed=[c changedPassagesIn:now earlier:before query:@"sEa"].string;
    check([changed containsString:@"Sea"] && ![changed containsString:@"Spring"] && ![c changedPassagesIn:now earlier:before query:@"Island"].length &&
        ![c changedPassagesIn:now earlier:now query:@""].length,@"Passage search accounts for repeated lines, movement, unchanged versions and a case-insensitive filter");
    c.libraryPreferences[@"prompts"]=@[@"First",@"Second",@"Third"];
    [c retirePrompt:@"Second"];[c retirePrompt:@"Second"];
    check([c.libraryPreferences[@"prompts"] isEqual:@[@"First",@"Third"]],@"Drawing a prompt retires just that prompt");
    c.libraryPreferences[@"templates"]=@{@"Letter":@"Personalized",@"New":@"Untouched"};
    [c resetWritingTemplate:@"Letter"];
    check([c.libraryPreferences[@"templates"] isEqual:@{@"New":@"Untouched"}],@"Reset only one template override");
    check([c earlierAnniversary:@"2024-02-29" today:@"2028-02-29"] && ![c earlierAnniversary:@"2026-02-01" today:@"2026-02-01"] &&
          ![c earlierAnniversary:@"2025-02-28" today:@"2028-02-29"] && ![c earlierAnniversary:@"2029-12-28" today:@"2028-12-28"],@"Only the same day in previous years contributes to reflection");
    NSString *template=@"{{author}} / {{title}} / {{author}}";
    check([[c templateFields:template] isEqual:@[@"author",@"title"]] && [[c fillTemplate:template values:@{@"author":@"Eva",@"title":@"One"}] isEqual:@"Eva / One / Eva"],@"Template asks once and fills duplicates");
    NSDateFormatter *format=[NSDateFormatter new];format.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];format.dateFormat=@"yyyy-MM-dd";
    NSArray *series=[c seriesStarting:[format dateFromString:@"2026-01-04"] days:7 first:2 skip:YES pattern:@"Draft {date}"];
    check(series.count==5 && [series.firstObject[@"title"] isEqual:@"Draft 2026-01-05"] && [series.lastObject[@"date"] isEqual:@"2026-01-09"],@"Configurable week start and weekend exclusion");
    BLPlanningPanel *panel=[[BLPlanningPanel alloc]initWithParent:parent.window title:@"Variants" keys:@[@"openingA",@"openingB"] labels:@[@"A",@"B"] values:@{@"openingA":@"Start"}];
    __block NSDictionary *stored=nil;panel.store=^BOOL(NSDictionary *fields){stored=fields;return YES;};
    panel.views[@"openingB"].string=@"Alternate";[panel textDidChange:[NSNotification notificationWithName:NSTextDidChangeNotification object:panel.views[@"openingB"]]];check([panel flush] && [stored[@"openingA"] isEqual:@"Start"] && [stored[@"openingB"] isEqual:@"Alternate"],@"Side-by-side variants persist both alternatives");
    NSDictionary *source=@{@"title":@"Private",@"folder":@"Draft/One",@"id":@8,@"tags":@[@"sensitive"]},*other=@{@"title":@"Omitted",@"id":@11,@"folder":@"Drafts"};
    NSArray *allowed=[c indexRecords:@[source,other] settings:@{@"folders":@"Draft",@"title":@YES}];
    check(allowed.count==1 && !allowed[0][@"tags"] && [allowed[0][@"title"] isEqual:@"Private"],@"Explicit Spotlight root and field allowlist without posting to Spotlight");
    NSDictionary *diff=[c archiveDifference:@[source] right:@[source,other]];
    check([diff[@"rows"] count]==1 && [diff[@"size"] integerValue]>0,@"Estimate unique archive storage");
    check([c libraryProblems:@[@{@"body":@"breathless://file/44",@"title":@"A",@"id":@6,@"kind":@"Document"},
        @{@"id":@8,@"kind":@"Manuscript",@"archive":@"{broken"}]].count==2,@"Detect missing links and broken manuscripts");
    NSDictionary *writing=[c shareableWritingDefaults:@{@"font":@"Palatino",@"paper":@"A4",@"size":@12,@"header":@"secret"}];
    check(writing.count==3 && [writing[@"paper"] isEqual:@"A4"] && !writing[@"header"],@"Writing preferences exclude private headers");
    c.libraryPreferences[@"commands-0"]=@{@"⌘X":@"Cut",@"⌘1":@"Workspace  ›  secret",@"⌘2":@"File  ›  Recent searches  ›  secret  ›  Search",@"⌘3":@"File  ›  Move to Folder  ›  secret"};c.libraryPreferences[@"layouts-0-100x200"]=@{@"secret":@{@"zoom":@2,@"path":@"secret"}};
    c.libraryPreferences[@"export-8"]=@"/private/secret/example.docx";
    check([[c.rememberedLocations allKeys] containsObject:@"/private/secret"],@"Remember only known destinations");
    check(![c.shareablePreferences.description containsString:@"secret"] && [c.shareablePreferences.description containsString:@"zoom"] && [c.shareablePreferences.description containsString:@"Cut"],@"Sanitize private names and paths from keyboard and geometry export");
    c.libraryPreferences[@"cacheMiB"]=@4;check(c.libraryCacheLimit==4*1024*1024,@"Cache budget in MiB");
    [view choosePaper:@"A4"];view.paperMargins=NSEdgeInsetsMake(50,60,70,80);
    NSString *example=[c layoutExample:view];BLWritingView *sample=[[BLWritingView alloc]initWithFrame:view.frame];
    check([sample loadBody:@"" archive:example] && ![sample.string containsString:@"Private"] && [sample.paperName isEqual:@"A4"] && fabs(sample.paperMargins.left-60)<1,@"Synthetic example copies layout only");
    c.inEntry=YES;[c stageLibraryDraft:@"First"];[c stageLibraryDraft:@"Latest"];dispatch_sync(c.draftWriter,^{});
    NSString *saved=c.draftFile;
    check([[NSString stringWithContentsOfFile:saved encoding:NSUTF8StringEncoding error:NULL] isEqual:@"Latest"],@"Latest unsaved draft survives an interruption");
    [c retireLibraryDraft];dispatch_sync(c.draftWriter,^{});check(![fm fileExistsAtPath:saved],@"Commit retires its own safety copy");
    NSURL *package=[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:@"Document.rtfd"]];
    check([fm createDirectoryAtURL:package withIntermediateDirectories:NO attributes:nil error:NULL],@"Create RTFD fixture");
    NSData *image=[@"Fixture" dataUsingEncoding:NSUTF8StringEncoding];
    [image writeToURL:[package URLByAppendingPathComponent:@"image.png"] atomically:YES];
    NSProgress *progress=[NSProgress progressWithTotalUnitCount:-1];NSThread.currentThread.threadDictionary[BLImportTrackingKey]=progress;
    NSFileWrapper *wrapper=[c readRTFD:package depth:0 error:NULL];check(wrapper && progress.completedUnitCount==(int64_t)image.length,@"RTFD counts member bytes");
    NSArray *attachments=[c archiveMembers:@{@"kind":@"Document",@"archive":[wrapper.serializedRepresentation base64EncodedStringWithOptions:0]}];
    check(attachments.count==1 && [attachments[0][1] isEqual:image],@"Read one attachment without extracting other files");
    [progress cancel];check(![c readRTFD:package depth:0 error:NULL],@"Canceled RTFD discards partial members");[NSThread.currentThread.threadDictionary removeObjectForKey:BLImportTrackingKey];
    check([fm removeItemAtPath:dir error:NULL],@"Clean isolated organizer directory");
    puts("Library organizer, searches, writing tools, safety copies and maintenance passed.");
}
