// Narrative planning stays with each binder item. Reports use stable IDs,
// so moving chapters does not invalidate a scene, character or plot link.
static NSArray<NSString *> *storyList(NSString *value,NSString *separatorText) {
    NSMutableArray *items=[NSMutableArray array];
    for (NSString *piece in [value componentsSeparatedByString:separatorText]) if (trim(piece).length) [items addObject:trim(piece)];
    return items;
}
static NSArray *storyFields(NSDictionary *data,NSArray *specs) {
    NSMutableArray *fields=[NSMutableArray array];
    for (NSArray *spec in specs) {
        NSString *key=spec[0];
        id value=[spec.lastObject isKindOfClass:NSNumber.class] ? @([data[key] boolValue]) : (data[key] ?: @"");
        [fields addObject:@[key,spec[1],value,spec.count==3 ? spec[2] : @""]];
    }
    return fields;
}
static void saveStoryFields(NSMutableDictionary *data,NSDictionary *values) {
    for (NSString *key in values) {
        NSString *value=[values[key] description];
        if (value.length) data[key]=value;
        else [data removeObjectForKey:key];
    }
}
- (void)addWritingGroup:(NSString *)name menu:(NSMenu *)menu prefix:(NSString *)prefix rows:(NSArray *)rows {
    NSMenu *m=[self menu:name];
    [self item:menu title:name key:prefix].submenu=m;
    for (NSArray *spec in rows) {
        if (!spec.count) { [m addItem:NSMenuItem.separatorItem]; continue; }
        NSMenuItem *i=[self item:m title:spec[1] key:[prefix stringByAppendingString:spec[0]]];
        i.enabled=spec.count<3 || (!self.readOnly && (![spec[2] isEqual:@"scene"] || [self.storyScenes containsObject:self.part]));
    }
}
- (void)addContinuity:(NSMenu *)menu {
    [self addWritingGroup:@"Story Development" menu:menu prefix:@"arc:" rows:@[
        @[@"scene",@"Plan This Scene…",@"scene"],@[@"handoff",@"Scene Handoff…",@"scene"],
        @[@"familyEdit",@"Character Relationships…",@"edit"],@[@"calendar",@"Fictional Calendar…",@"edit"],@[],
        @[@"view",@"Viewpoint Runs…"],@[@"thread",@"Plot Grid…"],@[@"tension",@"Tension Curves…"],
        @[@"promise",@"Open Questions…"],@[@"facts",@"Character Knowledge…"],@[@"family",@"Family Tree…"],
        @[@"time",@"Chronology & Overlaps…"],@[@"handoffs",@"Handoff Review…"],@[],
        @[@"edges",@"Chapter Openings & Endings…"],@[@"summary",@"Draft Synopsis…"]]];
}
static BLPart *chapterOf(BLPart *p,BLBinder *book) {
    while (p.parent && p.parent!=book.draft && p.parent!=book.root) p=p.parent;
    return p;
}
static BOOL validFantasyCalendar(NSString *spec,NSString *eras) {
    NSArray *months=storyList(spec,@",");
    if (!months.count) return !trim(eras).length;
    if (months.count>60 || storyList(eras,@",").count>100) return NO;
    NSMutableSet *names=[NSMutableSet set];
    for (NSString *value in months) {
        NSArray *pair=storyList(value,@"=");
        NSInteger days=0;
        if (pair.count!=2 || !plannerInteger(pair[1],1,1000,&days) || [names containsObject:pair[0]]) return NO;
        [names addObject:pair[0]];
    }
    return YES;
}
// Civil dates are counted in UTC. A fictional year has the sum of its
// configured month lengths. Eras are ordered, each with its own year zero.
static NSNumber *storyStamp(NSDictionary *data,NSDictionary *options,NSString **display) {
    NSString *date=data[@"storyDate"],*clock=[data[@"sceneTime"] length] ? data[@"sceneTime"] : @"00:00";
    NSArray *pair=[clock componentsSeparatedByString:@":"];
    NSInteger hour=0,minute=0;
    if (pair.count!=2 || !plannerInteger(pair[0],0,23,&hour) || !plannerInteger(pair[1],0,59,&minute)) return nil;
    if (![data[@"fictionDate"] length]) {
        if (!date.length) return nil;
        NSDateFormatter *f=[NSDateFormatter new];
        f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; f.timeZone=[NSTimeZone timeZoneForSecondsFromGMT:0];
        f.dateFormat=@"yyyy-MM-dd"; NSDate *day=[f dateFromString:date]; if (!day) return nil;
        if (display) *display=[NSString stringWithFormat:@"%@  %@",date,clock];
        return @((NSInteger)(day.timeIntervalSince1970/60)+hour*60+minute);
    }
    NSString *months=options[@"fantasyMonths"],*eras=options[@"fantasyEras"];
    NSArray *fields=storyList(data[@"fictionDate"],@"/"), *calendar=storyList(months,@","),*names=storyList(eras,@",");
    if (!validFantasyCalendar(months,eras) || fields.count!=(names.count ? 4 : 3)) return nil;
    NSInteger year=0,month=0,day=0;
    if (!plannerInteger(fields[0],0,999999,&year) || !plannerInteger(fields[1],1,calendar.count,&month)) return nil;
    NSUInteger era=names.count ? [names indexOfObject:fields[3]] : 0;
    if (era==NSNotFound) return nil;
    NSInteger yearSize=0,start=0;
    for (NSInteger i=0;i<(NSInteger)calendar.count;i++) {
        NSArray *components=storyList(calendar[i],@"="); NSInteger length=[components[1] integerValue];
        if (i==month-1) {
            if (!plannerInteger(fields[2],1,length,&day)) return nil;
            start=yearSize+day-1;
            if (display) *display=[NSString stringWithFormat:@"%ld %@ %ld %@  %@",(long)day,components[0],(long)year,names.count ? fields[3]:@"",clock];
        }
        yearSize+=length;
    }
    return @((((NSInteger)era*1000000+year)*yearSize+start)*1440+hour*60+minute);
}
- (void)storyForm:(NSString *)mode {
    BLPart *p=self.part; BLBinder *book=self.binder;
    if (self.readOnly) return;
    if ([mode isEqual:@"calendar"]) {
        BLProjectForm(self.window,@"Fictional calendar",storyFields(book.options,@[
            @[@"fantasyMonths",@"Months in order, with days in each",@"Frost=30, Dawn=25, Sun=40"],
            @[@"fantasyEras",@"Eras in order, optional",@"Before, After"]]),@"Save",^(NSDictionary *v){
            if (!validFantasyCalendar(v[@"fantasyMonths"],v[@"fantasyEras"])) {
                BLMessage(self.window,@"Check the calendar",@"Give every month a unique name and 1–1,000 days. Separate months with commas."); return;
            }
            if (self.binder!=book) return;
            saveStoryFields(book.options,v); [self notice];
        }); return;
    }
    NSArray *specs=nil; NSString *title=nil; NSMutableArray *rows=[NSMutableArray array];
    if ([mode isEqual:@"familyEdit"]) {
        if (![[book group:@"characters"].subtree containsObject:p] || p.folder || p.asset) {
            BLMessage(self.window,@"Select a character",@"Open a character sheet under Characters first."); return;
        }
        title=p.title;
        [rows addObject:@[@"aliases",@"Other names",p.data[@"aliases"] ?: @""]];
        for (BLPart *q in [book group:@"characters"].subtree) if (!q.folder && !q.asset && q!=p)
            [rows addObject:@[[@"relation." stringByAppendingString:q.uid],[@"Relationship to " stringByAppendingString:q.title],
                p.data[[@"relation." stringByAppendingString:q.uid]] ?: @"",@"Child of, parent of, sibling of, partner of…"]];
    } else if (![self.storyScenes containsObject:p]) return;
    else if ([mode isEqual:@"handoff"]) {
        title=@"Scene handoff";
        specs=@[@[@"whereCast",@"Characters and final positions",@"Ada at the gate, Ivo aboard"],
            @[@"whereProps",@"Props and their owners",@"The key stays with Ada"],
            @[@"whereChoices",@"Decisions left open",@"Whether to send the letter"],
            @[@"castChecked",@"Character positions checked",@YES],@[@"propsChecked",@"Props checked",@YES],@[@"decisionsChecked",@"Open decisions checked",@YES]];
    } else {
        title=@"Plan this scene";
        specs=@[@[@"viewpoint",@"Viewpoint"],@[@"thread",@"Plot thread"],@[@"plotBeat",@"Beat in this thread"],
            @[@"tension",@"Tension from 0 to 10"],@[@"storyDate",@"Story date",@"YYYY-MM-DD"],
            @[@"sceneTime",@"Start time",@"14:30"],@[@"sceneDuration",@"Duration in minutes"],
            @[@"fictionDate",@"Fictional date, overrides story date",@"Year/month/day or year/month/day/era"],
            @[@"memoryDate",@"Remembered date for a flashback"],@[@"promise",@"Questions introduced, separated by semicolons"],
            @[@"clue",@"Questions with new clues, matching names"],@[@"resolved",@"Questions resolved, matching names"],
            @[@"learns",@"New knowledge, separated by semicolons",@"Ada | the gate is locked"],
            @[@"depends",@"Dialogue depends on",@"Ada | the gate is locked"],
            @[@"spoiler",@"This scene’s summary contains spoilers",@YES]];
    }
    if (specs) [rows addObjectsFromArray:storyFields(p.data,specs)];
    BLProjectForm(self.window,title,rows,@"Save",^(NSDictionary *v) {
        if (self.binder!=book || self.readOnly || [book section:p.uid]!=p) return;
        NSInteger n=0;
        if (([v[@"sceneDuration"] length] && !plannerInteger(v[@"sceneDuration"],1,5256000,&n)) ||
            ([v[@"tension"] length] && !plannerInteger(v[@"tension"],0,10,&n)) ||
            (([v[@"storyDate"] length] || [v[@"fictionDate"] length] || [v[@"sceneTime"] length]) && !storyStamp(v,book.options,NULL))) {
            BLMessage(self.window,@"Check the scene plan",@"Use a valid date and time, positive whole minutes and tension from 0 to 10. Define fictional months first."); return;
        }
        saveStoryFields(p.data,v); [self notice]; [self inspectPart];
    });
}
static NSImage *tensionChart(NSArray<BLPart *> *scenes,NSArray *names) {
    NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(482,156)];
    [image lockFocus];
    for (NSInteger t=0;t<=10;t+=2) {
        CGFloat y=12+t*13; [NSColor.separatorColor setStroke]; [NSBezierPath strokeLineFromPoint:NSMakePoint(24,y) toPoint:NSMakePoint(470,y)];
        [@(t).stringValue drawAtPoint:NSMakePoint(3,y-6) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:10],NSForegroundColorAttributeName:muted()}];
    }
    for (NSUInteger i=0;i<MIN(2,names.count);i++) {
        NSBezierPath *curve=[NSBezierPath bezierPath]; curve.lineWidth=2;
        [(i ? NSColor.systemOrangeColor : NSColor.systemBlueColor) set]; BOOL found=NO;
        for (NSUInteger n=0;n<scenes.count;n++) {
            NSDictionary *d=scenes[n].data;
            if (![d[@"tension"] length] || ![(d[@"thread"] ?: @"") isEqual:names[i]]) continue;
            CGFloat x=26+442*n/(CGFloat)MAX(1,scenes.count-1),y=12+13*MAX(0,MIN(10,[d[@"tension"] integerValue]));
            NSPoint point=NSMakePoint(x,y);
            if (!found) [curve moveToPoint:point]; else [curve lineToPoint:point];
            [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-3,y-3,6,6)] fill]; found=YES;
        }
        [curve stroke];
    }
    [image unlockFocus]; return image;
}
static void familyBranch(NSMutableAttributedString *out,BLPart *p,NSArray *people,NSMutableSet *visited,NSUInteger depth,NSString *relation) {
    if ([visited containsObject:p.uid] || depth>32) return;
    [visited addObject:p.uid];
    NSString *lead=[@"" stringByPaddingToLength:depth*4 withString:@" " startingAtIndex:0];
    NSMutableArray *details=[NSMutableArray array];
    if ([p.data[@"aliases"] length]) [details addObject:[@"Also known as " stringByAppendingString:p.data[@"aliases"]]];
    for (BLPart *other in people) {
        NSString *label=p.data[[@"relation." stringByAppendingString:other.uid]];
        if (label.length) [details addObject:[NSString stringWithFormat:@"%@ %@",label,other.title]];
    }
    BLReportLine(out,[NSString stringWithFormat:@"%@%@%@%@",lead,depth ? @"↳  " : @"",p.title,relation.length ? [@"  ·  " stringByAppendingString:relation] : @""],
        [details componentsJoinedByString:@"   ·   "],p.uid);
    for (BLPart *q in people) {
        NSString *label=q.data[[@"relation." stringByAppendingString:p.uid]];
        if ([label.lowercaseString hasPrefix:@"child"] || [[p.data[[@"relation." stringByAppendingString:q.uid]] lowercaseString] hasPrefix:@"parent"])
            familyBranch(out,q,people,visited,depth+1,@"child");
    }
}
- (NSArray *)sceneOverlaps {
    NSMutableArray *conflicts=[NSMutableArray array], *active=[NSMutableArray array];
    NSMutableDictionary *starts=[NSMutableDictionary dictionary];
    for (BLPart *p in self.storyScenes) {
        NSNumber *minute=storyStamp(p.data,self.binder.options,NULL);
        if (!minute || [p.data[@"sceneDuration"] integerValue]<=0 || ![p.data[@"places"] length] || ![p.data[@"cast"] length]) continue;
        starts[p.uid]=minute;
        [active addObject:p];
    }
    [active sortUsingComparator:^NSComparisonResult(BLPart *a,BLPart *b){ return [starts[a.uid] compare:starts[b.uid]]; }];
    for (NSUInteger i=0;i<active.count;i++) {
        BLPart *a=active[i]; NSSet *cast=[NSSet setWithArray:[self related:a key:@"cast"]], *places=[NSSet setWithArray:[self related:a key:@"places"]];
        for (NSUInteger j=i+1;j<active.count;j++) {
            BLPart *b=active[j];
            if ([starts[b.uid] integerValue]-[starts[a.uid] integerValue]>=MIN(5256000,[a.data[@"sceneDuration"] integerValue])) break;
            if (([a.data[@"fictionDate"] length]>0)!=([b.data[@"fictionDate"] length]>0) ||
                [places intersectsSet:[NSSet setWithArray:[self related:b key:@"places"]]]) continue;
            for (NSString *person in [self related:b key:@"cast"]) if ([cast containsObject:person])
                [conflicts addObject:@[a,b,[self.binder section:person].title ?: person]];
        }
    }
    return conflicts;
}


- (NSAttributedString *)narrativeReport:(NSString *)mode options:(NSDictionary *)settings {
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    NSArray<BLPart *> *scenes=self.storyScenes, *chapters=self.binder.draft.children;
    if ([mode isEqual:@"view"]) {
        NSMutableArray *runs=[NSMutableArray array];
        for (BLPart *chapter in chapters) {
            NSMutableOrderedSet *set=[NSMutableOrderedSet orderedSet];
            for (BLPart *s in chapter.subtree) if ([s.data[@"viewpoint"] length]) [set addObject:s.data[@"viewpoint"]];
            NSString *person=set.count ? [set.array componentsJoinedByString:@" / "] : @"Unassigned";
            if (![runs.lastObject[0] isEqual:person]) [runs addObject:@[person,[NSMutableArray array]]];
            [runs.lastObject[1] addObject:chapter];
        }
        NSUInteger longest=1;
        for (NSArray *row in runs) longest=MAX(longest,[row[1] count]);
        for (NSArray *row in runs) {
            NSArray *group=row[1]; BLPart *first=group.firstObject;
            NSString *bar=[@"" stringByPaddingToLength:ceil(group.count*25.0/longest) withString:@"━" startingAtIndex:0];
            BLReportLine(out,[NSString stringWithFormat:@"%@   %@   %lu",row[0],bar,group.count],[[group valueForKey:@"title"] componentsJoinedByString:@"  →  "],first.uid);
        }
    } else if ([mode isEqual:@"promise"] || [mode isEqual:@"facts"]) {
        BOOL facts=[mode isEqual:@"facts"];
        NSArray *keys=facts ? @[@"learns",@"depends"] : @[@"promise",@"clue",@"resolved"];
        NSDictionary *labels=@{@"learns":@"Learned",@"depends":@"Dialogue uses",@"promise":@"Introduced",@"clue":@"Clue",@"resolved":@"Resolved"};
        NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet]; NSMutableDictionary *events=[NSMutableDictionary dictionary];
        for (BLPart *p in scenes) for (NSString *key in keys) for (NSString *name in storyList(p.data[key],@";")) {
            NSString *folded=[storyList(name.lowercaseString,@"|") componentsJoinedByString:@"|"];
            if (!events[folded]) { events[folded]=[NSMutableArray array]; [names addObject:name]; }
            [events[folded] addObject:@[p,key]];
        }
        for (NSString *name in names) {
            NSArray *rows=events[[storyList(name.lowercaseString,@"|") componentsJoinedByString:@"|"]];
            BOOL open=NO,known=NO;
            BLReportLine(out,name,nil,nil);
            for (NSArray *row in rows) {
                BLPart *p=row[0]; NSString *key=row[1],*warning=@"";
                if ([key isEqual:@"learns"]) known=YES;
                if ([key isEqual:@"depends"] && !known) warning=@"   ·   Before the character learns this";
                if ([key isEqual:@"promise"]) open=YES;
                if (!facts && !open) warning=@"   ·   No open question";
                if ([key isEqual:@"resolved"]) open=NO;
                BLReportLine(out,[NSString stringWithFormat:@"    %@  ·  %@%@",labels[key],p.title,warning],nil,p.uid);
            }
            if (open) BLReportLine(out,@"    Unresolved question",nil,nil);
        }
    } else if ([mode isEqual:@"thread"]) {
        NSMutableOrderedSet *threads=[NSMutableOrderedSet orderedSet];
        for (BLPart *p in scenes) if ([p.data[@"thread"] length]) [threads addObject:p.data[@"thread"]];
        if (threads.count) {
            // Use short indexed columns to keep the matrix readable in a narrow sheet.
            NSMutableString *line=[NSMutableString stringWithString:@"      "];
            for (NSUInteger i=0;i<chapters.count;i++) [line appendFormat:@"%4lu",i+1];
            for (NSString *thread in threads) {
                [line appendString:@"\n      "];
                for (BLPart *chapter in chapters) {
                    NSInteger count=0;
                    for (BLPart *p in chapter.subtree) if ([thread isEqual:p.data[@"thread"]]) count++;
                    [line appendFormat:@"%4@",count ? @(count).stringValue : @"·"];
                }
                [line appendFormat:@"    %@",thread];
            }
            [out appendAttributedString:[[NSAttributedString alloc] initWithString:[line stringByAppendingString:@"\n"]
                attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular],NSForegroundColorAttributeName:ink()}]];
        }
        for (BLPart *p in scenes) if ([p.data[@"thread"] length] || [p.data[@"plotBeat"] length]) {
            BLPart *chapter=chapterOf(p,self.binder);
            BLReportLine(out,[NSString stringWithFormat:@"%lu  ·  %@  /  %@",[chapters indexOfObject:chapter]+1,chapter.title,p.title],
                [NSString stringWithFormat:@"%@   ·   %@",p.data[@"thread"] ?: @"Unassigned",p.data[@"plotBeat"] ?: @"No beat"],p.uid);
        }
    } else if ([mode isEqual:@"time"]) {
        for (NSArray *item in self.sceneOverlaps)
            BLReportLine(out,[NSString stringWithFormat:@"%@ in two places at once",item[2]],
                [NSString stringWithFormat:@"%@ overlaps %@",[item[0] title],[item[1] title]],[item[1] uid]);
        NSUInteger i=0;
        for (BLPart *p in scenes) {
            i++; NSString *date=nil; storyStamp(p.data,self.binder.options,&date);
            NSMutableArray *parts=[NSMutableArray arrayWithObject:date ?: @"Date not set"];
            if ([p.data[@"sceneDuration"] length]) [parts addObject:[p.data[@"sceneDuration"] stringByAppendingString:@" min"]];
            if ([p.data[@"memoryDate"] length]) [parts addObject:[@"Flashback to " stringByAppendingString:p.data[@"memoryDate"]]];
            BLReportLine(out,[NSString stringWithFormat:@"%lu  ·  %@",i,p.title],[parts componentsJoinedByString:@"   ·   "],p.uid);
        }
    } else if ([mode isEqual:@"family"]) {
        NSMutableArray *people=[NSMutableArray array]; NSMutableSet *seen=[NSMutableSet set], *children=[NSMutableSet set];
        for (BLPart *q in [self.binder group:@"characters"].subtree) if (!q.folder && !q.asset) [people addObject:q];
        for (BLPart *p in people) for (NSString *key in p.data) if ([key hasPrefix:@"relation."]) {
            if ([[p.data[key] lowercaseString] hasPrefix:@"child"]) [children addObject:p.uid];
            if ([[p.data[key] lowercaseString] hasPrefix:@"parent"]) [children addObject:[key substringFromIndex:9]];
        }
        for (BLPart *q in people) if (![children containsObject:q.uid]) familyBranch(out,q,people,seen,0,nil);
        for (BLPart *q in people) familyBranch(out,q,people,seen,0,nil);
    } else if ([mode isEqual:@"edges"]) {
        for (BLPart *chapter in chapters) {
            NSString *first=nil,*last=nil;
            for (BLPart *p in chapter.subtree) if (!p.folder && !p.asset) {
                NSArray *lines=storyList(p.body,@"\n"); if (!first) first=lines.firstObject;
                if (lines.count) last=lines.lastObject;
            }
            BLReportLine(out,chapter.title,[NSString stringWithFormat:@"Opening    %@\nClosing      %@",first ?: @"—",last ?: @"—"],chapter.uid);
        }
    } else if ([mode isEqual:@"tension"]) {
        NSMutableOrderedSet *threads=[NSMutableOrderedSet orderedSet];
        for (BLPart *p in scenes) if ([p.data[@"tension"] length]) [threads addObject:p.data[@"thread"] ?: @""];
        NSArray *names=[settings[@"names"] count] ? settings[@"names"] : threads.array;
        if (names.count) {
            NSMutableArray *legend=[NSMutableArray array];
            for (NSUInteger i=0;i<MIN(2,names.count);i++)
                [legend addObject:[NSString stringWithFormat:@"%@   %@",i ? @"Orange" : @"Blue",[names[i] length] ? names[i] : @"Unassigned"]];
            BLReportLine(out,[legend componentsJoinedByString:@"       "],nil,nil);
            NSTextAttachment *chart=[NSTextAttachment new]; chart.image=tensionChart(scenes,names);
            [out appendAttributedString:[NSAttributedString attributedStringWithAttachment:chart]];
        }
        for (BLPart *p in scenes) if ([p.data[@"tension"] length])
            BLReportLine(out,[NSString stringWithFormat:@"%@  /  10     %@",p.data[@"tension"],p.title],p.data[@"thread"],p.uid);
    } else if ([mode isEqual:@"handoffs"]) {
        for (BLPart *p in scenes) {
            NSMutableArray *items=[NSMutableArray array];
            for (NSArray *pair in @[@[@"castChecked",@"Characters",@"whereCast"],@[@"propsChecked",@"Props",@"whereProps"],@[@"decisionsChecked",@"Decisions",@"whereChoices"]])
                [items addObject:[NSString stringWithFormat:@"%@   %@    %@",[p.data[pair[0]] boolValue] ? @"✓" : @"○",pair[1],p.data[pair[2]] ?: @""]];
            BLReportLine(out,p.title,[items componentsJoinedByString:@"\n"],p.uid);
        }
    } else if ([mode isEqual:@"summary"]) {
        for (BLPart *p in scenes) if ([p.data[@"synopsis"] length] && (![settings[@"omit"] boolValue] || ![p.data[@"spoiler"] boolValue])) {
            if (out.length) [out appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n\n"]];
            [out appendAttributedString:[[NSAttributedString alloc] initWithString:p.data[@"synopsis"] attributes:@{
                NSFontAttributeName:[NSFont systemFontOfSize:14], NSForegroundColorAttributeName:ink()}]];
        }
    }
    return out;
}
- (BOOL)exchangeBeat:(BLPart *)source destination:(BLPart *)target {
    if (self.readOnly || source==target || ![self.storyScenes containsObject:source] || ![self.storyScenes containsObject:target]) return NO;
    for (NSString *key in @[@"plotBeat",@"thread",@"tension",@"promise",@"clue",@"resolved"]) {
        NSString *a=source.data[key],*b=target.data[key];
        if (a) target.data[key]=a; else [target.data removeObjectForKey:key];
        if (b) source.data[key]=b; else [source.data removeObjectForKey:key];
    }
    [self notice]; [self inspectPart]; return YES;
}
- (void)chooseBeatDestination:(BLPart *)source {
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    for (BLPart *p in self.storyScenes) if (p!=source)
        BLReportLine(out,[NSString stringWithFormat:@"%@   /   %@",chapterOf(p,self.binder).title,p.title],p.data[@"plotBeat"] ?: @"Unassigned",p.uid);
    BLProjectReport(self.window,@"Move plot beat",@"Choose a destination. Occupied beats will trade places.",@[out],nil,nil,^(id uid){
        BLPart *target=[self.binder section:uid]; if (!target) return;
        NSMutableAttributedString *preview=[NSMutableAttributedString new];
        for (BLPart *p in @[source,target]) {
            BLPart *dest=p==source ? target : source;
            NSMutableArray *links=[NSMutableArray array];
            for (NSString *key in @[@"thread",@"plotBeat",@"tension",@"promise",@"clue",@"resolved"]) if ([p.data[key] length])
                [links addObject:[NSString stringWithFormat:@"%@    %@",key.capitalizedString,p.data[key]]];
            BLReportLine(preview,[NSString stringWithFormat:@"%@  →  %@",p.title,dest.title],links.count ? [links componentsJoinedByString:@"\n"] : @"No beat",nil);
        }
        BLProjectReport(self.window,@"Review plot links",@"Scene text, cast, locations and dates stay in place.",@[preview],@"Move Beat",nil,^(id action){
            if ([action isEqual:@"accept"] && [self exchangeBeat:source destination:target]) [self narrativeCommand:@"thread" options:nil];
        });
    });
}
- (void)narrativeCommand:(NSString *)mode options:(NSDictionary *)settings {
    if (![self canNavigate]) return;
    if ([@[@"scene",@"handoff",@"calendar",@"familyEdit"] containsObject:mode]) { [self storyForm:mode]; return; }
    NSDictionary *titles=@{@"summary":@"Draft synopsis",@"thread":@"Chapters and plot threads",@"facts":@"Character knowledge",@"promise":@"Open questions",
        @"time":@"Chronology and overlaps",@"view":@"Viewpoint runs",@"family":@"Family tree",@"edges":@"Chapter openings and endings",
        @"handoffs":@"Scene handoffs",@"tension":@"Tension curves"};
    NSString *hint=@"Choose a section to open it. Add details in Plan This Scene.";
    NSString *primary=nil,*secondary=nil;
    if ([mode isEqual:@"thread"] && !self.readOnly) hint=@"Columns show chapters. Select a scene to move or exchange its beat.";
    if ([mode isEqual:@"time"]) hint=@"Story order. Link characters and places in Section to check for overlaps.";
    if ([mode isEqual:@"facts"]) hint=@"Checks the dialogue dependencies and revelations recorded in the scene plan.";
    if ([mode isEqual:@"family"]) hint=@"Use Character Relationships on a character sheet. “Child of” and “Parent of” create branches.";
    if ([mode isEqual:@"summary"]) { primary=@"Copy"; secondary=[settings[@"omit"] boolValue] ? @"Include Spoilers" : @"Omit Spoilers"; hint=@"Scene summaries in manuscript order."; }
    if ([mode isEqual:@"tension"]) { primary=@"Choose Threads…"; hint=@"Scene order from left to right."; }
    NSAttributedString *out=[self narrativeReport:mode options:settings];
    NSAttributedString *visible=out.length ? out : [[NSAttributedString alloc] initWithString:@"No matching records. Use the scene plan or inspector to add details."];
    BLProjectReport(self.window,titles[mode],hint,@[visible],primary,secondary,^(id token){
        if ([mode isEqual:@"summary"]) {
            if ([token isEqual:@"accept"] && out.length) {
                [NSPasteboard.generalPasteboard clearContents]; [NSPasteboard.generalPasteboard setString:out.string forType:NSPasteboardTypeString];
            } else if ([token isEqual:@"alternate"]) [self narrativeCommand:mode options:@{@"omit":@(![settings[@"omit"] boolValue])}];
            return;
        }
        if ([mode isEqual:@"tension"] && [token isEqual:@"accept"]) {
            NSMutableOrderedSet *threads=[NSMutableOrderedSet orderedSet]; NSMutableArray *fields=[NSMutableArray array];
            for (BLPart *p in self.storyScenes) if ([p.data[@"tension"] length]) [threads addObject:p.data[@"thread"] ?: @""];
            for (NSString *name in threads) [fields addObject:@[name,name.length ? name : @"Unassigned",@NO]];
            if (!fields.count) return;
            BLProjectForm(self.window,@"Choose one or two threads",fields,@"Plot",^(NSDictionary *v) {
                NSMutableArray *names=[NSMutableArray array];
                for (NSString *name in threads) if ([v[name] boolValue]) [names addObject:name];
                if (names.count>2 || !names.count) { BLMessage(self.window,@"Choose one or two threads",@"Deselect the rest and try again."); return; }
                [self narrativeCommand:mode options:@{@"names":names}];
            }); return;
        }
        BLPart *target=[self.binder section:token]; if (!target) return;
        if ([mode isEqual:@"thread"] && !self.readOnly) [self chooseBeatDestination:target];
        else [self goToPart:target.uid offset:0];
    });
}

