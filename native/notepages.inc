// A page reserves space only for notes which start or continue there.
// A separate layout for note text keeps its lines independent of body edits.
@interface BLNoteRun : NSObject
@property (strong) NSTextStorage *body;
@property NSRange reference,glyphs;
@property NSRect frame;
@property CGFloat offset;
@end
@implementation BLNoteRun
@end

@implementation BLWritingView (NotesNavigation)
- (void)visitNote:(NSUInteger)reference {
    if (![self.textContainer isKindOfClass:BLPageContainer.class] || reference>=self.string.length) return;
    NSString *uid=[self.textStorage attribute:@"BLNoteID" atIndex:reference effectiveRange:NULL];
    for (BLNoteRun *run in [(BLPageContainer *)self.textContainer noteRuns]) {
        if (run.reference.location>=self.string.length) continue;
        if (run.reference.location==reference || [uid isEqual:[self.textStorage attribute:@"BLNoteID" atIndex:run.reference.location effectiveRange:NULL]]) {
            NSRect target=NSOffsetRect(run.frame,self.textContainerOrigin.x,self.textContainerOrigin.y);
            [self scrollRectToVisible:NSInsetRect(target,0,-12)]; return;
        }
    }
}
@end
// Resolve each note once, before splitting a mixed-layout document. A
// reference on a portrait sheet can therefore target a later landscape sheet
// without generating a second endnote at each section boundary.
static NSArray *noteSources(NSAttributedString *text) {
    if (![text.string containsString:@"\uFFFC"]) return @[];
    NSMutableArray *notes=[NSMutableArray array];
    NSMutableSet *seen=[NSMutableSet set];
    [text enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,text.length) options:0
        usingBlock:^(NSTextAttachment *a,NSRange r,BOOL *stop){
        (void)stop;
        NSString *body=footnoteText(a);
        if (!body.length) return;
        NSString *uid=[text attribute:@"BLNoteID" atIndex:r.location effectiveRange:NULL];
        if (uid && [seen containsObject:uid]) return;
        if (uid) [seen addObject:uid];
        NSString *mode=[text attribute:@"BLNoteMode" atIndex:r.location effectiveRange:NULL] ?: @"page";
        NSUInteger number=[a.attachmentCell isKindOfClass:BLNoteCell.class] ? [(BLNoteCell *)a.attachmentCell number] : notes.count+1;
        NSString *label=[NSString stringWithFormat:@"[%lu]  %@",number,body];
        NSUInteger end=r.location;
        if ([mode isEqual:@"work"]) end=text.length-1;
        else if ([mode isEqual:@"chapter"]) {
            end=text.length-1;
            NSUInteger i=NSMaxRange([text.string paragraphRangeForRange:r]);
            while (i<text.length) {
                NSParagraphStyle *p=[text attribute:NSParagraphStyleAttributeName atIndex:i effectiveRange:NULL];
                if (p.headerLevel==1) { end=i-1; break; }
                i=NSMaxRange([text.string paragraphRangeForRange:NSMakeRange(i,0)]);
            }
        }
        [notes addObject:@[label,[NSValue valueWithRange:r],@(end)]];
    }];
    return notes;
}

@implementation BLPageContainer (NotePages)
- (NSUInteger)bodyPageForIndex:(NSUInteger)at {
    NSLayoutManager *layout=self.layoutManager;
    if (!layout.textStorage.length || !self.sheetHeight) return 0;
    NSUInteger glyph=[layout glyphIndexForCharacterAtIndex:MIN(at,layout.textStorage.length-1)];
    return (NSUInteger)floor(NSMinY([layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL])/(self.sheetHeight+pageGap));
}
- (void)paginateNotes {
    NSLayoutManager *layout=self.layoutManager;
    NSTextStorage *text=layout.textStorage;
    if (self.noteReserves.count) {
        self.noteReserves=nil; self.noteRuns=nil; self.notePages=0;
        [layout textContainerChangedGeometry:self];
    }
    if (!self.sheetHeight || self.printableHeight<64) return;
    NSArray *sources=self.notePlan ?: noteSources(text);
    NSMutableArray *notes=[NSMutableArray array];
    for (NSArray *source in sources) {
        NSString *label=source[0];
        NSTextStorage *note=[[NSTextStorage alloc] initWithString:label attributes:@{
            NSFontAttributeName:[NSFont systemFontOfSize:10], NSForegroundColorAttributeName:ink()}];
        NSLayoutManager *lines=[NSLayoutManager new];
        NSTextContainer *column=[[NSTextContainer alloc] initWithSize:NSMakeSize(self.size.width,CGFLOAT_MAX)];
        column.lineFragmentPadding=0;
        [note addLayoutManager:lines]; [lines addTextContainer:column];
        [lines ensureLayoutForTextContainer:column];
        [notes addObject:@[note,source[1],source[2]]];
    }
    if (!notes.count) return;
    [notes sortUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){return [a[2] compare:b[2]];}];
    NSMutableDictionary *reserved=[NSMutableDictionary dictionary];
    CGFloat stride=self.sheetHeight+pageGap;
    for (NSUInteger pass=0;pass<=10;pass++) {
        [layout ensureLayoutForTextContainer:self];
        NSUInteger bodyPages=MAX(1,ceil(NSMaxY([layout usedRectForTextContainer:self])/stride));
        NSMutableDictionary<NSNumber *,NSNumber *> *heights=[NSMutableDictionary dictionary];
        NSMutableArray<BLNoteRun *> *runs=[NSMutableArray array];
        NSUInteger page=0;
        for (NSArray *item in notes) {
            page=MAX(page,[self bodyPageForIndex:[item[2] unsignedIntegerValue]]);
            NSTextStorage *body=item[0];
            NSLayoutManager *lines=body.layoutManagers.firstObject;
            NSUInteger pos=0;
            while (pos<lines.numberOfGlyphs) {
                CGFloat used=heights[@(page)].doubleValue ?: 12;
                CGFloat maxHeight=floor(self.printableHeight*(page<bodyPages ? .42 : .92));
                NSUInteger start=pos;
                CGFloat first=NSMinY([lines lineFragmentRectForGlyphAtIndex:pos effectiveRange:NULL]),h=0;
                while (pos<lines.numberOfGlyphs) {
                    NSRange line;
                    NSRect rect=[lines lineFragmentRectForGlyphAtIndex:pos effectiveRange:&line];
                    if (NSMaxY(rect)-first+used>maxHeight && (h>0 || used>12)) break;
                    if (!line.length || NSMaxRange(line)<=pos) return;
                    h=NSMaxY(rect)-first;
                    pos=NSMaxRange(line);
                }
                if (pos>start) {
                    BLNoteRun *run=[BLNoteRun new];
                    run.body=body; run.reference=[item[1] rangeValue]; run.offset=first;
                    run.glyphs=NSMakeRange(start,pos-start);
                    run.frame=NSMakeRect(0,page*stride+used,self.size.width,h);
                    [runs addObject:run];
                    heights[@(page)]=@(ceil(used+h)+3);
                }
                if (pos<lines.numberOfGlyphs) page++;
            }
        }
        BOOL changed=NO;
        for (NSNumber *i in heights) if ([reserved[i] doubleValue]<heights[i].doubleValue) {
            reserved[i]=heights[i]; changed=YES;
        }
        if (changed && pass<10) {
            // Reservations grow monotonically to avoid cycling when a note
            // pushes its own reference onto the following sheet.
            if (pass==9) for (NSUInteger i=0;i<2*bodyPages+2;i++)
                reserved[@(i)]=@(MAX([reserved[@(i)] doubleValue],ceil(.42*self.printableHeight)+3));
            self.noteReserves=reserved.copy;
            [layout textContainerChangedGeometry:self];
            continue;
        }
        for (BLNoteRun *run in runs) {
            NSUInteger index=(NSUInteger)floor(NSMinY(run.frame)/stride);
            run.frame=NSOffsetRect(run.frame,0,self.printableHeight-heights[@(index)].doubleValue);
        }
        self.noteRuns=runs; self.notePages=page+1;
        break;
    }
}
- (void)drawNotes:(NSRect)dirty origin:(NSPoint)origin {
    NSInteger last=-1;
    for (BLNoteRun *run in self.noteRuns) {
        NSRect box=NSOffsetRect(run.frame,origin.x,origin.y);
        if (!NSIntersectsRect(NSInsetRect(box,0,-10),dirty)) continue;
        NSInteger page=floor(NSMinY(run.frame)/(self.sheetHeight+pageGap));
        if (page!=last) {
            [muted() setFill]; NSRectFill(NSMakeRect(box.origin.x,box.origin.y-6,MIN(88,box.size.width*.32),.5));
            last=page;
        }
        [run.body.layoutManagers.firstObject drawGlyphsForGlyphRange:run.glyphs atPoint:NSMakePoint(box.origin.x,box.origin.y-run.offset)];
    }
}
- (NSRange)noteAtPoint:(NSPoint)point {
    for (BLNoteRun *run in self.noteRuns) if (NSPointInRect(point,run.frame)) return run.reference;
    return NSMakeRange(NSNotFound,0);
}
@end
