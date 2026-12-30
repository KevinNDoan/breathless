- (NSMenu *)scrivenerTools {
    NSMenu *menu=[[NSMenu alloc] initWithTitle:@"Scrivener Tools"]; menu.autoenablesItems=NO;
    BOOL native=[self.book.binder.options[@"scrivPackage"] length]>0;
    for (NSArray *item in @[@[@"identity",@"Project Identity…"],@[@"tree",@"Inspect Package Members…"],
          @[@"fields",@"Inspect and Map Metadata…"],@[@"formats",@"Browse Compile Settings…"],
          @[@"links",@"Review Split and Merge Links…"],@[@"paths",@"Check Filename Conflicts…"],
          @[@"changes",@"Compare Another Project…"],@[@"convert",@"Inspect Legacy Project…"],
          @[@"select",@"Import Selected Branches…"],@[@"sample",@"Create Compatibility Sample…"],
          @[@"receipts",@"Save Receipts…"],@[@"disconnect",@"Disconnect Project…"]]) {
        NSMenuItem *row=[menu addItemWithTitle:item[1] action:@selector(scrivenAction:) keyEquivalent:@""];
        row.identifier=item[0]; row.target=self;
        if ([@[@"changes",@"convert",@"select",@"sample"] containsObject:item[0]]) row.enabled=YES;
        else if ([item[0] isEqual:@"receipts"]) row.enabled=self.scrivLink!=nil || [[NSDictionary dictionaryWithContentsOfURL:self.scrivLinkURL error:NULL][@"receipts"] count]>0;
        else if ([item[0] isEqual:@"disconnect"]) row.enabled=self.scrivLink!=nil;
        else row.enabled=native;
    }
    if (!self.scrivLink && native) [menu addItemWithTitle:@"Browse Scrivener Backups…" action:@selector(browseScrivenerBackups:) keyEquivalent:@""].target=self;
    return menu;
}
- (void)chooseScrivenerCopy:(NSString *)mode {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"scriv"],[UTType typeWithFilenameExtension:@"scrivx"]];
    panel.canChooseDirectories=YES; panel.prompt=@"Inspect";
    uint64_t entry=self.editingID;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse code) {
        if (code!=NSModalResponseOK || self.editingID!=entry) return;
        NSError *error=nil;
        if ([mode isEqual:@"convert"]) {
            NSArray *items=BLScrivenerConversion(panel.URL,&error);
            if (!items) { BLMessage(self.window,@"Couldn’t inspect project",error.localizedDescription); return; }
            NSMutableAttributedString *out=[NSMutableAttributedString new];
            for (NSArray *row in items) BLReportLine(out,row[0],row[1],nil);
            BLProjectReport(self.window,@"Upgrade assessment",@"Only this report can be saved. Your original project stays intact.",@[out],@"Save Report…",nil,^(id action){
                if (![action isEqual:@"accept"]) return;
                NSSavePanel *save=NSSavePanel.savePanel; save.nameFieldStringValue=@"Upgrade review.txt";
                [save beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
                    if (answer!=NSModalResponseOK) return;
                    if ([self checkScrivenerDestination:save.URL])
                        [self writeLibrarySnapshot:[out.string dataUsingEncoding:NSUTF8StringEncoding] toURL:save.URL package:NO];
                }];
            });
            return;
        }
        BLBinder *other=BLReadScrivener(panel.URL,NULL,&error);
        if (!other) { BLMessage(self.window,@"Couldn’t inspect project",error.localizedDescription); return; }
        if ([mode isEqual:@"select"]) {
            NSMutableArray *rows=[NSMutableArray array];
            for (BLPart *p in other.all) if (!p.role && !p.discarded)
                [rows addObject:@[p.uid,BLScrivenerLocation(p),@NO]];
            if (!rows.count) { BLMessage(self.window,@"No branches",@"This project has no sections available for import."); return; }
            BLProjectForm(self.window,@"Copy branches to a new manuscript",rows,@"Import",^(NSDictionary *choices){
                if (entry!=self.editingID) return;
                BLBinder *draft=BLScrivenerSelection(other,[choices keysOfEntriesPassingTest:^BOOL(id key,id value,BOOL *stop){
                    (void)key; (void)stop; return [value boolValue];
                }]);
                if (!draft) { BLMessage(self.window,@"Couldn’t import selection",@"Choose sections without unsupported Scrivener-only items."); return; }
                [self importTitle:[panel.URL.lastPathComponent.stringByDeletingPathExtension stringByAppendingString:@" selection"]
                             body:draft.searchableText archive:draft.encoded kind:BLManuscript];
            });
        } else {
            BLProjectReport(self.window,@"Compare by binder identifier",@"Matching sections retain their identity when renamed or moved.",
                @[[self scrivenerChangesFrom:other]],nil,nil,^(id key){
                if (entry==self.editingID && [other section:key]) [self reviewScrivenerScene:key other:other];
            });
        }
    }];
}
- (void)scrivenAction:(NSMenuItem *)sender {
    if (!self.isBook || !self.book.serializedProject || self.window.attachedSheet) return;
    BLBinder *draft=self.book.binder;
    NSString *mode=sender.identifier;
    if ([@[@"changes",@"convert",@"select"] containsObject:mode]) { [self chooseScrivenerCopy:mode]; return; }
    if ([mode isEqual:@"sample"]) {
        BLBinder *sample=BLScrivenerSample(draft);
        if (!sample) { BLMessage(self.window,@"No formatting found",@"Add text to the manuscript first."); return; }
        NSSavePanel *panel=NSSavePanel.savePanel;
        panel.nameFieldStringValue=@"Formatting sample.scriv";
        panel.message=@"Creates a new test project with synthetic text and samples of your draft’s type styles. No draft text or assets are included.";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse choice) {
            if (choice!=NSModalResponseOK || ![self checkScrivenerDestination:panel.URL]) return;
            NSError *error=nil;
            if (!BLWriteScrivener(sample,panel.URL,nil,NULL,&error)) BLMessage(self.window,@"Couldn’t write sample",error.localizedDescription);
        }];
        return;
    }
    NSArray *receipts=self.scrivLink[@"receipts"] ?: [NSDictionary dictionaryWithContentsOfURL:self.scrivLinkURL error:NULL][@"receipts"];
    if ([mode isEqual:@"disconnect"]) {
        uint64_t entry=self.editingID;
        BLChoice(self.window,@"Disconnect this draft?",@"This removes the local save destination. The draft and original project are preserved.",
                 @"Disconnect",@"Keep Link",^(BOOL approved) {
            if (entry!=self.editingID || self.book.binder!=draft || !approved) return;
            NSURL *link=self.scrivLinkURL;
            NSString *name=[self.scrivLink[@"source"] lastPathComponent];
            NSDate *day=self.scrivLink[@"imported"];
            NSMutableDictionary *record=[@{@"project":name,@"identifier":draft.options[@"scrivIdentifier"] ?: @"",
                @"disconnected":NSDate.date,@"receipts":receipts ?: @[]} mutableCopy];
            if (day) record[@"imported"]=day;
            NSError *error=nil;
            if (![record writeToURL:link error:&error]) { BLMessage(self.window,@"Couldn’t disconnect",error.localizedDescription); return; }
            self.scrivLink=nil; [self installMainMenu]; [self updateLayout];
        });
        return;
    }
    NSDictionary *record=self.scrivLink ?: [NSDictionary dictionaryWithContentsOfURL:self.scrivLinkURL error:NULL];
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    NSMutableDictionary *fieldIDs=[NSMutableDictionary dictionary];
    NSString *hint=@"Read-only view of the preserved import snapshot.";
    if ([mode isEqual:@"receipts"]) {
        hint=@"Verified byte counts in the previous and updated packages. Scene text is excluded.";
        for (NSDictionary *receipt in receipts.reverseObjectEnumerator) {
            BLReportLine(out,[NSDateFormatter localizedStringFromDate:receipt[@"date"] dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterLongStyle],
                         [NSString stringWithFormat:@"%@ verified bytes",receipt[@"bytes"]],nil);
            for (NSArray *item in receipt[@"changes"]) BLReportLine(out,item[0],[NSString stringWithFormat:@"%@   ·   %@ → %@ bytes",item[3],item[1],item[2]],nil);
        }
    } else {
        NSArray *rows=BLScrivenerInspection(draft,mode,self.book.discussionSection);
        for (NSArray *row in rows) {
            NSString *token=nil;
            if (row.count>2 && !self.book.readOnly) {
                token=[NSString stringWithFormat:@"field%lu",fieldIDs.count]; fieldIDs[token]=row[2];
            }
            BLReportLine(out,row[0],row[1],token);
        }
        if ([mode isEqual:@"identity"]) {
            if (record[@"project"]) BLReportLine(out,@"Disconnected project",record[@"project"],nil);
            if (record[@"imported"]) BLReportLine(out,@"Last import",[record[@"imported"] description],nil);
            NSDate *last=[record[@"receipts"] lastObject][@"date"];
            BLReportLine(out,@"Last verified save-back",last.description ?: @"No recorded save-back",nil);
        }
        if ([mode isEqual:@"fields"]) hint=@"Choose a field to populate empty local fields. Existing values stay intact.";
        if ([mode isEqual:@"paths"]) hint=@"Checks normalized names and all containing folders.";
        if ([mode isEqual:@"links"]) {
            hint=@"Review the selected section and its next sibling before splitting or merging.";
            BLPart *p=[draft section:self.book.discussionSection];
            NSUInteger i=[p.parent.children indexOfObjectIdenticalTo:p];
            if (i!=NSNotFound && i+1<p.parent.children.count)
                for (NSArray *row in BLScrivenerInspection(draft,mode,p.parent.children[i+1].uid)) BLReportLine(out,row[0],row[1],nil);
        }
    }
    if (!out.length) BLReportLine(out,[mode isEqual:@"paths"] ? @"No conflicting names" : @"Nothing recorded",nil,nil);
    BLProjectReport(self.window,[sender.title stringByReplacingOccurrencesOfString:@"…" withString:@""],hint,@[out],nil,nil,^(id key) {
        if (!fieldIDs[key] || draft!=self.book.binder || self.book.readOnly) return;
        NSArray *choices=@[@"viewpoint",@"thread",@"creator",@"published",@"citation",@"pages"];
        NSMutableArray *options=[NSMutableArray array];
        for (NSString *choice in choices) [options addObject:@[choice.capitalizedString,@"Fill missing values"]];
        BLReviewRows(self.window,@"Choose a field",@"Only empty destination values will change.",options,@"Map",NO,^(NSIndexSet *ids){
            if (ids.firstIndex>=choices.count || draft!=self.book.binder || self.book.readOnly) return;
            NSUInteger n=BLScrivenerMapField(draft,fieldIDs[key],choices[ids.firstIndex]);
            if (n && self.book.changed) self.book.changed();
            BLMessage(self.window,@"Fields mapped",[NSString stringWithFormat:@"%lu sections updated.",n]);
        });
    });
}
