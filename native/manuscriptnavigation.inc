- (void)rememberScenePosition {
    if (self.mode!=BLWriting || self.asset || !self.part.uid || !self.loaded.count) return;
    NSRange selection=self.text.selectedRange;
    if (selection.location>self.text.string.length) return;
    NSPoint origin=self.scroll.documentVisibleRect.origin;
    self.scenePlaces[self.part.uid]=@{@"range":NSStringFromRange(selection),@"origin":NSStringFromPoint(origin)};
    if (self.loaded.count==1 && self.loaded.firstObject==self.part) self.part.data[@"position"]=@(selection.location);
}

- (void)restoreScenePositions:(id)positions {
    if (![positions isKindOfClass:NSDictionary.class]) return;
    NSMutableDictionary *places=[NSMutableDictionary dictionary];
    for (BLPart *part in self.binder.all) {
        NSDictionary *place=positions[part.uid];
        if (part.discarded || ![place isKindOfClass:NSDictionary.class] ||
            ![place[@"range"] isKindOfClass:NSString.class] || ![place[@"origin"] isKindOfClass:NSString.class]) continue;
        NSPoint origin=NSPointFromString(place[@"origin"]);
        if (isfinite(origin.x) && isfinite(origin.y)) places[part.uid]=place;
    }
    self.scenePlaces=places;
}

- (NSString *)searchBodyForPart:(BLPart *)part {
    if (!self.dirty) return part.body;
    NSUInteger index=[self.loaded indexOfObjectIdenticalTo:part];
    if (index==NSNotFound) return part.body;
    NSArray *ranges=self.ranges;
    return index<ranges.count ? [self.text.string substringWithRange:[ranges[index] rangeValue]] : part.body;
}

static NSString *projectExcerpt(NSString *text,NSRange hit,NSRange *match) {
    NSUInteger begin=hit.location>30 ? hit.location-30 : 0;
    NSUInteger end=MIN(text.length,NSMaxRange(hit)+60);
    NSRange sample=[text rangeOfComposedCharacterSequencesForRange:NSMakeRange(begin,end-begin)];
    NSString *copy=[[[text substringWithRange:sample] componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
    *match=NSMakeRange(hit.location-sample.location+(sample.location ? 1 : 0),hit.length);
    return [NSString stringWithFormat:@"%@%@%@",sample.location ? @"…" : @"",copy,NSMaxRange(sample)<text.length ? @"…" : @""];
}

- (NSArray<NSDictionary *> *)projectMatchesForQuery:(NSString *)query limited:(BOOL *)limited {
    if (limited) *limited=NO;
    if (!query.length) return @[];
    NSArray *fields=@[@[@"body",@"Text"],@[@"title",@"Title"],@[@"synopsis",@"Synopsis"],@[@"notes",@"Notes"],
        @[@"footnotes",@"Footnotes"],@[@"keywords",@"Keywords"],@[@"status",@"Status"],@[@"label",@"Label"],
        @[@"metadata",@"Metadata"],@[@"collection",@"Collection"],@[@"storyDate",@"Story date"],@[@"thread",@"Thread"],
        @[@"creator",@"Creator"],@[@"published",@"Publication date"],@[@"pages",@"Pages"],@[@"citation",@"Citation"],@[@"ocr",@"Recognized text"]];
    NSMutableArray *hits=[NSMutableArray array];
    NSStringCompareOptions options=NSCaseInsensitiveSearch|NSDiacriticInsensitiveSearch|NSWidthInsensitiveSearch;
    for (BLPart *part in self.binder.all) {
        if (part.discarded) continue;
        for (NSArray<NSString *> *field in fields) {
            BOOL body=[field[0] isEqual:@"body"];
            NSString *text=body ? [self searchBodyForPart:part] : part.data[field[0]];
            if (![text isKindOfClass:NSString.class]) continue;
            for (NSUInteger from=0;from<text.length;) {
                NSRange hit=[text rangeOfString:query options:options range:NSMakeRange(from,text.length-from)];
                if (hit.location==NSNotFound || !hit.length) break;
                if (hits.count==500) { if (limited) *limited=YES; return hits; }
                NSRange excerptRange;
                NSString *excerpt=projectExcerpt(text,hit,&excerptRange);
                [hits addObject:@{@"part":part,@"field":field[0],@"label":field[1],@"excerpt":excerpt,
                    @"excerptRange":[NSValue valueWithRange:excerptRange],
                    @"match":[text substringWithRange:hit],@"range":[NSValue valueWithRange:hit]}];
                if (!body) break;
                from=NSMaxRange(hit);
            }
        }
    }
    return hits;
}

- (void)refreshProjectMatches {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:_cmd object:nil];
    if (!self.findingProjectMatches || self.collection || self.planFilter) return;
    BOOL sameQuery=[self.projectResults.query isEqual:self.query];
    BOOL limited=NO;
    NSArray *rows=[self projectMatchesForQuery:self.query limited:&limited];
    self.projectResults.query=self.query;
    [self.projectResults show:rows limited:limited keepSelection:sameQuery];
}

- (void)scheduleProjectMatches {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshProjectMatches) object:nil];
    if (self.findingProjectMatches && self.query.length)
        [self performSelector:@selector(refreshProjectMatches) withObject:nil afterDelay:.11];
}

- (void)clearProjectSearch:(id)sender {
    (void)sender;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshProjectMatches) object:nil];
    self.findingProjectMatches=NO;
    self.collection=self.planFilter=nil;
    self.query=self.search.stringValue=@"";
    self.projectResults.query=nil;
    [self.projectResults show:@[] limited:NO keepSelection:NO];
    [self updateTree]; [self focusEditor];
}

- (void)presentSceneInspector:(NSString *)field range:(NSRange)range {
    self.showInspector=YES;
    self.inspectorOff=NO;
    self.needsLayout=YES;
    [self layoutSubtreeIfNeeded];
    [self.inspector revealText:field range:range];
}

- (void)revealSectionInBinder {
    if (!self.part) return;
    BLPart *scope=self.scopedFolder ? [self.binder section:self.scopedFolder] : nil;
    if (scope && ![scope.subtree containsObject:self.part]) self.scopedFolder=nil;
    [self clearProjectSearch:nil];
    self.showTree=YES; self.treeOff=NO; self.showInspector=NO;
    self.needsLayout=YES; [self layoutSubtreeIfNeeded];
    [self.tree select:self.part];
    [self.window makeFirstResponder:self.tree.outline];
}
- (void)focusBinderScope {
    BLPart *folder=self.part.folder ? self.part : self.part.parent;
    if (!folder.parent || folder.discarded) return;
    self.scopedFolder=folder.uid;
    [self revealSectionInBinder];
}
- (void)clearBinderScope:(id)sender {
    (void)sender;
    self.scopedFolder=nil;
    [self revealSectionInBinder];
}

- (void)openProjectMatch:(NSInteger)index {
    if (!self.findingProjectMatches) return;
    if (![self.projectResults.query isEqual:self.query]) { [self refreshProjectMatches]; index=0; }
    if ((NSUInteger)index>=self.projectResults.rows.count) return;
    NSDictionary *hit=self.projectResults.rows[index];
    BLPart *part=hit[@"part"];
    NSString *field=hit[@"field"];
    if (part.discarded || [self.binder section:part.uid]!=part) { [self refreshProjectMatches];return; }
    BOOL body=[field isEqual:@"body"];
    NSString *text=body ? [self searchBodyForPart:part] : part.data[field];
    NSRange range=[hit[@"range"] rangeValue];
    if (NSMaxRange(range)>text.length || ![[text substringWithRange:range] isEqual:hit[@"match"]]) {
        [self refreshProjectMatches];
        return;
    }
    if (part!=self.part || (body && self.mode!=BLWriting))
        [self select:part mode:part.folder && !body ? BLCorkboard : BLWriting record:YES];
    if (self.part!=part) return;
    [self.projectResults choose:index];
    if (body) {
        NSUInteger section=[self.loaded indexOfObjectIdenticalTo:part];
        NSArray<NSValue *> *ranges=self.ranges;
        if (section<ranges.count && NSMaxRange(range)<=ranges[section].rangeValue.length) {
            range.location+=ranges[section].rangeValue.location;
            [self focusEditor];
            self.text.selectedRange=range;
            [self.text scrollRangeToVisible:range];
            [self.text showFindIndicatorForRange:range];
        }
    } else if ([@[@"notes",@"synopsis",@"footnotes"] containsObject:field]) [self presentSceneInspector:field range:range];
    else if ([field isEqual:@"title"]) [self focusEditor];
    else {
        self.showInspector=YES; self.inspectorOff=NO;
        self.needsLayout=YES; [self.inspector showPage:1];
    }
}

- (void)advanceProjectMatch:(BOOL)previous {
    if (![self.projectResults.query isEqual:self.query]) { [self refreshProjectMatches]; [self openProjectMatch:0]; return; }
    NSInteger count=self.projectResults.rows.count;
    if (!count) return;
    NSInteger before=self.projectResults.table.selectedRow;
    if (before<0) before=previous ? 0 : -1;
    [self openProjectMatch:(before+(previous ? -1 : 1)+count)%count];
}

- (NSArray<BLPart *> *)sectionsWithNotes {
    NSMutableArray *sections=[NSMutableArray array];
    for (BLPart *part in self.binder.all) if (!part.discarded && trim(part.data[@"notes"]).length) [sections addObject:part];
    return sections;
}
- (void)showSceneNotes {
    NSArray<BLPart *> *sections=self.sectionsWithNotes;
    if (!sections.count) {
        BLMessage(self.window,@"Scene notes",@"Notes you add in the Inspector appear here in binder order.");return;
    }
    NSMutableAttributedString *report=[NSMutableAttributedString new];
    for (BLPart *part in sections) {
        NSString *path=binderLocation(part);
        NSString *heading=path.length ? [NSString stringWithFormat:@"%@ › %@",path,part.title] : part.title;
        BLReportLine(report,heading,part.data[@"notes"],part.uid);
    }
    __weak BLManuscriptEditor *weak=self;
    BLProjectReport(self.window,@"Scene notes",@"Choose a section to open its notes in the Inspector.",@[report],nil,nil,^(id key){
        BLManuscriptEditor *owner=weak;
        BLPart *part=[owner.binder section:key];
        if (!part || part.discarded) return;
        [owner select:part mode:part.folder ? BLCorkboard : BLWriting record:YES];
        if (owner.part==part) [owner presentSceneInspector:@"notes" range:NSMakeRange(0,0)];
    });
}
