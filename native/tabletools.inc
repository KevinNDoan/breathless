// Cell text includes a terminal paragraph separator. Preserve internal line
// breaks and quote delimiters so that conversion is reversible.
static NSString *tableField(NSAttributedString *cell) {
    NSString *s = cell.string;
    return [s hasSuffix:@"\n"] ? [s substringToIndex:s.length-1] : s;
}
static NSString *tableLine(NSArray *row, NSString *separator) {
    NSMutableArray *fields = [NSMutableArray array];
    for (NSAttributedString *cell in row) {
        NSString *text = tableField(cell);
        if ([text containsString:separator] || [text containsString:@"\n"] || [text containsString:@"\""])
            text = [NSString stringWithFormat:@"\"%@\"",[text stringByReplacingOccurrencesOfString:@"\"" withString:@"\"\""]];
        [fields addObject:text];
    }
    return [fields componentsJoinedByString:separator];
}
static NSArray *parseDelimitedText(NSString *input,unichar delimiter,NSInteger maxRows) {
    NSString *s = [[input stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"]
                         stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
    if (!s.length || s.length > 2000000) return nil;
    NSMutableArray *rows=[NSMutableArray array], *line=[NSMutableArray array];
    NSMutableString *field=[NSMutableString string];
    BOOL quoted=NO, closed=NO;
    for (NSUInteger i=0;i<=s.length;i++) {
        unichar c=i<s.length ? [s characterAtIndex:i] : '\n';
        if (quoted) {
            if (c!='"') [field appendFormat:@"%C",c];
            else if (i+1<s.length && [s characterAtIndex:i+1]=='"') { [field appendString:@"\""]; i++; }
            else { quoted=NO; closed=YES; }
        } else if (c=='\n' || c==delimiter) {
            if (i==s.length && !line.count && !field.length && !closed) break;
            [line addObject:field];
            if (line.count>20) return nil;
            field=[NSMutableString string]; closed=NO;
            if (c=='\n') {
                [rows addObject:line];
                if (rows.count>(NSUInteger)maxRows) return nil;
                line=[NSMutableArray array];
            }
        } else if (closed) return nil;
        else if (c=='"' && !field.length) quoted=YES;
        else [field appendFormat:@"%C",c];
    }
    return quoted ? nil : rows;
}

static NSArray *parseTableText(NSString *input) { return parseDelimitedText(input,'\t',100); }

- (NSData *)accessibleTable:(NSArray *)rows {
    NSMutableString *html=[NSMutableString stringWithString:@"<!doctype html><html lang=\"en\"><meta charset=\"utf-8\"><title>Table</title><style>table{border-collapse:collapse}td,th{padding:.45em;border:1px solid #8896a2;white-space:pre-wrap}th{font-weight:400;background:#edf3fb}</style><table>"];
    BOOL head=NO,body=NO;
    for (NSArray *row in rows) {
        BOOL header=[[row.firstObject attribute:@"BLTableHeader" atIndex:0 effectiveRange:NULL] boolValue];
        if (header!=head) { [html appendString:header ? @"<thead>" : @"</thead><tbody>"]; head=header; body=!head; }
        if (!head && !body) { [html appendString:@"<tbody>"]; body=YES; }
        [html appendString:@"<tr>"];
        for (NSAttributedString *part in row) {
            NSString *text=[[[tableField(part) stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"]
                stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"] stringByReplacingOccurrencesOfString:@">" withString:@"&gt;"];
            NSParagraphStyle *style=[part attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
            NSTextTableBlock *block=(id)style.textBlocks.lastObject;
            NSString *tag=header ? @"th" : @"td";
            [html appendFormat:@"<%@",tag];
            if (header) [html appendString:block.columnSpan>1 ? @" scope=\"colgroup\"" : @" scope=\"col\""];
            if (block.columnSpan>1) [html appendFormat:@" colspan=\"%ld\"",block.columnSpan];
            if (block.rowSpan>1) [html appendFormat:@" rowspan=\"%ld\"",block.rowSpan];
            [html appendFormat:@">%@</%@>",text,tag];
        }
        [html appendString:@"</tr>"];
    }
    [html appendString:head ? @"</thead></table></html>" : @"</tbody></table></html>"];
    return [html dataUsingEncoding:NSUTF8StringEncoding];
}

- (void)markTableRows:(NSString *)key range:(NSRange)range {
    BOOL header=![key isEqual:@"keepRow"];
    NSString *attr=header ? @"BLTableHeader" : @"BLKeepRow";
    NSRange selection=self.editor.selectedRange;
    NSUInteger end=selection.location+MAX(selection.length,1)-1;
    if ([key isEqual:@"header"]) end=range.location;
    NSRange unit=[self.editor rowGroupAt:MIN(end,NSMaxRange(range)-1)];
    if (!unit.length) { NSBeep(); return; }
    NSRange selected=header ? NSMakeRange(range.location,NSMaxRange(unit)-range.location) :
        NSUnionRange([self.editor rowGroupAt:selection.location],unit);
    NSRange old;
    BOOL marked=[self.editor.textStorage attribute:attr atIndex:selected.location longestEffectiveRange:&old inRange:range]!=nil;
    BOOL remove=marked && (header ? NSEqualRanges(old,selected) : NSMaxRange(old)>=NSMaxRange(selected));
    if (!remove && self.editor.paperSize.height) {
        NSEdgeInsets m=self.editor.paperMargins;
        CGFloat available=self.editor.paperSize.height-m.top-m.bottom;
        CGFloat required=0;
        for (NSUInteger i=selected.location;i<NSMaxRange(selected);) {
            NSRange group=[self.editor rowGroupAt:i];
            if (!group.length || group.location!=i) return;
            CGFloat height=[self.editor unbrokenTableHeight:group];
            required=header ? required+height : MAX(required,height);
            i=NSMaxRange(group);
        }
        if (required+8>available*(header ? .5 : 1.0)) {
            BLMessage(self.window,header ? @"Header too tall" : @"Row exceeds one page",
                header ? @"A repeating header must fit in half the printable area." : @"Shorten this row or increase the page size before keeping its cells together.");
            return;
        }
    }
    [self.editor.undoManager beginUndoGrouping];
    if (header && marked && !NSEqualRanges(old,selected))
        [self.editor transformRange:old name:@"Clear Previous Header" transform:^(NSMutableDictionary *a) { [a removeObjectForKey:attr]; }];
    [self.editor transformRange:selected name:header ? @"Repeat Header Rows" : @"Keep Row Together" transform:^(NSMutableDictionary *attrs){
        attrs[attr]=remove ? nil : @"yes";
    }];
    [self.editor.undoManager endUndoGrouping];
    [self.editor.layoutManager invalidateLayoutForCharacterRange:range actualCharacterRange:NULL];
    [self.editor fitDocumentToSize:self.editor.visibleRect.size];
    self.editor.needsDisplay=YES;
}

- (void)addGridCommands:(NSMenu *)menu {
    [menu addItem:NSMenuItem.separatorItem];
    for (NSArray *group in @[
        @[@"Sort by This Column",@[@"Text · A to Z",@"sortText"],@[@"Text · Z to A",@"sortTextReverse"],
          @[@"Number · Low to High",@"sortNumber"],@[@"Number · High to Low",@"sortNumberReverse"],
          @[@"Date · Earliest First",@"sortDate"],@[@"Date · Latest First",@"sortDateReverse"]],
        @[@"Column Width",@[@"AutoFit to Contents",@"measure"],@[@"Fit to Page",@"fit"],@[@"Distribute Evenly",@"equal"],@[@"Set Width…",@"width"]],
        @[@"Table Style",@[@"Slate",@"slate"],@[@"Sage",@"sage"],@[@"Sand",@"sand"],@[@"Plain",@"plain"],
          @[@"Stripe Alternate Rows",@"stripe"],@[@"Emphasize First Column",@"first"],@[@"Highlight Totals Row",@"totals"]],
        @[@"Move Row",@[@"Up",@"rowBack"],@[@"Down",@"rowForward"]],
        @[@"Convert to Text",@[@"Tabs…",@"tabs"],@[@"Commas…",@"comma"],@[@"Custom Separator…",@"custom"]]
    ]) {
        NSMenu *sub = [[NSMenu alloc] initWithTitle:group.firstObject];
        [menu addItemWithTitle:sub.title action:nil keyEquivalent:@""].submenu=sub;
        for (NSUInteger i=1;i<group.count;i++) {
            NSMenuItem *item=[sub addItemWithTitle:group[i][0] action:@selector(gridCommand:) keyEquivalent:@""];
            item.target=self;
            item.identifier=group[i][1];
        }
    }
    NSRange table=[self.editor.textStorage rangeOfTextTable:self.tableCell.table atIndex:self.editor.selectedRange.location];
    BOOL pinned=table.location<self.editor.string.length && [self.editor.textStorage attribute:@"BLTableHeader" atIndex:table.location effectiveRange:NULL];
    for (NSArray *pair in @[@[@"Repeat First Row on Each Page",@"header"],@[@"Repeat Rows Through Selection",@"headers"],@[@"Keep Row Together",@"keepRow"],@[@"Export Accessible HTML Table…",@"exportTable"]]) {
        NSMenuItem *item=[menu addItemWithTitle:pair[0] action:@selector(gridCommand:) keyEquivalent:@""];
        item.target=self; item.identifier=pair[1];
        item.state=[pair[1] isEqual:@"header"] ? pinned : [pair[1] isEqual:@"keepRow"] && self.editor.currentAttributes[@"BLKeepRow"]!=nil;
    }
    BOOL merged=self.tableCell.columnSpan>1 || self.tableCell.rowSpan>1;
    NSMenuItem *merge=[menu addItemWithTitle:merged ? @"Split Cell" : @"Merge Selected Cells" action:@selector(mergeTableCells:) keyEquivalent:@""];
    merge.target=self;
    merge.enabled=merged || self.editor.selectedRange.length>0;
}
- (void)gridCommand:(NSMenuItem *)sender {
    NSString *key=sender.identifier;
    if ([key isEqual:@"width"]) {
        BLTextPromptWithAction(self.window,@"Column width",@"Enter this column’s share of the table width as a percentage.",@"25",@"Apply",^(NSString *n){
            NSScanner *s=[NSScanner scannerWithString:n];
            double width=0;
            if ([s scanDouble:&width] && s.isAtEnd && width>=1 && width<=99)
                [self editTable:[NSString stringWithFormat:@"grid:width%g",width]];
            else NSBeep();
        });
    } else if ([key hasPrefix:@"sort"]) {
        BLChoice(self.window,@"Sort this column", @"Choose whether the first row contains column headings. Dates can use YYYY-MM-DD or the local short date format.",
            @"Keep header",@"Sort all",^(BOOL keep) {
                [self editTable:[@"grid:" stringByAppendingString:keep ? [key stringByAppendingString:@"Header"] : key]];
            });
    } else [self editTable:[@"grid:" stringByAppendingString:key]];
}
- (void)previewTablePaste:(id)sender {
    (void)sender;
    NSArray *values=parseTableText([NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString]);
    if (!values.count) {
        BLMessage(self.window,@"Paste a table",@"Copy tab-separated values with up to 100 rows and 20 columns. Check that quotation marks are paired.");
        return;
    }
    NSUInteger cols=0;
    NSMutableArray *preview=[NSMutableArray array];
    for (NSArray *line in values) {
        cols=MAX(cols,line.count);
        [preview addObject:@[[line componentsJoinedByString:@"   │   "]]];
    }
    NSString *details=[NSString stringWithFormat:@"%lu rows × %lu columns. Shorter rows will be padded with empty cells.",values.count,cols];
    BLReviewRows(self.window,@"Paste a table",details,preview,@"Insert",YES,^(NSIndexSet *chosen) {
        NSMutableArray *rows=[NSMutableArray array];
        [chosen enumerateIndexesUsingBlock:^(NSUInteger i,BOOL *stop) {
            (void)stop;
            NSMutableArray *row=[NSMutableArray array];
            NSArray *fields=values[i];
            for (NSUInteger j=0;j<cols;j++) {
                NSString *value=j<fields.count ? fields[j] : @"";
                [row addObject:[[NSAttributedString alloc] initWithString:[value stringByAppendingString:@"\n"] attributes:self.editor.bodyAttributes]];
            }
            [rows addObject:row];
        }];
        [self insertGrid:rows];
    });
}
- (void)convertRows:(NSArray *)rows range:(NSRange)range separator:(NSString *)separator {
    if (!separator.length || [separator containsString:@"\""] || [separator containsString:@"\n"]) { NSBeep(); return; }
    NSMutableArray *preview=[NSMutableArray array], *lines=[NSMutableArray array];
    for (NSArray *row in rows) {
        NSString *line=tableLine(row,separator);
        [lines addObject:line]; [preview addObject:@[line]];
    }
    BLReviewRows(self.window,@"Convert to text",@"Replaces the entire table with plain text. Cells containing delimiters will be quoted.",
        preview,@"Convert",NO,^(NSIndexSet *picked) {
        (void)picked;
        NSString *text=[[lines componentsJoinedByString:@"\n"] stringByAppendingString:@"\n"];
        [self.editor replaceRange:range with:[[NSAttributedString alloc] initWithString:text attributes:self.editor.bodyAttributes] name:@"Convert Table to Text"];
    });
}
- (void)sortGrid:(NSString *)key rows:(NSMutableArray *)rows cell:(NSTextTableBlock *)cell range:(NSRange)range {
    NSMutableArray *order=[NSMutableArray array], *sources=[NSMutableArray array], *values=[NSMutableArray array];
    NSDateFormatter *date=[NSDateFormatter new], *local=[NSDateFormatter new];
    date.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    date.dateFormat=@"yyyy-MM-dd";
    local.dateStyle=NSDateFormatterShortStyle;
    NSNumberFormatter *number=[NSNumberFormatter new];
    number.numberStyle=NSNumberFormatterDecimalStyle;
    BOOL header=[key hasSuffix:@"Header"], reverse=[key containsString:@"Reverse"];
    NSUInteger pos=range.location;
    for (NSArray *row in rows) {
        NSUInteger start=pos;
        for (NSAttributedString *part in row) pos+=part.length;
        [sources addObject:[NSValue valueWithRange:NSMakeRange(start,pos-start)]];
        NSString *field=[tableField(row[cell.startingColumn]) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        id value=field;
        if ([key hasPrefix:@"sortDate"]) value=[date dateFromString:field] ?: [local dateFromString:field];
        if ([key hasPrefix:@"sortNumber"]) value=[number numberFromString:field];
        [values addObject:value ?: NSNull.null];
        [order addObject:@(order.count)];
    }
    if ([key hasPrefix:@"rowTo"]) {
        NSInteger destination=[[key substringFromIndex:5] integerValue];
        if (destination<0 || destination>=(NSInteger)rows.count) return;
        NSNumber *picked=order[cell.startingRow];
        [order removeObjectAtIndex:cell.startingRow];
        [order insertObject:picked atIndex:destination];
    } else if ([key hasPrefix:@"row"]) {
        NSInteger other=cell.startingRow+([key isEqual:@"rowBack"] ? -1 : 1);
        if (other<0 || other>=(NSInteger)rows.count) { NSBeep(); return; }
        [order exchangeObjectAtIndex:cell.startingRow withObjectAtIndex:other];
    } else {
        [order sortWithOptions:NSSortStable usingComparator:^NSComparisonResult(NSNumber *a,NSNumber *b) {
            if (header && (!a.integerValue || !b.integerValue)) return [a compare:b];
            id x=values[a.integerValue],y=values[b.integerValue];
            if (x==NSNull.null || y==NSNull.null) return x==y ? NSOrderedSame : x==NSNull.null ? NSOrderedDescending : NSOrderedAscending;
            NSComparisonResult result=[x isKindOfClass:NSString.class] ? [x localizedStandardCompare:y] : [x compare:y];
            return reverse ? -result : result;
        }];
    }
    NSMutableArray *result=[NSMutableArray array], *moved=[NSMutableArray array];
    NSUInteger focus=range.location, offset=range.location;
    for (NSNumber *n in order) {
        NSArray *row=rows[n.integerValue];
        if (n.integerValue==cell.startingRow) {
            focus=offset;
            for (NSInteger i=0;i<cell.startingColumn;i++) focus+=[row[i] length];
        }
        [result addObject:row];
        [moved addObject:sources[n.integerValue]];
        offset+=[sources[n.integerValue] rangeValue].length;
    }
    NSAttributedString *out=[self tableWithRows:result source:cell.table];
    if (out.length!=range.length || offset!=NSMaxRange(range)) { NSBeep(); return; }
    void (^apply)(void)=^{
        if ([self.editor replaceRange:range with:out name:[key hasPrefix:@"row"] ? @"Move Row" : @"Sort Table"]) {
            self.editor.selectedRange=NSMakeRange(focus,0);
            self.editor.typingAttributes=[out attributesAtIndex:focus-range.location effectiveRange:NULL];
            [self.editor scrollRangeToVisible:self.editor.selectedRange];
        }
    };
    if (self.editor.reorderText) self.editor.reorderText(moved,range,apply);
    else apply();
}
- (void)updateGrid:(NSString *)key rows:(NSMutableArray *)rows cell:(NSTextTableBlock *)cell range:(NSRange)range {
    if ([key isEqual:@"exportTable"]) {
        NSData *html=[self accessibleTable:rows];
        NSSavePanel *panel=[NSSavePanel savePanel]; panel.nameFieldStringValue=@"Table.html";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            if (response!=NSModalResponseOK) return;
            NSError *error=nil;
            if (![html writeToURL:panel.URL options:NSDataWritingAtomic error:&error])
                BLMessage(self.window,@"Table export failed",error.localizedDescription);
        }];
        return;
    }
    if ([key hasPrefix:@"sort"] || [key hasPrefix:@"row"]) {
        [self sortGrid:key rows:rows cell:cell range:range]; return;
    }
    if ([key isEqual:@"tabs"] || [key isEqual:@"comma"]) {
        [self convertRows:rows range:range separator:[key isEqual:@"tabs"] ? @"\t" : @","];
        return;
    }
    if ([key isEqual:@"custom"]) {
        BLTextPromptWithAction(self.window,@"Convert to text",@"Separate cells with this text.",@" | ",@"Preview",^(NSString *sep){
            [self convertRows:rows range:range separator:sep];
        });
        return;
    }
    BOOL contents=[key isEqual:@"measure"], equal=[key isEqual:@"equal"], fit=[key isEqual:@"fit"], manual=[key hasPrefix:@"width"];
    NSUInteger columns=cell.table.numberOfColumns;
    NSMutableArray *widths=[NSMutableArray array];
    CGFloat sum=0;
    for (NSUInteger j=0;j<columns;j++) {
        CGFloat width=24;
        if (contents || fit) for (NSArray *row in rows) {
            NSAttributedString *part=row[j];
            width=MAX(width,MIN(800,part.size.width+14));
        }
        [widths addObject:@(width)];
        sum+=width;
    }
    CGFloat available=MAX(32,self.editor.textContainer.size.width);
    // Every block below belongs to a fresh table, so editing it cannot
    // mutate the old attributed string held by Undo.
    NSAttributedString *rebuilt=[self tableWithRows:rows source:cell.table];
    [rebuilt enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,rebuilt.length) options:0
        usingBlock:^(NSParagraphStyle *p,NSRange r,BOOL *stop) {
        (void)r;(void)stop;
        NSTextTableBlock *b=(NSTextTableBlock *)p.textBlocks.lastObject;
        if (contents || equal || fit || manual) {
            b.table.layoutAlgorithm=NSTextTableFixedLayoutAlgorithm;
            [b.table setContentWidth:contents ? MIN(99.5,100*sum/available) : 99.5 type:NSTextBlockPercentageValueType];
            CGFloat percent=100*[widths[b.startingColumn] doubleValue]/sum;
            if (manual && columns>1) {
                CGFloat target=[[key substringFromIndex:5] doubleValue];
                percent=b.startingColumn==cell.startingColumn ? target : (100-target)/(columns-1);
            }
            [b setContentWidth:percent type:NSTextBlockPercentageValueType];
        } else if ([key isEqual:@"stripe"]) {
            if (b.startingRow%2) b.backgroundColor=BLRGB(0xF0F4F9);
        } else if ([key isEqual:@"first"]) {
            if (!b.startingColumn) b.backgroundColor=BLRGB(0xDDE9F8);
        } else if ([key isEqual:@"totals"]) {
            if ((NSUInteger)b.startingRow+1==rows.count) b.backgroundColor=BLRGB(0xE1EFEB);
        } else {
            BOOL plain=[key isEqual:@"plain"],sage=[key isEqual:@"sage"],sand=[key isEqual:@"sand"];
            b.backgroundColor=b.startingRow || plain ? nil : BLRGB(sage ? 0xDDEEE5 : sand ? 0xF5E7D3 : 0xDDE6F0);
            [b setBorderColor:BLRGB(sage ? 0xADCABB : sand ? 0xD6BEA2 : 0xABB5C3)];
        }
    }];
    NSRange selected=self.editor.selectedRange;
    if ([self.editor replaceRange:range with:rebuilt name:@"Format Table"]) {
        self.editor.selectedRange=selected;
        self.editor.typingAttributes=[self.editor.textStorage attributesAtIndex:selected.location effectiveRange:NULL];
    }
}

// Merge the rectangle bounded by the two endpoint cells. Preserve every
// original paragraph, including blank ones, and redistribute on split.
- (void)mergeTableCells:(id)sender {
    (void)sender;
    NSTextTableBlock *first=self.tableCell;
    if (!first || !self.editor.editable) return;
    NSRange selection=self.editor.selectedRange;
    NSTextStorage *storage=self.editor.textStorage;
    BOOL split=first.rowSpan>1 || first.columnSpan>1;
    NSTextTableBlock *last=split ? first : [self.editor tableCellAt:MAX(selection.location,NSMaxRange(selection)-1)];
    if (!last || last.table!=first.table || (!split && last==first)) { NSBeep(); return; }
    NSInteger top=first.startingRow, left=MIN(first.startingColumn,last.startingColumn);
    NSInteger bottom=last.startingRow+last.rowSpan-1, right=MAX(first.startingColumn+first.columnSpan,last.startingColumn+last.columnSpan)-1;
    if (top<0 || left<0 || bottom<top || right<left || bottom-top>200 || right-left>100) { NSBeep(); return; }
    NSInteger height=bottom-top+1,width=right-left+1;
    NSRange range=[storage rangeOfTextTable:first.table atIndex:selection.location];
    if (range.location==NSNotFound) return;
    NSMutableArray *parts=[NSMutableArray array], *inside=[NSMutableArray array];
    NSInteger cols=first.table.numberOfColumns;
    for (NSUInteger pos=range.location;pos<NSMaxRange(range);) {
        NSTextTableBlock *b=[self.editor tableCellAt:pos];
        if (!b || b.table!=first.table || b.startingRow<0 || b.startingColumn<0) { NSBeep(); return; }
        NSRange r=[storage rangeOfTextBlock:b atIndex:pos];
        if (r.location!=pos || !r.length || NSMaxRange(r)>NSMaxRange(range)) { NSBeep(); return; }
        NSInteger index=b.startingRow*cols+b.startingColumn;
        if (b.startingRow<=bottom && b.startingRow+b.rowSpan>top && b.startingColumn<=right && b.startingColumn+b.columnSpan>left) {
            if (!split && (b.rowSpan!=1 || b.columnSpan!=1)) { NSBeep(); return; }
            [inside addObject:[NSValue valueWithRange:r]];
        } else [parts addObject:@[@(index),@[ [NSValue valueWithRange:r] ],b]];
        pos=NSMaxRange(r);
    }
    if (inside.count!=(NSUInteger)(split ? 1 : width*height)) { NSBeep(); return; }
    if (!split) [parts addObject:@[@(top*cols+left),inside,first]];
    else {
        NSRange merged=[inside[0] rangeValue];
        // Boundary attributes live on the original cell terminators, so
        // edits within the merged cell shift them without stale offsets.
        // Older and imported tables have no markers. Keep their previous
        // paragraph-based split and never discard the trailing content.
        NSMutableArray<NSNumber *> *ends=[NSMutableArray array];
        [storage enumerateAttribute:@"BLMergedCellEnd" inRange:merged options:0
            usingBlock:^(NSString *number,NSRange r,BOOL *stop) {
                (void)stop;
                if (![number isEqual:@(ends.count+1).stringValue]) return;
                NSUInteger end=NSMaxRange(r);
                if ([NSCharacterSet.newlineCharacterSet characterIsMember:[storage.string characterAtIndex:end-1]])
                    [ends addObject:@(end)];
            }];
        BOOL recorded=ends.count==(NSUInteger)(height*width) && ends.lastObject.unsignedIntegerValue==NSMaxRange(merged);
        NSUInteger pos=merged.location;
        for (NSInteger i=0;i<height*width;i++) {
            NSUInteger next=NSMaxRange(merged);
            if (recorded) next=ends[i].unsignedIntegerValue;
            else if (i+1<height*width && pos<next) next=MIN(next,NSMaxRange([storage.string paragraphRangeForRange:NSMakeRange(pos,0)]));
            [parts addObject:@[@((top+i/width)*cols+left+i%width),@[[NSValue valueWithRange:NSMakeRange(pos,next-pos)]],first]];
            pos=next;
        }
    }
    [parts sortUsingComparator:^NSComparisonResult(NSArray *a,NSArray *b){ return [a[0] compare:b[0]]; }];
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    NSMutableArray *moved=[NSMutableArray array];
    NSUInteger focus=range.location;
    NSTextTable *table=first.table.copy;
    for (NSArray *part in parts) {
        NSInteger index=[part[0] integerValue];
        NSTextTableBlock *old=part[2];
        BOOL isMerged=!split && index==top*cols+left;
        if (index==top*cols+left) focus=range.location+out.length;
        NSTextTableBlock *b=[[NSTextTableBlock alloc] initWithTable:table startingRow:index/cols
            rowSpan:isMerged ? height : old==first ? 1 : old.rowSpan startingColumn:index%cols
            columnSpan:isMerged ? width : old==first ? 1 : old.columnSpan];
        for (NSRectEdge edge=NSMinXEdge;edge<=NSMaxYEdge;edge++) {
            for (NSTextBlockLayer layer=NSTextBlockPadding;layer<=NSTextBlockMargin;layer++)
                [b setWidth:[old widthForLayer:layer edge:edge] type:[old widthValueTypeForLayer:layer edge:edge] forLayer:layer edge:edge];
            [b setBorderColor:[old borderColorForEdge:edge] forEdge:edge];
        }
        b.backgroundColor=old.backgroundColor;
        b.verticalAlignment=old.verticalAlignment;
        [b setContentWidth:100.0*b.columnSpan/cols type:NSTextBlockPercentageValueType];
        NSUInteger cellNumber=0;
        for (NSValue *source in part[1]) {
            NSRange r=source.rangeValue;
            if (r.length) [moved addObject:source];
            NSMutableAttributedString *piece=r.length ? [storage attributedSubstringFromRange:r].mutableCopy : self.emptyCell.mutableCopy;
            if (isMerged || (split && old==first))
                [piece removeAttribute:@"BLMergedCellEnd" range:NSMakeRange(0,piece.length)];
            if (isMerged && piece.length)
                [piece addAttribute:@"BLMergedCellEnd" value:@(++cellNumber).stringValue range:NSMakeRange(piece.length-1,1)];
            [piece enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,piece.length) options:0
                usingBlock:^(NSParagraphStyle *p,NSRange sub,BOOL *stop){
                    (void)stop;
                    NSMutableParagraphStyle *style=p.mutableCopy ?: [NSMutableParagraphStyle new];
                    style.textBlocks=@[b]; [piece addAttribute:NSParagraphStyleAttributeName value:style range:sub];
                }];
            [out appendAttributedString:piece];
        }
    }
    void (^apply)(void)=^{
        if ([self.editor replaceRange:range with:out name:split ? @"Split Cell" : @"Merge Cells"]) {
            self.editor.selectedRange=NSMakeRange(focus,0);
            self.editor.typingAttributes=[storage attributesAtIndex:focus effectiveRange:NULL];
        }
    };
    if (self.editor.reorderText && out.length==range.length) self.editor.reorderText(moved,range,apply);
    else apply();
}
