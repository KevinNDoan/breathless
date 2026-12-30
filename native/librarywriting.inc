- (void)addWritingTools:(NSMenu *)menu {
    NSMutableArray *commands=[@[@[@"plan",@"Capture thought…    ⌃⇧⌘Space",@"capture"],@[@"plan",@"Writing prompts…",@"prompts"],
        @[@"plan",@"Daily reflection…",@"reflection"],@[@"plan",@"Templates…",@"templates"],@[@"plan",@"Dated series…",@"series"]] mutableCopy];
    if (self.browser.folderPath.length) [commands addObject:@[@"plan",@"Draft from this folder…",@"sources"]];
    if (self.inEntry && !self.trashed && !self.libraryArchived)
        [commands addObjectsFromArray:@[@[],@[@"plan",@"New file from paragraph…",@"seed"],@[@"plan",@"Scratch sheet",@"scratch"],
            @[@"plan",@"Brief and branching outline",@"outline"],@[@"plan",@"Compare openings",@"opening"],@[@"plan",@"Compare endings",@"ending"]]];
    [self libraryCommandGroup:menu title:@"Writing desk" commands:commands];
}
- (BOOL)closeLibraryPlanning {
    if (self.libraryPlanner && ![self.libraryPlanner flush]) return NO;
    [self.libraryPlanner close];self.libraryPlanner=nil;return YES;
}
- (void)writingDesk:(NSString *)mode {
    if ([mode isEqual:@"capture"]) [self captureThought];
    else if ([mode isEqual:@"series"]) [self prepareDatedSeries];
    else if ([mode isEqual:@"seed"]) [self seedParagraph];
    else if ([mode isEqual:@"prompts"]) [self writingPrompts];
    else if ([mode isEqual:@"reflection"]) [self dailyReflection];
    else if ([mode isEqual:@"sources"]) [self draftFromFolder];
    else if ([mode isEqual:@"templates"]) [self templateGallery];
    else [self showPlanningPanel:mode];
}
- (void)captureThought {
    NSMutableArray *items=[NSMutableArray arrayWithObject:@[@"New inbox file",@"Give this thought its own Document."]], *keys=[NSMutableArray arrayWithObject:@0];
    for (NSDictionary *file in [self libraryQuery:@{@"action":@"catalog"}][@"files"]) {
        if (![file[@"organization"][@"inbox"] boolValue] || [file[@"organization"][@"archived"] boolValue] ||
            ![file[@"kind"] isEqual:@"Document"] || (self.inEntry && self.editingID==[file[@"id"] unsignedLongLongValue])) continue;
        [items addObject:@[file[@"title"],file[@"folder"]]];[keys addObject:file[@"id"]];
    }
    BLReviewRows(self.window,@"Capture a thought",@"Append to an inbox document without leaving the current draft.",items,@"Choose",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=keys.count) return;
        NSNumber *target=keys[chosen.firstIndex];
        NSMutableArray *fields=[NSMutableArray array];
        if (!target.integerValue) [fields addObject:@[@"title",@"Inbox file",@"Quick notes"]];
        [fields addObject:@[@"thought",@"Thought",@""]];
        BLProjectForm(self.window,@"Capture",fields,@"Save",^(NSDictionary *values){
            if (![values[@"thought"] length]) return;
            NSMutableDictionary *request=[@{@"action":@"capture",@"ids":@[target],@"title":values[@"title"] ?: @"",@"value":values[@"thought"]} mutableCopy];
            if (target.integerValue) {
                NSDictionary *record=[self libraryQuery:@{@"action":@"record",@"id":target}];
                if ([record[@"archive"] length]) {
                    BLWritingView *copy=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
                    if (![copy loadBody:record[@"body"] archive:record[@"archive"]]) { [self showError:@"The target could not be opened."];return; }
                    NSString *text=[(copy.string.length ? @"\n\n" : @"") stringByAppendingString:values[@"thought"]];
                    [copy.textStorage appendAttributedString:[[NSAttributedString alloc]initWithString:text attributes:copy.bodyAttributes]];
                    NSString *archive=[copy encodedDocument:NULL];if (!archive) { [self showError:@"Could not preserve the target’s formatting."];return; }
                    request[@"archive"]=archive;
                }
            }
            if (![self libraryEdit:request]) [self showError:@"Could not append that thought. The original is unchanged."];
        });
    });
}
- (void)seedParagraph {
    NSTextView *source=self.discussionSource;
    if (!source || !source.string.length) return;
    NSRange range=[source.string paragraphRangeForRange:source.selectedRange];
    NSString *paragraph=[source.string substringWithRange:range];
    NSString *name=[paragraph componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet].firstObject;
    if (name.length>48) name=[name substringWithRange:[name rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,48)]];
    BLProjectForm(self.window,@"New document from paragraph",@[@[@"title",@"Title",name],@[@"link",@"Leave a link in the original",@YES]],@"Create",^(NSDictionary *values){
        if (!paragraph.length || ![self libraryEdit:@{@"action":@"seed",@"ids":@[@0],@"title":values[@"title"],@"value":paragraph,
            @"folder":self.browser.folderPath ?: @""}]) return;
        NSDictionary *file=[[self libraryQuery:@{@"action":@"catalog"}][@"files"] lastObject];
        if (![values[@"link"] boolValue] || !file || !source.editable || NSMaxRange(range)>source.string.length) return;
        NSString *address=[NSString stringWithFormat:@"breathless://file/%@",file[@"id"]];
        NSString *text=[NSString stringWithFormat:@"\n%@%@    %@\n",self.isTeX ? @"% " : @"",file[@"title"],address];
        id link=text;
        if (source==self.writing) {
            NSMutableAttributedString *rich=[[NSMutableAttributedString alloc]initWithString:text attributes:self.writing.bodyAttributes];
            [rich addAttribute:NSLinkAttributeName value:[NSURL URLWithString:address] range:[text rangeOfString:address]];
            link=rich;
        }
        [source insertText:link replacementRange:NSMakeRange(NSMaxRange(range),0)];
    });
}
- (BOOL)followLibraryLink:(id)link {
    NSString *address=[link description];
    if (![address hasPrefix:@"breathless://file/"]) return NO;
    uint64_t key=address.lastPathComponent.longLongValue;
    if (key && [[self librarySelectionRecords:@[@(key)]] count]) [self libraryOpenFile:key];
    else [self showError:@"The linked file is no longer in this library."];
    return YES;
}
- (NSArray *)outlineBranch:(NSString *)text cursor:(NSUInteger)offset {
    if (!text.length) return @[];
    NSArray *rows=[text componentsSeparatedByString:@"\n"];
    NSUInteger row=[[[text substringToIndex:MIN(offset,text.length)] componentsSeparatedByString:@"\n"] count]-1;
    NSMutableArray *branch=[NSMutableArray array];
    NSInteger base=-1;
    for (NSUInteger i=row;i<rows.count;i++) {
        NSString *s=rows[i], *title=[s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!title.length) continue;
        NSInteger level=[s rangeOfString:title].location;
        if (base<0) base=level;else if (level<=base) break;
        [branch addObject:@[title,@(MIN(6,level-base+1))]];
    }
    return branch;
}
- (void)showPlanningPanel:(NSString *)mode {
    if (!self.inEntry || self.libraryArchived || self.trashed || ![self closeLibraryPlanning]) return;
    BOOL outline=[mode isEqual:@"outline"],scratch=[mode isEqual:@"scratch"],opening=[mode isEqual:@"opening"];
    NSArray *keys=scratch ? @[@"scratch"] : outline ? @[@"brief",@"outline"] : @[[mode stringByAppendingString:@"A"],[mode stringByAppendingString:@"B"]];
    NSArray *labels=scratch ? @[@"Private notes stored with this file"] : outline ?
        @[@"Audience, purpose and maximum length",@"Indent children. Select a branch to promote."] : @[@"Version A",@"Version B"];
    NSString *title=scratch ? @"Scratch sheet" : outline ? @"Writing brief" : opening ? @"Alternate openings" : @"Alternate endings";
    uint64_t entry=self.editingID;
    NSDictionary *values=[self libraryQuery:@{@"action":@"record",@"id":@(entry)}][@"organization"][@"planning"];
    BLPlanningPanel *panel=[[BLPlanningPanel alloc]initWithParent:self.window title:title keys:keys labels:labels values:values];
    self.libraryPlanner=panel;panel.ownerKey=entry;
    __weak BLController *owner=self;
    panel.store=^BOOL(NSDictionary *fields){ return [owner libraryEdit:@{@"action":@"planning",@"ids":@[@(entry)],@"fields":fields}]; };
    panel.promote=^(NSString *s,NSUInteger offset){
        if (owner.editingID!=entry || !owner.inEntry || !s.length) return;
        if (outline) {
            NSArray *branch=[owner outlineBranch:s cursor:offset]; if (!branch.count) return;
            NSMutableString *markdown=[NSMutableString string];
            for (NSArray *row in branch) {
                NSString *hash=[@"" stringByPaddingToLength:[row[1] integerValue] withString:@"#" startingAtIndex:0];
                [markdown appendFormat:@"%@ %@\n\n\n",hash,BLMarkdownEscape(row[0])];
            }
            BLWritingView *draft=BLReadMarkdown(markdown);NSString *archive=[draft encodedDocument:NULL];
            if (archive) [owner createWritingDraft:branch[0][0] body:draft.string archive:archive];
        } else {
            NSTextView *source=owner.discussionSource;if (!source.editable) return;
            NSString *text=opening ? [s stringByAppendingString:@"\n\n"] : [@"\n\n" stringByAppendingString:s];
            [source insertText:text replacementRange:NSMakeRange(opening ? 0 : source.string.length,0)];
        }
    };
    [self.window addChildWindow:panel ordered:NSWindowAbove];
    [panel makeKeyAndOrderFront:nil];[panel makeFirstResponder:panel.views[keys.lastObject]];
}
- (BOOL)createWritingDraft:(NSString *)title body:(NSString *)body archive:(NSString *)archive {
    NSString *folder=self.browser.folderPath ?: @"";
    if (![self leaveEntry]) return NO;
    if (![self libraryEdit:@{@"action":@"seed",@"ids":@[@0],@"title":title ?: @"",@"value":body ?: @"",@"archive":archive ?: @"",
        @"folder":folder}]) return NO;
    NSDictionary *file=[[self libraryQuery:@{@"action":@"catalog"}][@"files"] lastObject];
    if (file) [self libraryOpenFile:[file[@"id"] unsignedLongLongValue]];
    return file!=nil;
}
- (NSArray *)seriesStarting:(NSDate *)date days:(NSInteger)days first:(NSInteger)first skip:(BOOL)skip pattern:(NSString *)pattern {
    if (!date || days<1 || days>366 || first<1 || first>7) return @[];
    NSCalendar *cal=[NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    NSInteger shift=(first-[cal component:NSCalendarUnitWeekday fromDate:date]+7)%7;
    NSMutableArray *items=[NSMutableArray array];
    for (NSInteger i=0;i<days;i++) {
        NSDate *day=[cal dateByAddingUnit:NSCalendarUnitDay value:i+shift toDate:date options:0];
        NSInteger weekday=[cal component:NSCalendarUnitWeekday fromDate:day];
        if (skip && (weekday==1 || weekday==7)) continue;
        NSString *stamp=BLDayKey(day);
        [items addObject:@{@"date":stamp,@"title":[pattern stringByReplacingOccurrencesOfString:@"{date}" withString:stamp]}];
    }
    return items;
}
- (void)prepareDatedSeries {
    BLProjectForm(self.window,@"Dated series",@[@[@"date",@"On or after (YYYY-MM-DD)",BLDayKey(NSDate.date)],
        @[@"days",@"Calendar days (1–366)",@"7"],@[@"first",@"Start on (1 Sunday, 2 Monday … 7 Saturday)",@"2"],
        @[@"pattern",@"Name",@"Reflection · {date}"],@[@"skip",@"Skip Saturday and Sunday",@YES]],@"Preview",^(NSDictionary *values){
        NSDateFormatter *format=[NSDateFormatter new];format.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; format.dateFormat=@"yyyy-MM-dd";
        NSArray *items=[self seriesStarting:[format dateFromString:values[@"date"]] days:[values[@"days"] integerValue] first:[values[@"first"] integerValue] skip:[values[@"skip"] boolValue] pattern:values[@"pattern"]];
        if (!items.count) { [self showError:@"Check the date, duration, start day and weekend rule."];return; }
        NSString *folder=self.browser.folderPath ?: @"";
        NSMutableAttributedString *preview=[NSMutableAttributedString new];
        for (NSDictionary *item in items) BLReportLine(preview,item[@"title"],item[@"date"],nil);
        BLProjectReport(self.window,@"Dated series",[NSString stringWithFormat:@"%lu new documents",items.count],@[preview],@"Create",nil,^(id result){
            if (![result isEqual:@"accept"] || ![self leaveEntry]) return;
            if ([self libraryEdit:@{@"action":@"series",@"ids":@[@0],@"items":items,@"value":folder}]) [self applyLibraryView:@{@"folder":folder}];
        });
    });
}
- (void)retirePrompt:(NSString *)prompt {
    NSMutableArray *remaining=[self.libraryPreferences[@"prompts"] mutableCopy];
    if (![remaining containsObject:prompt]) return;
    [remaining removeObject:prompt];
    self.libraryPreferences[@"prompts"]=remaining;
    [self saveLibraryPreferences];
}
- (void)writingPrompts {
    NSArray *queue=self.libraryPreferences[@"prompts"] ?: @[];
    NSMutableAttributedString *preview=[NSMutableAttributedString new];
    for (NSString *prompt in queue) BLReportLine(preview,prompt,nil,nil);
    if (!queue.count) BLReportLine(preview,@"No unused prompts",@"Add a prompt or paste several separated by |.",nil);
    BLProjectReport(self.window,@"Writing prompts",@"A prompt leaves the queue when its draft is created.",@[preview],@"Add prompts",queue.count ? @"Draw one" : nil,^(id answer){
        if ([answer isEqual:@"alternate"]) {
            NSUInteger index=arc4random_uniform((uint32_t)queue.count);
            if ([self createWritingDraft:@"Writing prompt" body:queue[index] archive:nil]) {
                [self retirePrompt:queue[index]];
            }
        } else if ([answer isEqual:@"accept"]) BLTextPrompt(self.window,@"Add prompts",@"Separate prompts with |.",@"",^(NSString *text){
            NSMutableOrderedSet *items=[NSMutableOrderedSet orderedSetWithArray:queue];
            for (NSString *part in [text componentsSeparatedByString:@"|"]) {
                NSString *line=[part stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];if (line.length) [items addObject:line];
            }
            self.libraryPreferences[@"prompts"]=items.array;[self saveLibraryPreferences];[self writingPrompts];
        });
    });
}
- (NSArray *)templateFields:(NSString *)text {
    NSMutableOrderedSet *keys=[NSMutableOrderedSet orderedSet];
    NSRegularExpression *regex=[NSRegularExpression regularExpressionWithPattern:@"\\{\\{([^{}\\n]+)\\}\\}" options:0 error:NULL];
    for (NSTextCheckingResult *match in [regex matchesInString:text options:0 range:NSMakeRange(0,text.length)]) [keys addObject:[text substringWithRange:[match rangeAtIndex:1]]];
    return keys.array;
}
- (NSString *)fillTemplate:(NSString *)source values:(NSDictionary *)values {
    NSMutableString *copy=source.mutableCopy;
    NSRegularExpression *regex=[NSRegularExpression regularExpressionWithPattern:@"\\{\\{([^{}\\n]+)\\}\\}" options:0 error:NULL];
    for (NSTextCheckingResult *match in [regex matchesInString:source options:0 range:NSMakeRange(0,source.length)].reverseObjectEnumerator) {
        NSString *name=[source substringWithRange:[match rangeAtIndex:1]];
        if (values[name]) [copy replaceCharactersInRange:match.range withString:values[name]];
    }
    return copy;
}
- (void)resetWritingTemplate:(NSString *)name {
    NSMutableDictionary *custom=[self.libraryPreferences[@"templates"] mutableCopy];
    if (!custom[name]) return;
    [custom removeObjectForKey:name];
    self.libraryPreferences[@"templates"]=custom;
    [self saveLibraryPreferences];
}
- (void)templateGallery {
    NSDictionary *defaults=@{@"Letter":@"Dear {{Name}},\n\nI’ve been thinking about {{Topic}}.\n\nThank you, {{Name}}.\n\n{{Signature}}",
        @"Interview":@"Interview with {{Name}}\n\nHow did {{Name}} first discover {{Subject}}?\n\nFollow-up questions\n",
        @"Scene":@"{{Place}} — {{Time}}\n\n{{Character}} arrives at {{Place}}.\n\nWhat will {{Character}} do next?",
        @"Proposal":@"{{Project}}\n\nThe purpose of {{Project}} is {{Purpose}}.\n\nApproach\n\nExpected results"};
    NSMutableDictionary *templates=defaults.mutableCopy;
    [templates addEntriesFromDictionary:self.libraryPreferences[@"templates"] ?: @{}];
    NSArray *keys=[templates.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    NSMutableArray *rows=[NSMutableArray arrayWithObject:@[@"New template",@"Add a local writing template."]];
    for (NSString *name in keys) [rows addObject:@[name,[templates[name] stringByReplacingOccurrencesOfString:@"\n" withString:@" "]]];
    BLReviewRows(self.window,@"Template gallery",@"Preview, customize or reset one local template.",rows,@"Open",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=rows.count) return;
        NSString *name=rows[chosen.firstIndex][0];
        if (!chosen.firstIndex) { [self customizeTemplate:@"" text:@""];return; }
        NSMutableAttributedString *preview=[NSMutableAttributedString new];
        BLReportLine(preview,name,templates[name],nil);
        if (self.libraryPreferences[@"templates"][name]) BLReportLine(preview,defaults[name] ? @"Reset this template" : @"Remove custom template",nil,@"reset");
        BLProjectReport(self.window,@"Template preview",@"Fields enclosed in {{braces}} are filled in once.",@[preview],@"Use template",@"Edit",^(id answer){
            if ([answer isEqual:@"reset"]) {
                [self resetWritingTemplate:name];[self templateGallery];
            } else if ([answer isEqual:@"alternate"]) [self customizeTemplate:name text:templates[name]];
            else if ([answer isEqual:@"accept"]) {
                NSMutableArray *fields=[NSMutableArray array];
                for (NSString *key in [self templateFields:templates[name]]) [fields addObject:@[key,key,@""]];
                if (!fields.count) [self createWritingDraft:name body:templates[name] archive:nil];
                else BLProjectForm(self.window,name,fields,@"Create",^(NSDictionary *values){ [self createWritingDraft:name body:[self fillTemplate:templates[name] values:values] archive:nil]; });
            }
        });
    });
}
- (void)customizeTemplate:(NSString *)name text:(NSString *)text {
    BLProjectForm(self.window,@"Customize template",@[@[@"name",@"Name",name],@[@"text",@"Use {{Field}} and \\n for a line break",[text stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"]]],@"Save",^(NSDictionary *values){
        if (![values[@"name"] length] || ![values[@"text"] length]) return;
        NSMutableDictionary *custom=[self.libraryPreferences[@"templates"] mutableCopy] ?: [NSMutableDictionary dictionary];
        custom[values[@"name"]]=[values[@"text"] stringByReplacingOccurrencesOfString:@"\\n" withString:@"\n"];
        self.libraryPreferences[@"templates"]=custom;[self saveLibraryPreferences];[self templateGallery];
    });
}
- (void)draftFromFolder {
    NSMutableAttributedString *preview=[NSMutableAttributedString new];NSMutableArray *files=[NSMutableArray array];
    for (BLListEntry *row in self.browser.rows) {
        if (row.kind!=BLDocument) continue;
        NSDictionary *file=[self libraryQuery:@{@"action":@"record",@"id":@(row.entryID)}];
        if (!file) continue;
        BLReportLine(preview,row.title,row.preview,nil);[files addObject:@[row,file[@"body"]]];
    }
    if (!files.count) { [self showError:@"Open a folder containing Documents."];return; }
    BLProjectReport(self.window,@"Assemble draft",@"Uses the visible folder order. Use Current folder to change that order first.",@[preview],@"Create draft",nil,^(id result){
        if (![result isEqual:@"accept"]) return;
        BLWritingView *draft=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
        for (NSArray *pair in files) {
            BLListEntry *row=pair[0];
            NSString *url=[NSString stringWithFormat:@"breathless://file/%llu",row.entryID];
            NSMutableAttributedString *part=[[NSMutableAttributedString alloc]initWithString:[NSString stringWithFormat:@"%@\n%@\n%@\n\n",row.title,url,pair[1]] attributes:draft.bodyAttributes];
            [part addAttribute:NSLinkAttributeName value:[NSURL URLWithString:url] range:[part.string rangeOfString:url]];
            [draft.textStorage appendAttributedString:part];
        }
        NSString *archive=[draft encodedDocument:NULL];if (archive) [self createWritingDraft:self.browser.folderPath.lastPathComponent body:draft.string archive:archive];
    });
}
- (BOOL)earlierAnniversary:(NSString *)date today:(NSString *)today {
    return date.length==10 && today.length==10 && [[date substringFromIndex:4] isEqual:[today substringFromIndex:4]]
        && [date compare:today]==NSOrderedAscending;
}
- (void)dailyReflection {
    NSString *today=BLDayKey(NSDate.date);
    NSMutableAttributedString *memory=[NSMutableAttributedString new];
    for (NSDictionary *file in [self libraryQuery:@{@"action":@"catalog"}][@"files"]) {
        NSString *date=file[@"date"];
        if (![self earlierAnniversary:date today:today]) continue;
        NSString *body=[self libraryQuery:@{@"action":@"record",@"id":file[@"id"]}][@"body"];
        if (!body.length) continue;
        NSRange first=[body paragraphRangeForRange:NSMakeRange(0,0)];
        BLReportLine(memory,[NSString stringWithFormat:@"%@   ·   %@",date,file[@"title"]],[body substringWithRange:first],[file[@"id"] stringValue]);
    }
    if (!memory.length) BLReportLine(memory,@"No earlier passages for this day",@"What would you like to remember about today?",nil);
    BLProjectReport(self.window,@"On this day",@"Read an older passage or start a new reflection.",@[memory],@"Reflect",nil,^(id choice){
        if ([choice isEqual:@"accept"]) [self createWritingDraft:[@"Reflection · " stringByAppendingString:today] body:@"" archive:nil];
        else if ([choice longLongValue]) [self libraryOpenFile:[choice longLongValue]];
    });
}
