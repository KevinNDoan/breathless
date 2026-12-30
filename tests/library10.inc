// Exercise the controller's real command menu, shortcut dispatch and
// NSUndoManager without opening a user's on-disk library. Rust separately
// tests patch generation, validation and persistence in organization.rs.
@interface BLFinderUndoFixture : BLController
@property BOOL reject;
@end
@implementation BLFinderUndoFixture
- (BOOL)send:(BLAction)action entry:(uint64_t)entry value:(NSString *)value {
    if (action==BLSelect) { self.editingID=entry;return YES; }
    if (action!=BLLibraryEdit || self.reject) return NO;
    NSDictionary *request=[NSJSONSerialization JSONObjectWithData:[value dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    BLListEntry *row=self.rows.firstObject;
    id before=row.pin ? @(row.pin) : NSNull.null;
    id after=[request[@"action"] isEqual:@"pin"] ? @1 : request[@"changes"][0][3];
    row.pin=after==NSNull.null ? 0 : [after unsignedLongLongValue];
    NSDictionary *response=@{@"action":@"applyLibraryChanges",@"changes":@[@[@(row.entryID),@"pin",after,before]],@"add":@[],@"remove":@[]};
    self.libraryResponse=[[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:response options:0 error:NULL] encoding:NSUTF8StringEncoding];
    return YES;
}
@end
static void testLibraryUndo(void) {
    BLFinderUndoFixture *c=[BLFinderUndoFixture new];
    c.browser=[[BLBrowser alloc] initWithTarget:c];
    BLListEntry *row=[BLListEntry new];row.entryID=30;row.title=@"Paper";row.folder=@"";
    c.editingID=row.entryID;c.rows=[@[row] mutableCopy];c.browser.rows=c.rows;
    c.browser.folderPaths=@[@"Writing",@"Writing/Part One"];
    [c.browser reloadSection:BLJournalSection filter:@"" selected:row.entryID hasEntries:YES];
    NSMenu *organize=[NSMenu new];[c addLibraryItemCommands:organize];
    NSMenuItem *pin=[organize itemWithTitle:@"Pin to top"];
    check(pin && [organize itemWithTitle:@"Move to Folder"].submenu.numberOfItems==5,@"Pin and folder destinations are available on the document context menu");
    check([c.creationMenu itemWithTitle:@"New Folder…"] && [[c menuForLibraryFolder:@"Writing"] itemWithTitle:@"Rename Folder…"],@"New and context menus offer folder actions");
    [c libraryAction:pin];
    check(row.pin==1 && c.libraryUndo.canUndo && !c.libraryUndo.canRedo && [c.libraryUndo.undoActionName isEqual:@"Pin to Top"],@"Pin registers a named undo operation");
    NSEvent *(^shortcut)(NSEventModifierFlags)=^NSEvent *(NSEventModifierFlags flags) {
        return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:flags timestamp:1 windowNumber:0 context:nil characters:@"z" charactersIgnoringModifiers:@"z" isARepeat:NO keyCode:6];
    };
    check([c libraryShortcut:shortcut(NSEventModifierFlagCommand)] && !row.pin && c.libraryUndo.canRedo,@"Command-Z unpins the file");
    check([c libraryShortcut:shortcut(NSEventModifierFlagCommand|NSEventModifierFlagShift)] && row.pin==1 && c.libraryUndo.canUndo,@"Shift-Command-Z restores pin");
    c.inEntry=YES;
    check(![c libraryShortcut:shortcut(NSEventModifierFlagCommand)] && row.pin==1,@"Browser undo never consumes editor shortcuts");
    c.inEntry=NO;
    [c.libraryUndo removeAllActions];
    c.reject=YES;
    [c libraryAction:pin];check(!c.libraryUndo.canUndo,@"Failed saves must not register undo");
}
