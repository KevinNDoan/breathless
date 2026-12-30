// Project commands work with binder IDs. Collections are views over the binder,
// so filtering and rearranging cards never replace or clone hidden scenes.
- (NSArray<BLPart *> *)storyScenes {
    NSMutableArray *scenes=[NSMutableArray array];
    for (BLPart *p in self.binder.draft.subtree) if (!p.folder && !p.asset) [scenes addObject:p];
    return scenes;
}
- (NSArray *)related:(BLPart *)p key:(NSString *)key {
    return [p.data[key] length] ? [p.data[key] componentsSeparatedByString:@","] : @[];
}
- (NSView *)cachedPreview:(BLPart *)p {
    NSView *view=[self.previewCache objectForKey:p];
    if (!view) {
        view=BLPreviewWithCache(p,self.thumbnails);
        if (!view) return nil;
        [self.previewCache setObject:view forKey:p];
    }
    [self.recentPreviews removeObject:p]; [self.recentPreviews addObject:p];
    NSUInteger bytes=0;
    for (BLPart *q in self.recentPreviews) bytes+=[q.data[@"asset"] length];
    while (self.recentPreviews.count>1 && (self.recentPreviews.count>4 || bytes>32*1024*1024)) {
        BLPart *old=self.recentPreviews.firstObject;
        bytes-=[old.data[@"asset"] length];
        [self.previewCache removeObjectForKey:old]; [self.recentPreviews removeObjectAtIndex:0];
    }
    return view;
}
- (NSArray *)filteredParts:(NSArray<BLPart *> *)parts by:(NSString *)filter {
    NSMutableArray *result=[NSMutableArray array];
    for (BLPart *p in parts) {
        if (p.discarded || p.role) continue;
        if ([filter isEqual:@"missing"] && !p.folder && !p.asset && !trim(p.data[@"synopsis"]).length) [result addObject:p];
        if ([filter isEqual:@"revision"] && ([p.data[@"status"] localizedCaseInsensitiveContainsString:@"revis"] ||
            [p.data[@"status"] localizedCaseInsensitiveContainsString:@"edit"])) [result addObject:p];
        if ([filter isEqual:@"excluded"] && [p.data[@"exclude"] boolValue]) [result addObject:p];
        if ([filter hasPrefix:@"thread:"] && [p.data[@"thread"] isEqual:[filter substringFromIndex:7]]) [result addObject:p];
        if ([filter hasPrefix:@"cast:"] && [[self related:p key:@"cast"] containsObject:[filter substringFromIndex:5]]) [result addObject:p];
        if ([filter hasPrefix:@"places:"] && [[self related:p key:@"places"] containsObject:[filter substringFromIndex:7]]) [result addObject:p];
    }
    return result;
}
- (void)loadStoryOptions {
    self.tree.showCounts=[self.binder.options[@"binderCounts"] boolValue];
    self.tree.showProgress=[self.binder.options[@"binderProgress"] boolValue];
    self.cards.cardDensity=MAX(-1,MIN(1,[self.binder.options[@"density"] integerValue]));
    [self.cards resetBoard];
    id saved=self.binder.options[@"labelColors"];
    NSDictionary *palette=nil;
    if ([saved isKindOfClass:NSString.class]) {
        id obj=[NSJSONSerialization JSONObjectWithData:[saved dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        if ([obj isKindOfClass:NSDictionary.class]) palette=obj;
    }
    self.tree.palette=self.cards.palette=self.outline.palette=palette;
}
- (NSMenuItem *)tool:(NSMenu *)menu name:(NSString *)title code:(NSString *)code {
    return [self item:menu title:title key:[@"author:" stringByAppendingString:code]];
}
- (NSMenu *)binderDisplay {
    NSMenu *m=[self menu:@"Binder Display"];
    [self tool:m name:@"Word Counts" code:@"binderCounts"].state=self.tree.showCounts;
    [self tool:m name:@"Target Progress" code:@"binderProgress"].state=self.tree.showProgress;
    [m addItem:NSMenuItem.separatorItem];
    for (NSArray *row in @[@[@"All Sections",@"all"],@[@"Missing Synopsis",@"missing"],@[@"Needs Revision",@"revision"],@[@"Excluded from Compile",@"excluded"]])
        [self tool:m name:row[0] code:[@"filter:" stringByAppendingString:row[1]]].state=[(self.planFilter ?: @"all") isEqual:row[1]];
    return m;
}
- (void)addBoardCommands:(NSMenu *)layout {
    [layout addItem:NSMenuItem.separatorItem];
    NSMenu *choose=[self menu:@"Filter Cards"];
    [self tool:choose name:@"All Cards" code:@"board:"].state=!self.boardFilter;
    for (NSString *key in @[@"cast",@"places",@"thread"]) {
        NSMenu *items=[self menu:@"Filter"];
        NSMutableSet *seen=[NSMutableSet set];
        for (BLPart *p in self.group.children) {
            NSArray *values=[key isEqual:@"thread"] ? @[p.data[key] ?: @""] : [self related:p key:key];
            for (NSString *value in values) {
                if (!value.length || [seen containsObject:value]) continue;
                [seen addObject:value];
                NSString *title=[key isEqual:@"thread"] ? value : [self.binder section:value].title;
                if (!title) continue;
                NSString *filter=[NSString stringWithFormat:@"%@:%@",key,value];
                [self tool:items name:title code:[@"board:" stringByAppendingString:filter]].state=[filter isEqual:self.boardFilter];
            }
        }
        NSString *name=[key isEqual:@"cast"] ? @"Character" : [key isEqual:@"places"] ? @"Location" : @"Story Thread";
        if (items.numberOfItems) [self item:choose title:name key:key].submenu=items;
    }
    [self item:layout title:@"Filter Cards" key:@"filterBoard"].submenu=choose;
    for (NSArray *row in @[@[@"Compact Cards",@"-1"],@[@"Standard Cards",@"0"],@[@"Large Cards",@"1"]])
        [self tool:layout name:row[0] code:[@"density:" stringByAppendingString:row[1]]].state=self.cards.cardDensity==[row[1] integerValue];
    [self tool:layout name:@"Position Card…" code:@"cardPosition"].enabled=!self.readOnly && self.mode==BLCorkboard &&
        self.cards.cardLayout==1 && !NSIsEmptyRect([self.cards cardFrame:self.part]);
    [self tool:layout name:@"Fit Board to Window" code:@"fitBoard"];
    [self tool:layout name:@"Actual Size" code:@"resetBoard"];
    [self tool:layout name:@"Clear Temporary Dividers" code:@"clearBreaks"].enabled=self.cards.dividers.count>0;
}
- (void)addSceneTools:(NSMenu *)m section:(BLPart *)part {
    if (!part.role) {
        if (!self.readOnly && !part.folder && !part.asset) {
            [self tool:m name:@"Merge with Next Scene…" code:@"merge"].enabled=self.followingScene!=nil;
            [self tool:m name:@"Story Date…" code:@"date"];
            [self tool:m name:@"Story Thread…" code:@"thread"];
            for (NSString *key in @[@"cast",@"places"]) {
                NSMenu *options=[self menu:@"Link"];
                BLPart *group=[self.binder group:[key isEqual:@"cast"] ? @"characters" : @"places"];
                for (BLPart *ref in group.subtree) {
                    if (ref.folder || ref.asset) continue;
                    [self tool:options name:ref.title code:[NSString stringWithFormat:@"link:%@:%@",key,ref.uid]].state=[[self related:part key:key] containsObject:ref.uid];
                }
                if (!options.numberOfItems) [self item:options title:[NSString stringWithFormat:@"Add a scene to %@",group.title] key:@"none"].enabled=NO;
                [self item:m title:[key isEqual:@"cast"] ? @"Characters" : @"Locations" key:key].submenu=options;
            }
        }
        if (!self.readOnly) {
            [self tool:m name:@"Source Details…" code:@"source"];
            for (NSString *field in @[@"label",@"status"]) if ([part.data[field] length]) {
                NSMenu *colors=[self menu:@"Color"];
                for (NSString *color in @[@"Automatic",@"Blue",@"Green",@"Purple",@"Orange",@"Red",@"Yellow",@"Pink"])
                    [self tool:colors name:color code:[NSString stringWithFormat:@"color:%@:%@",field,color]];
                [self item:m title:[NSString stringWithFormat:@"Color for %@ “%@”",field,part.data[field]] key:field].submenu=colors;
            }
        }
        if (self.mode==BLCorkboard && self.cards.cardLayout==1 && !self.readOnly)
            [self tool:m name:@"Position Card…" code:@"cardPosition"];
        if (self.mode==BLCorkboard && self.cards.cardLayout==0)
            [self tool:m name:[self.cards.dividers containsObject:part.uid] ? @"Remove Divider" : @"Insert Divider Above" code:@"divider"];
    }
}
- (NSMenu *)storyCommands {
    NSMenu *m=[self menu:@"Story Tools"];
    for (NSArray *row in @[@[@"Proof Manuscript…    ⌃⌘P",@"proof"],@[@"Pacing Chart…",@"pace"],@[@"Story Timeline…",@"timeline"],
          @[@"Character & Location Appearances…",@"appearances"],@[@"Screenplay Navigator…",@"scriptNav"],
          @[@"Writing Schedule…",@"schedule"],@[@"Glossary Check…",@"glossary"],@[@"Add Glossary Term…",@"term"]])
        [self tool:m name:row[0] code:row[1]].enabled=!self.readOnly || ![@[@"term",@"schedule"] containsObject:row[1]];
    [m addItem:NSMenuItem.separatorItem];
    [self tool:m name:@"Save Current Chapter Order" code:@"saveOrder"].enabled=!self.readOnly;
    [self tool:m name:@"Compare Chapter Orders…" code:@"compareOrder"].enabled=[self.binder.options[@"chapterOrder"] length]>0;
    [self tool:m name:@"Undo Chapter Reorder" code:@"undoOrder"].enabled=self.sequenceUndo.canUndo;
    [self tool:m name:@"Redo Chapter Reorder" code:@"redoOrder"].enabled=self.sequenceUndo.canRedo;
    return m;
}
- (void)goToPart:(NSString *)uid offset:(NSUInteger)offset {
    BLPart *p=[self.binder section:uid];
    if (!p || p.discarded) return;
    [self select:p mode:BLWriting record:YES];
    if (self.part!=p || !self.activeWriting) return;
    NSRange caret=NSMakeRange(MIN(self.text.string.length,offset),0);
    self.text.selectedRange=caret;
    [self.text scrollRangeToVisible:caret]; [self focusEditor];
    if (caret.location<self.text.string.length) [self.text showFindIndicatorForRange:[self.text.string lineRangeForRange:caret]];
}
- (NSArray *)timeline {
    return [self.storyScenes sortedArrayUsingComparator:^NSComparisonResult(BLPart *a,BLPart *b) {
        NSString *x=a.data[@"storyDate"],*y=b.data[@"storyDate"];
        return [(x.length ? x : @"~") compare:(y.length ? y : @"~")];
    }];
}
- (void)showChart:(NSString *)type {
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    NSMutableDictionary *links=[NSMutableDictionary dictionary];
    void (^row)(NSString *,NSString *,BLPart *,NSUInteger)=^(NSString *name,NSString *detail,BLPart *p,NSUInteger offset) {
        NSString *token=[NSString stringWithFormat:@"row%lu",links.count];
        links[token]=@[p.uid,@(offset)];
        BLReportLine(out,name,detail,token);
    };
    NSString *title=@"Pacing chart";
    NSString *hint=@"Click a scene to open it. Bar length shows its word count relative to the longest scene.";
    if ([type isEqual:@"pace"]) {
        NSUInteger most=1;
        for (BLPart *p in self.storyScenes) most=MAX(most,BLTextCount(p.body,0));
        BLPart *previous=nil;
        for (BLPart *p in self.storyScenes) {
            if (p.parent!=previous) { BLReportLine(out,p.parent.title,nil,nil); previous=p.parent; }
            NSUInteger n=BLTextCount(p.body,0);
            NSString *bar=[@"" stringByPaddingToLength:ceil(n*31.0/most) withString:@"━" startingAtIndex:0];
            row([NSString stringWithFormat:@"%@     ·     %lu words",p.title,n],bar,p,0);
        }
    } else if ([type isEqual:@"appearances"]) {
        title=@"Appearances"; hint=@"Link characters and locations from the scene’s section menu. Click a scene to open it.";
        for (NSString *key in @[@"characters",@"places"]) for (BLPart *q in [self.binder group:key].subtree) {
            if (q.folder || q.asset) continue;
            row(q.title,q.parent.title,q,0);
            for (BLPart *p in self.storyScenes)
                if ([[self related:p key:[key isEqual:@"characters"] ? @"cast" : @"places"] containsObject:q.uid])
                    row([@"    ↳  " stringByAppendingString:p.title],p.parent.title,p,0);
        }
    } else if ([type isEqual:@"scriptNav"]) {
        title=@"Screenplay navigator"; hint=@"Scene headings, speaking characters and estimated lengths at 55 lines per page.";
        for (BLPart *p in self.storyScenes) {
            NSArray *lines=[p.body componentsSeparatedByString:@"\n"];
            NSMutableOrderedSet *cast=[NSMutableOrderedSet orderedSet];
            NSString *heading=nil; NSUInteger start=0,index=0,offset=0;
            for (NSUInteger line=0;line<=lines.count;line++) {
                NSString *s=line<lines.count ? trim(lines[line]) : @"";
                BOOL next=[s hasPrefix:@"INT."] || [s hasPrefix:@"EXT."] || [s hasPrefix:@"INT/EXT."] || [s hasPrefix:@"I/E."];
                if (next || line==lines.count) {
                    if (heading) row(heading,[NSString stringWithFormat:@"%@   ·   %.1f pages   ·   %@",p.title,
                        MAX(.1,(line-start)/55.0),[cast.array componentsJoinedByString:@", "]],p,index);
                    [cast removeAllObjects]; heading=s; index=offset; start=line;
                } else if (s.length && s.length<48 && [s isEqual:s.uppercaseString] && ![s hasSuffix:@":"] &&
                    line+1<lines.count && trim(lines[line+1]).length) [cast addObject:s];
                if (line<lines.count) offset+=[lines[line] length]+1;
            }
        }
    } else if ([type isEqual:@"glossary"]) {
        title=@"Glossary check"; hint=@"Choose a flagged phrase to review it in context. Each term lists its alternate spellings.";
        for (NSString *line in [self.binder.options[@"glossary"] componentsSeparatedByString:@"\n"]) {
            NSArray *terms=[line componentsSeparatedByString:@"|"]; NSString *preferred=terms.firstObject;
            if (!preferred.length) continue;
            BLReportLine(out,preferred,[[terms subarrayWithRange:NSMakeRange(1,terms.count-1)] componentsJoinedByString:@", "],nil);
            for (BLPart *p in self.storyScenes) for (NSString *word in terms) {
                if (!word.length) continue;
                NSString *pattern=[NSString stringWithFormat:@"(?<![\\p{L}\\p{N}])%@(?![\\p{L}\\p{N}])",[NSRegularExpression escapedPatternForString:word]];
                NSRegularExpression *regex=[NSRegularExpression regularExpressionWithPattern:pattern options:NSRegularExpressionCaseInsensitive error:NULL];
                for (NSTextCheckingResult *hit in [regex matchesInString:p.body options:0 range:NSMakeRange(0,p.body.length)]) {
                    NSString *actual=[p.body substringWithRange:hit.range]; if ([actual isEqual:preferred]) continue;
                    row([NSString stringWithFormat:@"%@   →   %@   ·   %@",actual,preferred,p.title],
                        trim([p.body substringWithRange:[p.body lineRangeForRange:hit.range]]),p,hit.range.location);
                }
            }
        }
    }
    if (!out.length) BLReportLine(out,@"Nothing to show yet",hint,nil);
    BLProjectReport(self.window,title,hint,@[out],nil,nil,^(id key) {
        NSArray *value=links[key];
        if (!value) return;
        [self goToPart:value[0] offset:[value[1] unsignedIntegerValue]];
    });
}
- (void)chooseStoryDate:(BLPart *)part {
    if (!part || self.readOnly) return;
    NSDateFormatter *formatter=[NSDateFormatter new]; formatter.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    formatter.dateFormat=@"yyyy-MM-dd";
    BLDatePrompt(self.window,@"Story date",@"Apply",formatter,part.data[@"storyDate"] ?: today(),^(NSString *s) {
        part.data[@"storyDate"]=s; [self notice];
    });
}


- (BLPart *)followingScene {
    BLPart *p=self.part;
    NSUInteger n=[p.parent.children indexOfObjectIdenticalTo:p];
    if (!p.parent || n==NSNotFound || n+1>=p.parent.children.count || p.folder || p.asset || p.role || p.discarded || p.children.count || p.data[@"scrivOpaque"]) return nil;
    BLPart *q=p.parent.children[n+1];
    return q.folder || q.asset || q.role || q.children.count || q.data[@"scrivOpaque"] ? nil : q;
}
- (NSAttributedString *)combineWith:(BLPart *)q separator:(NSString *)join {
    BLPart *p=self.part;
    if (!q || q!=self.followingScene || ![self decodeText:p into:self.codec]) return nil;
    NSMutableAttributedString *result=self.codec.textStorage.mutableCopy;
    [result appendAttributedString:[[NSAttributedString alloc] initWithString:join attributes:self.codec.bodyAttributes]];
    if (![self decodeText:q into:self.codec]) return nil;
    [result appendAttributedString:self.codec.textStorage];
    return result;
}
- (BOOL)mergeScene:(BLPart *)q text:(NSAttributedString *)text options:(NSDictionary *)options {
    if (self.readOnly || !q || !text || q!=self.followingScene || ![self canNavigate]) return NO;
    BLPart *p=self.part;
    if (![self decodeText:p into:self.codec]) return NO;
    [self.codec.textStorage setAttributedString:text];
    NSString *rich=[self.codec encodedDocument:NULL];
    if (!rich || ![q moveTo:self.binder.trash at:-1]) return NO;
    q.data[@"previous"]=p.parent.uid;
    [self snapshot:p];
    if ([options[@"snapshots"] boolValue] && [q.data[@"snapshots"] count])
        p.data[@"snapshots"]=[p.data[@"snapshots"] arrayByAddingObjectsFromArray:q.data[@"snapshots"]];
    if ([options[@"notes"] boolValue]) {
        for (NSString *key in @[@"notes",@"synopsis",@"footnotes"]) if ([q.data[key] length])
            p.data[key]=[p.data[key] length] ? [NSString stringWithFormat:@"%@\n\n%@",p.data[key],q.data[key]] : q.data[key];
    }
    if ([options[@"metadata"] boolValue]) {
        for (NSString *key in @[@"label",@"status",@"metadata",@"collection",@"storyDate",@"thread",@"creator",@"published",@"pages",@"citation"])
            if (![p.data[key] length] && [q.data[key] length]) p.data[key]=q.data[key];
        for (NSString *key in @[@"cast",@"places",@"keywords"]) {
            NSMutableOrderedSet *values=[NSMutableOrderedSet orderedSetWithArray:[self related:p key:key]];
            [values addObjectsFromArray:[self related:q key:key]];
            p.data[key]=[values.array componentsJoinedByString:@","];
        }
    }
    p.data[@"body"]=text.string; p.data[@"rtfd"]=rich;
    [self render]; [self updateTree]; [self notice];
    return YES;
}
- (void)previewMerge {
    BLPart *first=self.part,*second=self.followingScene;
    if (!second || self.readOnly || ![self canNavigate]) return;
    BLProjectForm(self.window,@"Merge adjacent scenes",@[
        @[@"separator",@"Separator between scenes",@"* * *",@"Leave empty for a blank line"],
        @[@"notes",@"Append notes, synopsis and footnotes",@YES],@[@"snapshots",@"Include both sets of snapshots",@YES],
        @[@"metadata",@"Fill empty fields and combine keywords and people",@YES]],@"Preview",^(NSDictionary *options) {
        if (self.part!=first || self.followingScene!=second) return;
        NSString *join=[options[@"separator"] length] ? [NSString stringWithFormat:@"\n\n%@\n\n",options[@"separator"]] : @"\n\n";
        NSAttributedString *text=[self combineWith:second separator:join];
        if (!text) { BLMessage(self.window,@"Scene unavailable",@"Both scenes must be readable to merge them."); return; }
        NSAttributedString *impact=[self.binder.options[@"scrivPackage"] length] ? BLScrivenerLinkPreview(self.binder,first,second,0,[options[@"metadata"] boolValue]) : nil;
        BLProjectReport(self.window,[NSString stringWithFormat:@"%@ + %@",first.title,second.title],
            @"The first scene gets a snapshot. The second stays intact in manuscript Trash.",impact ? @[text,impact] : @[text],@"Merge",nil,^(id action) {
            if ([action isEqual:@"accept"] && ![self mergeScene:second text:text options:options])
                BLMessage(self.window,@"Couldn’t merge scenes",@"The two scenes were left unchanged.");
        });
    });
}
- (NSArray *)chapterIds { return [self.binder.draft.children valueForKey:@"uid"]; }
- (BOOL)canOrder:(NSArray *)ids {
    NSArray *now=self.chapterIds;
    return !self.readOnly && ids.count==now.count && [[NSSet setWithArray:ids] isEqual:[NSSet setWithArray:now]];
}
- (void)applyChapterOrder:(NSArray *)ids {
    if (![self canOrder:ids] || ![self canNavigate]) return;
    NSArray *previous=self.chapterIds;
    if ([previous isEqual:ids]) return;
    NSMutableArray *ordered=[NSMutableArray array];
    for (NSString *uid in ids) [ordered addObject:[self.binder section:uid]];
    BOOL grouped=self.sequenceUndo.isUndoing || self.sequenceUndo.isRedoing;
    if (!grouped) [self.sequenceUndo beginUndoGrouping];
    __weak BLManuscriptEditor *writer=self;
    [self.sequenceUndo registerUndoWithTarget:self.binder.draft handler:^(BLPart *draft) {
        if (draft==writer.binder.draft) [writer applyChapterOrder:previous];
    }];
    if (!grouped) [self.sequenceUndo endUndoGrouping];
    self.binder.draft.children=ordered;
    [self updateTree]; [self render]; [self notice];
}
- (void)compareOrders {
    NSArray *saved=[self.binder.options[@"chapterOrder"] componentsSeparatedByString:@","];
    if (!saved.count) return;
    NSMutableArray *columns=[NSMutableArray array];
    for (NSArray *order in @[self.chapterIds,saved]) {
        NSMutableAttributedString *column=[NSMutableAttributedString new];
        BLReportLine(column,columns.count ? @"Saved order" : @"Current order",nil,nil);
        NSUInteger i=1;
        for (NSString *uid in order) {
            BLPart *p=[self.binder section:uid];
            BLReportLine(column,[NSString stringWithFormat:@"%lu.   %@",i++,p.title ?: @"Missing section"],p.data[@"synopsis"],nil);
        }
        [columns addObject:column];
    }
    BOOL safe=[self canOrder:saved];
    BLProjectReport(self.window,@"Chapter sequences",safe ? @"Apply the saved order as one undoable change." :
        @"Restoring requires an editable draft with exactly the same chapters.",columns,safe ? @"Apply Saved Order" : nil,nil,^(id action){
        if ([action isEqual:@"accept"] && safe) [self applyChapterOrder:saved];
    });
}
- (NSInteger)remainingDays:(NSString *)deadline weekdays:(NSString *)days from:(NSDate *)now {
    NSCalendar *calendar=[NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    NSDateFormatter *f=[NSDateFormatter new]; f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    f.calendar=calendar; f.dateFormat=@"yyyy-MM-dd"; f.lenient=NO;
    NSDate *end=[f dateFromString:deadline];
    if (!end || ![deadline isEqual:[f stringFromDate:end]]) return -1;
    NSDate *start=[calendar startOfDayForDate:now];
    NSInteger delta=[calendar components:NSCalendarUnitDay fromDate:start toDate:end options:0].day;
    if (delta<0) return -1;
    NSInteger result=0,weekday=[calendar component:NSCalendarUnitWeekday fromDate:start];
    for (NSInteger i=0;i<7;i++)
        if (delta>=i && [days containsString:@((weekday+i+5)%7+1).stringValue]) result+=1+(delta-i)/7;
    return result;
}
- (void)schedule {
    NSMutableDictionary *o=self.binder.options;
    BLProjectForm(self.window,@"Writing schedule",@[
        @[@"target",@"Draft goal in words",[self.binder.draft.data[@"target"] stringValue] ?: @"50000"],
        @[@"deadline",@"Finish by",o[@"deadline"] ?: today(),@"YYYY-MM-DD"],
        @[@"weekdays",@"Writing days · Monday is 1, Sunday is 7",o[@"weekdays"] ?: @"1, 2, 3, 4, 5"]],@"Calculate",^(NSDictionary *values) {
        NSInteger days=[self remainingDays:values[@"deadline"] weekdays:values[@"weekdays"] from:NSDate.date];
        NSInteger goal=[values[@"target"] integerValue];
        NSCharacterSet *invalid=[[NSCharacterSet characterSetWithCharactersInString:@"1234567, "] invertedSet];
        if (days<1 || goal<1 || goal>100000000 || ![@(goal).stringValue isEqual:values[@"target"]] ||
            [values[@"weekdays"] rangeOfCharacterFromSet:invalid].location!=NSNotFound) {
            BLMessage(self.window,@"Check your schedule",@"Enter a positive word goal, an upcoming YYYY-MM-DD date and at least one writing day in that period."); return;
        }
        NSInteger done=0;
        for (NSDictionary *section in self.sections) done+=BLTextCount([section[@"text"] string],0);
        NSInteger left=MAX(0,goal-done),daily=(left+days-1)/days;
        NSString *detail=[NSString stringWithFormat:@"%ld words remaining over %ld writing days. Apply this as the project and session word targets?",left,days];
        BLProjectReport(self.window,[NSString stringWithFormat:@"%ld words per writing day",daily],@"The deadline includes today and the final day.",@[[[NSAttributedString alloc] initWithString:detail]],@"Apply",nil,^(id key) {
            if (![key isEqual:@"accept"] || self.readOnly) return;
            o[@"deadline"]=values[@"deadline"]; o[@"weekdays"]=values[@"weekdays"];
            self.binder.draft.data[@"target"]=@(goal); self.binder.draft.data[@"targetUnit"]=@0;
            o[@"session"]=@(daily); o[@"sessionUnit"]=@0;
            [self updateTree]; [self notice];
        });
    });
}


- (BLReference *)mediaSource {
    if (BLMediaAvailable(self.asset)) {
        BLReference *ref=[BLReference new]; ref.part=self.part; ref.preview=self.asset;
        return ref;
    }
    for (BLReference *ref in self.references) if (BLMediaAvailable(ref.preview)) return ref;
    return nil;
}
- (void)mediaCommand:(NSString *)command {
    BLReference *ref=self.mediaSource;
    if (!ref) return;
    if ([command isEqual:@"mark"]) {
        if (self.readOnly) return;
        NSMutableOrderedSet *bookmarks=[NSMutableOrderedSet orderedSetWithArray:[self related:ref.part key:@"cues"]];
        [bookmarks addObject:[NSString stringWithFormat:@"%.2f",BLMaterialPosition(ref.preview)]];
        ref.part.data[@"cues"]=[bookmarks.array componentsJoinedByString:@","]; [self notice];
    } else if ([command isEqual:@"lastCue"]) {
        NSString *cue=[self related:ref.part key:@"cues"].lastObject;
        if (cue) BLControlMedia(ref.preview,[@"recall:" stringByAppendingString:cue]);
    } else BLControlMedia(ref.preview,command);
}
- (NSMenu *)sourceCommands {
    NSMenu *menu=[self menu:@"Research Tools"];
    [self tool:menu name:@"Source Details…" code:@"source"].enabled=!self.readOnly && !self.part.role;
    [self tool:menu name:@"Research Usage…" code:@"citations"];
    if (self.recognition) [self tool:menu name:[NSString stringWithFormat:@"Cancel Text Recognition   ·   %.0f%%",100*self.recognition.fractionCompleted] code:@"cancelOCR"];
    else [self tool:menu name:@"Recognize PDF Text on This Mac…" code:@"ocr"].enabled=!self.readOnly && [self.part.data[@"extension"] isEqual:@"pdf"];
    [self tool:menu name:@"Search Recognized Pages…" code:@"searchOCR"].enabled=[self.part.data[@"ocr"] length]>0;
    NSMenu *insert=[self menu:@"Insert Source Link"];
    for (BLPart *p in [self.binder group:@"research"].subtree)
        if (!p.folder && !p.role) [self tool:insert name:p.title code:[@"insertReference:" stringByAppendingString:p.uid]];
    NSMenuItem *add=[self item:menu title:@"Insert Source Link" key:@"links"];
    add.submenu=insert; add.enabled=insert.numberOfItems && self.activeWriting.editable;
    [menu addItem:NSMenuItem.separatorItem];
    BLReference *ref=self.mediaSource;
    for (NSArray *pair in @[@[@"Play or Pause    ⌃⌘K",@"play"],@[@"Rewind 5 Seconds    ⌃⌘H",@"rewind"],
            @[@"Bookmark Moment    ⌃⌘L",@"mark"],@[@"Replay Last Bookmark    ⌃⌘U",@"lastCue"]])
        [self tool:menu name:pair[0] code:pair[1]].enabled=ref && (!self.readOnly || ![pair[1] isEqual:@"mark"]);
    NSMenu *speed=[self menu:@"Speed"];
    for (NSString *n in @[@"0.5",@"0.75",@"1",@"1.25",@"1.5",@"2"])
        [self tool:speed name:[n stringByAppendingString:@"×"] code:[@"speed:" stringByAppendingString:n]];
    NSMenuItem *playback=[self item:menu title:@"Play at Speed" key:@"speed"]; playback.submenu=speed; playback.enabled=ref!=nil;
    NSMenu *moments=[self menu:@"Bookmarks"];
    for (NSString *value in [self related:ref.part key:@"cues"]) {
        NSInteger n=value.integerValue;
        [self tool:moments name:[NSString stringWithFormat:@"%ld:%02ld   ·   %@",n/60,n%60,ref.part.title] code:[@"recall:" stringByAppendingString:value]];
    }
    NSMenuItem *cues=[self item:menu title:@"Replay Bookmark" key:@"cues"]; cues.submenu=moments; cues.enabled=moments.numberOfItems>0;
    return menu;
}
- (BOOL)insertSource:(NSString *)uid at:(NSUInteger)offset {
    BLPart *p=[self.binder section:uid];
    if (!p || p.folder || ![[self.binder group:@"research"].subtree containsObject:p] || !self.activeWriting.editable || self.readOnly) return NO;
    double pos=BLMaterialPosition([self.previewCache objectForKey:p]);
    for (BLReference *ref in self.references) if (ref.part==p && !ref.snapshot) {
        pos=BLMaterialPosition(ref.preview);
        if ([ref.preview isKindOfClass:NSScrollView.class]) {
            NSTextView *v=[(NSScrollView *)ref.preview documentView];
            pos=[p.body paragraphRangeForRange:NSMakeRange(MIN(v.selectedRange.location,p.body.length),0)].location;
        }
    }
    NSString *title=[p.data[@"citation"] length] ? p.data[@"citation"] : p.title;
    NSString *address=[NSString stringWithFormat:@"breathless-source://ref/%@/%.2f",uid,pos];
    NSURL *url=[NSURL URLWithString:address];
    if (!url || url.pathComponents.count!=3) return NO;
    NSMutableDictionary *attrs=self.text.typingAttributes.mutableCopy;
    attrs[NSLinkAttributeName]=url;
    NSAttributedString *link=[[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"[%@]",title] attributes:attrs];
    [self.text insertText:link replacementRange:NSMakeRange(MIN(self.text.string.length,offset),0)];
    [attrs removeObjectForKey:NSLinkAttributeName]; self.text.typingAttributes=attrs;
    return YES;
}
- (NSURL *)sourceURL:(id)link {
    NSURL *url=[link isKindOfClass:NSURL.class] ? link : [link isKindOfClass:NSString.class] ? [NSURL URLWithString:link] : nil;
    if (![url.scheme isEqual:@"breathless-source"] || ![url.host isEqual:@"ref"] || url.pathComponents.count!=3) return nil;
    return url;
}
- (BOOL)followResearchLink:(id)link {
    NSURL *url=[self sourceURL:link]; if (!url) return NO;
    BLPart *part=[self.binder section:url.pathComponents[1]];
    if (!part || part.discarded) { BLMessage(self.window,@"Source unavailable",@"The linked item may be in manuscript Trash."); return YES; }
    double pos=MAX(0,[url.pathComponents[2] doubleValue]);
    if (!isfinite(pos)) pos=0;
    if (!part.asset) [self goToPart:part.uid offset:MIN(pos,part.body.length)];
    else { [self select:part mode:BLWriting record:YES]; if (self.part==part) BLSeekMaterial(self.asset,pos); }
    return YES;
}
- (void)usageReport {
    NSMutableDictionary *uses=[NSMutableDictionary dictionary];
    for (BLPart *p in self.storyScenes) {
        if (![self decodeText:p into:self.codec]) continue;
        [self.codec.textStorage enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0,self.codec.string.length) options:0
            usingBlock:^(id value,NSRange range,BOOL *stop){
            (void)range; (void)stop;
            NSString *uid=[self sourceURL:value].pathComponents[1];
            if (!uid) return;
            if (!uses[uid]) uses[uid]=[NSMutableOrderedSet orderedSet];
            [uses[uid] addObject:p];
        }];
    }
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    for (BLPart *p in [self.binder group:@"research"].subtree) if (!p.folder) {
        BLReportLine(out,p.title,[uses[p.uid] count] ? p.data[@"citation"] : @"Uncited",p.uid);
        for (BLPart *scene in uses[p.uid]) BLReportLine(out,[@"    ↳  " stringByAppendingString:scene.title],nil,scene.uid);
    }
    BLProjectReport(self.window,@"Research usage",@"Shows links inserted from Research into draft scenes.",@[out],nil,nil,^(id key) {
        [self goToPart:key offset:0];
    });
}
- (void)proofManuscript {
    NSMutableAttributedString *proof=[NSMutableAttributedString new]; NSMutableDictionary *sections=[NSMutableDictionary dictionary];
    NSArray *all=self.sections; if (!all) return;
    NSUInteger caret=self.text.selectedRange.location;
    for (NSDictionary *section in all) {
        BLReportLine(proof,section[@"title"],nil,section[@"uid"]);
        NSAttributedString *text=section[@"text"];
        NSUInteger base=proof.length;
        [proof appendAttributedString:text];
        [text.string enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByLines|NSStringEnumerationSubstringNotRequired
            usingBlock:^(NSString *line,NSRange range,NSRange enclosing,BOOL *stop) {
            (void)line; (void)enclosing; (void)stop;
            NSString *token=[NSString stringWithFormat:@"line%lu",sections.count];
            sections[token]=@[section[@"uid"],@(range.location)];
            if (range.length && [section[@"uid"] isEqual:self.part.uid] && caret>=range.location && caret<=NSMaxRange(range))
                [proof addAttribute:@"BLReportFocus" value:@"scroll" range:NSMakeRange(base+range.location,range.length)];
            [proof addAttribute:NSLinkAttributeName value:token range:NSMakeRange(base+range.location,range.length)];
        }];
        [proof appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n\n"]];
    }
    if (proof.length) [proof addAttribute:@"BLReadingProof" value:@YES range:NSMakeRange(0,proof.length)];
    BLProjectReport(self.window,@"Manuscript proof",@"Select a passage to edit it. Return to this line with ⌃⌘P.",@[proof],nil,nil,^(id token) {
        NSArray *target=sections[token]; [self goToPart:target ? target[0] : token offset:[target[1] unsignedIntegerValue]];
    });
}
static BOOL plannerInteger(NSString *value,NSInteger low,NSInteger high,NSInteger *result) {
    NSScanner *scan=[NSScanner scannerWithString:value ?: @""];
    return [scan scanInteger:result] && scan.isAtEnd && *result>=low && *result<=high;
}
- (void)authorAction:(NSString *)code {
    if (![self canNavigate]) return;
    BLPart *p=self.part; NSMutableDictionary *o=self.binder.options;
    if ([code isEqual:@"paneSize"]) {
        BLProjectForm(self.window,@"Pane sizes",@[
            @[@"left",@"Binder width in points (172–375)",@(lround(self.left)).stringValue],
            @[@"right",@"Inspector width in points (220–395)",@(lround(self.right)).stringValue],
            @[@"split",@"Editor share in split view (27–73%)",@(lround(self.split*100)).stringValue]],@"Apply",^(NSDictionary *values){
            NSInteger left=0,right=0,split=0;
            if (!plannerInteger(values[@"left"],172,375,&left) || !plannerInteger(values[@"right"],220,395,&right) ||
                !plannerInteger(values[@"split"],27,73,&split)) {
                BLMessage(self.window,@"Check pane sizes",@"Use a whole number within each displayed range."); return;
            }
            self.left=left; self.right=right; self.split=split/100.0; self.needsLayout=YES;
        }); return;
    }
    if ([code isEqual:@"cardPosition"] && !self.readOnly) {
        NSRect frame=[self.cards cardFrame:p];
        if (self.mode!=BLCorkboard || self.cards.cardLayout!=1 || NSIsEmptyRect(frame)) { NSBeep(); return; }
        BLProjectForm(self.window,@"Position card",@[
            @[@"x",@"From the left in points (0–20,000)",@(lround(NSMinX(frame))).stringValue],
            @[@"y",@"From the top in points (0–20,000)",@(lround(NSMinY(frame))).stringValue]],@"Move",^(NSDictionary *values){
            NSInteger x=0,y=0;
            if (!plannerInteger(values[@"x"],0,20000,&x) || !plannerInteger(values[@"y"],0,20000,&y)) {
                BLMessage(self.window,@"Check card coordinates",@"Enter whole numbers from 0 to 20000 without separators."); return;
            }
            if (self.readOnly || p!=self.part || ![self.cards placeCard:p at:NSMakePoint(x,y)]) NSBeep();
        }); return;
    }
    if ([code isEqual:@"returnAnnotation"]) { [self endAnnotationJump:YES]; return; }
    if ([code hasPrefix:@"annotation:"]) {
        NSString *key=[code substringFromIndex:11];
        for (NSDictionary *row in self.nativeAnnotations) if ([row[@"id"] isEqual:key] || [row[@"anchor"] isEqual:key]) {
            [self visitAnnotation:row]; break;
        }
        return;
    }
    if ([code isEqual:@"cancelOCR"]) { [self.recognition cancel]; return; }
    if ([code isEqual:@"ocr"] && !self.readOnly && !self.recognition && [p.data[@"extension"] isEqual:@"pdf"]) {
        BLChoice(self.window,@"Recognize text in this PDF?",@"Vision runs on this Mac and saves a separate search index in your manuscript. Cancel from Research Tools at any time.",@"Recognize",@"Cancel",^(BOOL yes){
            if (!yes) return;
            __weak BLManuscriptEditor *writer=self;
            self.recognition=BLRecognizeScan(p,^(NSString *result,NSError *error) {
                BLManuscriptEditor *me=writer;
                if ([me.binder section:p.uid]!=p || me.readOnly || !me.recognition) return;
                BOOL cancelled=me.recognition.cancelled;
                me.recognition=nil;
                if (cancelled) return;
                if (result) { p.data[@"ocr"]=result; [me notice]; [me updateTree]; }
                if (!me.window.attachedSheet) BLMessage(me.window,result ? @"PDF indexed" : @"Text recognition failed",
                    error.localizedDescription ?: @"Search the project or select Search Recognized Pages in Research Tools.");
            });
        }); return;
    }
    if ([code isEqual:@"searchOCR"]) {
        BLTextPrompt(self.window,@"Search recognized pages",@"Leave blank to see every page.",@"",^(NSString *query) {
            NSMutableAttributedString *report=[NSMutableAttributedString new]; NSUInteger i=0;
            for (NSString *page in [p.data[@"ocr"] componentsSeparatedByString:@"\f"]) {
                i++;
                if (query.length && ![page localizedStandardContainsString:query]) continue;
                BLReportLine(report,[NSString stringWithFormat:@"Page %lu",i],page,@(i).stringValue);
            }
            if (!report.length) BLReportLine(report,@"No matching pages",nil,nil);
            BLProjectReport(self.window,p.title,@"Select a page number to view the original scan.",@[report],nil,nil,^(id key) {
                if (self.part==p && [key integerValue]>0) BLSeekMaterial(self.asset,[key integerValue]);
            });
        }); return;
    }
    if ([code isEqual:@"proof"]) { [self proofManuscript]; return; }
    if ([code isEqual:@"timeline"]) {
        void (^change)(BLPart *,NSString *)=^(BLPart *scene,NSString *date) {
            if (self.readOnly) return;
            scene.data[@"storyDate"]=date; [self notice];
        };
        BLProjectTimeline(self.window,self.timeline,self.readOnly ? nil : change,^(NSString *uid){
            if (self.readOnly) [self goToPart:uid offset:0];
            else [self chooseStoryDate:[self.binder section:uid]];
        }); return;
    }
    if ([@[@"pace",@"appearances",@"glossary",@"scriptNav"] containsObject:code]) { [self showChart:code]; return; }
    if ([@[@"play",@"rewind",@"mark",@"lastCue"] containsObject:code] || [code hasPrefix:@"recall:"] || [code hasPrefix:@"speed:"]) {
        [self mediaCommand:code]; return;
    }
    if ([code isEqual:@"citations"]) { [self usageReport]; return; }
    if ([code isEqual:@"compareOrder"]) { [self compareOrders]; return; }
    if ([code hasPrefix:@"filter:"]) {
        self.planFilter=[code isEqual:@"filter:all"] ? nil : [code substringFromIndex:7];
        self.search.stringValue=self.query=@""; self.collection=nil;
        [self updateTree]; [self run:@"findProject"]; return;
    }
    if ([code hasPrefix:@"board:"]) {
        self.boardFilter=code.length>6 ? [code substringFromIndex:6] : nil;
        [self select:p mode:BLCorkboard record:NO]; return;
    }
    if ([code isEqual:@"fitBoard"]) { [self.cards fitBoard]; return; }
    if ([code isEqual:@"resetBoard"]) { [self.cards resetBoard]; return; }
    if ([code isEqual:@"divider"] || [code isEqual:@"clearBreaks"]) {
        NSMutableSet *dividers=self.cards.dividers.mutableCopy ?: [NSMutableSet set];
        if ([code isEqual:@"clearBreaks"]) [dividers removeAllObjects];
        else if ([dividers containsObject:p.uid]) [dividers removeObject:p.uid];
        else [dividers addObject:p.uid];
        self.cards.dividers=dividers; [self showOverview]; return;
    }
    if (self.readOnly) return;
    if ([code hasPrefix:@"insertReference:"]) { [self insertSource:[code substringFromIndex:16] at:self.text.selectedRange.location]; return; }
    if ([code isEqual:@"merge"]) { [self previewMerge]; return; }
    if ([code isEqual:@"schedule"]) { [self schedule]; return; }
    if ([code isEqual:@"saveOrder"]) { o[@"chapterOrder"]=[self.chapterIds componentsJoinedByString:@","]; [self notice]; return; }
    if ([code isEqual:@"undoOrder"]) { if (self.sequenceUndo.canUndo) [self.sequenceUndo undo]; return; }
    if ([code isEqual:@"redoOrder"]) { if (self.sequenceUndo.canRedo) [self.sequenceUndo redo]; return; }
    if ([code isEqual:@"date"]) { [self chooseStoryDate:p]; return; }
    if ([code isEqual:@"thread"]) {
        BLTextPrompt(self.window,@"Story thread",@"Use the same name for related scenes.",p.data[@"thread"] ?: @"",^(NSString *s) {
            p.data[@"thread"]=trim(s); [self notice]; [self showOverview];
        }); return;
    }
    if ([code isEqual:@"source"]) {
        BLProjectForm(self.window,@"Source details",@[@[@"creator",@"Creator",p.data[@"creator"] ?: @""],
            @[@"published",@"Publication date",p.data[@"published"] ?: @""],@[@"pages",@"Page range",p.data[@"pages"] ?: @""],
            @[@"citation",@"Citation key",p.data[@"citation"] ?: @""]],@"Save",^(NSDictionary *d) {
            [p.data addEntriesFromDictionary:d]; [self notice];
        }); return;
    }
    if ([code isEqual:@"term"]) {
        BLProjectForm(self.window,@"Add glossary term",@[@[@"preferred",@"Preferred spelling",@""],@[@"aliases",@"Alternate spellings, separated by commas",@""]],@"Add",^(NSDictionary *d) {
            if (![d[@"preferred"] length]) return;
            NSMutableArray *row=[NSMutableArray arrayWithObject:d[@"preferred"]];
            for (NSString *alias in [d[@"aliases"] componentsSeparatedByString:@","]) if (trim(alias).length) [row addObject:trim(alias)];
            o[@"glossary"]=[NSString stringWithFormat:@"%@%@\n",o[@"glossary"] ?: @"",[row componentsJoinedByString:@"|"]];
            [self notice];
        }); return;
    }
    NSArray *parts=[code componentsSeparatedByString:@":"];
    if ([code hasPrefix:@"link:"] && parts.count==3 && [@[@"cast",@"places"] containsObject:parts[1]]) {
        NSMutableArray *links=[[self related:p key:parts[1]] mutableCopy];
        if ([links containsObject:parts[2]]) [links removeObject:parts[2]]; else [links addObject:parts[2]];
        p.data[parts[1]]=[links componentsJoinedByString:@","];
    } else if ([code hasPrefix:@"color:"] && parts.count==3) {
        NSString *key=[NSString stringWithFormat:@"%@:%@",parts[1],p.data[parts[1]]];
        NSMutableDictionary *colors=self.tree.palette.mutableCopy ?: [NSMutableDictionary dictionary];
        if ([parts[2] isEqual:@"Automatic"]) [colors removeObjectForKey:key]; else colors[key]=parts[2];
        o[@"labelColors"]=[[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:colors options:0 error:NULL] encoding:NSUTF8StringEncoding];
        [self loadStoryOptions];
    } else if ([code isEqual:@"binderCounts"] || [code isEqual:@"binderProgress"]) {
        o[code]=@(![o[code] boolValue]); [self loadStoryOptions];
    } else if ([code hasPrefix:@"density:"]) {
        o[@"density"]=@([parts.lastObject integerValue]); [self loadStoryOptions];
    } else return;
    [self updateTree]; [self showOverview]; [self notice];
}

- (BOOL)navigationPaneVisible { return !self.search.hidden; }
- (NSDictionary *)workspaceState {
    if (!self.part || self.recovery) return @{};
    [self rememberScenePosition];
    NSRange selection=self.text.selectedRange; NSPoint origin=self.scroll.documentVisibleRect.origin;
    NSMutableArray *references=[NSMutableArray array];
    for (BLReference *ref in self.references) if (!ref.snapshot && ref.part.uid) [references addObject:ref.part.uid];
    return @{@"part":self.part.uid,@"mode":@(self.mode),@"left":@(self.left),@"right":@(self.right),
        @"split":@(self.split),@"zoom":@(self.zoom),@"manualZoom":@(self.manualZoom),
        @"caret":@(selection.location),@"length":@(selection.length),@"scrollX":@(origin.x),@"scrollY":@(origin.y),
        @"treeOff":@(self.treeOff),@"inspectorOff":@(self.inspectorOff),@"barOff":@(self.barOff),
        @"showTree":@(self.showTree),@"showInspector":@(self.showInspector),@"inspectorPage":@(self.inspector.activePage),
        @"treeState":self.tree.viewState,@"cardState":self.cards.viewState,@"outlineState":self.outline.viewState,
        @"references":references,@"assetPosition":@(BLMaterialPosition(self.asset)),@"scenePlaces":self.scenePlaces.copy ?: @{},
        @"binderScope":self.scopedFolder ?: @""};
}
- (void)restoreWorkspace:(NSDictionary *)state {
    if (![state isKindOfClass:NSDictionary.class] || self.recovery || ![state[@"part"] isKindOfClass:NSString.class]) return;
    BLPart *p=[self.binder section:state[@"part"]];
    if (!p || p.discarded || ![self canNavigate]) return;
    double (^number)(NSString *,double)=^double(NSString *key,double fallback){
        id value=state[key]; return [value isKindOfClass:NSNumber.class] && isfinite([value doubleValue]) ? [value doubleValue] : fallback;
    };
    self.left=MIN(600,MAX(170,number(@"left",232))); self.right=MIN(600,MAX(212,number(@"right",260)));
    self.split=MIN(.85,MAX(.15,number(@"split",.54))); self.zoom=MIN(3,MAX(.42,number(@"zoom",1.22)));
    self.manualZoom=number(@"manualZoom",0)!=0; self.treeOff=number(@"treeOff",0)!=0;
    self.inspectorOff=number(@"inspectorOff",0)!=0; self.barOff=number(@"barOff",0)!=0;
    self.showTree=number(@"showTree",0)!=0; self.showInspector=number(@"showInspector",0)!=0;
    for (BLReference *ref in self.references) [ref removeFromSuperview];
    [self.references removeAllObjects];
    [self select:p mode:MIN(BLOutliner,MAX(BLWriting,number(@"mode",BLWriting))) record:NO];
    [self restoreScenePositions:state[@"scenePlaces"]];
    self.scopedFolder=[state[@"binderScope"] isKindOfClass:NSString.class] ? state[@"binderScope"] : nil;
    [self updateTree];
    if (self.mode==BLWriting && NSWidth(self.bounds)>=480 && [state[@"references"] isKindOfClass:NSArray.class]) {
        for (NSString *uid in state[@"references"]) {
            if (![uid isKindOfClass:NSString.class]) continue;
            BLPart *ref=[self.binder section:uid];
            if (ref && !ref.discarded) [self addReference:ref snapshot:nil];
            if (self.references.count==3) break;
        }
    }
    [self.inspector showPage:MIN(4,MAX(0,number(@"inspectorPage",0)))];
    self.needsLayout=YES; [self layoutSubtreeIfNeeded];
    [self.tree restoreViewState:state[@"treeState"]]; [self.outline restoreViewState:state[@"outlineState"]];
    [self.cards restoreViewState:state[@"cardState"]];
    if (self.asset) BLSeekMaterial(self.asset,number(@"assetPosition",0));
    else if (self.mode==BLWriting) {
        NSUInteger location=MIN(self.text.string.length,MAX(0,number(@"caret",0)));
        NSUInteger length=MIN(self.text.string.length-location,MAX(0,number(@"length",0)));
        self.text.selectedRange=NSMakeRange(location,length);
        [self.text scrollPoint:NSMakePoint(number(@"scrollX",0),number(@"scrollY",0))];
        [self.text syncCaret];
    }
}
- (void)cyclePane:(BOOL)reverse {
    [self layoutSubtreeIfNeeded];
    NSMutableArray<NSView *> *panes=[NSMutableArray array];
    if (!self.tree.hidden) [panes addObject:self.tree.focusTarget];
    else if (!self.projectResults.hidden) [panes addObject:self.projectResults.table];
    if (self.mode==BLWriting) [panes addObject:self.asset ?: self.text];
    else [panes addObject:self.mode==BLCorkboard ? self.cards.focusTarget : self.outline.focusTarget];
    for (BLReference *ref in self.references) if (!ref.hidden)
        [panes addObject:[ref.preview isKindOfClass:NSScrollView.class] ? [(NSScrollView *)ref.preview documentView] : ref.preview];
    if (!self.inspector.hidden && self.inspector.focusTarget) [panes addObject:self.inspector.focusTarget];
    NSResponder *r=self.window.firstResponder;
    if ([r isKindOfClass:NSTextView.class] && [(NSTextView *)r isFieldEditor]) r=(NSResponder *)[(NSTextView *)r delegate];
    NSInteger n=panes.count,index=reverse ? 0 : -1;
    for (NSInteger i=0;i<n;i++) if (r==panes[i] || ([r isKindOfClass:NSView.class] && [(NSView *)r isDescendantOf:panes[i]])) index=i;
    if ([r isKindOfClass:NSView.class] && [(NSView *)r isDescendantOf:self.inspector]) index=n-1;
    for (NSInteger j=1;j<=n;j++) {
        NSView *pane=panes[(index+(reverse ? -j : j)+n)%n];
        if (!pane.hiddenOrHasHiddenAncestor && [self.window makeFirstResponder:pane]) break;
    }
}

- (NSString *)scrivAnchor:(id)link {
    NSString *url=[[link description] lowercaseString];
    return [url hasPrefix:@"scrivcmt://"] ? [[url substringFromIndex:11] stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/"]] : nil;
}
- (NSArray<NSDictionary *> *)nativeAnnotations {
    if (!self.activeWriting || ![self.binder.options[@"scrivPackage"] length]) return @[];
    NSArray<NSValue *> *ranges=self.ranges;
    if (ranges.count!=self.loaded.count) return @[];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSUInteger i=0;i<self.loaded.count;i++) {
        BLPart *part=self.loaded[i];
        NSDictionary *notes=nil;
        if ([part.data[@"scrivComments"] length]) {
            id decoded=[NSJSONSerialization JSONObjectWithData:[part.data[@"scrivComments"] dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
            if ([decoded isKindOfClass:NSDictionary.class]) notes=decoded;
        }
        // The same native comment ID can occur in two sections of an Edit
        // Together view, or on two disjoint ranges within one section.
        [self.text.textStorage enumerateAttribute:NSLinkAttributeName inRange:ranges[i].rangeValue options:0
            usingBlock:^(id link,NSRange r,BOOL *stop) {
            (void)stop;
            NSString *key=[self scrivAnchor:link]; if (!key.length) return;
            NSString *body=[notes[key] isKindOfClass:NSString.class] ? notes[key] : @"Linked Scrivener annotation. Open the original project to read its contents.";
            NSString *token=[NSString stringWithFormat:@"%@/%lu/%@",part.uid,r.location,key];
            [rows addObject:@{@"quote":[self.text.string substringWithRange:r],@"text":body,@"id":token,
                @"anchor":key,@"range":[NSValue valueWithRange:r]}];
        }];
    }
    return rows;
}

- (void)clearAnnotationMark {
    if (!self.annotationMark.length) return;
    NSLayoutManager *layout=self.text.layoutManager;
    NSRange region=NSIntersectionRange(self.annotationMark,NSMakeRange(0,self.text.string.length));
    for (NSUInteger i=region.location;i<NSMaxRange(region);) {
        NSRange span;
        NSColor *old=[layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&span];
        span=NSIntersectionRange(span,region);
        if ([old isEqual:BLRGB(0xFDE7AE)]) [layout removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:span];
        i=MAX(i+1,NSMaxRange(span));
    }
    self.annotationMark=NSMakeRange(0,0);
}
- (void)endAnnotationJump:(BOOL)restore {
    NSDictionary *saved=self.annotationOrigin;
    if (!saved) return;
    [self clearAnnotationMark];
    self.annotationOrigin=nil;
    [self.inspector revealAnnotation:nil];
    if (!restore || !self.activeWriting || ![saved[@"section"] isEqual:self.part.uid]) return;
    self.inspectorOff=[saved[@"inspectorOff"] boolValue];
    self.showInspector=[saved[@"showInspector"] boolValue];
    self.showTree=[saved[@"showTree"] boolValue];
    [self.inspector showPage:[saved[@"page"] integerValue]];
    self.needsLayout=YES; [self focusEditor];
    NSRange range=[saved[@"selection"] rangeValue];
    if (NSMaxRange(range)<=self.text.string.length) self.text.selectedRange=range;
    [self.text scrollPoint:[saved[@"origin"] pointValue]];
    [self.text syncCaret];
}
- (void)visitAnnotation:(NSDictionary *)row {
    if (!row || !self.activeWriting) return;
    NSRange range=[row[@"range"] rangeValue];
    if (!range.length || NSMaxRange(range)>self.text.string.length) return;
    if (!self.annotationOrigin) self.annotationOrigin=@{@"selection":[NSValue valueWithRange:self.text.selectedRange],
        @"origin":[NSValue valueWithPoint:self.text.visibleRect.origin],@"section":self.part.uid,
        @"page":@(self.inspector.activePage),@"inspectorOff":@(self.inspectorOff),
        @"showInspector":@(self.showInspector),@"showTree":@(self.showTree)};
    [self clearAnnotationMark];
    if (self.inspector.hidden) [self run:@"inspect"];
    [self.inspector showAnnotations:self.nativeAnnotations];
    [self.inspector revealAnnotation:row[@"id"]];
    [self focusEditor]; self.text.selectedRange=range; [self.text scrollRangeToVisible:range];
    // Temporary attributes stay out of the scene archive and preserve existing
    // Find and discussion marks. The selection still marks those intersections.
    NSLayoutManager *layout=self.text.layoutManager;
    self.annotationMark=range;
    for (NSUInteger i=range.location;i<NSMaxRange(range);) {
        NSRange span;
        id old=[layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&span];
        span=NSIntersectionRange(span,range);
        if (!old && span.length) [layout addTemporaryAttribute:NSBackgroundColorAttributeName value:BLRGB(0xFDE7AE) forCharacterRange:span];
        i=MAX(i+1,NSMaxRange(span));
    }
    [self.text showFindIndicatorForRange:range];
}
