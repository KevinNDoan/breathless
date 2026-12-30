// Intercept sheets so this fixture can run without presenting a real window.
@interface BLPageFixtureWindow : NSWindow
@property (nonatomic,strong) NSWindow *testSheet;
@end
@implementation BLPageFixtureWindow
- (void)beginSheet:(NSWindow *)sheet completionHandler:(void (^)(NSModalResponse))handler {
    (void)handler;
    self.testSheet=sheet;
}
@end

static void pageAction(NSMenu *menu, NSString *name) {
    NSInteger index=[menu indexOfItemWithTitle:name];
    check(index>=0 && [menu itemAtIndex:index].enabled,name);
    [menu performActionForItemAtIndex:index];
}
static void clickMargin(BLWritingView *view, CGFloat y) {
    NSPoint location=[view convertPoint:NSMakePoint(NSMidX(view.bounds),y) toView:nil];
    [view mouseDown:[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:location modifierFlags:0
        timestamp:0 windowNumber:view.window.windowNumber context:nil eventNumber:1 clickCount:2 pressure:1]];
}
static NSString *pageOutput(NSView *print,NSUInteger page) {
    NSData *pdf=[print dataWithPDFInsideRect:[print rectForPage:page]];
    PDFDocument *doc=[[PDFDocument alloc] initWithData:pdf];
    check(doc.pageCount==1 && [doc pageAtIndex:0].string.length,@"Readable PDF page");
    return [doc pageAtIndex:0].string;
}
static void checkPageElements(BLWritingView *v,BLFormatBar *bar) {
    [v fitDocumentToSize:NSMakeSize(800,450)];
    // Insert from page two, reformat and reopen the document. A lost field
    // identifier used to turn the shared template into a literal "2".
    [v loadBody:@"One\fTwo" archive:@""];
    [v editPageElement:YES page:2];
    pageAction(v.pageNumberMenu,@"Total Number of Pages");
    check([v.pageElementEditor.string isEqual:@"2"],@"Explicit total includes both sheets");
    pageAction(v.pageNumberMenu,@"Bottom right");
    [v.pageElementEditor selectAll:nil];
    [bar run:@"clear"];
    [v endPageElementEditing];
    [v editPageElement:NO page:2];
    [v.pageElementEditor insertText:@"2" replacementRange:NSMakeRange(0,0)];
    NSButton *numberButton=[[v valueForKey:@"pageStrip"] valueForKey:@"number"];
    check(numberButton && !numberButton.hidden,@"Direct page number button in a header");
    [numberButton performClick:nil];
    check([v.pageElementEditor.string isEqual:@"2"],@"Replace a stale literal instead of appending another digit");
    pageAction(v.pageNumberMenu,@"Page Number at Cursor");
    check([v.pageElementEditor.string isEqual:@"2"],@"Inserting twice does not duplicate an existing standalone number");
    v.pageElementEditor.selectedRange=NSMakeRange(1,0);
    [v.pageElementEditor copyStyle:nil];
    [v.pageElementEditor selectAll:nil];
    [v.pageElementEditor pasteStyle:nil];
    [v endPageElementEditing];
    NSString *numbered=[v encodedDocument:NULL];
    check([v loadBody:v.string archive:numbered],@"Reopen both running numbers");
    for (NSUInteger p=1;p<=2;p++) {
        for (int f=0;f<2;f++) {
            [v editPageElement:f page:p];
            check([v.pageElementEditor.string isEqual:@(p).stringValue],@"Current sheet number survives formatting in the header and footer");
            [v endPageElementEditing];
        }
        NSView *pdf=[v printViewWithInfo:NSPrintInfo.sharedPrintInfo.copy];
        NSString *printed=pageOutput(pdf,p);
        check([printed hasPrefix:@(p).stringValue] && [printed hasSuffix:@(p).stringValue],
              @"Print the sheet number at both edges, not the number of sheets");
    }
    [v loadBody:@"One\fTwo" archive:@""];
    [v editPageElement:YES page:2];
    [v.pageElementEditor insertText:@"\t" replacementRange:NSMakeRange(0,0)];
    pageAction(v.pageNumberMenu,@"Total Number of Pages");
    [v endPageElementEditing];
    numbered=[v encodedDocument:NULL];
    check([v loadBody:v.string archive:numbered],@"Reopen a document containing a standalone page total");
    [v editPageElement:YES page:1];
    check([v.pageElementEditor.string isEqual:@"\t2"],@"Existing total remains a total until corrected");
    [[[v valueForKey:@"pageStrip"] valueForKey:@"number"] performClick:nil];
    check([v.pageElementEditor.string isEqual:@"\t1"],@"One-click repair preserves the alignment tab");
    [v editPageElement:YES page:2];
    check([v.pageElementEditor.string isEqual:@"\t2"],@"Corrected footer advances on the second sheet");
    [v endPageElementEditing];
    NSString *body=@"Opening lines\fMidway through\fAt the end";
    [v loadBody:body archive:@""];
    NSMenu *pages=[bar.insertMenu itemWithTitle:@"Page Elements"].submenu;
    check(pages && [bar.formatMenu itemWithTitle:@"Headers & Footers"],@"Page element menu routes");
    clickMargin(v,39);
    BLWritingView *header=v.pageElementEditor;
    check(header && v.window.firstResponder==header,@"Double-click a header");
    [header insertText:@"Pacific notes" replacementRange:NSMakeRange(0,0)];
    [header selectAll:nil];
    [bar run:@"italic"];
    check(fontAt(header,1).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic,@"Toolbar targets header");
    [v endPageElementEditing];
    check([v.string isEqual:body],@"Header never enters the draft");
    clickMargin(v,784);
    BLWritingView *footer=v.pageElementEditor;
    check(footer && footer!=header && v.window.firstResponder==footer,@"Double-click a footer");
    pageAction(v.pageNumberMenu,@"Page X of Y");
    check([footer.string isEqual:@"Page 1 of 3"],@"Dynamic page counter");
    [v endPageElementEditing];
    [v editPageElement:YES page:2];
    check([v.pageElementEditor.string isEqual:@"Page 2 of 3"],@"Field evaluates per page");
    [v endPageElementEditing];
    pageAction(pages,@"Different First Page");
    [v editPageElement:NO page:1];
    check(v.pageElementEditor && !v.pageElementEditor.string.length,@"Separate blank first header");
    [v.pageElementEditor insertText:@"Cover" replacementRange:NSMakeRange(0,0)];
    [v endPageElementEditing];
    pageAction(v.pageElementsMenu,@"Different Odd and Even Pages");
    [v editPageElement:NO page:2];
    [v.pageElementEditor insertText:@"Even pages" replacementRange:NSMakeRange(0,0)];
    [v endPageElementEditing];
    [v editPageElement:YES page:2];
    pageAction(v.pageNumberMenu,@"Bottom right");
    check([v.pageElementEditor.string isEqual:@"2"],@"Bottom-right page number");
    [v endPageElementEditing];
    NSString *saved=[v encodedDocument:NULL];
    check(saved.length && [v loadBody:v.string archive:saved],@"Page elements reopen");
    [v editPageElement:NO page:3];
    check([v.pageElementEditor.string isEqual:@"Pacific notes"] &&
        (fontAt(v.pageElementEditor,1).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic),@"Running rich header survives");
    [v endPageElementEditing];
    NSPrintInfo *info=[NSPrintInfo.sharedPrintInfo copy];
    NSView *print=[v printViewWithInfo:info];
    NSRange pagesOut;
    check([print knowsPageRange:&pagesOut] && pagesOut.length==3 && NSWidth([print rectForPage:1])==612 &&
          NSHeight([print rectForPage:1])==792 && info.topMargin==0,@"Full sheet output");
    NSString *one=pageOutput(print,1),*two=pageOutput(print,2),*three=pageOutput(print,3);
    check([one containsString:@"Cover"] && [one containsString:@"Opening lines"] && ![one containsString:@"Page 1"],@"First-page PDF output");
    check([two containsString:@"Even pages"] && [two containsString:@"Midway through"] && [two containsString:@"2"],@"Even PDF page");
    check([three containsString:@"Pacific notes"] && [three containsString:@"Page 3 of 3"] && [three containsString:@"At the end"],@"Last PDF page");
    [v choosePaper:@"Pageless"];
    check(![bar.insertMenu itemWithTitle:@"Page Elements"].enabled,@"Hide running elements in pageless");
    [v choosePaper:@"Letter"];
    [v editPageElement:NO page:2];
    check([v.pageElementEditor.string isEqual:@"Even pages"],@"Switching layouts retains page elements");
    [v endPageElementEditing];
    pageAction(v.pageNumberMenu,@"Remove Page Numbers");
    [v editPageElement:YES page:3];
    check(!v.pageElementEditor.string.length,@"Remove running page numbers");
    [v endPageElementEditing];
    [v loadBody:@"" archive:@""];
    pageAction(v.pageElementsMenu,@"Header");
    [v.pageElementEditor insertText:@"Only a header" replacementRange:NSMakeRange(0,0)];
    [v endPageElementEditing];
    saved=[v encodedDocument:NULL];
    check(saved.length && [v loadBody:@"" archive:saved],@"Save empty body with a header");
    [v editPageElement:NO page:1];
    check([v.pageElementEditor.string isEqual:@"Only a header"],@"Restore an empty document with a header");
    [v endPageElementEditing];
    [v.undoManager removeAllActions];
    [v.undoManager beginUndoGrouping];
    pageAction(v.pageElementsMenu,@"Remove Header");
    [v.undoManager endUndoGrouping];
    [v.undoManager undo];
    [v editPageElement:NO page:1];
    check([v.pageElementEditor.string isEqual:@"Only a header"],@"Undo removing header");
    [v endPageElementEditing];
    [v loadBody:@"Part onePart two" archive:@""];
    [v editPageElement:NO page:1];
    [v.pageElementEditor insertText:@"First part" replacementRange:NSMakeRange(0,0)];
    [v endPageElementEditing];
    v.selectedRange=NSMakeRange(8,0);
    pageAction(v.pageElementsMenu,@"Section Break (Next Page)");
    [v editPageElement:NO page:2];
    check([v.pageElementEditor.string isEqual:@"First part"],@"New section inherits running header");
    pageAction(v.pageElementsMenu,@"Link to Previous");
    [v.pageElementEditor insertText:@"Second part" replacementRange:NSMakeRange(0,v.pageElementEditor.string.length)];
    [v endPageElementEditing];
    saved=[v encodedDocument:NULL];
    check([v loadBody:v.string archive:saved],@"Reopen independent sections");
    [v editPageElement:NO page:1];
    check([v.pageElementEditor.string isEqual:@"First part"],@"First section retained");
    [v editPageElement:NO page:2];
    check([v.pageElementEditor.string isEqual:@"Second part"],@"Second section retained");
    NSString *scope=v.pageDiscussionScope;
    [v endPageElementEditing];
    check(!v.pageDiscussionScope && [scope hasPrefix:@"header:"] && [v openPageDiscussionScope:scope] &&
          [v.pageElementEditor.string isEqual:@"Second part"],@"Open the exact section for a header comment");
    [v endPageElementEditing];
    [v loadBody:@"Sheets: \fNext" archive:@""];
    v.selectedRange=NSMakeRange(8,0);
    pageAction(v.pageNumberMenu,@"Total Number of Pages");
    saved=[v encodedDocument:NULL];
    check([v loadBody:v.string archive:saved],@"Body count reopens");
    print=[v printViewWithInfo:info];
    NSString *bodyCount=pageOutput(print,1);
    check([bodyCount containsString:@"Sheets"] && [bodyCount containsString:@"2"],@"Total page count in the body");
    [v loadBody:body archive:@""];
    pageAction(v.pageNumberMenu,@"More Options…");
    NSView *panel=((BLPageFixtureWindow *)v.window).testSheet.contentView;
    check(panel!=nil,@"Number options sheet");
    NSButton *first=[panel valueForKey:@"first"];
    first.state=NSControlStateValueOff;
    NSTextField *start=[panel valueForKey:@"start"];
    start.stringValue=@"7";
    NSButton *apply=nil;
    for (NSButton *button in panel.subviews) if ([button isKindOfClass:NSButton.class] && [button.title isEqual:@"Apply"]) apply=button;
    check(apply!=nil,@"Number options apply action");
    [apply performClick:nil];
    ((BLPageFixtureWindow *)v.window).testSheet=nil;
    [v endPageElementEditing];
    print=[v printViewWithInfo:info];
    check(![pageOutput(print,1) containsString:@"7"] && [pageOutput(print,2) containsString:@"8"],@"Start at seven, omit first page");
    [v editPageElement:YES page:1];
    [v.pageElementEditor insertText:@" · Draft" replacementRange:NSMakeRange(v.pageElementEditor.string.length,0)];
    [v endPageElementEditing];
    [v editPageElement:YES page:3];
    check([v.pageElementEditor.string isEqual:@"9 · Draft"],@"Typing directly after a field keeps the added text");
    [v endPageElementEditing];
    [v loadBody:body archive:@""];
    [v editPageElement:NO page:1];
    [v.pageElementEditor insertText:@"Three lines\nwith plenty of room\nabove the body" replacementRange:NSMakeRange(0,0)];
    check(v.paperMargins.top>54 && NSMaxY(v.pageElementEditor.frame)<=v.textContainerOrigin.y,@"Multiline header grows the margin");
    [v endPageElementEditing];
    [v loadBody:@"" archive:@""];
}
