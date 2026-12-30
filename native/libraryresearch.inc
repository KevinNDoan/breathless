// Results keep offsets in the original UTF-16 source, not in a normalized
// search string. Opening a result never changes inclusion in the manuscript.
- (NSArray *)libraryPassages:(NSDictionary *)file metadata:(BOOL)metadata {
    NSString *archive=file[@"archive"] ?: file[@"rtfd"] ?: @"", *kind=file[@"kind"] ?: @"Document";
    NSMutableArray *parts=[NSMutableArray array], *passages=[NSMutableArray array];
    NSString *title=file[@"title"] ?: @"Untitled";
    if ([kind isEqual:@"Manuscript"]) {
        BLBinder *binder=[BLBinder decode:archive];
        for (BLPart *p in binder.all) {
            if (p.discarded || p.role.length || (p.folder && !p.body.length)) continue;
            BOOL excluded=NO; BLPart *chapter=p;
            for (BLPart *ancestor=p;ancestor;ancestor=ancestor.parent) {
                if ([ancestor.data[@"exclude"] boolValue]) excluded=YES;
                if (ancestor.parent==binder.draft) chapter=ancestor;
            }
            [parts addObject:@{@"path":p.uid,@"text":p.body ?: @"",@"title":p.title,@"chapter":chapter.title,
                @"excluded":@(excluded),@"archive":p.data[@"rtfd"] ?: @"",@"name":p.asset ? p.title : @""}];
        }
    } else if ([kind isEqual:@"Latex"] && archive.length) {
        NSDictionary *project=[NSJSONSerialization JSONObjectWithData:[archive dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        if (![project isKindOfClass:NSDictionary.class] || ![project[@"files"] isKindOfClass:NSDictionary.class]) return @[];
        for (NSString *name in [[project[@"files"] allKeys] sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
            NSString *body=@"", *raw=project[@"files"][name];
            if ([raw isKindOfClass:NSString.class] && [@[@"tex",@"ltx",@"bib",@"txt",@"sty",@"cls"] containsObject:name.pathExtension.lowercaseString]) {
                NSData *bytes=[[NSData alloc]initWithBase64EncodedString:raw options:0];
                body=bytes ? [[NSString alloc]initWithData:bytes encoding:NSUTF8StringEncoding] : nil;
            }
            [parts addObject:@{@"path":name,@"text":body ?: @"",@"title":name,@"name":name}];
        }
    } else [parts addObject:@{@"path":@"",@"title":title,@"text":file[@"body"] ?: @"",@"archive":archive}];
    for (NSDictionary *part in parts) @autoreleasepool {
        NSString *text=part[@"text"];
        BLWritingView *view=nil;
        if ([part[@"archive"] length]) {
            view=[[BLWritingView alloc]initWithFrame:NSMakeRect(0,0,612,792)];
            if ([view loadBody:text archive:part[@"archive"]]) text=view.string; else view=nil;
        }
        __block NSString *heading=part[@"title"], *chapter=part[@"chapter"] ?: heading;
        void (^add)(NSString *,NSUInteger,NSString *)=^(NSString *s,NSUInteger start,NSString *scope) {
            if (!s.length) return;
            [passages addObject:@{@"heading":heading,@"chapter":chapter,@"path":part[@"path"],@"offset":@(start),
                 @"text":s,@"scope":scope ?: @"",@"excluded":part[@"excluded"] ?: @NO}];
        };
        if (metadata && [part[@"name"] length]) add(part[@"name"],0,@"File name");
        if (metadata && view) [view.textStorage enumerateAttributesInRange:NSMakeRange(0,text.length) options:0 usingBlock:^(NSDictionary *attrs,NSRange r,BOOL *stop){
            (void)stop;
            if ([attrs[@"BLImageDescription"] isKindOfClass:NSString.class]) add(attrs[@"BLImageDescription"],r.location,@"Description");
            NSTextAttachment *attachment=attrs[NSAttachmentAttributeName];
            if (attachment) add(attachment.fileWrapper.preferredFilename ?: attachment.fileWrapper.filename,r.location,@"File name");
            if (attrs[@"BLFigureReference"]) {
                NSRange paragraph=[text paragraphRangeForRange:r];
                add([text substringWithRange:paragraph],r.location,@"Caption");
            }
        }];
        [text enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByParagraphs usingBlock:^(NSString *s,NSRange r,NSRange full,BOOL *stop) {
            (void)full;(void)stop;if (!s.length) return;
            NSParagraphStyle *style=[view.textStorage attribute:NSParagraphStyleAttributeName atIndex:r.location effectiveRange:NULL];
            BOOL chapterStart=style.headerLevel==1 || [s hasPrefix:@"# "] || [s hasPrefix:@"\\chapter{"];
            if (chapterStart || style.headerLevel>0 || [s hasPrefix:@"## "] || [s hasPrefix:@"\\section{"] || [s hasPrefix:@"\\subsection{"]) {
                heading=s; if (chapterStart) chapter=s;
            }
            if (!metadata) add(s,r.location,@"");
            else if ([kind isEqual:@"Latex"] && [s containsString:@"\\caption{"]) add(s,r.location,@"Caption");
        }];
    }
    return passages;
}
- (void)openLibraryPassage:(NSDictionary *)hit key:(NSNumber *)key {
    if (!self.inEntry || self.editingID!=key.unsignedLongLongValue) [self libraryOpenFile:key.unsignedLongLongValue];
    if (!self.inEntry || self.editingID!=key.unsignedLongLongValue) return;
    if ([hit[@"path"] length]) {
        if (self.isBook) [self.book openDiscussionSection:hit[@"path"]];
        else if (self.isTeX) [self.tex openDiscussionPath:hit[@"path"]];
    }
    NSTextView *source=self.discussionSource;
    NSRange r=[hit[@"match"] rangeValue];
    if (!source || r.location>=source.string.length) return;
    r.length=MIN(r.length,source.string.length-r.location);
    [self.window makeFirstResponder:source];[source setSelectedRange:r];[source scrollRangeToVisible:r];[source showFindIndicatorForRange:r];
}
- (NSArray *)passageMatches:(NSArray *)passages term:(NSString *)term mode:(NSString *)mode {
    NSMutableArray *matches=[NSMutableArray array];
    if (!term.length) return matches;
    for (NSDictionary *p in passages) {
        if ([mode isEqual:@"excluded"] && ![p[@"excluded"] boolValue]) continue;
        NSString *s=p[@"text"];NSRange search=NSMakeRange(0,s.length);
        while (search.length) {
            NSRange found=[s rangeOfString:term options:NSCaseInsensitiveSearch|NSDiacriticInsensitiveSearch range:search];
            if (found.location==NSNotFound || !found.length) break;
            search=NSMakeRange(NSMaxRange(found),s.length-NSMaxRange(found));
            if ([mode isEqual:@"concordance"] && ((found.location && [NSCharacterSet.alphanumericCharacterSet characterIsMember:[s characterAtIndex:found.location-1]]) ||
                (NSMaxRange(found)<s.length && [NSCharacterSet.alphanumericCharacterSet characterIsMember:[s characterAtIndex:NSMaxRange(found)]]))) continue;
            NSMutableDictionary *hit=p.mutableCopy;
            BOOL media=[p[@"scope"] length]>0;
            hit[@"match"]=[NSValue valueWithRange:NSMakeRange([p[@"offset"] unsignedIntegerValue]+(media ? 0 : found.location),media ? 1 : found.length)];
            hit[@"local"]=[NSValue valueWithRange:found];
            [matches addObject:hit];
            if ([mode isEqual:@"headings"] || media) break;
        }
    }
    return matches;
}
- (void)showPassageMatches:(NSArray *)matches mode:(NSString *)mode term:(NSString *)term key:(NSNumber *)key passages:(NSArray *)passages {
    if (!matches.count) { BLMessage(self.window,@"No matches",term);return; }
    NSMutableAttributedString *report=[NSMutableAttributedString new];
    NSMutableDictionary *groups=[NSMutableDictionary dictionary];
    BOOL map=[mode isEqual:@"map"], headings=[mode isEqual:@"headings"];
    if (map) for (NSDictionary *p in passages) groups[p[@"chapter"]]=[NSMutableArray array];
    NSUInteger i=0;
    for (NSDictionary *hit in matches) {
        NSString *s=hit[@"text"], *identifier=@(i++).stringValue;NSRange match=[hit[@"local"] rangeValue];
        NSString *section=map ? hit[@"chapter"] : hit[@"heading"];
        if (!groups[section]) groups[section]=[NSMutableArray array];
        [groups[section] addObject:@[s,identifier]];
        if (headings || map) continue;
        if ([mode isEqual:@"concordance"]) {
            NSUInteger left=MIN(22,match.location),right=MIN(22,s.length-NSMaxRange(match));
            NSString *a=[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(match.location-left,left)]];
            NSString *b=[s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(NSMaxRange(match),right)]];
            NSString *context=[NSString stringWithFormat:@"%@%@  %@  %@\n",[@"" stringByPaddingToLength:22-left withString:@" " startingAtIndex:0],a,[s substringWithRange:match],b];
            [report appendAttributedString:[[NSAttributedString alloc]initWithString:context attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular],NSLinkAttributeName:identifier}]];
        } else BLReportLine(report,[hit[@"scope"] length] ? [NSString stringWithFormat:@"%@  ·  %@",section,hit[@"scope"]] : section,s,identifier);
    }
    void (^select)(id)=^(id identifier){
        if (![identifier isKindOfClass:NSString.class] || [identifier isEqual:@"accept"] || [identifier integerValue]<0 || (NSUInteger)[identifier integerValue]>=matches.count) return;
        NSDictionary *hit=matches[[identifier integerValue]];
        [self openLibraryPassage:hit key:hit[@"key"] ?: key];
    };
    if (headings) {
        BLGroupedResults *sheet=[[BLGroupedResults alloc]initWithTitle:term parent:self.window width:700 height:566];
        [sheet display:groups title:@"Collapse a heading or choose a paragraph to jump there." window:self.window pick:select];return;
    }
    if (map) {
        NSMutableOrderedSet *order=[NSMutableOrderedSet orderedSet];
        NSUInteger top=1;for (NSDictionary *p in passages) { [order addObject:p[@"chapter"]];top=MAX(top,[groups[p[@"chapter"]] count]); }
        for (NSString *name in order) {
            NSArray *rows=groups[name];
            NSString *bar=[@"" stringByPaddingToLength:rows.count ? MAX(1,rows.count*22/top) : 0 withString:@"▰" startingAtIndex:0];
            BLReportLine(report,[NSString stringWithFormat:@"%@     %@    %lu",name,bar,rows.count],nil,nil);
            for (NSArray *row in rows) BLReportLine(report,row[0],nil,row[1]);
        }
    }
    BLProjectReport(self.window,term,[NSString stringWithFormat:@"%lu matches   ·   Choose a result to open it.",matches.count],@[report],nil,nil,select);
}
- (void)researchLibrary:(NSString *)mode {
    if (![self captureLibraryChanges]) return;
    BOOL media=[mode isEqual:@"media"];
    NSNumber *key=self.librarySelection.firstObject;
    if (!key && !media) { [self showError:@"Select a file to search."];return; }
    if ([mode isEqual:@"changed"]) { [self changedPassages:key];return; }
    NSDictionary *names=@{@"excluded":@"Search excluded manuscript sections",@"media":@"Search image descriptions, captions and file names",
        @"headings":@"Find paragraphs by heading",@"map":@"Phrase map by chapter",@"concordance":@"Word concordance"};
    BLTextPromptWithAction(self.window,names[mode],media ? @"Search all current files in this library." : @"Search the selected file in reading order.",@"",@"Find",^(NSString *term){
        if (!term.length) return;
        NSMutableArray *passages=[NSMutableArray array];
        if (media) {
            for (NSDictionary *file in [self libraryQuery:@{@"action":@"catalog"}][@"files"]) @autoreleasepool {
                NSDictionary *record=[self libraryQuery:@{@"action":@"record",@"id":file[@"id"]}];
                for (NSDictionary *p in [self libraryPassages:record metadata:YES]) {
                    NSMutableDictionary *copy=p.mutableCopy;copy[@"key"]=file[@"id"];
                    copy[@"heading"]=[NSString stringWithFormat:@"%@   ·   %@",file[@"title"],p[@"heading"]];[passages addObject:copy];
                }
            }
        } else [passages addObjectsFromArray:[self libraryPassages:[self libraryQuery:@{@"action":@"record",@"id":key}] metadata:NO]];
        NSArray *results=[self passageMatches:passages term:term mode:mode];
        [self showPassageMatches:results mode:mode term:term key:key passages:passages];
    });
}
- (NSAttributedString *)changedPassagesIn:(NSString *)current earlier:(NSString *)prior query:(NSString *)query {
    NSArray *a=[prior componentsSeparatedByString:@"\n"],*b=[current componentsSeparatedByString:@"\n"];
    NSCountedSet *unchanged=[[NSCountedSet alloc]initWithArray:a];NSMutableAttributedString *report=[NSMutableAttributedString new];
    NSUInteger i=0;
    for (NSString *paragraph in b) {
        NSUInteger n=i++;
        if ([unchanged countForObject:paragraph]) { [unchanged removeObject:paragraph];continue; }
        if (!paragraph.length || ([query length] && [paragraph localizedStandardRangeOfString:query].location==NSNotFound)) continue;
        BLReportLine(report,paragraph,n<a.count ? [@"Earlier at this position    " stringByAppendingString:a[n]] : @"Added passage",@"earlier");
    }
    return report;
}
- (void)changedPassages:(NSNumber *)key {
    NSString *today=BLDayKey(NSDate.date);
    BLProjectForm(self.window,@"Search revisions",@[@[@"date",@"Changed since (YYYY-MM-DD)",today],@[@"query",@"Words in the current text",@""]],@"Search",^(NSDictionary *values){
        NSDateFormatter *formatter=[NSDateFormatter new];formatter.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; formatter.dateFormat=@"yyyy-MM-dd";
        NSDate *start=[formatter dateFromString:values[@"date"]];
        if (!start) { [self showError:@"Enter a valid date, such as 2026-04-16."];return; }
        NSDictionary *edits=[self libraryQuery:@{@"action":@"edits",@"id":key}]; NSDictionary *base=nil;
        for (NSDictionary *revision in edits[@"changes"]) if ([revision[@"time"] doubleValue]<=start.timeIntervalSince1970 &&
            (!base || [revision[@"time"] doubleValue]>[base[@"time"] doubleValue])) base=revision;
        if (!base) { BLMessage(self.window,@"No earlier version",@"Choose a date with a saved version before it.");return; }
        NSAttributedString *report=[self changedPassagesIn:edits[@"current"] earlier:base[@"body"] query:values[@"query"]];
        if (!report.length) { BLMessage(self.window,@"No changed passages",@"No changes matched that search.");return; }
        BLProjectReport(self.window,@"Changed passages",[@"Select a passage to review the full version from " stringByAppendingString:BLShortDate(base[@"time"])],@[report],nil,nil,^(id choice){
            if (![choice isEqual:@"earlier"]) return;
            NSMutableAttributedString *prior=[NSMutableAttributedString new];BLReportLine(prior,base[@"title"],base[@"body"],nil);
            BLProjectReport(self.window,@"Earlier version",BLShortDate(base[@"time"]),@[prior],nil,nil,nil);
        });
    });
}
