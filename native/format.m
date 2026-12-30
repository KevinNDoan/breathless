#import "editor.h"
#import "appearance.h"
#import "dialogs.h"
#import "glass.h"

// Keep the editor's undo, selection and change notification paths common to
// text typed by the user and structured edits made from the command bar.
@interface BLWritingView (FormattingOperations)
- (NSTextAttachment *)dataChart:(NSArray *)values labels:(NSArray *)labels title:(NSString *)title;
- (void)inspectRanges:(NSArray *)results title:(NSString *)title;
- (void)applyStyleRecord:(NSDictionary *)record toRange:(NSRange)range level:(NSInteger)level;
- (void)transformRange:(NSRange)range name:(NSString *)name transform:(void (^)(NSMutableDictionary *attrs))change;
- (BOOL)replaceRange:(NSRange)range with:(NSAttributedString *)text name:(NSString *)name;
- (void)updateParagraph:(NSString *)name change:(void (^)(NSMutableParagraphStyle *style))change;
@end

// RTF does not store local annotations. Preserve their UTF-16 ranges in
// separate private RTFD members so older documents still read correctly.
NSString *const BLBookmarkAttribute = @"BLBookmark";
static NSDictionary<NSString *, NSString *> *annotationMembers(void) {
    return @{NSToolTipAttributeName:@"breathless-comments.json",BLBookmarkAttribute:@"breathless-bookmarks.json",
             @"BLEquation":@"breathless-equations.json",
             @"BLPassageLanguage":@"breathless-passage-language.json",
             @"BLIndexMark":@"breathless-index-tag.json", @"BLImageFile":@"breathless-image-files.json",@"BLImageLink":@"breathless-linked-originals.json",
             @"BLImageFamily":@"breathless-consolidated.json",@"BLDrawing":@"breathless-drawings.json",@"BLDrawingBase":@"breathless-layer-sources.json",
             @"BLImageWrap":@"breathless-image-wrap.json",@"BLImageGap":@"breathless-image-gap.json",
             @"BLWrapBoundary":@"breathless-wrap-boundary.json",
             @"BLCellID":@"breathless-cell-identities.json",@"BLFormula":@"breathless-formulas.json",
             @"BLDecimal":@"breathless-decimals.json",@"BLValidation":@"breathless-validation.json",
             @"BLField":@"breathless-form-fields.json", @"BLWatermark":@"breathless-watermark.json", @"BLRequestedFont":@"breathless-requested-font.json", @"BLGrid":@"breathless-grid.json",@"BLHanging":@"breathless-optical.json",
             @"BLRuby":@"breathless-ruby.json",@"BLTranslation":@"breathless-translation.json",
             @"BLDropSpan":@"breathless-initial-spans.json",@"BLDrop":@"breathless-initials.json",@"BLVariations":@"breathless-type-axes.json",
             @"BLOddPage":@"breathless-odd-page.json",@"BLBalance":@"breathless-balanced.json",
             @"BLSectionLayout":@"breathless-section-layout.json",
             @"BLNoteMode":@"breathless-note-modes.json",@"BLNoteID":@"breathless-note-identities.json",
             @"BLMergedCellEnd":@"breathless-merged-cells.json",
             @"BLFigure":@"breathless-figures.json",@"BLFigureReference":@"breathless-figure-references.json",@"BLContentsLabel":@"breathless-contents.json",@"BLKeepNext":@"breathless-keep-next.json",@"BLKeepTogether":@"breathless-together.json",
             @"BLWidowControl":@"breathless-widows.json",@"BLTableHeader":@"breathless-table-headers.json",@"BLKeepRow":@"breathless-table-flow.json",
             @"BLSpellingExclude":@"breathless-spell-exceptions.json",@"BLImageDescription":@"breathless-alt.json",@"BLImageDecorative":@"breathless-decorative.json",
             @"BLImageAngle":@"breathless-turn-angle.json",@"BLImageTurnBase":@"breathless-turn-base.json",
             @"BLImageOriginalWidth":@"breathless-original-width.json",
             @"BLImageOriginal":@"breathless-uncropped.json",@"BLPDFSource":@"breathless-pdf-originals.json",
             @"BLPDFPage":@"breathless-pdf-pages.json"};
}

void BLStoreComments(NSAttributedString *text, NSFileWrapper *package) {
    [annotationMembers() enumerateKeysAndObjectsUsingBlock:^(NSString *key, NSString *member, BOOL *stop) {
        (void)stop;
        NSMutableArray *notes = [NSMutableArray array];
        [text enumerateAttribute:key inRange:NSMakeRange(0,text.length) options:0
            usingBlock:^(NSString *note, NSRange range, BOOL *done) {
                (void)done;
                if ([note isKindOfClass:NSString.class] && note.length) {
                    if ([key isEqual:@"BLImageOriginal"]) {
                        NSString *family=[text attribute:@"BLImageFamily" atIndex:range.location effectiveRange:NULL];
                        NSUUID *uuid=family ? [[NSUUID alloc] initWithUUIDString:family] : nil;
                        if (uuid) {
                            NSString *filename=[@"breathless-master-" stringByAppendingString:uuid.UUIDString];
                            NSData *bytes=[[NSData alloc] initWithBase64EncodedString:note options:0];
                            NSFileWrapper *existing=package.fileWrappers[filename];
                            if (!existing && bytes.length) [package addRegularFileWithContents:bytes preferredFilename:filename];
                            if (bytes.length && (!existing || (existing.isRegularFile && [existing.regularFileContents isEqual:bytes])))
                                note=[@"@" stringByAppendingString:uuid.UUIDString];
                        }
                    }
                    [notes addObject:@[@(range.location),@(range.length),note]];
                }
            }];
        if (!notes.count) return;
        NSData *json = [NSJSONSerialization dataWithJSONObject:notes options:0 error:NULL];
        if (json) [package addRegularFileWithContents:json preferredFilename:member];
    }];
}

void BLRestoreComments(NSMutableAttributedString *document, NSFileWrapper *package) {
    if (!document.length) return;
    [annotationMembers() enumerateKeysAndObjectsUsingBlock:^(NSString *key, NSString *name, BOOL *stop) {
        (void)stop;
        NSFileWrapper *member = package.fileWrappers[name];
        if (!member.isRegularFile) return;
        id notes = [NSJSONSerialization JSONObjectWithData:member.regularFileContents options:0 error:NULL];
        if (![notes isKindOfClass:NSArray.class]) return;
        for (id note in notes) {
            if (![note isKindOfClass:NSArray.class] || [note count] != 3 ||
                ![note[0] isKindOfClass:NSNumber.class] || ![note[1] isKindOfClass:NSNumber.class] ||
                ![note[2] isKindOfClass:NSString.class] || ![note[2] length]) continue;
            NSRange range = NSMakeRange([note[0] unsignedIntegerValue],[note[1] unsignedIntegerValue]);
            if (!range.length || range.location >= document.length || range.length > document.length-range.location) continue;
            NSString *value=note[2];
            if ([key isEqual:@"BLImageOriginal"] && [value hasPrefix:@"@"]) {
                NSUUID *uuid=[[NSUUID alloc] initWithUUIDString:[value substringFromIndex:1]];
                if (!uuid) continue;
                NSFileWrapper *master=package.fileWrappers[[@"breathless-master-" stringByAppendingString:uuid.UUIDString]];
                if (!master.isRegularFile) continue;
                value=[master.regularFileContents base64EncodedStringWithOptions:0];
            }
            [document addAttribute:key value:value range:range];
        }
    }];
}

// Command identifiers are shared by the toolbar, overflow, tool finder,
// document menus and right-click actions. NSMenu only holds descriptors.
static NSArray<NSString *> *command(NSString *key) {
    static NSDictionary<NSString *,NSArray<NSString *> *> *items;
    if (!items) items = @{
        @"search":@[@"Search the menus",@"magnifyingglass",@"⌥/"],
        @"undo":@[@"Undo",@"arrow.uturn.backward",@"⌘z"],
        @"redo":@[@"Redo",@"arrow.uturn.forward",@"⌘y"],
        @"cut":@[@"Cut",@"scissors",@"⌘x"],
        @"copy":@[@"Copy",@"doc.on.doc",@"⌘c"],
        @"paste":@[@"Paste",@"doc.on.clipboard",@"⌘v"],
        @"plain":@[@"Paste and Match Style",@"textformat",@"⇧⌘v"],
        @"special":@[@"Paste Special…",@"doc.on.clipboard",@"⌃⌘v"],
        @"select":@[@"Select All",@"selection.pin.in.out",@"⌘a"],
        @"delete":@[@"Delete Selection",@"delete.left"],
        @"find":@[@"Find…",@"magnifyingglass",@"⌘f"],
        @"replace":@[@"Find and Replace…",@"arrow.triangle.2.circlepath",@"⌃h"],
        @"goto":@[@"Go to Line…",@"text.line.first.and.arrowtriangle.forward",@"⌥⌘g"],
        @"print":@[@"Print…",@"printer",@"⌘p"],
        @"spelling":@[@"Spelling and Grammar",@"textformat.abc"],
        @"nextError":@[@"Next Spelling Error",@"text.badge.checkmark",@"⌥⌘l"],
        @"continuous":@[@"Check Spelling While Typing",@"checkmark.circle"],
        @"grammar":@[@"Check Grammar With Spelling",@"character.book.closed"],
        @"correct":@[@"Correct Spelling Automatically",@"wand.and.stars"],
        @"smartQuotes":@[@"Smart Quotes",@"quote.opening"],
        @"smartDashes":@[@"Smart Dashes",@"minus"],
        @"smartLinks":@[@"Detect Links",@"link"],
        @"liveCount":@[@"Show Word Count",@"number"],
        @"count":@[@"Word Count…",@"number"],
        @"history":@[@"Version History…",@"clock.arrow.circlepath",@"⌥⇧⌘h"],
        @"setDate":@[@"Change Date…",@"calendar"],
        @"shortcuts":@[@"Keyboard Shortcuts…",@"keyboard",@"⌘/"],
        @"paint":@[@"Paint Format",@"paintbrush"],
        @"copyFormat":@[@"Copy Formatting",@"paintbrush",@"⌥⌘c"],
        @"pasteFormat":@[@"Paste Formatting",@"paintbrush.fill",@"⌥⌘v"],
        @"zoom":@[@"Zoom",@"magnifyingglass"],
        @"paper":@[@"Page Layout",@"doc.plaintext"],
        @"zoomIn":@[@"Zoom In",@"plus.magnifyingglass",@"⌘+"],
        @"zoomOut":@[@"Zoom Out",@"minus.magnifyingglass",@"⌘−"],
        @"actual":@[@"Reset Zoom",@"1.magnifyingglass",@"⌘0"],
        @"fold":@[@"Hide Toolbar",@"chevron.up",@"⌥⌘r"],
        @"fullscreen":@[@"Toggle Full Screen",@"arrow.up.left.and.arrow.down.right",@"⌃⌘f"],
        @"ruler":@[@"Show Ruler",@"ruler"],
        @"invisibles":@[@"Show Nonprinting Characters",@"paragraphsign"],
        @"outline":@[@"Document Outline",@"list.bullet.indent"],
        @"bookmark":@[@"Add Bookmark…",@"bookmark"],
        @"bookmarks":@[@"Bookmarks",@"bookmark"],
        @"removeBookmark":@[@"Remove Bookmark",@"bookmark.slash"],
        @"contents":@[@"Table of Contents",@"list.number"],
        @"goHeading":@[@"Go to Heading",@"arrow.right.circle"],
        @"style":@[@"Paragraph Style",@"paragraphsign"],
        @"font":@[@"Font",@"textformat",@"⌘d"],
        @"size":@[@"Font Size",@"textformat.size"],
        @"plus":@[@"Increase Font Size",@"plus",@"⌘]"],
        @"minus":@[@"Decrease Font Size",@"minus",@"⌘["],
        @"customSize":@[@"Custom Font Size…",@"textformat.size"],
        @"bold":@[@"Bold",@"bold",@"⌘b"],
        @"italic":@[@"Italic",@"italic",@"⌘i"],
        @"underline":@[@"Underline",@"underline",@"⌘u"],
        @"strike":@[@"Strikethrough",@"strikethrough",@"⇧⌘x"],
        @"sub":@[@"Subscript",@"textformat.subscript",@"⇧⌘−"],
        @"super":@[@"Superscript",@"textformat.superscript",@"⌃⇧="],
        @"upper":@[@"UPPERCASE",@"textformat.abc"],
        @"lower":@[@"lowercase",@"textformat.abc"],
        @"titleCase":@[@"Title Case",@"textformat"],
        @"color":@[@"Text Color",@"textformat"],
        @"highlight":@[@"Highlight Color",@"highlighter"],
        @"align":@[@"Alignment",@"text.alignleft"],
        @"spacing":@[@"Line & Paragraph Spacing",@"arrow.up.and.down.text.horizontal"],
        @"spaceBefore":@[@"Space Before Paragraph",@"arrow.up.to.line"],
        @"spaceAfter":@[@"Space After Paragraph",@"arrow.down.to.line"],
        @"customSpacing":@[@"Custom Line Spacing…",@"arrow.up.and.down"],
        @"rtl":@[@"Right-to-Left Paragraph",@"text.alignright"],
        @"ltr":@[@"Left-to-Right Paragraph",@"text.alignleft"],
        @"checklist":@[@"Checklist",@"checklist",@"⇧⌘9"],
        @"check":@[@"Check or Uncheck Item",@"checkmark.square"],
        @"bullets":@[@"Bulleted List",@"list.bullet",@"⇧⌘8"],
        @"numbers":@[@"Numbered List",@"list.number",@"⇧⌘7"],
        @"outdent":@[@"Decrease Indent",@"decrease.indent",@"⇧⌘m"],
        @"indent":@[@"Increase Indent",@"increase.indent",@"⌃⇧m"],
        @"hanging":@[@"Add Hanging Indent",@"text.alignleft",@"⌘t"],
        @"hangingLess":@[@"Remove Hanging Indent",@"text.alignleft",@"⇧⌘t"],
        @"clear":@[@"Clear Formatting",@"eraser"],
        @"comment":@[@"Add Comment…",@"text.bubble",@"⌥⌘m"],
        @"comments":@[@"Comments",@"bubble.left.and.bubble.right"],
        @"removeComment":@[@"Remove Comment",@"trash"],
        @"link":@[@"Insert Link…",@"link",@"⌘k"],
        @"unlink":@[@"Remove Link",@"link.badge.minus"],
        @"image":@[@"Insert Image…",@"photo"],
        @"imageSize":@[@"Image Size",@"arrow.up.left.and.arrow.down.right"],
        @"width":@[@"Custom Width…",@"ruler"],
        @"deleteImage":@[@"Remove Image",@"trash"],
        @"table":@[@"Table",@"tablecells"],
        @"customTable":@[@"Custom Table…",@"tablecells"],
        @"cellFill":@[@"Cell Fill",@"paintpalette"],
        @"cellPadding":@[@"Cell Padding",@"rectangle.inset.filled"],
        @"cellAlignment":@[@"Vertical Alignment",@"arrow.up.and.down.text.horizontal"],
        @"tableBorder":@[@"Table Borders",@"square.dashed"],
        @"tableStroke":@[@"Border Color",@"pencil.tip"],
        @"selectCell":@[@"Select Cell",@"rectangle"],
        @"selectRow":@[@"Select Row",@"rectangle.split.3x1"],
        @"selectTable":@[@"Select Table",@"tablecells"],
        @"rowAbove":@[@"Insert Row Above",@"rectangle.badge.plus"],
        @"rowBelow":@[@"Insert Row Below",@"rectangle.badge.plus"],
        @"colLeft":@[@"Insert Column Left",@"rectangle.badge.plus"],
        @"colRight":@[@"Insert Column Right",@"rectangle.badge.plus"],
        @"deleteRow":@[@"Delete Row",@"rectangle.badge.minus"],
        @"deleteCol":@[@"Delete Column",@"rectangle.badge.minus"],
        @"deleteTable":@[@"Delete Table",@"trash"],
        @"date":@[@"Date",@"calendar"],
        @"time":@[@"Time",@"clock"],
        @"symbol":@[@"Special Characters",@"character"],
        @"unicode":@[@"Insert Unicode Character…",@"number"],
        @"equation":@[@"Equation…",@"function"],
        @"math":@[@"Math Symbols",@"function"],
        @"divider":@[@"Horizontal Line",@"minus"],
        @"code":@[@"Code Block",@"chevron.left.forwardslash.chevron.right"],
        @"lineBreak":@[@"Line Break",@"return"],
        @"pageBreak":@[@"Page Break",@"doc.badge.plus"],
        @"overflow":@[@"More tools",@"chevron.right.2"]
    };
    return items[key];
}

static NSImage *symbol(NSString *name, NSString *description) {
    NSImage *image = [NSImage imageWithSystemSymbolName:name accessibilityDescription:description];
    return [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightRegular]];
}

static NSArray<NSString *> *styleNames(void) {
    return @[@"Normal text", @"Heading 1", @"Heading 2", @"Heading 3", @"Quote", @"Title", @"Subtitle",
             @"Heading 4", @"Heading 5", @"Heading 6"];
}

static NSInteger currentStyle(NSDictionary *attributes) {
    NSParagraphStyle *style = attributes[NSParagraphStyleAttributeName];
    NSFont *font = attributes[NSFontAttributeName];
    if (style.headerLevel > 0 && style.headerLevel <= 6) return style.headerLevel <= 3 ? style.headerLevel : style.headerLevel+3;
    if ([font.fontName isEqual:@"Georgia-Italic"] && style.headIndent == 24) return 4;
    if ((font.pointSize == 26 || font.pointSize == 36) && style.paragraphSpacing == 12) return 5;
    if ((font.pointSize == 15 || font.pointSize == 21) && style.paragraphSpacing == 12) return 6;
    return 0;
}

static NSString *alignmentSymbol(NSTextAlignment alignment) {
    switch (alignment) {
        case NSTextAlignmentCenter: return @"text.aligncenter";
        case NSTextAlignmentRight: return @"text.alignright";
        case NSTextAlignmentJustified: return @"text.justify";
        default: return @"text.alignleft";
    }
}

static BOOL hasDropdown(NSString *key) {
    return [@[@"style",@"font",@"size",@"zoom",@"paper",@"color",@"highlight",@"align",@"spacing",@"table",
              @"spaceBefore",@"spaceAfter",@"cellFill",@"cellPadding",@"cellAlignment",@"tableBorder",@"tableStroke",
              @"imageSize",@"outline",@"comments",@"bookmarks",@"math",@"symbol",@"spelling"] containsObject:key];
}

static void setKey(NSMenuItem *item, NSString *chord) {
    if (!chord.length) return;
    NSEventModifierFlags mask = 0;
    if ([chord containsString:@"⌘"]) mask |= NSEventModifierFlagCommand;
    if ([chord containsString:@"⇧"]) mask |= NSEventModifierFlagShift;
    if ([chord containsString:@"⌥"]) mask |= NSEventModifierFlagOption;
    if ([chord containsString:@"⌃"]) mask |= NSEventModifierFlagControl;
    item.keyEquivalent = [chord substringFromIndex:chord.length - 1];
    item.keyEquivalentModifierMask = mask;
}

#import "formatexample.inc"
@interface BLToolButton : BLHoverButton
@property (copy) NSString *lesson;
@property (strong) NSTimer *lessonTimer;
@property (strong) BLFormatExample *example;
@property BOOL active;
@property BOOL arrow;
@property (nonatomic, strong) NSColor *swatch;
@end

@implementation BLToolButton
- (void)dismissExample {
    [self.lessonTimer invalidate]; self.lessonTimer=nil;
    [self.example removeFromSuperview]; self.example=nil;
}
- (void)showExample {
    NSView *canvas=self.window.contentView;
    if (!self.lesson || !self.enabled || self.hiddenOrHasHiddenAncestor || NSWidth(canvas.bounds)<270 ||
        NSHeight(canvas.bounds)<184 || [canvas.subviews.lastObject isKindOfClass:BLGlassMenu.class]) return;
    [self dismissExample];
    NSRect anchor=[self convertRect:self.bounds toView:canvas];
    CGFloat x=MAX(8,MIN(NSWidth(canvas.bounds)-262,round(NSMidX(anchor)-127)));
    CGFloat y=canvas.flipped ? NSMaxY(anchor)+8 : NSMinY(anchor)-87;
    if (y<8 || y+87>NSHeight(canvas.bounds)) y=canvas.flipped ? NSMinY(anchor)-87 : NSMaxY(anchor)+8;
    BLFormatExample *card=[[BLFormatExample alloc] initWithFrame:NSMakeRect(x,y,254,79)];
    card.key=self.identifier; card.caption=self.lesson;
    card.wantsLayer=YES; card.layer.shadowOffset=CGSizeMake(0,-3);
    card.layer.shadowColor=ink().CGColor; card.layer.shadowRadius=10; card.layer.shadowOpacity=.12;
    [canvas addSubview:card positioned:NSWindowAbove relativeTo:nil];
    self.example=card;
    BLReveal(card,0,3);
}
- (void)mouseEntered:(NSEvent *)event {
    [super mouseEntered:event];
    if (!self.lesson || ([self.window isKindOfClass:BLCommandWindow.class] && [(BLCommandWindow *)self.window persistentControls])) return;
    [self dismissExample];
    __weak BLToolButton *weak=self;
    self.lessonTimer=[NSTimer scheduledTimerWithTimeInterval:BLPopoverDelay(self.window,.76) repeats:NO block:^(NSTimer *timer){
        BLToolButton *button=weak;
        if (button.hovering && button.window.keyWindow && timer==button.lessonTimer) [button showExample];
    }];
}
- (void)mouseExited:(NSEvent *)event { [self dismissExample]; [super mouseExited:event]; }
- (void)mouseDown:(NSEvent *)event { [self dismissExample]; [super mouseDown:event]; }
- (void)viewDidHide { [self dismissExample]; [super viewDidHide]; }
- (void)viewWillMoveToWindow:(NSWindow *)window { [self dismissExample]; [super viewWillMoveToWindow:window]; }
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect {
    (void)rect;
    BOOL pressed = self.cell.highlighted;
    if (self.enabled && (self.active || pressed)) {
        [(self.active ? BLRGB(0xDCE7FB) : BLRGB(0xDCDFE3)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0.5,0.5) xRadius:6 yRadius:6] fill];
    }
    NSColor *color = self.enabled ? (self.active ? BLRGB(0x174785) : BLRGB(0x303743)) : BLRGB(0x9299A4);
    CGFloat w = NSWidth(self.bounds), mid = NSMidY(self.bounds);
    if (self.title.length) {
        NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
        p.lineBreakMode = NSLineBreakByTruncatingTail;
        CGFloat scale=BLInterfaceScale();
        [self.title drawInRect:NSMakeRect(7,round(mid-8*scale),w-25,ceil(18*scale)) withAttributes:@{
            NSFontAttributeName:[NSFont systemFontOfSize:13*scale], NSForegroundColorAttributeName:color, NSParagraphStyleAttributeName:p
        }];
    } else if (self.image) {
        NSImage *image = [self.image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[color]]];
        NSSize s = image.size;
        CGFloat scale = MIN(1, MIN(18/MAX(1,s.width),18/MAX(1,s.height)));
        CGFloat center = (w-(self.arrow ? 11 : 0))/2;
        NSRect frame = NSMakeRect(round(center-s.width*scale/2),round(mid-s.height*scale/2)-(self.swatch ? 1 : 0),
                                  s.width*scale,s.height*scale);
        [image drawInRect:frame fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    }
    if (self.arrow) {
        NSBezierPath *chevron = [NSBezierPath bezierPath];
        [chevron moveToPoint:NSMakePoint(w-14,mid-1)];
        [chevron lineToPoint:NSMakePoint(w-8,mid-1)];
        [chevron lineToPoint:NSMakePoint(w-11,mid+2.5)];
        [chevron closePath];
        [color setFill];
        [chevron fill];
    }
    if (self.swatch) {
        [self.swatch setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(NSMidX(self.bounds)-8,NSHeight(self.bounds)-5,16,2.5)
                                         xRadius:1 yRadius:1] fill];
    }
}
@end

@interface BLFormatBar () <NSTextFieldDelegate>
@property (nonatomic, weak) BLWritingView *editor;
@property (nonatomic, strong) NSMutableDictionary<NSString *,BLToolButton *> *buttons;
@property (nonatomic, strong) NSArray<NSString *> *families;
@property (nonatomic, strong) NSArray<NSArray<NSString *> *> *groups,*standardGroups;
@property (nonatomic,copy) NSSet *priority;
@property (nonatomic) BOOL individualTools;
@property NSInteger density;
@property (nonatomic, strong) NSArray<NSArray<NSString *> *> *overflow;
@property (nonatomic, strong) NSArray<NSNumber *> *dividers;
@property (nonatomic, strong) NSTextField *sizeField, *finder;
@property (nonatomic, strong) NSArray<NSMenuItem *> *searchItems;
@property (nonatomic, strong) id paintMonitor;
@property BOOL refreshing;
@property BOOL commentsDirty;
@property BOOL hasComments;
@property (nonatomic,strong) NSTextField *fontSample;
@end

@implementation BLFormatBar
@synthesize editor=_editor;
- (BOOL)inspectTool:(NSView *)tool {
    if (![tool isKindOfClass:BLToolButton.class] || ![self.buttons.allValues containsObject:(BLToolButton *)tool]) return NO;
    BLToolButton *button=(BLToolButton *)tool;
    if (!button.lesson.length) return NO;
    for (BLToolButton *other in self.buttons.allValues) [other dismissExample];
    [button showExample];
    if (!button.example) return NO;
    __weak BLToolButton *weak=button;
    button.lessonTimer=[NSTimer scheduledTimerWithTimeInterval:6 repeats:NO block:^(NSTimer *timer){
        if (timer==weak.lessonTimer) [weak dismissExample];
    }];
    return YES;
}
- (void)exampleAction:(NSMenuItem *)i {
    [self inspectTool:self.buttons[i.representedObject]];
}
- (NSMenu *)exampleMenu {
    NSMenu *menu=[NSMenu new];
    for (NSArray *group in self.groups) for (NSString *key in group) {
        BLToolButton *b=self.buttons[key];
        if (!b.lesson.length || b.hiddenOrHasHiddenAncestor || !b.enabled) continue;
        NSMenuItem *i=[menu addItemWithTitle:b.lesson action:@selector(exampleAction:) keyEquivalent:@""];
        i.target=self;
        i.representedObject=key;
    }
    return menu;
}
- (BLWritingView *)editor { return _editor.pageElementEditor ?: _editor; }
- (BOOL)isFlipped { return YES; }
- (instancetype)initWithEditor:(BLWritingView *)editor {
    self = [super initWithFrame:NSMakeRect(0,0,1040,48)];
    if (!self) return nil;
    self.editor = editor;
    _zoomPercent = 100;
    self.families = [NSFontManager.sharedFontManager.availableFontFamilies sortedArrayUsingSelector:@selector(localizedCaseInsensitiveCompare:)];
    self.groups = @[
        @[@"search"], @[@"undo",@"redo"], @[@"print"], @[@"spelling",@"paint"], @[@"zoom"], @[@"style"], @[@"font"],
        @[@"minus",@"size",@"plus"], @[@"bold",@"italic",@"underline"], @[@"color",@"highlight"],
        @[@"link",@"comment"], @[@"image",@"table"], @[@"align",@"spacing"], @[@"checklist"], @[@"bullets",@"numbers"],
        @[@"outdent",@"indent"], @[@"clear"]
    ];
    self.standardGroups=self.groups;
    [self loadToolbarChoices];
    self.buttons = [NSMutableDictionary dictionary];
    for (NSArray *group in [self.groups arrayByAddingObject:@[@"overflow",@"fold"]]) {
        for (NSString *key in group) {
            NSArray *info = command(key);
            BLToolButton *button = [[BLToolButton alloc] initWithFrame:NSZeroRect];
            button.identifier = key;
            button.bordered = NO;
            button.target = self;
            button.action = @selector(toolClicked:);
            button.title = @"";
            button.image = symbol(info[1],info[0]);
            button.arrow = [@[@"style",@"font",@"zoom",@"align"] containsObject:key];
            button.toolTip = info.count > 2 ? [NSString stringWithFormat:@"%@ (%@)",info[0],[info[2] uppercaseString]] : info[0];
            if ([@[@"style",@"font",@"plus",@"minus",@"color",@"highlight",@"align",@"spacing",@"indent",@"outdent",
                   @"paint",@"link",@"clear",@"numbers",@"bullets",@"checklist",@"table"] containsObject:key]) {
                button.lesson=button.toolTip;
                [button setAccessibilityHelp:button.toolTip];
                button.toolTip=nil;
            }
            [button setAccessibilityLabel:info[0]];
            [self addSubview:button];
            self.buttons[key] = button;
        }
    }
    self.sizeField = [NSTextField textFieldWithString:@""];
    BLUseInterfaceType(self.sizeField,13);
    self.sizeField.alignment = NSTextAlignmentCenter;
    self.sizeField.bordered = NO;
    self.sizeField.drawsBackground = NO;
    self.sizeField.focusRingType = NSFocusRingTypeNone;
    self.sizeField.usesSingleLineMode = YES;
    self.sizeField.delegate = self;
    self.sizeField.toolTip = @"Type a size in points, then press Return";
    [self.sizeField setAccessibilityLabel:@"Font size in points"];
    [self addSubview:self.sizeField];
    self.buttons[@"size"].image = symbol(@"chevron.down",@"Font sizes");
    self.buttons[@"size"].image = [self.buttons[@"size"].image imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:8 weight:NSFontWeightRegular]];
    self.finder = [NSTextField textFieldWithString:@""];
    self.finder.placeholderString = @"Search the menus";
    self.finder.font = [NSFont systemFontOfSize:14];
    self.finder.usesSingleLineMode = YES;
    self.finder.bezelStyle = NSTextFieldRoundedBezel;
    self.finder.focusRingType = NSFocusRingTypeNone;
    BLStyleInput(self.finder);
    self.finder.delegate = self;
    self.finder.hidden = YES;
    [self.finder setAccessibilityLabel:@"Search the menus"];
    [self addSubview:self.finder];
    __weak BLFormatBar *bar = self;
    editor.contextCommands = ^NSMenu *(NSUInteger index) { return [bar contextMenu:[NSMenu new] atIndex:index]; };
    editor.formatChanged = ^{ [bar refresh]; };
    editor.appendTableRow = ^{ [bar editTable:@"appendRow"]; };
    editor.moveTableRow=^(NSInteger target) { [bar editTable:[NSString stringWithFormat:@"grid:rowTo%ld",target]]; };
    editor.showFonts = ^{ [bar showFonts:nil]; };
    self.commentsDirty = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(didEdit:) name:NSTextStorageDidProcessEditingNotification object:editor.textStorage];
    [self refresh];
    return self;
}

- (void)dealloc {
    if (_paintMonitor) [NSEvent removeMonitor:_paintMonitor];
}

- (void)setCollapsed:(BOOL)collapsed {
    _collapsed = collapsed;
    if (collapsed) [self cancelPaint];
    self.needsLayout = YES;
}

- (void)setZoomPercent:(CGFloat)percent {
    _zoomPercent = percent;
    self.buttons[@"zoom"].title = [NSString stringWithFormat:@"%.0f%%",percent];
}

#import "toolbaroptions.inc"

- (CGFloat)widthOf:(NSString *)key {
    BOOL compact = self.density<0 || (!self.density && NSWidth(self.bounds) < 1390);
    CGFloat factor=MAX(1,self.sizeField.font.pointSize/13);
    if ([key isEqual:@"font"]) return ceil((compact ? 123 : 136)*factor);
    if ([key isEqual:@"style"]) return ceil((compact ? 102 : 110)*factor);
    if ([key isEqual:@"size"]) return ceil(52*factor);
    if ([key isEqual:@"zoom"]) return ceil(68*factor);
    if ([key isEqual:@"minus"] || [key isEqual:@"plus"]) return 24;
    if ([key isEqual:@"align"]) return 41;
    if (self.density) return self.density<0 ? 26 : 36;
    return compact ? 28 : 32;
}

- (CGFloat)gapBefore:(NSArray<NSString *> *)group {
    if (self.individualTools && [@[@"redo",@"paint",@"size",@"plus",@"italic",@"underline",@"highlight",@"comment",@"table",@"spacing",@"numbers",@"indent"] containsObject:group.firstObject]) return 0;
    if ([@[@"print",@"spelling",@"color",@"image",@"checklist",@"bullets",@"outdent"] containsObject:group.firstObject]) return 0;
    return self.density<0 ? 7 : self.density>0 ? 16 : NSWidth(self.bounds) < 1390 ? 10 : 13;
}

- (CGFloat)widthForGroups:(NSArray<NSArray<NSString *> *> *)groups {
    CGFloat width = 0;
    for (NSArray *group in groups) {
        if (width) width += [self gapBefore:group];
        for (NSString *key in group) width += [self widthOf:key];
    }
    return width;
}

- (void)layout {
    [super layout];
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    self.needsDisplay = YES;
    if (self.collapsed || h < 32 || w < 110) {
        for (BLToolButton *button in self.buttons.allValues) button.hidden = YES;
        self.sizeField.hidden = YES;
        self.dividers = @[];
        return;
    }
    self.finder.frame = NSMakeRect(19,round((h-29)/2),MIN(340,w-38),29);
    // Hide complete groups by priority. Everything hidden remains in More.
    NSMutableArray *visible = [self.groups mutableCopy];
    CGFloat available = w - 36 - [self widthOf:@"fold"];
    NSArray *order = @[@"clear",@"outdent",@"checklist",@"spelling",@"print",@"bullets",@"image",@"align",@"zoom",
                       @"link",@"color",@"style",@"font",@"search",@"bold",@"minus",@"undo"];
    if (self.individualTools) {
        NSMutableArray *flat=[NSMutableArray array];
        for (NSString *first in order)
            for (NSArray *g in self.standardGroups) if ([g.firstObject isEqual:first]) [flat addObjectsFromArray:g.reverseObjectEnumerator.allObjects];
        order=flat;
    }
    if (self.priority.count) {
        NSMutableArray *ranked=[NSMutableArray array];
        for (NSString *first in order) if (![self.priority containsObject:first]) [ranked addObject:first];
        for (NSString *first in order) if ([self.priority containsObject:first]) [ranked addObject:first];
        order=ranked;
    }
    for (NSString *first in order) {
        if ([self widthForGroups:visible] <= available) break;
        if (visible.count == self.groups.count) available -= [self widthOf:@"overflow"];
        for (NSArray *group in self.groups) {
            if ([group.firstObject isEqual:first]) { [visible removeObject:group]; break; }
        }
    }
    // A large dropdown may not fit even when a smaller tool still can.
    // Reuse that space, keeping buttons in their familiar left-to-right order.
    for (NSString *first in order.reverseObjectEnumerator) {
        if ([self widthForGroups:visible] + 28 > available) break;
        for (NSArray *group in self.groups) {
            if (![group.firstObject isEqual:first] || [visible containsObject:group]) continue;
            NSUInteger index = [self.groups indexOfObjectIdenticalTo:group], position = 0;
            for (NSArray *previous in visible) if ([self.groups indexOfObjectIdenticalTo:previous] < index) position++;
            [visible insertObject:group atIndex:position];
            if ([self widthForGroups:visible] > available) [visible removeObjectAtIndex:position];
            break;
        }
    }
    CGFloat start = MAX(18,round((w-[self widthForGroups:visible]-
        (visible.count < self.groups.count ? [self widthOf:@"overflow"] : 0)-[self widthOf:@"fold"])/2));
    CGFloat x = start, y = round((h-30)/2);
    NSMutableArray *lines = [NSMutableArray array], *overflow = [NSMutableArray array];
    for (NSArray *group in self.groups) {
        if (![visible containsObject:group]) {
            [overflow addObject:group];
            for (NSString *key in group) self.buttons[key].hidden = YES;
            if ([group containsObject:@"size"]) self.sizeField.hidden = YES;
            continue;
        }
        CGFloat gap = [self gapBefore:group];
        if (x > start && gap) {
            [lines addObject:@(floor(x+gap/2))];
            x += gap;
        }
        for (NSString *key in group) {
            CGFloat width = [self widthOf:key];
            BLToolButton *button = self.buttons[key];
            if ([key isEqual:@"size"]) {
                CGFloat fieldHeight=MAX(18,ceil(self.sizeField.intrinsicContentSize.height));
                self.sizeField.frame = NSMakeRect(x+1,round((h-fieldHeight)/2),width-19,fieldHeight);
                self.sizeField.hidden = NO;
                button.frame = NSMakeRect(x+width-19,y+3,18,24);
            } else button.frame = NSMakeRect(x,y,width,30);
            button.hidden = NO;
            x += width;
        }
    }
    self.dividers = lines;
    // Do not turn the narrow toolbar's overflow into a screenful of rules.
    // Merge adjacent groups that have no separator in the strip.
    NSMutableArray *merged = [NSMutableArray array];
    for (NSArray *group in overflow) {
        if (merged.count && ![self gapBefore:group]) [merged.lastObject addObjectsFromArray:group];
        else [merged addObject:[group mutableCopy]];
    }
    self.overflow = merged;
    BLToolButton *more = self.buttons[@"overflow"], *fold = self.buttons[@"fold"];
    more.hidden = overflow.count == 0;
    more.frame = NSMakeRect(x,y,[self widthOf:@"overflow"],30);
    fold.hidden = NO;
    fold.frame = NSMakeRect(w-18-[self widthOf:@"fold"],y,[self widthOf:@"fold"],30);
}

- (void)drawRect:(NSRect)rect {
    (void)rect;
    if (self.collapsed || NSHeight(self.bounds) < 32) return;
    [BLRGB(0xFAFAFA) setFill];
    NSRectFill(self.bounds);
    [BLRGB(0xDFE1E5) setFill];
    NSRectFill(NSMakeRect(0,0,NSWidth(self.bounds),0.5));
    NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-1,NSWidth(self.bounds),1));
    [BLRGB(0xD7D9DE) setFill];
    for (NSNumber *x in self.dividers) NSRectFill(NSMakeRect(x.doubleValue,NSMidY(self.bounds)-10,1,20));
    BLToolButton *overflow=self.buttons[@"overflow"];
    if (overflow && !overflow.hidden) {
        NSRect fade=NSMakeRect(NSMinX(overflow.frame)-9,1,9,NSHeight(self.bounds)-2);
        NSGradient *gradient=[[NSGradient alloc] initWithStartingColor:[BLRGB(0xFAFAFA) colorWithAlphaComponent:0] endingColor:BLRGB(0xEBEDF1)];
        [gradient drawInRect:fade angle:0];
    }
    if (!self.sizeField.hidden) {
        NSRect frame = NSMakeRect(NSMinX(self.sizeField.frame)-1,NSMidY(self.bounds)-12,[self widthOf:@"size"],24);
        NSBezierPath *outline = [NSBezierPath bezierPathWithRoundedRect:frame xRadius:5 yRadius:5];
        [NSColor.whiteColor setFill]; [outline fill];
        [(self.sizeField.currentEditor ? BLAccent() : BLRGB(0xAEB9CA)) setStroke];
        outline.lineWidth = self.sizeField.currentEditor ? 1.5 : 1;
        [outline stroke];
    }
}

#pragma mark - Selection state

- (BOOL)isChecked:(NSString *)key {
    BLWritingView *editor = self.editor;
    NSDictionary *attrs = editor.currentAttributes;
    if ([key isEqual:@"bold"] || [key isEqual:@"italic"]) {
        NSFont *font = attrs[NSFontAttributeName];
        return font && ([NSFontManager.sharedFontManager traitsOfFont:font] &
            ([key isEqual:@"bold"] ? NSBoldFontMask : NSItalicFontMask));
    }
    if ([key isEqual:@"underline"]) return [attrs[NSUnderlineStyleAttributeName] integerValue] != 0;
    if ([key isEqual:@"strike"]) return [attrs[NSStrikethroughStyleAttributeName] integerValue] != 0;
    if ([key isEqual:@"super"]) return [attrs[NSSuperscriptAttributeName] integerValue] > 0;
    if ([key isEqual:@"sub"]) return [attrs[NSSuperscriptAttributeName] integerValue] < 0;
    if ([key isEqual:@"bullets"]) return editor.inBulletedList;
    if ([key isEqual:@"numbers"]) return editor.inNumberedList;
    if ([key isEqual:@"link"]) return attrs[NSLinkAttributeName] != nil;
    if ([key isEqual:@"paint"]) return self.paintMonitor != nil;
    if ([key isEqual:@"comment"]) return self.hasComments && [self commentAtSelection:NULL] != nil;
    if ([key isEqual:@"checklist"] || [key isEqual:@"check"]) {
        if (editor.selectedRange.location > editor.string.length) return NO;
        NSRange p = [editor.string paragraphRangeForRange:NSMakeRange(editor.selectedRange.location,0)];
        if (!p.length) return NO;
        unichar ch = [editor.string characterAtIndex:p.location];
        return ch == 0x2611 || (ch == 0x2610 && [key isEqual:@"checklist"]);
    }
    if ([key isEqual:@"ruler"]) return _editor.documentRulersVisible;
    if ([key isEqual:@"invisibles"]) return editor.layoutManager.showsInvisibleCharacters;
    if ([key isEqual:@"continuous"]) return editor.continuousSpellCheckingEnabled;
    if ([key isEqual:@"grammar"]) return editor.grammarCheckingEnabled;
    if ([key isEqual:@"correct"]) return editor.automaticSpellingCorrectionEnabled;
    if ([key isEqual:@"smartQuotes"]) return editor.automaticQuoteSubstitutionEnabled;
    if ([key isEqual:@"smartDashes"]) return editor.automaticDashSubstitutionEnabled;
    if ([key isEqual:@"smartLinks"]) return editor.automaticLinkDetectionEnabled;
    if ([key isEqual:@"rtl"] || [key isEqual:@"ltr"]) {
        NSParagraphStyle *paragraph = attrs[NSParagraphStyleAttributeName];
        return paragraph.baseWritingDirection == ([key isEqual:@"rtl"] ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight);
    }
    if ([key isEqual:@"spaceBefore"]) return [attrs[NSParagraphStyleAttributeName] paragraphSpacingBefore] > 0;
    if ([key isEqual:@"spaceAfter"]) return [attrs[NSParagraphStyleAttributeName] paragraphSpacing] > 0;
    return NO;
}

- (BOOL)canRun:(NSString *)key {
    BLWritingView *editor = self.editor;
    if (_editor.pageElementEditor && [@[@"pageBreak",@"contents",@"bookmark"] containsObject:key]) return NO;
    if ([key isEqual:@"copy"]) return editor.selectedRange.length > 0;
    if ([@[@"search",@"zoom",@"zoomIn",@"zoomOut",@"actual",@"print",@"overflow",@"find",@"fold",@"fullscreen",
           @"count",@"liveCount",@"shortcuts",@"outline",@"select",@"invisibles",@"goto",@"ruler"] containsObject:key]) return YES;
    if ([key isEqual:@"comments"] || [key isEqual:@"bookmarks"] || [key isEqual:@"goHeading"]) return YES;
    if (!editor.editable) return NO;
    if ([key isEqual:@"comment"]) return self.runAction!=nil || editor.string.length>0;
    if ([key isEqual:@"bookmark"]) return editor.string.length > 0;
    if ([key isEqual:@"contents"]) return !self.tableCell;
    if ([@[@"cellFill",@"cellPadding",@"cellAlignment",@"tableBorder",@"tableStroke",
           @"selectCell",@"selectRow",@"selectTable"] containsObject:key]) return self.tableCell!=nil;
    if ([key isEqual:@"removeBookmark"]) return [self annotation:BLBookmarkAttribute range:NULL] != nil;
    if ([key isEqual:@"removeComment"]) return [self commentAtSelection:NULL] != nil;
    if ([key isEqual:@"undo"]) return editor.undoManager.canUndo;
    if ([key isEqual:@"redo"]) return editor.undoManager.canRedo;
    if ([key isEqual:@"cut"] || [key isEqual:@"delete"]) return editor.selectedRange.length > 0;
    if ([key isEqual:@"check"]) return [self isChecked:@"checklist"];
    if ([key isEqual:@"listStart"]) return editor.inNumberedList;
    if ([key isEqual:@"unlink"]) return [self isChecked:@"link"];
    if ([@[@"imageSize",@"width",@"deleteImage"] containsObject:key]) return editor.hasSelectedImage;
    return YES;
}

- (void)refresh {
    if (self.refreshing) return;
    self.refreshing = YES;
    if (self.commentsDirty) [self refreshCommentMarks];
    NSDictionary *attributes = self.editor.currentAttributes;
    NSFont *font = attributes[NSFontAttributeName] ?: self.editor.bodyAttributes[NSFontAttributeName];
    NSParagraphStyle *style = attributes[NSParagraphStyleAttributeName];
    if (!self.sizeField.currentEditor && fabs(self.sizeField.doubleValue-font.pointSize)>0.001) {
        self.sizeField.stringValue = [NSString stringWithFormat:@"%g",font.pointSize];
    }
    self.sizeField.enabled = self.editor.editable;
    NSDictionary *titles = @{@"style":styleNames()[currentStyle(attributes)], @"font":font.familyName ?: @"System",
                             @"zoom":[NSString stringWithFormat:@"%.0f%%",self.zoomPercent]};
    for (NSString *key in titles) {
        if (![self.buttons[key].title isEqual:titles[key]]) self.buttons[key].title = titles[key];
    }
    NSDictionary *swatches = @{@"color":attributes[NSForegroundColorAttributeName] ?: ink(),
                               @"highlight":attributes[NSBackgroundColorAttributeName] ?: BLRGB(0xFFE276)};
    for (NSString *key in swatches) {
        if (![self.buttons[key].swatch isEqual:swatches[key]]) {
            self.buttons[key].swatch = swatches[key];
            self.buttons[key].needsDisplay = YES;
        }
    }
    BLToolButton *align = self.buttons[@"align"];
    if (align.tag != style.alignment) {
        align.tag = style.alignment;
        align.image = symbol(alignmentSymbol(style.alignment),@"Alignment");
    }
    for (BLToolButton *button in self.buttons.allValues) {
        BOOL active = [self isChecked:button.identifier], enabled = [self canRun:button.identifier];
        if (button.active != active || button.enabled != enabled) {
            button.active = active;
            button.enabled = enabled;
            button.needsDisplay = YES;
        }
    }
    self.refreshing = NO;
}

#pragma mark - Shared menus

- (NSMenuItem *)option:(NSString *)title key:(NSString *)key value:(id)value in:(NSMenu *)menu selected:(BOOL)selected {
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(applyOption:) keyEquivalent:@""];
    item.target = self;
    item.identifier = key;
    item.representedObject = value;
    item.state = selected ? NSControlStateValueOn : NSControlStateValueOff;
    item.enabled = [self canRun:key];
    return item;
}

- (NSMenu *)optionsFor:(NSString *)key {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:command(key)[0]];
    menu.autoenablesItems = NO;
    NSDictionary *attrs = self.editor.currentAttributes;
    NSParagraphStyle *style = attrs[NSParagraphStyleAttributeName];
    NSFont *font = attrs[NSFontAttributeName];
    if ([key isEqual:@"font"]) {
        NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
        NSArray *pinned=[prefs stringArrayForKey:@"BLPinnedFonts"] ?: @[];
        BOOL saved=[pinned containsObject:font.familyName];
        if (font.familyName.length)
            [self option:[(saved ? @"Unpin " : @"Pin ") stringByAppendingString:font.familyName] key:@"pinFont" value:font.familyName in:menu selected:NO];
        NSMutableOrderedSet *shown=[NSMutableOrderedSet orderedSet];
        for (NSArray *list in @[pinned,[prefs stringArrayForKey:@"BLRecentFonts"] ?: @[],self.families]) {
            BOOL started=NO;
            for (NSString *name in list) {
                if ([shown containsObject:name] || (list!=self.families && ![self.families containsObject:name])) continue;
                if (!started && menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
                started=YES; [shown addObject:name];
                [self option:name key:key value:name in:menu selected:[font.familyName isEqual:name]];
            }
        }
    } else if ([key isEqual:@"size"]) {
        for (NSNumber *size in @[@8,@9,@10,@11,@12,@14,@16,@17,@18,@20,@22,@24,@28,@32,@36,@48,@60,@72,@96]) {
            [self option:size.stringValue key:key value:size in:menu selected:fabs(font.pointSize-size.doubleValue)<0.01];
        }
        [menu addItem:NSMenuItem.separatorItem];
        [self addCommand:@"customSize" to:menu];
    } else if ([key isEqual:@"style"]) {
        NSInteger active = currentStyle(attrs);
        for (NSNumber *option in @[@0,@5,@6,@1,@2,@3,@7,@8,@9,@4]) {
            NSInteger level = option.integerValue;
            NSMenuItem *item = [self option:styleNames()[level] key:key value:option in:menu selected:level == active];
            if (level == 0) setKey(item,@"⇧⌘n");
            if (level >= 1 && level <= 3) setKey(item,[@"⌥⌘" stringByAppendingString:option.stringValue]);
        }
    } else if ([key isEqual:@"paper"]) {
        for (NSString *name in BLWritingView.paperNames) {
            if ([name isEqual:@"Pageless"]) [menu addItem:NSMenuItem.separatorItem];
            [self option:name key:key value:name in:menu selected:[_editor.paperName isEqual:name]];
        }
        if (![BLWritingView.paperNames containsObject:_editor.paperName]) [self option:_editor.paperName key:key value:_editor.paperName in:menu selected:YES];
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Paper & Proofs" action:nil keyEquivalent:@""].submenu=_editor.paperTools;
        if (_editor.previewSections) [menu addItemWithTitle:@"Section Layout for Print & PDF" action:nil keyEquivalent:@""].submenu=_editor.sectionLayoutMenu;
        NSMenuItem *custom=[menu addItemWithTitle:@"Custom Paper…" action:@selector(writingCommand:) keyEquivalent:@""];
        custom.target=_editor; custom.identifier=@"paperPreset";
        NSArray *presets=[NSUserDefaults.standardUserDefaults stringArrayForKey:@"BLPaperPresets"];
        if (presets.count) {
            NSMenu *remove=[NSMenu new];
            [menu addItemWithTitle:@"Remove Preset" action:nil keyEquivalent:@""].submenu=remove;
            for (NSString *name in presets) {
                NSMenuItem *item=[remove addItemWithTitle:name action:@selector(writingCommand:) keyEquivalent:@""];
                item.target=_editor; item.identifier=@"deletePaper"; item.representedObject=name;
            }
        }
    } else if ([key isEqual:@"zoom"]) {
        for (NSNumber *level in @[@75,@100,@125,@150,@175,@200]) {
            [self option:[level.stringValue stringByAppendingString:@"%"] key:key value:level in:menu selected:fabs(self.zoomPercent-level.doubleValue)<0.01];
        }
        [menu addItem:NSMenuItem.separatorItem];
        for (NSString *name in @[@"zoomIn",@"zoomOut",@"actual"]) [self addCommand:name to:menu];
    } else if ([key isEqual:@"align"]) {
        NSArray *titles = @[@"Align Left",@"Center",@"Align Right",@"Justify"];
        NSArray *values = @[@(NSTextAlignmentLeft),@(NSTextAlignmentCenter),@(NSTextAlignmentRight),@(NSTextAlignmentJustified)];
        NSTextAlignment align = style.alignment == NSTextAlignmentNatural ? NSTextAlignmentLeft : style.alignment;
        for (NSUInteger i=0; i<values.count; i++) {
            NSTextAlignment a = [values[i] integerValue];
            NSMenuItem *item = [self option:titles[i] key:key value:values[i] in:menu selected:a == align];
            item.image = symbol(alignmentSymbol(a),titles[i]);
            setKey(item,@[@"⌘l",@"⌘e",@"⌘r",@"⌘j"][i]);
        }
    } else if ([key isEqual:@"spacing"]) {
        for (NSNumber *n in @[@1,@1.15,@1.5,@2,@2.5,@3]) {
            NSString *title = n.doubleValue == 1 ? @"Single" : n.doubleValue == 2 ? @"Double" : n.stringValue;
            NSMenuItem *item = [self option:title key:key value:n in:menu selected:fabs(style.lineHeightMultiple-n.doubleValue)<0.01];
            if (n.doubleValue == 1 || n.doubleValue == 2) setKey(item,[@"⌘" stringByAppendingString:n.stringValue]);
            if (n.doubleValue == 1.5) setKey(item,@"⌘5");
        }
        [menu addItem:NSMenuItem.separatorItem];
        [self addCommand:@"customSpacing" to:menu];
        [menu addItem:NSMenuItem.separatorItem];
        for (NSString *name in @[@"spaceBefore",@"spaceAfter"]) [self addCommand:name to:menu];
    } else if ([key isEqual:@"spaceBefore"] || [key isEqual:@"spaceAfter"]) {
        CGFloat current = [key isEqual:@"spaceBefore"] ? style.paragraphSpacingBefore : style.paragraphSpacing;
        for (NSNumber *points in @[@0,@3,@4,@6,@8,@10,@12,@18,@24,@36]) {
            NSString *title = points.doubleValue ? [points.stringValue stringByAppendingString:@" pt"] : @"None";
            [self option:title key:key value:points in:menu selected:fabs(current-points.doubleValue)<0.01];
        }
        [menu addItem:NSMenuItem.separatorItem];
        [self option:@"Custom…" key:key value:@"custom" in:menu selected:NO];
    } else if ([@[@"color",@"highlight",@"cellFill",@"tableStroke"] containsObject:key]) {
        BOOL fill = [key isEqual:@"cellFill"], stroke = [key isEqual:@"tableStroke"];
        BOOL highlight = [key isEqual:@"highlight"] || fill;
        NSColor *active = fill ? self.tableCell.backgroundColor : stroke ? [self.tableCell borderColorForEdge:NSMinXEdge] :
            attrs[highlight ? NSBackgroundColorAttributeName : NSForegroundColorAttributeName];
        [self option:fill ? @"No Fill" : highlight ? @"No Highlight" : @"Automatic" key:key value:nil in:menu selected:!active];
        [self option:@"Custom Color…" key:key value:@"custom" in:menu selected:NO].image = symbol(@"eyedropper",@"Custom color");
        [menu addItem:NSMenuItem.separatorItem];
        NSArray *colors = fill ? @[@0xFFF4CD,@0xE0F4EA,@0xE2EDFF,@0xF0E7FB,@0xFBE4EC,@0xFFEBD8,@0xEDEFF2] : highlight
            ? @[@0xFDE68A,@0xBCE9C7,@0xA8D5FA,@0xD7C2FC,@0xF4BACD,@0xFFCF98,@0xD1D5DB]
            : @[@0x151515,@0xFFFFFF,@0x777C84,@0xD84A3C,@0xCD772F,@0x997311,@0x2D9365,@0x0C7E86,@0x3676D8,@0x253DA1,@0x9460CB,@0xBF3978];
        NSArray *names = highlight
            ? @[@"Yellow",@"Green",@"Blue",@"Violet",@"Pink",@"Orange",@"Gray"]
            : @[@"Black",@"White",@"Gray",@"Red",@"Orange",@"Gold",@"Green",@"Teal",@"Blue",@"Indigo",@"Purple",@"Pink"];
        for (NSUInteger i=0;i<colors.count;i++) {
            NSColor *color = BLRGB([colors[i] unsignedIntValue]);
            NSMenuItem *item = [self option:names[i] key:key value:color in:menu selected:[active isEqual:color]];
            item.image = [NSImage imageWithSize:NSMakeSize(16,16) flipped:NO drawingHandler:^BOOL(NSRect rect) {
                NSBezierPath *sample = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(rect,1,1) xRadius:4 yRadius:4];
                [color setFill]; [sample fill]; [[NSColor.blackColor colorWithAlphaComponent:0.14] setStroke]; [sample stroke];
                return YES;
            }];
        }
    } else if ([key isEqual:@"cellAlignment"]) {
        for (NSString *title in @[@"Top",@"Middle",@"Bottom"]) {
            NSUInteger alignment = menu.numberOfItems;
            [self option:title key:key value:@(alignment) in:menu selected:self.tableCell.verticalAlignment==alignment];
        }
    } else if ([key isEqual:@"cellPadding"] || [key isEqual:@"tableBorder"]) {
        BOOL padding = [key isEqual:@"cellPadding"];
        CGFloat current = [self.tableCell widthForLayer:padding ? NSTextBlockPadding : NSTextBlockBorder edge:NSMinXEdge];
        for (NSNumber *width in padding ? @[@0,@2,@5,@8,@12,@16] : @[@0,@0.5,@1,@1.5,@2,@3]) {
            NSString *name = width.doubleValue ? [width.stringValue stringByAppendingString:@" pt"] : @"None";
            [self option:name key:key value:width in:menu selected:fabs(width.doubleValue-current)<0.01];
        }
    } else if ([key isEqual:@"table"]) {
        if (self.tableCell) {
            NSMenu *table = [self menu:@"Table" groups:@[
            @[@"rowAbove",@"rowBelow",@"colLeft",@"colRight"],
            @[@"cellFill",@"cellPadding",@"cellAlignment",@"tableBorder",@"tableStroke"],
            @[@"selectCell",@"selectRow",@"selectTable"], @[@"deleteRow",@"deleteCol",@"deleteTable"]
            ]];
            [self addGridCommands:table];
            [table addItemWithTitle:@"Data & Formulas" action:nil keyEquivalent:@""].submenu=self.dataMenu;
            return table;
        }
        for (NSArray *dimensions in @[@[@2,@2],@[@3,@2],@[@3,@3],@[@4,@3],@[@4,@4],@[@5,@4],@[@5,@5]]) {
            NSString *title = [NSString stringWithFormat:@"%@ rows × %@ columns", dimensions[0],dimensions[1]];
            [self option:title key:key value:dimensions in:menu selected:NO].image = symbol(@"tablecells",title);
        }
        [menu addItem:NSMenuItem.separatorItem];
        [self addCommand:@"customTable" to:menu];
        [menu addItemWithTitle:@"Paste Tab-Separated Data…" action:@selector(previewTablePaste:) keyEquivalent:@""].target=self;
    } else if ([key isEqual:@"imageSize"] && self.editor.hasSelectedImage) {
        return self.editor.imageMenu;
    } else if ([key isEqual:@"spelling"]) {
        return [self menu:@"Spelling and Grammar" groups:@[@[@"nextError"], @[@"continuous",@"grammar",@"correct"]]];
    } else if ([key isEqual:@"comments"] || [key isEqual:@"bookmarks"]) {
        BOOL bookmarks = [key isEqual:@"bookmarks"];
        NSTextStorage *text = _editor.textStorage;
        [text enumerateAttribute:bookmarks ? BLBookmarkAttribute : NSToolTipAttributeName inRange:NSMakeRange(0,text.length) options:0
            usingBlock:^(NSString *note, NSRange range, BOOL *stop) {
                (void)stop;
                if (!note.length) return;
                [self option:note key:key value:[NSValue valueWithRange:range] in:menu
                    selected:NSLocationInRange(_editor.selectedRange.location,range)];
            }];
        if (!menu.numberOfItems) [self option:bookmarks ? @"No bookmarks yet" : @"No comments yet" key:key value:nil in:menu selected:NO].enabled = NO;
    } else if ([key isEqual:@"outline"]) {
        BLEnumerateHeadings(_editor.textStorage, ^(NSString *title, NSRange p, NSInteger level, NSUInteger occurrence, BOOL *stop) {
            (void)occurrence; (void)stop;
            NSString *indent = [@"" stringByPaddingToLength:MIN(10,2*(level-1)) withString:@" " startingAtIndex:0];
            [self option:[indent stringByAppendingString:title] key:key value:@(p.location) in:menu
                selected:NSLocationInRange(_editor.selectedRange.location,p)];
        });
        if (!menu.numberOfItems) [self option:@"Add headings to build an outline" key:key value:nil in:menu selected:NO].enabled = NO;
    } else if ([key isEqual:@"symbol"]) {
        NSArray *groups = @[
            @[@"Punctuation",@"“”‘’«»‹›…·•‣—–‑†‡※¶§¿¡"],
            @[@"Arrows",@"←↑→↓↔↕↖↗↘↙↩↪⟵⟶⇐⇑⇒⇓⇔"],
            @[@"Currency and marks",@"¢£¥€₹₩₿₫₽©®™°‰℃℉№"],
            @[@"Fractions",@"¼½¾⅐⅑⅒⅓⅔⅕⅖⅗⅘⅙⅚⅛⅜⅝⅞"],
            @[@"Greek letters",@"ΑΒΓΔΕΖΗΘΙΚΛΜΝΞΟΠΡΣΤΥΦΧΨΩαβγδεζηθικλμνξοπρσςτυφχψω"],
            @[@"Shapes and signs",@"○●◉△▲▽▼◇◆□■☆★♢♣♥♠✦✓✔✗✘☐☑☒☀☁☂♪♫♯♭"],
            @[@"Emoji",@"🙂😊😂😍😭🤔😅🙌👏👍👋✨🎉🌱🌿🌻🌙☕💡💬📍📎⚠️✅"]
        ];
        for (NSArray<NSString *> *group in groups) {
            NSMenu *options = [[NSMenu alloc] initWithTitle:group.firstObject];
            options.autoenablesItems = NO;
            [group.lastObject enumerateSubstringsInRange:NSMakeRange(0,group.lastObject.length)
                options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *glyph, NSRange r, NSRange enclosing, BOOL *stop) {
                (void)r; (void)enclosing; (void)stop;
                NSString *title = [NSString stringWithFormat:@"%@   %@",glyph,
                    [glyph stringByApplyingTransform:NSStringTransformToUnicodeName reverse:NO].lowercaseString];
                title = [[title stringByReplacingOccurrencesOfString:@"\\n{" withString:@""] stringByReplacingOccurrencesOfString:@"}" withString:@""];
                [self option:title key:@"symbol" value:glyph in:options selected:NO];
            }];
            [menu addItemWithTitle:group.firstObject action:nil keyEquivalent:@""].submenu = options;
        }
        [menu addItem:NSMenuItem.separatorItem];
        [self addCommand:@"unicode" to:menu];
    } else if ([key isEqual:@"math"]) {
        for (NSString *glyph in @[@"±",@"×",@"÷",@"≠",@"≈",@"≤",@"≥",@"∞",@"√",@"π",@"Σ",@"∑",@"∫",@"∂",@"Δ",@"∇",@"α",@"β",@"γ",@"θ",@"λ",@"μ",@"Ω",@"→",@"⇔",@"∈",@"∉",@"∪",@"∩",@"∀",@"∃"]) {
            [self option:glyph key:key value:glyph in:menu selected:NO];
        }
    }
    return menu;
}

- (NSMenuItem *)addCommand:(NSString *)key to:(NSMenu *)menu {
    NSArray *descriptor = command(key);
    NSString *title = descriptor[0];
    if ([key isEqual:@"equation"] && self.editor.hasSelectedImage && self.editor.currentAttributes[@"BLEquation"]) title = @"Edit Equation…";
    if ([key isEqual:@"comment"] && [self commentAtSelection:NULL]) title = @"Edit Comment…";
    if ([key isEqual:@"bookmark"] && [self annotation:BLBookmarkAttribute range:NULL]) title = @"Rename Bookmark…";
    if ([key isEqual:@"contents"] && [self contentsLinkAt:self.editor.selectedRange.location]) title = @"Refresh Table of Contents";
    if ([key isEqual:@"fold"] && self.collapsed) title = @"Show Toolbar";
    if ([key isEqual:@"liveCount"] && [NSUserDefaults.standardUserDefaults boolForKey:@"ShowDocumentCounter"]) title = @"Hide Word Count";
    if ([key isEqual:@"ruler"] && _editor.documentRulersVisible) title = @"Hide Ruler";
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(menuClicked:) keyEquivalent:@""];
    item.target = self;
    item.identifier = key;
    item.image = symbol(descriptor[1],title);
    item.enabled = [self canRun:key];
    if ([self isChecked:key]) item.state = NSControlStateValueOn;
    if (descriptor.count > 2) setKey(item,descriptor[2]);
    if (hasDropdown(key) && !(self.runAction && [key isEqual:@"comments"])) {
        item.action = nil;
        item.submenu = [self optionsFor:key];
    }
    return item;
}

- (NSMenu *)menu:(NSString *)title groups:(NSArray<NSArray<NSString *> *> *)groups {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:title];
    menu.autoenablesItems = NO;
    for (NSArray *group in groups) {
        if (menu.numberOfItems && group.count) [menu addItem:NSMenuItem.separatorItem];
        for (NSString *key in group) [self addCommand:key to:menu];
    }
    return menu;
}

- (NSMenu *)listMenu {
    NSMenu *menu = [self menu:@"Bullets & Numbering" groups:@[@[@"checklist",@"check"],@[@"bullets",@"numbers"]]];
    NSArray *groups = @[
        @[@"Bullet Style", @[@[@"disc",@"•   Solid circle"],@[@"circle",@"◦   Open circle"],
                            @[@"square",@"▪   Square"],@[@"dash",@"–   Dash"]]],
        @[@"Number Style", @[@[@"decimal",@"1.   2.   3."],@[@"decimalParen",@"1)   2)   3)"],
                            @[@"alpha",@"a.   b.   c."],@[@"Alpha",@"A.   B.   C."],
                            @[@"roman",@"i.   ii.   iii."],@[@"Roman",@"I.   II.   III."]]]
    ];
    NSString *current = self.editor.listStyle;
    for (NSArray *group in groups) {
        NSMenu *styles = [[NSMenu alloc] initWithTitle:group.firstObject];
        styles.autoenablesItems = NO;
        for (NSArray *pair in group.lastObject)
            [self option:pair[1] key:@"listStyle" value:pair[0] in:styles selected:[current isEqual:pair[0]]];
        [menu addItemWithTitle:styles.title action:nil keyEquivalent:@""].submenu = styles;
    }
    [menu addItem:NSMenuItem.separatorItem];
    [self option:@"Restart at 1" key:@"listStart" value:@1 in:menu selected:NO];
    [self option:@"Start Numbering at…" key:@"listStart" value:@"custom" in:menu selected:NO];
    [self option:@"Continue Numbering" key:@"listStart" value:@0 in:menu selected:NO];
    return menu;
}

- (NSMenu *)formatMenu {
    NSMenu *menu = [self menu:@"Format" groups:@[@[@"style"], @[@"align",@"spacing"]]];
    NSMenu *text = [self menu:@"Text" groups:@[
        @[@"bold",@"italic",@"underline",@"strike",@"super",@"sub"], @[@"font",@"size",@"plus",@"minus"],
        @[@"color",@"highlight"], @[@"upper",@"lower",@"titleCase"]
    ]];
    [menu insertItemWithTitle:@"Text" action:nil keyEquivalent:@"" atIndex:0].submenu = text;
    NSMenu *lists = self.listMenu;
    NSMenu *indent = [self menu:@"Indentation" groups:@[@[@"indent",@"outdent"],@[@"hanging",@"hangingLess"]]];
    [menu addItemWithTitle:indent.title action:nil keyEquivalent:@""].submenu = indent;
    [menu addItemWithTitle:lists.title action:nil keyEquivalent:@""].submenu = lists;
    [menu addItemWithTitle:@"Style Studio" action:nil keyEquivalent:@""].submenu=[self.editor writingTools:@"Style Studio"];
    if (self.editor.supportsPageElements) {
        NSMenu *types=self.editor.typeMenu;
        [types addItemWithTitle:@"Parallel Translation" action:@selector(parallelTranslation:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Typography" action:nil keyEquivalent:@""].submenu=types;
    }
    [menu addItemWithTitle:@"Paragraph Direction" action:nil keyEquivalent:@""].submenu =
        [self menu:@"Paragraph Direction" groups:@[@[@"ltr",@"rtl"]]];
    [menu addItem:NSMenuItem.separatorItem];
    if (_editor.supportsPageElements) {
        NSMenuItem *header=[menu addItemWithTitle:@"Headers & Footers" action:nil keyEquivalent:@""];
        header.enabled=_editor.editable && _editor.paperSize.width>0;
        header.submenu=_editor.pageElementsMenu;
    }
    if (self.editor.hasSelectedImage) [self addCommand:@"imageSize" to:menu];
    if (self.tableCell) [self addCommand:@"table" to:menu];
    [self addCommand:@"clear" to:menu];
    return menu;
}

- (NSMenu *)insertMenu {
    NSMenu *menu=[self menu:@"Insert" groups:@[
        @[@"image",@"table",@"link",@"comment"], @[@"date",@"time",@"symbol",@"equation",@"math"],
        @[@"checklist",@"divider",@"code"], @[@"bookmark",@"contents"], @[@"lineBreak",@"pageBreak"]
    ]];
    if (_editor.supportsPageElements) {
        NSMenu *figures=_editor.figureTools;
        NSMenuItem *pair=[figures addItemWithTitle:@"Side-by-Side Panels…" action:@selector(figurePanels:) keyEquivalent:@""];
        pair.target=self; pair.enabled=_editor.selectedRange.length>=2 && !self.tableCell;
        [menu addItemWithTitle:@"Figures" action:nil keyEquivalent:@""].submenu=figures;
        NSMenu *fields=_editor.formTools;
        [fields addItemWithTitle:@"Mailing Labels from CSV…" action:@selector(mailingLabels:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Forms & Lists" action:nil keyEquivalent:@""].submenu=fields;
        NSMenuItem *pages=[menu insertItemWithTitle:@"Page Elements" action:nil keyEquivalent:@"" atIndex:4];
        pages.image=symbol(@"doc.plaintext",@"Page Elements");
        pages.enabled=_editor.editable && _editor.paperSize.width>0;
        pages.submenu=_editor.pageElementsMenu;
        NSMenuItem *note=[menu insertItemWithTitle:@"Footnote…" action:@selector(insertFootnote:) keyEquivalent:@"" atIndex:5];
        note.target=_editor; note.enabled=_editor.editable && !_editor.pageElementEditor;
        note.image=symbol(@"text.badge.plus",@"Footnote");
        NSMenuItem *notes=[menu insertItemWithTitle:@"Footnotes…" action:@selector(showFootnotes:) keyEquivalent:@"" atIndex:6];
        notes.target=_editor; notes.enabled=_editor.linkedFootnotes.count>0;
        [menu insertItemWithTitle:@"Endnotes & References" action:nil keyEquivalent:@"" atIndex:7].submenu=_editor.noteActions;
        NSMenuItem *contents=[menu addItemWithTitle:@"Table of Contents with Page Numbers…" action:@selector(previewNumberedContents:) keyEquivalent:@""];
        contents.target=self; contents.enabled=pages.enabled && !_editor.pageElementEditor && !self.tableCell;
    }
    return menu;
}

- (NSArray<NSMenu *> *)documentMenus {
    NSMutableArray *menus = [NSMutableArray array];
    for (NSString *name in @[@"Edit",@"View",@"Insert",@"Format",@"Tools",@"Help"])
        [menus addObject:[self documentMenuNamed:name]];
    return menus;
}

// During hover tracking build only the requested menu. Format in particular
// enumerates the installed fonts and shouldn't slow down switching to Edit.
- (NSMenu *)documentMenuNamed:(NSString *)name {
    if ([name isEqual:@"Edit"]) {
        NSMenu *menu=[self menu:name groups:@[
        @[@"undo",@"redo"], @[@"cut",@"copy",@"paste",@"plain",@"special"], @[@"copyFormat",@"pasteFormat"],
        @[@"select",@"delete"], @[@"find",@"replace",@"goto"]
        ]];
        [menu addItemWithTitle:@"Writing" action:nil keyEquivalent:@""].submenu=[self.editor writingTools:@"Writing"];
        return menu;
    }
    if ([name isEqual:@"View"]) {
        NSMenu *menu=[self menu:name groups:@[@[@"paper",@"zoom",@"fold",@"fullscreen"],@[@"outline",@"bookmarks",@"comments"],@[@"ruler",@"invisibles",@"liveCount"]]];
        [menu addItemWithTitle:@"Ruler Settings" action:nil keyEquivalent:@""].submenu=_editor.measurementMenu;
        [menu addItemWithTitle:@"Reading & Caret" action:nil keyEquivalent:@""].submenu=[_editor writingTools:@"Reading & Caret"];
        [menu addItemWithTitle:@"Customize Toolbar" action:nil keyEquivalent:@""].submenu=self.toolbarOptions;
        return menu;
    }
    if ([name isEqual:@"Insert"]) return self.insertMenu;
    if ([name isEqual:@"Format"]) return self.formatMenu;
    if ([name isEqual:@"Tools"]) return [self menu:name groups:@[
        @[@"spelling",@"count",@"liveCount"],@[@"smartQuotes",@"smartDashes",@"smartLinks"],@[@"history",@"setDate"]
    ]];
    if ([name isEqual:@"Help"]) return [self menu:name groups:@[@[@"search",@"shortcuts"]]];
    return nil;
}

- (void)correctSpelling:(NSMenuItem *)item {
    BLWritingView *editor = self.editor;
    NSRange range = [item.representedObject[@"range"] rangeValue];
    NSString *word = item.representedObject[@"word"];
    if (!editor.editable || NSMaxRange(range) > editor.string.length ||
        ![[editor.string substringWithRange:range] isEqual:word]) return;
    if ([item.identifier isEqual:@"ignoreSpelling"]) {
        [editor ignoreDocumentWord:word];
        [editor setSpellingState:0 range:range];
        return;
    }
    [editor insertText:item.title replacementRange:range];
}

- (void)addSpellingSuggestions:(NSMenu *)menu atIndex:(NSUInteger)index {
    BLWritingView *editor = self.editor;
    if (!editor.editable || index >= editor.string.length) return;
    NSRange range;
    NSNumber *state = [editor.layoutManager temporaryAttribute:NSSpellingStateAttributeName atCharacterIndex:index
                                        longestEffectiveRange:&range inRange:NSMakeRange(0,editor.string.length)];
    if (!(state.integerValue & NSSpellingStateSpellingFlag) || !range.length || [editor spellingExcluded:range] ||
        (editor.selectedRange.length && !NSEqualRanges(range,editor.selectedRange))) return;
    NSString *word = [editor.string substringWithRange:range];
    NSDictionary *context = @{@"word":word,@"range":[NSValue valueWithRange:range]};
    NSArray *suggestions = [NSSpellChecker.sharedSpellChecker guessesForWordRange:NSMakeRange(0,word.length)
                      inString:word language:editor.spellingLanguage inSpellDocumentWithTag:editor.spellCheckerDocumentTag];
    for (NSUInteger i=0; i<MIN(4,suggestions.count); i++) {
        NSMenuItem *item = [menu addItemWithTitle:suggestions[i] action:@selector(correctSpelling:) keyEquivalent:@""];
        item.image = symbol(@"textformat.abc",@"Correction");
        item.target = self;
        item.representedObject = context;
    }
    NSMenuItem *ignore = [menu addItemWithTitle:@"Ignore Spelling" action:@selector(correctSpelling:) keyEquivalent:@""];
    ignore.target = self;
    ignore.identifier = @"ignoreSpelling";
    ignore.representedObject = context;
    [menu addItem:NSMenuItem.separatorItem];
}

- (NSMenu *)contextMenu:(NSMenu *)menu atIndex:(NSUInteger)index {
    BLWritingView *editor = self.editor;
    [editor selectImageAtIndex:index];
    menu.autoenablesItems = NO;
    if ([self contentsLinkAt:index]) {
        [self option:@"Go to Heading" key:@"goHeading" value:[self contentsLinkAt:index] in:menu selected:NO];
        if (editor.editable && [self contentsLinkAt:editor.selectedRange.location]) [self addCommand:@"contents" to:menu];
        [menu addItem:NSMenuItem.separatorItem];
    }
    [self addSpellingSuggestions:menu atIndex:index];
    NSArray *clipboard = editor.editable ? @[@"cut",@"copy",@"paste",@"plain",@"select"] : @[@"copy",@"select"];
    for (NSString *key in clipboard) [self addCommand:key to:menu];
    if (!editor.editable) return menu;
    [menu addItem:NSMenuItem.separatorItem];
    if (editor.hasSelectedImage) {
        if (editor.currentAttributes[@"BLEquation"]) [self addCommand:@"equation" to:menu];
        for (NSString *key in @[@"imageSize",@"width",@"deleteImage"]) [self addCommand:key to:menu];
        [self addCommand:@"comment" to:menu];
    } else {
        if (self.tableCell) [self addCommand:@"table" to:menu];
        if ([self isChecked:@"checklist"]) [self addCommand:@"check" to:menu];
        if (editor.listStyle) [menu addItemWithTitle:@"Bullets & Numbering" action:nil keyEquivalent:@""].submenu = self.listMenu;
        for (NSString *key in @[@"bold",@"italic",@"underline"]) [self addCommand:key to:menu];
        [menu addItemWithTitle:@"Format" action:nil keyEquivalent:@""].submenu = self.formatMenu;
        [self addCommand:@"comment" to:menu];
        if ([self commentAtSelection:NULL]) [self addCommand:@"removeComment" to:menu];
        if ([self annotation:BLBookmarkAttribute range:NULL]) {
            [self addCommand:@"bookmark" to:menu];
            [self addCommand:@"removeBookmark" to:menu];
        }
        [self addCommand:@"link" to:menu];
        if ([self isChecked:@"link"]) [self addCommand:@"unlink" to:menu];
        [self addCommand:@"image" to:menu];
        [self addCommand:@"spelling" to:menu];
    }
    return menu;
}

#pragma mark - Command dispatch

- (NSMenu *)overflowMenu {
    NSMutableOrderedSet *keys = [NSMutableOrderedSet orderedSet];
    for (NSArray *group in self.overflow) [keys addObjectsFromArray:group];
    if (keys.count <= 12) return [self menu:@"More tools" groups:self.overflow];
    // On small windows keep common choices at the top level and group only
    // the commands that actually overflowed, with no omissions or duplicates.
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"More tools"];
    menu.autoenablesItems = NO;
    NSArray *sections = @[
        @[@"",@[@"search",@"undo",@"redo"]],
        @[@"",@[@"style",@"font",@"minus",@"size",@"plus"]],
        @[@"Text",@[@"bold",@"italic",@"underline",@"color",@"highlight",@"paint",@"clear"]],
        @[@"Insert",@[@"link",@"comment",@"image",@"table"]],
        @[@"Paragraph",@[@"align",@"spacing",@"checklist",@"bullets",@"numbers",@"outdent",@"indent"]],
        @[@"",@[@"zoom",@"spelling",@"print"]]
    ];
    for (NSArray *section in sections) {
        NSMutableArray *hidden = [NSMutableArray array];
        for (NSString *key in section[1]) if ([keys containsObject:key]) [hidden addObject:key];
        if (!hidden.count) continue;
        if ([section[0] length] && hidden.count >= 3) {
            NSMenuItem *item = [menu addItemWithTitle:section[0] action:nil keyEquivalent:@""];
            item.image = symbol(@{@"Text":@"textformat.size",@"Insert":@"plus.square",@"Paragraph":@"text.alignleft"}[section[0]],section[0]);
            item.submenu = [self menu:section[0] groups:@[hidden]];
        } else {
            if (menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
            for (NSString *key in hidden) [self addCommand:key to:menu];
        }
    }
    return menu;
}

- (void)toolClicked:(BLToolButton *)button {
    NSString *key = button.identifier;
    if ([key isEqual:@"overflow"]) {
        [BLGlassMenu show:self.overflowMenu below:button];
    } else if (hasDropdown(key)) {
        [BLGlassMenu show:[self optionsFor:key] below:button];
    } else [self run:key];
}

- (void)menuClicked:(NSMenuItem *)item { [self run:item.identifier]; }

- (void)showFonts:(id)sender {
    (void)sender;
    if (!self.editor.editable) return;
    NSView *anchor = self.buttons[@"font"];
    if (self.collapsed || anchor.hidden) anchor = self;
    [BLGlassMenu show:[self optionsFor:@"font"] below:anchor];
}

// Font hover never writes into the editor or its undo manager.
- (void)previewGlassItem:(NSMenuItem *)item {
    [self.fontSample removeFromSuperview];
    self.fontSample=nil;
    if (![item.identifier isEqual:@"font"] || item.action!=@selector(applyOption:) ||
        ![item.representedObject isKindOfClass:NSString.class]) return;
    BLWritingView *editor=self.editor;
    NSRange range=editor.selectedRange;
    if (!range.length || NSMaxRange(range)>editor.string.length || !editor.window) return;
    NSView *container=editor.window.contentView;
    CGFloat w=MIN(480,NSWidth(container.bounds)-32);
    if (w<112 || NSHeight(container.bounds)<142) return;
    NSString *sample=[editor.string substringWithRange:[editor.string rangeOfComposedCharacterSequencesForRange:
        NSMakeRange(range.location,MIN(range.length,640))]];
    NSTextField *field=[NSTextField wrappingLabelWithString:sample];
    field.font=[NSFontManager.sharedFontManager convertFont:[NSFont systemFontOfSize:20] toFamily:item.representedObject];
    field.textColor=ink(); field.backgroundColor=pageColor();
    field.drawsBackground=YES; field.wantsLayer=YES;
    field.layer.cornerRadius=9; field.layer.borderWidth=1; field.layer.borderColor=lineColor().CGColor;
    field.alignment=NSTextAlignmentCenter;
    field.lineBreakMode=NSLineBreakByTruncatingTail;
    field.maximumNumberOfLines=3;
    CGFloat h=MIN(92,MAX(34,[field.cell cellSizeForBounds:NSMakeRect(0,0,w,1000)].height+6));
    field.frame=NSMakeRect(NSWidth(container.bounds)-w-16,container.isFlipped ? NSHeight(container.bounds)-h-32 : 32,w,h);
    [container addSubview:field];
    self.fontSample=field;
}
- (void)applyOption:(NSMenuItem *)sender {
    NSString *key = sender.identifier;
    if (![self canRun:key]) return;
    // Navigation is always relative to the document body, even while editing a running header.
    if ([@[@"outline",@"bookmarks",@"goHeading"] containsObject:key]) [_editor endPageElementEditing];
    BLWritingView *editor = self.editor;
    [self.window makeFirstResponder:editor];
    id value = sender.representedObject;
    if ([key isEqual:@"listStyle"]) [editor applyListStyle:value];
    else if ([key isEqual:@"listStart"]) {
        if ([value isEqual:@"custom"]) {
            BLTextPromptWithAction(self.window,@"Start Numbering at",@"Enter the first number for this item.",
                @"1",@"Apply",^(NSString *text) {
                    NSScanner *scanner = [NSScanner scannerWithString:text];
                    NSInteger number;
                    if ([scanner scanInteger:&number] && scanner.isAtEnd && number>0 && number<=99999999)
                        [editor numberListFrom:number];
                    else NSBeep();
                });
        } else [editor numberListFrom:[value unsignedIntegerValue]];
    }
    else if ([key isEqual:@"font"] || [key isEqual:@"pinFont"]) {
        BOOL pin=[key isEqual:@"pinFont"];
        NSString *pref=pin ? @"BLPinnedFonts" : @"BLRecentFonts";
        NSMutableArray *families=[[NSUserDefaults.standardUserDefaults stringArrayForKey:pref] mutableCopy] ?: [NSMutableArray array];
        BOOL existed=[families containsObject:value];
        [families removeObject:value];
        if (!pin || !existed) [families insertObject:value atIndex:0];
        if (!pin && families.count>5) [families removeLastObject];
        [NSUserDefaults.standardUserDefaults setObject:families forKey:pref];
        if (!pin) [editor changeFamily:value];
    }
    else if ([key isEqual:@"size"]) [editor changePointSize:[value doubleValue]];
    else if ([key isEqual:@"style"]) [self applyStyle:[value integerValue]];
    else if ([key isEqual:@"paper"]) [_editor choosePaper:value];
    else if ([@[@"color",@"highlight",@"cellFill",@"tableStroke"] containsObject:key]) {
        BOOL highlight = [key isEqual:@"highlight"];
        BOOL table = [key isEqual:@"cellFill"] || [key isEqual:@"tableStroke"];
        void (^apply)(NSColor *) = ^(NSColor *color) {
            if (table) [self formatCells:key value:color];
            else [editor applyColor:color highlight:highlight];
        };
        if ([value isEqual:@"custom"]) {
            BLTextPromptWithAction(self.window,command(key)[0],@"Enter a six-digit hex color.",
                highlight ? @"#FDE68A" : [key isEqual:@"cellFill"] ? @"#E2EDFF" : @"#222222",@"Apply",^(NSString *text) {
                    NSString *hex = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                    if ([hex hasPrefix:@"#"]) hex = [hex substringFromIndex:1];
                    unsigned color;
                    NSScanner *scanner = [NSScanner scannerWithString:hex];
                    if (hex.length == 6 && [scanner scanHexInt:&color] && scanner.isAtEnd) apply(BLRGB(color));
                    else NSBeep();
                });
        } else apply(value);
    } else if ([@[@"cellPadding",@"cellAlignment",@"tableBorder"] containsObject:key]) [self formatCells:key value:value];
    else if ([key isEqual:@"align"]) [editor setParagraphAlignment:[value integerValue]];
    else if ([key isEqual:@"spacing"]) [editor setLineSpacingFactor:[value doubleValue]];
    else if ([key isEqual:@"spaceBefore"] || [key isEqual:@"spaceAfter"]) {
        BOOL before = [key isEqual:@"spaceBefore"];
        void (^apply)(CGFloat) = ^(CGFloat points) {
            [editor updateParagraph:command(key)[0] change:^(NSMutableParagraphStyle *p) {
                if (before) p.paragraphSpacingBefore = points;
                else p.paragraphSpacing = points;
            }];
        };
        if ([value isEqual:@"custom"]) {
            NSParagraphStyle *p = editor.currentAttributes[NSParagraphStyleAttributeName];
            NSString *initial = [NSString stringWithFormat:@"%g",before ? p.paragraphSpacingBefore : p.paragraphSpacing];
            BLTextPromptWithAction(self.window,command(key)[0],@"Enter a distance in points, from 0 to 144.",initial,@"Apply",^(NSString *text) {
                NSScanner *scanner = [NSScanner scannerWithString:text];
                double points;
                if ([scanner scanDouble:&points] && scanner.isAtEnd && isfinite(points) && points>=0 && points<=144) apply(points);
                else NSBeep();
            });
        } else apply([value doubleValue]);
    }
    else if ([key isEqual:@"zoom"] && self.runAction) self.runAction([@"zoom:" stringByAppendingString:[value stringValue]]);
    else if ([key isEqual:@"outline"]) {
        NSUInteger index = MIN([value unsignedIntegerValue],editor.string.length);
        editor.selectedRange = NSMakeRange(index,0);
        [editor scrollRangeToVisible:editor.selectedRange];
    } else if ([key isEqual:@"goHeading"]) {
        [self followDocumentLink:value];
    } else if ([key isEqual:@"comments"] || [key isEqual:@"bookmarks"]) {
        NSRange r = [value rangeValue];
        if (NSMaxRange(r) <= editor.string.length) {
            editor.selectedRange = r;
            [editor scrollRangeToVisible:r];
            if ([key isEqual:@"bookmarks"]) [editor showFindIndicatorForRange:r];
            else if (editor.editable) [self addComment:nil];
        }
    } else if ([key isEqual:@"math"] || [key isEqual:@"symbol"]) [editor insertText:value replacementRange:editor.selectedRange];
    else if ([key isEqual:@"table"]) [self insertRows:[value[0] integerValue] columns:[value[1] integerValue]];
    [self refresh];
}

- (void)run:(NSString *)key {
    if (![self canRun:key]) return;
    BLWritingView *editor = self.editor;
    if (self.runAction && ([key isEqual:@"comments"] || [key isEqual:@"comment"])) { self.runAction(key); return; }
    if ([key isEqual:@"search"]) { [self showToolFinder:nil]; return; }
    if ([key isEqual:@"paint"]) { [self paintFormat]; return; }
    [self.window makeFirstResponder:editor];
    if ([key isEqual:@"undo"]) [editor.undoManager undo];
    else if ([key isEqual:@"redo"]) [editor.undoManager redo];
    else if ([key isEqual:@"cut"]) [editor cut:nil];
    else if ([key isEqual:@"copy"]) [editor copy:nil];
    else if ([key isEqual:@"paste"]) [editor paste:nil];
    else if ([key isEqual:@"plain"]) [editor pasteAsPlainText:nil];
    else if ([key isEqual:@"special"]) [editor pasteSpecial:nil];
    else if ([key isEqual:@"select"]) [editor selectAll:nil];
    else if ([key isEqual:@"delete"] || [key isEqual:@"deleteImage"]) [editor delete:nil];
    else if ([key isEqual:@"goto"]) [editor goToLine:nil];
    else if ([key isEqual:@"nextError"]) {
        [editor checkSpelling:nil];
        if (editor.selectedRange.length) {
            NSMenu *corrections = [NSMenu new];
            corrections.autoenablesItems = NO;
            [self addSpellingSuggestions:corrections atIndex:editor.selectedRange.location];
            if (corrections.numberOfItems) {
                [corrections removeItemAtIndex:corrections.numberOfItems-1];
                NSRect screen = [editor firstRectForCharacterRange:editor.selectedRange actualRange:NULL];
                NSRect local = [editor convertRect:[self.window convertRectFromScreen:screen] fromView:nil];
                [BLGlassMenu show:corrections at:NSMakePoint(NSMinX(local),NSMaxY(local)+4) inView:editor];
            }
        }
    }
    else if ([key isEqual:@"continuous"]) editor.continuousSpellCheckingEnabled = !editor.continuousSpellCheckingEnabled;
    else if ([key isEqual:@"grammar"]) editor.grammarCheckingEnabled = !editor.grammarCheckingEnabled;
    else if ([key isEqual:@"correct"]) editor.automaticSpellingCorrectionEnabled = !editor.automaticSpellingCorrectionEnabled;
    else if ([key isEqual:@"smartQuotes"]) editor.automaticQuoteSubstitutionEnabled = !editor.automaticQuoteSubstitutionEnabled;
    else if ([key isEqual:@"smartDashes"]) editor.automaticDashSubstitutionEnabled = !editor.automaticDashSubstitutionEnabled;
    else if ([key isEqual:@"smartLinks"]) editor.automaticLinkDetectionEnabled = !editor.automaticLinkDetectionEnabled;
    else if ([key isEqual:@"ruler"]) {
        _editor.documentRulersVisible = !_editor.documentRulersVisible;
        if (self.runAction) self.runAction(@"ruler");
    }
    else if ([key isEqual:@"invisibles"]) {
        editor.layoutManager.showsInvisibleCharacters = !editor.layoutManager.showsInvisibleCharacters;
        editor.layoutManager.showsControlCharacters = editor.layoutManager.showsInvisibleCharacters;
        editor.needsDisplay = YES;
    }
    else if ([key isEqual:@"plus"]) [editor changeSizeBy:1];
    else if ([key isEqual:@"minus"]) [editor changeSizeBy:-1];
    else if ([key isEqual:@"customSize"] || [key isEqual:@"customSpacing"]) {
        BOOL size = [key isEqual:@"customSize"];
        NSDictionary *attrs = editor.currentAttributes;
        CGFloat current = size ? [attrs[NSFontAttributeName] pointSize] : [attrs[NSParagraphStyleAttributeName] lineHeightMultiple];
        NSString *initial = [NSString stringWithFormat:@"%g",current>0 ? current : (size ? 11.0 : 1.0)];
        BLTextPromptWithAction(self.window,size ? @"Font size" : @"Line spacing",
            size ? @"Size in points, from 1 to 512." : @"Line spacing from 0.5 to 6.",initial,@"Apply",^(NSString *value) {
                NSScanner *scanner = [NSScanner scannerWithString:value];
                double number;
                if (![scanner scanDouble:&number] || !scanner.isAtEnd || !isfinite(number) ||
                    number < (size ? 1 : 0.5) || number > (size ? 512 : 6)) { NSBeep(); return; }
                if (size) [editor changePointSize:number];
                else [editor setLineSpacingFactor:number];
            });
    }
    else if ([key isEqual:@"copyFormat"]) [editor copyStyle:nil];
    else if ([key isEqual:@"pasteFormat"]) [editor pasteStyle:nil];
    else if ([key isEqual:@"bold"]) [editor toggleBold:nil];
    else if ([key isEqual:@"italic"]) [editor toggleItalic:nil];
    else if ([key isEqual:@"underline"]) [editor toggleUnderline:nil];
    else if ([key isEqual:@"strike"]) [editor toggleStrike:nil];
    else if ([key isEqual:@"sub"]) [editor applyScript:-1];
    else if ([key isEqual:@"super"]) [editor applyScript:1];
    else if ([key isEqual:@"upper"]) [editor uppercaseWord:nil];
    else if ([key isEqual:@"lower"]) [editor lowercaseWord:nil];
    else if ([key isEqual:@"titleCase"]) [editor capitalizeWord:nil];
    else if ([key isEqual:@"ltr"] || [key isEqual:@"rtl"]) {
        BOOL rtl = [key isEqual:@"rtl"];
        [editor updateParagraph:@"Writing Direction" change:^(NSMutableParagraphStyle *p) {
            p.baseWritingDirection = rtl ? NSWritingDirectionRightToLeft : NSWritingDirectionLeftToRight;
        }];
    }
    else if ([key isEqual:@"indent"]) [editor adjustIndent:24];
    else if ([key isEqual:@"outdent"]) [editor adjustIndent:-24];
    else if ([key isEqual:@"hanging"]) [editor changeHangingIndent:24];
    else if ([key isEqual:@"hangingLess"]) [editor changeHangingIndent:-24];
    else if ([key isEqual:@"clear"]) [editor clearStyle:nil];
    else if ([key isEqual:@"bullets"] || [key isEqual:@"numbers"]) [editor toggleList:[key isEqual:@"numbers"]];
    else if ([key isEqual:@"check"] || [key isEqual:@"checklist"]) [editor toggleChecklist:[key isEqual:@"check"]];
    else if ([key isEqual:@"equation"]) BLEditEquation(editor);
    else if ([key isEqual:@"image"]) [editor chooseImage:nil];
    else if ([key isEqual:@"width"]) [editor customImageWidth:nil];
    else if ([key isEqual:@"contents"]) [self insertContents];
    else if ([key isEqual:@"bookmark"]) [self editBookmark];
    else if ([key isEqual:@"removeBookmark"]) {
        NSRange range;
        if ([self annotation:BLBookmarkAttribute range:&range]) [self setBookmark:@"" range:range];
    }
    else if ([key isEqual:@"comment"]) [self addComment:nil];
    else if ([key isEqual:@"removeComment"]) {
        NSRange range;
        if ([self commentAtSelection:&range]) [self setComment:@"" range:range];
    }
    else if ([key isEqual:@"link"]) [editor editLink:nil];
    else if ([key isEqual:@"unlink"]) [editor removeLink:nil];
    else if ([key isEqual:@"lineBreak"]) [editor insertLineBreak:nil];
    else if ([key isEqual:@"pageBreak"]) [editor insertText:@"\f" replacementRange:editor.selectedRange];
    else if ([key isEqual:@"divider"]) [editor insertText:@"\n────────────────────\n" replacementRange:editor.selectedRange];
    else if ([key isEqual:@"code"]) [self applyStyle:10];
    else if ([key isEqual:@"unicode"]) {
        BLTextPromptWithAction(self.window,@"Insert Unicode character",@"Enter a hexadecimal code point, such as U+2014.",
            @"U+",@"Insert",^(NSString *text) {
                NSString *hex = [text.uppercaseString stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if ([hex hasPrefix:@"U+"]) hex = [hex substringFromIndex:2];
                NSScanner *scanner = [NSScanner scannerWithString:hex];
                unsigned code;
                if (hex.length > 6 || ![scanner scanHexInt:&code] || !scanner.isAtEnd || code>0x10FFFF ||
                    code<32 || (code>=0xD800 && code<=0xDFFF)) { NSBeep(); return; }
                NSString *glyph = [[NSString alloc] initWithBytes:&code length:sizeof(code) encoding:NSUTF32LittleEndianStringEncoding];
                if (glyph.length) [editor insertText:glyph replacementRange:editor.selectedRange];
            });
    }
    else if ([key isEqual:@"date"] || [key isEqual:@"time"]) {
        BOOL date = [key isEqual:@"date"];
        NSString *text = [NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:date ? NSDateFormatterLongStyle : NSDateFormatterNoStyle
                                                         timeStyle:date ? NSDateFormatterNoStyle : NSDateFormatterShortStyle];
        [editor insertText:text replacementRange:editor.selectedRange];
    }
    else if ([key isEqual:@"customTable"]) {
        BLTextPromptWithAction(self.window,@"Insert table",@"Enter rows × columns. Up to 100 rows and 20 columns.",@"3 × 3",@"Insert",^(NSString *value) {
            NSScanner *scanner = [NSScanner scannerWithString:value];
            NSInteger rows, cols;
            if ([scanner scanInteger:&rows] && [scanner scanCharactersFromSet:[NSCharacterSet characterSetWithCharactersInString:@"xX×,"] intoString:NULL] &&
                [scanner scanInteger:&cols] && scanner.isAtEnd) [self insertRows:rows columns:cols];
            else NSBeep();
        });
    }
    else if ([@[@"selectCell",@"selectRow",@"selectTable"] containsObject:key]) [self selectTablePart:key];
    else if ([@[@"rowAbove",@"rowBelow",@"colLeft",@"colRight",@"deleteRow",@"deleteCol",@"deleteTable"] containsObject:key]) [self editTable:key];
    else if (self.runAction) self.runAction(key);
    [self refresh];
}

- (void)cancelPaint {
    if (self.paintMonitor) [NSEvent removeMonitor:self.paintMonitor];
    self.paintMonitor = nil;
    self.buttons[@"paint"].active = NO;
    self.buttons[@"paint"].needsDisplay = YES;
}

- (void)finishPainting {
    if (!self.paintMonitor) return;
    [self cancelPaint];
    if (self.editor.editable && !self.editor.hiddenOrHasHiddenAncestor) [self.editor pasteStyle:nil];
}

- (void)paintFormat {
    if (self.paintMonitor) { [self cancelPaint]; return; }
    [self.editor copyStyle:nil];
    __weak BLFormatBar *bar = self;
    self.paintMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown|NSEventMaskKeyDown handler:^NSEvent *(NSEvent *event) {
        BLFormatBar *owner = bar;
        if (!owner) return event;
        if (event.type == NSEventTypeLeftMouseDown && event.window == owner.window) {
            if (NSPointInRect([owner convertPoint:event.locationInWindow fromView:nil],owner.buttons[@"paint"].frame)) return event;
            NSPoint p = [owner.editor convertPoint:event.locationInWindow fromView:nil];
            if (NSPointInRect(p,owner.editor.visibleRect)) {
                // The text system tracks drags in its own run-loop mode.
                // Apply once after it has finished updating the selection.
                [owner performSelector:@selector(finishPainting) withObject:nil afterDelay:0];
                return event;
            }
        }
        [owner cancelPaint];
        return event.type == NSEventTypeKeyDown && event.keyCode == 53 ? nil : event;
    }];
    [self refresh];
}

- (void)applyStyle:(NSInteger)style {
    BLWritingView *view = self.editor;
    if (style < 5) { [view applyStyle:style]; return; }
    if (style>=7 && style<=9) {
        NSDictionary *record=[NSUserDefaults.standardUserDefaults dictionaryForKey:@"BLParagraphStyles"][@(style-3).stringValue];
        if (record) {
            [view applyStyleRecord:record toRange:[view.string paragraphRangeForRange:view.selectedRange] level:style-3];
            return;
        }
    }
    [view updateParagraph:@"Paragraph Style" change:^(NSMutableParagraphStyle *p) {
        p.headerLevel = style >= 7 && style <= 9 ? style-3 : 0;
        p.paragraphSpacing = style == 5 || style == 6 ? 12 : 7;
        p.paragraphSpacingBefore = style == 10 ? 0 : 8;
    }];
    NSRange selection = view.selectedRange;
    NSRange paragraphs = [view.string paragraphRangeForRange:selection];
    if (paragraphs.length) view.selectedRange = paragraphs;
    if (style == 10) {
        [view changeFamily:@"Menlo"];
        [view changePointSize:10];
        [view applyColor:BLRGB(0xF0F3F8) highlight:YES];
    } else {
        [view changePointSize:style == 5 ? 26 : style == 6 ? 15 : 20-style];
    }
    view.selectedRange = selection;
    [self refresh];
}

#pragma mark - Local comments

- (void)didEdit:(NSNotification *)note {
    NSTextStorage *text = note.object;
    if (self.hasComments || (text.editedMask & NSTextStorageEditedAttributes)) self.commentsDirty = YES;
}

- (void)refreshCommentMarks {
    self.commentsDirty = NO;
    NSTextStorage *text = self.editor.textStorage;
    NSLayoutManager *layout = self.editor.layoutManager;
    NSColor *mark = BLRGB(0xFFF0B2);
    // Keep comment highlights temporary so they never change the document's
    // actual colors, affect undo, or appear in exported text and printouts.
    if (self.hasComments) {
        for (NSUInteger i=0; i<text.length;) {
            NSRange r;
            NSColor *old = [layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&r];
            if (r.location == NSNotFound || NSMaxRange(r) <= i) break;
            if ([old isEqual:mark]) [layout removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:r];
            i = NSMaxRange(r);
        }
    }
    self.hasComments = NO;
    [text enumerateAttribute:NSToolTipAttributeName inRange:NSMakeRange(0,text.length) options:0
        usingBlock:^(NSString *note, NSRange range, BOOL *stop) {
            (void)stop;
            if (!note.length) return;
            self.hasComments = YES;
            [layout addTemporaryAttribute:NSBackgroundColorAttributeName value:mark forCharacterRange:range];
        }];
}

- (NSString *)commentAtSelection:(NSRange *)range {
    return [self annotation:NSToolTipAttributeName range:range];
}

- (NSString *)annotation:(NSString *)attribute range:(NSRange *)range {
    NSTextStorage *text = self.editor.textStorage;
    NSRange selection = self.editor.selectedRange;
    if (!text.length || selection.location > text.length) return nil;
    NSUInteger index = MIN(selection.location,text.length-1);
    NSRange noteRange;
    NSString *note = [text attribute:attribute atIndex:index longestEffectiveRange:&noteRange inRange:NSMakeRange(0,text.length)];
    if (NSMaxRange(selection) > NSMaxRange(noteRange) || !note.length) return nil;
    if (range) *range = noteRange;
    return note;
}

- (void)setComment:(NSString *)text range:(NSRange)range {
    if (!range.length || NSMaxRange(range) > self.editor.string.length) return;
    [self.editor transformRange:range name:text.length ? @"Comment" : @"Remove Comment" transform:^(NSMutableDictionary *attrs) {
        if (text.length) attrs[NSToolTipAttributeName] = text;
        else [attrs removeObjectForKey:NSToolTipAttributeName];
    }];
    self.commentsDirty = YES;
    [self refresh];
}

- (void)addComment:(id)sender {
    (void)sender;
    if (![self canRun:@"comment"]) return;
    if (self.runAction) { self.runAction(@"comment"); return; }
    NSRange range = self.editor.selectedRange;
    NSString *existing = [self commentAtSelection:&range];
    if (!range.length) range = [self.editor selectionRangeForProposedRange:range granularity:NSSelectByWord];
    if (!range.length || NSMaxRange(range) > self.editor.string.length) { NSBeep(); return; }
    self.editor.selectedRange = range;
    BLTextPromptWithAction(self.window,existing ? @"Edit comment" : @"Add comment",
        existing ? @"Clear the comment to remove it." : @"This comment stays in your local document.",
        existing ?: @"",existing ? @"Save" : @"Comment",^(NSString *text) {
            [self setComment:[text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] range:range];
        });
}

#pragma mark - Document navigation

- (void)setBookmark:(NSString *)name range:(NSRange)range {
    if (!range.length || NSMaxRange(range) > self.editor.string.length) return;
    [self.editor transformRange:range name:name.length ? @"Bookmark" : @"Remove Bookmark" transform:^(NSMutableDictionary *attrs) {
        if (name.length) attrs[BLBookmarkAttribute] = name;
        else [attrs removeObjectForKey:BLBookmarkAttribute];
    }];
}

- (void)editBookmark {
    BLWritingView *editor = self.editor;
    NSRange range = editor.selectedRange;
    NSString *current = [self annotation:BLBookmarkAttribute range:&range];
    if (!range.length) range = [editor selectionRangeForProposedRange:range granularity:NSSelectByWord];
    if (!range.length || NSMaxRange(range) > editor.string.length) { NSBeep(); return; }
    editor.selectedRange = range;
    NSString *label = [editor.string substringWithRange:range];
    label = [label stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (label.length > 60) label = [label substringWithRange:[label rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,60)]];
    BLTextPromptWithAction(self.window,current ? @"Rename bookmark" : @"Add bookmark",
        current ? @"Clear the name to remove this bookmark." : @"Return here from View → Bookmarks.",
        current ?: label,current ? @"Save" : @"Add",^(NSString *result) {
            NSString *name = [result stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (name.length || current) [self setBookmark:name range:range];
        });
}

// Outline and table of contents must agree on heading levels, even when a
// heading contains several inline fonts. Count repeated titles independently.
void BLEnumerateHeadings(NSTextStorage *text, void (^visit)(NSString *, NSRange, NSInteger, NSUInteger, BOOL *)) {
    NSMutableDictionary<NSString *,NSNumber *> *counts = [NSMutableDictionary dictionary];
    BOOL stop = NO;
    for (NSUInteger pos=0; pos<text.length && !stop;) {
        NSRange p = [text.string paragraphRangeForRange:NSMakeRange(pos,0)];
        NSParagraphStyle *style = [text attribute:NSParagraphStyleAttributeName atIndex:pos effectiveRange:NULL];
        if (style.headerLevel > 0) {
            NSString *title = [[text.string substringWithRange:p] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            title = [title stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@""];
            if (title.length) {
                NSUInteger occurrence = counts[title].unsignedIntegerValue + 1;
                counts[title] = @(occurrence);
                visit(title,p,style.headerLevel,occurrence,&stop);
            }
        }
        pos = NSMaxRange(p);
    }
}

// Local fragment links survive RTFD and never launch another application.
// They are independent of the text offsets, so ordinary edits do not break
// navigation. Refreshing the list rebuilds renamed and reordered headings.
static NSString *const headingPrefix = @"#bl-heading-";

static NSString *headingTarget(NSString *title, NSUInteger occurrence) {
    NSString *escaped = [title stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.alphanumericCharacterSet];
    return [NSString stringWithFormat:@"%@%lu-%@",headingPrefix,(unsigned long)occurrence,escaped];
}

- (BOOL)followDocumentLink:(id)link {
    NSString *target = [link isKindOfClass:NSURL.class] ? [link absoluteString] : link;
    if (![target isKindOfClass:NSString.class] || ![target hasPrefix:headingPrefix]) return NO;
    __block NSRange heading = NSMakeRange(NSNotFound,0);
    BLEnumerateHeadings(_editor.textStorage, ^(NSString *title, NSRange paragraph, NSInteger level, NSUInteger occurrence, BOOL *stop) {
        (void)level;
        if ([headingTarget(title,occurrence) isEqual:target]) {
            heading = paragraph;
            *stop = YES;
        }
    });
    if (heading.location == NSNotFound) {
        BLMessage(self.window,@"Heading not found",@"A heading was renamed or removed. Right-click the table of contents and choose Refresh Table of Contents.");
        return YES;
    }
    [_editor endPageElementEditing];
    [self.window makeFirstResponder:self.editor];
    self.editor.selectedRange = NSMakeRange(heading.location,0);
    [self.editor scrollRangeToVisible:heading];
    [self.editor showFindIndicatorForRange:heading];
    return YES;
}

// Only treat whole, unedited generated lines as replaceable. A note typed
// next to a link, or an unrelated web link, must never be overwritten.
- (NSString *)contentsLinkAt:(NSUInteger)index {
    NSTextStorage *text = self.editor.textStorage;
    if (index >= text.length) return nil;
    NSUInteger start, end;
    [text.string getParagraphStart:&start end:NULL contentsEnd:&end forRange:NSMakeRange(index,0)];
    if (start >= end) return nil;
    NSRange r;
    id link = [text attribute:NSLinkAttributeName atIndex:start longestEffectiveRange:&r inRange:NSMakeRange(start,end-start)];
    NSString *target = [link isKindOfClass:NSURL.class] ? [link absoluteString] : link;
    if (![target isKindOfClass:NSString.class] || ![target hasPrefix:headingPrefix] || NSMaxRange(r) != end) return nil;
    NSString *label = [text.string substringWithRange:r];
    NSString *identifier = [target substringFromIndex:headingPrefix.length];
    NSInteger occurrence = identifier.integerValue;
    NSString *generated=[text attribute:@"BLContentsLabel" atIndex:start effectiveRange:NULL];
    if (generated.length) return [generated isEqual:label] ? target : nil;
    if (occurrence < 1 || ![headingTarget(label,occurrence) isEqual:target]) return nil;
    return target;
}

- (NSAttributedString *)numberedContentsFor:(NSRange)insertion {
    BLWritingView *editor=self.editor;
    __block NSArray *numbers=@[];
    NSMutableAttributedString *result=[NSMutableAttributedString new];
    // A long contents list can push its own headings onto later pages.
    // Repaginate with the candidate inserted before showing its preview.
    for (NSInteger iteration=0;iteration<4;iteration++) {
        [result.mutableString setString:@""];
        __block NSUInteger n=0;
        BLEnumerateHeadings(editor.textStorage,^(NSString *title,NSRange range,NSInteger level,NSUInteger occurrence,BOOL *stop) {
            (void)range;(void)stop;
            NSString *number=n<numbers.count ? numbers[n] : @"1";
            n++;
            NSMutableDictionary *a=editor.bodyAttributes.mutableCopy;
            NSMutableParagraphStyle *p=[a[NSParagraphStyleAttributeName] mutableCopy];
            CGFloat width=editor.textContainer.size.width;
            p.firstLineHeadIndent=p.headIndent=MIN(width/3,18*MIN(5,level-1));
            p.tabStops=@[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentRight location:width-3 options:@{}]];
            a[NSParagraphStyleAttributeName]=p;
            a[NSLinkAttributeName]=[NSURL URLWithString:headingTarget(title,occurrence)];
            CGFloat dotWidth=[@"· " sizeWithAttributes:a].width;
            CGFloat available=width-p.headIndent-[title sizeWithAttributes:a].width-[number sizeWithAttributes:a].width-25;
            NSUInteger count=MAX(0,MIN(400,floor(available/MAX(1,dotWidth))));
            NSString *dots=[@"" stringByPaddingToLength:count*2 withString:@"· " startingAtIndex:0];
            NSString *label=number.length ? [NSString stringWithFormat:@"%@  %@\t%@",title,dots,number] : title;
            a[@"BLContentsLabel"]=label;
            [result appendAttributedString:[[NSAttributedString alloc] initWithString:label attributes:a]];
            [a removeObjectsForKeys:@[NSLinkAttributeName,@"BLContentsLabel"]];
            [result appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:a]];
        });
        NSArray *next=[editor headingNumbersWithContents:result range:insertion];
        if ([numbers isEqual:next]) break;
        numbers=next;
    }
    return result.copy;
}
- (void)previewNumberedContents:(id)sender {
    (void)sender;
    if (!self.editor.paperSize.width || self.tableCell || !self.editor.editable) return;
    NSString *source=self.editor.string;
    NSRange current=[source paragraphRangeForRange:self.editor.selectedRange];
    NSRange insertion=NSMakeRange(current.location,0);
    if ([self contentsLinkAt:current.location]) {
        insertion=[source paragraphRangeForRange:NSMakeRange(current.location,0)];
        while (insertion.location && [self contentsLinkAt:insertion.location-1])
            insertion=NSUnionRange(insertion,[source paragraphRangeForRange:NSMakeRange(insertion.location-1,0)]);
        while ([self contentsLinkAt:NSMaxRange(insertion)])
            insertion=NSUnionRange(insertion,[source paragraphRangeForRange:NSMakeRange(NSMaxRange(insertion),0)]);
    }
    NSAttributedString *contents=[self numberedContentsFor:insertion];
    NSMutableArray *rows=[NSMutableArray array];
    [contents.string enumerateLinesUsingBlock:^(NSString *line,BOOL *stop) {
        (void)stop;
        NSArray *parts=[line componentsSeparatedByString:@"\t"];
        NSString *heading=[parts.firstObject stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@" ·"]];
        [rows addObject:@[heading,parts.count>1 ? [@"Page " stringByAppendingString:parts.lastObject] : @"Unnumbered page"]];
    }];
    if (!rows.count) { BLMessage(self.window,@"Table of contents",@"Apply a heading style to at least one paragraph."); return; }
    BLReviewRows(self.window,@"Table of contents",@"Review all linked headings and page numbers. Refresh after later layout changes.",
        rows,insertion.length ? @"Refresh" : @"Insert",NO,^(NSIndexSet *picked) {
            (void)picked;
            if ([self.editor replaceRange:insertion with:contents name:@"Numbered Table of Contents"]) {
                self.editor.selectedRange=NSMakeRange(insertion.location,0);
                [self.editor scrollRangeToVisible:self.editor.selectedRange];
            }
        });
}

- (void)insertContents {
    BLWritingView *editor = self.editor;
    NSUInteger index = editor.selectedRange.location;
    if (index > editor.string.length || self.tableCell) { NSBeep(); return; }
    NSRange p = [editor.string paragraphRangeForRange:NSMakeRange(index,0)];
    NSRange insertion = NSMakeRange(p.location,0);
    BOOL refresh = [self contentsLinkAt:index] != nil;
    if (refresh && editor.paperSize.width && [editor.textStorage attribute:@"BLContentsLabel" atIndex:index effectiveRange:NULL]) {
        [self previewNumberedContents:nil]; return;
    }
    if (refresh) {
        insertion = p;
        while (insertion.location && [self contentsLinkAt:insertion.location-1]) {
            NSRange previous = [editor.string paragraphRangeForRange:NSMakeRange(insertion.location-1,0)];
            insertion = NSUnionRange(insertion,previous);
        }
        while ([self contentsLinkAt:NSMaxRange(insertion)]) {
            NSRange next = [editor.string paragraphRangeForRange:NSMakeRange(NSMaxRange(insertion),0)];
            insertion = NSUnionRange(insertion,next);
        }
    }
    NSMutableAttributedString *result = [NSMutableAttributedString new];
    BLEnumerateHeadings(_editor.textStorage, ^(NSString *title, NSRange range, NSInteger level, NSUInteger occurrence, BOOL *stop) {
        (void)range; (void)stop;
        NSMutableDictionary *attrs = [editor.bodyAttributes mutableCopy];
        NSMutableParagraphStyle *style = [attrs[NSParagraphStyleAttributeName] mutableCopy];
        style.headIndent = style.firstLineHeadIndent = 18 * MIN(5,level-1);
        style.paragraphSpacing = 4;
        attrs[NSParagraphStyleAttributeName] = style;
        attrs[NSLinkAttributeName] = [NSURL URLWithString:headingTarget(title,occurrence)];
        [result appendAttributedString:[[NSAttributedString alloc] initWithString:title attributes:attrs]];
        [attrs removeObjectForKey:NSLinkAttributeName];
        [result appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attrs]];
    });
    if (!result.length) {
        NSMenu *menu = [self optionsFor:@"style"];
        NSMenuItem *hint = [menu insertItemWithTitle:@"Apply a heading style first" action:@selector(menuClicked:) keyEquivalent:@"" atIndex:0];
        hint.enabled = NO;
        [menu insertItem:NSMenuItem.separatorItem atIndex:1];
        [BLGlassMenu show:menu below:self.buttons[@"style"].hidden ? self : self.buttons[@"style"]];
        return;
    }
    if ([editor replaceRange:insertion with:result name:refresh ? @"Refresh Table of Contents" : @"Insert Table of Contents"]) {
        editor.selectedRange = NSMakeRange(insertion.location,0);
        [editor scrollRangeToVisible:editor.selectedRange];
    }
}

#pragma mark - TextKit tables

- (NSTextTableBlock *)tableCell {
    return [self.editor tableCellAt:self.editor.selectedRange.location];
}

- (void)selectTablePart:(NSString *)key {
    NSTextTableBlock *cell = self.tableCell;
    if (!cell) return;
    NSTextStorage *text = self.editor.textStorage;
    NSUInteger index = self.editor.selectedRange.location;
    NSRange range = [text rangeOfTextBlock:cell atIndex:index];
    if (range.location==NSNotFound || !range.length) return;
    if ([key isEqual:@"selectTable"]) {
        range = [text rangeOfTextTable:cell.table atIndex:index];
    } else if ([key isEqual:@"selectRow"]) {
        while (range.location) {
            NSTextTableBlock *previous = [self.editor tableCellAt:range.location-1];
            if (previous.table!=cell.table || previous.startingRow!=cell.startingRow) break;
            NSRange r = [text rangeOfTextBlock:previous atIndex:range.location-1];
            if (r.location>=range.location) break;
            range = NSUnionRange(range,r);
        }
        while (NSMaxRange(range)<text.length) {
            NSTextTableBlock *next = [self.editor tableCellAt:NSMaxRange(range)];
            if (next.table!=cell.table || next.startingRow!=cell.startingRow) break;
            NSRange r = [text rangeOfTextBlock:next atIndex:NSMaxRange(range)];
            if (r.location!=NSMaxRange(range) || !r.length) break;
            range = NSUnionRange(range,r);
        }
    } else if ([text.string characterAtIndex:NSMaxRange(range)-1]=='\n') range.length--;
    if (range.location==NSNotFound) return;
    self.editor.selectedRange = range;
    [self.editor scrollRangeToVisible:range];
}

// Every run and paragraph of a cell must share one block. Copy each affected
// block once and keep the same table, including any enclosing table hierarchy.
- (void)formatCells:(NSString *)key value:(id)value {
    NSTextTableBlock *cell = self.tableCell;
    if (!cell || !self.editor.editable) return;
    NSTextStorage *text = self.editor.textStorage;
    NSRange selection = self.editor.selectedRange;
    NSRange table = [text rangeOfTextTable:cell.table atIndex:selection.location];
    if (table.location==NSNotFound || !table.length) return;
    NSRange range = table;
    if (![key isEqual:@"tableBorder"] && ![key isEqual:@"tableStroke"]) {
        range = [text rangeOfTextBlock:cell atIndex:selection.location];
        if (range.location==NSNotFound || !range.length) return;
        if (selection.length && NSMaxRange(selection)>NSMaxRange(range)) {
            NSUInteger end = MIN(NSMaxRange(table),NSMaxRange(selection))-1;
            NSTextTableBlock *last = [self.editor tableCellAt:end];
            if (last.table!=cell.table) return;
            NSRange other = [text rangeOfTextBlock:last atIndex:end];
            if (other.location==NSNotFound) return;
            range = NSUnionRange(range,other);
        }
    }
    NSMapTable *changed = [NSMapTable strongToStrongObjectsMapTable];
    [self.editor transformRange:range name:command(key)[0] transform:^(NSMutableDictionary *attrs) {
        NSParagraphStyle *style = attrs[NSParagraphStyleAttributeName];
        NSMutableArray *blocks = style.textBlocks.mutableCopy;
        for (NSUInteger i=0; i<blocks.count; i++) {
            NSTextTableBlock *old = blocks[i];
            if (![old isKindOfClass:NSTextTableBlock.class] || old.table!=cell.table) continue;
            NSTextTableBlock *updated = [changed objectForKey:old];
            if (!updated) {
                updated = [old copy];
                if ([key isEqual:@"cellFill"]) updated.backgroundColor = value;
                else if ([key isEqual:@"cellAlignment"]) updated.verticalAlignment = [value unsignedIntegerValue];
                else if ([key isEqual:@"tableStroke"]) [updated setBorderColor:value ?: BLRGB(0xABB5C3)];
                else [updated setWidth:[value doubleValue] type:NSTextBlockAbsoluteValueType
                              forLayer:[key isEqual:@"cellPadding"] ? NSTextBlockPadding : NSTextBlockBorder];
                [changed setObject:updated forKey:old];
            }
            blocks[i] = updated;
            NSMutableParagraphStyle *p = [style mutableCopy];
            p.textBlocks = blocks;
            attrs[NSParagraphStyleAttributeName] = p;
            break;
        }
    }];
    if (!selection.length && selection.location<text.length) {
        NSMutableDictionary *typing = self.editor.typingAttributes.mutableCopy;
        typing[NSParagraphStyleAttributeName] = [text attribute:NSParagraphStyleAttributeName atIndex:selection.location effectiveRange:NULL];
        self.editor.typingAttributes = typing;
    }
}

- (NSAttributedString *)emptyCell {
    return [[NSAttributedString alloc] initWithString:@"\n" attributes:self.editor.bodyAttributes];
}

// New cells inherit the adjacent block geometry, never the text, links or
// comments that happened to be in the neighboring cell.
- (NSAttributedString *)emptyCellLike:(NSAttributedString *)neighbor {
    NSParagraphStyle *source = [neighbor attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
    NSMutableAttributedString *cell = [self.emptyCell mutableCopy];
    NSMutableParagraphStyle *p = [self.editor.bodyAttributes[NSParagraphStyleAttributeName] mutableCopy];
    p.textBlocks = source.textBlocks;
    p.paragraphSpacing = 0;
    [cell addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0,1)];
    return cell;
}

// A block's coordinates are immutable. Rebuild the grid in one undoable
// edit while carrying forward per-edge styling, padding and cell geometry.
- (NSAttributedString *)tableWithRows:(NSArray<NSArray<NSAttributedString *> *> *)rows source:(NSTextTable *)source {
    NSUInteger count = rows.firstObject.count;
    NSTextTable *table = source ? [source copy] : [NSTextTable new];
    table.numberOfColumns = count;
    if (!source) {
        table.collapsesBorders = YES;
        table.layoutAlgorithm = NSTextTableFixedLayoutAlgorithm;
        // A full-width table clips the outer half of its last collapsed
        // border in the text container, including in the print layout.
        [table setContentWidth:99.5 type:NSTextBlockPercentageValueType];
    }
    NSMutableAttributedString *output = [[NSMutableAttributedString alloc] init];
    for (NSUInteger i=0; i<rows.count; i++) {
        for (NSUInteger j=0; j<count; j++) {
            NSTextTableBlock *block = [[NSTextTableBlock alloc] initWithTable:table startingRow:i rowSpan:1 startingColumn:j columnSpan:1];
            NSMutableAttributedString *cell = [rows[i][j] mutableCopy];
            if (source) {
                NSParagraphStyle *p = [cell attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
                NSTextTableBlock *old = (NSTextTableBlock *)p.textBlocks.lastObject;
                for (NSRectEdge edge=NSMinXEdge; edge<=NSMaxYEdge; edge++) {
                    for (NSTextBlockLayer layer=NSTextBlockPadding; layer<=NSTextBlockMargin; layer++)
                        [block setWidth:[old widthForLayer:layer edge:edge] type:[old widthValueTypeForLayer:layer edge:edge]
                               forLayer:layer edge:edge];
                    [block setBorderColor:[old borderColorForEdge:edge] forEdge:edge];
                }
                for (NSTextBlockDimension dim=NSTextBlockWidth; dim<=NSTextBlockMaximumHeight; dim++) {
                    if (dim>NSTextBlockMaximumWidth && dim<NSTextBlockHeight) continue;
                    CGFloat size = [old valueForDimension:dim];
                    if (size>0) [block setValue:size type:[old valueTypeForDimension:dim] forDimension:dim];
                }
                block.verticalAlignment = old.verticalAlignment;
                block.backgroundColor = old.backgroundColor;
            } else {
                [block setWidth:5 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding];
                [block setWidth:1 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockBorder];
                [block setBorderColor:BLRGB(0xABB5C3)];
            }
            if (!source || source.numberOfColumns!=count)
                [block setContentWidth:100.0/count type:NSTextBlockPercentageValueType];
            if (![cell.string hasSuffix:@"\n"]) [cell appendAttributedString:self.emptyCell];
            [cell enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,cell.length) options:0
                usingBlock:^(NSParagraphStyle *style, NSRange range, BOOL *stop) {
                    (void)stop;
                    NSMutableParagraphStyle *p = [style mutableCopy] ?: [NSMutableParagraphStyle new];
                    p.textBlocks = @[block];
                    if (!source) p.paragraphSpacing = 0;
                    [cell addAttribute:NSParagraphStyleAttributeName value:p range:range];
                }];
            [output appendAttributedString:cell];
        }
    }
    return output;
}

#import "tabletools.inc"

- (void)parallelTranslation:(id)sender {
    (void)sender;
    BLWritingView *v=self.editor;
    if (self.tableCell || !v.editable) return;
    NSMutableArray *rows=[NSMutableArray array];
    NSRange selected=v.selectedRange;
    for (NSUInteger i=selected.location;i<NSMaxRange(selected);) {
        NSRange part=NSIntersectionRange([v.string paragraphRangeForRange:NSMakeRange(i,0)],selected);
        NSMutableAttributedString *source=[[v.textStorage attributedSubstringFromRange:part] mutableCopy];
        if (![source.string hasSuffix:@"\n"]) [source appendAttributedString:self.emptyCell];
        [rows addObject:@[source,self.emptyCell]];
        i=NSMaxRange(part);
    }
    [self insertGrid:rows.count ? rows : @[@[self.emptyCell,self.emptyCell]]];
}

- (void)insertRows:(NSInteger)rows columns:(NSInteger)columns {
    if (self.tableCell || rows < 1 || rows > 100 || columns < 1 || columns > 20) { NSBeep(); return; }
    NSMutableArray *grid = [NSMutableArray array];
    NSAttributedString *blank = self.emptyCell;
    for (NSInteger i=0;i<rows;i++) {
        NSMutableArray *line = [NSMutableArray array];
        for (NSInteger j=0;j<columns;j++) [line addObject:blank];
        [grid addObject:line];
    }
    [self insertGrid:grid];
}
- (void)insertGrid:(NSArray *)grid {
    BLWritingView *view=self.editor;
    if (self.tableCell || !view.editable || !grid.count) return;
    NSAttributedString *blank=self.emptyCell;
    NSRange range=view.selectedRange;
    BOOL separate = range.location && [view.string characterAtIndex:range.location-1] != '\n';
    NSMutableAttributedString *text = [[NSMutableAttributedString alloc] init];
    if (separate) [text appendAttributedString:blank];
    NSUInteger start = range.location + text.length;
    [text appendAttributedString:[self tableWithRows:grid source:nil]];
    if (NSMaxRange(range) == view.string.length) [text appendAttributedString:blank];
    if ([view replaceRange:range with:text name:@"Insert Table"]) {
        view.selectedRange = NSMakeRange(start,0);
        view.typingAttributes = [view.textStorage attributesAtIndex:start effectiveRange:NULL];
        [view scrollRangeToVisible:view.selectedRange];
    }
}

#import "datacells.inc"

- (void)editTable:(NSString *)key {
    NSTextTableBlock *cell = self.tableCell;
    if (!cell) return;
    NSTextStorage *text = self.editor.textStorage;
    NSRange range = [text rangeOfTextTable:cell.table atIndex:self.editor.selectedRange.location];
    if (range.location == NSNotFound) return;
    if ([key isEqual:@"deleteTable"]) {
        [self.editor replaceRange:range with:[[NSAttributedString alloc] initWithString:@""] name:@"Delete Table"];
        return;
    }
    if ([@[@"grid:header",@"grid:headers",@"grid:keepRow"] containsObject:key]) {
        [self markTableRows:[key substringFromIndex:5] range:range]; return;
    }
    if ([key isEqual:@"grid:exportTable"]) {
        NSMutableArray *parts=[NSMutableArray array];
        NSInteger row=-1;
        for (NSUInteger pos=range.location;pos<NSMaxRange(range);) {
            NSTextTableBlock *block=[self.editor tableCellAt:pos];
            if (!block || block.table!=cell.table) return;
            NSRange run=[text rangeOfTextBlock:block atIndex:pos];
            if (run.location!=pos || !run.length) return;
            if (block.startingRow!=row) { row=block.startingRow; [parts addObject:[NSMutableArray array]]; }
            [parts.lastObject addObject:[text attributedSubstringFromRange:run]];
            pos=NSMaxRange(run);
        }
        [self updateGrid:@"exportTable" rows:parts cell:cell range:range];
        return;
    }
    NSMutableArray<NSMutableArray *> *rows = [NSMutableArray array];
    // Preserve the entire contents of each cell, including multi-paragraph
    // text and pictures. Skip structural edits to imported merged tables.
    for (NSUInteger pos=range.location; pos<NSMaxRange(range);) {
        NSParagraphStyle *p = [text attribute:NSParagraphStyleAttributeName atIndex:pos effectiveRange:NULL];
        NSTextTableBlock *block = (NSTextTableBlock *)p.textBlocks.lastObject;
        if (p.textBlocks.count != 1 || ![block isKindOfClass:NSTextTableBlock.class] || block.table != cell.table ||
            block.rowSpan != 1 || block.columnSpan != 1) { NSBeep(); return; }
        NSRange r = [text rangeOfTextBlock:block atIndex:pos];
        if (r.location != pos || !r.length || NSMaxRange(r)>NSMaxRange(range)) { NSBeep(); return; }
        if (!block.startingColumn) [rows addObject:[NSMutableArray array]];
        if (block.startingRow != (NSInteger)rows.count-1 || block.startingColumn != (NSInteger)rows.lastObject.count) { NSBeep(); return; }
        [rows.lastObject addObject:[text attributedSubstringFromRange:r]];
        pos += r.length;
    }
    NSUInteger columns = cell.table.numberOfColumns;
    for (NSArray *line in rows) if (line.count != columns) { NSBeep(); return; }
    if ([key hasPrefix:@"data:"]) {
        [self updateData:[key substringFromIndex:5] rows:rows cell:cell range:range];
        return;
    }
    if ([key hasPrefix:@"grid:"]) {
        [self updateGrid:[key substringFromIndex:5] rows:rows cell:cell range:range];
        return;
    }
    NSInteger row = cell.startingRow, column = cell.startingColumn;
    if ([key isEqual:@"deleteRow"] && [self referencesRow:row rows:rows]) {
        BLChoice(self.window,@"Referenced cells",@"Deleting this row will leave a formula or chart without a source. Recalculate will show #REF!.",@"Delete Row",@"Cancel",^(BOOL yes){
            if (yes && self.tableCell==cell) [self editTable:@"deleteRowConfirmed"];
        });
        return;
    }
    if ([key isEqual:@"deleteRowConfirmed"]) key=@"deleteRow";
    if ([key isEqual:@"deleteRow"]) [rows removeObjectAtIndex:row];
    else if ([key isEqual:@"deleteCol"]) for (NSMutableArray *line in rows) [line removeObjectAtIndex:column];
    else if ([key hasPrefix:@"row"] || [key isEqual:@"appendRow"]) {
        NSMutableArray *line = [NSMutableArray array];
        for (NSUInteger i=0;i<columns;i++) [line addObject:[self emptyCellLike:rows[row][i]]];
        if ([key isEqual:@"appendRow"]) { column=0; key=@"rowBelow"; }
        if ([key isEqual:@"rowBelow"]) row++;
        [rows insertObject:line atIndex:row];
    } else {
        if ([key isEqual:@"colRight"]) column++;
        for (NSMutableArray *line in rows) [line insertObject:[self emptyCellLike:line[cell.startingColumn]] atIndex:column];
    }
    if (!rows.firstObject.count) { [self editTable:@"deleteTable"]; return; }
    row = MIN(row,(NSInteger)rows.count-1);
    column = MIN(column,(NSInteger)rows.firstObject.count-1);
    NSUInteger index = range.location;
    for (NSInteger i=0;i<=row;i++) {
        for (NSInteger j=0;j<(i==row ? column : (NSInteger)rows[i].count);j++) {
            index += [rows[i][j] length];
        }
    }
    if ([self.editor replaceRange:range with:[self tableWithRows:rows source:cell.table] name:command(key)[0]]) {
        self.editor.selectedRange = NSMakeRange(index,0);
        self.editor.typingAttributes = [text attributesAtIndex:index effectiveRange:NULL];
        [self.editor scrollRangeToVisible:self.editor.selectedRange];
    }
}

#pragma mark - Tool finder and point size fields

- (void)collect:(NSMenu *)menu into:(NSMutableArray<NSMenuItem *> *)results {
    for (NSMenuItem *item in menu.itemArray) {
        if (item.separatorItem || [item.identifier isEqual:@"search"]) continue;
        if (item.submenu && ![@[@"font",@"color",@"highlight",@"math",@"outline",@"comments",@"bookmarks",@"size",@"zoom",
                @"spaceBefore",@"spaceAfter",@"cellFill",@"cellPadding",@"cellAlignment",@"tableBorder",@"tableStroke"] containsObject:item.identifier]) {
            [self collect:item.submenu into:results];
        } else {
            [results addObject:[item copy]];
        }
    }
}

- (void)runFileCommand:(NSMenuItem *)sender {
    // A file action may change screens. End the temporary search field edit
    // before forwarding the original item, including its tag and payload.
    NSMenuItem *item = sender.representedObject;
    [self.window makeFirstResponder:self.editor];
    [NSApp sendAction:item.action to:item.target from:item];
}

- (void)collectFileCommands:(NSMenu *)file into:(NSMutableArray<NSMenuItem *> *)results {
    NSMutableSet *titles = [NSMutableSet set];
    for (NSMenuItem *item in results) [titles addObject:item.title.lowercaseString];
    for (NSMenuItem *group in file.itemArray) {
        if (group.hidden || group.separatorItem) continue;
        NSArray *items = group.submenu ? group.submenu.itemArray : @[group];
        for (NSMenuItem *item in items) {
            if (item.hidden || !item.action || item.separatorItem) continue;
            NSString *title = group.submenu ? [NSString stringWithFormat:@"%@ %@",group.title,item.title] : item.title;
            if ([titles containsObject:title.lowercaseString]) continue;
            NSMenuItem *commandItem = [item copy];
            commandItem.title = title;
            commandItem.representedObject = item;
            commandItem.target = self;
            commandItem.action = @selector(runFileCommand:);
            [results addObject:commandItem];
            [titles addObject:title.lowercaseString];
        }
    }
}

- (void)showToolFinder:(id)sender {
    (void)sender;
    if (self.collapsed && self.runAction) self.runAction(@"fold");
    [self.window.contentView layoutSubtreeIfNeeded];
    NSMutableArray *items = [NSMutableArray array];
    for (NSMenu *menu in self.documentMenus) [self collect:menu into:items];
    if (self.fileCommands) [self collectFileCommands:self.fileCommands() into:items];
    self.searchItems = items;
    self.finder.hidden = NO;
    self.finder.stringValue = @"";
    [self.window makeFirstResponder:self.finder];
    [self updateSearch];
}

- (void)updateSearch {
    NSString *query = [self.finder.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSMenu *matches = [[NSMenu alloc] initWithTitle:@"Search the menus"];
    matches.autoenablesItems = NO;
    if (query.length) {
        NSMutableArray *suggestions = [NSMutableArray array];
        for (NSMenuItem *item in self.searchItems) {
            NSRange match = [item.title rangeOfString:query options:NSCaseInsensitiveSearch | NSDiacriticInsensitiveSearch];
            if (match.location == 0) [matches addItem:[item copy]];
            else if (match.location != NSNotFound ||
                (item.identifier && [command(item.identifier).firstObject localizedCaseInsensitiveContainsString:query])) {
                [suggestions addObject:item];
            }
            if (matches.numberOfItems >= 20) break;
        }
        for (NSMenuItem *item in suggestions) {
            if (matches.numberOfItems >= 20) break;
            [matches addItem:[item copy]];
        }
    } else {
        for (NSString *key in @[@"find",@"print",@"count",@"font",@"style",@"table",@"image",@"history"]) [self addCommand:key to:matches];
    }
    if (!matches.numberOfItems) [self option:@"No matching tools" key:@"search" value:nil in:matches selected:NO].enabled = NO;
    [BLGlassMenu show:matches below:self.finder];
}

- (void)controlTextDidBeginEditing:(NSNotification *)note {
    if (note.object == self.sizeField) self.needsDisplay = YES;
}

- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object == self.finder) [self updateSearch];
}

- (void)controlTextDidEndEditing:(NSNotification *)note {
    if (note.object == self.finder) {
        [BLGlassMenu close];
        self.finder.hidden = YES;
        self.searchItems = nil;
    } else if (note.object == self.sizeField) {
        self.needsDisplay = YES;
        BOOL cancel = [note.userInfo[@"NSTextMovement"] integerValue] == NSCancelTextMovement;
        NSScanner *scanner = [NSScanner scannerWithString:self.sizeField.stringValue];
        double size;
        if (!cancel && [scanner scanDouble:&size] && scanner.isAtEnd && isfinite(size) && size >= 1 && size <= 512) {
            NSFont *font = self.editor.currentAttributes[NSFontAttributeName];
            if (fabs(font.pointSize-size) > 0.001) [self.editor changePointSize:size];
        }
        NSFont *current = self.editor.currentAttributes[NSFontAttributeName];
        self.sizeField.stringValue = [NSString stringWithFormat:@"%g",current.pointSize];
        [self refresh];
    }
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)selector {
    (void)textView;
    if (selector == @selector(cancelOperation:)) {
        if (control == self.sizeField) {
            NSFont *font = self.editor.currentAttributes[NSFontAttributeName];
            self.sizeField.stringValue = [NSString stringWithFormat:@"%g",font.pointSize];
        }
        [self.window makeFirstResponder:self.editor];
        return YES;
    }
    if (selector == @selector(insertNewline:)) {
        [self.window makeFirstResponder:self.editor];
        return YES;
    }
    return NO;
}
@end
