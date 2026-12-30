#import "../native/equation.m"
#import <PDFKit/PDFKit.h>

static void check(BOOL ok, NSString *what) {
    if (ok) return;
    fprintf(stderr,"Equation check failed. %s\n",what.UTF8String);
    exit(1);
}

int main(void) {
    @autoreleasepool {
        [BLApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSString *source = @"\\frac{1}{\\sqrt{x^2+1}}";
        BLEquationPanel *sheet = [[BLEquationPanel alloc] initWithWidth:432 source:source];
        BLEquationPanel *test=[[BLEquationPanel alloc] initWithWidth:432 source:nil];
        [test makeFirstResponder:test.input];
        NSMenuItem *entry=[NSMenuItem new];
        entry.representedObject=@"\\frac{«x»}{«y»}";
        [test insertFragment:entry];
        NSTextView *field=(NSTextView *)test.input.currentEditor;
        check([field.string isEqual:@"\\frac{x}{y}"] && NSEqualRanges(field.selectedRange,NSMakeRange(6,1)),@"Fragment selects numerator");
        [field insertText:@"2x" replacementRange:field.selectedRange];
        check([test control:test.input textView:field doCommandBySelector:@selector(insertTab:)] &&
             [[field.string substringWithRange:field.selectedRange] isEqual:@"y"],@"Tab follows edited numerator to denominator");
        [NSObject cancelPreviousPerformRequestsWithTarget:test];
        [sheet render];
        NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:25];
        while (!sheet.result && !sheet.status.toolTip && deadline.timeIntervalSinceNow > 0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.04]];
        check(sheet.result.length > 128 && sheet.insert.enabled,sheet.status.toolTip ?: @"Compile formula");
        PDFDocument *pdf = [[PDFDocument alloc] initWithData:sheet.result];
        NSRect box = [[pdf pageAtIndex:0] boundsForBox:kPDFDisplayBoxMediaBox];
        check(pdf.pageCount==1 && box.size.width>15 && box.size.width<150 && box.size.height<120,@"Cropped vector output");
        NSWindow *window = [[BLCommandWindow alloc] initWithContentRect:NSMakeRect(0,0,780,400)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLWritingView *editor = [[BLWritingView alloc] initWithFrame:window.contentView.bounds];
        editor.entryUndoManager = NSUndoManager.new;
        editor.importsGraphics = editor.richText = editor.allowsUndo = YES;
        (void)editor.layoutManager;
        window.contentView = editor;
        [editor loadBody:@"Result   " archive:@""];
        editor.selectedRange = NSMakeRange(9,0);
        check([editor insertEquation:sheet.result source:source],@"Insert");
        editor.selectedRange = NSMakeRange(9,1);
        [editor setImageWidth:120];
        NSString *archive = [editor encodedDocument:NULL];
        check([editor loadBody:editor.string archive:archive],@"Reopen the equation");
        editor.selectedRange = NSMakeRange(9,1);
        check([editor.currentAttributes[@"BLEquation"] isEqual:source],@"Source persisted");
        NSTextAttachment *attachment = editor.currentAttributes[NSAttachmentAttributeName];
        check(attachment.attachmentCell.cellSize.width==120,@"Preserve resized formula");
        check([editor insertEquation:sheet.result source:@"x"],@"Replace equation in place");
        check(editor.string.length==10,@"Replace without appending");
        puts("Equation preview, vector output, insertion, resize, save, reopen and update passed.");
    }
    return 0;
}
