#import <AppKit/AppKit.h>
#import "appearance.h"
#import "editor.h"
#import "glass.h"

static void check(BOOL result, NSString *message) {
    if (result) return;
    fprintf(stderr, "Editor test failed: %s\n", message.UTF8String);
    exit(1);
}

static NSFont *fontAt(BLWritingView *view, NSUInteger index) {
    return [view.textStorage attribute:NSFontAttributeName atIndex:index effectiveRange:NULL];
}

static BOOL press(BLWritingView *view, NSString *key, NSEventModifierFlags modifiers) {
    NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers
        timestamp:0 windowNumber:view.window.windowNumber context:nil characters:key charactersIgnoringModifiers:key
        isARepeat:NO keyCode:0];
    return [view editingShortcut:event];
}

static NSEvent *mouse(BLWritingView *view, NSEventType type, NSPoint point) {
    return [NSEvent mouseEventWithType:type location:[view convertPoint:point toView:nil] modifierFlags:0
        timestamp:0 windowNumber:view.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
}

// Exercise the actual key dispatch without overwriting the user's clipboard.
@interface BLClipboardProbe : BLWritingView
@property SEL received;
@end
@implementation BLClipboardProbe
- (void)cut:(id)sender { (void)sender; self.received = _cmd; }
- (void)copy:(id)sender { (void)sender; self.received = _cmd; }
- (void)paste:(id)sender { (void)sender; self.received = _cmd; }
- (void)pasteAsPlainText:(id)sender { (void)sender; self.received = _cmd; }
@end

static void checkShortcuts(BLWritingView *view) {
    NSEventModifierFlags cmd = NSEventModifierFlagCommand, shift = NSEventModifierFlagShift;
    BLClipboardProbe *probe = [[BLClipboardProbe alloc] initWithFrame:view.frame];
    for (NSNumber *modifier in @[@(cmd),@(NSEventModifierFlagControl)]) {
        NSEventModifierFlags flags = modifier.unsignedIntegerValue;
        check(press(probe,@"c",flags) && probe.received == @selector(copy:), @"Copy shortcut");
        check(press(probe,@"x",flags) && probe.received == @selector(cut:), @"Cut shortcut");
        check(press(probe,@"v",flags) && probe.received == @selector(paste:), @"Paste shortcut");
        check(press(probe,@"v",flags|shift) && probe.received == @selector(pasteAsPlainText:), @"Plain paste shortcut");
    }
    [view loadBody:@"My first line\nNext line." archive:@""];
    view.selectedRange = NSMakeRange(0,2);
    check(press(view,@"i",cmd) && (fontAt(view,0).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic), @"Italic shortcut");
    check(press(view,@"z",cmd) && !(fontAt(view,0).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic), @"Undo shortcut");
    check(press(view,@"y",cmd) && (fontAt(view,0).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic), @"Redo shortcut");
    check(press(view,@"z",cmd) && press(view,@"z",cmd|shift) &&
        (fontAt(view,0).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic), @"Shift-Command-Z");
    view.selectedRange = NSMakeRange(0,2);
    check(press(view,@"]",cmd) && fontAt(view,0).pointSize == 12, @"Grow font");
    check(press(view,@"c",cmd|NSEventModifierFlagOption), @"Copy formatting");
    view.selectedRange = NSMakeRange(3,5);
    check(press(view,@"v",cmd|NSEventModifierFlagOption) && fontAt(view,4).pointSize == 12, @"Paste formatting");
    check(press(view,@"2",cmd|NSEventModifierFlagOption) &&
        [view.currentAttributes[NSParagraphStyleAttributeName] headerLevel] == 2, @"Heading shortcut");
    check(press(view,@"a",cmd) && view.selectedRange.length == view.string.length, @"Select all");
    check(!press(view,@"c",0), @"Typing is unaffected by shortcuts");
    [view loadBody:@"An early walk. I stopped at the pier.\nSecond paragraph." archive:@""];
    NSString *f8 = [NSString stringWithFormat:@"%C",(unichar)NSF8FunctionKey];
    view.selectedRange = NSMakeRange(4,0);
    check(press(view,f8,0) && press(view,f8,0) && [view.string substringWithRange:view.selectedRange].length == 5,
          @"F8 extends from the insertion point to a word");
    check(press(view,f8,0) && view.selectedRange.length > 5, @"F8 extends selection to a sentence");
    check(press(view,f8,shift) && view.selectedRange.length == 5 && press(view,@"\e",0), @"Shrink selection and exit extend mode");
    NSString *f3 = [NSString stringWithFormat:@"%C",(unichar)NSF3FunctionKey];
    check(press(view,f3,cmd) && ![view.string containsString:@"early"], @"Cut into Spike");
    view.selectedRange = NSMakeRange(view.string.length,0);
    check(press(view,f3,cmd|shift) && [view.string hasSuffix:@"early"], @"Paste from Spike");
    view.selectedRange = NSMakeRange(0,2);
    check(press(view,[NSString stringWithFormat:@"%C",(unichar)NSF10FunctionKey],shift) &&
        [view.window.contentView.subviews.lastObject isKindOfClass:BLGlassMenu.class], @"Open custom shortcut menu with Shift-F10");
    [BLGlassMenu close];
    check(press(view,@"v",cmd|NSEventModifierFlagControl) &&
        [view.window.contentView.subviews.lastObject isKindOfClass:BLGlassMenu.class], @"Paste Special shortcut");
    [BLGlassMenu close];
}

@interface NSButton (BLExampleTests)
- (void)showExample;
- (void)dismissExample;
@end
static void checkExamples(BLWritingView *view, BLFormatBar *bar) {
    [bar setFrame:NSMakeRect(0,545,800,44)];
    [bar layoutSubtreeIfNeeded];
    NSDictionary *buttons=[bar valueForKey:@"buttons"];
    NSAttributedString *saved=view.textStorage.copy;
    NSRange selection=view.selectedRange;
    for (NSString *key in @[@"indent",@"table",@"style",@"link",@"checklist",@"spacing",@"highlight"]) {
        NSButton *b=buttons[key];
        BOOL hidden=b.hidden,enabled=b.enabled;
        b.hidden=NO; b.enabled=YES;
        check([bar inspectTool:b] && [bar.exampleMenu itemWithTitle:[b valueForKey:@"lesson"]],@"Keyboard and menu can open examples without hovering");
        NSView *card=[b valueForKey:@"example"];
        check(card && NSContainsRect(view.window.contentView.bounds,card.frame) && ![card hitTest:card.frame.origin],
            @"Formatting examples stay within the window and cannot intercept clicks");
        [card cacheDisplayInRect:card.bounds toBitmapImageRep:[card bitmapImageRepForCachingDisplayInRect:card.bounds]];
        [b dismissExample];
        check(!card.superview,@"Format example disappears on dismissal");
        b.hidden=hidden; b.enabled=enabled;
    }
    check([view.textStorage isEqualToAttributedString:saved] && NSEqualRanges(view.selectedRange,selection),
        @"Previewing a tool does not change the draft");
}
static void checkFormatting(BLWritingView *view, BLFormatBar *bar) {
    [view loadBody:@"One two\nA heading\nParagraph" archive:@""];
    view.selectedRange = NSMakeRange(0, 3);
    NSMenu *menu = [bar contextMenu:[[NSMenu alloc] init] atIndex:1];
    check([menu itemWithTitle:@"Bold"] && [menu itemWithTitle:@"Insert Image…"], @"Text context menu");
    [menu performActionForItemAtIndex:[menu indexOfItemWithTitle:@"Bold"]];
    NSFontManager *fonts = NSFontManager.sharedFontManager;
    check(([fonts traitsOfFont:fontAt(view, 0)] & NSBoldFontMask) != 0, @"Bold from the context menu");
    [view.undoManager undo];
    check(!([fonts traitsOfFont:fontAt(view, 0)] & NSBoldFontMask), @"Undo a formatting-only edit");
    [view.undoManager redo];
    check(([fonts traitsOfFont:fontAt(view, 0)] & NSBoldFontMask) != 0, @"Redo formatting");
    view.selectedRange = NSMakeRange(0, 3);
    [view changeFamily:@"Georgia"];
    [view changePointSize:24];
    [view toggleUnderline:nil];
    [view applyColor:BLRGB(0xFDE68A) highlight:YES];
    [view setParagraphAlignment:NSTextAlignmentCenter];
    [view setLineSpacingFactor:1.5];
    view.selectedRange = [view.string rangeOfString:@"A heading"];
    [view applyStyle:2];

    NSString *original = [view.string copy];
    NSString *archive = [view encodedDocument:NULL];
    check(archive.length > 0, @"Serialize formatted text");
    [view loadBody:@"Different entry" archive:@""];
    check([view loadBody:original archive:archive] && [original isEqualToString:view.string], @"Reopen rich text");
    check(!view.undoManager.canUndo, @"Undo cannot cross entries");
    NSFont *font = fontAt(view, 0);
    check([font.familyName isEqualToString:@"Georgia"] && font.pointSize == 24, @"Typeface and size");
    check(fontAt(view, 5).pointSize == 11, @"Formatting stops at the end of the selection");
    NSDictionary *attrs = [view.textStorage attributesAtIndex:0 effectiveRange:NULL];
    NSParagraphStyle *style = attrs[NSParagraphStyleAttributeName];
    check(style.alignment == NSTextAlignmentCenter && fabs(style.lineHeightMultiple - 1.5) < 0.01, @"Paragraph settings");
    check(attrs[NSBackgroundColorAttributeName] && [attrs[NSUnderlineStyleAttributeName] integerValue], @"Highlight and underline");
    NSParagraphStyle *heading = [view.textStorage attribute:NSParagraphStyleAttributeName atIndex:8 effectiveRange:NULL];
    check(heading.headerLevel == 2, @"Heading level survives RTFD conversion");
    check(![view loadBody:original archive:@"broken"] && [original isEqualToString:view.string], @"Recover plain text from an unreadable archive");
}

static void type(BLWritingView *view, NSString *text) {
    [view insertText:text replacementRange:NSMakeRange(NSNotFound,0)];
}

static void choose(NSMenu *menu, NSString *title) {
    NSInteger index = [menu indexOfItemWithTitle:title];
    check(menu && index>=0 && [menu itemAtIndex:index].enabled,
          [NSString stringWithFormat:@"Available menu command %@",title]);
    [menu performActionForItemAtIndex:index];
}

static void checkParagraphSpacing(BLWritingView *view, BLFormatBar *bar) {
    [view loadBody:@"Chapter\nA second paragraph\nAfterword" archive:@""];
    view.selectedRange = [view.string rangeOfString:@"second"];
    NSMenu *spacing = [bar.formatMenu itemWithTitle:@"Line & Paragraph Spacing"].submenu;
    choose([spacing itemWithTitle:@"Space Before Paragraph"].submenu,@"18 pt");
    choose([spacing itemWithTitle:@"Space After Paragraph"].submenu,@"6 pt");
    NSParagraphStyle *p = view.currentAttributes[NSParagraphStyleAttributeName];
    check(p.paragraphSpacingBefore==18 && p.paragraphSpacing==6,@"Exact space before and after the selected paragraph");
    NSParagraphStyle *outside = [view.textStorage attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
    check(outside.paragraphSpacingBefore==0 && outside.paragraphSpacing==4,@"Paragraph spacing preserves nearby text");
    NSString *body = [view.string copy], *archive = [view encodedDocument:NULL];
    check(archive.length && [view loadBody:body archive:archive],@"Reopen spaced paragraphs");
    view.selectedRange = [view.string rangeOfString:@"second"];
    spacing = [bar.formatMenu itemWithTitle:@"Line & Paragraph Spacing"].submenu;
    NSMenu *before = [spacing itemWithTitle:@"Space Before Paragraph"].submenu;
    check([before itemWithTitle:@"18 pt"].state==NSControlStateValueOn,@"Current spacing is checked after reopening");
    choose(before,@"None");
    p = view.currentAttributes[NSParagraphStyleAttributeName];
    check(p.paragraphSpacingBefore==0 && p.paragraphSpacing==6,@"Remove only the spacing before the paragraph");
}

static void setTableStyle(BLFormatBar *bar, NSString *setting, NSString *value) {
    NSMenu *menu = [bar.formatMenu itemWithTitle:@"Table"].submenu;
    choose([menu itemWithTitle:setting].submenu,value);
}

static void checkTables(BLWritingView *view, BLFormatBar *bar) {
    [view loadBody:@"" archive:@""];
    choose([bar.insertMenu itemWithTitle:@"Table"].submenu,@"2 rows × 2 columns");
    check([view tableCellAt:0].table.numberOfColumns==2,@"Insert a two-column table");
    type(view,@"Name");
    check(press(view,@"\t",0),@"Tab routes to the table through the keyboard handler");
    check([view tableCellAt:view.selectedRange.location].startingColumn==1,@"Tab advances one cell");
    type(view,@"Value");
    check(press(view,@"\t",NSEventModifierFlagShift),@"Shift-Tab routes to the previous cell");
    check([[view.string substringWithRange:view.selectedRange] isEqual:@"Name"],@"Shift-Tab selects text without the cell separator");
    [view insertBacktab:nil];
    check([[view.string substringWithRange:view.selectedRange] isEqual:@"Name"],@"Shift-Tab at the start preserves the first cell");
    [view toggleItalic:nil];
    [bar run:@"selectRow"];
    check([[view.string substringWithRange:view.selectedRange] isEqual:@"Name\nValue\n"],@"Table menu selects a complete row");
    [view.undoManager removeAllActions];
    setTableStyle(bar,@"Cell Fill",@"Blue");
    check([view tableCellAt:0].backgroundColor && [view tableCellAt:5].backgroundColor &&
          ![view tableCellAt:11].backgroundColor,@"Fill targets only the selected cells");
    [view.undoManager undo];
    check(![view tableCellAt:0].backgroundColor,@"One undo removes the row fill");
    [view.undoManager redo];
    check([view tableCellAt:0].backgroundColor!=nil,@"Redo restores the row fill");
    view.selectedRange = NSMakeRange(0,0);
    setTableStyle(bar,@"Cell Padding",@"8 pt");
    setTableStyle(bar,@"Vertical Alignment",@"Middle");
    setTableStyle(bar,@"Table Borders",@"2 pt");
    setTableStyle(bar,@"Border Color",@"Indigo");
    NSTextTableBlock *a = [view tableCellAt:0], *b = [view tableCellAt:5], *c = [view tableCellAt:11];
    check(a.table==b.table && a.table==c.table && a.verticalAlignment==NSTextBlockMiddleAlignment &&
          [a widthForLayer:NSTextBlockPadding edge:NSMinXEdge]==8 &&
          [b widthForLayer:NSTextBlockPadding edge:NSMinXEdge]==5,@"Independent cell padding and vertical alignment");
    check([c widthForLayer:NSTextBlockBorder edge:NSMaxYEdge]==2 &&
        [[c borderColorForEdge:NSMaxXEdge] isEqual:BLRGB(0x253DA1)],@"Border format covers the whole table");
    [view insertTab:nil]; [view insertTab:nil];
    type(view,@"Depth"); [view insertTab:nil]; type(view,@"12 m");
    NSString *before = [view.string copy];
    [view.undoManager removeAllActions];
    [view insertTab:nil];
    NSTextTableBlock *newCell = [view tableCellAt:view.selectedRange.location];
    check(newCell && newCell.startingRow==2 && !newCell.startingColumn &&
          [newCell widthForLayer:NSTextBlockBorder edge:NSMinXEdge]==2,
          @"Tab on the final cell creates a styled row and moves to its first column");
    [view.undoManager undo];
    check([view.string isEqual:before],@"Undo the added row without changing earlier cells");
    [view.undoManager redo];
    view.selectedRange = NSMakeRange([view.string rangeOfString:@"Depth"].location,0);
    [bar run:@"colRight"];
    check([view tableCellAt:0].table.numberOfColumns==3 && [view tableCellAt:0].backgroundColor &&
          [[view tableCellAt:0] widthForLayer:NSTextBlockPadding edge:NSMinXEdge]==8,
          @"Inserting a column keeps earlier cell formats");
    [bar run:@"deleteCol"];
    check([view tableCellAt:0].table.numberOfColumns==2 && [view.string containsString:@"12 m"],
          @"Column deletion retains original text");
    NSString *body = [view.string copy], *archive = [view encodedDocument:NULL];
    check(archive.length && [view loadBody:body archive:archive] && [view.string isEqual:body],@"Table text survives RTFD");
    a = [view tableCellAt:0];
    check(a.backgroundColor && a.table.numberOfColumns==2 && a.verticalAlignment==NSTextBlockMiddleAlignment &&
          fabs(a.table.contentWidth-99.5)<0.001 && fabs(a.contentWidth-50)<0.001 &&
          [a widthForLayer:NSTextBlockPadding edge:NSMinXEdge]==8 &&
          [a widthForLayer:NSTextBlockBorder edge:NSMaxYEdge]==2 &&
          (fontAt(view,0).fontDescriptor.symbolicTraits & NSFontDescriptorTraitItalic),@"Table styling survives save and reopen");
    for (int i=0; i<3; i++) {
        archive = [view encodedDocument:NULL];
        check(archive.length && [view loadBody:body archive:archive],@"Reopen the table repeatedly");
        a = [view tableCellAt:5];
        check(fabs(a.table.contentWidth-99.5)<0.001 && fabs(a.contentWidth-50)<0.001,
              @"Repeated save cycles cannot inflate proportional table or cell widths");
    }
    [view insertTab:nil];
    check([[view.string substringWithRange:view.selectedRange] isEqual:@"Value"],@"Tab works after reopening a table");
    [bar run:@"selectTable"];
    check(view.selectedRange.location==0 && view.selectedRange.length==view.string.length-1,@"Table selection excludes outside paragraph");
    [bar run:@"deleteTable"];
    check([view.string isEqual:@"\n"],@"Removing a table leaves a normal paragraph");
}

static void checkListEditing(BLWritingView *view, BLFormatBar *bar) {
    [view loadBody:@"" archive:@""];
    type(view,@"*"); type(view,@" ");
    check([view.string isEqual:@"• "] && view.inBulletedList,@"Asterisk and space start a bulleted list");
    type(view,@"A"); [view insertNewline:nil]; [view insertTab:nil]; type(view,@"B");
    check([view.string isEqual:@"• A\n◦ B"],@"Tab creates an open-circle subitem");
    [view insertNewline:nil]; [view insertTab:nil]; type(view,@"C");
    check([view.string isEqual:@"• A\n◦ B\n▪ C"],@"Third-level bullet");
    [view insertNewline:nil]; [view insertNewline:nil];
    check([view.string hasSuffix:@"\n◦ "],@"Return on empty child promotes one level");
    [view insertBacktab:nil];
    check([view.string hasSuffix:@"\n• "],@"Backtab returns to first level");
    [view deleteBackward:nil];
    check([view.string hasSuffix:@"C\n"] && !view.inBulletedList,@"Backspace on empty top-level item ends list");
    type(view,@"Body");
    check([view.currentAttributes[NSParagraphStyleAttributeName] headIndent] == 0,@"Exit list restores paragraph margins");
    [view loadBody:@"First\nSecond\nThird\nFourth" archive:@""];
    [view selectAll:nil]; [view toggleList:YES];
    view.selectedRange = [view.string rangeOfString:@"Second\n3. Third"];
    [view insertTab:nil];
    check([view.string isEqual:@"1. First\na. Second\nb. Third\n2. Fourth"],@"Indent selection and renumber following siblings");
    check([[view.string substringWithRange:view.selectedRange] isEqual:@"Second\nb. Third"],@"Preserve item selection");
    // Close the synthetic event so Undo covers exactly one user command.
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    [view insertBacktab:nil];
    check([view.string isEqual:@"1. First\n2. Second\n3. Third\n4. Fourth"],@"Outdent multiple items");
    [view.undoManager undo];
    check([view.string isEqual:@"1. First\na. Second\nb. Third\n2. Fourth"],@"Undo a whole reindent");
    [view.undoManager redo];
    check([view.string isEqual:@"1. First\n2. Second\n3. Third\n4. Fourth"],@"Redo a whole reindent");
    view.selectedRange = NSMakeRange([view.string rangeOfString:@"cond"].location,0);
    [view insertNewline:nil];
    check([view.string isEqual:@"1. First\n2. Se\n3. cond\n4. Third\n5. Fourth"],@"Split list item and renumber");
    [view deleteBackward:nil];
    check([view.string isEqual:@"1. First\n2. Se\ncond\n1. Third\n2. Fourth"],@"Backspace removes a whole prefix");
    view.selectedRange = NSMakeRange([view.string rangeOfString:@"Third"].location,0);
    [view numberListFrom:0];
    check([view.string hasSuffix:@"3. Third\n4. Fourth"],@"Continue after intervening paragraph");
    [view numberListFrom:8];
    check([view.string hasSuffix:@"8. Third\n9. Fourth"],@"Custom numbering start");
    [view numberListFrom:1];
    check([view.string hasSuffix:@"1. Third\n2. Fourth"],@"Restart numbering at selected item");
    [view loadBody:@"" archive:@""];
    type(view,@"1."); type(view,@" "); type(view,@"First"); [view insertNewline:nil];
    [view insertTab:nil]; type(view,@"Child"); [view insertNewline:nil];
    [view insertTab:nil]; type(view,@"Inner");
    check([view.string isEqual:@"1. First\na. Child\ni. Inner"],@"Automatically nested number styles");
    NSString *original = [view.string copy];
    NSString *archive = [view encodedDocument:NULL];
    check([view loadBody:original archive:archive] && [view.string isEqual:original],@"Restore exact nested list text");
    view.selectedRange = NSMakeRange(view.string.length,0);
    [view insertNewline:nil]; type(view,@"Second");
    check([view.string hasSuffix:@"ii. Second"],@"Roman number and level survive archive");
    [view insertNewline:nil]; [view insertBacktab:nil];
    check([view.string hasSuffix:@"b. "],@"Parent counter survives archive");
    [view insertBacktab:nil]; type(view,@"Last");
    check([view.string hasSuffix:@"2. Last"],@"Resume top-level numbering");
    check([[view textWithoutListMarkersInRange:NSMakeRange(0,view.string.length)] isEqual:@"First\nChild\nInner\nSecond\nLast"],@"Counters ignore markers");
    [view insertLineBreak:nil]; type(view,@"line"); [view insertNewline:nil];
    check([view.string hasSuffix:@"2. Last\u2028line\n3. "],@"Soft return stays in the same item");
    [view insertNewline:nil];
    type(view,@"[]"); type(view,@" "); type(view,@"Box"); [bar run:@"check"];
    check([view.string hasSuffix:@"☑ Box"],@"Automatic checkbox and completion");
    [view insertNewline:nil];
    check([view.string hasSuffix:@"☐ "],@"New checklist item starts unchecked");
    [view loadBody:@"A\nB\nC" archive:@""];
    [view selectAll:nil]; [view toggleList:YES];
    view.selectedRange=NSMakeRange([view.string rangeOfString:@"2. B"].location,5);
    [view deleteBackward:nil];
    check([view.string isEqual:@"1. A\n2. C"],@"Deleting a whole item renumbers its siblings");
    view.selectedRange=NSMakeRange([view.string rangeOfString:@"C"].location,0);
    [view moveLeft:nil]; check(view.selectedRange.location==4,@"Left skips the list marker");
    [view moveRight:nil]; check(view.selectedRange.location==8,@"Right skips the list marker");
    [view moveLeft:nil]; [view deleteForward:nil];
    check([view.string isEqual:@"1. AC"],@"Forward delete joins items without a leftover marker");
    [view loadBody:@"Email me at 1." archive:@""];
    view.selectedRange=NSMakeRange(view.string.length,0);
    type(view,@" ");
    check([view.string isEqual:@"Email me at 1. "] && !view.inNumberedList,@"No autolist in mid-sentence");
    [view loadBody:@"A\nB" archive:@""];
    [view selectAll:nil];
    NSMenu *lists = [[bar formatMenu] itemWithTitle:@"Bullets & Numbering"].submenu;
    NSMenu *styles = [lists itemWithTitle:@"Number Style"].submenu;
    [styles performActionForItemAtIndex:[styles indexOfItemWithTitle:@"A.   B.   C."]];
    check([view.string isEqual:@"A. A\nB. B"],@"Pick an alphabetic list from the Format menu");
}

static void checkLists(BLWritingView *view) {
    [view loadBody:@"First\nSecond" archive:@""];
    view.selectedRange = NSMakeRange(0, view.string.length);
    [view toggleList:NO];
    check([view.string isEqualToString:@"• First\n• Second"], @"Bullets");
    [view toggleList:YES];
    check([view.string isEqualToString:@"1. First\n2. Second"], @"Switch to numbering");
    view.selectedRange = NSMakeRange(view.string.length, 0);
    [view insertNewline:nil];
    check([view.string hasSuffix:@"\n3. "], @"Continue list");
    [view insertNewline:nil];
    check([view.string hasSuffix:@"Second\n"], @"Exit list");
    [view changePointSize:22];
    [view insertText:@"Next" replacementRange:NSMakeRange(NSNotFound, 0)];
    check(fontAt(view, view.string.length - 1).pointSize == 22, @"Set the font size before typing");
    [view insertText:@"!" replacementRange:NSMakeRange(NSNotFound, 0)];
    BOOL reduced = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    check(view.animatingCaret != reduced, @"Caret honors Reduce Motion");
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.25]];
    check(view.animatingCaret != reduced, @"Caret stays steady between keystrokes");
    NSView *caret = [view valueForKey:@"movingCaret"];
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.45]];
    check(!caret.hidden && !view.shouldDrawInsertionPoint, @"A single caret stays solid between keystrokes");
    [view insertText:@"a" replacementRange:NSMakeRange(NSNotFound,0)];
    check(caret == [view valueForKey:@"movingCaret"] && !caret.hidden, @"Same caret on the next character");
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1.25]];
    check(!view.animatingCaret && !caret.hidden, @"Idle caret remains on the same layer");
    [view deleteBackward:nil];
    check(view.animatingCaret != reduced, @"Animate backspace");
}

static void checkImages(BLWritingView *view, BLFormatBar *bar) {
    [view loadBody:@"Image\n" archive:@""];
    view.selectedRange = NSMakeRange(view.string.length, 0);
    check([view insertImage:BLMark(480, 0)], @"Insert picture");
    NSUInteger index = view.string.length - 1;
    NSMenu *menu = [bar contextMenu:[[NSMenu alloc] init] atIndex:index];
    NSMenu *sizes = [menu itemWithTitle:@"Image Size"].submenu;
    check(sizes && [menu itemWithTitle:@"Remove Image"], @"Image context menu");
    [sizes performActionForItemAtIndex:[sizes indexOfItemWithTitle:@"Medium"]];
    NSString *body = [view.string copy];
    NSString *archive = [view encodedDocument:NULL];
    check([view loadBody:body archive:archive], @"Reopen embedded picture");
    NSTextAttachment *picture = [view.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL];
    check(picture.attachmentCell.cellSize.width == 340, @"Saved image size");
    NSRect frame = [picture.attachmentCell cellFrameForTextContainer:view.textContainer
        proposedLineFragment:NSMakeRect(0, 0, 160, 20) glyphPosition:NSZeroPoint characterIndex:index];
    check(frame.size.width <= 160 && frame.size.width == frame.size.height, @"Fit image proportionally to narrow text");
    [view selectImageAtIndex:index];
    NSRect bounds = view.selectedImageRect;
    NSPoint corner = NSMakePoint(NSMaxX(bounds),NSMaxY(bounds));
    NSPoint smaller = NSMakePoint(corner.x-65,corner.y-65);
    [view mouseDown:mouse(view,NSEventTypeLeftMouseDown,corner)];
    [view mouseDragged:mouse(view,NSEventTypeLeftMouseDragged,smaller)];
    check(picture.attachmentCell.cellSize.width < 300, @"Live resize from a corner");
    [view mouseUp:mouse(view,NSEventTypeLeftMouseUp,smaller)];
    NSTextAttachment *resized = [view.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL];
    CGFloat finalWidth = resized.attachmentCell.cellSize.width;
    check(finalWidth < 300 && finalWidth > 250, @"Commit the drag");
    [view.undoManager undo];
    picture = [view.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL];
    check(picture.attachmentCell.cellSize.width == 340, @"One undo restores the original size");
    [view.undoManager redo];
    archive = [view encodedDocument:NULL];
    check([view loadBody:body archive:archive], @"Reopen dragged picture");
    picture = [view.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL];
    check(picture.attachmentCell.cellSize.width == finalWidth, @"The dragged width survives saving");
    NSFileWrapper *export = [view exportDocumentWithTitle:@"Example" date:@"Today" error:NULL];
    check(export.isDirectory && export.fileWrappers.count == 2, @"Export RTF and the original picture");

    NSImage *source=BLMark(144,0);
    NSBitmapImageRep *dense=[[NSBitmapImageRep alloc] initWithCGImage:[source CGImageForProposedRect:NULL context:nil hints:nil]];
    dense.size=NSMakeSize(72,72);
    NSImage *retina=[[NSImage alloc] initWithSize:dense.size];
    [retina addRepresentation:dense];
    [view loadBody:@"" archive:@""];
    check([view insertImage:retina],@"Insert a high-density image");
    view.selectedRange=NSMakeRange(0,1);
    check(NSWidth(view.selectedImageRect)==72 && dense.pixelsWide>=144,@"High-density pixels don't double the image's size on paper");
    check([view loadBody:view.string.copy archive:[view encodedDocument:NULL]],@"Reopen a high-density image");
    [view selectImageAtIndex:0];
    check(NSWidth(view.selectedImageRect)==72,@"Image width in points survives reopening");
}

static void checkPaper(BLWritingView *view, BLFormatBar *bar) {
    view.drawsBackground = NO;
    view.verticallyResizable = view.horizontallyResizable = YES;
    view.minSize = NSZeroSize;
    view.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    [view fitDocumentToSize:NSMakeSize(760,400)];
    [view loadBody:@"" archive:@""];
    check([view.paperName isEqual:@"Letter"] && NSEqualSizes(view.paperSize,NSMakeSize(612,792)) &&
        [view.typingAttributes[NSFontAttributeName] pointSize] == 11, @"New documents start in 11 pt on Letter paper");
    check(view.textContainer.size.width == 504 && NSHeight(view.frame) == 824, @"Letter page and margins");
    NSMenu *paper = [bar.documentMenus[1] itemWithTitle:@"Page Layout"].submenu;
    check(paper && [paper itemWithTitle:@"Letter"].state == NSControlStateValueOn,@"View menu shows the current page size");
    [paper performActionForItemAtIndex:[paper indexOfItemWithTitle:@"A4"]];
    check(fabs(view.paperSize.width-595.28)<0.01 && fabs(view.paperSize.height-841.89)<0.01,@"Select A4 from View");
    NSString *archive = [view encodedDocument:NULL];
    check(archive.length && [view loadBody:@"" archive:archive] && [view.paperName isEqual:@"A4"],@"A blank document remembers its page size");
    [view loadBody:@"First sheet\fSecond sheet" archive:@""];
    NSUInteger second = [view.string rangeOfString:@"Second"].location;
    NSUInteger glyph = [view.layoutManager glyphIndexForCharacterAtIndex:second];
    NSRect start = [view.layoutManager lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
    check(NSMinY(start)==808 && NSHeight(view.frame)==1632,@"A manual page break starts a second sheet");
    NSPrintInfo *info = [NSPrintInfo.sharedPrintInfo copy];
    NSView *print = [view printViewWithInfo:info];
    NSRange range;
    BOOL known=[print knowsPageRange:&range];
    check(known && NSEqualRanges(range,NSMakeRange(1,2)) &&
        fabs(info.paperSize.width-view.paperSize.width)<0.01 && fabs(info.paperSize.height-view.paperSize.height)<0.01 &&
        NSMinY([print rectForPage:2])==NSMinY(start),
        [NSString stringWithFormat:@"Editor and print use the same paper and page break. Pages %@, print %@, screen %@, break %.1f / %.1f",
        NSStringFromRange(range),NSStringFromSize(info.paperSize),NSStringFromSize(view.paperSize),NSMinY([print rectForPage:2]),NSMinY(start)]);
    [view choosePaper:@"Pageless"];
    check(NSEqualSizes(view.paperSize,NSZeroSize) && NSHeight(view.frame)==400,@"Pageless removes sheet gaps");
    [view fitDocumentToSize:NSMakeSize(320,400)];
    check(view.textContainer.size.width < 320 && NSWidth(view.frame)==320,@"Pageless reflows in a narrow window");
    [view.undoManager undo];
    check([view.paperName isEqual:@"Letter"] && NSHeight(view.frame)==1632,@"Undo restores page layout");
    [view.undoManager redo];
    archive = [view encodedDocument:NULL];
    check([view loadBody:view.string archive:archive] && [view.paperName isEqual:@"Pageless"] &&
          [view.string isEqual:@"First sheet\fSecond sheet"],@"Pageless state and manual page breaks survive re-opening");
    NSString *many = [@"" stringByPaddingToLength:3000 withString:@"A paragraph with some text.\n" startingAtIndex:0];
    [view loadBody:many archive:@""];
    [view insertText:@"A new paragraph.\n" replacementRange:NSMakeRange(0,0)];
    check(NSHeight(view.frame) > 2*view.paperSize.height,@"Long text creates additional sheets");
    for (NSUInteger i=0; i<view.layoutManager.numberOfGlyphs;) {
        NSRange run;
        NSRect line = [view.layoutManager lineFragmentRectForGlyphAtIndex:i effectiveRange:&run];
        check(fmod(NSMinY(line),808) + NSHeight(line) <= 684.01, @"Each line fits within the margins");
        i = NSMaxRange(run);
    }
    [view insertText:@"One line." replacementRange:NSMakeRange(0,view.string.length)];
    check(NSHeight(view.frame)==824,@"Shortening a document removes empty trailing pages");
}

#import <PDFKit/PDFKit.h>
#import "pageelements.inc"
#import "documentoptions.inc"
#import "documentperformance.inc"
#import "publication9.inc"
#import "datacells9.inc"
#import "figures9.inc"

@interface BLWritingView (NoteChecks)
- (BOOL)updateNote:(NSDictionary *)item mode:(NSString *)mode repeatAt:(NSUInteger)location;
@end
static void checkFootnotes(BLWritingView *view,BLFormatBar *bar) {
    [view loadBody:@"First. Second." archive:@""];
    check([bar.insertMenu itemWithTitle:@"Footnote…"]!=nil,@"Footnote insertion is available in Documents");
    check([view putFootnote:@"Later note" range:NSMakeRange(view.string.length,0)],@"Append a linked note");
    check([view putFootnote:@"Earlier note" range:NSMakeRange(0,6)],@"Selected text remains intact when attaching a note");
    NSArray *notes=view.linkedFootnotes;
    check(notes.count==2 && [notes[0][@"text"] isEqual:@"Earlier note"] && [view.string hasPrefix:@"First."],@"Notes stay in text order");
    NSUInteger second=[notes[1][@"range"] rangeValue].location;
    NSTextAttachment *attachment=[view.textStorage attribute:NSAttachmentAttributeName atIndex:second effectiveRange:NULL];
    check([[(id)attachment.attachmentCell valueForKey:@"number"] integerValue]==2,@"Inserting a note above another renumbers it");
    NSString *archive=[view encodedDocument:NULL];
    check(archive.length && [view loadBody:view.string archive:archive] && view.linkedFootnotes.count==2 &&
        [view.linkedFootnotes[1][@"text"] isEqual:@"Later note"],@"RTFD save and reopen preserves both references and note text");
    NSRange first=[view.linkedFootnotes.firstObject[@"range"] rangeValue];
    check([view putFootnote:@"" range:first] && view.linkedFootnotes.count==1,@"Remove only the selected note");
    NSAttributedString *result=[view flowingNotesForText:view.textStorage];
    check([result.string containsString:@"[1]  Later note"] && ![result.string containsString:@"Earlier note"],@"Printed notes renumber when an earlier reference is removed");
    [view loadBody:@"Chapter one.\fChapter two." archive:@""];
    check([view putFootnote:@"Shared note" range:NSMakeRange(3,0)],@"Create a shared note");
    NSDictionary *item=view.linkedFootnotes.firstObject;
    check([view updateNote:item mode:@"work" repeatAt:view.string.length],@"Add a linked endnote");
    NSString *savedNotes=[view encodedDocument:NULL];
    check([view loadBody:@"" archive:savedNotes] && view.linkedFootnotes.count==2,@"Endnote references survive save and reload");
    check([view.linkedFootnotes[0][@"id"] isEqual:view.linkedFootnotes[1][@"id"]],@"Both pointers retain the same note ID");
    NSView *endProof=[view printViewWithInfo:NSPrintInfo.sharedPrintInfo.copy];
    check(![pageOutput(endProof,1) containsString:@"Shared note"] && [pageOutput(endProof,2) containsString:@"Shared note"],@"Endnote prints once on the last page");
    PDFDocument *mixedProof=[[PDFDocument alloc] initWithData:view.sectionPDF];
    check(mixedProof.pageCount==2 && ![[mixedProof pageAtIndex:0].string containsString:@"Shared note"] &&
        [[mixedProof pageAtIndex:1].string containsString:@"Shared note"],@"Endnotes cross composed sections without duplicate bodies");
    check([view putFootnote:@"Updated" range:[view.linkedFootnotes[0][@"range"] rangeValue]] &&
          [view.linkedFootnotes[1][@"text"] isEqual:@"Updated"],@"Updating a note refreshes every reference");
    check([view updateNote:view.linkedFootnotes[1] mode:@"page" repeatAt:NSNotFound] &&
          [view.linkedFootnotes[0][@"mode"] isEqual:@"page"],@"Convert both references back to a footnote");
    [view loadBody:@"First. Second." archive:@""];
    [view putFootnote:@"Later note" range:NSMakeRange(6,0)];
    NSView *shortProof=[view printViewWithInfo:NSPrintInfo.sharedPrintInfo.copy];
    PDFDocument *proof=[[PDFDocument alloc] initWithData:[shortProof dataWithPDFInsideRect:[shortProof rectForPage:1]]];
    PDFPage *firstPage=[proof pageAtIndex:0];
    NSRect noteBox=[[firstPage selectionForRange:[firstPage.string rangeOfString:@"Later note"]] boundsForPage:firstPage];
    check([firstPage.string containsString:@"Later note"] && NSMaxY(noteBox)<80 && NSHeight(noteBox)>0,
          @"Printed note occupies the bottom of the reference sheet");
    NSString *many=[@"" stringByPaddingToLength:24000 withString:@"A long note with details. " startingAtIndex:0];
    check([view putFootnote:many range:[view.linkedFootnotes.firstObject[@"range"] rangeValue]],@"Edit a long note");
    NSRange pages;
    NSView *print=[view printViewWithInfo:NSPrintInfo.sharedPrintInfo.copy];
    check([print knowsPageRange:&pages] && pages.length>2,@"Long notes flow over multiple output pages");
    [view loadBody:@"" archive:@""];
}

@interface BLWritingView (WrapProbe)
- (void)wrapPicture:(NSString *)mode gap:(NSInteger)gap;
- (NSUInteger)indexAtPoint:(NSPoint)point;
@end
static void checkImageWrapping(BLWritingView *view) {
    NSString *body=[@"The river rolled into the sea. " stringByPaddingToLength:2600 withString:@"The river rolled into the sea. " startingAtIndex:0];
    [view loadBody:body archive:@""];
    [view fitDocumentToSize:NSMakeSize(760,400)];
    view.selectedRange=NSMakeRange(0,0);
    check([view insertImage:BLMark(128,0)],@"Insert a wrap probe");
    [view selectImageAtIndex:0];
    NSMenu *wrap=[view.imageMenu itemWithTitle:@"Text Wrapping"].submenu;
    check([wrap itemWithTitle:@"Inline"].state==NSControlStateValueOn && [wrap itemWithTitle:@"Square"]!=nil,@"Image wrapping menu");
    [wrap performActionForItemAtIndex:[wrap indexOfItemWithTitle:@"Square"]];
    NSRect image=view.selectedImageRect;
    NSRect first=[view.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL];
    NSRect last=[view.layoutManager lineFragmentRectForGlyphAtIndex:view.layoutManager.numberOfGlyphs-1 effectiveRange:NULL];
    check(NSMinX(first)>=NSMaxX(image)-view.textContainerOrigin.x+7 && NSMinX(last)<1 && NSMinY(first)<NSHeight(image),[NSString stringWithFormat:@"Square text beside %@ then full width. %@ and %@",NSStringFromRect(image),NSStringFromRect(first),NSStringFromRect(last)]);
    check([view indexAtPoint:NSMakePoint(NSMidX(image),NSMidY(image))]==0,@"Floating image is selectable");
    [view wrapPicture:@"square" gap:20];
    check(NSMinX([view.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL])>=NSMinX(first)+23,@"Change wrapping margin");
    NSString *archive=[view encodedDocument:NULL];
    check([view loadBody:view.string.copy archive:archive],@"Reopen image wrapping");
    [view selectImageAtIndex:0];
    check([view.currentAttributes[@"BLImageWrap"] isEqual:@"square"] && [view.currentAttributes[@"BLImageGap"] integerValue]==20,@"Persist wrapping mode and spacing");
    NSView *print=[view printViewWithInfo:NSPrintInfo.sharedPrintInfo.copy];
    NSTextContainer *pages=[print valueForKey:@"pages"];
    NSRect printed=[pages.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL];
    check(NSMinX(printed)>=NSMinX(first)+23,@"Printed text uses the same square margin");
    [view choosePaper:@"Pageless"];
    [view fitDocumentToSize:NSMakeSize(480,380)];
    check(NSMinX([view.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL])>=NSMinX(first)+23,@"Pageless layout wraps text beside the picture");
    [view fitDocumentToSize:NSMakeSize(174,380)];
    check(NSMinY([view.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL])>=NSHeight(view.selectedImageRect),@"A narrow column clears the image");
    [view choosePaper:@"Letter"];
    [view fitDocumentToSize:NSMakeSize(760,400)];
    [view selectImageAtIndex:0];
    [view wrapPicture:@"block" gap:12];
    NSRect below=[view.layoutManager lineFragmentRectForGlyphAtIndex:1 effectiveRange:NULL];
    check(NSMinY(below)>=NSHeight(view.selectedImageRect)+23 && NSMinX(below)<1,@"Top and bottom text resumes below the image");
    [view wrapPicture:@"inline" gap:0];
    check(!view.currentAttributes[@"BLImageWrap"] && NSHeight(view.selectedImageRect)>100,@"Inline layout restored");
    [view loadBody:@"before after" archive:@""];
    view.selectedRange=NSMakeRange(6,0); [view insertImage:BLMark(128,0)]; [view selectImageAtIndex:6];
    NSString *original=view.string.copy;
    [view wrapPicture:@"square" gap:7]; [view wrapPicture:@"inline" gap:0];
    check([original isEqual:view.string],@"Return inline without leftover paragraph boundaries");
}

#import "revision.inc"
#import "document-layout.inc"
int main(void) {
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window = [[BLPageFixtureWindow alloc] initWithContentRect:NSMakeRect(0, 0, 800, 600)
            styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLWritingView *view = [[BLWritingView alloc] initWithFrame:NSMakeRect(0, 0, 800, 500)];
        view.entryUndoManager = [[NSUndoManager alloc] init];
        view.richText = YES;
        view.importsGraphics = YES;
        view.allowsUndo = YES;
        (void)view.layoutManager;
        BLFormatBar *bar = [[BLFormatBar alloc] initWithEditor:view];
        [window.contentView addSubview:view];
        [window.contentView addSubview:bar];
        [window makeFirstResponder:view];
        checkExamples(view,bar);
        checkFormatting(view, bar);
        checkShortcuts(view);
        checkLists(view);
        checkListEditing(view,bar);
        checkTables(view,bar);
        checkParagraphSpacing(view,bar);
        checkLineLayout(view,bar);
        checkImages(view, bar);
        checkPaper(view, bar);
        checkImageWrapping(view);
        checkPageElements(view,bar);
        checkFootnotes(view,bar);
        checkWritingOptions(view,bar);
        checkPerformancePaths(view);
        checkRevision(view);
        checkPublicationTools(view,bar);
        checkTableData(view,bar);
        checkFigureTools(view,bar);
        check(bar.documentMenus.count == 6, @"Compact editor command menus");
        for (NSInteger width = 360; width <= 1600; width += 5) {
            bar.frame = NSMakeRect(0, 500, width, 48);
            [bar layoutSubtreeIfNeeded];
            for (NSView *control in bar.subviews) {
                check(control.hidden || NSContainsRect(bar.bounds, control.frame), @"Visible controls fit the toolbar");
                check(![control isKindOfClass:NSPopUpButton.class] && ![control isKindOfClass:NSComboBox.class],
                      @"All toolbar menus are custom");
            }
        }
        puts("Native editor tests passed.");
    }
    return 0;
}
