- (void)reviewExport:(NSString *)format proceed:(void (^)(void))proceed {
    if (!self.inEntry || self.window.attachedSheet) return;
    NSArray *sections=nil;
    NSString *texJSON=nil;
    if (self.isTeX && [format isEqual:@"pdf"] && !self.tex.currentExportPDF) {
        BLMessage(self.window,@"Compile the full project first",@"Choose Compile to update the PDF, then review it again.");
        return;
    }
    if (self.isTeX) texJSON=[format isEqual:@"pdf"] ? nil : self.tex.serializedProject;
    else if (self.isBook) sections=self.book.sections;
    else sections=@[@{@"text":self.writing.textStorage,@"uid":@"body",@"title":self.exportName}];
    uint64_t identity=self.editingID;
    BLReviewExport(self.window,format,sections,self.discussionPanel.encoded,texJSON,self.isTeX && [format isEqual:@"pdf"] ? self.tex.renderedPDF : nil,
        ^(NSString *scope,NSRange range){
            if (identity!=self.editingID) return;
            if (self.isTeX && [self.tex.sourceOrder indexOfObject:scope]==NSNotFound) {
                [self.tex openPath:scope]; return;
            }
            if (!self.discussionPanel.navigate || !self.discussionPanel.navigate(scope)) return;
            NSTextView *text=self.discussionSource;
            if (!text || range.location>text.string.length || range.length>text.string.length-range.location) return;
            [self.window makeFirstResponder:text]; text.selectedRange=range;
            [text scrollRangeToVisible:range];
            if (range.length) [text showFindIndicatorForRange:range];
        },proceed);
}
- (void)inspectFinderCopy:(NSMenuItem *)choice {
    [self reviewExport:choice.representedObject proceed:nil];
}
- (NSMenu *)finderCopyReports {
    NSMenu *menu=[NSMenu new];
    NSArray *options=self.isTeX ? @[@[@"Main source",@"tex-main"],@[@"Compiled PDF",@"pdf"]] :
        self.isBook ? @[@[@"Manuscript project",@"manuscript"],@[@"Plain text",@"txt"]] :
                      @[@[@"Rich text with images",@"rtfd"],@[@"Plain text",@"txt"]];
    for (NSArray *pair in options) {
        NSMenuItem *choice=[menu addItemWithTitle:pair[0] action:@selector(inspectFinderCopy:) keyEquivalent:@""];
        choice.target=self; choice.representedObject=pair[1];
    }
    return menu;
}
- (void)inspectExport:(id)sender {
    (void)sender;
    [self reviewExport:self.isTeX ? @"tex-project" : @"all" proceed:nil];
}
- (void)printBooklet:(id)sender {
    (void)sender;
    if (self.isBook) {
        BLPublishBooklet(self.window,self.exportName,self.book.sections);
        return;
    }
    if (self.isTeX) {
        if (!self.tex.currentPrintPDF) { BLMessage(self.window,@"Compile before printing",@"Recompile this project to print the current text."); return; }
        BLPrintBooklet(self.window,self.exportName,self.tex.renderedPDF); return;
    }
    NSPrintInfo *info=[NSPrintInfo.sharedPrintInfo copy];
    NSView *pages=[self.writing printViewWithInfo:info];
    NSURL *file=[NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"pdf"]]];
    info.jobDisposition=NSPrintSaveJob;
    info.dictionary[NSPrintJobSavingURL]=file;
    NSPrintOperation *operation=[NSPrintOperation printOperationWithView:pages printInfo:info];
    operation.showsPrintPanel=NO; operation.showsProgressPanel=NO;
    NSData *output=nil;
    @try {
        if ([operation runOperation]) output=[NSData dataWithContentsOfURL:file];
    } @finally {
        [NSFileManager.defaultManager removeItemAtURL:file error:NULL];
    }
    BLPrintBooklet(self.window,self.exportName,output);
}
