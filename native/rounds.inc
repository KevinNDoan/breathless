// Review state belongs to a document. Scope keys keep sign-offs independent
// across scenes, headers and TeX files. Baselines never leave via exchange.
static NSMutableDictionary *checkedRound(id raw) {
    NSMutableDictionary *d=[NSMutableDictionary dictionary];
    if (![raw isKindOfClass:NSDictionary.class]) return d;
    for (NSString *key in @[@"hidden",@"colors",@"baseline",@"signoffs"]) {
        if (![raw[key] isKindOfClass:NSDictionary.class]) continue;
        NSMutableDictionary *values=[NSMutableDictionary dictionary];
        for (NSString *name in raw[key]) {
            id v=raw[key][name];
            if ([key isEqual:@"hidden"] || [key isEqual:@"colors"]) { if ([v isKindOfClass:NSNumber.class]) values[name]=v; }
            else if ([v isKindOfClass:NSDictionary.class] && [v[@"scope"] isKindOfClass:NSString.class] && [v[@"date"] isKindOfClass:NSString.class] &&
                     [v[@"text"] isKindOfClass:NSString.class]) values[name]=v;
        }
        d[key]=values;
    }
    return d;
}
- (NSMutableDictionary *)reviewGroup:(NSString *)key {
    if (!self.round[key]) self.round[key]=[NSMutableDictionary dictionary];
    return self.round[key];
}
- (NSString *)roundText:(NSString *)name {
    NSValue *r=self.ranges()[name];
    return r && validRange(r.rangeValue,self.source.string.length) ? [self.source.string substringWithRange:r.rangeValue] : nil;
}
- (void)setReference:(NSString *)key group:(NSString *)group {
    NSString *scope=self.defaultScope(), *text=[self roundText:scope];
    if (self.locked || !text || !key.length) return;
    [self reviewGroup:group][key]=@{@"text":text,@"scope":scope,@"date":NSDate.date.description};
    [self save];
}
- (NSArray *)referenceRows:(NSString *)group {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *name in self.round[group]) {
        NSDictionary *record=self.round[group][name];
        NSString *text=[self roundText:record[@"scope"]], *detail=@"Open the original section to compare";
        if (text) {
            if ([group isEqual:@"signoffs"]) detail=[text isEqual:record[@"text"]] ? @"Signed off" : @"Review again · section changed";
            else {
                NSArray *current=[text componentsSeparatedByString:@"\n"];
                NSArray *old=[record[@"text"] componentsSeparatedByString:@"\n"];
                NSOrderedCollectionDifference *diff=[current differenceFromArray:old];
                detail=[NSString stringWithFormat:@"%lu changed passages",MAX(diff.insertions.count,diff.removals.count)];
            }
        }
        [rows addObject:@[[NSString stringWithFormat:@"%@ · %@",name,detail],[NSString stringWithFormat:@"%@ · %@",self.scopeName(record[@"scope"]) ?: record[@"scope"],record[@"date"]],record[@"scope"],name]];
    }
    return rows;
}
- (NSArray *)questionRows {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *t in self.threads) if ([t[@"question"] boolValue] && ![t[@"resolved"] boolValue]) {
        NSString *s=[self roundText:t[@"scope"]],*context=t[@"quote"];
        if (s && validRange(anchor(t),s.length) && ![t[@"lost"] boolValue]) context=[s substringWithRange:[s paragraphRangeForRange:anchor(t)]];
        [rows addObject:@[t[@"messages"][0][@"text"],context]];
    }
    return rows;
}
- (NSString *)worksheet {
    NSMutableString *proof=[NSMutableString string];
    NSArray *lines=[self.source.string componentsSeparatedByString:@"\n"];
    for (NSUInteger i=0;i<lines.count;i++) if ([lines[i] length]) [proof appendFormat:@"¶%05lu     %@\n\n",i+1,lines[i]];
    return proof;
}
- (void)reviewRoundCommand:(NSMenuItem *)command {
    if (self.locked && command.tag!=3) return;
    switch (command.tag) {
        case 0: [self importComments:YES]; return;
        case 1: [self importComments:NO]; return;
        case 2: [self shareReview]; return;
        case 3: {
            NSPrintInfo *info=NSPrintInfo.sharedPrintInfo.copy;
            info.leftMargin=40; info.rightMargin=MIN(180,info.paperSize.width*.3);
            info.horizontalPagination=NSPrintingPaginationModeFit;
            CGFloat w=MAX(100,info.paperSize.width-info.leftMargin-info.rightMargin);
            NSTextView *proof=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,w,1)];
            proof.font=[NSFont systemFontOfSize:12]; proof.string=self.worksheet;
            [proof.layoutManager ensureLayoutForTextContainer:proof.textContainer];
            [proof setFrameSize:NSMakeSize(w,NSHeight([proof.layoutManager usedRectForTextContainer:proof.textContainer])+32)];
            [[NSPrintOperation printOperationWithView:proof printInfo:info] runOperationModalForWindow:self.window delegate:nil didRunSelector:NULL contextInfo:NULL]; return;
        }
        case 4: {
            NSArray *rows=self.questionRows;
            if (!rows.count) { BLMessage(self.window,@"Reader questions",@"Mark a comment as a reader question from its options."); return; }
            BLReviewRows(self.window,@"Reader questions",@"Choose open questions to copy with their context.",rows,@"Copy brief",YES,^(NSIndexSet *chosen){
                NSMutableArray *parts=[NSMutableArray array];
                [chosen enumerateIndexesUsingBlock:^(NSUInteger i,BOOL *stop){ (void)stop; [parts addObject:[rows[i] componentsJoinedByString:@"\n"]]; }];
                [NSPasteboard.generalPasteboard clearContents];
                [NSPasteboard.generalPasteboard setString:[parts componentsJoinedByString:@"\n\n"] forType:NSPasteboardTypeString];
            }); return;
        }
        case 5: case 7: {
            BOOL sign=command.tag==7;
            if (!self.source) return;
            BLTextPrompt(self.window,command.title,sign ? @"Name this check. Editing this section invalidates its approval." : @"Name this version of the current section. Reuse the name to update it.",@"",^(NSString *name){
                [self setReference:clean(name) group:sign ? @"signoffs" : @"baseline"];
            }); return;
        }
        case 6: case 8: {
            NSString *key=command.tag==6 ? @"baseline" : @"signoffs";
            NSArray *rows=[self referenceRows:key];
            if (!rows.count) { BLMessage(self.window,command.title,@"No checks recorded. Save a reference or sign off a section first."); return; }
            BLReviewRows(self.window,command.title,@"Compare the open section with its local reference.",rows,@"Open section",NO,^(NSIndexSet *chosen){
                self.navigate(rows[chosen.firstIndex][2]);
            }); return;
        }
        case 9: self.category=command.representedObject; self.filterName=@"All"; [self renderCards]; return;
        case 10: case 11: {
            NSString *pass=command.representedObject;
            if (command.tag==10) [self reviewGroup:@"hidden"][pass]=@(![self.round[@"hidden"][pass] boolValue]);
            else [self reviewGroup:@"colors"][pass]=@(command.state);
            [self save]; return;
        }
    }
}
- (NSColor *)passColor:(NSString *)pass {
    if (!pass.length) return BLRGB(0xFFF0B9);
    NSArray *palette=@[BLRGB(0xD9E8FF),BLRGB(0xD8F4DF),BLRGB(0xF7DEEB),BLRGB(0xEBE0FF),BLRGB(0xFFF0B9)];
    return palette[[self.round[@"colors"][pass] unsignedIntegerValue]%palette.count];
}
- (BOOL)hiddenPass:(NSDictionary *)t {
    return t[@"pass"] && [self.round[@"hidden"][t[@"pass"]] boolValue];
}
- (NSMenu *)roundMenu {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    NSArray *titles=@[@"Import PDF highlights…",@"Import review…",@"Export review…",@"Print proof worksheet…",@"Reader questions…",@"Set reference version…",@"Compare review rounds…",@"Sign off section…",@"Approval checklist…"];
    for (NSInteger i=0;i<(NSInteger)titles.count;i++) {
        if (i==3 || i==5 || i==7) [menu addItem:NSMenuItem.separatorItem];
        NSMenuItem *option=[menu addItemWithTitle:titles[i] action:@selector(reviewRoundCommand:) keyEquivalent:@""];
        option.tag=i; option.target=self; option.enabled=i==3 || !self.locked;
    }
    NSMutableOrderedSet *groups=[NSMutableOrderedSet orderedSet],*passes=[NSMutableOrderedSet orderedSet];
    for (NSDictionary *t in self.threads) {
        if ([t[@"pass"] length]) [passes addObject:t[@"pass"]];
        if ([t[@"category"] length]) [groups addObject:t[@"category"]];
    }
    if (groups.count || self.category) {
        NSMenu *cats=[NSMenu new];
        [menu addItemWithTitle:@"Categories" action:nil keyEquivalent:@""].submenu=cats;
        for (NSString *name in [@[@""] arrayByAddingObjectsFromArray:groups.array]) {
            NSMenuItem *c=[cats addItemWithTitle:name.length ? name : @"All categories" action:@selector(reviewRoundCommand:) keyEquivalent:@""];
            c.tag=9; c.target=self; c.representedObject=name.length ? name : nil; c.state=[name isEqual:self.category ?: @""];
        }
    }
    if (passes.count) [menu addItem:NSMenuItem.separatorItem];
    for (NSString *pass in passes) {
        NSMenu *options=[NSMenu new];
        [menu addItemWithTitle:pass action:nil keyEquivalent:@""].submenu=options;
        NSMenuItem *toggle=[options addItemWithTitle:@"Visible" action:@selector(reviewRoundCommand:) keyEquivalent:@""];
        toggle.target=self; toggle.representedObject=pass; toggle.tag=10; toggle.state=![self.round[@"hidden"][pass] boolValue];
        [options addItem:NSMenuItem.separatorItem]; NSInteger i=0;
        for (NSString *color in @[@"Blue",@"Green",@"Rose",@"Violet",@"Gold"]) {
            NSMenuItem *pick=[options addItemWithTitle:color action:@selector(passTint:) keyEquivalent:@""];
            pick.tag=i++; pick.target=self; pick.representedObject=pass;
            pick.state=[self.round[@"colors"][pass] integerValue]==pick.tag;
        }
    }
    return menu;
}
- (void)passTint:(NSMenuItem *)i {
    if (!self.locked) { [self reviewGroup:@"colors"][i.representedObject]=@(i.tag); [self save]; }
}
