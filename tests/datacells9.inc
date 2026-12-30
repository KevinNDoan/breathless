@interface BLFormatBar (DataChecks)
- (NSArray *)addressLabels:(NSString *)input;
- (NSArray *)transposeCells:(NSArray *)rows;
- (void)alignDecimals:(NSString *)mark rows:(NSArray *)rows column:(NSInteger)c;
- (BOOL)assignFormula:(NSInteger)op spec:(NSString *)spec rows:(NSArray *)rows row:(NSInteger)row column:(NSInteger)col;
- (NSAttributedString *)evaluateCell:(NSAttributedString *)cell rows:(NSArray *)rows;
- (BOOL)referencesRow:(NSInteger)row rows:(NSArray *)rows;
- (void)insertGrid:(NSArray *)rows;
- (NSMenu *)dataMenu;
@end

static void checkTableData(BLWritingView *view,BLFormatBar *bar) {
    [view loadBody:@"" archive:@""];
    NSArray *addresses=[bar addressLabels:@"Name,Street,City\r\nBee,\"123, Road\",LA\r\nAnn,,LA\r\nCece,Street,SF\r\n"];
    check(addresses.count==2 && [addresses[0][2] containsString:@"123, Road"],@"Quoted CSV with incomplete addresses omitted");
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *line in @[@[@"4",@"Bad"],@[@"8",@"Hello"],@[@"",@""]]) {
        NSMutableArray *cells=[NSMutableArray array];
        for (NSString *value in line) [cells addObject:[[NSAttributedString alloc] initWithString:[value stringByAppendingString:@"\n"] attributes:view.bodyAttributes]];
        [rows addObject:cells];
    }
    check([bar assignFormula:0 spec:@"A1:A2" rows:rows row:2 column:0] && [[rows[2][0] string] isEqual:@"12\n"],@"Sum with linked inputs");
    check([bar referencesRow:1 rows:rows] && ![bar referencesRow:2 rows:rows],@"Warn for dependent row removal only");
    check([bar assignFormula:1 spec:@"A1:A2" rows:rows row:2 column:0] && [[rows[2][0] string] isEqual:@"6\n"],@"Average");
    check([bar assignFormula:2 spec:@"A1:A2" rows:rows row:2 column:0] && [[rows[2][0] string] isEqual:@"50.00%\n"],@"Percentage");
    check([bar assignFormula:3 spec:@"A1:A2" rows:rows row:2 column:1] && [rows[2][1] attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL],@"Render a linked bar chart");
    NSArray *transpose=[bar transposeCells:rows];
    check(transpose.count==2 && [transpose[0] count]==3 && [[transpose[0][1] string] isEqual:@"8\n"],@"Data transpose maintains cell contents");
    [bar alignDecimals:@"," rows:rows column:0];
    NSParagraphStyle *style=[rows[0][0] attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
    check([style.tabStops.firstObject.options[NSTabColumnTerminatorsAttributeName] characterIsMember:','],@"Per-column decimal delimiter");
    NSMutableAttributedString *bad=[rows[0][1] mutableCopy];
    [bad addAttribute:@"BLValidation" value:@"1:9" range:NSMakeRange(3,1)]; rows[0][1]=bad;
    [bar insertGrid:rows];
    check(BLInvalidDataCells(view.textStorage).count==1,@"Validation preflight catches malformed numeric values");
    NSString *archive=[view encodedDocument:NULL];
    check(archive && [view loadBody:view.string.copy archive:archive] && BLInvalidDataCells(view.textStorage).count==1,@"Cell metadata survives archive");
    view.selectedRange=NSMakeRange(0,0);
    choose(bar.dataMenu,@"Recalculate");
    check([view.string containsString:@"50.00%"],@"Recalculate with persisted input identities");
    [rows removeObjectAtIndex:0];
    check([[[bar evaluateCell:rows[1][0] rows:rows] string] containsString:@"#REF!"],@"Missing reference detected after deletion");
}
