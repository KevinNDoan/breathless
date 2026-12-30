// Research ledgers and attachments remain local to the binder. External
// reference URLs are resolved from user-selected bookmarks kept outside
// the portable manuscript, with no automatic reads on open.
static NSArray *evidenceRows(BLPart *part) {
    NSArray *rows=bookReadJSON(part.data[@"evidence"],NSArray.class);
    for (id row in rows) {
        if (![row isKindOfClass:NSDictionary.class]) return nil;
        for (NSString *field in @[@"claim",@"finding",@"passage",@"page"]) if (![row[field] isKindOfClass:NSString.class]) return nil;
    }
    return rows;
}
static NSString *reliabilityLabel(BLPart *part) {
    return @{@"1":@"Primary evidence",@"2":@"Commentary",@"3":@"Unverified"}[part.data[@"reliability"] ?: @"3"] ?: @"Unverified";
}
static NSArray *expiredRights(NSArray<BLPart *> *sources,NSString *publication) {
    NSMutableArray *expired=[NSMutableArray array];
    for (BLPart *p in sources) if ([p.data[@"expires"] length] && [p.data[@"expires"] compare:publication]==NSOrderedAscending) [expired addObject:p];
    return expired;
}
static BOOL writeBookFolder(NSDictionary<NSString *,NSData *> *files,NSURL *target,NSError **error) {
    if (!target.fileURL || !files.count) return NO;
    NSFileManager *manager=NSFileManager.defaultManager;
    NSURL *staging=[target.URLByDeletingLastPathComponent URLByAppendingPathComponent:[@".breathless-" stringByAppendingString:NSUUID.UUID.UUIDString] isDirectory:YES];
    if (![manager createDirectoryAtURL:staging withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    BOOL success=NO;
    @try {
        for (NSString *path in files) {
            if ([path hasPrefix:@"."] || ![path.lastPathComponent isEqual:path] || [path containsString:@":"] || !path.length || [path containsString:@"\\"]) return NO;
            NSURL *member=[staging URLByAppendingPathComponent:path];
            if (![files[path] writeToURL:member options:NSDataWritingWithoutOverwriting error:error]) return NO;
        }
        if (renamex_np(staging.fileSystemRepresentation,target.fileSystemRepresentation,RENAME_EXCL)) {
            if (error) *error=[NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
            return NO;
        }
        success=YES; return YES;
    } @finally { if (!success) [manager removeItemAtURL:staging error:NULL]; }
}
static NSDictionary *packetMembers(NSArray *cells) {
    NSMutableDictionary *files=[NSMutableDictionary dictionary]; NSMutableString *citations=[NSMutableString string];
    NSUInteger n=0;
    for (NSArray *cell in cells) {
        BLPart *p=cell[0]; NSDictionary *row=cell[1]; n++;
        NSString *prefix=[NSString stringWithFormat:@"%03lu",n];
        [citations appendFormat:@"%@   %@   ·   %@\n%@\n%@\n%@\n%@\nPage %@\n%@\n\n",prefix,p.title,reliabilityLabel(p),
            p.data[@"citation"] ?: p.data[@"sourceAddress"] ?: @"",row[@"claim"],row[@"finding"],row[@"passage"],row[@"page"],p.data[@"rights"] ?: @""];
        if ([p.data[@"extension"] isEqual:@"pdf"]) {
            BLPart *copy=BLScanCopy(p,row[@"page"]); if (!copy) return nil;
            files[[prefix stringByAppendingPathExtension:@"pdf"]]=[[NSData alloc] initWithBase64EncodedString:copy.data[@"asset"] options:0];
        } else {
            NSString *passage=[row[@"passage"] length] ? row[@"passage"] : p.body;
            files[[prefix stringByAppendingPathExtension:@"txt"]]=[passage dataUsingEncoding:NSUTF8StringEncoding];
        }
    }
    files[@"Citations.txt"]=[citations dataUsingEncoding:NSUTF8StringEncoding]; return files;
}
static void queueBookFolder(NSWindow *window,NSDictionary<NSString *,NSData *> *files,NSURL *url) {
    if (!BLCheckBookDestination(window,url)) return;
    NSDictionary *snapshot=[[NSDictionary alloc] initWithDictionary:files copyItems:YES];
    BOOL (^write)(NSError **)=^BOOL(NSError **error) { return writeBookFolder(snapshot,url,error); };
    id<BLBookExportHost> host=(id)window.delegate;
    if ([host respondsToSelector:@selector(writeBookDirectory:operation:)]) {
        [host writeBookDirectory:url operation:write];
        return;
    }
    NSError *error=nil;
    if (!write(&error)) BLMessage(window,@"Couldn’t create a new folder",error.localizedDescription ?: @"Choose a fresh name and verify file names.");
    else BLExportReceipt(window,url,nil);
}
- (void)exportBookFolder:(NSDictionary *)files title:(NSString *)title {
    if (!files.count) { BLMessage(self.window,@"Couldn’t assemble the files",@"Check the selected sources and page numbers."); return; }
    NSSavePanel *panel=NSSavePanel.savePanel; panel.title=@"Create a new folder"; panel.nameFieldStringValue=title;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
        if (answer!=NSModalResponseOK) return;
        queueBookFolder(self.window,files,panel.URL);
    }];
}
- (void)addResearchWork:(NSMenu *)menu {
    [self addWritingGroup:@"Evidence & Rights" menu:menu prefix:@"source:" rows:@[
        @[@"details",@"Source, Reliability & Rights…",@"edit"],@[@"web",@"View Saved Article…"],
        @[@"pages",@"Make Scan Working Copy…",@"edit"],@[@"pin",@"Use Image as Places Map…"],@[],
        @[@"claim",@"Attach Evidence to Claim…",@"edit"],@[@"matrix",@"Research Matrix…"],
        @[@"permissions",@"Review Expiring Permissions…"],@[@"packet",@"Export Evidence Packet…"],@[],
        @[@"reference",@"Reference Another Manuscript…",@"edit"],@[@"linked",@"Open Read-Only References…"]]];
    [self addWritingGroup:@"Interview Tools" menu:menu prefix:@"cue:" rows:@[
        @[@"import",@"Import WebVTT…",@"edit"],@[@"new",@"Add Interview Passage…",@"edit"],
        @[@"edit",@"Edit or Tag Passages…",@"edit"],@[@"quotes",@"Export Selected Quotations…"],@[@"export",@"Export WebVTT…"],@[],
        @[@"wave",@"Waveform & Sentence Loop…"],@[@"stop",@"Stop Loop"]]];
}
- (NSArray<BLPart *> *)researchItems {
    NSMutableArray *items=[NSMutableArray array];
    for (BLPart *p in [self.binder group:@"research"].subtree) if (!p.folder && !p.discarded) [items addObject:p];
    return items;
}
- (NSArray *)confidentialSources:(NSAttributedString *)text part:(BLPart *)scene {
    NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet];
    if ([scene.data[@"confidential"] boolValue]) [names addObject:scene.title];
    [text enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0,text.length) options:0 usingBlock:^(id link,NSRange r,BOOL *stop) {
        (void)r; (void)stop;
        NSURL *url=[self sourceURL:link];
        BLPart *p=url ? [self.binder section:url.pathComponents[1]] : nil;
        if ([p.data[@"confidential"] boolValue]) [names addObject:p.title];
    }];
    for (BLPart *p in self.researchItems) if ([p.data[@"confidential"] boolValue]) {
        NSMutableArray *quotes=[NSMutableArray array];
        for (NSDictionary *c in storedCues(p)) [quotes addObject:c[@"text"]];
        for (NSDictionary *c in evidenceRows(p)) [quotes addObject:c[@"passage"]];
        for (NSString *q in quotes) if (q.length && [text.string localizedCaseInsensitiveContainsString:q]) { [names addObject:p.title]; break; }
    }
    return names.array;
}
- (NSArray *)matrixCells {
    NSMutableArray *cells=[NSMutableArray array];
    for (BLPart *p in self.researchItems) for (NSDictionary *row in evidenceRows(p)) [cells addObject:@[p,row]];
    [cells sortUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){
        NSComparisonResult result=[a[1][@"claim"] localizedCaseInsensitiveCompare:b[1][@"claim"]];
        return result==NSOrderedSame ? [[a[0] title] localizedStandardCompare:[b[0] title]] : result;
    }];
    return cells;
}
- (void)recordEvidence:(BLPart *)p existing:(NSDictionary *)row {
    if (self.readOnly) return;
    NSDictionary *source=row ?: @{@"page":[p.data[@"extension"] isEqual:@"pdf"] ? @(MAX(1,(NSInteger)BLMaterialPosition(self.asset))).stringValue : @"",
        @"passage":self.activeWriting.selectedRange.length ? [self.activeWriting.string substringWithRange:self.activeWriting.selectedRange] : @""};
    NSArray *fields=storyFields(source,@[@[@"claim",@"Claim shared across sources"],@[@"finding",@"What this source says"],
        @[@"passage",@"Supporting passage"],@[@"page",@"Page number or PDF pages separated by commas"],@[@"remove",@"Remove this record",@YES]]);
    BLProjectForm(self.window,@"Evidence for a claim",fields,@"Save",^(NSDictionary *v){
        NSMutableArray *rows=[evidenceRows(p) mutableCopy] ?: [NSMutableArray array];
        if (row) [rows removeObject:row];
        if (![v[@"remove"] boolValue]) {
            if (![v[@"claim"] length] || ![v[@"finding"] length] || ([p.data[@"extension"] isEqual:@"pdf"] && !BLScanCopy(p,v[@"page"]))) {
                BLMessage(self.window,@"Check the evidence",@"Supply a claim, a finding and valid pages for a PDF source."); return;
            }
            [rows addObject:@{@"claim":v[@"claim"],@"finding":v[@"finding"],@"page":v[@"page"],@"passage":v[@"passage"]}];
        }
        p.data[@"evidence"]=bookJSON(rows); [self notice];
    });
}
- (void)reviewEvidencePacket:(NSArray *)selected {
    NSDictionary *files=packetMembers(selected);
    if (!files.count) { BLMessage(self.window,@"Couldn’t assemble the files",@"Check the selected sources and page numbers."); return; }
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    BLReportLine(out,@"Citations.txt",[[NSString alloc] initWithData:files[@"Citations.txt"] encoding:NSUTF8StringEncoding],nil);
    NSUInteger index=0;
    for (NSArray *cell in selected) {
        BLPart *source=cell[0];
        NSDictionary *row=cell[1];
        BOOL pdf=[source.data[@"extension"] isEqual:@"pdf"];
        NSString *file=[NSString stringWithFormat:@"%03lu.%@",index+1,pdf ? @"pdf" : @"txt"];
        NSString *detail=pdf ? [NSString stringWithFormat:@"PDF pages %@ can retain annotations and identifying metadata.",row[@"page"]] :
            [NSString stringWithFormat:@"%@\n%@",[row[@"passage"] length] ? @"Plain text passage" : @"Entire source text",
                [[NSString alloc] initWithData:files[file] encoding:NSUTF8StringEncoding]];
        BLReportLine(out,[NSString stringWithFormat:@"%@    ·    %@",file,source.title],detail,[NSString stringWithFormat:@"source-%lu",index++]);
    }
    BLProjectReport(self.window,@"Evidence packet proof",@"Select a file to inspect its source. Other assets and research notes are excluded.",@[out],@"Create Folder…",nil,^(NSString *key){
        if ([key isEqual:@"accept"]) { [self exportBookFolder:files title:@"Evidence packet"]; return; }
        if (![key hasPrefix:@"source-"]) return;
        NSUInteger i=[[key substringFromIndex:7] integerValue];
        if (i>=selected.count) return;
        BLPart *p=selected[i][0];
        [self goToPart:p.uid offset:0]; BLSeekMaterial(self.asset,[selected[i][1][@"page"] doubleValue]);
    });
}
- (void)researchMatrix:(BOOL)packet {
    NSArray *cells=self.matrixCells;
    if (!cells.count) { BLMessage(self.window,@"No evidence attached",@"Select a research item and attach evidence to a named claim."); return; }
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *cell in cells) {
        BLPart *p=cell[0]; NSDictionary *r=cell[1];
        NSString *confidential=[p.data[@"confidential"] boolValue] ? @"Private   ·   " : @"";
        [rows addObject:@[[NSString stringWithFormat:@"%@%@   /   %@",confidential,r[@"claim"],p.title],
            [NSString stringWithFormat:@"%@   ·   %@    %@",reliabilityLabel(p),r[@"finding"],r[@"passage"]]]];
    }
    BLReviewRows(self.window,packet ? @"Evidence packet" : @"Research matrix",packet ? @"Select evidence, source pages and citations to package." : @"Grouped by claim, then source. Choose a record to review.",rows,packet ? @"Continue" : @"Review",packet,^(NSIndexSet *indexes){
        if (!indexes.count) return;
        if (packet) {
            NSArray *selected=[cells objectsAtIndexes:indexes]; NSMutableArray *private=[NSMutableArray array];
            for (NSArray *cell in selected) if ([((BLPart *)cell[0]).data[@"confidential"] boolValue]) [private addObject:[cell[0] title]];
            BLConfirmSourceExport(self.window,@[@{@"restricted":private}],^{ [self reviewEvidencePacket:selected]; }); return;
        }
        BLPart *p=cells[indexes.firstIndex][0]; NSDictionary *row=cells[indexes.firstIndex][1];
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        BLReportLine(out,p.title,p.data[@"citation"],nil); BLReportLine(out,reliabilityLabel(p),p.data[@"assessment"],nil);
        BLReportLine(out,row[@"finding"],row[@"passage"],nil);
        BLProjectReport(self.window,row[@"claim"],row[@"page"],@[out],@"Open Source",self.readOnly ? nil : @"Edit Evidence",^(id key){
            if ([key isEqual:@"alternate"]) [self recordEvidence:p existing:row];
            else if ([key isEqual:@"accept"]) { [self goToPart:p.uid offset:0]; BLSeekMaterial(self.asset,[row[@"page"] doubleValue]); }
        });
    });
}
- (void)mapForPart:(BLPart *)p {
    NSData *data=[p.data[@"asset"] length] ? [[NSData alloc] initWithBase64EncodedString:p.data[@"asset"] options:0] : nil;
    NSImage *image=data ? [[NSImage alloc] initWithData:data] : nil;
    NSMutableArray *places=[NSMutableArray array],*rows=[NSMutableArray array];
    for (BLPart *place in [self.binder group:@"places"].subtree) if (!place.folder && !place.asset) {
        [places addObject:place]; [rows addObject:@[place.title,place.data[@"synopsis"] ?: @""]];
    }
    if (!image.valid || !places.count) { BLMessage(self.window,@"Choose a map image",@"Import an image in Research and create at least one place under Places."); return; }
    CGFloat w=MIN(900,NSWidth(self.window.frame)-24),h=MIN(660,NSHeight(self.window.frame)-70);
    BLMapPanel *panel=[[BLMapPanel alloc] initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.title=@"Select a pin to open the place. Click an empty spot to place or move a pin.";
    BLPlacesMap *map=[[BLPlacesMap alloc] initWithFrame:NSMakeRect(10,50,w-20,h-60)]; map.image=image; map.imageID=p.uid; map.places=places;
    [panel.contentView addSubview:map];
    NSButton *done=BLActionButton(@"Done",panel,@selector(cancelOperation:),YES); done.frame=NSMakeRect(w-100,9,85,31); [panel.contentView addSubview:done];
    __block BLPart *selected=nil; __block NSPoint point;
    __weak NSWindow *weak=panel;
    map.selection=^(BLPart *place,NSPoint location) {
        selected=place; point=location; [weak.sheetParent endSheet:weak returnCode:NSModalResponseOK];
    };
    [self.window beginSheet:panel completionHandler:^(NSModalResponse answer){
        if (answer!=NSModalResponseOK) return;
        if (selected) [self goToPart:selected.uid offset:0];
        else if (!self.readOnly) BLReviewRows(self.window,@"Place a pin",@"Select a record. Its previous pin will move here.",rows,@"Pin",NO,^(NSIndexSet *idx) {
            if (!idx.count) return;
            BLPart *place=places[idx.firstIndex]; place.data[@"pinMap"]=p.uid;
            place.data[@"pinX"]=@(point.x).stringValue; place.data[@"pinY"]=@(point.y).stringValue;
            [self notice]; [self mapForPart:p];
        });
    }];
}
- (void)referenceManuscript:(BOOL)attach {
    if (attach) {
        if (self.readOnly) return;
        NSOpenPanel *panel=NSOpenPanel.openPanel; panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"manuscript"]];
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
            if (result!=NSModalResponseOK) return;
            BLBinder *book=[BLBinder decode:[NSString stringWithContentsOfURL:panel.URL encoding:NSUTF8StringEncoding error:NULL]];
            NSData *bookmark=[panel.URL bookmarkDataWithOptions:NSURLBookmarkCreationMinimalBookmark includingResourceValuesForKeys:nil relativeToURL:nil error:NULL];
            if (!book || !bookmark) { BLMessage(self.window,@"Can’t reference that project",@"Select a readable manuscript backup."); return; }
            NSString *key=NSUUID.UUID.UUIDString;
            [NSUserDefaults.standardUserDefaults setObject:bookmark forKey:[@"BLReference." stringByAppendingString:key]];
            self.binder.options[[@"sourceBook." stringByAppendingString:key]]=panel.URL.lastPathComponent;
            [self notice]; [self referenceManuscript:NO];
        }]; return;
    }
    NSMutableArray *rows=[NSMutableArray array],*items=[NSMutableArray array];
    for (NSString *key in self.binder.options) if ([key hasPrefix:@"sourceBook."]) {
        NSData *mark=[NSUserDefaults.standardUserDefaults dataForKey:[@"BLReference." stringByAppendingString:[key substringFromIndex:11]]];
        if (!mark) continue;
        NSURL *url=[NSURL URLByResolvingBookmarkData:mark options:NSURLBookmarkResolutionWithoutUI|NSURLBookmarkResolutionWithoutMounting relativeToURL:nil bookmarkDataIsStale:NULL error:NULL];
        if (!url.isFileURL) continue;
        BLBinder *external=[BLBinder decode:[NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:NULL]];
        for (BLPart *p in [external group:@"research"].subtree) if (!p.folder) {
            [rows addObject:@[p.title,url.lastPathComponent]]; [items addObject:p];
        }
    }
    if (!rows.count) { BLMessage(self.window,@"No available references",@"Connect a local .manuscript backup containing research."); return; }
    BLReviewRows(self.window,@"Read-only research",@"The original manuscript is never edited.",rows,@"Read",NO,^(NSIndexSet *indexes) {
        if (!indexes.count) return;
        BLPart *p=items[indexes.firstIndex]; NSMutableAttributedString *out=[NSMutableAttributedString new];
        BLReportLine(out,p.title,p.data[@"citation"],nil); BLReportLine(out,p.data[@"synopsis"] ?: @"",p.body,nil); BLReportLine(out,@"Notes",p.data[@"notes"],nil);
        BLProjectReport(self.window,@"Read-only reference",@"Copy to Research for a private, editable version.",@[out],self.readOnly ? nil : @"Make Private Copy",nil,^(id action){
            if (![action isEqual:@"accept"] || self.readOnly) return;
            BLPart *copy=p.copySection;
            for (NSString *key in copy.data.allKeys) if ([key hasPrefix:@"scriv"]) [copy.data removeObjectForKey:key];
            [self addPart:copy parent:[self.binder group:@"research"]];
        });
    });
}


- (void)evidenceCommand:(NSString *)mode {
    if (![self canNavigate]) return;
    BLPart *p=self.part;
    if ([mode isEqual:@"reference"] || [mode isEqual:@"linked"]) { [self referenceManuscript:[mode isEqual:@"reference"]]; return; }
    if ([mode isEqual:@"matrix"] || [mode isEqual:@"packet"]) { [self researchMatrix:[mode isEqual:@"packet"]]; return; }
    if ([mode isEqual:@"permissions"]) {
        NSDateFormatter *formatter=[NSDateFormatter new]; formatter.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        formatter.dateFormat=@"yyyy-MM-dd";
        BLDatePrompt(self.window,@"Planned publication",@"Check",formatter,today(),^(NSString *date){
            NSMutableAttributedString *out=[NSMutableAttributedString new];
            NSArray *all=self.researchItems,*expired=expiredRights(all,date);
            for (BLPart *item in all) {
                if (![item.data[@"rights"] length] && ![item.data[@"expires"] length]) continue;
                if ([expired containsObject:item]) continue;
                BLReportLine(out,item.title,[NSString stringWithFormat:@"%@    %@",item.data[@"expires"] ?: @"No expiry recorded",item.data[@"rights"] ?: @""],item.uid);
            }
            NSMutableAttributedString *warnings=[NSMutableAttributedString new];
            for (BLPart *item in expired) BLReportLine(warnings,[NSString stringWithFormat:@"Expires before publication   ·   %@",item.title],
                [NSString stringWithFormat:@"%@    %@",item.data[@"expires"],item.data[@"rights"] ?: @""],item.uid);
            [warnings appendAttributedString:out];
            if (!warnings.length) BLReportLine(warnings,@"No permissions recorded",@"Add usage rights to a research source first.",nil);
            BLProjectReport(self.window,@"Permissions review",date,@[warnings],nil,nil,^(id uid){ [self goToPart:uid offset:0]; });
        }); return;
    }
    if (![self.researchItems containsObject:p]) { BLMessage(self.window,@"Choose a source",@"Open an item under Research first."); return; }
    if ([mode isEqual:@"pin"]) { [self mapForPart:p]; return; }
    if ([mode isEqual:@"web"]) {
        if (![p.data[@"webCapture"] length]) { BLMessage(self.window,@"No saved page",@"Import a saved HTML page or web archive first."); return; }
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        BLReportLine(out,p.data[@"sourceAddress"] ?: p.title,p.data[@"captured"],nil);
        BLReportLine(out,p.title,p.data[@"articleBody"] ?: p.body,nil);
        NSURL *address=[NSURL URLWithString:p.data[@"sourceAddress"] ?: @""];
        BOOL valid=address.host.length && [@[@"http",@"https"] containsObject:address.scheme.lowercaseString];
        BLProjectReport(self.window,@"Saved article",@"This local capture remains separate from your edits.",@[out],valid ? @"Open Original" : nil,nil,^(id key){
            if (valid && [key isEqual:@"accept"]) [NSWorkspace.sharedWorkspace openURL:address];
        }); return;
    }
    if (self.readOnly) return;
    if ([mode isEqual:@"claim"]) { [self recordEvidence:p existing:nil]; return; }
    if ([mode isEqual:@"pages"]) {
        if (![p.data[@"extension"] isEqual:@"pdf"]) { BLMessage(self.window,@"Choose a PDF",@"Select the source scan in Research."); return; }
        PDFDocument *pdf=[[PDFDocument alloc] initWithData:[[NSData alloc] initWithBase64EncodedString:p.data[@"asset"] options:0]];
        NSMutableArray *ids=[NSMutableArray array];
        for (NSUInteger i=1;i<=pdf.pageCount;i++) [ids addObject:@(i).stringValue];
        BLTextPromptWithAction(self.window,@"Make scan working copy",@"List pages in the order you want. Omit pages to drop them. Add +90 or -90 to rotate, for example 3+90, 1, 2.",
            [ids componentsJoinedByString:@", "],@"Create Copy",^(NSString *text){
            BLPart *copy=BLScanCopy(p,text);
            if (!copy) { BLMessage(self.window,@"Couldn’t make the copy",@"Choose unique, available pages and quarter-turn rotations on a copyable PDF."); return; }
            [self addPart:copy parent:p.parent];
        }); return;
    }
    BLProjectForm(self.window,@"Source, reliability and rights",storyFields(p.data,@[
        @[@"sourceAddress",@"Source address"],@[@"citation",@"Citation"],@[@"reliability",@"1 Primary evidence · 2 Commentary · 3 Unverified",@"3"],
        @[@"assessment",@"Reliability note"],@[@"rights",@"Usage rights for illustrations and excerpts"],@[@"expires",@"Permission ends",@"YYYY-MM-DD"],
        @[@"confidential",@"Require approval to export quoted material",@YES]]),@"Save",^(NSDictionary *v){
        if (([v[@"reliability"] length] && ![@[@"1",@"2",@"3"] containsObject:v[@"reliability"]]) ||
            ([v[@"expires"] length] && !storyStamp(@{@"storyDate":v[@"expires"]},@{},NULL))) {
            BLMessage(self.window,@"Check source details",@"Use a rating from 1 to 3 and a date in YYYY-MM-DD format."); return;
        }
        saveStoryFields(p.data,v); [self notice]; [self inspectPart];
    });
}

