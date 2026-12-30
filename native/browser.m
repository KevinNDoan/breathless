#import "browser.h"
#import "appearance.h"
#import "glass.h"
#import <QuartzCore/QuartzCore.h>

@implementation BLListEntry
@end

static NSTextField *caption(NSString *value, CGFloat size, NSFontWeight weight, NSColor *color) {
    NSTextField *field = [NSTextField labelWithString:value];
    BLUseInterfaceFont(field,[NSFont systemFontOfSize:size weight:weight]);
    field.textColor = color;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    field.maximumNumberOfLines = 1;
    return field;
}

static NSImage *icon(NSString *name, CGFloat size) {
    NSImage *image = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
    return [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightRegular]];
}


static NSArray *BLQueryWords(NSString *query,BOOL negative) {
    static NSRegularExpression *tokens;
    static dispatch_once_t once;
    dispatch_once(&once,^{ tokens=[NSRegularExpression regularExpressionWithPattern:@"-?\"[^\"]+\"|[^\\s()]+" options:0 error:NULL]; });
    NSMutableArray *words=[NSMutableArray array];
    for (NSTextCheckingResult *hit in [tokens matchesInString:query ?: @"" options:0 range:NSMakeRange(0,query.length)]) {
        NSString *term=[query substringWithRange:hit.range];
        if ([term hasPrefix:@"-"]!=negative || [@[@"OR",@"AND",@"|"] containsObject:term] || [term hasPrefix:@"NEAR/"] ||
            [term hasPrefix:@"from:"] || [term hasPrefix:@"through:"]) continue;
        if (negative) term=[term substringFromIndex:1];
        if ([term hasPrefix:@"title:"] || [term hasPrefix:@"folder:"]) term=[term substringFromIndex:[term rangeOfString:@":"].location+1];
        [words addObject:term];
    }
    return words;
}
static NSAttributedString *highlightMatches(NSString *value, NSString *query, CGFloat size, NSColor *foreground) {
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    NSMutableAttributedString *result = [[NSMutableAttributedString alloc] initWithString:value ?: @""
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:size*BLInterfaceScale()],NSForegroundColorAttributeName:foreground,
                     NSParagraphStyleAttributeName:style}];
    for (NSString *term in BLQueryWords(query,NO)) {
        NSString *needle = [term stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"#\""]];
        if (!needle.length) continue;
        NSRange search = NSMakeRange(0,result.length);
        while (search.length) {
            NSRange found = [value rangeOfString:needle options:NSCaseInsensitiveSearch|NSDiacriticInsensitiveSearch range:search];
            if (found.location == NSNotFound || !found.length) break;
            [result addAttributes:@{NSForegroundColorAttributeName:BLRGB(0x174FAD),
                NSBackgroundColorAttributeName:BLRGB(0xDDEAFF)} range:found];
            search = NSMakeRange(NSMaxRange(found),result.length - NSMaxRange(found));
        }
    }
    return result;
}

@interface BLSearchField : NSTextField
@end
@implementation BLSearchField
- (BOOL)becomeFirstResponder {
    BOOL result = [super becomeFirstResponder];
    self.superview.needsDisplay = YES;
    return result;
}
- (void)textDidEndEditing:(NSNotification *)notification {
    [super textDidEndEditing:notification];
    self.superview.needsDisplay = YES;
}
@end

@interface BLSearchBox : NSView
@property (nonatomic,strong) BLSearchField *field;
@property (nonatomic,strong) NSButton *clear;
@property (nonatomic,strong) NSTrackingArea *tracking;
@property BOOL hovered;
@end
@implementation BLSearchBox
- (BOOL)isFlipped { return YES; }
- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    self.field = [BLSearchField new];
    self.field.bordered = self.field.drawsBackground = NO;
    self.field.focusRingType = NSFocusRingTypeNone;
    BLUseInterfaceType(self.field,14);
    self.field.textColor = ink();
    self.field.usesSingleLineMode = YES;
    self.field.cell.scrollable = YES;
    self.field.placeholderAttributedString = [[NSAttributedString alloc] initWithString:@"Search files"
        attributes:@{NSForegroundColorAttributeName:muted(),NSFontAttributeName:self.field.font}];
    [self.field setAccessibilityLabel:@"Search files"];
    [self addSubview:self.field];
    self.clear = [NSButton buttonWithImage:icon(@"xmark.circle.fill",15) target:nil action:nil];
    self.clear.contentTintColor = muted();
    self.clear.bordered = NO;
    self.clear.toolTip = @"Clear search";
    [self.clear setAccessibilityLabel:@"Clear search"];
    [self addSubview:self.clear];
    return self;
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.tracking) [self removeTrackingArea:self.tracking];
    self.tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingInVisibleRect |
        NSTrackingActiveInKeyWindow | NSTrackingMouseEnteredAndExited owner:self userInfo:nil];
    [self addTrackingArea:self.tracking];
}
- (void)mouseEntered:(NSEvent *)event { (void)event; self.hovered=YES; self.needsDisplay=YES; }
- (void)mouseExited:(NSEvent *)event { (void)event; self.hovered=NO; self.needsDisplay=YES; }
- (void)mouseDown:(NSEvent *)event { (void)event; [self.window makeFirstResponder:self.field]; }
- (void)layout {
    [super layout];
    CGFloat w = NSWidth(self.bounds), mid = NSMidY(self.bounds);
    CGFloat fieldHeight=MAX(20,ceil(self.field.intrinsicContentSize.height)+2);
    self.field.frame = NSMakeRect(37,round(mid-fieldHeight/2),MAX(20,w-86),fieldHeight);
    self.clear.frame = NSMakeRect(w-37,mid-14,28,28);
    self.clear.hidden = !self.field.stringValue.length;
}
- (void)drawRect:(NSRect)rect {
    (void)rect;
    CGFloat w = NSWidth(self.bounds), mid = NSMidY(self.bounds);
    BOOL active = self.field.currentEditor != nil;
    if (active) {
        [BLRGB(0xE0EBFF) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:14 yRadius:14] fill];
    }
    NSBezierPath *box = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,2.5,2.5) xRadius:11 yRadius:11];
    [NSColor.whiteColor setFill]; [box fill];
    [BLRGB(active ? 0x4072D6 : self.hovered ? 0x98A5B8 : 0xC6CEDA) setStroke]; box.lineWidth = active ? 1.4 : 1; [box stroke];
    NSImage *lens = [icon(@"magnifyingglass",15) imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPaletteColors:@[active ? BLRGB(0x2864D7) : muted()]]];
    [lens drawInRect:NSMakeRect(15,round(mid-lens.size.height/2),lens.size.width,lens.size.height)
        fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    if (!self.field.stringValue.length && w > 192) {
        NSBezierPath *key = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(w-45,mid-10,31,20) xRadius:5 yRadius:5];
        [BLRGB(0xF5F7FA) setFill]; [key fill];
        [BLRGB(0xE0E5EC) setStroke]; [key stroke];
        NSDictionary *keyAttrs=@{NSFontAttributeName:[NSFont systemFontOfSize:11*BLInterfaceScale()], NSForegroundColorAttributeName:muted()};
        NSSize keySize=[@"⌘F" sizeWithAttributes:keyAttrs];
        [@"⌘F" drawAtPoint:NSMakePoint(round(w-29.5-keySize.width/2),round(mid-keySize.height/2)) withAttributes:keyAttrs];
    }
}
@end

static NSString *kindLabel(BLFileKind kind) {
    return @[@"Document",@"LaTeX",@"Manuscript"][kind];
}
static NSString *kindSymbol(BLFileKind kind) {
    return @[@"doc.richtext.fill",@"doc.text.fill",@"book.closed.fill"][kind];
}
static NSColor *kindColor(BLFileKind kind) {
    return BLRGB(((unsigned[]){0x3576E6,0x18865D,0x8360B7})[kind]);
}

@interface BLMatchRow : BLHoverButton
@property (nonatomic,strong) BLListEntry *entry;
@property (nonatomic,copy) NSString *query;
@property BOOL chosen;
@end
@implementation BLMatchRow
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect {
    (void)rect;
    CGFloat w = NSWidth(self.bounds), mid = NSMidY(self.bounds);
    if (self.chosen || self.highlighted) {
        [BLRGB(0xEAF1FF) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:9 yRadius:9] fill];
    }
    NSColor *color = kindColor(self.entry.kind);
    NSImage *symbol = [icon(self.entry ? kindSymbol(self.entry.kind) :
        @"magnifyingglass",self.entry ? 19 : 14) imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPaletteColors:@[color]]];
    [symbol drawInRect:NSMakeRect(round(21-symbol.size.width/2),round(mid-symbol.size.height/2),symbol.size.width,symbol.size.height)
        fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    if (self.entry) {
        [highlightMatches(self.entry.title,self.query,14,ink()) drawInRect:NSMakeRect(41,mid-22,w-56,22)];
        NSString *snippet = self.entry.preview.length ? self.entry.preview : kindLabel(self.entry.kind);
        [highlightMatches(snippet,self.query,12,muted()) drawInRect:NSMakeRect(41,mid+1,w-56,20)];
    } else {
        [highlightMatches(@"Show all results",@"",13,color) drawInRect:NSMakeRect(41,mid-10,w-78,21)];
        [@"↩" drawAtPoint:NSMakePoint(w-27,mid-9) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:14],
            NSForegroundColorAttributeName:muted()}];
    }
}
@end

@interface BLMatchPanel : NSView
@end
@implementation BLMatchPanel
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)rect {
    (void)rect;
    [lineColor() setFill];
    NSRectFill(NSMakeRect(14,NSHeight(self.bounds)-47,NSWidth(self.bounds)-28,1));
}
@end

@interface BLNavButton : BLHoverButton
@property BOOL primary;
@property BOOL active, compact, outlined;
@end
@implementation BLNavButton
- (void)refreshBackground {
    [super refreshBackground];
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)rect {
    if (self.active || self.primary || self.highlighted) {
        [(self.primary ? BLRGB(self.highlighted ? 0x2049A8 : self.hovering ? 0x2058C6 : 0x2864D7) : BLRGB(0xE6EBF3)) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:9 yRadius:9] fill];
    }
    if (self.outlined) {
        [lineColor() setStroke];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0.5,0.5) xRadius:9 yRadius:9] stroke];
    }
    (void)rect;
    NSColor *color = self.primary ? BLPrimaryForeground() : ink();
    NSDictionary *attributes = @{NSFontAttributeName:self.font, NSForegroundColorAttributeName:color};
    NSSize size = [self.title sizeWithAttributes:attributes];
    CGFloat x = !self.title.length ? round(NSMidX(self.bounds)-8) :
        self.primary || self.compact || self.outlined ? round((NSWidth(self.bounds)-size.width-24)/2) : 14;
    NSImage *symbol = [self.image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPaletteColors:@[color]]];
    NSSize imageSize = symbol.size;
    [symbol drawInRect:NSMakeRect(x+(16-imageSize.width)/2,round(NSMidY(self.bounds)-imageSize.height/2), imageSize.width,imageSize.height)
        fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    NSMutableParagraphStyle *line=[NSMutableParagraphStyle new];
    line.lineBreakMode=NSLineBreakByTruncatingTail;
    [self.title drawInRect:NSMakeRect(x+24,round(NSMidY(self.bounds)-size.height/2),MAX(0,NSWidth(self.bounds)-x-30),ceil(size.height)+1)
            withAttributes:@{NSParagraphStyleAttributeName:line,NSFontAttributeName:self.font,NSForegroundColorAttributeName:color}];
}
@end

#import "browserfolders.inc"

@interface BLBrowser (SearchNavigation)
- (void)cancelSearch:(id)sender;
- (BOOL)showingResults;
- (BLListEntry *)itemAtRow:(NSInteger)row;
- (void)itemMenuAtRow:(NSInteger)row point:(NSPoint)point inView:(NSView *)view;
@end

@interface BLBrowserTable : NSTableView
@property (nonatomic, weak) BLBrowser *browser;
@end
@implementation BLBrowserTable
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger index = [self rowAtPoint:p];
    if (![self.browser itemAtRow:index]) {
        [self.browser.target fileAreaMenuAt:p inView:self];
        return;
    }
    if (![self.selectedRowIndexes containsIndex:index]) [self selectRowIndexes:[NSIndexSet indexSetWithIndex:index] byExtendingSelection:NO];
    [self.browser itemMenuAtRow:index point:p inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 53 && self.browser.showingResults) { [self.browser cancelSearch:nil]; return; }
    if (event.keyCode == 36 || event.keyCode == 76) { [self.browser openSelection]; return; }
    NSInteger row = self.selectedRow;
    if (event.keyCode == 109 && (event.modifierFlags & NSEventModifierFlagShift) &&
        [self.browser itemAtRow:row]) {
        NSRect frame = [self rectOfRow:row];
        [self.browser itemMenuAtRow:row point:NSMakePoint(72,NSMidY(frame)) inView:self];
        return;
    }
    [super keyDown:event];
    if (self.selectedRow != row) {
        uint64_t entry=[self.browser itemAtRow:self.selectedRow].entryID;
        if (entry) [self.browser.target selectForActions:entry];
    }
}
@end

@interface BLBrowserRow : NSTableRowView
@property (nonatomic, strong) NSTrackingArea *tracking;
@property BOOL hovered;
@end
@implementation BLBrowserRow
- (NSBackgroundStyle)interiorBackgroundStyle { return NSBackgroundStyleNormal; }
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.tracking) [self removeTrackingArea:self.tracking];
    self.tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingInVisibleRect |
        NSTrackingActiveInKeyWindow | NSTrackingMouseEnteredAndExited owner:self userInfo:nil];
    [self addTrackingArea:self.tracking];
}
- (void)mouseEntered:(NSEvent *)event { (void)event; self.hovered = YES; self.needsDisplay = YES; }
- (void)mouseExited:(NSEvent *)event { (void)event; self.hovered = NO; self.needsDisplay = YES; }
- (void)drawBackgroundInRect:(NSRect)rect {
    (void)rect;
    if (self.hovered) {
        [BLRGB(0xF6F7F8) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0,2) xRadius:10 yRadius:10] fill];
    }
}
- (void)drawSelectionInRect:(NSRect)rect {
    (void)rect;
    [BLRGB(0xEBF2FF) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,0,2) xRadius:10 yRadius:10] fill];
}
@end

// Header tags 0 and 2 are Name and Type. The remaining slots represent
// checked metrics in menu order. The first slot also reads legacy preferences.
static NSInteger BLMetricIndex(BLBrowser *browser, NSInteger tag) {
    if (tag<=0 || tag==2) return -1;
    NSUInteger mask=browser.infoMask ?: (1u<<browser.infoColumn);
    NSInteger slot=tag==1 ? 0 : tag-2;
    for (NSInteger i=0;i<5;i++) if ((mask&(1u<<i)) && !slot--) return i;
    return -1;
}
static CGFloat BLMetricFrames(BLBrowser *browser,NSArray<NSView *> *views,CGFloat x,CGFloat y,CGFloat w,CGFloat h) {
    CGFloat factor=MAX(1,BLInterfaceScale());
    const CGFloat widths[]={167*factor,79*factor,98*factor,167*factor,108*factor};
    CGFloat edge=w-88;
    views[2].hidden=w<680*factor;
    if (!views[2].hidden) {edge-=117*factor; views[2].frame=NSMakeRect(x+edge,y,110*factor,h);}
    // Allow later fields to collapse as a group before the title gets clipped.
    NSInteger last=0;
    CGFloat available=edge-211;
    for (NSInteger tag=1;tag<(NSInteger)views.count;tag++) {
        if (tag==2) continue;
        NSInteger metric=BLMetricIndex(browser,tag);
        views[tag].hidden=YES;
        if (metric<0 || w<505 || available<widths[metric]) {available=0;continue;}
        last=tag; available-=widths[metric];
    }
    for (NSInteger tag=last;tag>0;tag--) {
        if (tag==2) continue;
        CGFloat width=widths[BLMetricIndex(browser,tag)];
        edge-=width;
        views[tag].hidden=NO;
        views[tag].frame=NSMakeRect(x+edge,y,width-8,h);
    }
    return edge;
}
@interface BLBrowserCell : NSTableCellView
@property (nonatomic, strong) NSImageView *icon;
@property (nonatomic, strong) NSTextField *name, *modified, *kind, *snippet;
@property (nonatomic,copy) NSArray<NSView *> *columns;
@property (nonatomic, strong) NSButton *favorite, *more;
@property (nonatomic, weak) BLBrowser *browser;
@property uint64_t entryID;
@end

@implementation BLBrowserCell
- (BOOL)isFlipped { return YES; }
- (void)layout {
    [super layout];
    CGFloat w = NSWidth(self.bounds);
    CGFloat center = floor(NSMidY(self.bounds));
    self.icon.frame = NSMakeRect(12,center-13,24,27);
    CGFloat edge=BLMetricFrames(self.browser,self.columns,0,center-9,w,21);
    BOOL wide=NSHeight(self.bounds)>72;
    self.name.frame = NSMakeRect(48,center-(self.snippet ? (wide ? 31 : 22) : 11),MAX(8,edge-63),23);
    self.snippet.frame = NSMakeRect(48,center+(wide ? -7 : 2),MAX(8,edge-63),wide ? 40 : 21);
    self.favorite.frame = NSMakeRect(w-80,center-16,32,32);
    self.more.frame = NSMakeRect(w-43,center-16,32,32);
}
- (void)drawRect:(NSRect)dirty {
    [super drawRect:dirty];
    [BLRGB(0xECEDEE) setFill]; NSRectFill(NSMakeRect(10,NSHeight(self.bounds)-1,NSWidth(self.bounds)-20,0.5));
}
- (void)toggle:(id)sender { (void)sender; [self.browser.target starEntry:self.entryID]; }
- (void)options:(NSButton *)sender {
    NSInteger row = [self.browser.table rowForView:self];
    if (row >= 0 && ![self.browser.table.selectedRowIndexes containsIndex:row]) [self.browser.table selectRowIndexes:[NSIndexSet indexSetWithIndex:row] byExtendingSelection:NO];
    [self.browser itemMenuAtRow:row point:NSMakePoint(0,sender.flipped ? NSHeight(sender.bounds)+4 : -4) inView:sender];
}
@end

@interface BLBrowser () <NSTableViewDelegate,NSTableViewDataSource,NSTextFieldDelegate>
@property (nonatomic, strong) NSImageView *logo, *emptyIcon;
@property (nonatomic,strong) NSButton *tools,*undoToast,*emptyAction,*folder;
@property (nonatomic,strong) BLNavButton *folderAdd;
@property (nonatomic,copy) NSArray<BLListEntry *> *tableRows;
@property (nonatomic,copy) NSArray<BLFolderButton *> *breadcrumbs;
@property (nonatomic,copy) NSString *breadcrumbPath;
@property BOOL browsingFolders;
@property (nonatomic,strong) NSScrollView *folderScroll;
@property (nonatomic,strong) NSArray<BLFolderButton *> *folderRows;
@property (nonatomic,strong) NSArray<NSButton *> *chips;
@property (nonatomic,copy) NSString *suggestion;
@property (nonatomic, strong) NSTextField *heading, *count, *emptyTitle, *hint, *types;
@property (nonatomic, strong) BLNavButton *create, *import;
@property (nonatomic, strong) NSButton *filter, *clear, *emptyTrashButton, *navigation, *sort;
@property (nonatomic, strong) NSArray<NSButton *> *headers;
@property (nonatomic, strong) NSArray<BLNavButton *> *sections;
@property (nonatomic, strong) NSScrollView *scroll;
@property (nonatomic, strong, readwrite) NSTextField *search;
@property (nonatomic,strong) BLSearchBox *searchBox;
@property (nonatomic,strong) BLMatchPanel *panel;
@property (nonatomic,strong) NSArray<BLMatchRow *> *matchRows;
@property (nonatomic,strong) NSTextField *matchHeading, *matchInfo, *matchKeys, *searchScope;
@property (nonatomic,strong) NSButton *exitResults;
@property (nonatomic,strong) NSArray<BLListEntry *> *rankedRows, *matches;
@property (nonatomic,copy) NSString *committed;
@property (nonatomic,strong) NSTimer *debounce;
@property (nonatomic,strong) id clickMonitor;
@property BOOL previewing, savedDescending, lightPreview;
@property NSInteger chosen, savedSortKey;
@property BLSection section;
@property (nonatomic, strong, readwrite) BLBrowserTable *table;
@property (nonatomic, strong) NSDateFormatter *modifiedDate;
@property CGFloat rail;
@property NSInteger sortKey;
@property BOOL descending;
@end

@implementation BLBrowser
- (BOOL)isFlipped { return YES; }
static NSArray *names(void) { return @[@"All files",@"Favorites",@"Trash",@"Documents",@"LaTeX",@"Manuscripts"]; }
static NSTextField *textLabel(NSString *value, CGFloat size, NSColor *color) {
    return caption(value,size,NSFontWeightRegular,color);
}
- (BLNavButton *)button:(NSString *)title symbol:(NSString *)symbol target:(id)target action:(SEL)action {
    Class cls=(action==@selector(changeSection:) && [title isEqual:names()[0]]) ? BLFolderButton.class : BLNavButton.class;
    BLNavButton *button = [cls buttonWithTitle:title image:icon(symbol,15) target:target action:action];
    if ([button isKindOfClass:BLFolderButton.class]) [(BLFolderButton *)button configure:self path:@""];
    button.bordered = NO;
    BLUseInterfaceType(button,14);
    [button setAccessibilityLabel:title];
    [self addSubview:button];
    return button;
}
- (NSButton *)iconButton:(NSString *)symbol title:(NSString *)title action:(SEL)action {
    NSButton *button = [[BLHoverButton alloc] initWithFrame:NSZeroRect];
    button.image = icon(symbol,17); button.imagePosition = NSImageOnly;
    button.target = self; button.action = action;
    button.bordered = NO;
    button.toolTip = title;
    [button setAccessibilityLabel:title];
    button.contentTintColor = ink();
    [self addSubview:button];
    return button;
}
- (instancetype)initWithTarget:(id<BLBrowserActions>)target {
    self = [super initWithFrame:NSMakeRect(0,0,1160,760)];
    if (!self) return nil;
    self.target = target;
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    self.sortKey = 1;
    self.descending = YES;
    self.modifiedDate = [NSDateFormatter new];
    self.modifiedDate.dateStyle = NSDateFormatterMediumStyle;
    self.modifiedDate.timeStyle = NSDateFormatterShortStyle;
    self.modifiedDate.doesRelativeDateFormatting = YES;
    NSImage *wordmark = [BLWordmark() copy];
    wordmark.template = YES;
    self.logo = [NSImageView imageViewWithImage:wordmark];
    self.logo.contentTintColor = BLPrimary();
    self.logo.imageScaling = NSImageScaleProportionallyUpOrDown;
    [self.logo setAccessibilityLabel:@"breathless"];
    self.types = textLabel(@"File types",12,muted());
    self.create = [self button:@"New" symbol:@"plus" target:target action:@selector(showNewMenu:)];
    self.create.primary = YES;
    self.import = [self button:@"Import" symbol:@"square.and.arrow.down" target:target action:@selector(importFiles:)];
    self.import.outlined = YES;
    NSMutableArray *sections = [NSMutableArray array];
    NSArray *symbols = @[@"folder",@"star",@"trash",@"doc.text",@"function",@"book.closed"];
    for (NSInteger i=0;i<(NSInteger)symbols.count;i++) {
        BLNavButton *b = [self button:names()[i] symbol:symbols[i] target:target action:@selector(changeSection:)];
        b.tag = i; [sections addObject:b];
    }
    self.sections = sections;
    self.heading = textLabel(@"All files",26,ink());
    self.count = textLabel(@"",13,muted());
    self.searchBox = [[BLSearchBox alloc] initWithFrame:NSZeroRect];
    self.search = self.searchBox.field;
    self.search.delegate = self;
    self.searchBox.clear.target = self;
    self.searchBox.clear.action = @selector(clearSearch:);
    self.exitResults = [self iconButton:@"arrow.left" title:@"Back to files" action:@selector(cancelSearch:)];
    self.exitResults.hidden = YES;
    self.searchScope = textLabel(@"",13,muted());
    self.searchScope.hidden = YES;
    self.committed = @"";
    self.chosen = -1;
    self.navigation = [self iconButton:@"line.3.horizontal" title:@"Browse files" action:@selector(showNavigation:)];
    self.filter = [self iconButton:@"line.3.horizontal.decrease" title:@"Filter by date" action:@selector(showFilters:)];
    self.filter.target = target;
    self.tools=[self iconButton:@"slider.horizontal.3" title:@"Library tools (⇧⌘L)" action:@selector(showLibraryTools:)];
    self.tools.target=target;
    self.folder=[self button:@"Folders" symbol:@"folder" target:target action:@selector(pickLibraryFolder:)];
    self.folderAdd=[self button:@"New Folder" symbol:@"folder.badge.plus" target:target action:@selector(newLibraryFolder:)];
    self.folderAdd.outlined=YES;
    self.folderAdd.toolTip=@"New Folder (⇧⌘N)";
    self.folderScroll=[NSScrollView new];self.folderScroll.drawsBackground=NO;
    self.folderScroll.hasVerticalScroller=YES;self.folderScroll.autohidesScrollers=YES;
    self.folderScroll.documentView=[BLFolderList new];
    [self addSubview:self.folderScroll];
    self.emptyAction=BLActionButton(@"New",self,@selector(emptyAction:),YES);
    self.emptyAction.hidden=YES;
    self.undoToast=BLActionButton(@"Undo",target,@selector(undoTrash:),NO);
    self.undoToast.hidden=YES;
    self.sort = [self iconButton:@"arrow.up.arrow.down" title:@"Sort files" action:@selector(showSort:)];
    self.clear = BLActionButton(@"",target,@selector(clearFilters:),NO);
    self.clear.cell.lineBreakMode = NSLineBreakByTruncatingTail;
    self.clear.toolTip = @"Clear filters";
    self.emptyTrashButton = BLActionButton(@"Empty Trash…",target,@selector(emptyTrash:),NO);
    NSMutableArray *headers = [NSMutableArray array];
    for (NSString *name in @[@"Name",@"Modified",@"Type",@"Words",@"File size",@"Last opened",@"Comments"]) {
        NSButton *header = [NSButton buttonWithTitle:name target:self action:@selector(sortBy:)];
        header.tag = headers.count;
        header.bordered = NO;
        header.alignment = NSTextAlignmentLeft;
        BLUseInterfaceType(header,13);
        header.contentTintColor = muted();
        [self addSubview:header];
        [headers addObject:header];
    }
    self.headers = headers;
    self.emptyIcon = [NSImageView imageViewWithImage:icon(@"folder",36)];
    self.emptyIcon.contentTintColor = muted();
    self.emptyTitle = textLabel(@"",20,ink());
    self.hint = [NSTextField wrappingLabelWithString:@""];
    BLUseInterfaceType(self.hint,13); self.hint.textColor=muted(); self.hint.maximumNumberOfLines=2;
    self.emptyTitle.alignment = self.hint.alignment = NSTextAlignmentCenter;
    self.scroll = [NSScrollView new];
    self.scroll.drawsBackground = NO;
    self.scroll.hasVerticalScroller = YES;
    self.scroll.autohidesScrollers = YES;
    self.table = [BLBrowserTable new];
    ((BLBrowserTable *)self.table).browser = self;
    [self.table registerForDraggedTypes:@[BLDocumentDrag,BLFolderDrag,NSPasteboardTypeFileURL]];
    self.table.headerView = nil;
    self.table.rowHeight = 51;
    self.table.allowsMultipleSelection=YES;
    [self.table setDraggingSourceOperationMask:NSDragOperationMove forLocal:YES];
    [self.table setDraggingSourceOperationMask:NSDragOperationNone forLocal:NO];
    self.table.intercellSpacing = NSZeroSize;
    self.table.style = NSTableViewStylePlain;
    self.table.backgroundColor = NSColor.clearColor;
    self.table.focusRingType = NSFocusRingTypeNone;
    self.table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    self.table.autoresizingMask = NSViewWidthSizable;
    [self.table setAccessibilityLabel:@"Files"];
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:@"file"];
    column.resizingMask = NSTableColumnAutoresizingMask;
    column.minWidth = 10;
    [self.table addTableColumn:column];
    self.table.delegate = self;
    self.table.dataSource = self;
    self.table.target = self;
    self.table.action = @selector(clicked:);
    self.table.doubleAction = @selector(openClicked:);
    self.scroll.documentView = self.table;
    for (NSView *v in @[self.logo,self.types,self.heading,self.count,self.searchBox,self.searchScope,self.clear,self.emptyTrashButton,
                        self.scroll,self.emptyIcon,self.emptyTitle,self.hint]) [self addSubview:v];
    [self addSubview:self.emptyAction];[self addSubview:self.undoToast];
    [self setupPreview];
    return self;
}
#pragma mark - Search preview and results
- (BOOL)showingResults { return self.committed.length > 0; }
- (void)setupPreview {
    self.panel = [BLMatchPanel new];
    self.panel.hidden = YES;
    self.panel.wantsLayer = YES;
    self.panel.layer.backgroundColor = NSColor.whiteColor.CGColor;
    self.panel.layer.cornerRadius = 14;
    self.panel.layer.cornerCurve = kCACornerCurveContinuous;
    self.panel.layer.borderColor = BLRGB(0xDDE2E9).CGColor;
    self.panel.layer.borderWidth = 0.8;
    self.panel.layer.shadowColor = BLRGB(0x112748).CGColor;
    self.panel.layer.shadowOffset = CGSizeMake(0,-5);
    self.panel.layer.shadowOpacity = 0.15;
    self.panel.layer.shadowRadius = 16;
    self.matchHeading = textLabel(@"Top matches",12,muted());
    self.matchInfo = textLabel(@"",13,muted());
    self.matchKeys = textLabel(@"↑↓  Select     ↩  Open",11,muted());
    self.matchKeys.alignment = NSTextAlignmentRight;
    [self.panel addSubview:self.matchKeys];
    [self.panel addSubview:self.matchHeading];
    [self.panel addSubview:self.matchInfo];
    NSMutableArray *buttons = [NSMutableArray array];
    for (NSInteger i=0; i<=5; i++) {
        BLMatchRow *row = [[BLMatchRow alloc] initWithFrame:NSZeroRect];
        row.bordered = NO;
        row.target = self;
        row.action = @selector(chooseMatch:);
        row.tag = i;
        [buttons addObject:row];
        [self.panel addSubview:row];
    }
    self.matchRows = buttons;
    [self addSubview:self.panel];
}
- (void)layoutPreview {
    if (self.panel.hidden) return;
    NSRect field = self.searchBox.frame;
    CGFloat w = NSWidth(field)-4, y = NSMaxY(field)+3;
    CGFloat available = NSHeight(self.bounds)-y-12;
    NSInteger visible = MIN((NSInteger)self.matches.count,MAX(0,(NSInteger)floor((available-81)/52)));
    CGFloat h = 81+(visible ? visible*52 : 42);
    self.panel.frame = NSMakeRect(NSMinX(field)+2,y,w,MIN(h,MAX(81,available)));
    self.matchKeys.hidden = !visible || w < 370;
    self.matchKeys.frame = NSMakeRect(w-160,11,142,17);
    self.matchHeading.frame = NSMakeRect(18,10,w-(self.matchKeys.hidden ? 36 : 188),18);
    self.matchInfo.frame = NSMakeRect(18,38,w-36,21);
    self.matchInfo.hidden = visible || available < 123;
    for (NSInteger i=0; i<5; i++) {
        BLMatchRow *row = self.matchRows[i];
        row.hidden = i>=visible;
        row.frame = NSMakeRect(7,32+i*52,w-14,51);
    }
    self.matchRows.lastObject.frame = NSMakeRect(7,NSHeight(self.panel.frame)-42,w-14,36);
    if (self.chosen>=visible) [self markMatch:-1];
}
- (void)markMatch:(NSInteger)index {
    self.chosen = index;
    for (BLMatchRow *row in self.matchRows) {
        row.chosen = (row.tag == index);
        row.needsDisplay = YES;
    }
}
- (void)dismissPreview {
    if ([self.target respondsToSelector:@selector(cancelLibraryPreview:)]) [self.target cancelLibraryPreview:YES];
    [self.debounce invalidate];
    self.debounce = nil;
    if (self.clickMonitor) { [NSEvent removeMonitor:self.clickMonitor]; self.clickMonitor=nil; }
    self.panel.hidden = YES;
    self.matches = nil;
    for (BLMatchRow *row in self.matchRows) {
        row.entry = nil;
        row.query = nil;
    }
    [self markMatch:-1];
    self.searchBox.needsDisplay = self.searchBox.needsLayout = YES;
}
- (void)dealloc {
    [self.debounce invalidate];
    if (self.clickMonitor) [NSEvent removeMonitor:self.clickMonitor];
}
- (void)setHidden:(BOOL)hidden {
    if (hidden && self.searchBox) {
        [self dismissPreview];
        self.search.stringValue = self.committed;
    }
    [super setHidden:hidden];
}
- (void)resetSearch {
    [self dismissPreview];
    if (self.showingResults) {
        self.sortKey = self.savedSortKey;
        self.descending = self.savedDescending;
    }
    self.committed = self.search.stringValue = @"";
    self.rankedRows = nil;
}
- (void)cancelSearch:(id)sender {
    (void)sender;
    BOOL results = self.showingResults;
    [self resetSearch];
    if (results) [self.target send:BLSearch entry:0 value:@""];
    [self.window makeFirstResponder:self.table];
}
- (void)clearSearch:(id)sender {
    [self cancelSearch:sender];
    [self.window makeFirstResponder:self.search];
}
- (void)commitSearch {
    NSString *query = [self.search.stringValue stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!query.length) { [self cancelSearch:nil]; return; }
    [self dismissPreview];
    if (!self.showingResults) {
        self.savedSortKey = self.sortKey;
        self.savedDescending = self.descending;
    }
    self.sortKey = -1;
    self.committed = self.search.stringValue = query;
    [self.target send:BLSearch entry:0 value:query];
    [self.window makeFirstResponder:self.table];
    [self.table scrollPoint:NSZeroPoint];
    BLReveal(self.scroll,0,6);
}
- (void)openMatch:(NSInteger)index {
    if ((NSUInteger)index>=self.matches.count) return;
    uint64_t entry = self.matches[index].entryID;
    [self commitSearch];
    NSUInteger pos = [self.rows indexOfObjectPassingTest:^BOOL(BLListEntry *row, NSUInteger i, BOOL *stop) {
        (void)i; (void)stop; return row.entryID == entry;
    }];
    if (pos == NSNotFound) return;
    [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:pos] byExtendingSelection:NO];
    [self.table scrollRowToVisible:pos];
    [self.target openEntry:entry];
}
- (void)chooseMatch:(BLMatchRow *)sender {
    if (sender == self.matchRows.lastObject) { [self commitSearch]; return; }
    if (![sender.query isEqual:self.search.stringValue]) { [self previewSearch]; return; }
    NSEvent *event = NSApp.currentEvent;
    if (event.type == NSEventTypeKeyDown || ((event.type == NSEventTypeLeftMouseUp || event.type == NSEventTypeLeftMouseDown) &&
        event.clickCount >= 2)) [self openMatch:sender.tag];
    else [self markMatch:sender.tag];
}
- (void)previewSearch {
    if ([self.target respondsToSelector:@selector(cancelLibraryPreview:)]) [self.target cancelLibraryPreview:NO];
    [self.debounce invalidate];
    self.debounce = nil;
    if (self.hiddenOrHasHiddenAncestor || !self.search.stringValue.length) return;
    self.previewing = YES;
    self.lightPreview=BLConserveEnergy();
    // The preview action's otherwise unused entry argument selects the
    // metadata-only path. Committed searches always use the full index.
    [self.target send:BLPreviewSearch entry:self.lightPreview ? 1 : 0 value:self.search.stringValue];
    self.previewing = NO;
}
- (BOOL)receivePreview:(NSArray<BLListEntry *> *)rows {
    if (!self.previewing) return NO;
    self.matches = [rows copy];
    [self markMatch:-1];
    self.matchHeading.stringValue = [NSString stringWithFormat:@"%@  ·  %@",rows.count ? @"Top matches" : @"No matches",names()[self.section]];
    self.matchInfo.stringValue = @"Try another word or phrase.";
    if (self.lightPreview) {
        self.matchHeading.stringValue=@"File titles";
        self.matchInfo.stringValue=@"Press Return to search full text.";
    }
    for (NSUInteger i=0;i<5;i++) {
        BLMatchRow *row = self.matchRows[i];
        row.entry = i < rows.count ? rows[i] : nil;
        row.query = self.search.stringValue;
        [row setAccessibilityLabel:row.entry.title ?: @""];
        row.needsDisplay = YES;
    }
    [self.matchRows.lastObject setAccessibilityLabel:@"Show all results"];
    BOOL opening = self.panel.hidden;
    self.panel.hidden = NO;
    [self layoutPreview];
    if (opening && BLMotionEnabled()) {
        CABasicAnimation *appear = [CABasicAnimation animationWithKeyPath:@"opacity"];
        appear.fromValue = @0; appear.toValue = @1; appear.duration = 0.13;
        [self.panel.layer addAnimation:appear forKey:@"reveal"];
    }
    if (!self.clickMonitor) {
        __weak BLBrowser *weak = self;
        self.clickMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown|NSEventMaskRightMouseDown
            handler:^NSEvent *(NSEvent *event) {
                BLBrowser *browser = weak;
                if (!browser) return event;
                NSPoint point = [browser convertPoint:event.locationInWindow fromView:nil];
                if (event.window!=browser.window || (!NSPointInRect(point,browser.panel.frame) &&
                    !NSPointInRect(point,browser.searchBox.frame))) {
                    [browser dismissPreview];
                    [browser.window makeFirstResponder:browser.table];
                }
                return event;
            }];
    }
    return YES;
}
- (void)controlTextDidBeginEditing:(NSNotification *)notification {
    (void)notification;
    self.searchBox.needsDisplay = YES;
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
    (void)notification;
    [self dismissPreview];
    self.search.stringValue = self.committed;
}
- (void)controlTextDidChange:(NSNotification *)note {
    (void)note;
    [self.debounce invalidate];
    if ([self.target respondsToSelector:@selector(cancelLibraryPreview:)]) [self.target cancelLibraryPreview:NO];
    self.searchBox.needsDisplay = self.searchBox.needsLayout = YES;
    [self markMatch:-1];
    if (!self.search.stringValue.length) {
        BOOL results = self.showingResults;
        [self resetSearch];
        if (results) [self.target send:BLSearch entry:0 value:@""];
        return;
    }
    __weak BLBrowser *weak = self;
    self.debounce = [NSTimer scheduledTimerWithTimeInterval:0.085 repeats:NO block:^(NSTimer *timer) {
        (void)timer;
        BLBrowser *browser=weak;NSString *value=browser.search.stringValue.copy;
        if (!BLConserveEnergy() && [browser.target respondsToSelector:@selector(queueLibraryPreview:completion:)] &&
            [browser.target queueLibraryPreview:value completion:^(NSArray *rows) {
                BLBrowser *visible=weak;
                if (!visible || visible.hiddenOrHasHiddenAncestor || ![value isEqual:visible.search.stringValue]) return;
                visible.lightPreview=NO;visible.previewing=YES;[visible receivePreview:rows];visible.previewing=NO;
            }]) { browser.debounce=nil;return; }
        [weak previewSearch];
    }];
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)command {
    (void)control;
    if (view.hasMarkedText) return NO;
    if (command == @selector(insertNewline:)) {
        if (self.chosen >= 0) [self openMatch:self.chosen];
        else [self commitSearch];
        return YES;
    }
    if (command == @selector(cancelOperation:)) {
        if (self.panel.hidden && self.showingResults) [self cancelSearch:nil];
        else { [self dismissPreview]; [self.window makeFirstResponder:self.table]; }
        return YES;
    }
    if (command == @selector(moveUp:) || command == @selector(moveDown:)) {
        if (self.debounce || self.panel.hidden) [self previewSearch];
        NSInteger count = 0;
        for (BLMatchRow *item in self.matchRows) if (!item.hidden && item.entry) count++;
        if (count>0) {
            NSInteger next = command == @selector(moveDown:) ? self.chosen+1 : (self.chosen<0 ? count-1 : self.chosen-1);
            [self markMatch:next>=count ? -1 : next];
        }
        return YES;
    }
    return NO;
}
#pragma mark - Library

- (NSURL *)droppedFile:(id<NSDraggingInfo>)drag {
    NSArray<NSURL *> *urls = [drag.draggingPasteboard readObjectsForClasses:@[NSURL.class]
        options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
    if (urls.count != 1 || !urls.firstObject.isFileURL) return nil;
    NSURL *url = urls.firstObject;
    if (url.hasDirectoryPath || [@[@"tex",@"ltx",@"zip",@"txt",@"md",@"docx",@"rtfd",@"rtf",@"scriv",@"scrivx",@"manuscript",@"breathless"]
        containsObject:url.pathExtension.lowercaseString]) return url;
    return nil;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)drag {
    return [self droppedFile:drag] ? NSDragOperationCopy : NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)drag {
    NSURL *url = [self droppedFile:drag];
    if (!url) return NO;
    [self.target importURL:url];
    return YES;
}
- (void)rightMouseDown:(NSEvent *)event {
    [self.target fileAreaMenuAt:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)showNavigation:(NSButton *)button {
    NSMenu *menu = [NSMenu new];
    for (BLNavButton *item in self.sections) {
        NSMenuItem *row = [menu addItemWithTitle:item.title action:item.action keyEquivalent:@""];
        row.target = item.target; row.tag = item.tag; row.image = item.image;
        row.state = item.active ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Folders" action:@selector(pickLibraryFolder:) keyEquivalent:@""].target=self.target;
    [menu addItemWithTitle:@"New Folder…" action:@selector(newLibraryFolder:) keyEquivalent:@""].target=self.target;
    [BLGlassMenu show:menu below:button];
}
- (void)showSort:(NSButton *)button {
    NSMenu *menu = [NSMenu new];
    if (self.showingResults) {
        NSMenuItem *rank = [menu addItemWithTitle:@"Relevance" action:@selector(sortBy:) keyEquivalent:@""];
        rank.target = self; rank.tag = -1;
        rank.state = self.sortKey == -1 ? NSControlStateValueOn : NSControlStateValueOff;
        [menu addItem:NSMenuItem.separatorItem];
    }
    for (NSButton *item in self.headers) {
        if (item.tag>2 && BLMetricIndex(self,item.tag)<0) continue;
        NSMenuItem *row = [menu addItemWithTitle:item.title action:@selector(sortBy:) keyEquivalent:@""];
        row.target = self; row.tag = item.tag;
        row.state = item.tag == self.sortKey ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [BLGlassMenu show:menu below:button];
}
- (void)setInfoMask:(NSUInteger)mask {
    NSInteger current=BLMetricIndex(self,self.sortKey);
    NSInteger previous=BLMetricIndex(self,self.savedSortKey);
    _infoMask=mask&31;
    if (current>=0) self.sortKey=1;
    if (previous>=0) self.savedSortKey=1;
    for (NSInteger tag=1;tag<(NSInteger)self.headers.count;tag++) {
        NSInteger metric=BLMetricIndex(self,tag);
        if (metric<0) continue;
        if (current==metric) self.sortKey=tag;
        if (previous==metric) self.savedSortKey=tag;
    }
}
- (void)sortBy:(NSButton *)item {
    BLListEntry *selected=[self itemAtRow:self.table.selectedRow];
    self.descending = item.tag == self.sortKey ? !self.descending : BLMetricIndex(self,item.tag)>=0;
    self.sortKey = item.tag;
    [self sortRows:selected.entryID];
    if (selected.folderRow) [self selectFolder:selected.folder];
}
- (void)sortRows:(uint64_t)selected {
    NSInteger metric=BLMetricIndex(self,self.sortKey);
    if (self.sortKey>2 && metric<0) { self.sortKey=1; metric=BLMetricIndex(self,1); }
    if (self.sortKey == -1) self.rows = self.rankedRows;
    else self.rows = [self.rows sortedArrayUsingComparator:^NSComparisonResult(BLListEntry *a, BLListEntry *b) {
        NSComparisonResult result = NSOrderedSame;
        if (!self.showingResults && self.folderRanks.count) {
            NSNumber *x=self.folderRanks[@(a.entryID)] ?: @(NSUIntegerMax), *y=self.folderRanks[@(b.entryID)] ?: @(NSUIntegerMax);
            if (![x isEqual:y]) return [x compare:y];
        }
        if (!self.showingResults && a.pin!=b.pin && self.section!=BLTrashSection)
            return a.pin && (!b.pin || a.pin<b.pin) ? NSOrderedAscending : NSOrderedDescending;
        if (metric>=0) {
            uint64_t first[]={a.modified,a.words,a.bytes,a.opened,a.comments};
            uint64_t second[]={b.modified,b.words,b.bytes,b.opened,b.comments};
            result=[@(first[metric]) compare:@(second[metric])];
        }
        else if (self.sortKey == 2) result = [kindLabel(a.kind) compare:kindLabel(b.kind)];
        if (result == NSOrderedSame) result = [a.title localizedStandardCompare:b.title];
        return self.descending ? -result : result;
    }];
    for (NSButton *b in self.headers) {
        NSInteger info=BLMetricIndex(self,b.tag);
        NSString *title = b.tag==0 ? @"Name" : b.tag==2 ? @"Type" : info<0 ? @"" : @[@"Modified",@"Words",@"File size",@"Last opened",@"Comments"][info];
        b.title = self.sortKey == b.tag ? [title stringByAppendingString:self.descending ? @"  ↓" : @"  ↑"] : title;
    }
    NSMutableArray *items=[NSMutableArray array];
    if (self.browsingFolders) {
        id<NSFastEnumeration> paths=self.sortKey==0 && self.descending ? self.folderPaths.reverseObjectEnumerator : self.folderPaths;
        for (NSString *path in paths) {
            if (![path.stringByDeletingLastPathComponent isEqual:self.folderPath ?: @""]) continue;
            BLListEntry *folder=[BLListEntry new];
            folder.folderRow=YES;
            folder.folder=path;
            folder.title=path.lastPathComponent;
            [items addObject:folder];
        }
    }
    [items addObjectsFromArray:self.rows ?: @[]];
    self.tableRows=items;
    [self.table reloadData];
    NSUInteger i = [self.tableRows indexOfObjectPassingTest:^BOOL(BLListEntry *row, NSUInteger index, BOOL *stop) {
        (void)index; (void)stop; return selected && row.entryID == selected;
    }];
    if (i == NSNotFound) [self.table deselectAll:nil];
    else [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:i] byExtendingSelection:NO];
}
- (void)setSidebarCollapsed:(BOOL)collapsed {
    if (_sidebarCollapsed==collapsed) return;
    _sidebarCollapsed=collapsed;
    self.needsLayout=YES;
    [self layoutSubtreeIfNeeded];
    BLReveal(self.scroll,collapsed ? 6 : -6,0);
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds);
    self.rail = !self.sidebarCollapsed && w>=770 && h>=480 ? 208 : 0;
    CGFloat pad = w<615 ? 15 : MIN(60,round(w*0.033));
    CGFloat x=self.rail+pad, width=w-self.rail-2*pad;
    self.logo.hidden = self.types.hidden = !self.rail;
    self.navigation.hidden = self.rail != 0;
    self.folder.hidden=!self.rail;
    self.folder.frame=NSMakeRect(12,394,184,38);
    self.folderScroll.hidden=self.folder.hidden || !self.folderRows.count;
    self.folderScroll.frame=NSMakeRect(12,434,184,MAX(0,h-442));
    [self layoutFolderRows];
    self.logo.frame = NSMakeRect(25,26,113,22);
    self.types.frame = NSMakeRect(24,186,155,18);
    for (BLNavButton *b in self.sections) {
        b.hidden = !self.rail;
        b.frame = NSMakeRect(12,((CGFloat[]){84,126,350,211,253,295})[b.tag],184,38);
    }
    self.navigation.frame = NSMakeRect(x-5,19,34,35);
    CGFloat left = self.rail ? x : x+37;
    BOOL tiny = width < 498;
    self.searchBox.frame = NSMakeRect(left-2,15,MIN(720,x+width-left-(tiny ? 0 : 221))+4,43);
    [self layoutPreview];
    CGFloat y = tiny ? 120 : 85;
    [self layoutBreadcrumbsAt:NSMakePoint(x,y) width:width];
    if (self.breadcrumbs.count) y+=30;
    self.create.frame = NSMakeRect(w-pad-91,tiny?66:18,91,37);
    self.import.frame = NSMakeRect(w-pad-201,tiny?66:18,100,37);
    CGFloat headX = self.showingResults ? x+36 : x;
    self.exitResults.frame = NSMakeRect(x-5,y+2,32,34);
    CGFloat fontSize = (width < 390 ? 21 : 26)*BLInterfaceScale();
    if (self.heading.font.pointSize != fontSize) self.heading.font = [NSFont systemFontOfSize:fontSize];
    self.folderAdd.hidden=!self.browsingFolders;
    CGFloat folderW=width>=540 ? ceil(115*BLInterfaceScale()) : 37;
    NSString *folderTitle=folderW>37 ? @"New Folder" : @"";
    if (![self.folderAdd.title isEqual:folderTitle]) self.folderAdd.title=folderTitle;
    self.folderAdd.frame=NSMakeRect(x+width-127-folderW,y,folderW,36);
    CGFloat titleW = MIN(ceil(self.heading.intrinsicContentSize.width)+8,MAX(65,x+width-headX-174-(self.folderAdd.hidden ? 0 : folderW+10)));
    self.heading.frame = NSMakeRect(headX,y,titleW,40);
    self.count.frame = NSMakeRect(headX+titleW+10,y+11,42,20);
    self.searchScope.frame = NSMakeRect(headX,y+40,width-(headX-x),20);
    self.sort.frame = NSMakeRect(x+width-35,y,35,38);
    self.filter.frame = NSMakeRect(x+width-76,y,35,38);
    self.tools.frame=NSMakeRect(x+width-117,y,35,38);
    CGFloat top=y+(self.searchScope.hidden ? 53 : 78);
    if (self.chips.count) {
        CGFloat available=width-(self.emptyTrashButton.hidden ? 0 : 124),cx=x;
        CGFloat slot=(available-5*(self.chips.count-1))/self.chips.count;
        for (NSButton *chip in self.chips) {
            CGFloat size=MIN(slot,MAX(50,chip.intrinsicContentSize.width+16));
            chip.frame=NSMakeRect(cx,top-8,size,25); cx+=size+5;
        }
        self.emptyTrashButton.frame=NSMakeRect(x+width-115,top-8,115,26);
        top+=28;
    } else if (!self.clear.hidden || !self.emptyTrashButton.hidden) {
        self.clear.frame = NSMakeRect(x,top-8,MIN(width-124,self.clear.intrinsicContentSize.width+12),25);
        self.emptyTrashButton.frame = NSMakeRect(x+width-115,top-8,115,26);
        top+=28;
    }
    self.scroll.frame = NSMakeRect(x,top+33,width,MAX(1,h-top-45));
    CGFloat column = self.scroll.contentSize.width;
    self.table.tableColumns.firstObject.width = column;
    self.headers[0].frame = NSMakeRect(x+11,top,130,28);
    BLMetricFrames(self,self.headers,x,top,column,28);
    CGFloat mid = NSMidY(self.scroll.frame);
    self.emptyIcon.frame = NSMakeRect(x+width/2-20,mid-50,40,40);
    self.emptyTitle.frame = NSMakeRect(x,mid-4,width,32);
    self.hint.frame = NSMakeRect(x,mid+29,width,40);
    self.emptyAction.frame=NSMakeRect(x+width/2-90,mid+70,180,32);
    self.emptyAction.hidden=self.emptyIcon.hidden || NSMaxY(self.emptyAction.frame)>h-5;
    self.undoToast.frame=NSMakeRect(x+width-224,h-54,216,36);
    if (!self.undoToast.hidden && NSIntersectsRect(self.emptyAction.frame,self.undoToast.frame)) self.emptyAction.hidden=YES;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    [pageColor() setFill]; NSRectFill(NSIntersectionRect(dirty,self.bounds));
    if (self.rail) {
        [sidebarColor() setFill]; NSRectFill(NSMakeRect(0,0,self.rail,NSHeight(self.bounds)));
        [lineColor() setFill]; NSRectFill(NSMakeRect(self.rail-1,0,1,NSHeight(self.bounds)));
    }
    [lineColor() setFill]; NSRectFill(NSMakeRect(NSMinX(self.scroll.frame), NSMinY(self.scroll.frame)-1, NSWidth(self.scroll.frame),1));
}
- (void)reloadSection:(BLSection)section filter:(NSString *)filter selected:(uint64_t)selected hasEntries:(BOOL)hasEntries {
    NSString *selectedFolder=self.selectedFolderPath;
    if (section!=self.section) BLReveal(self.scroll,0,6);
    self.section = section;
    self.browsingFolders=section==BLJournalSection && !filter.length && !self.showingResults && !self.special.length;
    self.exitResults.hidden = !self.showingResults;
    self.searchScope.hidden = !self.showingResults && !self.folderNote.length;
    self.heading.stringValue = self.showingResults ? @"Search results" : names()[section];
    NSArray *excluded=BLQueryWords(self.committed,YES);
    if (!self.showingResults && self.special.length) self.heading.stringValue=self.special;
    self.searchScope.stringValue = !self.showingResults ? self.folderNote ?: @"" : excluded.count ?
        [NSString stringWithFormat:@"%@  ·  Excluding %@",names()[section],[excluded componentsJoinedByString:@", "]] :
        [NSString stringWithFormat:@"%@  ·  “%@”",names()[section],self.committed];
    self.searchScope.toolTip=self.searchScope.stringValue;
    self.table.rowHeight = self.showingResults ? 64 : self.density==1 ? 36 : self.density==2 ? 81 : 51;
    if (self.folderPath.length && !self.showingResults) {
        self.heading.stringValue=self.folderPath.lastPathComponent;
        self.heading.toolTip=self.folderPath;
    } else self.heading.toolTip=nil;
    [self updateBreadcrumbs];
    self.suggestion=nil; self.removeFilters=0; self.hint.toolTip=nil;
    self.emptyAction.title=self.showingResults || filter.length || self.special.length ? @"Clear search and filters" :
        @[@"Create document",@"Browse all files",@"Browse all files",@"Create document",@"Create LaTeX project",@"Create manuscript"][section];
    [self.emptyAction setAccessibilityLabel:self.emptyAction.title];
    self.rankedRows = self.showingResults ? self.rows : nil;
    for (BLNavButton *button in self.sections) {
        button.active = button.tag == section && !self.folderPath.length && !self.special.length;
        button.needsDisplay = YES;
    }
    self.clear.title = [filter stringByAppendingString:@"  ×"];
    [self.clear setAccessibilityLabel:[@"Clear filters " stringByAppendingString:filter]];
    self.clear.hidden = !filter.length;
    self.emptyTrashButton.hidden = section!=BLTrashSection || !hasEntries;
    self.filter.image = icon(filter.length ? @"line.3.horizontal.decrease.circle.fill" : @"line.3.horizontal.decrease",17);
    [self sortRows:selected];
    if (self.browsingFolders && selectedFolder) [self selectFolder:selectedFolder];
    self.count.stringValue = @(self.tableRows.count).stringValue;
    self.emptyTitle.hidden = self.hint.hidden = self.emptyIcon.hidden = self.tableRows.count != 0;
    self.emptyTitle.stringValue = hasEntries || self.showingResults ? @"No matches" :
        @[@"No files yet",@"No favorites yet",@"Trash is empty",@"No documents yet",@"No LaTeX projects yet",@"No manuscripts yet"][section];
    self.hint.stringValue = hasEntries || self.showingResults ? @"Try a different search or filter." :
        @[@"Create a document or import a file.",@"Star a file to keep it here.",@"Deleted files appear here.",
          @"Choose New to start writing.",@"Create a project or import TeX files.",@"Organize your writing in scenes."][section];
    if (self.folderPath.length && !self.showingResults && !filter.length) {
        self.emptyTitle.stringValue=@"This folder is empty";
        self.hint.stringValue=@"Create a file here, or drag files into this folder.";
    }
    self.needsLayout=YES;
}
#import "browsertools.inc"
- (void)clicked:(NSTableView *)table {
    uint64_t entry=[self itemAtRow:table.selectedRow].entryID;
    if (entry) [self.target selectForActions:entry];
}
- (void)openClicked:(NSTableView *)table {
    [self openItemAtRow:table.clickedRow];
}
- (void)openSelection {
    [self openItemAtRow:MAX(0,self.table.selectedRow)];
}
- (void)openItemAtRow:(NSInteger)row {
    BLListEntry *entry=[self itemAtRow:row];
    if (entry.folderRow) [self.target openLibraryFolder:entry.folder];
    else if (entry) [self.target openEntry:entry.entryID];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.tableRows.count; }
- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {
    (void)table; (void)row; return [BLBrowserRow new];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table; (void)column;
    BLListEntry *entry = self.tableRows[row];
    BLBrowserCell *cell = [BLBrowserCell new];
    cell.browser = self;
    cell.entryID = entry.entryID;
    cell.icon = [NSImageView imageViewWithImage:icon(entry.folderRow ? @"folder.fill" : kindSymbol(entry.kind),23)];
    cell.icon.contentTintColor = entry.folderRow ? BLRGB(0x5D7F9F) : kindColor(entry.kind);
    cell.name = textLabel(entry.pin && self.section!=BLTrashSection ? [@"◆  " stringByAppendingString:entry.title] : entry.title,14,ink());
    if (!entry.folderRow && self.folderPath.length && ![entry.folder isEqual:self.folderPath] && ![entry.folder hasPrefix:[self.folderPath stringByAppendingString:@"/"]])
        cell.name.stringValue=[@"↗  " stringByAppendingString:cell.name.stringValue];
    if ([entry.organization[@"archived"] boolValue]) cell.name.stringValue=[cell.name.stringValue stringByAppendingString:@"   ·   Archived"];
    NSString *location=[entry.folder stringByReplacingOccurrencesOfString:@"/" withString:@"  ›  "];
    cell.name.toolTip = location.length ? [NSString stringWithFormat:@"%@\n%@",location,entry.preview ?: @""] : entry.preview;
    if (!entry.folderRow && !self.showingResults && self.density==0 && location.length && ![entry.folder isEqual:self.folderPath]) {
        cell.snippet=textLabel(location,12,muted());
        [cell addSubview:cell.snippet];
    } else if (!entry.folderRow && (self.showingResults || self.density==2)) {
        if (self.showingResults) cell.name.attributedStringValue = highlightMatches(entry.title,self.committed,14,ink());
        cell.snippet = textLabel(@"",12,muted());
        NSString *preview = entry.preview.length ? entry.preview : (kindLabel(entry.kind));
        if (self.showingResults) cell.snippet.attributedStringValue = highlightMatches(preview,self.committed,12,muted());
        else {
            cell.snippet.stringValue=entry.folder.length ? [NSString stringWithFormat:@"%@   ·   %@",entry.folder,preview] : preview;
            cell.snippet.maximumNumberOfLines=2; cell.snippet.lineBreakMode=NSLineBreakByWordWrapping;
        }
        [cell addSubview:cell.snippet];
    }
    cell.kind = textLabel(entry.folderRow ? @"Folder" : kindLabel(entry.kind),13,muted());
    cell.favorite = [[BLHoverButton alloc] initWithFrame:NSZeroRect];
    cell.favorite.imagePosition = NSImageOnly;
    cell.favorite.image = icon(entry.favorite ? @"star.fill" : @"star",15);
    cell.favorite.target = cell; cell.favorite.action = @selector(toggle:);
    cell.favorite.enabled = !self.sections[2].active;
    cell.favorite.hidden = entry.folderRow;
    cell.favorite.toolTip = entry.favorite ? @"Remove from Favorites" : @"Add to Favorites";
    cell.favorite.contentTintColor = entry.favorite ? BLRGB(0xB77E16) : muted();
    cell.more = [[BLHoverButton alloc] initWithFrame:NSZeroRect];
    cell.more.imagePosition = NSImageOnly;
    cell.more.image = icon(@"ellipsis",17);
    cell.more.target = cell; cell.more.action = @selector(options:);
    cell.more.contentTintColor = muted();
    cell.more.toolTip = entry.folderRow ? @"Folder actions" : @"File actions";
    [cell.more setAccessibilityLabel:cell.more.toolTip];
    cell.more.bordered = cell.favorite.bordered = NO;
    NSMutableArray *columns=[NSMutableArray arrayWithObject:cell.name];
    for (NSInteger tag=1;tag<(NSInteger)self.headers.count;tag++) {
        if (tag==2) { [columns addObject:cell.kind]; continue; }
        NSInteger field=BLMetricIndex(self,tag);
        if (field<0) break;
        NSString *value;
        switch (field) {
            case 1:value=@(entry.words).stringValue;break;
            case 2:value=[NSByteCountFormatter stringFromByteCount:entry.bytes countStyle:NSByteCountFormatterCountStyleFile];break;
            case 3:value=entry.opened ? [self.modifiedDate stringFromDate:[NSDate dateWithTimeIntervalSince1970:entry.opened]] : @"—";break;
            case 4:value=@(entry.comments).stringValue;break;
            default:value=[self.modifiedDate stringFromDate:[NSDate dateWithTimeIntervalSince1970:entry.modified]];
        }
        if (entry.folderRow) value=@"";
        NSTextField *fieldView=textLabel(value,13,muted());
        NSString *label=@[@"Modified",@"Words",@"File size",@"Last opened",@"Open comments"][field];
        fieldView.toolTip=[label stringByAppendingFormat:@"  %@",value]; [fieldView setAccessibilityLabel:label];
        [columns addObject:fieldView]; if (tag==1) cell.modified=fieldView;
    }
    cell.columns=columns;
    for (NSView *view in columns) [cell addSubview:view];
    for (NSView *view in @[cell.icon,cell.favorite,cell.more]) [cell addSubview:view];
    [cell setAccessibilityLabel:[NSString stringWithFormat:@"%@, %@",entry.title,cell.kind.stringValue]];
    return cell;
}
@end
