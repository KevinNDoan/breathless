// A review exchange never serializes the document, attachments, revision
// snapshots, personal preferences or unposted drafts. Import only plain data.
static NSMutableDictionary *reviewFields(NSDictionary *thread,NSString *initials) {
    NSMutableDictionary *safe=[NSMutableDictionary dictionary];
    for (NSString *k in @[@"id",@"scope",@"start",@"length",@"quote",@"lost",@"resolved",@"decision"]) if (thread[k]) safe[k]=thread[k];
    NSMutableArray *messages=[NSMutableArray array];
    for (NSDictionary *m in thread[@"messages"]) {
        NSMutableDictionary *copy=[@{@"date":m[@"date"],@"text":m[@"text"]} mutableCopy];
        if (initials.length) copy[@"initials"]=initials;
        else if ([m[@"initials"] length]) copy[@"initials"]=m[@"initials"];
        [messages addObject:copy];
    }
    safe[@"messages"]=messages;
    return safe;
}
- (NSData *)reviewData:(NSString *)initials {
    NSMutableArray *comments=[NSMutableArray array];
    for (NSDictionary *t in self.threads) [comments addObject:reviewFields(t,initials)];
    return [NSJSONSerialization dataWithJSONObject:@{@"breathlessReview":@1,@"comments":comments} options:NSJSONWritingPrettyPrinted error:nil];
}
- (NSMutableDictionary *)commentByID:(NSString *)key {
    for (NSMutableDictionary *t in self.threads) if ([key isEqual:t[@"id"]]) return t;
    return nil;
}
static BOOL sameReply(NSDictionary *a,NSDictionary *b) {
    return [a[@"date"] isEqual:b[@"date"]] && [a[@"text"] isEqual:b[@"text"]];
}
- (NSDictionary *)importScopes {
    NSMutableDictionary *sources=self.reviewSources ? self.reviewSources().mutableCopy : [NSMutableDictionary dictionary];
    NSDictionary *ranges=self.ranges();
    for (NSString *key in ranges) {
        NSRange r=[ranges[key] rangeValue];
        if (validRange(r,self.source.string.length)) sources[key]=[self.source.string substringWithRange:r];
    }
    return sources;
}
// PDF selection rectangles may add line breaks, hyphenation or ligatures.
// Quote the words literally and never guess between repeated occurrences.
static NSRegularExpression *pdfQuotePattern(NSString *q) {
    if (q.length>8192) return nil;
    NSArray *tokens=[q.precomposedStringWithCompatibilityMapping componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSMutableString *pattern=[NSMutableString string];
    BOOL hyphen=NO;
    for (NSString *token in tokens) {
        if (!token.length) continue;
        if (pattern.length && !hyphen) [pattern appendString:@"\\s++"];
        hyphen=token.length>1 && ([token hasSuffix:@"-"] || [token hasSuffix:@"\u00ad"]);
        NSString *word=hyphen ? [token substringToIndex:token.length-1] : token;
        [pattern appendString:[NSRegularExpression escapedPatternForString:word]];
        if (hyphen) [pattern appendString:@"[-\u00ad]?+\\s*+"];
    }
    return pattern.length ? [NSRegularExpression regularExpressionWithPattern:pattern options:0 error:nil] : nil;
}
- (void)locateImported:(NSMutableDictionary *)t scopes:(NSDictionary *)scopes {
    NSString *q=t[@"quote"], *original=scopes[t[@"scope"]];
    t[@"lost"]=@YES;
    if (!q.length) return;
    if (original && validRange(anchor(t),original.length) && [[original substringWithRange:anchor(t)] isEqual:q]) {
        [t removeObjectForKey:@"lost"]; return;
    }
    NSRegularExpression *pdf=[t[@"scope"] isEqual:@"PDF"] ? pdfQuotePattern(q) : nil;
    __block NSString *match=nil; __block NSRange found=NSMakeRange(0,0);
    for (NSString *scope in scopes) {
        NSString *s=scopes[scope];
        if (pdf) {
            __block BOOL ambiguous=NO;
            [pdf enumerateMatchesInString:s options:0 range:NSMakeRange(0,s.length) usingBlock:^(NSTextCheckingResult *hit,NSMatchingFlags flags,BOOL *stop){
                (void)flags;
                if (!hit) return;
                if (match) { ambiguous=YES; *stop=YES; return; }
                match=scope; found=hit.range;
            }];
            if (ambiguous) return;
        } else {
            NSRange r=[s rangeOfString:q options:NSLiteralSearch];
            if (r.location==NSNotFound) continue;
            if (match || [s rangeOfString:q options:NSBackwardsSearch|NSLiteralSearch].location!=r.location) return;
            match=scope; found=r;
        }
    }
    if (match) attach(t,match,scopes[match],found);
}
- (void)locateImported:(NSMutableDictionary *)t {
    [self locateImported:t scopes:self.importScopes];
}
- (NSArray *)reviewDelta:(NSData *)data {
    if (!data.length || data.length>16*1024*1024) return nil;
    id json=[NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![json isKindOfClass:NSDictionary.class] || ![json[@"breathlessReview"] isEqual:@1] ||
        ![json[@"comments"] isKindOfClass:NSArray.class] || [json[@"comments"] count]>5000) return nil;
    NSMutableSet *seen=[NSMutableSet set]; NSMutableArray *rows=[NSMutableArray array];
    NSDictionary *scopes=self.importScopes;
    for (id input in json[@"comments"]) {
        if (!validThread(input) || [seen containsObject:input[@"id"]]) return nil;
        [seen addObject:input[@"id"]];
        NSMutableDictionary *new=reviewFields(input,nil), *old=[self commentByID:new[@"id"]];
        if (!old) {
            [self locateImported:new scopes:scopes];
            [rows addObject:@[[new[@"lost"] boolValue] ? @"New · needs reattachment" : @"New discussion",new[@"messages"][0][@"text"],new]];
            continue;
        }
        for (NSDictionary *m in new[@"messages"]) {
            BOOL duplicate=NO;
            for (NSDictionary *existing in old[@"messages"]) if (sameReply(m,existing)) { duplicate=YES; break; }
            if (!duplicate) [rows addObject:@[@"Reply",m[@"text"],old,m]];
        }
        if ([new[@"resolved"] boolValue]!=[old[@"resolved"] boolValue] ||
            (new[@"decision"] && ![new[@"decision"] isEqual:old[@"decision"]])) {
            [rows addObject:@[[new[@"resolved"] boolValue] ? @"Resolve" : @"Reopen",new[@"decision"] ?: new[@"quote"],old,
                @([new[@"resolved"] boolValue]),new[@"decision"] ?: @""]];
        }
    }
    return rows;
}
- (void)applyReviewRows:(NSArray *)rows choices:(NSIndexSet *)choices {
    if (self.locked) return;
    [choices enumerateIndexesUsingBlock:^(NSUInteger idx,BOOL *stop){
        (void)stop; if (idx>=rows.count) return;
        NSArray *row=rows[idx]; NSMutableDictionary *t=row[2];
        if (row.count==3) { if (![self commentByID:t[@"id"]]) [self.threads addObject:t]; }
        else if (![self.threads containsObject:t]) return;
        else if (row.count==4) {
            for (NSDictionary *existing in t[@"messages"]) if (sameReply(row[3],existing)) return;
            [t[@"messages"] addObject:row[3]];
        } else {
            t[@"resolved"]=row[3]; if ([row[4] length]) t[@"decision"]=row[4];
        }
    }];
    self.filterName=@"All"; [self save];
}
- (NSArray *)pdfReviewRows:(PDFDocument *)doc {
    NSMutableArray *rows=[NSMutableArray array]; NSMutableSet *seen=[NSMutableSet set];
    NSDictionary *scopes=self.importScopes;
    for (NSUInteger i=0;i<doc.pageCount;i++) {
        PDFPage *page=[doc pageAtIndex:i];
        for (PDFAnnotation *a in page.annotations) {
            if (![@[@"Highlight",@"Underline",@"StrikeOut"] containsObject:a.type]) continue;
            NSMutableArray *pieces=[NSMutableArray array];
            NSArray *points=a.quadrilateralPoints;
            for (NSUInteger n=0;n+3<points.count;n+=4) {
                NSRect r=NSZeroRect;
                for (NSUInteger k=0;k<4;k++) {
                    NSPoint p=[points[n+k] pointValue];
                    r=NSUnionRect(r,NSMakeRect(a.bounds.origin.x+p.x,a.bounds.origin.y+p.y,.01,.01));
                }
                NSString *part=clean([page selectionForRect:r].string);
                if (part.length) [pieces addObject:part];
            }
            NSString *quote=pieces.count ? [pieces componentsJoinedByString:@" "] : clean([page selectionForRect:a.bounds].string);
            if (!quote.length) continue;
            NSString *key=[NSString stringWithFormat:@"highlight-%lu-%@-%@",i,NSStringFromRect(a.bounds),a.contents ?: @""];
            if ([self commentByID:key] || [seen containsObject:key]) continue;
            [seen addObject:key];
            NSMutableDictionary *t=[@{@"id":key,@"scope":@"PDF",@"quote":quote,@"start":@0,@"length":@(quote.length),
                @"messages":[NSMutableArray arrayWithObject:message(a.contents.length ? a.contents : a.type)]} mutableCopy];
            [self locateImported:t scopes:scopes];
            [rows addObject:@[[NSString stringWithFormat:@"Page %lu · %@",i+1,[t[@"lost"] boolValue] ? @"Unlinked" : @"Matched"],quote,t]];
        }
    }
    return rows;
}
- (void)importComments:(BOOL)pdf {
    NSOpenPanel *open=NSOpenPanel.openPanel; open.allowedContentTypes=@[pdf ? UTTypePDF : UTTypeJSON];
    [open beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
        if (result!=NSModalResponseOK || self.locked) return;
        NSArray *rows=pdf ? [self pdfReviewRows:[[PDFDocument alloc] initWithURL:open.URL]] :
            [self reviewDelta:[NSData dataWithContentsOfURL:open.URL options:NSDataReadingMappedIfSafe error:nil]];
        if (!rows.count) { BLMessage(self.window,@"Review import",rows ? @"No new annotations or decisions found." : @"This file could not be read as a local review."); return; }
        BLReviewRows(self.window,@"Review import",@"Choose the changes to keep. Ambiguous matches stay unlinked.",rows,@"Import",YES,^(NSIndexSet *indexes){
            [self applyReviewRows:rows choices:indexes];
        });
    }];
}
- (void)shareReview {
    BLTextPrompt(self.window,@"Export comments",@"Reviewer initials for this copy. Includes selected quotations, comments, replies and resolution status.",@"",^(NSString *author){
        NSString *name=clean(author);
        if (name.length>8 || !name.length) { BLMessage(self.window,@"Reviewer initials",@"Use 1–8 characters."); return; }
        NSData *bytes=[self reviewData:name];
        NSMutableArray *preview=[NSMutableArray array];
        for (NSDictionary *thread in self.threads) for (NSDictionary *m in thread[@"messages"])
            [preview addObject:@[m[@"text"],thread[@"quote"] ?: @""]];
        if (!preview.count || !bytes.length) { BLMessage(self.window,@"No comments to export",@"Post a comment before creating a review file."); return; }
        BLReviewRows(self.window,@"Review export",[NSString stringWithFormat:@"All messages and quotations below will be included with the initials %@. Drafts and approval snapshots are excluded.",name],preview,@"Export all…",NO,^(NSIndexSet *selection){
        (void)selection;
        NSSavePanel *save=NSSavePanel.savePanel; save.allowedContentTypes=@[UTTypeJSON]; save.nameFieldStringValue=@"Review.json";
        [save beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
            if (answer!=NSModalResponseOK) return;
            if (self.writeReview) { self.writeReview(bytes,save.URL); return; }
            NSError *error=nil;
            if (![bytes writeToURL:save.URL options:NSDataWritingAtomic error:&error]) BLMessage(self.window,@"Review export",error.localizedDescription ?: @"Unable to write the review.");
            else BLExportReceipt(self.window,save.URL,nil);
        }];
        });
    });
}
- (void)combineDiscussion:(NSMutableDictionary *)old into:(NSMutableDictionary *)t {
    if (self.locked || old==t || ![self.threads containsObject:old] || ![self.threads containsObject:t] || old==self.draft) return;
    if (!t[@"links"]) t[@"links"]=[NSMutableArray array];
    NSMutableDictionary *link=reviewFields(old,nil); [link removeObjectForKey:@"messages"];
    link[@"original"]=old[@"original"] ?: old[@"quote"];
    [t[@"links"] addObject:link];
    if (old[@"links"]) [t[@"links"] addObjectsFromArray:old[@"links"]];
    [t[@"messages"] addObjectsFromArray:old[@"messages"]];
    for (NSMutableDictionary *item in self.threads) if ([item[@"related"] isEqual:old[@"id"]]) item[@"related"]=t[@"id"];
    [self.threads removeObjectIdenticalTo:old]; self.selected=t; [self save];
}
- (void)threadTools:(NSString *)action thread:(NSMutableDictionary *)t {
    if ([action isEqual:@"xquestion"]) { t[@"question"]=@(![t[@"question"] boolValue]); [self save]; return; }
    if ([action isEqual:@"xvisit"]) { [self openReviewMarker:t[@"related"]]; return; }
    if ([action isEqual:@"xlink"] || [action isEqual:@"xmerge"]) {
        BOOL merge=[action isEqual:@"xmerge"];
        NSMutableArray *rows=[NSMutableArray array];
        for (NSDictionary *other in self.threads) if (other!=t && other!=self.draft &&
            (!merge || (!other[@"was"] && !t[@"was"]))) [rows addObject:@[other[@"messages"][0][@"text"],other[@"quote"],other]];
        if (!rows.count) { BLMessage(self.window,@"Discussions",@"No other eligible discussion."); return; }
        BLReviewRows(self.window,merge ? @"Combine discussions" : @"Link a discussion",
            merge ? @"The selected discussion’s quotations and replies will move here." : @"Choose another discussion for context.",rows,merge ? @"Combine" : @"Link",NO,^(NSIndexSet *chosen){
            NSMutableDictionary *other=rows[chosen.firstIndex][2];
            if (merge) [self combineDiscussion:other into:t];
            else { t[@"related"]=other[@"id"]; [self save]; }
        }); return;
    }
    NSString *key=[action isEqual:@"xpass"] ? @"pass" : [action isEqual:@"xcategory"] ? @"category" : @"decision";
    BLTextPrompt(self.window,[key isEqual:@"decision"] ? @"Decline with a reason" : [key isEqual:@"pass"] ? @"Review pass" : @"Category",
        [key isEqual:@"decision"] ? @"Add a reply and resolve this discussion." : @"Use the same name to group discussions. Clear it to remove.",t[key] ?: @"",^(NSString *entry){
        NSString *value=clean(entry);
        if ([key isEqual:@"decision"]) {
            if (!value.length) return;
            t[@"resolved"]=@YES; [t[@"messages"] addObject:message([@"Declined · " stringByAppendingString:value])];
        }
        if (value.length) t[key]=value; else [t removeObjectForKey:key];
        [self save];
    });
}
