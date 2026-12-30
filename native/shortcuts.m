#import "appearance.h"
#import "editor.h"

// The guide is a sheet so its shortcuts never conflict with text input.
static NSArray<NSArray<NSString *> *> *guideRows(void) {
    return @[
        @[@"Files"],
        @[@"New document",@"⌘N"], @[@"New manuscript",@"⌥⇧⌘N"], @[@"New LaTeX project",@"⌥⌘N"], @[@"Import files",@"⇧⌘O"],
        @[@"Move selected file to Trash",@"⌘Delete"], @[@"Open or browse files",@"⌘O"], @[@"Open selected document",@"Return"],
        @[@"Return to files",@"⌘W   ·   ⌘F4"], @[@"Rename document",@"⇧⌘R"], @[@"Save document",@"⌘S"],
        @[@"Version history",@"⌥⇧⌘H"], @[@"Export rich text with images",@"⇧⌘S"], @[@"Print",@"⌘P"],
        @[@"Quick switcher",@"⌃⌘J"], @[@"Focus mode",@"⌃⌥⌘F"], @[@"Cycle panes",@"F6   ·   ⇧F6"],
        @[@"LaTeX source to PDF",@"⇧⌘J"], @[@"Source or PDF to other pane",@"Double-click"], @[@"Go to section in PDF",@"Click outline"],
        @[@"Editing"],
        @[@"Undo",@"⌘Z"], @[@"Redo",@"⌘Y   ·   ⇧⌘Z"], @[@"Cut",@"⌘X   ·   F2"],
        @[@"Copy",@"⌘C   ·   F3"], @[@"Paste",@"⌘V   ·   F4"], @[@"Paste special",@"⌃⌘V"],
        @[@"Paste and match style",@"⇧⌘V"], @[@"Copy formatting",@"⌥⌘C"], @[@"Paste formatting",@"⌥⌘V"],
        @[@"Collect cuts in the Spike",@"⌘F3"], @[@"Paste all Spike cuts",@"⇧⌘F3"],
        @[@"Select all",@"⌘A"], @[@"Show context menu",@"⇧F10"],
        @[@"Find and review"], @[@"Search the menus",@"⌥/"], @[@"Add a comment",@"⌥⌘M"],
        @[@"Show or hide comments",@"⌥⇧⌘A"], @[@"Post a comment or reply",@"⌘Return"],
        @[@"Find in document or search files",@"⌘F"], @[@"Find next match",@"⌘G"], @[@"Find previous match",@"⇧⌘G"],
        @[@"Find and replace",@"⌃H   ·   ⌥⌘H"], @[@"Go to line",@"⌥⌘G   ·   F5"],
        @[@"Spelling and grammar",@"⌥⌘L   ·   F7"], @[@"Next spelling error",@"⌥F7"],
        @[@"Character formatting"],
        @[@"Bold",@"⌘B"], @[@"Italic",@"⌘I"], @[@"Underline",@"⌘U"], @[@"Underline words only",@"⇧⌘W"],
        @[@"Double underline",@"⇧⌘D"], @[@"Strikethrough",@"⇧⌘X"], @[@"Link",@"⌘K"],
        @[@"Fonts",@"⌘D"], @[@"Increase or decrease by 1 pt",@"⌘]   ·   ⌘["],
        @[@"Increase or decrease by 2 pt",@"⇧⌘>   ·   ⇧⌘<"], @[@"Subscript",@"⇧⌘−"], @[@"Superscript",@"⌃⇧="],
        @[@"Cycle letter case",@"⇧F3"], @[@"Uppercase",@"⇧⌘A"], @[@"Small caps",@"⇧⌘K"],
        @[@"Paragraphs"],
        @[@"Align left",@"⌘L"], @[@"Center",@"⌘E"], @[@"Align right",@"⌘R"], @[@"Justify",@"⌘J"],
        @[@"Single spacing",@"⌘1"], @[@"1.5 line spacing",@"⌘5"], @[@"Double spacing",@"⌘2"],
        @[@"Increase indent",@"⌃⇧M"], @[@"Decrease indent",@"⇧⌘M"], @[@"Add hanging indent",@"⌘T"],
        @[@"Remove hanging indent",@"⇧⌘T"], @[@"Normal style",@"⇧⌘N"], @[@"Heading 1, 2 or 3",@"⌥⌘1 / 2 / 3"],
        @[@"Bulleted list",@"⇧⌘L   ·   ⇧⌘8"], @[@"Numbered list",@"⇧⌘7"],
        @[@"Next or previous table cell",@"Tab / ⇧Tab"], @[@"Add a row at the final cell",@"Tab"],
        @[@"Nest or outdent list items",@"Tab / ⇧Tab"], @[@"Checklist",@"⇧⌘9"],
        @[@"Navigation and selection"],
        @[@"Move by word",@"⌥←   ·   ⌥→"], @[@"Move by paragraph",@"⌘↑   ·   ⌘↓"],
        @[@"Beginning or end of line",@"⌘←   ·   ⌘→"], @[@"Beginning of document",@"⌘Home"], @[@"End of document",@"⌘End"],
        @[@"Move a screen up or down",@"Page Up / Down"], @[@"Select while moving",@"Hold ⇧"],
        @[@"Extend selection",@"F8"], @[@"Shrink selection",@"⇧F8"], @[@"End selection mode",@"Esc"],
        @[@"Insert"],
        @[@"Line break",@"⇧Return"], @[@"Page break",@"⌘Return"], @[@"Nonbreaking space",@"⌥Space"],
        @[@"Optional hyphen",@"⌥⌘−"], @[@"Nonbreaking hyphen",@"⌥⇧−"],
        @[@"View"],
        @[@"Toggle toolbar",@"⌥⌘R"], @[@"Zoom in",@"⌘+"], @[@"Zoom out",@"⌘−"], @[@"Reset zoom",@"⌘0"],
        @[@"Zoom with mouse or trackpad",@"⌘Scroll"], @[@"Full screen",@"⌃⌘F"], @[@"Document shortcuts",@"⌘/"],
        @[@"Manuscripts"],
        @[@"Editor, corkboard, outliner",@"⌘1   ·   ⌘2   ·   ⌘3"],
        @[@"Export Scrivener project",@"⇧⌘S"], @[@"Save linked project to Scrivener",@"⌘S"],
        @[@"Search binder",@"⇧⌘F"], @[@"Leave composition mode",@"Esc"],
        @[@"LaTeX"],
        @[@"Compile project",@"⌘Return"], @[@"Save and compile",@"⌘S"], @[@"Toggle line comments",@"⌘/"],
        @[@"Search project",@"⇧⌘F"], @[@"Find and replace in file",@"⌘F"], @[@"Go to line",@"⇧⌘L"],
        @[@"Go to definition",@"⌘J   ·   ⌘-click"], @[@"Go back or forward",@"⌘[   ·   ⌘]"],
        @[@"Plain line break",@"⇧Return"], @[@"Complete command",@"⌃Space"], @[@"Indent or outdent selection",@"Tab  ·  ⇧Tab"],
        @[@"Delete line",@"⌘D"], @[@"Wrap in bold or italic command",@"⌘B   ·   ⌘I"],
        @[@"Uppercase or lowercase",@"⌘U   ·   ⇧⌘U"]
    ];
}

@interface BLShortcutGuide : NSView <NSSearchFieldDelegate,NSTableViewDataSource,NSTableViewDelegate>
@property (nonatomic, strong) NSSearchField *search;
@property (nonatomic, strong) NSTableView *table;
@property (nonatomic, strong) NSArray<NSArray<NSString *> *> *rows;
@end

@implementation BLShortcutGuide
- (BOOL)isFlipped { return YES; }

- (void)drawRect:(NSRect)dirty {
    [pageColor() setFill];
    NSRectFill(NSIntersectionRect(dirty,self.bounds));
    [lineColor() setFill];
    NSRectFill(NSMakeRect(18,89,NSWidth(self.bounds)-36,1));
}

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    CGFloat w = NSWidth(frame), h = NSHeight(frame);
    NSTextField *title = [NSTextField labelWithString:@"Keyboard shortcuts"];
    title.frame = NSMakeRect(18,11,w-106,34);
    title.font = [NSFont systemFontOfSize:(w < 400 ? 18 : 22)*BLInterfaceScale()];
    title.textColor = ink();
    [self addSubview:title];
    NSButton *done = BLActionButton(@"Done",self,@selector(close:),YES);
    done.keyEquivalent = @"\e";
    done.frame = NSMakeRect(w-88,11,76,33);
    [self addSubview:done];
    self.search = [[NSSearchField alloc] initWithFrame:NSMakeRect(18,53,w-36,28)];
    self.search.placeholderString = @"Search commands or keys";
    BLStyleInput(self.search);
    self.search.delegate = self;
    [self addSubview:self.search];
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(13,91,w-26,h-105)];
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.drawsBackground = NO;
    self.table = [NSTableView new];
    self.table.style = NSTableViewStylePlain;
    self.table.headerView = nil;
    self.table.rowHeight = 30;
    self.table.intercellSpacing = NSZeroSize;
    self.table.backgroundColor = NSColor.clearColor;
    self.table.selectionHighlightStyle = NSTableViewSelectionHighlightStyleNone;
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"command"];
    column.width = scroll.contentSize.width;
    [self.table addTableColumn:column];
    self.table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    self.table.autoresizingMask = NSViewWidthSizable;
    self.table.delegate = self;
    self.table.dataSource = self;
    scroll.documentView = self.table;
    [self addSubview:scroll];
    [self filterRows];
    return self;
}

- (void)controlTextDidChange:(NSNotification *)notification {
    (void)notification;
    [self filterRows];
}

- (void)filterRows {
    NSString *query = [self.search.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
    NSMutableArray *rows = [NSMutableArray array];
    NSArray *heading = nil;
    BOOL added = NO;
    for (NSArray *row in guideRows()) {
        if (row.count == 1) { heading = row; added = NO; continue; }
        if (query.length && ![heading.firstObject localizedCaseInsensitiveContainsString:query] &&
            ![row[0] localizedCaseInsensitiveContainsString:query] && ![row[1] localizedCaseInsensitiveContainsString:query]) continue;
        if (!added) { [rows addObject:heading]; added = YES; }
        [rows addObject:row];
    }
    self.rows = rows.count ? rows : @[@[@"No matching shortcuts"]];
    [self.table reloadData];
    [self.table scrollPoint:NSZeroPoint];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.rows.count; }

- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)index {
    (void)table;
    NSArray *row = self.rows[index];
    NSView *cell = [[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,30)];
    BOOL header = row.count == 1;
    NSTextField *label = [NSTextField labelWithString:row[0]];
    label.textColor = header ? muted() : ink();
    label.font = [NSFont systemFontOfSize:(header || column.width < 410 ? 12 : 14)*BLInterfaceScale()];
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    CGFloat width = column.width-12;
    if (!header) {
        NSTextField *keys = [NSTextField labelWithString:row[1]];
        keys.textColor = ink();
        keys.font = [NSFont systemFontOfSize:13*BLInterfaceScale()];
        CGFloat keyWidth = ceil(keys.intrinsicContentSize.width)+4;
        width -= keyWidth+6;
        keys.frame = NSMakeRect(column.width-keyWidth-6,4,keyWidth,22);
        keys.alignment = NSTextAlignmentRight;
        [cell addSubview:keys];
    }
    label.frame = NSMakeRect(6,header ? 3 : 6,width,19);
    [cell addSubview:label];
    return cell;
}

- (void)close:(id)sender { (void)sender; [self.window.sheetParent endSheet:self.window]; }
@end

void BLShowShortcutGuide(NSWindow *parent) {
    if (parent.attachedSheet) return;
    NSRect frame = NSMakeRect(0,0,MIN(520,NSWidth(parent.contentView.bounds)-12),MIN(570,NSHeight(parent.contentView.bounds)-30));
    NSPanel *sheet = [[NSPanel alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.titlebarAppearsTransparent = YES;
    sheet.titleVisibility = NSWindowTitleHidden;
    sheet.backgroundColor = pageColor();
    BLShortcutGuide *guide = [[BLShortcutGuide alloc] initWithFrame:frame];
    sheet.contentView = guide;
    sheet.initialFirstResponder = guide.search;
    [parent beginSheet:sheet completionHandler:nil];
}
