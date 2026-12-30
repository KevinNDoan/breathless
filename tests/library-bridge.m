// Run through scripts/test-library-bridge.sh. All actions here cross the
// shipping Objective-C / Rust bridge with a fresh, isolated data directory.
#import "../native/app.m"

extern void *qa_context(void);
extern void qa_end(void *);
@interface BLAuditApplication: BLApplication
@property (weak) NSWindow *testWindow;
@end
@implementation BLAuditApplication
- (NSWindow *)keyWindow { return self.testWindow ?: super.keyWindow; }
@end
static int failures=0;
static void expect(BOOL ok, NSString *label) {
    printf("%s %s\n", ok?"PASS":"FAIL",label.UTF8String);fflush(stdout);if (!ok) failures++;
}
static NSDictionary *state(void) {
    NSString *folder=NSProcessInfo.processInfo.environment[@"BREATHLESS_DATA_DIR"];
    NSData *data=[NSData dataWithContentsOfFile:[folder stringByAppendingPathComponent:@"journal.json"]];
    return [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL];
}
static void key(BLController *c,BOOL redo) {
    NSEventModifierFlags flags=NSEventModifierFlagCommand|(redo ? NSEventModifierFlagShift : 0);
    [c handleShortcut:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags timestamp:1 windowNumber:c.window.windowNumber context:nil characters:@"z" charactersIgnoringModifiers:@"z" isARepeat:NO keyCode:6]];
}
static BOOL commandKey(BLController *c,NSString *characters,unsigned short code) {
    NSEvent *event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:NSEventModifierFlagCommand
        timestamp:1 windowNumber:c.window.windowNumber context:nil characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:code];
    return [c handleShortcut:event];
}

static void checkSettings(BLController *c) {
    NSMenu *appMenu=[NSApp.mainMenu itemWithTitle:@"breathless"].submenu;
    NSMenuItem *settings=[appMenu itemWithTitle:@"Settings…"];
    expect(settings.target==c && [settings.keyEquivalent isEqual:@","],@"Settings is available from the macOS app menu");
    expect(commandKey(c,@",",43) && c.settingsPanel!=nil,@"Command-comma opens Settings");
    NSDictionary *report=[c libraryQuery:@{@"action":@"storage"}];
    unsigned long long bytes=[NSFileManager.defaultManager attributesOfItemAtPath:report[@"path"] error:NULL].fileSize;
    NSString *expected=[NSByteCountFormatter stringFromByteCount:bytes countStyle:NSByteCountFormatterCountStyleFile];
    NSMutableArray *details=[NSMutableArray array];
    NSSwitch *resume=nil;
    NSButton *reveal=nil;
    for (NSView *card in c.settingsPanel.contentView.subviews) for (NSView *view in card.subviews) {
        if ([view isKindOfClass:NSTextField.class]) [details addObject:[(NSTextField *)view stringValue]];
        if ([view isKindOfClass:NSSwitch.class]) resume=(NSSwitch *)view;
        if ([view isKindOfClass:NSButton.class] && [[(NSButton *)view title] isEqual:@"Show in Finder"]) reveal=(NSButton *)view;
        expect(NSContainsRect(card.bounds,view.frame),@"Settings controls fit their cards");
    }
    expect(bytes>0 && [report[@"disk"] unsignedLongLongValue]==bytes && [details containsObject:expected],
           @"Settings reports the actual bytes of the disposable library");
    expect(reveal.enabled && reveal.action==@selector(revealLibraryInFinder:) && c.settingsInterfaceSize.target==c,
           @"The Finder and interface size controls are bound to their actions");
    resume.state=NSControlStateValueOn;
    expect(resume.enabled && [NSApp sendAction:resume.action to:resume.target from:resume] && [c.libraryPreferences[@"resume"] boolValue],
           @"Changing the launch preference updates the library settings");
    NSPanel *panel=c.settingsPanel;
    [panel close];
    [c showSettings:nil];
    expect(c.settingsPanel==panel,@"Reopening Settings reuses the same window");
    [panel close];
    [c.window makeFirstResponder:c.browser.table];
}

int main(void) {
    @autoreleasepool {
        BLAuditApplication *app=[BLAuditApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyProhibited];
        BLController *c=[BLController new];
        c.context=qa_context();
        [c buildWindow];app.testWindow=c.window;
        [c.window.contentView layoutSubtreeIfNeeded];[c.window makeFirstResponder:c.browser.table];
        expect([c.libraryDirectory containsString:@"/target/library-bridge."],@"Only disposable storage is in use");
        expect(c.browser.rows.count==1 && c.browser.table.numberOfRows==3 &&
               [c.browser.folderPaths isEqual:@[@"Book",@"Book/Part 1",@"Research"]],@"Older data loads with root files and the immediate folders");
        expect(!c.libraryPreferences[@"searches"] && !c.libraryPreferences[@"recent"],@"Old saved searches and recent queries leave memory at launch");
        [c.browser submitSearch:@"legacy-private"];
        expect(c.browser.rows.count==0,@"Legacy tag no longer matches query");
        [c.browser submitSearch:@""];
        [c.browser submitSearch:@"survives"];
        expect(c.browser.rows.count==1 && c.browser.rows.firstObject.entryID==1,@"Global search reaches into subfolders");
        [c openLibraryFolder:@"Book"];
        expect(c.browser.table.numberOfRows==1 && !c.browser.rows.count,@"A folder shows direct children without flattening its documents");
        [c.browser selectFolder:@"Book/Part 1"];
        expect(commandKey(c,[NSString stringWithFormat:@"%C",(unichar)NSDownArrowFunctionKey],125) && [c.browser.folderPath isEqual:@"Book/Part 1"],
               @"Command-Down opens a folder from the file list");
        expect(commandKey(c,[NSString stringWithFormat:@"%C",(unichar)NSUpArrowFunctionKey],126) &&
               [c.browser.folderPath isEqual:@"Book"] && [c.browser.selectedFolderPath isEqual:@"Book/Part 1"],@"Command-Up selects the prior folder in its parent");
        [c.backButton performClick:nil];
        expect([c.browser.folderPath isEqual:@"Book/Part 1"],@"Back returns to the previously opened folder");
        [c.forwardButton performClick:nil];
        expect([c.browser.folderPath isEqual:@"Book"],@"Forward revisits a folder without opening a document");
        [c openLibraryFolder:@"Book/Part 1"];
        [c.window makeFirstResponder:c.browser.table];
        [c.browser restoreSelection:@[@1] origin:NSZeroPoint];
        [c send:BLSelect entry:1 value:nil];
        NSMenu *file=c.libraryFileMenu;
        expect([file itemWithTitle:@"New Folder…"] && [file itemWithTitle:@"Move to Folder"].submenu.numberOfItems>2,@"File menu contains create and move folder commands");
        expect(![[file itemWithTitle:@"New"].submenu itemWithTitle:@"New Folder…"] &&
               ![[file itemWithTitle:@"Library"].submenu itemWithTitle:@"Pin to top"] &&
               ![[file itemWithTitle:@"Library"].submenu itemWithTitle:@"Move to Folder"],
               @"The File menu does not repeat visible commands in its submenus");
        NSMenuItem *pin=[file itemWithTitle:@"Pin to top"];
        expect(pin && [NSApp sendAction:pin.action to:pin.target from:pin],@"Dispatch Pin to top via menu");
        expect([state()[@"entries"][0][@"pin"] isEqual:@1] && c.libraryUndo.canUndo,@"Rust persisted pin and registered undo");
        key(c,NO);
        expect(!state()[@"entries"][0][@"pin"] && c.libraryUndo.canRedo,@"Cmd-Z persisted unpin");
        key(c,YES);
        expect([state()[@"entries"][0][@"pin"] isEqual:@1],@"Shift-Cmd-Z persisted pin");
        NSMenuItem *undo=c.standardEditMenu.itemArray.firstObject;
        expect([NSApp sendAction:undo.action to:undo.target from:undo] && !state()[@"entries"][0][@"pin"],@"Edit menu routes undo to Finder");
        [c send:BLToggleFavorite entry:1 value:nil];
        expect([state()[@"entries"][0][@"favorite"] boolValue],@"Favorite persisted");
        key(c,NO);
        expect(![state()[@"entries"][0][@"favorite"] boolValue],@"Favorite undo persisted");
        [c send:BLRename entry:1 value:@"Renamed"];
        expect([state()[@"entries"][0][@"title"] isEqual:@"Renamed"],@"Finder rename persisted");
        key(c,NO);
        expect([state()[@"entries"][0][@"title"] isEqual:@"Chapter"],@"Rename undo");
        expect([c libraryEdit:@{@"action":@"createFolder",@"value":@"Drafts"}] && [c.libraryFolders containsObject:@"Drafts"],@"Empty folder appears on callback");
        [c openLibraryFolder:@"Drafts"];
        expect(!c.browser.rows.count,@"New empty folder is empty");
        [c openLibraryFolder:@""];
        expect([c moveLibraryItems:@[@1,@2] toFolder:@"Drafts"],@"Bulk move selected files to folder");
        expect([state()[@"entries"][0][@"folder"] isEqual:@"Drafts"] && [state()[@"entries"][1][@"folder"] isEqual:@"Drafts"],@"Both document locations persisted");
        key(c,NO);
        expect([state()[@"entries"][0][@"folder"] isEqual:@"Book/Part 1"] && !state()[@"entries"][1][@"folder"],@"Undo restores both original locations");
        expect([c moveLibraryFolder:@"Book" toFolder:@"Drafts"],@"Move nested folders");
        expect([state()[@"entries"][0][@"folder"] isEqual:@"Drafts/Book/Part 1"] &&
             [c.libraryPreferences[@"folders"][@"Drafts/Book/Part 1"][@"note"] isEqual:@"Some note"],@"Nested paths and private notes move in sync");
        key(c,NO);
        expect([state()[@"entries"][0][@"folder"] isEqual:@"Book/Part 1"] && [c.libraryPreferences[@"folders"][@"Book/Part 1"][@"note"] isEqual:@"Some note"],@"Undo restores nested paths and notes");
        [c openLibraryFolder:@"Book/Part 1"];
        expect(c.browser.rows.count==1 && [c.browser.selectedIDs containsObject:@1],@"Folder auto-selects first visible item");
        [c send:BLMoveToTrash entry:1 value:nil];
        expect([state()[@"entries"][0][@"trashed_at"] unsignedLongLongValue]>0 && c.trashedSelection!=nil,@"Move to Trash persisted");
        [c undoTrash:nil];
        expect([state()[@"entries"][0][@"trashed_at"] isEqual:NSNull.null] && [c.browser.selectedIDs containsObject:@1],@"Undo toast restores document and selection");
        NSMenu *folderMenu=[c menuForLibraryFolder:@"Drafts"];
        NSMenuItem *newFolder=[folderMenu itemWithTitle:@"New Folder…"];
        expect(newFolder && [app sendAction:newFolder.action to:newFolder.target from:newFolder],@"Open New Folder from the parent folder’s context menu");
        NSDate *ready=[NSDate dateWithTimeIntervalSinceNow:1];
        while (!c.window.attachedSheet && ready.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.03]];
        NSWindow *sheet=c.window.attachedSheet;
        NSTextField *name=nil;
        NSButton *create=nil;
        for (NSView *v in sheet.contentView.subviews) {
            if ([v isKindOfClass:NSTextField.class] && [(NSTextField *)v isEditable]) name=(NSTextField *)v;
            if ([v isKindOfClass:NSButton.class] && [[(NSButton *)v title] isEqual:@"Create"]) create=(NSButton *)v;
        }
        if (!sheet || !name || !create) NSLog(@"Folder sheet %@, contents %@",sheet,sheet.contentView.subviews);
        expect(sheet && name && create,@"The folder sheet presents a name field and Create button");
        name.stringValue=@"Volume";
        [create performClick:nil];
        NSDate *until=[NSDate dateWithTimeIntervalSinceNow:2];
        while (![c.libraryFolders containsObject:@"Drafts/Volume"] && until.timeIntervalSinceNow>0)
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.03]];
        expect([c.libraryFolders containsObject:@"Drafts/Volume"] && [c.browser.folderPath isEqual:@"Drafts"] &&
            [c.browser.selectedFolderPath isEqual:@"Drafts/Volume"],@"Create selects the new folder in its parent and persists it");
        [c.browser openSelection];
        [c createEntry:nil];
        expect([state()[@"entries"][2][@"folder"] isEqual:@"Drafts/Volume"] && c.editingID==3 && c.inEntry,@"Create in empty folder opened editor and persisted correct membership");
        [c leaveEntry];[c.window makeFirstResponder:c.browser.table];
        key(c,NO);
        expect([state()[@"entries"][2][@"trashed_at"] unsignedLongLongValue]>0,@"Undo new file moves to recoverable Trash");
        key(c,NO);
        expect(![c.libraryFolders containsObject:@"Drafts/Volume"] && [c.libraryFolders containsObject:@"Drafts"],@"Undo the containing folder while the new file stays recoverable");
        key(c,YES);
        expect([c.libraryFolders containsObject:@"Drafts/Volume"],@"Redo subfolder creation");
        key(c,YES);
        expect([state()[@"entries"][2][@"trashed_at"] isEqual:NSNull.null] && [state()[@"entries"][2][@"folder"] isEqual:@"Drafts/Volume"],@"Redo new file recovers it inside its subfolder");
        expect([state()[@"entries"][0][@"tags"] isEqual:@[@"legacy-private"]] && [state()[@"entries"][0][@"body"] isEqual:@"Text survives"],@"Hidden legacy tags and writing survive all actions");
        [c openLibraryFolder:@""];
        [c.libraryUndo removeAllActions];
        [c openEntry:1];
        NSMenu *actions=[NSMenu new];
        [c populateEntryMenu:actions];
        NSMenuItem *inDoc=[actions itemWithTitle:@"Pin to top"];
        expect(inDoc && [NSApp sendAction:inDoc.action to:inDoc.target from:inDoc] &&
            [state()[@"entries"][0][@"pin"] isEqual:@1],@"Pin an open file through the editor menu");
        expect(c.inEntry && c.commandUndoManager==c.writing.undoManager &&
            c.commandUndoManager.canUndo && !c.libraryUndo.canUndo,@"Editor pin uses the active writing undo stack");
        [c.commandUndoManager undo];
        expect(!state()[@"entries"][0][@"pin"] && c.commandUndoManager.canRedo,@"Editor undo persists unpin");
        [c.commandUndoManager redo];
        expect([state()[@"entries"][0][@"pin"] isEqual:@1] && c.inEntry,@"Editor redo persists pin and keeps writing open");
        [c leaveEntry];
        checkSettings(c);
        [c saveLibraryPreferences];
        [c.libraryBackupTimer invalidate];
        [NSObject cancelPreviousPerformRequestsWithTarget:c];
        qa_end(c.context);c.context=NULL;
        BLController *second=[BLController new];second.context=qa_context();
        [second buildWindow];app.testWindow=second.window;
        expect(second.browser.rows.count==1 && [second.libraryFolders containsObject:@"Drafts"] && [second.libraryFolders containsObject:@"Book/Part 1"],@"Native app reloads persisted folders through a second Rust context");
        [second openLibraryFolder:@"Book/Part 1"];
        expect(second.browser.rows.count==1 && second.browser.rows.firstObject.pin==1 &&
               [second.libraryPreferences[@"resume"] boolValue],@"Folder contents and the Settings preference persist across relaunches");
        qa_end(second.context);second.context=NULL;
        printf("Failures: %d\n",failures);return failures?1:0;
    }
}
