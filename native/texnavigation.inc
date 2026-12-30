// Keep the map tied to the PDF that produced it. A requested forward jump
// may wait for a newer build, but a stale callback can never move either pane.
// A SyncTeX box often contains a complete line. Disambiguate repeated
// words only when both lines agree on their number and order.
static NSRange pairedWord(NSString *source,NSRange line,NSRange clicked,NSString *target,NSRange region) {
    NSRange none=NSMakeRange(NSNotFound,0);
    if (!clicked.length || clicked.location==NSNotFound || NSMaxRange(clicked)>source.length ||
        NSMaxRange(line)>source.length || NSMaxRange(region)>target.length || clicked.length>256) return none;
    NSString *word=[source substringWithRange:clicked];
    NSCharacterSet *letters=NSCharacterSet.alphanumericCharacterSet;
    NSArray *(^matches)(NSString *,NSRange)=^NSArray *(NSString *s,NSRange r){
        NSMutableArray *hits=[NSMutableArray array];
        while (r.length) {
            NSRange found=[s rangeOfString:word options:NSCaseInsensitiveSearch range:r];
            if (found.location==NSNotFound || !found.length) break;
            NSUInteger next=NSMaxRange(found);
            BOOL left=found.location && [letters characterIsMember:[s characterAtIndex:found.location-1]] && [letters characterIsMember:[word characterAtIndex:0]];
            BOOL right=next<s.length && [letters characterIsMember:[s characterAtIndex:next]] && [letters characterIsMember:[word characterAtIndex:word.length-1]];
            if (!left && !right) [hits addObject:[NSValue valueWithRange:found]];
            r=NSMakeRange(next,NSMaxRange(r)-next);
        }
        return hits;
    };
    NSArray *to=matches(target,region);
    if (to.count==1) return [to.firstObject rangeValue];
    if (!to.count) return none;
    NSArray *from=matches(source,line);
    NSUInteger index=[from indexOfObject:[NSValue valueWithRange:clicked]];
    return from.count==to.count && index<to.count ? [to[index] rangeValue] : none;
}
- (void)syncCursor:(id)sender {
    (void)sender;
    [self syncSource:self.source.selectedRange];
}
- (void)syncSource:(NSRange)r {
    if (!self.discussionPath || NSMaxRange(r)>self.source.string.length) return;
    NSUInteger serial=++self.syncSerial, revision=self.revision;
    self.waitingJump=nil;
    if (self.renderedRevision!=self.revision || !self.pdf.document || self.partialOutput) {
        if (self.readOnly || self.brokenProject) return;
        self.waitingJump=@{@"file":self.active,@"range":[NSValue valueWithRange:r],@"revision":@(self.revision)};
        if (!self.busy) [self compile:nil];
        return;
    }
    if (!self.map) { self.status.stringValue=@"No SyncTeX data for this PDF"; return; }
    NSString *path=self.active,*text=self.source.string.copy;
    NSRange line=[text lineRangeForRange:NSMakeRange(r.location,0)];
    NSUInteger number=lineNumber(text,r.location);
    NSString *word=[text substringWithRange:r];
    BLTeXMap *map=self.map;
    __weak BLTeXEditor *weak=self;
    [map locateFile:path line:number column:1+r.location-line.location completion:^(NSArray *results) {
        BLTeXEditor *e=weak;
        if (e.map!=map || e.syncSerial!=serial || e.revision!=revision || ![e.active isEqual:path]) return;
        PDFPage *best=nil;
        PDFSelection *match=nil;
        NSRect destination=NSZeroRect;
        for (NSDictionary *hit in results) {
            NSUInteger index=[hit[@"page"] unsignedIntegerValue]-1;
            if (index>=e.pdf.document.pageCount) continue;
            PDFPage *page=[e.pdf.document pageAtIndex:index];
            NSRect bounds=[page boundsForBox:kPDFDisplayBoxMediaBox], box=[hit[@"rect"] rectValue];
            box=NSMakeRect(NSMinX(bounds)+box.origin.x,NSMaxY(bounds)-NSMaxY(box),box.size.width,box.size.height);
            box=NSIntersectionRect(bounds,NSInsetRect(box,-2,-2));
            if (NSIsEmptyRect(box)) continue;
            if (!best) { best=page; destination=box; }
            if (!word.length || word.length>256) break;
            // Restrict text refinement to SyncTeX's own boxes. Never search
            // unrelated pages for a repeated word.
            PDFSelection *row=[page selectionForRect:box];
            if (![row.string localizedCaseInsensitiveContainsString:word]) continue;
            for (NSUInteger i=0;i<[row numberOfTextRangesOnPage:page];i++) {
                NSRange region=[row rangeAtIndex:i onPage:page];
                NSString *body=page.string;
                if (region.location==NSNotFound || NSMaxRange(region)>body.length) continue;
                NSRange found=pairedWord(text,line,r,body,region);
                if (found.location==NSNotFound) continue;
                match=[page selectionForRange:found];
                best=page; destination=[match boundsForPage:page]; break;
            }
            if (match) break;
        }
        if (!best) { e.status.stringValue=@"No typeset location on this line"; return; }
        BOOL keep=e.window.firstResponder==e.source;
        [e showPDF];
        if (keep && !e.sourceScroll.hidden) [e.window makeFirstResponder:e.source];
        [e.pdf goToRect:NSIntersectionRect(NSInsetRect(destination,-12,-32),[best boundsForBox:kPDFDisplayBoxMediaBox]) onPage:best];
        [e.pdf setCurrentSelection:match ?: [best selectionForRect:destination] animate:BLMotionEnabled()];
        e.status.stringValue=[NSString stringWithFormat:@"%@  ·  Line %lu",path.lastPathComponent,number];
        [e pageChanged:nil];
    }];
}
- (void)syncPoint:(NSPoint)point inPDF:(PDFView *)view {
    PDFPage *page=[view pageForPoint:point nearest:NO];
    if (!page || !self.map || view.document!=self.pdf.document) return;
    NSPoint local=[view convertPoint:point toPage:page];
    NSRect media=[page boundsForBox:kPDFDisplayBoxMediaBox];
    NSUInteger pageNumber=[view.document indexForPage:page]+1;
    NSPoint query=NSMakePoint(local.x-NSMinX(media),NSMaxY(media)-local.y);
    self.waitingJump=nil;
    PDFSelection *token=[page selectionForWordAtPoint:local], *row=[page selectionForLineAtPoint:local];
    NSRange clicked=[token numberOfTextRangesOnPage:page] ? [token rangeAtIndex:0 onPage:page] : NSMakeRange(NSNotFound,0);
    NSRange lineRange=[row numberOfTextRangesOnPage:page] ? [row rangeAtIndex:0 onPage:page] : clicked;
    NSString *word=token.string;
    NSUInteger serial=++self.syncSerial, revision=self.revision;
    BLTeXMap *map=self.map;
    __weak BLTeXEditor *weak=self;
    [map locatePage:pageNumber point:query completion:^(NSString *file,NSUInteger line,NSInteger column){
        BLTeXEditor *e=weak;
        if (map!=e.map || serial!=e.syncSerial || revision!=e.revision) return;
        if (!file.length || !e.files[file] || !isSource(file) || !line) {
            e.status.stringValue=@"No matching project source here"; return;
        }
        // A PDF can remain visible while the next build is in flight. When
        // text shifted, follow the matching line only if it is unambiguous.
        if (![e.mappedInputs[file] isEqual:e.files[file]]) {
            NSString *old=decodeText(e.mappedInputs[file]), *now=decodeText(e.files[file]);
            NSUInteger offset=0;
            for (NSUInteger n=1;n<line && offset<old.length;n++) offset=NSMaxRange([old lineRangeForRange:NSMakeRange(offset,0)]);
            if (!old.length || !now.length || offset>=old.length) { e.status.stringValue=@"Recompile to locate this passage"; return; }
            NSString *passage=[old substringWithRange:[old lineRangeForRange:NSMakeRange(offset,0)]];
            NSRange found=[now rangeOfString:passage options:NSLiteralSearch];
            if (found.location==NSNotFound || [now rangeOfString:passage options:NSLiteralSearch|NSBackwardsSearch].location!=found.location) {
                e.status.stringValue=@"This passage changed. Recompile to update locations."; return;
            }
            line=lineNumber(now,found.location);
        }
        if ([file isEqual:e.active]) { [e rememberLocation:e.back]; [e.forward removeAllObjects]; }
        [e openPath:file]; [e expandEverything]; [e focusSource];
        NSString *text=e.source.string;
        NSUInteger start=0;
        for (NSUInteger n=1;n<line && start<text.length;n++) start=NSMaxRange([text lineRangeForRange:NSMakeRange(start,0)]);
        if (start>=text.length) return;
        NSRange selection=[text lineRangeForRange:NSMakeRange(start,0)];
        if (word.length) {
            NSRange exact=pairedWord(page.string,lineRange,clicked,text,selection);
            if (exact.location!=NSNotFound) selection=exact;
            else if (column>0 && (NSUInteger)column<=selection.length) selection=NSMakeRange(start+column-1,1);
        }
        e.source.selectedRange=selection;
        [e.source scrollRangeToVisible:selection];
        if (BLMotionEnabled()) [e.source showFindIndicatorForRange:selection];
        e.status.stringValue=[NSString stringWithFormat:@"%@  ·  Line %lu",file.lastPathComponent,line];
        if (view!=e.pdf) [e.window makeKeyAndOrderFront:nil];
    }];
}
- (void)finishPendingJump:(BOOL)success {
    NSDictionary *pending=self.waitingJump;
    if (!pending) return;
    self.waitingJump=nil;
    if ([pending[@"revision"] unsignedIntegerValue]!=self.revision || ![pending[@"file"] isEqual:self.active]) return;
    if ((self.renderedRevision!=self.revision || self.partialOutput) && success) {
        self.waitingJump=pending;
        [self compile:nil];
    } else if (success) [self syncSource:[pending[@"range"] rangeValue]];
}
