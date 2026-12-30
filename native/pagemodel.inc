// Running matter belongs to the page layout, never to the body text. A break
// carries an immutable section ID so the settings follow it through reflow.
static NSString *const pageMetadata=@"breathless-page-elements.plist";
static NSString *const sectionKey=@"BLSectionBreak", *const fieldKey=@"BLPageField";
static NSString *const rootSection=@"document";

// Store a sparse chapter index beside the derived section map. Reflow,
// moving a heading and printing all rebuild it from the same TextKit layout.
static NSArray *headingPages(NSLayoutManager *layout, CGFloat stride) {
    NSMutableArray *chapters=[NSMutableArray array];
    BLEnumerateHeadings(layout.textStorage,^(NSString *title,NSRange range,NSInteger level,NSUInteger occurrence,BOOL *stop){
        (void)occurrence; (void)stop;
        if (level!=1) return;
        NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:range.location];
        CGFloat y=NSMinY([layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL]);
        [chapters addObject:@[@(1+(NSUInteger)floor(y/stride)),title]];
    });
    return chapters;
}
static NSString *currentChapter(NSArray *chapters, NSUInteger page) {
    for (NSArray *entry in chapters.reverseObjectEnumerator)
        if ([entry[0] unsignedIntegerValue]<=page) return entry[1];
    return @"";
}
static BOOL usesChapters(NSDictionary *settings) {
    for (NSDictionary *section in settings.allValues) for (id value in section.allValues) {
        if (![value isKindOfClass:NSAttributedString.class]) continue;
        __block BOOL found=NO;
        [value enumerateAttribute:fieldKey inRange:NSMakeRange(0,[value length]) options:0
            usingBlock:^(NSString *field,NSRange range,BOOL *stop) {
                (void)range;
                if ([field hasPrefix:@"chapter."]) found=*stop=YES;
            }];
        if (found) return YES;
    }
    return NO;
}
static NSArray *pageSections(NSLayoutManager *layout, CGFloat stride, NSDictionary *settings) {
    NSTextStorage *body=layout.textStorage;
    NSMutableArray *list=[NSMutableArray arrayWithObject:@{@"id":rootSection,@"page":@1}];
    [body enumerateAttribute:sectionKey inRange:NSMakeRange(0,body.length) options:0
        usingBlock:^(NSString *key, NSRange range, BOOL *stop) {
        (void)stop;
        if (!key.length || [body.string characterAtIndex:range.location]!='\f') return;
        NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:range.location];
        NSRect line=[layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
        NSUInteger page=2+floor(NSMinY(line)/stride);
        [list addObject:@{@"id":key,@"page":@(page)}];
    }];
    if (usesChapters(settings)) list[0]=@{@"id":rootSection,@"page":@1,@"chapters":headingPages(layout,stride)};
    return list;
}
static NSUInteger sectionAt(NSArray *list,NSUInteger page) {
    for (NSUInteger i=list.count;i>1;i--) if ([list[i-1][@"page"] unsignedIntegerValue]<=page) return i-1;
    return 0;
}
static id pageOption(NSDictionary *settings, NSArray *list,NSUInteger index,NSString *key) {
    return settings[list[index][@"id"]][key] ?: settings[rootSection][key];
}
static NSString *sourceSection(NSDictionary *settings, NSArray *list, NSUInteger index, BOOL footer) {
    NSString *unlinked=footer ? @"ownFooter" : @"ownHeader";
    while (index && ![settings[list[index][@"id"]][unlinked] boolValue]) index--;
    return list[index][@"id"];
}
static NSString *pageSlot(NSDictionary *settings, NSArray *list, NSUInteger page, BOOL footer) {
    NSUInteger index=sectionAt(list,page);
    if (page==[list[index][@"page"] unsignedIntegerValue] && [pageOption(settings,list,index,@"first") boolValue])
        return footer ? @"footerFirst" : @"headerFirst";
    if (!(page%2) && [pageOption(settings,list,index,@"even") boolValue])
        return footer ? @"footerEven" : @"headerEven";
    return footer ? @"footer" : @"header";
}
static NSString *pageNumeral(NSUInteger n,NSString *format) {
    if ([format isEqual:@"roman"] || [format isEqual:@"Roman"]) {
        if (!n || n>3999) return @(n).stringValue;
        NSMutableString *s=[NSMutableString string];
        NSArray *digits=@[@"M",@"CM",@"D",@"CD",@"C",@"XC",@"L",@"XL",@"X",@"IX",@"V",@"IV",@"I"];
        const NSUInteger values[]={1000,900,500,400,100,90,50,40,10,9,5,4,1};
        for (NSUInteger i=0;i<digits.count;i++) while (n>=values[i]) { [s appendString:digits[i]]; n-=values[i]; }
        return [format isEqual:@"roman"] ? s.lowercaseString : s;
    }
    if ([format isEqual:@"letters"] && n) {
        NSMutableString *s=[NSMutableString string];
        while (n) { n--; [s insertString:[NSString stringWithFormat:@"%C",(unichar)('A'+n%26)] atIndex:0]; n/=26; }
        return s;
    }
    return @(n).stringValue;
}
static NSString *pageNumber(NSDictionary *settings,NSArray *list,NSUInteger page) {
    NSUInteger index=sectionAt(list,page), start=index;
    if (page<[list[index][@"page"] unsignedIntegerValue]+[settings[list[index][@"id"]][@"skip"] unsignedIntegerValue]) return @"";
    while (start && !settings[list[start][@"id"]][@"start"]) start--;
    NSUInteger first=[list[start][@"page"] unsignedIntegerValue];
    NSUInteger number=[settings[list[start][@"id"]][@"start"] unsignedIntegerValue] ?: 1;
    if (page<first+[settings[list[start][@"id"]][@"skip"] unsignedIntegerValue]) return @"";
    return pageNumeral(number+page-first,pageOption(settings,list,index,@"style"));
}
static NSAttributedString *fieldText(NSString *value, NSString *kind, NSDictionary *attributes) {
    NSMutableDictionary *attrs=attributes.mutableCopy;
    [attrs removeObjectForKey:NSAttachmentAttributeName];
    attrs[fieldKey]=[kind stringByAppendingFormat:@".%@",NSUUID.UUID.UUIDString];
    return [[NSAttributedString alloc] initWithString:value attributes:attrs];
}
static NSAttributedString *runningText(NSDictionary *settings,NSArray *list,NSUInteger page,NSUInteger count,BOOL footer,BOOL editing) {
    NSString *key=sourceSection(settings,list,sectionAt(list,page),footer);
    NSAttributedString *template=settings[key][pageSlot(settings,list,page,footer)];
    if (!template.length) return nil;
    NSMutableAttributedString *output=template.mutableCopy;
    NSString *number=pageNumber(settings,list,page);
    [template enumerateAttribute:fieldKey inRange:NSMakeRange(0,template.length) options:NSAttributedStringEnumerationReverse
        usingBlock:^(NSString *field,NSRange r,BOOL *stop) {
            (void)stop;
            if (!field.length) return;
            NSString *value=([field hasPrefix:@"count."] ? @(count).stringValue : number);
            if ([field hasPrefix:@"chapter."]) value=currentChapter(list[0][@"chapters"],page);
            if ([field hasPrefix:@"of."]) value=number.length ? [NSString stringWithFormat:@"Page %@ of %lu",number,count] : @"";
            // An omitted number needs a position in the shared template.
            // Retain its field attribute on a zero-width character only while
            // editing, so typing on the cover cannot erase later page numbers.
            if (editing && !value.length) value=@"\u200B";
            [output replaceCharactersInRange:r withString:value];
        }];
    return output;
}
static CGFloat pageDistance(NSDictionary *style,BOOL footer) {
    NSNumber *value=style[footer ? @"bottom" : @"top"];
    return value ? MAX(0,MIN(216,value.doubleValue)) : 24;
}
static CGFloat runningHeight(NSAttributedString *text,CGFloat width) {
    if (!text.length) return 0;
    NSRect rect=[text boundingRectWithSize:NSMakeSize(width,CGFLOAT_MAX)
        options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading];
    return ceil(NSHeight(rect))+1;
}
static NSRect runningRect(NSDictionary *settings,NSArray *list,NSUInteger page,BOOL footer,NSRect sheet,
                           NSEdgeInsets margins,CGFloat height) {
    NSDictionary *local=settings[list[sectionAt(list,page)][@"id"]];
    CGFloat distance=pageDistance(local[footer ? @"bottom" : @"top"] ? local : settings[rootSection],footer);
    CGFloat width=NSWidth(sheet)-margins.left-margins.right;
    CGFloat available=footer ? margins.bottom : margins.top;
    height=MIN(MAX(height,15),MAX(15,available-3));
    distance=MIN(distance,MAX(0,available-height-3));
    return NSMakeRect(NSMinX(sheet)+margins.left,footer ? NSMaxY(sheet)-height-distance : NSMinY(sheet)+distance,width,height);
}
static void drawRunningText(NSDictionary *settings,NSArray *list,NSUInteger page,NSUInteger count,NSRect sheet,
                            NSEdgeInsets margins,NSUInteger active,BOOL editingFooter,BOOL printing) {
    for (int footer=0;footer<2;footer++) {
        if (page==active && footer==editingFooter) continue;
        NSAttributedString *text=runningText(settings,list,page,count,footer,NO);
        if (!text.length) continue;
        NSRect rect=runningRect(settings,list,page,footer,sheet,margins,runningHeight(text,NSWidth(sheet)-margins.left-margins.right));
        [NSGraphicsContext saveGraphicsState];
        NSRectClip(rect);
        if (!printing) CGContextSetAlpha(NSGraphicsContext.currentContext.CGContext,0.72);
        [text drawWithRect:rect options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading];
        [NSGraphicsContext restoreGraphicsState];
    }
}

// Store each styled header and footer as RTFD plus the positions of dynamic
// fields. No keyed object archives are decoded from an imported document.
static NSArray *pageSlots(void) {
    return @[@"header",@"headerFirst",@"headerEven",@"footer",@"footerFirst",@"footerEven"];
}
static NSArray *pageOptions(void) {
    return @[@"first",@"even",@"ownHeader",@"ownFooter",@"top",@"bottom",@"start",@"skip",@"style"];
}
static BOOL savePageMetadata(NSFileWrapper *package,NSDictionary *settings,NSAttributedString *body,NSError **error) {
    NSMutableArray *breaks=[NSMutableArray array];
    [body enumerateAttribute:sectionKey inRange:NSMakeRange(0,body.length) options:0 usingBlock:^(id key,NSRange r,BOOL *stop){
        (void)stop;
        if (key && [body.string characterAtIndex:r.location]=='\f') [breaks addObject:@[@(r.location),key]];
    }];
    if (!settings.count && !breaks.count) return YES;
    NSMutableDictionary *sections=[NSMutableDictionary dictionary];
    NSMutableSet *used=[NSMutableSet setWithObject:rootSection];
    for (NSArray *item in breaks) [used addObject:item[1]];
    for (NSString *key in used) {
        if (!settings[key]) continue;
        NSMutableDictionary *section=[settings[key] mutableCopy];
        for (NSString *name in pageSlots()) {
            NSAttributedString *text=section[name];
            if (!text) continue;
            NSRange all=NSMakeRange(0,text.length);
            NSFileWrapper *wrapper=[text fileWrapperFromRange:all documentAttributes:@{NSDocumentTypeDocumentAttribute:NSRTFDTextDocumentType} error:error];
            NSData *rich=wrapper.serializedRepresentation;
            if (!rich) return NO;
            NSMutableArray *fields=[NSMutableArray array];
            [text enumerateAttribute:fieldKey inRange:all options:0 usingBlock:^(NSString *field,NSRange r,BOOL *stop){
                (void)stop;
                if (field) [fields addObject:@[@(r.location),@(r.length),field]];
            }];
            section[name]=@{@"rich":rich,@"fields":fields};
        }
        sections[key]=section;
    }
    NSData *data=[NSPropertyListSerialization dataWithPropertyList:@{@"sections":sections,@"breaks":breaks,@"version":@1}
        format:NSPropertyListBinaryFormat_v1_0 options:0 error:error];
    if (!data) return NO;
    [package addRegularFileWithContents:data preferredFilename:pageMetadata];
    return YES;
}
static NSDictionary *readPageMetadata(NSFileWrapper *file,NSMutableAttributedString *body) {
    if (!file.isRegularFile) return nil;
    NSDictionary *record=[NSPropertyListSerialization propertyListWithData:file.regularFileContents options:0 format:NULL error:NULL];
    if (![record isKindOfClass:NSDictionary.class] || ![record[@"version"] isEqual:@1] ||
        ![record[@"sections"] isKindOfClass:NSDictionary.class] || ![record[@"breaks"] isKindOfClass:NSArray.class]) return nil;
    NSMutableSet *keys=[NSMutableSet setWithObject:rootSection];
    for (NSArray *pair in record[@"breaks"]) {
        if (![pair isKindOfClass:NSArray.class] || pair.count!=2 || ![pair[0] isKindOfClass:NSNumber.class] ||
            ![pair[1] isKindOfClass:NSString.class] || ![[NSUUID alloc] initWithUUIDString:pair[1]]) continue;
        NSUInteger loc=[pair[0] unsignedIntegerValue];
        if (loc<body.length && [body.string characterAtIndex:loc]=='\f') {
            [body addAttribute:sectionKey value:pair[1] range:NSMakeRange(loc,1)];
            [keys addObject:pair[1]];
        }
    }
    NSMutableDictionary *settings=[NSMutableDictionary dictionary];
    for (NSString *key in keys) {
        NSDictionary *stored=record[@"sections"][key];
        if (![stored isKindOfClass:NSDictionary.class]) continue;
        NSMutableDictionary *section=[NSMutableDictionary dictionary];
        for (NSString *option in pageOptions()) {
            id v=stored[option];
            if ([option isEqual:@"style"]) {
                if ([@[@"decimal",@"roman",@"Roman",@"letters"] containsObject:v]) section[option]=v;
            } else if ([v isKindOfClass:NSNumber.class] && [v doubleValue]>=0 && [v doubleValue]<=999999) section[option]=v;
        }
        for (NSString *name in pageSlots()) {
            NSDictionary *part=stored[name];
            if (![part isKindOfClass:NSDictionary.class] || ![part[@"rich"] isKindOfClass:NSData.class] ||
                ![part[@"fields"] isKindOfClass:NSArray.class]) continue;
            NSFileWrapper *wrapper=[[NSFileWrapper alloc] initWithSerializedRepresentation:part[@"rich"]];
            if (!wrapper.isDirectory || !wrapper.fileWrappers[@"TXT.rtf"].isRegularFile) continue;
            NSMutableAttributedString *text=[[[NSAttributedString alloc] initWithRTFDFileWrapper:wrapper documentAttributes:NULL] mutableCopy];
            if (!text.length) continue;
            for (NSArray *field in part[@"fields"]) {
                if (![field isKindOfClass:NSArray.class] || field.count!=3 || ![field[0] isKindOfClass:NSNumber.class] ||
                    ![field[1] isKindOfClass:NSNumber.class] || ![field[2] isKindOfClass:NSString.class]) continue;
                NSRange r=NSMakeRange([field[0] unsignedIntegerValue],[field[1] unsignedIntegerValue]);
                if (r.length && r.location<text.length && r.length<=text.length-r.location)
                    [text addAttribute:fieldKey value:field[2] range:r];
            }
            section[name]=text.copy;
        }
        settings[key]=section.copy;
    }
    return settings.copy;
}
