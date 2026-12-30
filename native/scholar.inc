// The bibliography and term catalog live inside the local document archive.
// No author, quotation or style information is sent to an external service.
static NSString *scholarTrim(NSString *text) {
    return [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] ?: @"";
}
static NSArray *scholarParts(NSString *text,NSString *delim) {
    NSMutableArray *items=[NSMutableArray array];
    for (NSString *s in [text componentsSeparatedByString:delim]) if (scholarTrim(s).length) [items addObject:scholarTrim(s)];
    return items;
}
static NSString *sourceJSON(id obj) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:obj options:NSJSONWritingSortedKeys error:NULL];
    return data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
}
static NSMutableDictionary *scholarDecode(NSString *raw) {
    NSMutableDictionary *result=[@{@"sources":[NSMutableArray array],@"terms":[NSMutableArray array]} mutableCopy];
    if (![raw isKindOfClass:NSString.class] || !raw.length) return result;
    NSDictionary *data=[NSJSONSerialization JSONObjectWithData:[raw dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![data isKindOfClass:NSDictionary.class]) return result;
    for (NSString *list in @[@"sources",@"terms"]) {
        if (![data[list] isKindOfClass:NSArray.class]) continue;
        for (id record in data[list]) {
            if (![record isKindOfClass:NSDictionary.class] || ![record[@"id"] isKindOfClass:NSString.class] ||
                ![record[@"title"] isKindOfClass:NSString.class]) continue;
            BOOL valid=YES;
            for (id value in [record allValues]) if (![value isKindOfClass:NSString.class]) { valid=NO; break; }
            if (valid) [result[list] addObject:record];
        }
    }
    if ([data[@"style"] isKindOfClass:NSString.class]) result[@"style"]=data[@"style"];
    return result;
}
- (NSTextView *)scholarText {
    return self.isTeX ? self.tex.source : self.isBook ? self.book.activeWriting : self.writing;
}
- (NSMutableDictionary *)scholarData {
    return scholarDecode(self.isTeX ? self.tex.scholarJSON : self.isBook ? self.book.binder.options[@"scholar"] : self.writing.publicationOptions[@"scholar"]);
}
- (void)saveScholar:(NSDictionary *)data {
    NSString *value=sourceJSON(data); if (!value.length) return;
    if (self.isTeX) {
        if (self.tex.readOnly) return;
        self.tex.scholarJSON=value; if (self.tex.changed) self.tex.changed();
    } else if (self.isBook) {
        if (self.book.readOnly) return;
        self.book.binder.options[@"scholar"]=value;
        if (self.book.changed) self.book.changed();
    } else if (self.writing.editable) [self.writing setPublicationValue:value key:@"scholar"];
}
static NSString *scholarKey(NSDictionary *record) {
    NSString *doi=scholarTrim(record[@"DOI"]).lowercaseString;
    for (NSString *prefix in @[@"https://doi.org/",@"http://doi.org/",@"doi:"]) if ([doi hasPrefix:prefix]) doi=scholarTrim([doi substringFromIndex:prefix.length]);
    if (doi.length) return [@"doi:" stringByAppendingString:doi];
    if ([record[@"ISBN"] length]) return [@"isbn:" stringByAppendingString:[record[@"ISBN"] stringByReplacingOccurrencesOfString:@"-" withString:@""]];
    return [NSString stringWithFormat:@"%@|%@|%@|%@",[record[@"title"] lowercaseString],record[@"issued"] ?: @"",[record[@"author"] lowercaseString] ?: @"",record[@"edition"] ?: @""];
}
static void addSourceValue(NSMutableDictionary *record,NSString *key,NSString *text) {
    if (!key.length || !text.length) return;
    if ([key isEqual:@"author"] && [record[key] length]) record[key]=[record[key] stringByAppendingFormat:@"; %@",text];
    else if (![record[key] length]) record[key]=text;
}
static NSArray *readRIS(NSString *s) {
    NSDictionary *keys=@{@"TI":@"title",@"T1":@"title",@"AU":@"author",@"A1":@"author",@"PY":@"issued",@"Y1":@"issued",
        @"PB":@"publisher",@"CY":@"publisher-place",@"JO":@"container-title",@"JF":@"container-title",@"T2":@"container-title",
        @"DO":@"DOI",@"SN":@"ISBN",@"UR":@"URL",@"VL":@"volume",@"IS":@"issue",@"SP":@"page",@"ET":@"edition",@"AB":@"abstract"};
    NSMutableDictionary *row=nil; NSMutableArray *records=[NSMutableArray array];
    for (NSString *line in [s componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
        if (line.length<5 || ![[line substringWithRange:NSMakeRange(2,3)] isEqual:@"  -"]) continue;
        NSString *tag=[line substringToIndex:2],*value=scholarTrim([line substringFromIndex:5]);
        if ([tag isEqual:@"TY"]) {
            row=[@{@"id":NSUUID.UUID.UUIDString,@"type":@{@"BOOK":@"book",@"CHAP":@"chapter",@"JOUR":@"article-journal"}[value] ?: @"article"} mutableCopy];
        } else if (row && [tag isEqual:@"ER"]) {
            if ([row[@"title"] length]) [records addObject:row.copy]; row=nil;
        } else if (row && [tag isEqual:@"EP"] && [row[@"page"] length]) row[@"page"]=[row[@"page"] stringByAppendingFormat:@"–%@",value];
        else if (row) addSourceValue(row,keys[tag],value);
    }
    if ([row[@"title"] length]) [records addObject:row.copy];
    return records;
}
static NSXMLDocument *scholarXML(NSString *s) {
    if (![s isKindOfClass:NSString.class] || !s.length || s.length>12*1024*1024 || [s localizedCaseInsensitiveContainsString:@"<!DOCTYPE"] ||
        [s localizedCaseInsensitiveContainsString:@"<!ENTITY"]) return nil;
    return [[NSXMLDocument alloc] initWithXMLString:s options:NSXMLNodeLoadExternalEntitiesNever error:NULL];
}
static NSArray *readEndNote(NSString *xmlText) {
    NSXMLDocument *doc=scholarXML(xmlText);
    NSDictionary *keys=@{@"title":@"title",@"author":@"author",@"year":@"issued",@"publisher":@"publisher",@"pub-location":@"publisher-place",
        @"secondary-title":@"container-title",@"electronic-resource-num":@"DOI",@"isbn":@"ISBN",@"url":@"URL",@"volume":@"volume",
        @"number":@"issue",@"pages":@"page",@"edition":@"edition",@"abstract":@"abstract"};
    NSMutableArray *records=[NSMutableArray array];
    for (NSXMLElement *node in [doc nodesForXPath:@"//*[local-name()='record']" error:NULL]) {
        NSMutableDictionary *row=[@{@"id":NSUUID.UUID.UUIDString} mutableCopy];
        for (NSXMLElement *field in [node nodesForXPath:@".//*" error:NULL]) {
            NSString *key=field.localName;
            if ([key isEqual:@"ref-type"]) {
                NSString *type=[[field attributeForName:@"name"].stringValue lowercaseString];
                row[@"type"]=[type containsString:@"journal"] ? @"article-journal" : type ?: @"book";
            }
            if (keys[key]) addSourceValue(row,keys[key],scholarTrim(field.stringValue));
        }
        if ([row[@"title"] length]) [records addObject:row.copy];
    }
    return records;
}
static NSArray *sourceProblems(NSArray *sources) {
    NSMutableArray *issues=[NSMutableArray array]; NSMutableDictionary *known=[NSMutableDictionary dictionary];
    BOOL family=NO,given=NO;
    for (NSDictionary *item in sources) {
        NSMutableArray *missing=[NSMutableArray array];
        for (NSString *k in @[@"title",@"author",@"issued"]) if (![item[k] length]) [missing addObject:[k isEqual:@"issued"] ? @"year" : k];
        if (![item[@"publisher"] length] && ![item[@"container-title"] length]) [missing addObject:@"publisher or journal"];
        if (missing.count) [issues addObject:@[item, [@"Missing " stringByAppendingString:[missing componentsJoinedByString:@", "]]]];
        for (NSString *field in @[@"ISBN",@"DOI"]) {
            if (![item[field] length]) continue;
            NSString *key=scholarKey(@{field:item[field]});
            if (known[key]) [issues addObject:@[item,[NSString stringWithFormat:@"Duplicate %@ with %@",field,known[key]]]];
            else known[key]=item[@"title"];
        }
        for (NSString *author in scholarParts(item[@"author"],@";")) {
            if ([author containsString:@","]) family=YES;
            else if ([author containsString:@" "]) given=YES;
        }
    }
    if (family && given) [issues addObject:@[sources.firstObject,@"Mixed author name order. Check family-first and given-first entries."]];
    return issues;
}
static NSString *sourceLocator(NSDictionary *r) {
    NSMutableArray *pieces=[NSMutableArray array];
    for (NSArray *pair in @[@[@"vol",@"vol."],@[@"chapter",@"ch."],@[@"verse",@"v."],@[@"pages",@"p."],@[@"time",@"at"]])
        if ([r[pair[0]] length]) [pieces addObject:[NSString stringWithFormat:@"%@ %@",pair[1],r[pair[0]]]];
    return [pieces componentsJoinedByString:@", "];
}
static NSString *sourceCitation(NSDictionary *r,NSDictionary *locator) {
    NSMutableArray *parts=[NSMutableArray array];
    for (NSString *k in @[@"author",@"issued",@"edition"]) if ([r[k] length]) [parts addObject:r[k]];
    if (!parts.count) [parts addObject:r[@"title"]];
    NSString *where=sourceLocator(locator); if (where.length) [parts addObject:where];
    return [NSString stringWithFormat:@"(%@)",[parts componentsJoinedByString:@", "]];
}
static NSString *sourceQuotation(NSDictionary *record) {
    NSString *original=record[@"original"] ?: @"";
    return [record[@"useTranslation"] boolValue] && [record[@"translation"] length] ? record[@"translation"] : original;
}
static NSArray *sourceDifferences(NSString *left,NSString *right) {
    NSMutableArray *strings=[NSMutableArray array],*tokens=[NSMutableArray array];
    for (NSString *s in @[left,right]) {
        NSMutableArray *ranges=[NSMutableArray array];
        [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationByWords usingBlock:^(NSString *word,NSRange range,NSRange enclosing,BOOL *stop){
            (void)enclosing; (void)stop; [ranges addObject:@[word.lowercaseString,[NSValue valueWithRange:range]]];
        }];
        [tokens addObject:ranges];
        [strings addObject:[[NSMutableAttributedString alloc] initWithString:s attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:14]}]];
    }
    NSUInteger m=[tokens[0] count],n=[tokens[1] count];
    if ((m+1)>3000000/(n+1)) return nil;
    NSMutableData *table=[NSMutableData dataWithLength:(m+1)*(n+1)*sizeof(uint32_t)];
    uint32_t *v=table.mutableBytes;
    for (NSUInteger i=1;i<=m;i++) for (NSUInteger j=1;j<=n;j++)
        v[i*(n+1)+j]=[tokens[0][i-1][0] isEqual:tokens[1][j-1][0]] ? v[(i-1)*(n+1)+j-1]+1 : MAX(v[(i-1)*(n+1)+j],v[i*(n+1)+j-1]);
    while (m || n) {
        NSUInteger stride=[tokens[1] count]+1;
        if (m && n && [tokens[0][m-1][0] isEqual:tokens[1][n-1][0]]) { m--; n--; continue; }
        BOOL added=n && (!m || v[m*stride+n-1]>=v[(m-1)*stride+n]);
        NSUInteger side=added ? 1 : 0, index=added ? --n : --m;
        [strings[side] addAttribute:NSBackgroundColorAttributeName value:added ? BLRGB(0xD1F0DD) : BLRGB(0xFADDD4) range:[tokens[side][index][1] rangeValue]];
    }
    return strings;
}

static NSArray *referenceIssues(NSAttributedString *text) {
    NSMutableDictionary *targets=[NSMutableDictionary dictionary]; NSMutableArray *checks=[NSMutableArray array],*issues=[NSMutableArray array];
    for (NSString *key in @[BLBookmarkAttribute,@"BLFigure",@"BLFigureReference",NSLinkAttributeName]) {
        [text enumerateAttribute:key inRange:NSMakeRange(0,text.length) options:0 usingBlock:^(id value,NSRange r,BOOL *stop){
            (void)stop; if (!value) return;
            NSString *identifier=[value description];
            if ([key isEqual:NSLinkAttributeName] && ![identifier hasPrefix:@"#"]) return;
            BOOL figure=[key hasPrefix:@"BLFigure"];
            NSString *label=[text.string substringWithRange:r];
            if ([key isEqual:BLBookmarkAttribute] || [key isEqual:@"BLFigure"]) {
                if (figure) {
                    NSRange line=[text.string lineRangeForRange:r]; NSUInteger start=NSMaxRange(line);
                    label=start<text.length ? scholarTrim([text.string substringWithRange:[text.string lineRangeForRange:NSMakeRange(start,0)]]) : @"";
                    if (!label.length) label=[NSString stringWithFormat:@"Figure %lu",targets.count+1];
                } else label=identifier;
                NSString *stored=figure ? identifier : [@"#" stringByAppendingString:identifier];
                targets[stored]=@{@"name":label,@"value":stored,@"figure":@(figure),@"range":[NSValue valueWithRange:r]};
            } else [checks addObject:@{@"name":label,@"value":identifier,@"key":key,@"figure":@(figure),@"range":[NSValue valueWithRange:r]}];
        }];
    }
    for (NSDictionary *ref in checks) {
        if (targets[ref[@"value"]]) continue;
        NSMutableArray *candidates=[NSMutableArray array];
        NSString *old=[ref[@"figure"] boolValue] ? ref[@"name"] : [ref[@"value"] substringFromIndex:1];
        NSCharacterSet *delimiters=NSCharacterSet.alphanumericCharacterSet.invertedSet;
        for (NSDictionary *target in targets.allValues) if ([ref[@"figure"] isEqual:target[@"figure"]]) {
            NSString *name=target[@"name"]; NSUInteger score=0;
            for (NSString *word in [old.lowercaseString componentsSeparatedByCharactersInSet:delimiters])
                if (word.length && [name localizedCaseInsensitiveContainsString:word]) score+=word.length;
            score+=[name.lowercaseString commonPrefixWithString:old.lowercaseString options:0].length;
            [candidates addObject:@[target,@(score)]];
        }
        [candidates sortUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){ return [b[1] compare:a[1]]; }];
        [issues addObject:@[ref,candidates]];
    }
    return issues;
}
- (void)showBrokenReference:(NSArray *)item editor:(BLWritingView *)editor {
    NSDictionary *ref=item[0]; NSArray *targets=item[1];
    NSRange range=[ref[@"range"] rangeValue];
    if (NSMaxRange(range)>editor.string.length) return;
    editor.selectedRange=range; [editor scrollRangeToVisible:range]; [editor showFindIndicatorForRange:range];
    if (!targets.count || !editor.editable) return;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *candidate in targets) [rows addObject:@[candidate[0][@"name"],[candidate[1] integerValue] ? @"Similar to the previous destination" : @"Other destination"]];
    BLReviewRows(self.window,@"Repair reference",@"Choose a new destination. The reference text stays in place.",rows,@"Relink",NO,^(NSIndexSet *selected){
        if (!selected.count || NSMaxRange(range)>editor.string.length ||
            ![[[editor.textStorage attribute:ref[@"key"] atIndex:range.location effectiveRange:NULL] description] isEqual:ref[@"value"]]) return;
        if (![editor shouldChangeTextInRange:range replacementString:nil]) return;
        [editor.textStorage addAttribute:ref[@"key"] value:targets[selected.firstIndex][0][@"value"] range:range];
        [editor didChangeText]; [editor.undoManager setActionName:@"Repair Reference"];
    });
}
- (BOOL)checkPrintReferences:(dispatch_block_t)next {
    BLWritingView *editor=self.isBook ? self.book.activeWriting : self.writing;
    NSArray *issues=referenceIssues(editor.textStorage); if (!issues.count) return NO;
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    for (NSUInteger i=0;i<issues.count;i++) {
        NSArray *issue=issues[i]; NSArray *targets=issue[1];
        BLReportLine(out,issue[0][@"name"],targets.count ? [@"Suggested destination    " stringByAppendingString:targets[0][0][@"name"]] : @"No matching destinations",@(i).stringValue);
    }
    BLProjectReport(self.window,@"Broken references",@"Select a link to review and repair it.",@[out],next ? @"Print Anyway" : nil,nil,^(id token){
        if ([token isEqual:@"accept"]) { if (next) next(); return; }
        NSUInteger i=[token integerValue]; if (i<issues.count) [self showBrokenReference:issues[i] editor:editor];
    });
    return YES;
}
- (NSMenu *)scholarMenu {
    NSMenu *m=[[NSMenu alloc] initWithTitle:@"Sources & Index"]; m.autoenablesItems=NO;
    BOOL locked=self.isBook ? self.book.readOnly : self.isTeX ? self.tex.readOnly : !self.writing.editable;
    for (NSArray *row in @[@[@"new",@"Add Source…"],@[@"import",@"Import RIS or EndNote XML…"],@[@"pdf",@"Read PDF Metadata…"],
        @[@"edit",@"Edit Sources & Editions…"],@[@"style",@"Choose CSL Style…"],@[@"check",@"Check Bibliography…"],
        @[@"bibliography",@"Preview Bibliography…"],@[],@[@"cite",@"Insert Citation…"],@[@"quote",@"Quote & Compare…"],
        @[@"broken",@"Check Internal References…"],@[],@[@"mark",@"Mark Index Term…"],@[@"term",@"Edit Index & List Tags…"],
        @[@"index",@"Generate Index…"],@[@"abbr",@"List of Abbreviations…"],@[@"figure",@"List of Illustrations…"],@[@"table",@"List of Tables…"]]) {
        if (!row.count) { [m addItem:NSMenuItem.separatorItem]; continue; }
        NSString *key=row[0];
        if (self.isTeX && [key isEqual:@"broken"]) continue;
        NSMenuItem *item=[m addItemWithTitle:row[1] action:@selector(scholarAction:) keyEquivalent:@""];
        item.target=self; item.identifier=key; item.enabled=!locked || [@[@"check",@"bibliography",@"index",@"abbr",@"figure",@"table",@"broken"] containsObject:key];
    }
    return m;
}

static NSString *citationAttr(NSXMLElement *node,NSString *key) {
    return [node attributeForName:key].stringValue ?: @"";
}
#import "citeformat.inc"
// Evaluate the local CSL bibliography subset with an explicit work budget.
// Circular macros and unresolved dependencies cannot exhaust the editor.
static NSString *citationNode(NSXMLElement *node,NSDictionary *record,NSDictionary *macros,NSUInteger depth,NSUInteger *remaining) {
    if (!node || !*remaining || depth>28) return @"";
    (*remaining)--;
    NSString *tag=node.localName,*variable=citationAttr(node,@"variable"),*value=@"";
    if ([tag isEqual:@"text"] || [tag isEqual:@"number"] || [tag isEqual:@"label"]) {
        NSString *macro=citationAttr(node,@"macro");
        if (macro.length) value=citationNode(macros[macro],record,macros,depth+1,remaining);
        else if (variable.length) value=record[variable] ?: @"";
        else if (citationAttr(node,@"term").length) value=citationTerm(citationAttr(node,@"term"),citationAttr(node,@"form"),NO,macros);
        else value=citationAttr(node,@"value");
        if ([tag isEqual:@"label"] && value.length) value=citationTerm(variable,citationAttr(node,@"form"),[value containsString:@"–"] || [value containsString:@"-"],macros);
    } else if ([tag isEqual:@"names"]) {
        for (NSString *part in scholarParts(variable,@" ")) if ([record[part] length]) { value=record[part]; break; }
        NSXMLElement *format=(id)[node nodesForXPath:@"./*[local-name()='name']" error:NULL].firstObject;
        value=citationPeople(value,format,macros);
        if (!value.length) {
            NSXMLElement *sub=(id)[node nodesForXPath:@"./*[local-name()='substitute']" error:NULL].firstObject;
            value=citationNode(sub,record,macros,depth+1,remaining);
        }
    } else if ([tag isEqual:@"date"]) value=citationDate(record[variable],node);
    else {
        NSMutableArray *parts=[NSMutableArray array];
        for (NSXMLElement *sub in node.children) {
            if (sub.kind!=NSXMLElementKind || !*remaining) continue;
            if ([tag isEqual:@"choose"] && ![sub.localName isEqual:@"else"]) {
                if (!citationMatches(sub,record)) continue;
            }
            NSString *child=citationNode(sub,record,macros,depth+1,remaining);
            if (child.length) [parts addObject:child];
            if ([tag isEqual:@"choose"] || ([tag isEqual:@"substitute"] && child.length)) break;
        }
        value=[parts componentsJoinedByString:citationAttr(node,@"delimiter")];
    }
    if (!value.length || value.length>100000) return @"";
    NSString *style=citationAttr(node,@"text-case");
    if ([style isEqual:@"uppercase"]) value=value.uppercaseString;
    if ([style isEqual:@"lowercase"]) value=value.lowercaseString;
    if ([style isEqual:@"title"]) value=value.capitalizedString;
    if ([citationAttr(node,@"quotes") isEqual:@"true"]) value=[NSString stringWithFormat:@"“%@”",value];
    return [NSString stringWithFormat:@"%@%@%@",citationAttr(node,@"prefix"),value,citationAttr(node,@"suffix")];
}
static NSString *sourceBibliography(NSArray *records,NSString *style) {
    NSXMLDocument *csl=scholarXML(style);
    NSXMLElement *layout=(id)[csl nodesForXPath:@"//*[local-name()='bibliography']/*[local-name()='layout']" error:NULL].firstObject;
    NSMutableDictionary *macros=[NSMutableDictionary dictionary];
    for (NSXMLElement *macro in [csl nodesForXPath:@"//*[local-name()='macro']" error:NULL]) macros[citationAttr(macro,@"name")]=macro;
    for (NSXMLElement *term in [csl nodesForXPath:@"//*[local-name()='locale']/*[local-name()='terms']/*[local-name()='term']" error:NULL]) {
        NSString *key=[@"term:" stringByAppendingString:citationAttr(term,@"name")]; macros[key]=term;
    }
    if (style.length && !layout) return nil;
    NSArray *sortKeys=[csl nodesForXPath:@"//*[local-name()='bibliography']/*[local-name()='sort']/*[local-name()='key']" error:NULL];
    if (sortKeys.count) records=[records sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
        for (NSXMLElement *key in sortKeys) {
            NSString *variable=citationAttr(key,@"variable"),*macro=citationAttr(key,@"macro"); NSUInteger budget=2048;
            NSString *left=variable.length ? a[variable] : citationNode(macros[macro],a,macros,0,&budget);
            NSString *right=variable.length ? b[variable] : citationNode(macros[macro],b,macros,0,&budget);
            NSComparisonResult order=[(left ?: @"") localizedStandardCompare:right ?: @""];
            if (order!=NSOrderedSame) return [citationAttr(key,@"sort") isEqual:@"descending"] ? -order : order;
        }
        return NSOrderedSame;
    }];
    NSMutableArray *lines=[NSMutableArray array];
    for (NSDictionary *rec in records) {
        NSString *line=nil;
        if (layout) {
            NSUInteger remaining=4096; line=citationNode(layout,rec,macros,0,&remaining);
            if (!line.length || !remaining) return nil;
        } else {
            NSMutableArray *fields=[NSMutableArray array];
            for (NSString *key in @[@"author",@"title",@"container-title",@"edition",@"publisher",@"issued",@"page",@"DOI",@"URL"])
                if ([rec[key] length]) [fields addObject:rec[key]];
            line=[fields componentsJoinedByString:@". "];
        }
        [lines addObject:line];
    }
    if (sortKeys.count) return [lines componentsJoinedByString:@"\n\n"];
    return [[lines sortedArrayUsingSelector:@selector(localizedStandardCompare:)] componentsJoinedByString:@"\n\n"];
}
static NSDictionary *readPDFRecord(PDFDocument *pdf) {
    NSDictionary *attributes=pdf.documentAttributes;
    NSString *page=pdf.pageCount ? [pdf pageAtIndex:0].string : nil;
    NSArray *lines=scholarParts(page,@"\n");
    NSString *name=[attributes[PDFDocumentTitleAttribute] isKindOfClass:NSString.class] ? attributes[PDFDocumentTitleAttribute] : @"";
    NSString *author=[attributes[PDFDocumentAuthorAttribute] isKindOfClass:NSString.class] ? attributes[PDFDocumentAuthorAttribute] : @"";
    NSDate *date=attributes[PDFDocumentCreationDateAttribute];
    NSString *year=[date isKindOfClass:NSDate.class] ? @([NSCalendar.currentCalendar component:NSCalendarUnitYear fromDate:date]).stringValue : @"";
    return @{@"id":NSUUID.UUID.UUIDString,@"title":name.length ? name : lines.firstObject ?: @"",@"author":author,@"issued":year,
        @"first":lines.firstObject ?: @"",@"second":lines.count>1 ? lines[1] : @""};
}
static NSString *scholarRanges(NSIndexSet *values) {
    NSMutableArray *strings=[NSMutableArray array];
    [values enumerateRangesUsingBlock:^(NSRange r,BOOL *stop){
        (void)stop;
        [strings addObject:r.length>1 ? [NSString stringWithFormat:@"%lu–%lu",r.location,NSMaxRange(r)-1] : @(r.location).stringValue];
    }];
    return [strings componentsJoinedByString:@", "];
}
static NSArray *buildTermList(NSArray *all,NSString *kind,PDFDocument *pdf,NSString *body) {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *entry in all) {
        if (![entry[@"kind"] isEqual:kind]) continue;
        NSMutableIndexSet *pages=[NSMutableIndexSet indexSet]; NSMutableArray *positions=[NSMutableArray array];
        NSMutableArray *variants=[scholarParts(entry[@"variants"],@",") mutableCopy];
        if ([entry[@"title"] length]) [variants insertObject:entry[@"title"] atIndex:0];
        for (NSString *variant in variants) {
            if (!variant.length) continue;
            NSRegularExpression *rx=[NSRegularExpression regularExpressionWithPattern:[NSString stringWithFormat:@"(?<![\\p{L}\\p{N}])%@(?![\\p{L}\\p{N}])",[NSRegularExpression escapedPatternForString:variant]] options:NSRegularExpressionCaseInsensitive error:NULL];
            for (NSTextCheckingResult *hit in [rx matchesInString:body options:0 range:NSMakeRange(0,body.length)]) [positions addObject:[NSValue valueWithRange:hit.range]];
            for (NSUInteger i=0;i<pdf.pageCount;i++) {
                NSString *s=[pdf pageAtIndex:i].string;
                if (s.length && [rx firstMatchInString:s options:0 range:NSMakeRange(0,s.length)]) [pages addIndex:i+1];
            }
        }
        NSMutableArray *bits=[NSMutableArray arrayWithObject:entry[@"title"]];
        if ([entry[@"sub"] length]) [bits addObject:entry[@"sub"]];
        if (pages.count) [bits addObject:scholarRanges(pages)];
        if ([entry[@"see"] length]) [bits addObject:[@"See " stringByAppendingString:entry[@"see"]]];
        [rows addObject:@{@"label":[bits componentsJoinedByString:@"    "],@"record":entry,@"positions":positions}];
    }
    [rows sortUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b){ return [a[@"label"] localizedStandardCompare:b[@"label"]]; }];
    return rows;
}
- (void)scholarInsert:(NSString *)s {
    NSTextView *editor=self.scholarText;
    if (!editor.editable || !s.length) { NSBeep(); return; }
    if (self.isTeX) {
        NSMutableString *escaped=[NSMutableString string];
        NSDictionary *replace=@{@"\\":@"\\textbackslash{}",@"^":@"\\textasciicircum{}",@"~":@"\\textasciitilde{}",
            @"#":@"\\#",@"%":@"\\%",@"$":@"\\$",@"&":@"\\&",@"_":@"\\_",@"{":@"\\{",@"}":@"\\}"};
        [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *t,NSRange r,NSRange x,BOOL *stop){
            (void)r;(void)x;(void)stop; [escaped appendString:replace[t] ?: t];
        }];
        s=escaped;
    }
    [editor insertText:s replacementRange:editor.selectedRange]; [self.window makeFirstResponder:editor];
}
- (void)scholarEdit:(NSDictionary *)source index:(NSUInteger)index fields:(NSArray *)fields list:(NSString *)list {
    NSMutableDictionary *data=self.scholarData; BOOL term=[list isEqual:@"terms"];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *row in fields) [rows addObject:@[row[0],row[1],source[row[0]] ?: @"",row.count>2 ? row[2] : @""]];
    if (!term && index!=NSNotFound) [rows addObject:@[@"newEdition",@"Save as a separate edition of this work",@NO]];
    if (index!=NSNotFound) [rows addObject:@[@"remove",@"Remove this record",@NO]];
    BLProjectForm(self.window,term ? @"Index and list tags" : @"Bibliography record",rows,@"Save",^(NSDictionary *v){
        NSMutableDictionary *next=source.mutableCopy ?: [NSMutableDictionary dictionary];
        NSMutableArray *records=data[list];
        if ([v[@"remove"] boolValue]) {
            if (index<records.count) [records removeObjectAtIndex:index];
            [self saveScholar:data]; return;
        }
        if (![v[@"title"] length] || (term && ![@[@"index",@"abbr",@"figure",@"table"] containsObject:v[@"kind"]])) {
            BLMessage(self.window,@"Check the record",@"A title and a valid category are required."); return;
        }
        for (NSArray *spec in fields) next[spec[0]]=v[spec[0]];
        BOOL edition=[v[@"newEdition"] boolValue];
        if (edition) next[@"parent"]=[source[@"parent"] length] ? source[@"parent"] : source[@"id"];
        if (index==NSNotFound || edition) { next[@"id"]=NSUUID.UUID.UUIDString; [records addObject:next]; }
        else if (index<records.count) records[index]=next;
        [self saveScholar:data];
        NSTextView *text=self.scholarText;
        if (term && index==NSNotFound && !self.isTeX && text.selectedRange.length && [text shouldChangeTextInRange:text.selectedRange replacementString:nil]) {
            [text.textStorage addAttribute:@"BLIndexMark" value:next[@"id"] range:text.selectedRange]; [text didChangeText];
        }
    });
}
- (void)sourceForm:(NSDictionary *)source index:(NSUInteger)i {
    [self scholarEdit:source index:i fields:@[@[@"title",@"Title"],@[@"author",@"Authors, separated by semicolons"],
        @[@"issued",@"Publication year"],@[@"edition",@"Edition"],@[@"type",@"CSL type",@"book, chapter or article-journal"],
        @[@"publisher",@"Publisher"],@[@"container-title",@"Journal or collection"],@[@"volume",@"Volume"],@[@"issue",@"Issue"],
        @[@"page",@"Source pages"],@[@"DOI",@"DOI"],@[@"ISBN",@"ISBN"],@[@"URL",@"URL"]] list:@"sources"];
}
- (void)termForm:(NSDictionary *)term index:(NSUInteger)i {
    [self scholarEdit:term index:i fields:@[@[@"title",@"Term or label"],@[@"kind",@"Category    index, abbr, figure or table"],
        @[@"variants",@"Variants, separated by commas"],@[@"sub",@"Subentry, definition or caption"],@[@"see",@"Cross-reference"]] list:@"terms"];
}
- (void)sourceImport:(NSArray *)incoming {
    if (!incoming.count) { BLMessage(self.window,@"No records found",@"Choose a local RIS or EndNote XML export with titled records."); return; }
    NSMutableDictionary *data=self.scholarData,*known=[NSMutableDictionary dictionary];
    NSMutableArray *records=data[@"sources"],*rows=[NSMutableArray array];
    for (NSUInteger i=0;i<records.count;i++) known[scholarKey(records[i])]=@(i);
    for (NSDictionary *row in incoming) {
        NSNumber *prior=known[scholarKey(row)];
        NSString *note=prior ? [@"Fill missing fields in " stringByAppendingString:records[prior.unsignedIntegerValue][@"title"]] : @"Add as a new source";
        [rows addObject:@[row[@"title"],note]];
    }
    BLReviewRows(self.window,@"Review bibliography import",@"Choose records to keep. Existing fields take priority.",rows,@"Import",YES,^(NSIndexSet *selected){
        [selected enumerateIndexesUsingBlock:^(NSUInteger i,BOOL *stop){
            (void)stop;
            NSDictionary *row=incoming[i]; NSString *key=scholarKey(row); NSNumber *prior=known[key];
            if (!prior) { known[key]=@(records.count); [records addObject:row]; }
            else {
                NSMutableDictionary *merged=[records[prior.unsignedIntegerValue] mutableCopy];
                for (NSString *name in row) if (![merged[name] length]) merged[name]=row[name];
                records[prior.unsignedIntegerValue]=merged;
            }
        }];
        [self saveScholar:data];
    });
}
- (void)browseSources:(NSString *)mode {
    NSMutableDictionary *data=self.scholarData; NSArray *records=data[@"sources"];
    BOOL style=[mode isEqual:@"style"],pdf=[mode isEqual:@"pdf"];
    NSOpenPanel *open=NSOpenPanel.openPanel;
    if (style) open.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"csl"],UTTypeXML];
    else if (pdf) open.allowedContentTypes=@[UTTypePDF];
    else open.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"ris"],UTTypeXML];
    [open beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
        if (answer!=NSModalResponseOK) return;
        if (pdf) {
            PDFDocument *paper=[[PDFDocument alloc] initWithURL:open.URL];
            if (!paper.pageCount || paper.isLocked) { BLMessage(self.window,@"Can’t inspect PDF",@"Choose an unlocked local PDF."); return; }
            NSDictionary *result=readPDFRecord(paper);
            NSMutableAttributedString *out=[NSMutableAttributedString new];
            BLReportLine(out,@"Embedded metadata",[NSString stringWithFormat:@"%@\n%@   %@",result[@"title"],result[@"author"],result[@"issued"]],nil);
            BLReportLine(out,@"First page",[paper pageAtIndex:0].string,nil);
            BLProjectReport(self.window,@"Check PDF metadata",@"Review the title-page suggestions before saving individual fields.",@[out],@"Use Metadata",@"Use First Lines",^(id key){
                NSMutableDictionary *v=result.mutableCopy;
                if ([key isEqual:@"alternate"]) {
                    if ([v[@"first"] length]) v[@"title"]=v[@"first"];
                    if ([v[@"second"] length]) v[@"author"]=v[@"second"];
                }
                [v removeObjectsForKeys:@[@"first",@"second"]];
                [self sourceForm:v index:NSNotFound];
            }); return;
        }
        NSString *raw=[NSString stringWithContentsOfURL:open.URL usedEncoding:NULL error:NULL];
        if (!raw.length) { BLMessage(self.window,@"Can’t read file",@"Select a local text or XML file."); return; }
        if (!style) { [self sourceImport:[open.URL.pathExtension.lowercaseString isEqual:@"ris"] ? readRIS(raw) : readEndNote(raw)]; return; }
        NSString *preview=sourceBibliography(records,raw);
        if (!preview.length) { BLMessage(self.window,@"No CSL preview",@"Add sources first and use an independent style with a supported bibliography layout."); return; }
        BLProjectReport(self.window,@"Preview local CSL style",@"Text preview. Locale, advanced sorting and typography may differ.",@[[[NSAttributedString alloc] initWithString:preview]],@"Use Style",nil,^(id token){
            if ([token isEqual:@"accept"]) { data[@"style"]=raw; [self saveScholar:data]; }
        });
    }];
}


- (void)quoteOrCite:(NSUInteger)index data:(NSMutableDictionary *)data quote:(BOOL)quote {
    NSDictionary *old=data[@"sources"][index];
    NSMutableArray *rows=[NSMutableArray array];
    if (quote) {
        NSString *selected=self.scholarText.selectedRange.length ? [self.scholarText.string substringWithRange:self.scholarText.selectedRange] : @"";
        [rows addObject:@[@"original",@"Original-language quotation",old[@"original"] ?: selected]];
        [rows addObject:@[@"translation",@"Translation",old[@"translation"] ?: @""]];
        [rows addObject:@[@"useTranslation",@"Publish the translation",@([old[@"useTranslation"] boolValue])]];
        [rows addObject:@[@"excerpt",@"Passage copied from the local source",old[@"excerpt"] ?: @""]];
    }
    for (NSArray *field in @[@[@"pages",@"Pages"],@[@"vol",@"Volume"],@[@"chapter",@"Chapter"],@[@"verse",@"Verse"],@[@"time",@"Timestamp"]])
        [rows addObject:@[field[0],field[1],old[field[0]] ?: ([field[0] isEqual:@"pages"] ? old[@"page"] ?: @"" : @"")]];
    BLProjectForm(self.window,old[@"title"],rows,quote ? @"Compare" : @"Insert",^(NSDictionary *v) {
        NSMutableDictionary *record=old.mutableCopy;
        for (NSString *key in v) record[key]=[v[key] description];
        NSString *citation=sourceCitation(record,record);
        if (!quote) {
            data[@"sources"][index]=record; [self saveScholar:data]; [self scholarInsert:citation]; return;
        }
        if (![record[@"original"] length] || ![record[@"excerpt"] length]) { BLMessage(self.window,@"Supply both passages",@"Include the original quotation and the text to check it against."); return; }
        NSArray *columns=sourceDifferences(record[@"excerpt"],record[@"original"]);
        if (!columns) { BLMessage(self.window,@"Choose shorter passages",@"Use a smaller selection from the local source for comparison."); return; }
        BLProjectReport(self.window,@"Verify quotation",@"Left shows omissions from the local source. Right shows added words.",columns,@"Insert Quotation",@"Save Only",^(id token){
            data[@"sources"][index]=record; [self saveScholar:data];
            if ([token isEqual:@"accept"]) [self scholarInsert:[NSString stringWithFormat:@"“%@” %@",sourceQuotation(record),citation]];
        });
    });
}
- (void)scholarAction:(NSMenuItem *)item {
    NSString *key=item.identifier;
    if (!self.inEntry || self.window.attachedSheet) return;
    NSMutableDictionary *data=self.scholarData;
    if ([key isEqual:@"new"]) { [self sourceForm:@{} index:NSNotFound]; return; }
    if ([key isEqual:@"mark"]) {
        NSTextView *view=self.scholarText;
        NSString *term=view.selectedRange.length ? [view.string substringWithRange:view.selectedRange] : @"";
        [self termForm:@{@"title":term,@"kind":@"index"} index:NSNotFound]; return;
    }
    if ([@[@"style",@"pdf",@"import"] containsObject:key]) { [self browseSources:key]; return; }
    if ([key isEqual:@"broken"]) {
        if (![self checkPrintReferences:nil]) BLMessage(self.window,@"No broken references found",@"The selected text area’s bookmark and figure references have destinations.");
        return;
    }
    if ([@[@"index",@"abbr",@"figure",@"table"] containsObject:key]) {
        NSData *bytes=self.isTeX ? self.tex.renderedPDF : self.isBook ? BLSubmissionData(self.book.sections,self.displayName,@"pdf",nil) : self.writing.proofPDF;
        PDFDocument *pdf=bytes.length ? [[PDFDocument alloc] initWithData:bytes] : nil;
        NSTextView *editor=self.scholarText;
        NSArray *rows=buildTermList(data[@"terms"],key,pdf,editor.string ?: @"");
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        for (NSUInteger i=0;i<rows.count;i++) BLReportLine(out,rows[i][@"label"],nil,[rows[i][@"positions"] count] ? @(i).stringValue : nil);
        if (!out.length) { BLMessage(self.window,@"No matching tags",@"Use Mark Index Term and choose index, abbr, figure or table."); return; }
        BLProjectReport(self.window,item.title,@"Page numbers use the current PDF. Choose a linked row to find the term.",@[out],editor.editable ? @"Insert List" : nil,nil,^(id token){
            if ([token isEqual:@"accept"]) [self scholarInsert:out.string];
            else {
                NSRange r=[[rows[[token integerValue]][@"positions"] firstObject] rangeValue];
                if (NSMaxRange(r)>editor.string.length) return;
                editor.selectedRange=r; [editor scrollRangeToVisible:r]; [editor showFindIndicatorForRange:r];
            }
        }); return;
    }
    NSArray *records=data[[key isEqual:@"term"] ? @"terms" : @"sources"];
    if (!records.count) { BLMessage(self.window,@"Nothing to review",@"Add a source or mark a term first."); return; }
    if ([key isEqual:@"bibliography"]) {
        NSString *s=sourceBibliography(records,data[@"style"]);
        if (!s.length) { BLMessage(self.window,@"No bibliography output",@"Check the selected CSL file and your publication details."); return; }
        BLProjectReport(self.window,@"Bibliography",@"Compiled from this project’s local sources.",@[[[NSAttributedString alloc] initWithString:s]],self.scholarText.editable ? @"Insert" : nil,nil,^(id action){
            if ([action isEqual:@"accept"]) [self scholarInsert:s];
        }); return;
    }
    NSMutableArray *rows=[NSMutableArray array],*indices=[NSMutableArray array];
    if ([key isEqual:@"check"]) {
        for (NSArray *issue in sourceProblems(records)) {
            [rows addObject:@[issue[0][@"title"],issue[1]]]; [indices addObject:@([records indexOfObject:issue[0]])];
        }
        if (!rows.count) { BLMessage(self.window,@"Bibliography checked",@"No missing details, duplicate identifiers or mixed name order were found."); return; }
    } else for (NSUInteger i=0;i<records.count;i++) {
        NSDictionary *record=records[i]; NSMutableArray *labels=[NSMutableArray array];
        for (NSString *name in @[@"author",@"edition",@"issued",@"kind",@"sub"]) if ([record[name] length]) [labels addObject:record[name]];
        if ([record[@"parent"] length]) for (NSDictionary *parent in records) if ([parent[@"id"] isEqual:record[@"parent"]]) [labels addObject:[@"Edition of " stringByAppendingString:parent[@"title"]]];
        [rows addObject:@[record[@"title"],[labels componentsJoinedByString:@"  ·  "]]]; [indices addObject:@(i)];
    }
    BLReviewRows(self.window,item.title,@"Choose one record to continue.",rows,@"Continue",NO,^(NSIndexSet *idx){
        if (!idx.count) return;
        NSUInteger i=[indices[idx.firstIndex] unsignedIntegerValue];
        if ([key isEqual:@"term"]) [self termForm:records[i] index:i];
        else if ([key isEqual:@"quote"] || [key isEqual:@"cite"]) [self quoteOrCite:i data:data quote:[key isEqual:@"quote"]];
        else [self sourceForm:records[i] index:i];
    });
}

