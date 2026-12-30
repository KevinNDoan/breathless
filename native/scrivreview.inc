// All file imports here go through BLReadScrivener, including backups and
// moved packages. A review never bypasses the coordinated final save check.
- (void)scrivCompatibility:(id)sender {
    (void)sender;
    [self presentScrivenerCompatibility:nil];
}
- (void)presentScrivenerCompatibility:(dispatch_block_t)exportCopy {
    if (!self.isBook || !self.archiveReadable || self.window.attachedSheet) return;
    BLBinder *book=self.book.binder;
    NSDictionary *groups=BLScrivenerCompatibility(book);
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    if (exportCopy) {
        NSError *error=nil;
        NSDictionary *estimate=BLScrivenerPreflight(book,NO,&error);
        if (!estimate) {
            BLMessage(self.window,@"Can’t create this Scrivener copy",error.localizedDescription ?: @"Check the project’s rich text and attachments. No files were written.");
            return;
        }
        BLReportLine(out,[NSString stringWithFormat:@"%@ package files    ·    %@",estimate[@"count"],
            [NSByteCountFormatter stringFromByteCount:[estimate[@"stage"] longLongValue] countStyle:NSByteCountFormatterCountStyleFile]],
            @"Includes binder text, private notes and original research. Local writing tools and review history may not appear in Scrivener. Keep a .manuscript backup for these.",nil);
    }
    for (NSString *status in @[@"Scrivener only",@"Preserved research",@"Editable"]) {
        NSArray<BLPart *> *parts=groups[status];
        BLReportLine(out,[NSString stringWithFormat:@"%@   ·   %lu",status,parts.count],parts.count ? nil : @"None",nil);
        for (BLPart *part in parts) {
            NSString *type=part.data[@"scrivOpaque"] ?: part.data[@"extension"];
            NSString *path=BLScrivenerLocation(part);
            if (type.length) path=[path stringByAppendingFormat:@"   ·   %@",type];
            if ([part.data[@"confidential"] boolValue]) path=[path stringByAppendingString:@"   ·   Confidential"];
            if ([part.data[@"notes"] length]) path=[path stringByAppendingString:@"   ·   Notes"];
            BOOL jump=!part.folder && !part.discarded && !part.data[@"scrivOpaque"];
            NSMutableDictionary *attr=[@{NSFontAttributeName:[NSFont systemFontOfSize:12],NSForegroundColorAttributeName:ink()} mutableCopy];
            if (jump) attr[NSLinkAttributeName]=part.uid;
            [out appendAttributedString:[[NSAttributedString alloc] initWithString:[path stringByAppendingString:@"\n"] attributes:attr]];
        }
    }
    BLReportLine(out,@"Native formatting and annotations",
        @"Unsupported settings and files stay in the package. Some protected rich text can be read but may reject edits. Run Validate Scrivener Export to check before saving.",nil);
    uint64_t entry=self.editingID;
    BLProjectReport(self.window,exportCopy ? @"Review Scrivener copy" : @"Scrivener compatibility",
        @"Select a linked binder location to open its text or research.",@[out],exportCopy ? @"Export Copy…" : nil,nil,^(id key){
        if (entry!=self.editingID || self.book.binder!=book) return;
        if (exportCopy && [key isEqual:@"accept"]) exportCopy();
        else if ([book section:key]) [self.book openDiscussionSection:key];
    });
}
- (void)validateScrivener:(id)sender {
    (void)sender;
    if (!self.isBook || !self.book.serializedProject) return;
    NSError *error=nil;
    NSDictionary *result=BLScrivenerPreflight(self.book.binder,YES,&error);
    if (!result) { BLMessage(self.window,@"Validation failed",error.localizedDescription ?: @"Couldn’t stage a copy. No changes were made."); return; }
    BLMessage(self.window,@"Scrivener validation passed",[NSString stringWithFormat:
        @"Checked the binder, content and all %@ files in a private %@ copy, then removed it. The linked project is unchanged.",
        result[@"count"],[NSByteCountFormatter stringFromByteCount:[result[@"stage"] longLongValue] countStyle:NSByteCountFormatterCountStyleFile]]);
}
- (void)relinkScrivener:(id)sender {
    (void)sender;
    if (!self.scrivLink || !self.isBook || self.window.attachedSheet) return;
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"scriv"],[UTType typeWithFilenameExtension:@"scrivx"]];
    panel.canChooseDirectories=YES; panel.allowsMultipleSelection=NO;
    panel.title=@"Locate moved Scrivener project"; panel.prompt=@"Check Project";
    uint64_t entry=self.editingID;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK || self.editingID!=entry) return;
        NSError *error=nil; NSString *signature=nil;
        NSURL *url=BLScrivenerRoot(panel.URL);
        BLBinder *other=BLReadScrivener(url,&signature,&error);
        if (!other || !BLScrivenerSameProject(self.book.binder,other)) {
            BLMessage(self.window,@"Couldn’t relink project",error.localizedDescription ?: @"The project identifier doesn’t match this manuscript."); return;
        }
        if (![signature isEqual:self.scrivLink[@"expected"]]) {
            BLMessage(self.window,@"Project has external changes",@"This is the right project, but its contents changed. Open it as a separate draft to review those changes. The old link is intact."); return;
        }
        // Retain the last synchronized draft ID, even with unsaved local edits.
        [self linkScrivener:url signature:signature draft:self.scrivLink[@"draft"]];
        [self showProjectStatus:@"Relinked" atURL:url];
    }];
}
- (void)reviewScrivenerScene:(NSString *)uid other:(BLBinder *)other {
    BLBinder *current=self.book.binder;
    BLPart *a=[current section:uid], *b=[other section:uid];
    if (!a || !b) return;
    NSMutableAttributedString *local=[BLScrivenerSceneText(a) mutableCopy], *disk=[BLScrivenerSceneText(b) mutableCopy];
    NSArray *spans=BLScrivenerSpans(local,disk);
    NSMutableArray *rows=[NSMutableArray array];
    NSString *(^snippet)(NSString *,NSRange)=^NSString *(NSString *text,NSRange range) {
        if (!range.length) return @"∅";
        NSString *s=[[text substringWithRange:range] stringByReplacingOccurrencesOfString:@"\n" withString:@"↵"];
        if (s.length>23) s=[[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,20)]] stringByAppendingString:@"…"];
        return s;
    };
    NSUInteger i=0;
    for (NSArray<NSValue *> *span in spans) {
        NSRange lhs=span[0].rangeValue,rhs=span[1].rangeValue;
        if (lhs.length) [local addAttribute:NSBackgroundColorAttributeName value:BLRGB(0xFFEDBD) range:lhs];
        if (rhs.length) [disk addAttribute:NSBackgroundColorAttributeName value:BLRGB(0xD1F2E5) range:rhs];
        NSString *old=snippet(local.string,lhs), *new=snippet(disk.string,rhs);
        NSString *label=[[local.string substringWithRange:lhs] isEqual:[disk.string substringWithRange:rhs]] ?
            [NSString stringWithFormat:@"Formatting of “%@”",old] : [NSString stringWithFormat:@"%@ → %@",old,new];
        [rows addObject:@[@(i).stringValue,[NSString stringWithFormat:@"%lu.  %@  ·  at %lu",i+1,label,lhs.location+1],@NO]];
        i++;
    }
    // Focus both columns on the same smallest difference. In the column
    // without inserted/deleted text, scroll to its neighboring character.
    NSArray<NSValue *> *focus=nil;
    NSUInteger shortest=NSUIntegerMax;
    for (NSArray<NSValue *> *pair in spans) {
        NSUInteger length=MAX(pair[0].rangeValue.length,pair[1].rangeValue.length);
        if (length<shortest) { focus=pair; shortest=length; }
    }
    NSInteger blocked=BLScrivenerBlockedChange(current,other,uid,spans);
    if (blocked!=NSNotFound) focus=spans[blocked];
    if (focus) for (NSUInteger side=0;side<2;side++) {
        NSMutableAttributedString *text=side ? disk : local;
        NSRange range=focus[side].rangeValue;
        if (range.length) [text addAttribute:@"BLReportFocus" value:@YES range:range];
        else if (text.length) [text addAttribute:@"BLReportFocus" value:@"scroll"
            range:[text.string rangeOfComposedCharacterSequenceAtIndex:MIN(range.location,text.length-1)]];
    }
    uint64_t entry=self.editingID;
    NSString *revision=BLScrivenerDraftID(current);
    void (^create)(NSIndexSet *)=^(NSIndexSet *selected){
        if (entry!=self.editingID || current!=self.book.binder) return;
        if (!revision || ![BLScrivenerDraftID(current) isEqual:revision]) {
            BLMessage(self.window,@"The local draft changed",@"Compare the scene again to refresh its text."); return;
        }
        BLBinder *fresh=selected ? BLScrivenerSelectivePatch(current,b,spans,selected) : BLScrivenerSceneCopy(current,b);
        NSString *archive=fresh.encoded;
        if (!archive) { BLMessage(self.window,@"Couldn’t make a copy",@"Both originals are unchanged."); return; }
        [self importTitle:[self.exportName stringByAppendingString:@" comparison"] body:fresh.searchableText archive:archive kind:BLManuscript];
    };
    BOOL granular=rows.count>0;
    NSString *subtitle=granular ? [NSString stringWithFormat:@"Local draft on the left, Scrivener on the right. %lu changes. Both originals will stay intact.",rows.count] :
        @"Local draft on the left, Scrivener on the right. Only whole-scene copying is available.";
    if (blocked!=NSNotFound) subtitle=[NSString stringWithFormat:@"Change %ld failed an isolated formatting check. The corresponding passage is selected.",(long)blocked+1];
    BLProjectReport(self.window,a.title,subtitle,@[local,disk],@"Copy Whole Scene",granular ? @"Choose Changes…" : nil,^(id action){
        if (entry!=self.editingID) return;
        if ([action isEqual:@"accept"]) create(nil);
        else if ([action isEqual:@"alternate"] && granular)
            BLProjectForm(self.window,@"Apply project changes in a copy",rows,@"Create Copy",^(NSDictionary *values){
                NSMutableIndexSet *selected=[NSMutableIndexSet indexSet];
                for (NSUInteger n=0;n<rows.count;n++) if ([values[@(n).stringValue] boolValue]) [selected addIndex:n];
                if (selected.count) create(selected);
                else BLMessage(self.window,@"No changes selected",@"Neither draft has been changed.");
            });
    });
}
- (NSMutableAttributedString *)scrivenerChangesFrom:(BLBinder *)other {
    NSArray *changes=BLScrivenerChanges(self.book.binder,other);
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    for (NSString *group in @[@"Edited scenes",@"Moved sections",@"Sections",@"Research",@"Metadata"]) {
        BOOL heading=NO;
        for (NSDictionary *change in changes) if ([change[@"group"] isEqual:group]) {
            if (!heading) { BLReportLine(out,group,nil,nil); heading=YES; }
            NSString *uid=change[@"uid"];
            BLPart *a=[self.book.binder section:uid], *b=[other section:uid];
            BOOL compare=a && b && !a.folder && !a.asset && !a.data[@"scrivOpaque"] && !b.folder && !b.asset &&
                !b.data[@"scrivOpaque"] && (a.body.length || b.body.length);
            BLReportLine(out,change[@"title"],change[@"detail"],compare ? uid : nil);
        }
    }
    if (!out.length) BLReportLine(out,@"No binder differences detected",@"Project settings and other native files can still differ.",nil);
    return out;
}
- (void)compareScrivenerBackup:(NSURL *)url {
    NSError *failure=nil;
    BLBinder *other=BLScrivenerBackup(url,&failure);
    if (!other || !BLScrivenerSameProject(self.book.binder,other)) {
        BLMessage(self.window,@"Couldn’t open backup",failure.localizedDescription ?: @"The backup belongs to a different project."); return;
    }
    uint64_t entry=self.editingID;
    BLProjectReport(self.window,@"Compare backup",@"Restore opens a separate local manuscript. No project files are replaced.",
        @[[self scrivenerChangesFrom:other]],@"Restore a Copy",nil,^(id key) {
        if (entry!=self.editingID) return;
        if ([key isEqual:@"accept"]) {
            NSString *archive=other.encoded;
            if (archive) [self importTitle:[self.exportName stringByAppendingString:@" restored"] body:other.searchableText archive:archive kind:BLManuscript];
        } else [self reviewScrivenerScene:key other:other];
    });
}
- (void)listScrivenerBackups:(NSArray<NSURL *> *)items {
    uint64_t entry=self.editingID;
    NSMutableAttributedString *list=[NSMutableAttributedString new];
    NSMutableDictionary *files=[NSMutableDictionary dictionary];
    for (NSURL *url in items) {
        NSDate *date=nil;
        [url getResourceValue:&date forKey:NSURLContentModificationDateKey error:NULL];
        NSString *key=[NSString stringWithFormat:@"backup%lu",files.count]; files[key]=url;
        BLReportLine(list,url.lastPathComponent,date ? [NSDateFormatter localizedStringFromDate:date dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle] : @"Unknown date",key);
    }
    if (!items.count) BLReportLine(list,@"No sibling backups",@"Choose a folder with .scriv or ZIP backups, or select a single backup.",nil);
    BLProjectReport(self.window,@"Scrivener backups",@"Click a backup to compare it with the current draft.",@[list],@"Choose Backup…",nil,^(id key) {
        if (entry!=self.editingID) return;
        if (files[key]) { [self compareScrivenerBackup:files[key]]; return; }
        if (![key isEqual:@"accept"]) return;
        NSOpenPanel *panel=NSOpenPanel.openPanel;
        panel.canChooseDirectories=YES; panel.canChooseFiles=YES; panel.prompt=@"Browse";
        panel.allowedContentTypes=@[UTTypeZIP,[UTType typeWithFilenameExtension:@"scriv"],UTTypeFolder];
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer) {
            if (answer!=NSModalResponseOK || entry!=self.editingID) return;
            NSURL *path=panel.URL;
            if ([@[@"zip",@"scriv"] containsObject:path.pathExtension.lowercaseString]) { [self compareScrivenerBackup:path]; return; }
            NSMutableArray *found=[NSMutableArray array];
            for (NSURL *url in [NSFileManager.defaultManager contentsOfDirectoryAtURL:path includingPropertiesForKeys:@[NSURLContentModificationDateKey] options:NSDirectoryEnumerationSkipsHiddenFiles error:NULL])
                if ([@[@"zip",@"scriv"] containsObject:url.pathExtension.lowercaseString]) [found addObject:url];
            [found sortUsingComparator:^NSComparisonResult(NSURL *a,NSURL *b) {
                NSDate *ad=nil,*bd=nil; [a getResourceValue:&ad forKey:NSURLContentModificationDateKey error:NULL]; [b getResourceValue:&bd forKey:NSURLContentModificationDateKey error:NULL];
                return ad && bd ? [bd compare:ad] : [a.lastPathComponent compare:b.lastPathComponent];
            }];
            [self listScrivenerBackups:found];
        }];
    });
}
- (void)browseScrivenerBackups:(id)sender {
    (void)sender;
    if (!self.isBook || !self.book.serializedProject) return;
    [self listScrivenerBackups:self.scrivLink ? BLScrivenerBackups([NSURL fileURLWithPath:self.scrivLink[@"source"]],NULL) : @[]];
}
- (void)reviewScrivenerUpdate:(id)sender {
    (void)sender;
    if (self.window.attachedSheet || !self.scrivLink || !self.isBook || self.trashed || !self.archiveReadable ||
        ![self.window makeFirstResponder:nil] || !self.book.serializedProject) return;
    NSURL *url=[NSURL fileURLWithPath:self.scrivLink[@"source"] isDirectory:YES];
    NSString *expected=self.scrivLink[@"expected"], *signature=nil;
    NSError *error=nil;
    BLBinder *other=BLReadScrivener(url,&signature,&error);
    uint64_t entry=self.editingID;
    if (!other) {
        BLChoice(self.window,@"Linked project unavailable",error.localizedDescription ?: @"Locate the project or export a copy.",
            @"Locate Project…",@"Export Copy…",^(BOOL locate){
            if (entry!=self.editingID) return;
            if (locate) [self relinkScrivener:nil]; else [self exportScrivener:nil];
        }); return;
    }
    BOOL conflict=![signature isEqual:expected];
    BOOL identical=!conflict && [BLScrivenerDraftID(self.book.binder) isEqual:self.scrivLink[@"draft"]];
    NSString *status=conflict ? @"External changes detected" : identical ? @"Up to date" : @"Local draft ahead";
    self.saveLabel.stringValue=status;
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    BLReportLine(out,url.lastPathComponent,url.path.stringByAbbreviatingWithTildeInPath,nil);
    BOOL allowed=!identical && !conflict;
    if (allowed) {
        NSDictionary *estimate=BLScrivenerPreflight(self.book.binder,NO,&error);
        if (!estimate) {
            allowed=NO;
            BLReportLine(out,@"Save blocked",error.localizedDescription ?: @"The draft could not be staged.",nil);
        } else {
            long long stage=[estimate[@"stage"] longLongValue],old=[other.options[@"scrivBytes"] longLongValue];
            NSString *(^size)(long long)=^NSString *(long long n){ return [NSByteCountFormatter stringFromByteCount:n countStyle:NSByteCountFormatterCountStyleFile]; };
            BLReportLine(out,@"Storage estimate",[NSString stringWithFormat:@"%@ of new staging space. The existing %@ project becomes the backup. About %@ total after saving.",size(stage),size(old),size(stage+old)],nil);
        }
    }
    if (conflict) BLReportLine(out,@"Update blocked",@"The linked package has changed since the last save. Click a scene below to compare its text or export your local draft as a new project.",nil);
    if (!identical) [out appendAttributedString:[self scrivenerChangesFrom:other]];
    NSString *primary=allowed ? @"Update Project" : @"Done";
    BLProjectReport(self.window,status,allowed ? @"Close Scrivener before saving. Select a scene below to compare its text." :
        @"This review leaves the original project untouched.",@[out],primary,@"Export Copy…",^(id action){
        if (entry!=self.editingID) return;
        if ([action isEqual:@"alternate"]) [self exportScrivener:nil];
        else if ([action isEqual:@"accept"]) { if (allowed) [self writeScrivener:url expected:expected]; }
        else [self reviewScrivenerScene:action other:other];
    });
}

