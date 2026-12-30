// The note and its reference are one RTFD attachment. Drag, cut, paste,
// undo and reordering move them together without detached range bookkeeping.
@interface BLNoteCell : NSTextAttachmentCell
@property NSUInteger number;
@end
@implementation BLNoteCell
- (NSSize)cellSize {
    return NSMakeSize(ceil([@(self.number).stringValue sizeWithAttributes:@{NSFontAttributeName:self.font}].width)+3,11);
}
- (NSRect)cellFrameForTextContainer:(NSTextContainer *)container proposedLineFragment:(NSRect)line
                     glyphPosition:(NSPoint)pos characterIndex:(NSUInteger)index {
    (void)container; (void)line; (void)pos; (void)index;
    return NSMakeRect(0,2,self.cellSize.width,self.cellSize.height);
}
- (void)drawWithFrame:(NSRect)frame inView:(NSView *)view {
    (void)view;
    [@(self.number).stringValue drawInRect:frame withAttributes:@{NSFontAttributeName:self.font,NSForegroundColorAttributeName:BLAccent()}];
}
@end

static BOOL isFootnoteAttachment(NSTextAttachment *attachment) {
    NSFileWrapper *file=attachment.fileWrapper;
    return file.isRegularFile && [file.preferredFilename.pathExtension isEqual:@"blnote"];
}
static void prepareFootnote(NSTextAttachment *attachment,NSUInteger number) {
    BLNoteCell *cell=[[BLNoteCell alloc] initTextCell:@""];
    cell.number=number; cell.font=[NSFont systemFontOfSize:9];
    attachment.attachmentCell=cell;
}
static NSString *footnoteText(NSTextAttachment *attachment) {
    if (!isFootnoteAttachment(attachment)) return nil;
    return [[NSString alloc] initWithData:attachment.fileWrapper.regularFileContents encoding:NSUTF8StringEncoding];
}
@interface BLWritingView (NoteEditing)
- (BOOL)replaceRange:(NSRange)range with:(NSAttributedString *)replacement name:(NSString *)name;
- (void)transformRange:(NSRange)range name:(NSString *)name transform:(void (^)(NSMutableDictionary *attrs))change;
@end
@implementation BLWritingView (Footnotes)
- (NSArray<NSDictionary *> *)linkedFootnotes {
    NSMutableArray *items=[NSMutableArray array];
    [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,self.string.length) options:0
        usingBlock:^(NSTextAttachment *a,NSRange r,BOOL *stop){
        (void)stop;
        NSString *note=footnoteText(a);
        if (note.length) {
            NSString *uid=[self.textStorage attribute:@"BLNoteID" atIndex:r.location effectiveRange:NULL] ?:
                [NSString stringWithFormat:@"legacy-%lu",r.location];
            NSString *mode=[self.textStorage attribute:@"BLNoteMode" atIndex:r.location effectiveRange:NULL] ?: @"page";
            [items addObject:@{@"text":note,@"range":[NSValue valueWithRange:r],@"id":uid,@"mode":mode}];
        }
    }];
    return items;
}
- (void)refreshFootnoteNumbers {
    if (![self.string containsString:@"\uFFFC"]) return;
    NSMutableDictionary *numbers=[NSMutableDictionary dictionary];
    [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,self.string.length) options:0
        usingBlock:^(NSTextAttachment *a,NSRange r,BOOL *stop) {
        (void)stop;
        if (!isFootnoteAttachment(a)) return;
        NSString *uid=[self.textStorage attribute:@"BLNoteID" atIndex:r.location effectiveRange:NULL] ?:
            [NSString stringWithFormat:@"legacy-%lu",r.location];
        if (!numbers[uid]) numbers[uid]=@(numbers.count+1);
        NSUInteger number=[numbers[uid] unsignedIntegerValue];
        BLNoteCell *cell=(BLNoteCell *)a.attachmentCell;
        if ([cell isKindOfClass:BLNoteCell.class] && cell.number==number) return;
        prepareFootnote(a,number);
        [self.layoutManager invalidateLayoutForCharacterRange:r actualCharacterRange:NULL];
        [self.layoutManager invalidateDisplayForCharacterRange:r];
    }];
}
- (BOOL)putFootnote:(NSString *)note range:(NSRange)range {
    if (self.pageElementEditor || !self.supportsPageElements || !self.editable ||
        range.location>self.string.length || range.length>self.string.length-range.location) return NO;
    BOOL edit=range.length==1 && isFootnoteAttachment([self.textStorage attribute:NSAttachmentAttributeName atIndex:range.location effectiveRange:NULL]);
    if (!note.length) return edit && [self replaceRange:range with:[NSAttributedString new] name:@"Remove Footnote"];
    NSDictionary *current=edit ? [self.textStorage attributesAtIndex:range.location effectiveRange:NULL] : @{};
    NSString *uid=current[@"BLNoteID"] ?: NSUUID.UUID.UUIDString;
    NSString *mode=current[@"BLNoteMode"] ?: @"page";
    NSArray *members=edit && current[@"BLNoteID"] ? self.linkedFootnotes : @[];
    NSMutableArray *ranges=[NSMutableArray array];
    for (NSDictionary *member in members) if ([member[@"id"] isEqual:uid]) [ranges addObject:member[@"range"]];
    if (!ranges.count) [ranges addObject:[NSValue valueWithRange:edit ? range : NSMakeRange(NSMaxRange(range),0)]];
    NSDictionary *before=self.typingAttributes;
    [self.undoManager beginUndoGrouping];
    BOOL ok=YES;
    for (NSValue *v in ranges.reverseObjectEnumerator) {
        NSRange target=v.rangeValue;
        NSDictionary *attrs=target.length ? [self.textStorage attributesAtIndex:target.location effectiveRange:NULL] : before;
        NSAttributedString *marker=[self noteMarker:note identity:uid mode:mode attrs:attrs];
        if (![self replaceRange:target with:marker name:edit ? @"Edit Footnote" : @"Add Footnote"]) { ok=NO; break; }
    }
    [self.undoManager endUndoGrouping];
    self.selectedRange=NSMakeRange(MIN(self.string.length,NSMaxRange(range)+!edit),0);
    NSMutableDictionary *typing=before.mutableCopy;
    [typing removeObjectsForKeys:@[NSAttachmentAttributeName,NSLinkAttributeName,@"BLNoteID",@"BLNoteMode"]];
    self.typingAttributes=typing;
    return ok;
}
- (NSAttributedString *)noteMarker:(NSString *)note identity:(NSString *)uid mode:(NSString *)mode attrs:(NSDictionary *)attrs {
    NSFileWrapper *file=[[NSFileWrapper alloc] initRegularFileWithContents:[note dataUsingEncoding:NSUTF8StringEncoding]];
    file.preferredFilename=[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"blnote"];
    NSTextAttachment *marker=[[NSTextAttachment alloc] initWithFileWrapper:file];
    prepareFootnote(marker,1);
    NSMutableDictionary *typing=attrs.mutableCopy;
    [typing removeObjectsForKeys:@[NSAttachmentAttributeName,NSLinkAttributeName,NSBaselineOffsetAttributeName]];
    typing[@"BLNoteID"]=uid; typing[@"BLNoteMode"]=mode;
    NSMutableAttributedString *reference=[[NSAttributedString attributedStringWithAttachment:marker] mutableCopy];
    [reference addAttributes:typing range:NSMakeRange(0,1)];
    return reference;
}
- (BOOL)updateNote:(NSDictionary *)item mode:(NSString *)mode repeatAt:(NSUInteger)location {
    if (!self.editable || self.pageElementEditor || !item) return NO;
    NSArray *all=self.linkedFootnotes;
    if (![all containsObject:item] || (location!=NSNotFound && location>self.string.length)) return NO;
    NSString *original=item[@"id"];
    NSString *uid=[original hasPrefix:@"legacy-"] ? NSUUID.UUID.UUIDString : original;
    [self.undoManager beginUndoGrouping];
    BOOL ok=YES;
    for (NSDictionary *other in all) {
        if (![other[@"id"] isEqual:original]) continue;
        NSRange r=[other[@"range"] rangeValue];
        if (![original isEqual:uid] || ![other[@"mode"] isEqual:mode])
            [self transformRange:r name:@"Note Placement" transform:^(NSMutableDictionary *attrs) {
                attrs[@"BLNoteID"]=uid; attrs[@"BLNoteMode"]=mode;
            }];
    }
    if (location!=NSNotFound) {
        NSAttributedString *marker=[self noteMarker:item[@"text"] identity:uid mode:mode attrs:self.typingAttributes];
        ok=[self replaceRange:NSMakeRange(location,0) with:marker name:@"Repeat Note Reference"];
    }
    [self.undoManager endUndoGrouping];
    return ok;
}
- (void)noteCommand:(NSMenuItem *)sender {
    NSString *key=sender.identifier;
    NSRange selection=self.selectedRange;
    if ([key isEqual:@"new"]) {
        BLTextPromptWithAction(self.window,@"New endnote",@"Group at the end of the work. You can change placement later.",@"",@"Insert",^(NSString *text) {
            if (text.length) {
                NSAttributedString *marker=[self noteMarker:text identity:NSUUID.UUID.UUIDString mode:@"work" attrs:self.typingAttributes];
                [self replaceRange:NSMakeRange(NSMaxRange(selection),0) with:marker name:@"Insert Endnote"];
            }
        });
        return;
    }
    NSArray *notes=self.linkedFootnotes;
    NSMutableArray *choices=[NSMutableArray array];
    for (NSDictionary *note in notes) {
        NSRange r=[note[@"range"] rangeValue];
        if (![key isEqual:@"repeat"] && (NSIntersectionRange(r,selection).length || (!selection.length && r.location==selection.location))) {
            if ([key isEqual:@"locate"]) [self visitNote:r.location];
            else [self updateNote:note mode:key repeatAt:NSNotFound];
            return;
        }
        [choices addObject:@[note[@"text"],[NSString stringWithFormat:@"Reference at character %lu · %@",r.location+1,note[@"mode"]]]];
    }
    BLReviewRows(self.window,sender.title,@"Choose a note. Linked references share one number and placement.",choices,
                 [key isEqual:@"repeat"] ? @"Insert" : [key isEqual:@"locate"] ? @"Show" : @"Apply",NO,^(NSIndexSet *picked){
        if (picked.firstIndex>=notes.count) return;
        NSDictionary *n=notes[picked.firstIndex];
        if ([key isEqual:@"locate"]) [self visitNote:[n[@"range"] rangeValue].location];
        else if ([key isEqual:@"repeat"]) [self updateNote:n mode:n[@"mode"] repeatAt:NSMaxRange(selection)];
        else [self updateNote:n mode:key repeatAt:NSNotFound];
    });
}
- (NSMenu *)noteActions {
    NSMenu *m=[NSMenu new]; m.autoenablesItems=NO;
    BOOL existing=self.linkedFootnotes.count>0;
    for (NSArray *action in @[@[@"Insert Endnote…",@"new"],@[@"Repeat Reference…",@"repeat"],@[@"Show Note on Page",@"locate"],
                             @[@"Place at Page Bottom",@"page"],@[@"Place at End of Chapter",@"chapter"],@[@"Place at End of Work",@"work"]]) {
        NSMenuItem *row=[m addItemWithTitle:action[0] action:@selector(noteCommand:) keyEquivalent:@""];
        row.target=self; row.identifier=action[1];
        row.enabled=([row.identifier isEqual:@"new"] || existing) && !self.pageElementEditor &&
            ([row.identifier isEqual:@"locate"] ? self.paperSize.width>0 : self.editable);
    }
    return m;
}
- (void)insertFootnote:(id)sender {
    (void)sender;
    NSRange r=self.selectedRange;
    NSString *current=r.length==1 && r.location<self.string.length ?
        footnoteText([self.textStorage attribute:NSAttachmentAttributeName atIndex:r.location effectiveRange:NULL]) : nil;
    if (!self.editable) { if (current) BLMessage(self.window,@"Footnote",current); return; }
    BLTextPromptWithAction(self.window,current ? @"Edit footnote" : @"Insert footnote",
        current ? @"Clear the text to remove this footnote." : @"The note follows its reference to the bottom of the page.",
        current ?: @"",current ? @"Save" : @"Insert",^(NSString *value){
        [self putFootnote:[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] range:r];
    });
}
- (void)showFootnotes:(id)sender {
    (void)sender;
    NSArray *notes=self.linkedFootnotes;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *item in notes) [rows addObject:@[[NSString stringWithFormat:@"Footnote %lu",rows.count+1],item[@"text"]]];
    BLReviewRows(self.window,@"Footnotes",@"Choose a note to find its reference. Click the number in your document to edit it.",rows,@"Locate",NO,^(NSIndexSet *indexes) {
        if (indexes.firstIndex>=notes.count) return;
        NSRange r=[notes[indexes.firstIndex][@"range"] rangeValue];
        if (NSMaxRange(r)>self.string.length) return;
        [self.window makeFirstResponder:self]; self.selectedRange=r; [self scrollRangeToVisible:r]; [self showFindIndicatorForRange:r];
    });
}
- (NSAttributedString *)flowingNotesForText:(NSAttributedString *)text {
    NSArray *items=self.linkedFootnotes;
    if (!items.count || text.length!=self.string.length) return text;
    NSMutableAttributedString *output=text.mutableCopy;
    NSMutableDictionary *numbers=[NSMutableDictionary dictionary];
    NSMutableArray *unique=[NSMutableArray array];
    for (NSDictionary *note in items) if (!numbers[note[@"id"]]) {
        numbers[note[@"id"]]=@(numbers.count+1); [unique addObject:note];
    }
    for (NSUInteger i=items.count;i>0;i--) {
        NSRange r=[items[i-1][@"range"] rangeValue];
        NSMutableDictionary *style=[[text attributesAtIndex:r.location effectiveRange:NULL] mutableCopy];
        [style removeObjectsForKeys:@[NSAttachmentAttributeName,NSLinkAttributeName]];
        style[NSFontAttributeName]=[NSFont systemFontOfSize:9]; style[NSBaselineOffsetAttributeName]=@3;
        [output replaceCharactersInRange:r withAttributedString:[[NSAttributedString alloc] initWithString:
            [NSString stringWithFormat:@"[%@]",numbers[items[i-1][@"id"]]] attributes:style]];
    }
    [output appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n\nNotes\n"
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12]}]];
    NSUInteger index=0;
    for (NSDictionary *item in unique) {
        NSString *body=[NSString stringWithFormat:@"[%lu]  %@\n",++index,item[@"text"]];
        [output appendAttributedString:[[NSAttributedString alloc] initWithString:body attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:10]}]];
    }
    return output;
}
@end
