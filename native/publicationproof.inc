static NSString *const presetDefaultsKey=@"BLPublishPresets";
static NSString *outputName(BLPublication *book) {
    NSDateFormatter *date=[NSDateFormatter new];
    date.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"]; date.dateFormat=@"yyyy-MM-dd";
    NSString *name=nonempty(book.pattern) ?: @"{title}";
    name=[name stringByReplacingOccurrencesOfString:@"{date}" withString:[date stringFromDate:NSDate.date]];
    name=[name stringByReplacingOccurrencesOfString:@"{format}" withString:book.format];
    return [name stringByReplacingOccurrencesOfString:@"{title}" withString:book.title];
}

static NSData *pdfPageRange(NSData *data, NSString *range) {
    if (!range.length) return data;
    NSArray *parts=[range componentsSeparatedByString:@"-"];
    if (parts.count>2) return nil;
    for (NSString *number in parts) if (![number isEqual:@([number integerValue]).stringValue]) return nil;
    NSInteger start=[parts.firstObject integerValue],end=[parts.lastObject integerValue];
    PDFDocument *input=[[PDFDocument alloc] initWithData:data];
    if (start<1 || end<start || end>(NSInteger)input.pageCount) return nil;
    PDFDocument *selection=[PDFDocument new];
    for (NSInteger index=start-1;index<end;index++) [selection insertPage:[[input pageAtIndex:index] copy] atIndex:selection.pageCount];
    return selection.dataRepresentation;
}

@interface BLPublicationProof : NSPanel
@property (strong) NSTextField *range,*summary;
@property (strong) PDFView *pages;
@property (strong) NSData *original;
@property (strong) BLPublication *publication;
@end
@implementation BLPublicationProof
- (void)cancelOperation:(id)sender {
    (void)sender;
    [self.sheetParent endSheet:self returnCode:NSModalResponseCancel];
}
- (void)commit:(id)sender {
    (void)sender;
    // A range must be previewed before it can be written. Always export the
    // bytes in this proof, never a newly paginated version of the draft.
    if (self.range.stringValue.length) { [self applyRange:nil]; return; }
    [self.sheetParent endSheet:self returnCode:NSModalResponseOK];
}
- (void)applyRange:(id)sender {
    (void)sender;
    NSString *query=[self.range.stringValue stringByReplacingOccurrencesOfString:@" " withString:@""];
    NSData *data=pdfPageRange(self.original,query);
    PDFDocument *selected=data ? [[PDFDocument alloc] initWithData:data] : nil;
    if (!selected.pageCount) {
        self.summary.stringValue=@"Invalid page range. Use a page number or a range such as 2-4.";
        [self.range selectText:nil]; return;
    }
    self.summary.stringValue=[NSString stringWithFormat:@"%@   ·   %lu %@",query.length ? [@"Pages " stringByAppendingString:query] : @"Full proof",
        selected.pageCount,selected.pageCount==1 ? @"page" : @"pages"];
    self.range.stringValue=@"";
    self.pages.document=selected; self.pages.autoScales=YES;
    self.publication.finishedData=data;
}
- (instancetype)initForBook:(BLPublication *)book in:(NSWindow *)window {
    CGFloat w=MAX(350,MIN(760,NSWidth(window.contentView.bounds)-20));
    CGFloat h=MAX(270,MIN(850,NSHeight(window.contentView.bounds)-45));
    self=[super initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    if (!self) return nil;
    self.title=@"Final proof"; self.titleVisibility=NSWindowTitleHidden; self.titlebarAppearsTransparent=YES;
    self.backgroundColor=BLRGB(0xF7F8FA);
    self.publication=book; self.original=book.finishedData;
    self.pages=[[PDFView alloc] initWithFrame:NSMakeRect(8,62,w-16,h-145)];
    self.pages.displayMode=kPDFDisplaySinglePageContinuous;
    self.summary=[NSTextField labelWithString:@""];
    self.summary.font=[NSFont systemFontOfSize:15]; self.summary.frame=NSMakeRect(20,h-29,w-38,22);
    self.summary.lineBreakMode=NSLineBreakByTruncatingTail;
    self.range=[NSTextField textFieldWithString:@""];
    self.range.frame=NSMakeRect(19,h-68,w-157,30);
    self.range.placeholderString=@"Pages 1-3 or blank for all";
    [self.range setAccessibilityLabel:@"Page range"]; BLStyleInput(self.range);
    self.range.target=self; self.range.action=@selector(applyRange:);
    NSButton *apply=BLActionButton(@"Preview",self,@selector(applyRange:),NO);
    apply.frame=NSMakeRect(w-124,h-68,104,30);
    NSButton *cancel=BLActionButton(@"Cancel",self,@selector(cancelOperation:),NO);
    cancel.keyEquivalent=@"\e"; cancel.frame=NSMakeRect(w-228,14,96,33);
    NSButton *go=BLActionButton([book.format isEqual:@"print"] ? @"Print…" : @"Save…",self,@selector(commit:),YES);
    go.frame=NSMakeRect(w-122,14,104,33); go.keyEquivalent=@"\r";
    for (NSView *v in @[self.pages,self.summary,self.range,apply,cancel,go]) [self.contentView addSubview:v];
    [self applyRange:nil];
    self.initialFirstResponder=self.pages;
    return self;
}
@end
