static NSString *dataKey(NSAttributedString *cell,NSString *key) {
    return cell.length ? [cell attribute:key atIndex:cell.length-1 effectiveRange:NULL] : nil;
}
static NSAttributedString *setDataKey(NSAttributedString *cell,NSString *key,NSString *value) {
    NSMutableAttributedString *s=cell.mutableCopy;
    [s removeAttribute:key range:NSMakeRange(0,s.length)];
    if (value.length && s.length) [s addAttribute:key value:value range:NSMakeRange(s.length-1,1)];
    return s;
}
static NSString *address(NSInteger r,NSInteger c) { return [NSString stringWithFormat:@"%C%ld",(unichar)('A'+c),r+1]; }
static NSNumber *numericField(NSAttributedString *cell) {
    NSString *value=[tableField(cell) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([dataKey(cell,@"BLDecimal") isEqual:@","]) value=[value stringByReplacingOccurrencesOfString:@"," withString:@"."];
    NSScanner *scan=[NSScanner scannerWithString:value]; double n;
    if (![scan scanDouble:&n] || !scan.isAtEnd || !isfinite(n)) return nil;
    return @(n);
}
- (NSMenu *)dataMenu {
    NSMenu *m=[NSMenu new];
    NSArray *actions=@[@"Sum…",@"Average…",@"Percentage…",@"Linked Chart…",@"Recalculate",@"Show Contributors…",@"Decimal Alignment…",@"Validation Rule…",@"Check All Cells…",@"Transpose…",@"Remove Formula",@"Edit Chart Axis…"];
    for (NSUInteger i=0;i<actions.count;i++) {
        NSMenuItem *item=[m addItemWithTitle:actions[i] action:@selector(dataCommand:) keyEquivalent:@""];
        item.tag=i; item.target=self;
    }
    return m;
}
- (void)dataCommand:(NSMenuItem *)item {
    if (item.tag==8) { [self.editor inspectRanges:BLInvalidDataCells(self.editor.textStorage) title:@"Invalid cells"]; return; }
    [self editTable:[NSString stringWithFormat:@"data:%ld",item.tag]];
}
- (BOOL)referencesRow:(NSInteger)row rows:(NSArray *)rows {
    NSMutableSet *sources=[NSMutableSet set];
    for (NSAttributedString *cell in rows[row]) {
        NSString *uid=dataKey(cell,@"BLCellID"); if (uid) [sources addObject:uid];
    }
    if (!sources.count) return NO;
    for (NSArray *line in rows) for (NSAttributedString *cell in line) {
        for (NSString *uid in [dataKey(cell,@"BLFormula") componentsSeparatedByString:@"|"])
            if ([sources containsObject:uid]) return YES;
    }
    return NO;
}
- (NSArray *)formulaSources:(NSString *)formula rows:(NSArray *)rows {
    NSArray *fields=[formula componentsSeparatedByString:@"|"];
    NSMutableArray *items=[NSMutableArray array];
    for (NSUInteger i=2;i<fields.count;i++) {
        BOOL found=NO;
        for (NSUInteger y=0;y<rows.count && !found;y++) for (NSUInteger x=0;x<[rows[y] count];x++) {
            NSAttributedString *cell=rows[y][x];
            if (![dataKey(cell,@"BLCellID") isEqual:fields[i]]) continue;
            [items addObject:@[address(y,x),[cell.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet],numericField(cell) ?: NSNull.null]];
            found=YES; break;
        }
        if (!found) [items addObject:@[@"#REF!",@"Source removed",NSNull.null]];
    }
    return items;
}
- (NSAttributedString *)evaluateCell:(NSAttributedString *)cell rows:(NSArray *)rows {
    NSString *formula=dataKey(cell,@"BLFormula");
    NSArray *args=[formula componentsSeparatedByString:@"|"];
    if (args.count<3) return cell;
    NSArray *sources=[self formulaSources:formula rows:rows];
    NSMutableArray *values=[NSMutableArray array],*labels=[NSMutableArray array];
    NSString *output=nil;
    double sum=0;
    for (NSArray *source in sources) {
        if (source[2]==NSNull.null) { output=[source[0] isEqual:@"#REF!"] ? @"#REF!" : @"#VALUE!"; break; }
        sum+=[source[2] doubleValue]; [values addObject:source[2]]; [labels addObject:source[0]];
    }
    NSTextAttachment *chart=nil;
    NSInteger op=[args[0] integerValue];
    if (!output) {
        if (op==3) { chart=[self.editor dataChart:values labels:labels title:args[1]]; output=chart ? @"\ufffc" : @"#SIZE!"; }
        else if (op==2) output=values.count==2 && [values[1] doubleValue]!=0 ?
            [NSString stringWithFormat:@"%.2f%%",100*[values[0] doubleValue]/[values[1] doubleValue]] : @"#DIV/0!";
        else output=[NSString stringWithFormat:@"%.10g",op==1 ? sum/values.count : sum];
    }
    NSMutableAttributedString *result=cell.mutableCopy;
    NSMutableDictionary *attrs=[[cell attributesAtIndex:0 effectiveRange:NULL] mutableCopy];
    [attrs removeObjectsForKeys:@[@"BLFormula",@"BLValidation",@"BLCellID",NSAttachmentAttributeName]];
    if (chart) attrs[NSAttachmentAttributeName]=chart;
    [result replaceCharactersInRange:NSMakeRange(0,result.length-1) withAttributedString:[[NSAttributedString alloc] initWithString:output attributes:attrs]];
    return result;
}
- (BOOL)assignFormula:(NSInteger)op spec:(NSString *)spec rows:(NSArray *)rows row:(NSInteger)row column:(NSInteger)col {
    NSArray *parts=[[spec uppercaseString] componentsSeparatedByString:@":"];
    if (parts.count>2 || !parts.count) return NO;
    NSMutableArray *points=[NSMutableArray array];
    for (NSString *part in parts) {
        if (part.length<2) return NO;
        NSInteger x=[part characterAtIndex:0]-'A', y=[[part substringFromIndex:1] integerValue]-1;
        if (y<0 || y>=(NSInteger)rows.count || x<0 || x>=(NSInteger)[rows[y] count] || ![address(y,x) isEqual:part]) return NO;
        [points addObject:@[@(y),@(x)]];
    }
    NSInteger y0=[points[0][0] integerValue],x0=[points[0][1] integerValue];
    NSInteger y1=[points.lastObject[0] integerValue],x1=[points.lastObject[1] integerValue];
    if (y1<y0 || x1<x0 || (y0<=row && y1>=row && x0<=col && x1>=col)) return NO;
    NSUInteger count=(y1-y0+1)*(x1-x0+1);
    if ((op==2 && count!=2) || (op==3 && count>40) || count>2000) return NO;
    NSMutableArray *references=[NSMutableArray arrayWithObjects:@(op).stringValue,@"Value",nil];
    for (NSInteger y=y0;y<=y1;y++) for (NSInteger x=x0;x<=x1;x++) {
        NSAttributedString *source=rows[y][x];
        if (dataKey(source,@"BLFormula")) return NO;
        NSString *uid=dataKey(source,@"BLCellID") ?: NSUUID.UUID.UUIDString;
        [references addObject:uid]; rows[y][x]=setDataKey(source,@"BLCellID",uid);
    }
    NSAttributedString *target=rows[row][col];
    if (dataKey(target,@"BLCellID")) return NO;
    target=setDataKey(target,@"BLFormula",[references componentsJoinedByString:@"|"]);
    rows[row][col]=[self evaluateCell:target rows:rows]; return YES;
}
- (void)updateData:(NSString *)key rows:(NSMutableArray *)rows cell:(NSTextTableBlock *)cell range:(NSRange)range {
    NSInteger r=cell.startingRow,c=cell.startingColumn;
    NSAttributedString *target=rows[r][c];
    void (^apply)(NSArray *,NSInteger,NSInteger)=^(NSArray *grid,NSInteger row,NSInteger col){
        if (self.tableCell.table!=cell.table || NSMaxRange(range)>self.editor.string.length) return;
        NSUInteger location=range.location;
        for (NSInteger i=0;i<=row;i++) for (NSInteger j=0;j<(i==row ? col : (NSInteger)[grid[i] count]);j++) location+=[grid[i][j] length];
        if ([self.editor replaceRange:range with:[self tableWithRows:grid source:cell.table] name:@"Update Table Data"])
            self.editor.selectedRange=NSMakeRange(location,0);
    };
    NSInteger op=key.integerValue;
    if (op<4) {
        NSString *hint=op==2 ? @"Two neighboring cells, numerator first. Example A1:A2." : @"Enter a range of source cells, such as A1:A3. The result replaces this cell.";
        BLTextPromptWithAction(self.window,op==3 ? @"Linked chart" : @"Calculate",hint,@"A1:A2",@"Preview",^(NSString *s){
            if (![self assignFormula:op spec:s rows:rows row:r column:c]) {
                BLMessage(self.window,@"Choose another range",@"Use data cells in this table. Formula cells and their own inputs cannot be replaced with a new dependency."); return;
            }
            if (op==3) {
                BLTextPrompt(self.window,@"Chart axis",@"Choose a title for the value axis. Data labels come from the linked cells.",@"Value",^(NSString *title){
                    NSMutableArray *formula=[[dataKey(rows[r][c],@"BLFormula") componentsSeparatedByString:@"|"] mutableCopy];
                    formula[1]=[title stringByReplacingOccurrencesOfString:@"|" withString:@" "];
                    rows[r][c]=[self evaluateCell:setDataKey(rows[r][c],@"BLFormula",[formula componentsJoinedByString:@"|"]) rows:rows];
                    apply(rows,r,c);
                });
            } else {
                NSArray *sources=[self formulaSources:dataKey(rows[r][c],@"BLFormula") rows:rows];
                BLChoice(self.window,@"Calculation",[NSString stringWithFormat:@"%@   →   %@",[[sources valueForKey:@"firstObject"] componentsJoinedByString:@", "],tableField(rows[r][c])],@"Apply",@"Cancel",^(BOOL yes){ if (yes) apply(rows,r,c); });
            }
        });
    } else if (op==4) {
        for (NSMutableArray *line in rows) for (NSUInteger i=0;i<line.count;i++) line[i]=[self evaluateCell:line[i] rows:rows];
        apply(rows,r,c);
    } else if (op==5) {
        NSArray *sources=[self formulaSources:dataKey(target,@"BLFormula") rows:rows];
        BLReviewRows(self.window,@"Contributors",@"Run Recalculate after changing an input.",sources,nil,NO,nil);
    } else if (op==6) {
        BLTextPrompt(self.window,@"Decimal alignment",@"Enter the decimal character for this column.",dataKey(target,@"BLDecimal") ?: @".",^(NSString *s){
            if (s.length!=1) return;
            [self alignDecimals:s rows:rows column:c]; apply(rows,r,c);
        });
    } else if (op==7) {
        BLTextPrompt(self.window,@"Validation rule",@"Type required or a numeric range such as 0:100. Clear to remove.",dataKey(target,@"BLValidation") ?: @"required",^(NSString *s){
            NSArray *bounds=[s componentsSeparatedByString:@":"];
            if (s.length && ![s isEqual:@"required"] && (bounds.count!=2 || [bounds[0] doubleValue]>[bounds[1] doubleValue])) { NSBeep(); return; }
            rows[r][c]=setDataKey(target,@"BLValidation",s); apply(rows,r,c);
        });
    } else if (op==9) {
        NSArray *grid=[self transposeCells:rows];
        NSMutableArray *head=[NSMutableArray array];
        for (NSArray *row in grid) [head addObject:@[tableField(row[0]),tableLine(row,@"  ·  ")]];
        BLChoice(self.window,@"Transpose table",[[head valueForKey:@"lastObject"] componentsJoinedByString:@"\n"],@"Transpose",@"Cancel",^(BOOL yes){ if (yes) apply(grid,c,r); });
    } else if (op==10) { rows[r][c]=setDataKey(target,@"BLFormula",nil); apply(rows,r,c); }
    else if (op==11) {
        NSMutableArray *parts=[[dataKey(target,@"BLFormula") componentsSeparatedByString:@"|"] mutableCopy];
        if (parts.count<3 || ![parts[0] isEqual:@"3"]) { BLMessage(self.window,@"Select a chart",@"Place the cursor in the cell containing your linked chart."); return; }
        BLTextPrompt(self.window,@"Chart axis",@"Set the title while keeping the current linked data range.",parts[1],^(NSString *title){
            parts[1]=[title stringByReplacingOccurrencesOfString:@"|" withString:@" "];
            rows[r][c]=[self evaluateCell:setDataKey(target,@"BLFormula",[parts componentsJoinedByString:@"|"]) rows:rows];
            apply(rows,r,c);
        });
    }
}
- (NSArray *)transposeCells:(NSArray *)rows {
    NSMutableArray *grid=[NSMutableArray array];
    for (NSInteger c=0;c<(NSInteger)[rows.firstObject count];c++) {
        NSMutableArray *line=[NSMutableArray array];
        for (NSArray *row in rows) [line addObject:row[c]];
        [grid addObject:line];
    }
    return grid;
}
- (void)alignDecimals:(NSString *)mark rows:(NSArray *)rows column:(NSInteger)c {
    CGFloat stop=12;
    for (NSArray *row in rows) {
        NSString *prefix=[[tableField(row[c]) componentsSeparatedByString:mark] firstObject];
        stop=MAX(stop,[prefix sizeWithAttributes:[row[c] attributesAtIndex:0 effectiveRange:NULL]].width+10);
    }
    NSTextTab *tab=[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentRight location:stop options:@{NSTabColumnTerminatorsAttributeName:[NSCharacterSet characterSetWithCharactersInString:mark]}];
    for (NSMutableArray *row in rows) {
        NSMutableAttributedString *s=[setDataKey(row[c],@"BLDecimal",mark) mutableCopy];
        if (![s.string hasPrefix:@"\t"]) [s replaceCharactersInRange:NSMakeRange(0,0) withString:@"\t"];
        NSMutableParagraphStyle *p=[[s attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL] mutableCopy] ?: [NSMutableParagraphStyle new];
        p.tabStops=@[tab];
        [s addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0,s.length)]; row[c]=s;
    }
}

- (NSArray *)addressLabels:(NSString *)input {
    NSArray *source=parseDelimitedText(input,',',5000);
    if (source.count<2 || [source[0] count]<2) return @[];
    NSMutableArray *result=[NSMutableArray array];
    NSCharacterSet *space=NSCharacterSet.whitespaceAndNewlineCharacterSet;
    for (NSUInteger i=1;i<source.count;i++) {
        NSArray *line=source[i];
        if (line.count!=[source[0] count]) continue;
        NSMutableArray *address=[NSMutableArray array];
        for (NSString *item in line) {
            NSString *part=[item stringByTrimmingCharactersInSet:space];
            if (part.length) [address addObject:part];
        }
        if (address.count!=line.count) continue;
        [result addObject:@[address.firstObject,[[address subarrayWithRange:NSMakeRange(1,address.count-1)] componentsJoinedByString:@", "],[address componentsJoinedByString:@"\n"]]];
    }
    return result;
}
- (void)mailingLabels:(id)sender {
    (void)sender;
    NSOpenPanel *panel=[NSOpenPanel openPanel]; panel.canChooseDirectories=NO; panel.allowsMultipleSelection=NO;
    panel.message=@"CSV with a heading row followed by one column per address line. Use only required fields.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSError *error=nil;
        NSString *csv=[NSString stringWithContentsOfURL:panel.URL encoding:NSUTF8StringEncoding error:&error];
        if (!csv) { BLMessage(self.window,@"Could not read UTF-8 CSV",error.localizedDescription); return; }
        NSArray *labels=[self addressLabels:csv];
        BLReviewRows(self.window,@"Mailing labels",@"Each column becomes one address line. Incomplete records have been skipped.",labels,@"Insert Labels",YES,^(NSIndexSet *picked){
            NSMutableArray *grid=[NSMutableArray array];
            [picked enumerateIndexesUsingBlock:^(NSUInteger i,BOOL *stop){
                (void)stop;
                if (!grid.count || [grid.lastObject count]==2) [grid addObject:[NSMutableArray array]];
                NSString *s=[labels[i][2] stringByAppendingString:@"\n"];
                [grid.lastObject addObject:[[NSAttributedString alloc] initWithString:s attributes:self.editor.bodyAttributes]];
            }];
            if ([grid.lastObject count]==1) [grid.lastObject addObject:self.emptyCell];
            [self insertGrid:grid];
        });
    }];
}

- (BOOL)makePanels:(NSString *)caption range:(NSRange)selection {
    BLWritingView *view=self.editor;
    if (self.tableCell || NSMaxRange(selection)>view.string.length || selection.length<2) return NO;
    NSMutableArray *line=[NSMutableArray array];
    for (NSUInteger i=selection.location;i<NSMaxRange(selection);i++) {
        unichar ch=[view.string characterAtIndex:i];
        if ([NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:ch]) continue;
        NSDictionary *attrs=[view.textStorage attributesAtIndex:i effectiveRange:NULL];
        NSTextAttachment *picture=attrs[NSAttachmentAttributeName];
        if (ch!=0xfffc || !picture || attrs[@"BLEquation"] || [view tableCellAt:i] || line.count>=6 ||
            [picture.fileWrapper.preferredFilename.pathExtension isEqual:@"blnote"]) return NO;
        NSMutableAttributedString *piece=[[view.textStorage attributedSubstringFromRange:NSMakeRange(i,1)] mutableCopy];
        [piece removeAttribute:@"BLImageWrap" range:NSMakeRange(0,1)];
        NSString *letter=[NSString stringWithFormat:@"\n(%C)\n",(unichar)('a'+line.count)];
        [piece appendAttributedString:[[NSAttributedString alloc] initWithString:letter attributes:view.bodyAttributes]];
        NSMutableParagraphStyle *style=[view.bodyAttributes[NSParagraphStyleAttributeName] mutableCopy];
        style.alignment=NSTextAlignmentCenter;
        [piece addAttribute:NSParagraphStyleAttributeName value:style range:NSMakeRange(0,piece.length)];
        [line addObject:piece];
    }
    if (line.count<2) return NO;
    NSMutableAttributedString *result=[NSMutableAttributedString new];
    if (selection.location && [view.string characterAtIndex:selection.location-1]!='\n') [result appendAttributedString:self.emptyCell];
    [result appendAttributedString:[self tableWithRows:@[line] source:nil]];
    NSString *tail=[caption stringByAppendingString:@"\n"];
    NSMutableDictionary *a=view.bodyAttributes.mutableCopy;
    NSMutableParagraphStyle *style=[a[NSParagraphStyleAttributeName] mutableCopy];
    style.alignment=NSTextAlignmentCenter;
    a[NSParagraphStyleAttributeName]=style;
    [result appendAttributedString:[[NSAttributedString alloc] initWithString:tail attributes:a]];
    return [view replaceRange:selection with:result name:@"Create Figure Panels"];
}
- (void)figurePanels:(id)sender {
    (void)sender;
    NSRange range=self.editor.selectedRange;
    BLTextPromptWithAction(self.window,@"Figure panels",@"Select two to six inline pictures. Each gets a letter above this shared caption.",@"",@"Arrange",^(NSString *s){
        if (![self makePanels:s range:range]) BLMessage(self.window,@"Select pictures only",@"The selection may contain only two to six pictures and separating whitespace outside a table.");
    });
}
