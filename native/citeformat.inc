// Text rendering for local, independent CSL styles. Common author and
// date conventions are interpreted without evaluating embedded code.
static NSString *citationTerm(NSString *name,NSString *form,BOOL plural,NSDictionary *macros) {
    NSXMLElement *term=macros[[@"term:" stringByAppendingString:name]];
    if (term) {
        NSString *choice=plural ? @"multiple" : @"single";
        for (NSXMLNode *part in term.children) if ([part.localName isEqual:choice]) return scholarTrim(part.stringValue);
        if (term.stringValue.length) return scholarTrim(term.stringValue);
    }
    NSDictionary *shorts=@{@"volume":@"vol.",@"page":plural ? @"pp." : @"p.",@"edition":@"ed.",@"issue":@"no.",@"editor":plural ? @"eds." : @"ed.",
        @"chapter":@"chap.",@"number":@"no.",@"translator":@"trans."};
    if ([form isEqual:@"short"] && shorts[name]) return shorts[name];
    if ([name isEqual:@"et-al"]) return @"et al.";
    if ([name isEqual:@"no date"]) return [form isEqual:@"short"] ? @"n.d." : @"no date";
    if ([name isEqual:@"and"] && [form isEqual:@"symbol"]) return @"&";
    return plural ? [name stringByAppendingString:@"s"] : name;
}
static NSString *citationPeople(NSString *raw,NSXMLElement *style,NSDictionary *macros) {
    NSArray *authors=scholarParts(raw,@";");
    if (!authors.count) return @"";
    NSString *separator=citationAttr(style,@"delimiter");
    if (!separator.length) separator=@", ";
    NSString *sort=citationAttr(style,@"name-as-sort-order"), *join=citationAttr(style,@"and");
    NSString *initial=citationAttr(style,@"initialize-with"), *order=citationAttr(style,@"sort-separator");
    if (!order.length) order=@", ";
    NSUInteger min=MAX(0,citationAttr(style,@"et-al-min").integerValue);
    NSUInteger first=MAX(1,citationAttr(style,@"et-al-use-first").integerValue);
    BOOL shorten=min && authors.count>=min && first<authors.count;
    NSMutableArray *names=[NSMutableArray array];
    for (NSString *name in authors) {
        if (shorten && names.count>=first) break;
        if (!style || !style.attributes.count) { [names addObject:name]; continue; }
        NSArray *words=scholarParts(name,@",");
        NSString *family=words.firstObject,*given=words.count>1 ? words[1] : @"";
        if (words.count==1) {
            NSRange r=[name rangeOfString:@" " options:NSBackwardsSearch];
            if (r.length) { family=[name substringFromIndex:NSMaxRange(r)]; given=[name substringToIndex:r.location]; }
        }
        if ([citationAttr(style,@"form") isEqual:@"short"]) { [names addObject:family ?: name]; continue; }
        if ([style attributeForName:@"initialize-with"] && ![citationAttr(style,@"initialize") isEqual:@"false"]) {
            NSMutableString *output=[NSMutableString string];
            for (NSString *part in scholarParts(given,@" ")) {
                NSRange r=[part rangeOfComposedCharacterSequenceAtIndex:0];
                [output appendFormat:@"%@%@",[[part substringWithRange:r] uppercaseString],initial];
            }
            given=scholarTrim(output);
        }
        BOOL invert=[sort isEqual:@"all"] || (!names.count && [sort isEqual:@"first"]);
        if (!given.length) [names addObject:family ?: name];
        else if (!sort.length && ![style attributeForName:@"initialize-with"]) [names addObject:name];
        else [names addObject:invert ? [NSString stringWithFormat:@"%@%@%@",family,order,given] : [NSString stringWithFormat:@"%@ %@",given,family]];
    }
    if (shorten) return [[names componentsJoinedByString:separator] stringByAppendingFormat:@" %@",citationTerm(@"et-al",@"",NO,macros)];
    if (join.length && names.count>1) {
        NSString *last=names.lastObject; [names removeLastObject];
        BOOL delimiter=names.count>1;
        if ([citationAttr(style,@"delimiter-precedes-last") isEqual:@"never"]) delimiter=NO;
        if ([citationAttr(style,@"delimiter-precedes-last") isEqual:@"always"]) delimiter=YES;
        return [NSString stringWithFormat:@"%@%@%@ %@",[names componentsJoinedByString:separator],delimiter ? separator : @" ",
            citationTerm(@"and",join,NO,macros),last];
    }
    return [names componentsJoinedByString:separator];
}
static NSString *citationDate(NSString *raw,NSXMLElement *node) {
    if (!raw.length) return @"";
    NSArray *parts=[raw componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"/-."]];
    NSMutableArray *values=[NSMutableArray array];
    for (NSXMLElement *part in node.children) if (part.kind==NSXMLElementKind && [part.localName isEqual:@"date-part"]) {
        NSString *name=citationAttr(part,@"name"),*form=citationAttr(part,@"form");
        NSUInteger i=[@[@"year",@"month",@"day"] indexOfObject:name]; if (i>=parts.count || ![parts[i] length]) continue;
        NSString *value=parts[i];
        if (i==1 && ([form isEqual:@"long"] || [form isEqual:@"short"]) && value.integerValue>=1 && value.integerValue<=12) {
            NSDateFormatter *f=[NSDateFormatter new];
            value=([form isEqual:@"long"] ? f.monthSymbols : f.shortMonthSymbols)[value.integerValue-1];
        } else if (i && [form isEqual:@"numeric-leading-zeros"]) value=[NSString stringWithFormat:@"%02ld",value.integerValue];
        [values addObject:[NSString stringWithFormat:@"%@%@%@",citationAttr(part,@"prefix"),value,citationAttr(part,@"suffix")]];
    }
    return values.count ? [values componentsJoinedByString:citationAttr(node,@"delimiter")] : raw;
}
static BOOL citationMatches(NSXMLElement *condition,NSDictionary *record) {
    NSString *match=citationAttr(condition,@"match");
    NSMutableArray *tests=[NSMutableArray array];
    NSArray *types=scholarParts(citationAttr(condition,@"type"),@" ");
    if (types.count) [tests addObject:@([types containsObject:record[@"type"] ?: @"book"])];
    for (NSString *variable in scholarParts(citationAttr(condition,@"variable"),@" ")) [tests addObject:@([record[variable] length]>0)];
    for (NSString *variable in scholarParts(citationAttr(condition,@"is-numeric"),@" ")) {
        NSScanner *scan=[NSScanner scannerWithString:record[variable] ?: @""];
        [tests addObject:@([scan scanInteger:NULL] && scan.atEnd)];
    }
    if ([match isEqual:@"none"]) return ![tests containsObject:@YES];
    if ([match isEqual:@"any"]) return [tests containsObject:@YES];
    return ![tests containsObject:@NO];
}
