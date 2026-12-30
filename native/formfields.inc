// Field boundaries live in the document, so merged text, undo and archive
// restores keep the tab sequence without maintaining absolute offsets.
- (NSArray<NSDictionary *> *)formFields {
    NSMutableArray *items=[NSMutableArray array];
    NSMutableDictionary *starts=[NSMutableDictionary dictionary];
    [self.textStorage enumerateAttribute:@"BLField" inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(NSString *key,NSRange r,BOOL *stop){
        (void)stop;
        if (!key.length) return;
        NSArray *parts=[key componentsSeparatedByString:@"/"];
        if (parts.count!=3 && parts.count!=4) return;
        for (NSUInteger i=r.location;i<NSMaxRange(r);i++) {
            if ([self.string characterAtIndex:i]!=0x2063) continue;
            if (!starts[key]) { starts[key]=@(i+1); continue; }
            NSUInteger start=[starts[key] unsignedIntegerValue];
            [items addObject:@{@"type":parts[0],@"order":@([parts[1] integerValue]),@"width":@(parts.count==4 ? [parts[3] doubleValue] : 0),@"range":[NSValue valueWithRange:NSMakeRange(start,i-start)]}];
            [starts removeObjectForKey:key];
        }
    }];
    [items sortUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b){
        NSComparisonResult result=[a[@"order"] compare:b[@"order"]];
        if (result!=NSOrderedSame) return result;
        return [a[@"range"] rangeValue].location<[b[@"range"] rangeValue].location ? NSOrderedAscending : NSOrderedDescending;
    }];
    return items;
}
- (void)insertField:(NSString *)type order:(NSInteger)order {
    NSString *value=@{@"Name":@"Name",@"Date":@"YYYY-MM-DD",@"Text":@"Response",@"Checkbox":@"☐"}[type];
    if (!value || order<1 || order>99999 || self.selectedRange.length) return;
    // A tab just beyond the closing marker pins the following instruction
    // to its original x coordinate, even if the response is shorter.
    NSRange r=self.selectedRange,p=self.paragraphRange;
    NSUInteger at=r.location;
    NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
    NSMutableParagraphStyle *style=[(self.currentAttributes[NSParagraphStyleAttributeName] ?: attrs[NSParagraphStyleAttributeName]) mutableCopy];
    CGFloat x=style.firstLineHeadIndent;
    if (at>p.location) {
        NSRange glyphs=[self.layoutManager glyphRangeForCharacterRange:NSMakeRange(at-1,1) actualCharacterRange:NULL];
        NSRect rect=[self.layoutManager boundingRectForGlyphRange:glyphs inTextContainer:self.textContainer];
        x=NSMaxX(rect);
        if ([self.string characterAtIndex:at-1]=='\t')
            for (NSTextTab *stop in style.tabStops) if (stop.location>x-1) { x=stop.location; break; }
    }
    CGFloat width=[type isEqual:@"Checkbox"] ? 25 : [type isEqual:@"Date"] ? 104 : 150;
    CGFloat limit=MIN(self.textContainer.size.width,MAX(0,self.textContainer.size.width+MIN(0,style.tailIndent)));
    if (limit>width && x+width>limit) {
        BLMessage(self.window,@"Not enough room",@"Place the field on a new line or move the insertion point left."); return;
    }
    NSMutableArray *tabs=[NSMutableArray array];
    for (NSTextTab *stop in style.tabStops) if (stop.location<=x || stop.location>x+width) [tabs addObject:stop];
    [tabs addObject:[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:x+width options:@{}]];
    style.tabStops=tabs; attrs[NSParagraphStyleAttributeName]=style;
    NSString *key=[NSString stringWithFormat:@"%@/%ld/%@/%.1f",type,order,NSUUID.UUID.UUIDString,width];
    
    attrs[@"BLField"]=key;
    attrs[NSBackgroundColorAttributeName]=BLRGB(0xE8EFFB);
    NSMutableAttributedString *field=[[NSMutableAttributedString alloc] initWithString:[NSString stringWithFormat:@"\u2063%@\u2063",value] attributes:attrs];
    [field appendAttributedString:[[NSAttributedString alloc] initWithString:@"\t" attributes:@{NSParagraphStyleAttributeName:style,NSFontAttributeName:attrs[NSFontAttributeName]}]];
    [self.undoManager beginUndoGrouping];
    if ([self replaceRange:r with:field name:@"Insert Field"]) {
        NSRange paragraph=[self.string paragraphRangeForRange:NSMakeRange(r.location,0)];
        [self transformRange:paragraph name:@"Field Tab Stop" transform:^(NSMutableDictionary *a){ a[NSParagraphStyleAttributeName]=style; }];
        self.selectedRange=NSMakeRange(r.location+1,value.length);
        self.typingAttributes=attrs;
    }
    [self.undoManager endUndoGrouping];
}
- (BOOL)stepField:(BOOL)reverse {
    if (![self.publicationOptions[@"protected"] boolValue] && ![self.string containsString:@"\u2063"]) return NO;
    NSArray *fields=self.formFields;
    if (!fields.count) return NO;
    NSInteger index=-1;
    for (NSUInteger i=0;i<fields.count;i++) {
        NSRange r=[fields[i][@"range"] rangeValue];
        if (self.selectedRange.location>=r.location && self.selectedRange.location<=NSMaxRange(r)) { index=i; break; }
    }
    if (index<0 && ![self.publicationOptions[@"protected"] boolValue]) return NO;
    NSInteger count=fields.count;
    index=index<0 ? (reverse ? count-1 : 0) : (index+(reverse ? -1 : 1)+count)%count;
    NSRange target=[fields[index][@"range"] rangeValue];
    self.selectedRange=target;
    self.typingAttributes=[self.textStorage attributesAtIndex:target.location-1 effectiveRange:NULL];
    [self scrollRangeToVisible:target]; return YES;
}
- (BOOL)permitsEdit:(NSRange)edit text:(NSString *)s {
    if (![self.publicationOptions[@"protected"] boolValue] || self.undoManager.isUndoing || self.undoManager.isRedoing) return YES;
    if (!s || [s containsString:@"\u2063"] || [s containsString:@"\t"] || [s containsString:@"\ufffc"] || [s rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location!=NSNotFound) return NO;
    for (NSDictionary *field in self.formFields) {
        NSRange r=[field[@"range"] rangeValue];
        if (edit.location<r.location || NSMaxRange(edit)>NSMaxRange(r)) continue;
        if ([field[@"type"] isEqual:@"Checkbox"]) return NSEqualRanges(r,edit) && ([s isEqual:@"☑"] || [s isEqual:@"☐"]);
        NSString *response=[[self.string substringWithRange:r] stringByReplacingCharactersInRange:NSMakeRange(edit.location-r.location,edit.length) withString:s];
        CGFloat width=[field[@"width"] doubleValue];
        if (width>0 && [response sizeWithAttributes:[self.textStorage attributesAtIndex:r.location-1 effectiveRange:NULL]].width>=width-3) return NO;
        if ([field[@"type"] isEqual:@"Date"] && [response rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"0123456789-"].invertedSet].location!=NSNotFound && s.length) return NO;
        return response.length<=([field[@"type"] isEqual:@"Date"] ? 10 : 180);
    }
    return NO;
}
- (BOOL)shouldChangeTextInRange:(NSRange)r replacementString:(NSString *)s {
    return [self canReviseRanges:@[[NSValue valueWithRange:r]]] && [self permitsEdit:r text:s] && [super shouldChangeTextInRange:r replacementString:s];
}
- (BOOL)shouldChangeTextInRanges:(NSArray<NSValue *> *)ranges replacementStrings:(NSArray<NSString *> *)strings {
    if ([self.publicationOptions[@"protected"] boolValue])
        for (NSUInteger i=0;i<ranges.count;i++) if (![self permitsEdit:ranges[i].rangeValue text:i<strings.count ? strings[i] : nil]) return NO;
    return [self canReviseRanges:ranges] && [super shouldChangeTextInRanges:ranges replacementStrings:strings];
}
- (void)toggleField {
    for (NSDictionary *field in self.formFields) {
        NSRange r=[field[@"range"] rangeValue];
        if (![field[@"type"] isEqual:@"Checkbox"] || self.selectedRange.location<r.location || self.selectedRange.location>NSMaxRange(r)) continue;
        NSString *s=[[self.string substringWithRange:r] isEqual:@"☑"] ? @"☐" : @"☑";
        if ([self replaceRange:r with:[[NSAttributedString alloc] initWithString:s attributes:[self.textStorage attributesAtIndex:r.location-1 effectiveRange:NULL]] name:@"Toggle Checkbox"])
            self.selectedRange=NSMakeRange(r.location,1);
        return;
    }
}
- (NSMenu *)formTools {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    NSArray *names=@[@"Name",@"Date",@"Text",@"Checkbox",@"Toggle Checkbox",@"Next Field",@"Protect Instructions",@"Number by Chapter",@"Completed This Week…",@"Sort List with Children"];
    for (NSUInteger i=0;i<names.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:names[i] action:@selector(formCommand:) keyEquivalent:@""];
        item.target=self; item.tag=i;
        if (i<4) item.enabled=!self.selectedRange.length && ![self.publicationOptions[@"protected"] boolValue];
        if (i==6) item.state=[self.publicationOptions[@"protected"] boolValue];
        if (i==7 || i==9) item.enabled=self.listStyle!=nil;
    }
    return menu;
}
- (void)formCommand:(NSMenuItem *)item {
    if (item.tag<4) {
        BLTextPromptWithAction(self.window,@"Insert field",@"Choose the tab order. Lower numbers come first.",@(self.formFields.count+1).stringValue,@"Insert",^(NSString *s){
            [self insertField:item.title order:s.integerValue];
        });
    } else if (item.tag==4) [self toggleField];
    else if (item.tag==5) {
        if (![self stepField:NO] && self.formFields.count) self.selectedRange=[self.formFields.firstObject[@"range"] rangeValue];
    } else if (item.tag==6) {
        if (!item.state && !self.formFields.count) { BLMessage(self.window,@"No fields",@"Insert a response field before protecting the form."); return; }
        [self setPublicationValue:item.state ? nil : @"1" key:@"protected"];
        if (!item.state) [self stepField:NO];
    } else if (item.tag==7) {
        BLListBlock *block=[[BLListBlock alloc] initWithView:self selection:self.selectedRange];
        for (BLListLine *line in block.rows) line.style=@"legal";
        [block commit:@"Chapter Numbering"];
    } else if (item.tag==8) {
        NSDateFormatter *f=[NSDateFormatter new]; f.dateFormat=@"yyyy-MM-dd"; f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
        BLDatePrompt(self.window,@"Checklist week",@"Review",f,[f stringFromDate:NSDate.date],^(NSString *s){
            NSDate *date=[f dateFromString:s];
            if (date) [self inspectRanges:[self completionsInWeek:date] title:@"Completed checklist items"];
        });
    } else [self sortListFamilies];
}
- (NSArray *)completionsInWeek:(NSDate *)date {
    NSDate *start=nil; NSTimeInterval duration=0;
    if (![NSCalendar.currentCalendar rangeOfUnit:NSCalendarUnitWeekOfYear startDate:&start interval:&duration forDate:date]) return @[];
    NSDateInterval *week=[[NSDateInterval alloc] initWithStartDate:start duration:duration];
    NSMutableArray *rows=[NSMutableArray array];
    [self.textStorage enumerateAttribute:BLList inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(NSDictionary *meta,NSRange r,BOOL *stop){
        (void)stop;
        if (![meta[@"completed"] isKindOfClass:NSNumber.class]) return;
        NSDate *done=[NSDate dateWithTimeIntervalSince1970:[meta[@"completed"] doubleValue]];
        if ([done compare:week.startDate]==NSOrderedAscending || [done compare:week.endDate]!=NSOrderedAscending) return;
        NSRange p=[self.string paragraphRangeForRange:r];
        [rows addObject:@[[self.string substringWithRange:p],[NSDateFormatter localizedStringFromDate:done dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle],[NSValue valueWithRange:p]]];
    }];
    return rows;
}
- (void)sortListFamilies {
    BLListBlock *list=[[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    NSMutableArray<NSMutableArray<BLListLine *> *> *families=[NSMutableArray array];
    NSInteger depth=BLLevels;
    for (BLListLine *line in list.rows) {
        if (!line.style) return;
        depth=MIN(depth,line.depth);
    }
    for (BLListLine *line in list.rows) {
        if (line.depth==depth) [families addObject:[NSMutableArray array]];
        if (!families.count) return;
        [families.lastObject addObject:line];
    }
    NSArray *ending=[list.rows valueForKey:@"ending"];
    [families sortUsingComparator:^NSComparisonResult(NSArray<BLListLine *> *a,NSArray<BLListLine *> *b){
        return [a.firstObject.body.string localizedStandardCompare:b.firstObject.body.string];
    }];
    [list.rows removeAllObjects];
    for (NSArray *family in families) [list.rows addObjectsFromArray:family];
    for (NSUInteger i=0;i<list.rows.count;i++) list.rows[i].ending=ending[i];
    list.first=list.last=list.anchor=list.extent=0;
    [list commit:@"Sort List"];
}
