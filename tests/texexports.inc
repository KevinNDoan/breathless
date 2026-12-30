// Exercise the public actions, providing only the destination in headless tests.
@interface BLExportFixture : BLTeXEditor
@property (strong) NSURL *destination;
@property (copy) NSString *failure;
@property BOOL cancel;
@property NSUInteger prompts;
@property BOOL live;
@end
@implementation BLExportFixture
- (void)showError:(NSString *)reason { self.failure=reason; }
- (void)chooseExport:(NSString *)name type:(UTType *)type message:(NSString *)message save:(void (^)(NSURL *))save {
    self.prompts++;
    check(name.length && message.length,@"Descriptive destination prompt");
    if (self.live) { [super chooseExport:name type:type message:message save:save]; return; }
    if (!self.cancel) save([type isEqual:UTTypeFolder] ? self.destination : [self.destination URLByAppendingPathComponent:name]);
}
- (void)presentExportPanel:(NSSavePanel *)panel completion:(void (^)(NSModalResponse))completion {
    panel.directoryURL=self.destination;
    [super presentExportPanel:panel completion:completion];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if ([panel.directoryURL.URLByResolvingSymlinksInPath.path isEqual:self.destination.URLByResolvingSymlinksInPath.path] &&
            [panel.nameFieldStringValue isEqual:@"Live export.zip"]) {
            NSEvent *enter=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:panel.windowNumber context:nil
                characters:@"\r" charactersIgnoringModifiers:@"\r" isARepeat:NO keyCode:36];
            [panel sendEvent:enter];
        } else [panel cancel:nil];
    });
}
@end
static void checkExportActions(NSURL *destination,BOOL compile) {
    NSWindow *window=[[BLCommandWindow alloc] initWithContentRect:NSMakeRect(0,0,1120,620) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    BLExportFixture *e=[[BLExportFixture alloc] initWithFrame:window.contentView.bounds];
    window.contentView=e;
    e.destination=destination; e.projectName=@"Paper";
    NSString *main=@"\\documentclass{article}\n\\begin{document}\n\\input{parts/first}\n\\end{document}\n";
    NSString *child=[@"% first\n" stringByPaddingToLength:5000 withString:@"% notes\n" startingAtIndex:0];
    child=[child stringByAppendingString:@"\nThe first draft.\n"];
    BLFiles *files=@{@"main.tex":utf8(main),@"parts/first.tex":utf8(child),@"media/figure.png":[NSData dataWithBytes:"\x89PNG\0X" length:6]};
    NSString *archive=packProject(files,@"main.tex",@"Automatic");
    [e loadProject:archive body:@""]; [e layoutSubtreeIfNeeded];
    e.source.selectedRange=NSMakeRange(8,4);
    [e openPath:@"parts/first.tex"]; settle(e);
    e.source.selectedRange=NSMakeRange(2714,5);
    [e.source scrollPoint:NSMakePoint(0,2600)]; settle(e);
    NSPoint origin=e.sourceScroll.contentView.bounds.origin;
    NSDictionary *state=e.workspaceState;
    check(origin.y>500 && [NSJSONSerialization isValidJSONObject:state],@"Serializable, scrolled project");
    [e loadProject:archive body:@""]; [e restoreWorkspace:state]; settle(e);
    check([e.active isEqual:@"parts/first.tex"] && NSEqualRanges(e.source.selectedRange,NSMakeRange(2714,5)) &&
        nearOrigin(e.sourceScroll,origin),@"Project restores the active file, caret and scroll position");
    [e openPath:@"main.tex"];
    check(NSEqualRanges(e.source.selectedRange,NSMakeRange(8,4)),@"Second file keeps its own selection");
    [e openPath:@"parts/first.tex"]; settle(e);
    check(nearOrigin(e.sourceScroll,origin),@"Second file keeps its own scroll offset");
    if ([NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_SAVE_PANEL"] boolValue]) {
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching]; [window center]; [window makeKeyAndOrderFront:nil];
        e.live=YES; e.projectName=@"Live export";
        [e exportZIP:nil];
        NSURL *out=[destination URLByAppendingPathComponent:@"Live export.zip"];
        NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:9];
        while (![NSFileManager.defaultManager fileExistsAtPath:out.path] && deadline.timeIntervalSinceNow>0) settle(e);
        check([readZip(out,NULL) isEqual:files],@"System save panel produces readable ZIP");
        [window orderOut:nil]; e.live=NO; e.projectName=@"Paper";
        NSLog(@"Real macOS save sheet exported project ZIP.");
    }
    [e exportZIP:nil]; [e exportProject:nil]; [e exportProject:nil];
    NSURL *folder=[destination URLByAppendingPathComponent:@"Paper" isDirectory:YES];
    NSURL *other=[destination URLByAppendingPathComponent:@"Paper 2" isDirectory:YES];
    NSURL *zip=[destination URLByAppendingPathComponent:@"Paper.zip"];
    check([readZip(zip,NULL) isEqual:files] && [readFiles(folder,NULL) isEqual:files] && [readFiles(other,NULL) isEqual:files],@"Project ZIP and folder preserve every byte and avoid collisions");
    check(!writeSourceFolder(files,folder,NULL) && [readFiles(folder,NULL) isEqual:files],@"Existing folder preserved on conflicting commit");
    check(!writeSourceFolder(@{@"../test.tex":utf8(@"no")},other,NULL),@"Unsafe member rejected");
    NSMenuItem *file=[NSMenuItem new]; file.representedObject=@"parts/first.tex";
    [e exportFile:file];
    check([[NSData dataWithContentsOfURL:[destination URLByAppendingPathComponent:@"first.tex"]] isEqual:files[@"parts/first.tex"]],@"Export single source");
    e.cancel=YES; e.projectName=@"Cancelled"; [e exportZIP:nil]; e.cancel=NO;
    check(![NSFileManager.defaultManager fileExistsAtPath:[destination URLByAppendingPathComponent:@"Cancelled.zip"].path],@"Cancel does not write");
    e.destination=zip; [e exportZIP:nil];
    check(e.failure.length && [readZip(zip,NULL) isEqual:files],@"Failed export reports an error without replacing existing data");
    e.failure=nil; e.destination=destination; e.projectName=@"Paper";
    if (compile) {
        [e openProject]; [e exportPDF:nil]; finishBuild(e);
        NSURL *fileURL=[destination URLByAppendingPathComponent:@"Paper.pdf"];
        PDFDocument *pdf=[[PDFDocument alloc] initWithURL:fileURL];
        check(pdf.pageCount==1 && [pdf.string containsString:@"first draft"],e.log.string);
        NSRange old=[e.source.string rangeOfString:@"first draft"];
        check(old.location!=NSNotFound,@"Export keeps the included file active");
        [e.source insertText:@"second" replacementRange:NSMakeRange(old.location,5)];
        check(!e.currentExportPDF,@"Edited source requires new PDF");
        NSUInteger before=e.prompts;
        [e exportPDF:nil];
        NSPanel *otherSheet=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,310,100) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        [window beginSheet:otherSheet completionHandler:nil];
        finishBuild(e);
        check(e.pendingPDFExport && e.prompts==before,@"Wait for an unrelated sheet before presenting a PDF export");
        [window endSheet:otherSheet];
        NSDate *until=[NSDate dateWithTimeIntervalSinceNow:2];
        while (e.pendingPDFExport && until.timeIntervalSinceNow>0) settle(e);
        check(e.prompts==before+1,@"Finishing a sheet resumes the export exactly once");
        pdf=[[PDFDocument alloc] initWithURL:fileURL];
        check(pdf.pageCount==1 && [pdf.string containsString:@"second draft"] && !e.pendingPDFExport,@"Stale preview recompiles and resumes PDF export");
        NSUInteger count=e.prompts;
        [e loadProject:@"" body:@"\\documentclass{article}\n\\begin{document}\n\\undefinedcommand\n\\end{document}"];
        [e exportPDF:nil]; finishBuild(e);
        check(e.showLogs && e.issues.count && !e.pendingPDFExport && count==e.prompts && [[[PDFDocument alloc] initWithURL:fileURL].string containsString:@"second draft"],@"A failed build never writes an older PDF");
        [e exportPDF:nil]; [e stop];
        check(!e.pendingPDFExport,@"Stop cancels pending export");
        NSLog(@"Verified PDF content after initial build, edits, build failure and cancellation.");
    }
    NSLog(@"TeX project positions, folder, ZIP and source export checks passed.");
}
