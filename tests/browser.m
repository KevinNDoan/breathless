// The production controller delegates to Rust synchronously. Reproduce the
// callback order without opening real files or loading the user's library.
#import "../native/browser.m"

static void check(BOOL ok, NSString *why) {
    if (!ok) { fprintf(stderr, "Search test failed. %s\n", why.UTF8String); exit(1); }
}

@interface BLFolderDragFixture : NSObject
@property (strong) id draggingSource;
@property (strong) NSArray *pasteboardItems;
@end
@implementation BLFolderDragFixture
- (id)draggingPasteboard { return self; }
@end

@interface BLFolderClickFixture : NSTableView
@property NSInteger clickedFolderRow;
@end
@implementation BLFolderClickFixture
- (NSInteger)clickedRow { return self.clickedFolderRow; }
@end
@interface BLSearchFixture : NSObject
@property (strong) NSArray *moved;
@property (copy) NSString *destination, *sourceFolder, *menuFolder;
@property BOOL creatingFolder,areaMenu;
@property (nonatomic,strong) BLBrowser *browser;
@property (nonatomic,strong) NSArray<BLListEntry *> *files;
@property uint64_t opened;
@property NSUInteger removed;
@end
@implementation BLSearchFixture
- (BOOL)send:(BLAction)action entry:(uint64_t)entry value:(NSString *)query {
    (void)entry;
    NSArray *rows = query.length ? ([query isEqual:@"water"] ? [self.files subarrayWithRange:NSMakeRange(1,3)] : @[]) : self.files;
    if (action == BLPreviewSearch) {
        check([self.browser receivePreview:rows], @"Preview was routed to the table.");
    } else if (action == BLSearch) {
        self.browser.rows = rows;
        [self.browser reloadSection:BLJournalSection filter:@"" selected:[rows.firstObject entryID] hasEntries:YES];
    }
    return YES;
}
- (BOOL)moveLibraryItems:(NSArray *)keys toFolder:(NSString *)path { self.moved=keys;self.destination=path;return YES; }
- (BOOL)moveLibraryFolder:(NSString *)old toFolder:(NSString *)path { self.sourceFolder=old;self.destination=path;return YES; }
- (void)openLibraryFolder:(NSString *)path { self.destination=path; }
- (void)fileAreaMenuAt:(NSPoint)point inView:(NSView *)view { (void)point;(void)view;self.areaMenu=YES; }
- (void)newLibraryFolder:(id)sender { (void)sender;self.creatingFolder=YES; }
- (void)libraryFolderMenu:(NSString *)path at:(NSPoint)point inView:(NSView *)view { (void)point;(void)view;self.menuFolder=path; }
- (void)showExcludedMatches:(NSUInteger)mask { self.removed=mask; }
- (void)openEntry:(uint64_t)entry { self.opened = entry; }
@end

static void enterQuery(BLBrowser *browser, NSString *query) {
    [browser.window makeFirstResponder:browser.search];
    NSTextView *view = (NSTextView *)browser.search.currentEditor;
    check(view.isFieldEditor,@"The search field can receive keyboard focus.");
    [view insertText:query replacementRange:NSMakeRange(0,view.string.length)];
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.22]];
    [browser layoutSubtreeIfNeeded];
}

static void snapshot(BLBrowser *browser,NSString *label);

static void checkFolderBrowsing(BLBrowser *browser,BLSearchFixture *fixture) {
    [browser cancelSearch:nil];
    [browser replaceChips:@[]];
    browser.folderPath=@"";
    [browser reloadSection:BLJournalSection filter:@"" selected:1 hasEntries:YES];
    check(browser.table.numberOfRows==(NSInteger)browser.rows.count+2 &&
          [browser itemAtRow:0].folderRow && [[browser itemAtRow:0].folder isEqual:@"Research"] &&
          [[browser itemAtRow:1].folder isEqual:@"Travel"],@"All files shows direct child folders in alphabetical order ahead of files");
    [browser selectFolder:@"Research"];
    fixture.destination=nil;
    [browser clicked:browser.table];
    check(!fixture.destination && [browser.selectedFolderPath isEqual:@"Research"] && !browser.selectedIDs.count,
          @"Single click selects a folder without opening it or selecting a document ID");
    BLFolderClickFixture *click=[BLFolderClickFixture new];
    click.clickedFolderRow=browser.table.selectedRow;
    check(browser.table.doubleAction==@selector(openClicked:),@"The file list uses its double action to open folders");
    [browser openClicked:click];
    check([fixture.destination isEqual:@"Research"],@"Double-click opens the selected folder");

    NSEvent *right=[NSEvent mouseEventWithType:NSEventTypeRightMouseDown
        location:[browser.table convertPoint:NSMakePoint(45,NSMidY([browser.table rectOfRow:1])) toView:nil]
        modifierFlags:0 timestamp:0 windowNumber:browser.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
    [browser.table rightMouseDown:right];
    check([fixture.menuFolder isEqual:@"Travel"] && [browser.selectedFolderPath isEqual:@"Travel"],@"Right-click selects and opens actions for the folder under the pointer");

    BLFolderDragFixture *drag=[BLFolderDragFixture new];
    drag.draggingSource=browser.table;
    drag.pasteboardItems=@[[browser tableView:browser.table pasteboardWriterForRow:2],[browser tableView:browser.table pasteboardWriterForRow:3]];
    check([browser tableView:browser.table validateDrop:(id)drag proposedRow:1 proposedDropOperation:NSTableViewDropOn]==NSDragOperationMove &&
          [browser tableView:browser.table acceptDrop:(id)drag row:1 dropOperation:NSTableViewDropOn] && fixture.moved.count==2 &&
          [fixture.destination isEqual:@"Travel"],@"Drop multiple documents onto a folder row");
    drag.pasteboardItems=@[[browser tableView:browser.table pasteboardWriterForRow:0]];
    check([browser tableView:browser.table validateDrop:(id)drag proposedRow:0 proposedDropOperation:NSTableViewDropOn]==NSDragOperationNone &&
          [browser tableView:browser.table acceptDrop:(id)drag row:1 dropOperation:NSTableViewDropOn] &&
          [fixture.sourceFolder isEqual:@"Research"] && [fixture.destination isEqual:@"Travel"],@"A folder row can move to a sibling, but not to itself");

    browser.folderPath=@"Research";
    browser.rows=@[];
    [browser reloadSection:BLJournalSection filter:@"" selected:0 hasEntries:YES];
    check(browser.table.numberOfRows==1 && [[browser itemAtRow:0].folder isEqual:@"Research/Coast"] && browser.emptyTitle.hidden,
          @"A folder containing only a subfolder shows that subfolder instead of an empty state");
    [browser.breadcrumbs.firstObject performClick:nil];
    check([fixture.destination isEqual:@""],@"Clicking the All files breadcrumb returns to the top level");
    for (NSUInteger width=360;width<=1200;width+=53) {
        [browser.window setContentSize:NSMakeSize(width,490)];
        [browser layoutSubtreeIfNeeded];
        check(!browser.folderAdd.hidden && NSContainsRect(browser.bounds,browser.folderAdd.frame) &&
              !NSIntersectsRect(browser.heading.frame,browser.folderAdd.frame),@"New Folder remains visible in a narrow window");
    }
    snapshot(browser,@"folders.png");
}

static void snapshot(BLBrowser *browser, NSString *label) {
    NSString *root = NSProcessInfo.processInfo.environment[@"BREATHLESS_SEARCH_PREVIEW"];
    if (!root.length) return;
    [browser layoutSubtreeIfNeeded];
    NSBitmapImageRep *image = [browser bitmapImageRepForCachingDisplayInRect:browser.bounds];
    [browser cacheDisplayInRect:browser.bounds toBitmapImageRep:image];
    [[image representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[root stringByAppendingPathComponent:label] atomically:YES];
}

int main(void) {
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window = [[BLCommandWindow alloc] initWithContentRect:NSMakeRect(0,0,1160,710)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        check(BLBatterySource(CFSTR(kIOPMBatteryPowerKey)) && !BLBatterySource(CFSTR(kIOPMACPowerKey)) &&
            !BLBatterySource(CFSTR(kIOPMUPSPowerKey)) && !BLBatterySource(NULL),@"Detect internal battery power separately from AC, UPS and unknown sources");
        (void)BLOnBattery();
        BLSearchFixture *fixture = [BLSearchFixture new];
        BLBrowser *browser = [[BLBrowser alloc] initWithTarget:(id<BLBrowserActions>)fixture];
        fixture.browser = browser;
        window.contentView = browser;
        browser.rows=@[];
        [browser reloadSection:BLJournalSection filter:@"" selected:0 hasEntries:NO];
        [browser layoutSubtreeIfNeeded];
        check(!browser.folderAdd.hidden && !browser.create.hidden && !browser.emptyAction.hidden,@"An empty library still offers folder and document creation");
        [browser.folderAdd performClick:nil];check(fixture.creatingFolder,@"Empty-library folder button dispatches creation");
        fixture.creatingFolder=NO;
        [browser.table rightMouseDown:[NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:[browser.table convertPoint:NSMakePoint(30,30) toView:nil] modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1]];
        check(fixture.areaMenu,@"Right-click in a completely empty library dispatches the file area menu");
        NSMutableArray *rows = [NSMutableArray array];
        NSArray *titles = @[@"A letter to April",@"Water quality in coastal wetlands",@"Field notes from the Pacific",@"June at the lake",@"Ceramics studio",@"First frost",@"October reading list"];
        NSArray *snippets = @[@"", @"Changes in water quality during the dry season and their impact on wildlife.",
            @"…and the water became clear enough to see the forest of kelp below us.",
            @"The path to the water winds through willow trees."];
        for (NSUInteger i=0; i<titles.count; i++) {
            BLListEntry *file = [BLListEntry new];
            file.entryID = i+1;
            file.title = titles[i];
            file.preview = i<snippets.count ? snippets[i] : @"";
            file.kind = i==1 ? BLLatex : i==2 ? BLManuscript : BLDocument;
            file.favorite = i==0 || i==3;
            file.modified = (uint64_t)NSDate.date.timeIntervalSince1970-18000*(7-i);
            [rows addObject:file];
        }
        fixture.files = rows;
        [fixture send:BLSearch entry:0 value:@""];
        [window makeFirstResponder:browser.table];
        [browser layoutSubtreeIfNeeded];
        snapshot(browser,@"library.png");
        NSArray *original = browser.rows;
        enterQuery(browser,@"water");
        check(!browser.panel.hidden && browser.matches.count==3 && browser.rows==original,
            @"Preview leaves the list and selection alone.");
        snapshot(browser,@"preview.png");
        browser.previewing=YES; browser.lightPreview=YES;
        [browser receivePreview:@[]];
        check([browser.matchHeading.stringValue isEqual:@"File titles"] && [browser.matchInfo.stringValue containsString:@"Return"],
              @"Economy preview directs users to request the complete search");
        browser.previewing=NO; browser.lightPreview=NO;
        [browser control:browser.search textView:(id)browser.search.currentEditor doCommandBySelector:@selector(insertNewline:)];
        check(browser.showingResults && browser.panel.hidden && browser.rows.count==3 && !fixture.opened &&
            browser.rows.firstObject.entryID==2 && [browser.search.stringValue isEqual:@"water"],
            @"Return takes the user to all results in relevance order.");
        snapshot(browser,@"results.png");
        [browser sortBy:browser.headers[1]];
        check(browser.rows.firstObject.entryID==4,@"Alternate sort.");
        [browser cancelSearch:nil];
        check(browser.rows.count==7 && !browser.showingResults && browser.search.stringValue.length==0,@"Back to files.");
        enterQuery(browser,@"water");
        [browser control:browser.search textView:(id)browser.search.currentEditor doCommandBySelector:@selector(moveDown:)];
        [browser control:browser.search textView:(id)browser.search.currentEditor doCommandBySelector:@selector(moveDown:)];
        [browser control:browser.search textView:(id)browser.search.currentEditor doCommandBySelector:@selector(insertNewline:)];
        check(fixture.opened==3 && browser.table.selectedRow==1,@"Arrow keys and Return open the selected match.");
        [browser cancelSearch:nil];
        enterQuery(browser,@"no-match");
        check(!browser.panel.hidden && !browser.matches.count,@"No-results preview.");
        [browser control:browser.search textView:(id)browser.search.currentEditor doCommandBySelector:@selector(cancelOperation:)];
        check(browser.panel.hidden && !browser.search.stringValue.length && browser.rows.count==7,@"Escape dismisses preview.");
        enterQuery(browser,@"water");
        for (NSUInteger width=360;width<=1200;width+=51) {
            [window setContentSize:NSMakeSize(width,390)];
            [browser layoutSubtreeIfNeeded];
            check(NSContainsRect(browser.bounds,browser.panel.frame) && !NSIntersectsRect(browser.searchBox.frame,browser.create.frame),
                @"Responsive search.");
        }
        [browser resetSearch];
        [window setContentSize:NSMakeSize(1100,790)];
        browser.density=1;browser.infoColumn=1;browser.folderPath=@"Research/Coast";
        fixture.files[3].pin=1;fixture.files[2].pin=2;
        [browser reloadSection:BLJournalSection filter:@"" selected:1 hasEntries:YES];
        check(browser.rows[0].entryID==4 && browser.rows[1].entryID==3,@"Manual pin order outranks selected sort");
        check(browser.table.rowHeight==36 && [browser.headers[1].title hasPrefix:@"Words"],@"Compact rows and selectable data column");
        [browser restoreSelection:@[@1,@3,@4] origin:NSZeroPoint];
        check(browser.selectedIDs.count==3 && [browser.selectedIDs containsObject:@3],@"Restore a noncontiguous selection");
        [browser presentUndo:3];check(!browser.undoToast.hidden,@"One Undo for the batch");
        [browser clearUndo];check(browser.undoToast.hidden,@"Dismiss Undo");
        browser.folderPaths=@[@"Travel",@"Research/Coast",@"Research"];
        [browser replaceChips:@[@[@1,@"Documents"],@[@4,@"Coast"],@[@0,@"Clear all"]]];
        [browser layoutSubtreeIfNeeded];
        check(browser.chips.count==3 && browser.folderRows.count==3 && !browser.folderScroll.hidden,@"Filters and folders visible");
        BLFolderButton *research=browser.folderRows[0],*coast=browser.folderRows[1],*travel=browser.folderRows[2];
        check([research.path isEqual:@"Research"] && coast.active && !research.active && NSMinX(coast.frame)>NSMinX(research.frame),
              @"Nested folders are ordered by component and highlight only the active folder");
        [browser.folderAdd performClick:nil];check(fixture.creatingFolder,@"New Folder button is wired");
        [travel performClick:nil];check([fixture.destination isEqual:@"Travel"],@"Single click opens a folder");
        NSEvent *click=[NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:[travel convertPoint:NSMakePoint(5,5) toView:nil] modifierFlags:0 timestamp:0 windowNumber:window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
        [travel rightMouseDown:click];check([fixture.menuFolder isEqual:@"Travel"],@"Right-click dispatches to the correct folder");
        BLFolderDragFixture *drag=[BLFolderDragFixture new];drag.draggingSource=browser.table;
        drag.pasteboardItems=@[[browser tableView:browser.table pasteboardWriterForRow:0],[browser tableView:browser.table pasteboardWriterForRow:1]];
        check([travel draggingEntered:(id)drag]==NSDragOperationMove && travel.dropTarget && [travel performDragOperation:(id)drag] &&
            !travel.dropTarget && [fixture.moved isEqual:@[@4,@3]] && [fixture.destination isEqual:@"Travel"],@"Drop moves all dragged files by ID");
        drag.draggingSource=research;
        check([coast draggingEntered:(id)drag]==NSDragOperationNone && ![coast performDragOperation:(id)drag],@"Folders cannot move into descendants");
        check([travel performDragOperation:(id)drag] && [fixture.sourceFolder isEqual:@"Research"] && [fixture.destination isEqual:@"Travel"],@"Drag a folder into another folder");
        drag.draggingSource=coast;
        check([(BLFolderButton *)browser.sections[0] performDragOperation:(id)drag] && [fixture.destination isEqual:@""],@"Drag a subfolder back to All files");
        browser.density=2;
        [browser reloadSection:BLJournalSection filter:@"" selected:3 hasEntries:YES];
        check(browser.table.rowHeight==81 && [browser.heading.stringValue isEqual:@"Coast"] && browser.breadcrumbs.count==2,@"Spacious rows and clickable breadcrumbs");
        [window setContentSize:NSMakeSize(1600,730)];
        browser.infoMask=31;
        fixture.files.firstObject.comments=7; fixture.files.firstObject.words=43;
        [browser reloadSection:BLJournalSection filter:@"" selected:1 hasEntries:YES];
        [browser layoutSubtreeIfNeeded];
        check(!browser.headers[6].hidden && [browser.headers[6].title hasPrefix:@"Comments"],@"All optional columns fit together");
        [browser sortBy:browser.headers[6]];
        check(browser.rows[2].comments==7,@"Sort comments independently while respecting pins");
        BLBrowserCell *cell=(id)[browser tableView:browser.table viewForTableColumn:browser.table.tableColumns.firstObject row:2];
        cell.frame=NSMakeRect(0,0,browser.scroll.contentSize.width,81);
        [cell layoutSubtreeIfNeeded];
        check(cell.columns.count==7 && [[(NSTextField *)cell.columns[3] stringValue] isEqual:@"43"] &&
            [[(NSTextField *)cell.columns[6] stringValue] isEqual:@"7"],@"Word and open comment counts render together");
        for (NSUInteger width=360;width<=1300;width+=49) {
            cell.frame=NSMakeRect(0,0,width,51); [cell layoutSubtreeIfNeeded];
            for (NSView *v in cell.columns) if (!v.hidden) {
                check(NSContainsRect(cell.bounds,v.frame) && !NSIntersectsRect(v.frame,cell.favorite.frame),@"Metadata fits the row");
                for (NSView *u in cell.columns) if (v!=u && !u.hidden)
                    check(!NSIntersectsRect(u.frame,v.frame),@"Metadata fields do not overlap");
            }
        }
        browser.infoMask=18;
        [browser reloadSection:BLJournalSection filter:@"" selected:1 hasEntries:YES]; [browser layoutSubtreeIfNeeded];
        check(browser.sortKey==3 && [browser.headers[3].title containsString:@"Comments"] && browser.headers[4].hidden,@"Sort follows visible field after hiding other columns");
        [browser submitSearch:@"no-match"]; browser.removeFilters=10;
        [browser showEmptyHint:@"Remove date and folder to see 1 match." suggestion:nil];
        check([browser.emptyAction.title isEqual:@"Show matches"],@"Empty state offers a targeted filter change");
        [browser emptyAction:nil]; check(fixture.removed==10,@"Only the specified filters are removed");
        [browser submitSearch:@"water"]; check(!browser.removeFilters,@"A new search discards stale filter explanations");
        checkFolderBrowsing(browser,fixture);
        puts("Finder menus, folders, multi-file drag and drop, search, keyboard navigation, empty state and narrow layouts passed.");
    }
    return 0;
}
