#import "appearance.h"
#import <PDFKit/PDFKit.h>
#import <CoreSpotlight/CoreSpotlight.h>

@interface BLLayoutProof : PDFView
@end
@implementation BLLayoutProof
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
@end
#import <AVFoundation/AVFoundation.h>
#import <mach/mach.h>
#import <CommonCrypto/CommonDigest.h>
#import "markdown.inc"
#import <LocalAuthentication/LocalAuthentication.h>
#import "importprogress.h"
#import <QuartzCore/QuartzCore.h>
#import "bridge.h"
#import "dialogs.h"
#import "fontimport.inc"
#import "editor.h"
#import "glass.h"
#import "browser.h"
#import "history.h"
#import "latex.h"
#import "manuscript.h"
#import "publish.h"
#import "scrivener.h"
#import "backups.h"
#import "counts.h"
#import "discussion.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSString *BLString(BLText text) {
    if (text.len == 0) return @"";
    return [[NSString alloc] initWithBytes:text.data length:text.len encoding:NSUTF8StringEncoding];
}

static NSTextField *label(NSString *title, NSFont *font, NSColor *color) {
    NSTextField *field = [NSTextField labelWithString:title];
    field.font = font;
    field.textColor = color;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    return field;
}

static void add(NSView *parent, NSView *child) {
    child.translatesAutoresizingMaskIntoConstraints = NO;
    [parent addSubview:child];
}

static void pin(NSView *view, NSView *parent, CGFloat inset) {
    [NSLayoutConstraint activateConstraints:@[
        [view.leadingAnchor constraintEqualToAnchor:parent.leadingAnchor constant:inset],
        [view.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor constant:-inset],
        [view.topAnchor constraintEqualToAnchor:parent.topAnchor constant:inset],
        [view.bottomAnchor constraintEqualToAnchor:parent.bottomAnchor constant:-inset],
    ]];
}

@interface BLFillView : NSView
@property (nonatomic, strong) NSColor *fill;
@end

@implementation BLFillView
- (void)drawRect:(NSRect)rect {
    [self.fill setFill];
    NSRectFill(NSIntersectionRect(self.bounds, rect));
}
@end

static BLFillView *fillView(NSColor *fill) {
    BLFillView *view = [[BLFillView alloc] init];
    view.fill = fill;
    return view;
}

@interface BLWorkspaceView : NSView
@property (nonatomic, copy) void (^arrange)(void);
@end
@implementation BLWorkspaceView
- (BOOL)isFlipped { return YES; }
- (void)layout { [super layout]; if (self.arrange) self.arrange(); }
@end

// Empty parts of the title strip behave like a normal Mac title bar.
// Leave the traffic lights, window gestures and zoom behavior to AppKit.
@interface BLWindowStrip : BLWorkspaceView
@end
@implementation BLWindowStrip
- (BOOL)mouseDownCanMoveWindow { return YES; }
- (void)drawRect:(NSRect)dirty {
    [sidebarColor() setFill];
    NSRectFill(NSIntersectionRect(dirty,self.bounds));
    [lineColor() setFill];
    NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-1,NSWidth(self.bounds),1));
}
@end

@interface BLWindowTitleCell : BLInputCell
@end
@implementation BLWindowTitleCell
- (NSRect)drawingRectForBounds:(NSRect)bounds {
    NSRect text=[super drawingRectForBounds:bounds];
    if (!self.editable) { text.origin.x=NSMinX(bounds)+2; text.size.width=MAX(1,NSWidth(bounds)-4); }
    return text;
}
@end

@interface BLDocumentTitle : NSTextField
@property BOOL canRename;
@property (nonatomic, copy) NSString *beforeRename;
@property (nonatomic, strong) NSTrackingArea *hoverArea;
@property BOOL hover;
- (void)rename;
@end
@implementation BLDocumentTitle
+ (Class)cellClass { return BLWindowTitleCell.class; }
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (self.hoverArea) [self removeTrackingArea:self.hoverArea];
    self.hoverArea = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingActiveInKeyWindow |
        NSTrackingInVisibleRect | NSTrackingMouseEnteredAndExited owner:self userInfo:nil];
    [self addTrackingArea:self.hoverArea];
}
- (void)refreshAppearance {
    BOOL editing = self.editable;
    NSColor *fill = editing ? NSColor.whiteColor : self.hover && self.canRename ? BLRGB(0xEDF1F6) : NSColor.clearColor;
    if (BLMotionEnabled() && self.window && self.layer.backgroundColor) {
        CABasicAnimation *animation = [CABasicAnimation animationWithKeyPath:@"backgroundColor"];
        animation.fromValue = (__bridge id)(self.layer.presentationLayer ?: self.layer).backgroundColor;
        animation.toValue = (__bridge id)fill.CGColor;
        animation.duration = 0.14;
        [self.layer addAnimation:animation forKey:@"rename"];
    }
    self.layer.backgroundColor = fill.CGColor;
    self.layer.borderWidth = editing ? 1.3 : 0;
    self.layer.borderColor = BLAccent().CGColor;
}
- (void)mouseEntered:(NSEvent *)event { (void)event; self.hover = YES; [self refreshAppearance]; }
- (void)mouseExited:(NSEvent *)event { (void)event; self.hover = NO; [self refreshAppearance]; }
- (void)viewDidHide { [super viewDidHide]; self.hover = NO; [self refreshAppearance]; }
- (void)resetCursorRects {
    [super resetCursorRects];
    if (self.canRename) [self addCursorRect:self.bounds cursor:NSCursor.IBeamCursor];
}
- (void)rename {
    if (!self.canRename || self.currentEditor) return;
    self.beforeRename = self.stringValue;
    self.editable = self.selectable = YES;
    [self refreshAppearance];
    self.superview.needsLayout = YES;
    [self.superview layoutSubtreeIfNeeded];
    [self selectText:nil];
}
- (NSView *)hitTest:(NSPoint)point {
    if (self.editable) return [super hitTest:point];
    return !self.hidden && NSPointInRect(point,self.frame) ? self : nil;
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:event]; return; }
    if (self.editable) [super mouseDown:event];
    else [self rename];
}
- (void)rightMouseDown:(NSEvent *)event {
    if (self.editable) return;
    NSMenu *commands = [NSMenu new];
    if (self.canRename) [commands addItemWithTitle:@"Rename…" action:@selector(beginRename:) keyEquivalent:@""].target = self;
    [commands addItemWithTitle:@"Copy name" action:@selector(copyName:) keyEquivalent:@""].target = self;
    [BLGlassMenu show:commands at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
- (void)copyName:(id)sender {
    (void)sender;
    [NSPasteboard.generalPasteboard clearContents];
    [NSPasteboard.generalPasteboard setString:self.stringValue.length ? self.stringValue : self.placeholderString
                                      forType:NSPasteboardTypeString];
}
- (void)beginRename:(id)sender { (void)sender; [self rename]; }
- (void)textDidEndEditing:(NSNotification *)note {
    [super textDidEndEditing:note];
    self.editable = self.selectable = NO;
    [self refreshAppearance];
    self.superview.needsLayout = YES;
}
@end

// AppKit points at 100% zoom. Document text and paper keep their real
// dimensions in the archive and when printed.
static const CGFloat screenScale = 1.5;

@interface BLDocumentScrollView : NSScrollView
@property BOOL fitting;
@property CGFloat zoomDelta;
@property (nonatomic, copy) void (^pointerZoom)(NSPoint location, CGFloat factor);
- (void)fitDocument;
@end

@implementation BLDocumentScrollView
- (void)magnifyWithEvent:(NSEvent *)event {
    if (!self.pointerZoom) { [super magnifyWithEvent:event]; return; }
    if (event.magnification && isfinite(event.magnification))
        self.pointerZoom(event.locationInWindow,self.magnification*(1+event.magnification));
}
- (void)scrollWheel:(NSEvent *)event {
    if (!(event.modifierFlags & NSEventModifierFlagCommand) || !self.pointerZoom) {
        self.zoomDelta = 0;
        [super scrollWheel:event];
        return;
    }
    if (event.momentumPhase != NSEventPhaseNone) return;
    if (event.phase == NSEventPhaseBegan) self.zoomDelta = 0;
    self.zoomDelta += event.scrollingDeltaY;
    if (fabs(self.zoomDelta) >= (event.hasPreciseScrollingDeltas ? 50 : 1)) {
        self.pointerZoom(event.locationInWindow,self.magnification+(self.zoomDelta>0 ? .25 : -.25)*screenScale);
        self.zoomDelta = 0;
    }
}
- (void)setFindBarView:(NSView *)view {
    [super setFindBarView:view];
    view.wantsLayer = YES;
    view.layer.backgroundColor = pageColor().CGColor;
}

- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    self.findBarView.layer.backgroundColor = pageColor().CGColor;
}

- (void)fitDocument {
    BLWritingView *document = self.documentView;
    if (self.fitting || !document) return;
    self.fitting = YES;
    [document fitDocumentToSize:self.contentView.bounds.size];
    self.fitting = NO;
}

- (void)tile {
    [super tile];
    [self fitDocument];
}

- (void)setFrameSize:(NSSize)size {
    BOOL atTop = NSMinY(self.contentView.bounds) <= -self.contentView.contentInsets.top + 1;
    [super setFrameSize:size];
    [self fitDocument];
    if (atTop && self.documentView) {
        [self.documentView scrollPoint:NSMakePoint(0, -self.contentView.contentInsets.top)];
    }
}
@end

#import "outline.inc"
#import "librarypanels.inc"
#import "libraryprint.inc"

@class BLDiscussionPanel;
@interface BLController : NSObject <NSApplicationDelegate, NSDraggingSource, NSFilePromiseProviderDelegate, AVSpeechSynthesizerDelegate, NSWindowDelegate, NSMenuDelegate, BLBrowserActions, NSTextFieldDelegate, NSTextViewDelegate>
@property void *context;
@property (nonatomic, strong) BLCommandWindow *window;
@property (nonatomic, strong) NSView *workspace;
@property (nonatomic, strong) BLBrowser *browser;
@property (nonatomic, strong) BLHistory *history;
@property (nonatomic, strong) BLFormatBar *formatBar;
@property (nonatomic, strong) NSButton *historyButton, *backButton, *extraMenus;
@property (nonatomic, strong) NSButton *showToolbar;
@property (nonatomic, strong) NSView *headerDivider;
@property (nonatomic, strong) BLWindowStrip *windowBar;
@property (nonatomic, strong) BLDocumentOutline *outline;
@property BOOL outlineVisible;
@property (nonatomic, strong) NSLayoutConstraint *barHeight, *stripTop, *stripSafeTop;
@property (nonatomic, strong) NSButton *forwardButton, *sidebarButton, *titleFolder, *titleDisclosure, *libraryTitle;
@property (nonatomic, strong) NSButton *exportButton, *viewButton, *librarySearchButton;
@property (nonatomic, strong) BLHoverButton *discussionButton;
@property (nonatomic, strong) NSMutableArray<NSArray *> *priorLocations, *nextLocations;
@property (nonatomic, copy) NSArray *currentLocation;
@property BOOL navigating;
@property BOOL explicitZoom, updatingZoom;
@property (nonatomic, copy) NSString *mainMenuMode;
@property (nonatomic, strong) NSArray<NSButton *> *menuButtons;
@property (nonatomic, strong) BLTeXEditor *tex;
@property (nonatomic, strong) BLWorkspaceView *findView;
@property (nonatomic, strong) NSTextField *findField, *replaceField, *findStatus;
@property (nonatomic, strong) NSButton *replaceOne, *replaceAll;
@property BLFileKind kind;
@property (nonatomic, readonly) BOOL isTeX, isBook;
@property (nonatomic, strong) BLManuscriptEditor *book;
@property BOOL inEntry, composing;
@property BOOL restoring;
@property BOOL pendingRichText;
@property BOOL archiveReadable;
@property (nonatomic, strong) BLWorkspaceView *editor;
@property (nonatomic, strong) BLDocumentTitle *titleField;
@property (nonatomic, strong) BLWritingView *writing;
@property (nonatomic, strong) BLDocumentScrollView *writingScroll;
@property (nonatomic, strong) NSTextField *saveLabel;
@property (nonatomic, strong) BLDocumentCounter *counter;
@property (nonatomic, strong) NSImageView *saveIcon;
@property (nonatomic, strong) NSButton *favoriteButton;
@property (nonatomic, strong) NSButton *restoreButton;
@property (nonatomic, strong) NSMutableArray<BLListEntry *> *rows;
@property (nonatomic, strong) NSDateFormatter *fullDate;
@property (nonatomic, strong) NSDateFormatter *shortDate;
@property (nonatomic, strong) NSDateFormatter *dateKey;
@property (nonatomic, strong) NSTimer *saveTimer;
@property (nonatomic) uint64_t presentedEntry;
@property (nonatomic, strong) NSTimer *positionTimer;
@property uint64_t editingID;
@property BLSection section;
@property BOOL hasEntries;
@property BOOL favorite;
@property BOOL trashed;
@property BOOL rendering;
@property (nonatomic, copy) NSString *entryDate;
@property (nonatomic, copy) NSString *dateFilter;
#import "docfindprops.inc"
#import "workspaceprops.inc"
@property (nonatomic, strong) BLHoverButton *saveProjectButton;
@property (nonatomic, strong) NSURL *exportDestination;
@property (nonatomic, strong) NSDictionary *scrivLink;
@property (nonatomic, strong) NSMutableArray<NSURL *> *pendingURLs;
- (void)exportScrivener:(id)sender;
- (void)saveScrivener:(id)sender;
- (void)addScrivenerCommands:(NSMenu *)menu;
- (void)showEditor:(uint64_t)entryID date:(NSString *)date title:(NSString *)title body:(NSString *)body
           archive:(NSString *)archive tags:(NSString *)tags favorite:(BOOL)favorite trashed:(BOOL)trashed kind:(BLFileKind)kind;
- (void)updateFilters:(BLSection)section date:(NSString *)date tag:(NSString *)tag tags:(NSString *)tags;
- (void)finishList:(uint64_t)selected hasEntries:(BOOL)hasEntries;
- (void)updateStatus:(BLStatus)status words:(size_t)words detail:(NSString *)detail;
- (void)showError:(NSString *)detail;
@property (nonatomic,strong) BLDiscussionPanel *discussionPanel;
- (void)toggleDiscussion:(id)sender;
- (void)setDiscussionVisible:(BOOL)visible;
- (void)updateDiscussionIcon;
- (NSTextView *)discussionSource;
- (void)newDiscussion:(id)sender;
- (CGFloat)layoutDiscussionWithWidth:(CGFloat)width;
#import "libraryprops.inc"
@property (nonatomic,strong) NSPanel *settingsPanel;
@property (nonatomic,weak) NSButton *settingsInterfaceSize;
- (void)showSettings:(id)sender;
- (BOOL)writeExport:(NSString *)markdown;
@end

@implementation BLController
- (BOOL)isTeX { return self.kind == BLLatex; }
- (BOOL)isBook { return self.kind == BLManuscript; }

- (BOOL)send:(BLAction)action entry:(uint64_t)entry value:(NSString *)value {
    if (self.libraryPlanner && (action==BLCreate || action==BLImportDocument || action==BLMoveToTrash ||
        (action==BLSelect && entry!=self.editingID)) && ![self closeLibraryPlanning]) return NO;
    if (action==BLMoveToTrash) return [self trashSelection:entry];
    // Only serialize the document on save or before a change of entry. The
    // searchable text and word count still update as each character is typed.
    if (self.pendingRichText && action != BLWriteTitle && action != BLWriteBody &&
        action != BLWriteRichText && action != BLLibraryQuery && action != BLSearch && action != BLPreviewSearch) {
        NSError *error = nil;
        NSString *archive = self.isBook ? self.book.serializedProject : self.isTeX ? self.tex.serializedProject : [self.writing encodedDocument:&error];
        if (!archive || ![self send:BLWriteRichText entry:self.editingID value:archive]) {
            NSString *detail = error.localizedDescription ?: @"Couldn’t preserve this document’s formatting.";
            [self updateStatus:BLSaveFailed words:0 detail:detail];
            if (action != BLFlush) [self showError:detail];
            return NO;
        }
        self.pendingRichText = NO;
    }
    if (!self.inEntry && (action==BLRename || action==BLToggleFavorite || action==BLSetDate || action==BLRestore))
        return [self editLibraryEntry:entry action:action value:value];
    NSData *bytes = [value dataUsingEncoding:NSUTF8StringEncoding];
    uint64_t previous = self.editingID;
    NSString *previousDate=self.entryDate;
    BOOL editingMetadata=self.inEntry && entry==previous && (action==BLToggleFavorite ||
        (action==BLSetDate && previousDate.length && ![previousDate isEqual:value]));
    NSMutableArray *savedRows = self.rows;
    if (action == BLPreviewSearch) self.rows = [NSMutableArray array];
    NSTimeInterval began=NSProcessInfo.processInfo.systemUptime;
    BOOL success = breathless_action(self.context, action, entry, (BLText){bytes.bytes, bytes.length});
    [self timeOperation:action==BLSave ? @"Save" : action==BLSelect ? @"Open file" : action==BLSearch ? @"Search" : @"Library operation" start:began];
    if (success && (action==BLPreviewSearch || action==BLSearch) && self.rows.count) [self feedback:@"matchChime"];
    if (action == BLPreviewSearch) self.rows = savedRows;
    if (success && (action==BLRestore || action==BLPurge || action==BLEmptyTrash)) {
        self.trashedSelection=nil;[self.browser clearUndo];
        if (action!=BLRestore) [self.libraryUndo removeAllActions];
    }
    if (success && (action==BLSearch || action==BLFilterDate || action==BLClearFilters || action==BLLibraryEdit))
        [self selectFirstFolderResultIfNeeded];
    if (success && action==BLSearch && value.length) [self librarySuggestions:value];
    if (success && self.previewSession && action!=BLPreviewSearch && action!=BLLibraryQuery && action!=BLSelect)
        [self cancelLibraryPreview:YES];
    if (success && action==BLWriteBody) [self stageLibraryDraft:value];
    if (success && action==BLWriteRichText) [self libraryDidSave];
    if (success && (action==BLWriteTitle || action==BLWriteBody || action==BLRestoreVersion || action==BLRename)) self.exportRevision++;
    if (success && (action==BLCreate || action==BLImportDocument) && self.editingID) [self initializeLibraryRecord];
    if (success && self.editingID && (action==BLCreate || action==BLDuplicate || action==BLImportDocument))
        [self registerCreatedLibraryEntry:self.editingID action:action];
    if (success && action==BLRestore) [self logLibraryEvent:@"Restore" files:@[@(entry)]];
    if (success && self.inEntry && (action == BLMoveToTrash || action == BLPurge || action == BLRestore ||
        (action == BLToggleFavorite && previous != self.editingID))) [self setWritingScreen:NO];
    if (success && editingMetadata) {
        NSString *name=action==BLToggleFavorite ? @"Change Favorite" : @"Change Date";
        if (self.inEntry && self.editingID==previous) {
            NSUndoManager *manager=self.discussionSource.undoManager;
            [self.discussionSource breakUndoCoalescing];
            [manager registerUndoWithTarget:self handler:^(BLController *owner) {
                if (owner.editingID==entry) [owner send:action entry:entry value:action==BLSetDate ? previousDate : nil];
            }];
            [manager setActionName:name];
        } else {
            // Removing a favorite in Favorites can return directly to the library.
            [self registerLibraryUndo:name run:^(BLController *owner) {
                [owner editLibraryEntry:entry action:action value:action==BLSetDate ? previousDate : nil];
            }];
        }
    }
    if (success && action==BLSetSection) [self recordLocation];
    return success;
}

- (void)createEntry:(id)sender {
    (void)sender;
    if ([self send:BLCreate entry:0 value:nil] && self.kind==BLDocument && self.editingID) {
        [self.writing applyNewDocumentDefaults];
        self.pendingRichText=YES;
        [self scheduleSave];
    }
}

- (NSString *)displayName {
    return self.titleField.stringValue.length ? self.titleField.stringValue : self.titleField.placeholderString;
}

- (void)setWritingScreen:(BOOL)writing {
    [BLGlassMenu close];
    BOOL changing = self.inEntry != (writing && self.editingID != 0);
    BOOL entering = writing && self.editingID && (changing || self.presentedEntry!=self.editingID);
    if (!writing && self.inEntry) {
        [self endProof]; [self closeLens];
        if (!self.sessionStart) self.hideProgress=NO;
        if (self.quietWriting) [self focusWorkspace:nil];
        [self rememberWorkspace];
        self.presentedEntry=0;
        [self.positionTimer invalidate]; self.positionTimer=nil;
        [self stopSpeech]; [self.tex closePreviews]; [self setDiscussionVisible:NO];
    }
    self.inEntry = writing && self.editingID != 0;
    if (changing && BLMotionEnabled() && self.window.visible) {
        BLReveal(self.inEntry ? self.editor : self.browser,self.inEntry ? 9 : -7,0);
    }
    self.browser.hidden = self.inEntry;
    self.editor.hidden = !self.inEntry;
    self.window.title = self.inEntry ? self.displayName : @"breathless";
    if (self.inEntry) {
        [self libraryDidOpen];
        [self updateLayout];
        [self.workspace layoutSubtreeIfNeeded];
        if (self.isBook) [self.book focusEditor];
        else if (self.isTeX) [self.tex openProject];
        else {
            [self.window makeFirstResponder:self.writing];
            [self.formatBar refresh];
        }
    } else {
        self.outline.hidden=YES;
        ((BLHoverButton *)self.sidebarButton).emphasized=NO;
        [self.tex stop];
        [self.book leave];
        self.findView.hidden = YES;
        [self refreshDocumentSearch];
        [self.window makeFirstResponder:self.browser.table];
    }
    if (entering) {
        self.presentedEntry=self.editingID;
        [self applyWorkspace:self.libraryPreferences[self.workspaceKey] layoutOnly:NO];
        [self.positionTimer invalidate];
        __weak BLController *owner=self;
        self.positionTimer=[NSTimer scheduledTimerWithTimeInterval:15 repeats:YES block:^(NSTimer *timer){
            if (!owner) { [timer invalidate]; return; }
            [owner checkpointWorkspace];
        }];
        self.positionTimer.tolerance=3;
    }
    [self installMainMenu];
    [self recordLocation];
    [self updateWindowBar];
}

- (void)openEntry:(uint64_t)entry {
    if ([self send:BLSelect entry:entry value:nil]) {
        [self setWritingScreen:YES];
        [self jumpToLibraryMatch:entry];
    }
}

- (BOOL)leaveEntry {
    if (!self.inEntry) return YES;
    if (![self closeLibraryPlanning]) return NO;
    if (![self.window makeFirstResponder:nil]) return NO;
    if (![self send:BLSave entry:0 value:nil]) return NO;
    [self rememberLibraryCover];
    if (self.quietWriting) [self focusWorkspace:nil];
    if (self.isBook) [self.book backupOnClose:self.editingID];
    [self setWritingScreen:NO];
    return YES;
}

- (void)backToEntries:(id)sender { (void)sender; [self leaveEntry]; }

- (void)closeDocument:(id)sender {
    if (self.settingsPanel && NSApp.keyWindow==self.settingsPanel) { [self.settingsPanel performClose:sender];return; }
    if (NSApp.keyWindow && [self.referenceWindows containsObject:NSApp.keyWindow]) { [NSApp.keyWindow performClose:sender];return; }
    if (self.inEntry) [self leaveEntry];
    else [self.window performClose:sender];
}

- (void)openSelected:(id)sender {
    (void)sender;
    if (self.inEntry) [self leaveEntry];
    else [self.browser openSelection];
}

- (void)selectForActions:(uint64_t)entry {
    if (!self.inEntry && entry != self.editingID) [self send:BLSelect entry:entry value:nil];
}

- (void)starEntry:(uint64_t)entry {
    if ([self send:BLSelect entry:entry value:nil]) [self toggleFavorite:nil];
}

- (void)emptyTrash:(id)sender { (void)sender; [self performEntryAction:BLEmptyTrash]; }

- (void)findEntry:(id)sender {
    (void)sender;
    if ([self leaveEntry]) {
        [self.window makeFirstResponder:self.browser.search];
        [self.browser.search selectText:nil];
    }
}

- (void)find:(id)sender {
    if (self.inEntry) [self findInDocument:nil];
    else [self findEntry:sender];
}

- (void)changeSection:(NSButton *)sender {
    if (self.browser.folderPath.length || self.browser.special.length) { [self applyLibraryView:@{@"section":@(sender.tag)}];return; }
    if ([self send:BLSetSection entry:sender.tag value:nil]) [self.browser.table scrollPoint:NSZeroPoint];
}

- (void)showHistory:(id)sender {
    (void)sender;
    if (!self.editingID || self.trashed || self.window.attachedSheet) return;
    uint64_t entry = self.editingID;
    self.history = [BLHistory new];
    [self wireHistory:entry];
    __weak BLController *controller = self;
    self.history.preview = ^(uint64_t index) {
        if (controller.editingID == entry) [controller send:BLPreviewVersion entry:index value:nil];
    };
    self.history.restore = ^(uint64_t index) {
        if (controller.editingID != entry) return;
        controller.restoring = YES;
        BOOL restored = [controller send:BLRestoreVersion entry:index value:nil];
        controller.restoring = NO;
        if (restored) [controller setWritingScreen:YES];
    };
    if ([self send:BLListVersions entry:self.editingID value:nil]) [self.history presentFrom:self.window];
}

- (void)toggleRibbon:(id)sender {
    (void)sender;
    self.formatBar.collapsed = !self.formatBar.collapsed;
    [self updateLayout];
    BLReveal(self.formatBar.collapsed ? self.showToolbar : self.formatBar,0,-4);
}

#import "windowbar.inc"
#import "scholar.inc"
#import "session.inc"
#import "access.inc"
#import "workspace.inc"
#import "settings.inc"
#import "hotkeys.inc"
#import "promise.inc"

- (void)updateLayout {
    if (!self.editor) return;
    [self updateWindowBar];
    CGFloat w = NSWidth(self.editor.bounds), h = NSHeight(self.editor.bounds);
    if (w < 1 || h < 1) return;
    BOOL quiet=self.quietWriting && !self.peekTools;
    BOOL document=self.kind==BLDocument;
    w = [self layoutDiscussionWithWidth:w];
    self.book.hidden = !self.isBook;
    self.tex.hidden = !self.isTeX;
    self.tex.frame = NSMakeRect(0,0,w,h);
    self.formatBar.hidden = !document || self.formatBar.collapsed || quiet;
    self.formatBar.frame = NSMakeRect(0,0,w,48);
    CGFloat top=self.formatBar.hidden ? 0 : NSHeight(self.formatBar.frame);
    if (!self.findView.hidden) {
        self.findView.frame = NSMakeRect(0,top,w,self.replaceField.hidden ? 36 : 70);
        top += NSHeight(self.findView.frame);
    }
    if (self.isBook) self.book.frame = NSMakeRect(0,top,w,MAX(0,h-top));
    self.writingScroll.hidden = !document;
    self.counter.hidden = !document || !self.counter.shown || quiet || self.hideProgress;
    if (self.book.hideProgress!=self.hideProgress) { self.book.hideProgress=self.hideProgress; self.book.needsLayout=YES; }
    if (self.tex.hideProgress!=self.hideProgress) { self.tex.hideProgress=self.hideProgress; self.tex.needsLayout=YES; }
    BOOL showOutline = !quiet && document && self.inEntry && self.outlineVisible && self.canShowOutline;
    BOOL wasHidden = self.outline.hidden;
    if (!showOutline && self.outline.filter.currentEditor) [self.window makeFirstResponder:self.writing];
    self.outline.hidden = !showOutline;
    ((BLHoverButton *)self.sidebarButton).emphasized = showOutline;
    if (!document) return;
    CGFloat left = showOutline ? MIN(260,MAX(222,round(w*.2))) : 0;
    if (showOutline) {
        self.outline.frame = NSMakeRect(0,top,left,MAX(0,h-top));
        if (wasHidden) [self.outline reload];
        w -= left;
    }
    // Keep the count outside the text area, including when zoomed or using Pageless.
    CGFloat footer = self.counter.hidden ? 0 : 36;
    CGFloat panelWidth = MIN(w-24,MAX(96,ceil([self.counter.title sizeWithAttributes:@{NSFontAttributeName:self.counter.font}].width)+38));
    self.counter.frame = NSMakeRect(left+12,h-31,panelWidth,26);
    self.writingScroll.frame = NSMakeRect(left,top,w,MAX(0,h-top-footer));
    [self fitPageZoom];
    [self.writingScroll fitDocument];
    [self.writing syncCaret];
}

- (void)windowDidBecomeKey:(NSNotification *)note { (void)note; [self.writing syncCaret]; self.windowBar.alphaValue=self.formatBar.alphaValue=1; }
- (void)windowDidResignKey:(NSNotification *)note { (void)note; [self.writing syncCaret]; self.windowBar.alphaValue=self.formatBar.alphaValue=.78; }
- (void)windowDidResize:(NSNotification *)note { (void)note; [self updateLayout]; }
- (void)placeWindowStripForFullScreen:(BOOL)full {
    // In a Space the top edge can be reserved for the camera housing or
    // system controls. In a regular window share the row with traffic lights.
    self.stripTop.active=NO;
    self.stripSafeTop.active=NO;
    (full ? self.stripSafeTop : self.stripTop).active=YES;
    self.window.titlebarAppearsTransparent=YES;
    [self updateLayout];
    [self.window.contentView layoutSubtreeIfNeeded];
    self.windowBar.needsDisplay=YES;
}
- (void)windowDidEnterFullScreen:(NSNotification *)note { (void)note; [self placeWindowStripForFullScreen:YES]; }
- (void)windowDidExitFullScreen:(NSNotification *)note { (void)note; [self placeWindowStripForFullScreen:NO]; }
- (void)windowDidFailToEnterFullScreen:(NSWindow *)window { (void)window; [self placeWindowStripForFullScreen:NO]; }
- (void)windowDidFailToExitFullScreen:(NSWindow *)window { (void)window; [self placeWindowStripForFullScreen:YES]; }
- (void)windowDidChangeScreen:(NSNotification *)note { (void)note; [self updateLayout]; }

#import "exportreview.inc"
- (void)closeSectionPreview:(NSButton *)sender {
    [self.window endSheet:sender.window];
}
- (void)previewSectionLayout {
    if (self.window.attachedSheet || !self.inEntry || self.isTeX || self.isBook) return;
    NSData *bytes=self.writing.proofPDF;
    PDFDocument *doc=bytes ? [[PDFDocument alloc] initWithData:bytes] : nil;
    if (!doc.pageCount) { [self showError:@"This layout could not fit on the sheet. Try wider columns or smaller images."]; return; }
    NSSize size=self.window.contentView.bounds.size;
    NSRect frame=NSMakeRect(0,0,MIN(960,size.width-28),MIN(940,size.height-32));
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    panel.title=@"Print layout";
    panel.minSize=NSMakeSize(360,240);
    BLLayoutProof *proof=[[BLLayoutProof alloc] initWithFrame:NSMakeRect(0,54,frame.size.width,frame.size.height-54)];
    proof.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
    proof.document=doc; proof.autoScales=YES;
    proof.displayMode=kPDFDisplaySinglePageContinuous;
    [panel.contentView addSubview:proof];
    NSTextField *label=[NSTextField labelWithString:[NSString stringWithFormat:@"%lu %@  ·  PDF and print", (unsigned long)doc.pageCount,doc.pageCount==1 ? @"page" : @"pages"]];
    label.frame=NSMakeRect(18,16,210,21); label.autoresizingMask=NSViewMaxYMargin;
    [panel.contentView addSubview:label];
    NSButton *done=BLActionButton(@"Done",self,@selector(closeSectionPreview:),YES);
    done.keyEquivalent=@"\r"; done.frame=NSMakeRect(frame.size.width-104,11,88,32);
    done.autoresizingMask=NSViewMinXMargin|NSViewMaxYMargin;
    [panel.contentView addSubview:done];
    [self.window beginSheet:panel completionHandler:nil];
}

- (void)printEntry:(id)sender {
    if (!self.inEntry || self.window.attachedSheet) return;
    if (!self.isBook && !self.isTeX && [self checkPrintReferences:^{ [self printEntryAfterReview:sender]; }]) return;
    [self printEntryAfterReview:sender];
}
- (void)printEntryAfterReview:(id)sender {
    NSPrintInfo *info = [NSPrintInfo.sharedPrintInfo copy];
    if (self.writing.usesSectionLayout) {
        NSData *bytes=self.writing.sectionPDF;
        if (!bytes.length) { [self showError:@"Unable to render this layout. Try wider columns or smaller images."]; return; }
        if ([sender isKindOfClass:NSURL.class]) [self writeLibrarySnapshot:bytes toURL:sender package:NO];
        else {
            PDFDocument *pdf=[[PDFDocument alloc] initWithData:bytes];
            NSPrintOperation *print=[pdf printOperationForPrintInfo:info scalingMode:kPDFPrintPageScaleToFit autoRotate:YES];
            [print runOperationModalForWindow:self.window delegate:nil didRunSelector:NULL contextInfo:NULL];
        }
        return;
    }
    NSView *page = [self.writing printViewWithInfo:info];
    NSPrintOperation *operation = [NSPrintOperation printOperationWithView:page printInfo:info];
    if ([sender isKindOfClass:NSURL.class]) {
        info.jobDisposition = NSPrintSaveJob;
        [info dictionary][NSPrintJobSavingURL] = sender;
        operation.printInfo = info;
        operation.showsPrintPanel = NO;
        operation.showsProgressPanel = NO;
        if (![operation runOperation]) [self showError:@"Couldn’t write this PDF."];
    } else [operation runOperationModalForWindow:self.window delegate:nil didRunSelector:NULL contextInfo:NULL];
}

- (void)showShortcuts:(id)sender {
    (void)sender;
    BLShowShortcutGuide(self.window);
}

- (void)ribbonAction:(NSString *)action {
    if ([action isEqual:@"comment"]) { [self newDiscussion:nil]; return; }
    if ([action isEqual:@"comments"]) { [self toggleDiscussion:nil]; return; }
    if ([action isEqual:@"compose"] || [action isEqual:@"endCompose"]) {
        [self setDiscussionVisible:NO];
        self.composing = [action isEqual:@"compose"];
        if (self.composing) [self.editor addSubview:self.book positioned:NSWindowAbove relativeTo:nil];
        [self updateLayout];
    }
    else if ([action isEqual:@"find"]) [self findInDocument:nil];
    else if ([action isEqual:@"replace"]) {
        NSMenuItem *item = [NSMenuItem new]; item.tag = NSTextFinderActionShowReplaceInterface;
        [self findInDocument:(NSControl *)item];
    } else if ([action isEqual:@"history"]) [self showHistory:nil];
    else if ([action isEqual:@"setDate"]) [self performEntryAction:BLSetDate];
    else if ([action isEqual:@"print"]) [self printEntry:nil];
    else if ([action isEqual:@"zoomIn"]) [self adjustZoom:0.25];
    else if ([action isEqual:@"zoomOut"]) [self adjustZoom:-0.25];
    else if ([action isEqual:@"actual"]) [self setZoom:1];
    else if ([action hasPrefix:@"zoom:"]) [self setZoom:[action substringFromIndex:5].doubleValue/100];
    else if ([action isEqual:@"fullscreen"]) [self.window toggleFullScreen:nil];
    else if ([action isEqual:@"liveCount"]) {
        self.counter.shown = !self.counter.shown;
        [self updateLayout];
        if (self.counter.shown) BLReveal(self.counter,0,4);
    }
    else if ([action isEqual:@"ruler"]) [self updateLayout];
    else if ([action isEqual:@"fold"]) [self toggleRibbon:nil];
    else if ([action isEqual:@"shortcuts"]) [self showShortcuts:nil];
    else if ([action isEqual:@"count"]) {
        NSString *sample = self.counter.sample;
        BLMessage(self.window,self.writing.selectedRange.length ? @"Selection" : @"Word count",
            [NSString stringWithFormat:@"%lu words\n%lu characters\n%lu characters excluding spaces\n%lu paragraphs",
                (unsigned long)BLTextCount(sample,0),(unsigned long)BLTextCount(sample,1),
                (unsigned long)BLTextCount(sample,2),(unsigned long)BLTextCount(sample,3)]);
    }
}

- (BOOL)handleShortcut:(NSEvent *)event {
    if ([self handleCustomCommand:event]) return YES;
    if ([self libraryShortcut:event]) return YES;
    NSEventModifierFlags cmd = NSEventModifierFlagCommand, shift = NSEventModifierFlagShift;
    NSEventModifierFlags ctrl = NSEventModifierFlagControl, option = NSEventModifierFlagOption;
    NSEventModifierFlags flags = event.modifierFlags & (cmd|shift|ctrl|option);
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    if (flags==cmd && [key isEqual:@","] && !self.window.attachedSheet) { [self showSettings:nil];return YES; }
    if (self.inEntry && !self.isBook && ((event.keyCode==53 && self.quietWriting) ||
        (flags==(ctrl|option|cmd) && [key isEqual:@"f"]))) { [self focusWorkspace:nil]; return YES; }
    if (event.keyCode==97 && (flags==0 || flags==shift)) {
        NSMenuItem *item=[NSMenuItem new]; item.tag=flags ? -1 : 1; [self cycleWorkspace:item]; return YES;
    }
    if (flags == cmd && [key isEqual:@"q"]) { [NSApp terminate:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"h"]) { [NSApp hide:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"m"]) { [self.window miniaturize:nil]; return YES; }
    if (flags == (cmd|ctrl) && [key isEqual:@"f"]) { [self.window toggleFullScreen:nil]; return YES; }
    if (!self.inEntry && flags==(cmd|shift) && [key isEqual:@"n"]) { [self newLibraryFolder:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"n"]) { [self createEntry:nil]; return YES; }
    if (flags == (cmd|option|shift) && [key isEqual:@"n"]) { [self newManuscript:nil]; return YES; }
    if (flags == (cmd|option) && [key isEqual:@"n"]) { [self newTeX:nil]; return YES; }
    if (flags == (cmd|shift) && [key isEqual:@"o"]) { [self importFiles:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"o"]) { [self openSelected:nil]; return YES; }
    if (flags == cmd && ([key isEqual:@"w"] || (key.length && [key characterAtIndex:0] == NSF4FunctionKey))) {
        [self closeDocument:nil]; return YES;
    }
    if (flags == (cmd|shift) && [key isEqual:@"r"] && self.editingID && !self.trashed) { [self rename:nil]; return YES; }
    if (flags == (cmd|shift|option) && [key isEqual:@"h"]) { [self showHistory:nil]; return YES; }
    if (self.inEntry && flags == cmd && [key isEqual:@"s"]) { [self saveEntry:nil]; return YES; }
    if (self.inEntry && flags==(cmd|ctrl|shift) && [key isEqual:@"m"]) { [self showReviewOutline:nil]; return YES; }
    if (self.inEntry && !self.window.attachedSheet && ![self.window.firstResponder isKindOfClass:NSTextView.class] &&
        ([key isEqual:@"z"] || [key isEqual:@"y"]) && (flags==cmd || flags==(cmd|shift))) {
        NSUndoManager *undo=self.commandUndoManager;
        if (flags==cmd && [key isEqual:@"z"]) { if (undo.canUndo) [undo undo]; }
        else if (undo.canRedo) [undo redo];
        return YES;
    }
    if (self.inEntry && [self.discussionPanel handleShortcut:event]) return YES;
    if (self.inEntry && flags==(cmd|option) && [key isEqual:@"m"]) { [self newDiscussion:nil]; return YES; }
    if (self.inEntry && flags==(cmd|option|shift) && [key isEqual:@"a"]) { [self toggleDiscussion:nil]; return YES; }
    if (self.inEntry && self.isTeX && [self.tex handleShortcut:event]) return YES;
    if (flags == cmd && [key isEqual:@"f"]) { [self find:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"/"]) { [self showShortcuts:nil]; return YES; }
    if (!self.inEntry) {
        if (flags == cmd && event.keyCode == 51 && !self.trashed && self.window.firstResponder == self.browser.table) {
            [self moveToTrash:nil]; return YES;
        }
        return NO;
    }
    if (self.isBook && flags == (cmd|shift) && [key isEqual:@"s"]) { [self exportScrivener:nil]; return YES; }
    if (self.isTeX) return NO;
    if (!self.findView.hidden && !flags && event.keyCode == 53) { [self closeFind:nil]; return YES; }
    if (self.isBook) {
        if (flags == ctrl && [key isEqual:@"h"]) { [self ribbonAction:@"replace"]; return YES; }
        if ((flags==cmd || flags==(cmd|shift)) && [key isEqual:@"g"]) { [self findNext:flags==cmd]; return YES; }
        return [self.book handleShortcut:event];
    }
    if (self.window.firstResponder == self.writing &&
        ((!flags && event.keyCode == 98) || (flags == (cmd|option) && [key isEqual:@"l"]))) {
        [self.formatBar run:@"nextError"];
        return YES;
    }
    if (flags == option && [key isEqual:@"/"]) { [self.formatBar showToolFinder:nil]; return YES; }
    if ((flags == cmd || flags == (cmd|shift)) && ([key isEqual:@"+"] || [key isEqual:@"="])) {
        [self adjustZoom:0.25]; return YES;
    }
    if (flags == cmd && [key isEqual:@"-"]) { [self adjustZoom:-0.25]; return YES; }
    if (flags == cmd && [key isEqual:@"0"]) { [self setZoom:1]; return YES; }
    if ((flags == ctrl && [key isEqual:@"h"]) || (flags == (cmd|option) && [key isEqual:@"h"])) {
        [self ribbonAction:@"replace"]; return YES;
    }
    if (flags == (cmd|option) && [key isEqual:@"f"]) { [self findInDocument:nil]; return YES; }
    if (flags == (cmd|option) && [key isEqual:@"r"]) { [self toggleRibbon:nil]; return YES; }
    if (flags == (cmd|shift) && [key isEqual:@"s"]) { [self exportRichText:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"p"]) { [self printEntry:nil]; return YES; }
    if ((flags == cmd || flags == (cmd|shift)) && [key isEqual:@"g"]) {
        [self findNext:flags == cmd]; return YES;
    }
    if (self.writing.pageElementEditor && self.window.firstResponder==self.writing.pageElementEditor)
        return [self.writing.pageElementEditor editingShortcut:event];
    return self.window.firstResponder == self.writing && [self.writing editingShortcut:event];
}

- (void)saveEntry:(id)sender {
    (void)sender;
    [self.saveTimer invalidate];
    if (![self send:BLSave entry:0 value:nil] || !self.inEntry) return;
    [self checkpointWorkspace];
    if (self.isTeX) [self.tex compile:nil];
    if (self.isBook && self.scrivLink) [self saveScrivener:nil];
}

- (void)toggleFavorite:(id)sender {
    (void)sender;
    [self send:BLToggleFavorite entry:self.editingID value:nil];
}

- (void)restoreEntry:(id)sender {
    (void)sender;
    [self send:BLRestore entry:self.editingID value:nil];
}

- (void)moveToTrash:(id)sender {
    (void)sender;
    [self send:BLMoveToTrash entry:self.editingID value:nil];
}

- (void)exportEntry:(uint64_t)entryID filename:(NSString *)filename {
    NSSavePanel *panel = NSSavePanel.savePanel;
    panel.title = entryID ? @"Export Document" : @"Export all files";
    panel.nameFieldStringValue = filename;
    panel.allowedContentTypes = @[[UTType typeWithFilenameExtension:@"md"] ?: UTTypePlainText];
    panel.canCreateDirectories = YES;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        if (entryID && entryID==self.editingID && self.kind==BLDocument && self.archiveReadable) {
            NSURL *destination=panel.URL;
            [self exportMarkdownSnapshot:destination]; return;
        }
        self.exportDestination = panel.URL;
        [self send:BLExport entry:entryID value:nil];
        self.exportDestination = nil;
    }];
}

- (void)exportMarkdownSnapshot:(NSURL *)url {
    NSAttributedString *snapshot=self.writing.textStorage.copy;
    NSString *folder=[url.URLByDeletingPathExtension.lastPathComponent stringByAppendingString:@"-assets"];
    NSMutableDictionary *images=[NSMutableDictionary dictionary];
    NSString *md=BLMarkdownBody([self.writing flowingNotesForText:snapshot],folder,images);
    NSString *revision=[NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:NSDateFormatterNoStyle timeStyle:NSDateFormatterMediumStyle];
    uint64_t entry=self.editingID;
    self.pendingLibraryExports++;
    if (!self.exportWriter) self.exportWriter=dispatch_queue_create("breathless.library.exports",DISPATCH_QUEUE_SERIAL);
    dispatch_async(self.exportWriter,^{
        NSError *error=nil;
        BOOL ok=BLWriteMarkdown(url,md,images,folder,&error);
        dispatch_async(dispatch_get_main_queue(),^{
            self.pendingLibraryExports--;
            if (ok) [self recordLibraryExport:url key:entry];
            if (!ok) {
                if (self.terminateAfterExports) { self.terminateAfterExports=NO; [NSApp replyToApplicationShouldTerminate:NO]; }
                [self showError:error.localizedDescription ?: @"The assets directory contains a conflicting file."];
            } else if (self.terminateAfterExports && !self.pendingLibraryExports) {
                self.terminateAfterExports=NO;
                [NSApp replyToApplicationShouldTerminate:[self windowShouldClose:self.window]];
            } else if (!self.terminateAfterExports) {
                BOOL changed=entry!=self.editingID || ![snapshot isEqualToAttributedString:self.writing.textStorage];
                BLExportReceipt(self.window,url,changed ? [NSString stringWithFormat:@"Exported the draft from %@",revision] : nil);
            }
        });
    });
}
- (void)exportJournal:(id)sender {
    (void)sender;
    if (!self.window.attachedSheet) [self exportEntry:0 filename:@"breathless.md"];
}

- (NSString *)exportName {
    NSCharacterSet *invalid = [NSCharacterSet characterSetWithCharactersInString:@"/:\n\r"];
    NSString *name = [[self.titleField.stringValue componentsSeparatedByCharactersInSet:invalid]
        componentsJoinedByString:@"-"];
    name = [name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return !name.length || name.length > 100 || [name hasPrefix:@"."] ? @"Document" : name;
}

- (void)exportRichText:(id)sender {
    (void)sender;
    [self exportCheckedRichText];
}
- (void)exportCheckedRichText {
    if (!self.editingID || self.window.attachedSheet || !self.archiveReadable) return;
    NSSavePanel *panel = NSSavePanel.savePanel;
    panel.title = @"Export Rich Text with Images";
    panel.message=@"This editable copy includes the original attachments and may include private annotations.";
    panel.nameFieldStringValue = [self.exportName stringByAppendingPathExtension:@"rtfd"];
    panel.allowedContentTypes = @[UTTypeRTFD];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        NSError *error = nil;
        NSFileWrapper *wrapper = [self.writing exportDocumentWithTitle:self.titleField.stringValue
                                                                 date:@"" error:&error];
        if (!wrapper) [self showError:error.localizedDescription ?: @"The formatted draft could not be captured."];
        else [self writeLibrarySnapshot:wrapper.serializedRepresentation toURL:panel.URL package:YES];
    }];
}

- (void)runEntryAction:(NSMenuItem *)sender {
    [self performEntryAction:(BLAction)sender.tag];
}

- (void)performEntryAction:(BLAction)action {
    if (self.window.attachedSheet) return;
    if (action == BLEmptyTrash) {
        BLConfirmDeletion(self.window, @"Empty Trash?", @"Every document in Trash will be permanently deleted.",
                          @"Empty Trash", ^{ [self send:BLEmptyTrash entry:0 value:nil]; });
        return;
    }

    uint64_t entryID = self.editingID;
    if (!entryID) return;
    switch (action) {
        case BLRename: {
            if (self.inEntry) { [self.titleField rename]; break; }
            BLTextPrompt(self.window, @"Rename Document", @"", self.titleField.stringValue,
                         ^(NSString *title) { [self send:BLRename entry:entryID value:title]; });
            break;
        }
        case BLSetDate: {
            BLDatePrompt(self.window, @"Change Document Date", @"Save", self.dateKey, self.entryDate,
                         ^(NSString *date) { [self send:BLSetDate entry:entryID value:date]; });
            break;
        }
        case BLExport: {
            [self exportEntry:entryID filename:[self.exportName stringByAppendingPathExtension:@"md"]];
            break;
        }
        case BLPurge: {
            BLConfirmDeletion(self.window, @"Permanently Delete Document?",
                              @"This document will be removed from Trash.", @"Delete Document",
                              ^{ [self send:BLPurge entry:entryID value:nil]; });
            break;
        }
        default:
            [self send:action entry:entryID value:nil];
            break;
    }
}

- (NSMenuItem *)addAction:(BLAction)action title:(NSString *)title toMenu:(NSMenu *)menu {
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(runEntryAction:) keyEquivalent:@""];
    item.tag = action;
    item.target = self;
    return item;
}

- (void)populateEntryMenu:(NSMenu *)menu {
    [menu removeAllItems];
    if (self.editingID && self.trashed) {
        [self addAction:BLRestore title:@"Restore Document" toMenu:menu];
        [self addAction:BLPurge title:@"Delete Permanently…" toMenu:menu];
    } else if (self.editingID) {
        NSMenuItem *rename = [self addAction:BLRename title:@"Rename Document…" toMenu:menu];
        rename.keyEquivalent = @"r";
        rename.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
        [self addAction:BLDuplicate title:@"Duplicate Document" toMenu:menu];
        [self addAction:BLToggleFavorite title:self.favorite ? @"Remove from Favorites" : @"Add to Favorites" toMenu:menu];
        [self addAction:BLSetDate title:@"Change Date…" toMenu:menu];
        [self addLibraryItemCommands:menu];
        NSMenuItem *history = [menu addItemWithTitle:@"Version History…" action:@selector(showHistory:) keyEquivalent:@"h"];
        history.keyEquivalentModifierMask = NSEventModifierFlagCommand|NSEventModifierFlagShift|NSEventModifierFlagOption;
        history.target = self;
        [menu addItem:NSMenuItem.separatorItem];
        if (self.isTeX) {
            [menu addItemWithTitle:@"Export project folder…" action:@selector(saveSource:) keyEquivalent:@""].target = self;
            [menu addItemWithTitle:@"Export project ZIP…" action:@selector(exportZIP:) keyEquivalent:@""].target=self.tex;
            if (self.inEntry) [menu addItemWithTitle:@"Export PDF…" action:@selector(savePDF:) keyEquivalent:@""].target = self;
        } else if (self.isBook && self.archiveReadable) {
            [self addScrivenerCommands:menu];
            [menu addItemWithTitle:@"Back Up Manuscript…" action:@selector(backup:) keyEquivalent:@""].target = self.book;
            [menu addItemWithTitle:@"Compile" action:nil keyEquivalent:@""].submenu = self.book.compileMenu;
        } else if (self.archiveReadable) {
            [menu addItemWithTitle:@"Export Rich Text with Images…" action:@selector(exportRichText:) keyEquivalent:@""].target = self;
        }
        if (!self.isTeX) [self addAction:BLExport title:@"Export as Markdown…" toMenu:menu];
        NSString *trashTitle=self.librarySelection.count>1 ? [NSString stringWithFormat:@"Move %lu files to Trash",self.librarySelection.count] : @"Move to Trash";
        [self addAction:BLMoveToTrash title:trashTitle toMenu:menu];
    }
    if (self.section == BLTrashSection && self.hasEntries) {
        if (menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
        [self addAction:BLEmptyTrash title:@"Empty Trash…" toMenu:menu];
    }
}

- (void)menuForEntry:(uint64_t)entry at:(NSPoint)point inView:(NSView *)view {
    NSView *canvas = self.window.contentView;
    point = [view convertPoint:point toView:canvas];
    if (![self send:BLSelect entry:entry value:nil]) return;
    NSMenu *commands = [NSMenu new];
    [self populateEntryMenu:commands];
    NSMenuItem *open = [commands insertItemWithTitle:@"Open Document" action:@selector(openCurrent:) keyEquivalent:@"" atIndex:0];
    open.target = self;
    if (!self.trashed) {
        [commands addItem:NSMenuItem.separatorItem];
        [self addFolderCommand:commands];
    }
    [BLGlassMenu show:commands at:point inView:canvas];
}

- (void)openCurrent:(id)sender { (void)sender; [self openEntry:self.editingID]; }

- (void)chooseFilterDate:(id)sender {
    (void)sender;
    BLDatePrompt(self.window, @"Browse by Date", @"Show Documents", self.dateKey, self.dateFilter,
                 ^(NSString *date) { [self send:BLFilterDate entry:0 value:date]; });
}

- (void)clearFilters:(id)sender {
    (void)sender;
    [self send:BLClearFilters entry:0 value:nil];
}

- (void)showFilters:(NSButton *)sender {
    NSMenu *menu = [[NSMenu alloc] init];
    [menu addItemWithTitle:@"Browse by Date…" action:@selector(chooseFilterDate:) keyEquivalent:@""].target = self;
    if (self.dateFilter.length) {
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Clear Filters" action:@selector(clearFilters:) keyEquivalent:@""].target = self;
    }
    [BLGlassMenu show:menu below:sender];
}

- (BOOL)writeExport:(NSString *)markdown {
    NSURL *url=self.exportDestination;
    NSData *snapshot=[markdown dataUsingEncoding:NSUTF8StringEncoding];
    if (!snapshot || !url) return NO;
    NSMutableAttributedString *preview=[NSMutableAttributedString new];
    BLReportLine(preview,@"Markdown export",@"This copy contains the text below. Rich formatting, embedded objects and private version history are omitted. Check source comments and titles before distributing it.",nil);
    [preview appendAttributedString:[[NSAttributedString alloc] initWithString:markdown attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular]}]];
    BLProjectReport(self.window,@"Review Markdown",@"Inspect the copy before writing it.",@[preview],@"Export",nil,^(id action) {
        if ([action isEqual:@"accept"]) [self writeLibrarySnapshot:snapshot toURL:url package:NO identity:0 title:@"Markdown export"];
    });
    return YES;
}

- (void)showError:(NSString *)detail {
    BLMessage(self.window,@"Couldn’t complete this action",detail);
}

- (NSButton *)iconButton:(NSString *)symbol title:(NSString *)title action:(SEL)action {
    NSImage *image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:title];
    image = [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightRegular]];
    BLHoverButton *button = [[BLHoverButton alloc] initWithFrame:NSZeroRect];
    button.title = @"";
    button.image = image;
    button.imagePosition = NSImageOnly;
    button.target = self;
    button.action = action;
    button.bordered = NO;
    button.contentTintColor = muted();
    button.toolTip = title;
    [button setAccessibilityLabel:title];
    return button;
}

- (BOOL)importTitle:(NSString *)title body:(NSString *)body archive:(NSString *)archive kind:(BLFileKind)kind {
    NSDictionary *record = @{@"title":title ?: @"", @"body":body ?: @"", @"archive":archive ?: @"", @"kind":@[@"Document",@"Latex",@"Manuscript"][kind]};
    NSData *data = [NSJSONSerialization dataWithJSONObject:record options:0 error:nil];
    return [self send:BLImportDocument entry:0 value:[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]];
}

- (void)newTeX:(id)sender {
    (void)sender;
    [self importTitle:@"" body:BLTeXEditor.starterSource archive:@"" kind:BLLatex];
}

- (void)newManuscript:(id)sender {
    (void)sender;
    NSString *project = BLManuscriptEditor.starterProject;
    [self importTitle:@"" body:[BLManuscriptEditor textForProject:project] archive:project kind:BLManuscript];
}

- (void)addFolderCommand:(NSMenu *)menu {
    NSMenuItem *folder=[menu addItemWithTitle:@"New Folder…" action:@selector(newLibraryFolder:) keyEquivalent:@"n"];
    folder.target=self;
    folder.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagShift;
    folder.image=[NSImage imageWithSystemSymbolName:@"folder.badge.plus" accessibilityDescription:nil];
}
- (NSMenu *)creationMenu { return [self creationMenuIncludingFolder:!self.inEntry]; }
- (NSMenu *)creationMenuIncludingFolder:(BOOL)includeFolder {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"New"];
    NSMenuItem *doc = [menu addItemWithTitle:@"Document" action:@selector(createEntry:) keyEquivalent:@"n"];
    doc.target = self;
    doc.image = [NSImage imageWithSystemSymbolName:@"doc.text" accessibilityDescription:nil];
    NSMenuItem *tex = [menu addItemWithTitle:@"LaTeX project" action:@selector(newTeX:) keyEquivalent:@"n"];
    tex.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    tex.target = self;
    tex.image = [NSImage imageWithSystemSymbolName:@"function" accessibilityDescription:nil];
    NSMenuItem *book = [menu addItemWithTitle:@"Manuscript" action:@selector(newManuscript:) keyEquivalent:@"n"];
    book.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagShift;
    book.target = self;
    book.image = [NSImage imageWithSystemSymbolName:@"book.closed" accessibilityDescription:nil];
    [menu addItem:NSMenuItem.separatorItem];
    if (includeFolder) [self addFolderCommand:menu];
    [self libraryCommand:@"plan" title:@"From template…" menu:menu value:@"templates"];
    [self libraryCommand:@"plan" title:@"Dated series…" menu:menu value:@"series"];
    return menu;
}

- (void)fileAreaMenuAt:(NSPoint)point inView:(NSView *)view {
    NSMenu *commands = [NSMenu new];
    [self addFolderCommand:commands];
    [commands addItemWithTitle:@"New" action:nil keyEquivalent:@""].submenu = [self creationMenuIncludingFolder:NO];
    NSMenuItem *import = [commands addItemWithTitle:@"Import…" action:@selector(importFiles:) keyEquivalent:@"o"];
    import.target = self;
    import.keyEquivalentModifierMask = NSEventModifierFlagCommand|NSEventModifierFlagShift;
    [commands addItemWithTitle:@"Search files" action:@selector(findEntry:) keyEquivalent:@"f"].target = self;
    [commands addItem:NSMenuItem.separatorItem];
    [commands addItemWithTitle:@"Export all files as Markdown…" action:@selector(exportJournal:) keyEquivalent:@""].target = self;
    [commands addItemWithTitle:@"Keyboard Shortcuts…" action:@selector(showShortcuts:) keyEquivalent:@"/"].target = self;
    [BLGlassMenu show:commands at:point inView:view];
}

- (void)showNewMenu:(NSButton *)sender { [BLGlassMenu show:self.creationMenu below:sender]; }

#import "scrivenerui.inc"
#import "review.inc"
#import "library.inc"
#import "libraryio.inc"
#import "editions.inc"

- (void)importFiles:(id)sender {
    (void)sender;
    if (self.window.attachedSheet) return;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.title = @"Import a document, manuscript or LaTeX project";
    panel.prompt = @"Import";
    panel.canChooseDirectories = YES;
    panel.canChooseFiles = YES;
    panel.message = @"Choose a document, Scrivener project (.scriv), manuscript, LaTeX source, project folder or ZIP. Edits autosave locally.";
    panel.treatsFilePackagesAsDirectories = NO;
    NSMutableArray *types = [NSMutableArray arrayWithObjects:UTTypePlainText, UTTypeRTF, UTTypeRTFD, UTTypeZIP, UTTypeFolder, nil];
    for (NSString *ext in @[@"tex",@"docx",@"md",@"ltx",@"manuscript",@"scriv",@"scrivx",@"breathless"]) [types addObject:[UTType typeWithFilenameExtension:ext]];
    panel.allowedContentTypes = types;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result == NSModalResponseOK) [self importURL:panel.URL];
    }];
}

- (void)importURL:(NSURL *)url {
    // Keep the source location until the reader finishes. No draft is
    // inserted before parsing succeeds.
    if (!url.isFileURL) return;
    if (self.libraryImport) {
        if (!self.pendingURLs) self.pendingURLs=[NSMutableArray array];
        [self.pendingURLs addObject:url];return;
    }
    self.libraryPreferences[@"pendingImport"]=url.path;
    [self saveLibraryPreferences];
    NSString *ext=url.pathExtension.lowercaseString;
    if ([@[@"scriv",@"scrivx",@"rtfd",@"breathless"] containsObject:ext]) {
        [self readLibraryImport:url size:[ext isEqual:@"breathless"] ? [NSFileManager.defaultManager attributesOfItemAtPath:url.path error:NULL].fileSize : 0 project:NO];return;
    } else {
        BOOL project=url.hasDirectoryPath || [@[@"tex",@"ltx",@"zip"] containsObject:ext];
        unsigned long long size=url.hasDirectoryPath || [ext isEqual:@"zip"] ? 0 :
            [NSFileManager.defaultManager attributesOfItemAtPath:url.path error:NULL].fileSize;
        if (project || [ext isEqual:@"manuscript"] || size>=1024*1024) {
            [self readLibraryImport:url size:size project:project];return;
        }
    }
    [self importLibraryFile:url bytes:nil];
    [self finishLibraryImport];
}

- (void)importLibraryFile:(NSURL *)url bytes:(NSData *)bytes {
    NSString *ext = url.pathExtension.lowercaseString;
    NSString *name = url.URLByDeletingPathExtension.lastPathComponent;
    NSError *error = nil;
    if ([ext isEqual:@"breathless"]) { [self verifyLibraryBackup:url snapshot:bytes];return; }
    if ([ext isEqual:@"scriv"] || [ext isEqual:@"scrivx"]) { [self openScrivener:url]; return; }
    NSString *type = @{@"docx":NSOfficeOpenXMLTextDocumentType,@"rtf":NSRTFTextDocumentType,@"rtfd":NSRTFDTextDocumentType}[ext];
    if (!type) {
        NSString *body = bytes ? [self libraryStringFromBytes:bytes] : [NSString stringWithContentsOfURL:url usedEncoding:NULL error:&error];
        if (body && [@[@"md",@"markdown"] containsObject:ext]) {
            BLChoice(self.window,@"Open Markdown",@"Format headings, lists, links and emphasis, or edit the original markup. External images will stay as links.",@"Format text",@"Keep source",^(BOOL rich){
                if (!rich) { [self importCheckedTitle:name body:body archive:@"" kind:BLDocument format:ext]; return; }
                BLWritingView *view=BLReadMarkdown(body); NSError *err=nil;
                NSString *archive=[view encodedDocument:&err];
                if (!archive) [self showError:err.localizedDescription ?: @"Unable to format this Markdown file."];
                else [self importCheckedTitle:name body:view.string archive:archive kind:BLDocument format:ext];
            });
        } else if (body) [self importCheckedTitle:name body:body archive:@"" kind:BLDocument format:ext];
        else [self showError:error.localizedDescription ?: @"This text could not be decoded without losing characters."];
        return;
    }
    BLReadFormattedImport(self.window,url,bytes,type,^(NSAttributedString *doc,NSFileWrapper *package,NSError *problem) {
        NSData *archive=package.serializedRepresentation;
        if (!doc || !archive.length) { [self showError:problem.localizedDescription ?: @"This document could not be opened. The original is unchanged."];return; }
        [self importCheckedTitle:name body:doc.string archive:[archive base64EncodedStringWithOptions:0] kind:BLDocument format:ext];
    });
}

- (void)exportCopy:(NSMenuItem *)item {
    NSString *ext=item.representedObject;
    [self exportCheckedCopy:ext];
}
- (void)exportCheckedCopy:(NSString *)ext {
    NSSavePanel *panel = NSSavePanel.savePanel;
    panel.allowedContentTypes = @[[UTType typeWithFilenameExtension:ext]];
    panel.nameFieldStringValue = [self.exportName stringByAppendingPathExtension:ext];
    panel.message=@{@"txt":@"Save text only. Images, links and formatting will be omitted.",
        @"docx":@"Save an editable Word copy. Check images and page breaks in Word.",
        @"pdf":@"Save a PDF with the current paper size and page layout.",
        @"rtf":@"Save formatted text. Choose Rich Text with Images to keep attachments."}[ext] ?: @"Save a copy.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result != NSModalResponseOK) return;
        if ([ext isEqual:@"pdf"]) { [self printEntry:panel.URL]; return; }
        NSError *error = nil;
        NSData *data = nil;
        NSAttributedString *output=[self.writing flowingNotesForText:self.writing.textStorage];
        if ([ext isEqual:@"txt"]) data = [output.string dataUsingEncoding:NSUTF8StringEncoding];
        else {
            NSMutableDictionary *attrs = [self.writing.paperAttributes mutableCopy];
            attrs[NSDocumentTypeDocumentAttribute] = [ext isEqual:@"docx"] ? NSOfficeOpenXMLTextDocumentType : NSRTFTextDocumentType;
            data = [output dataFromRange:NSMakeRange(0,output.length)
                                      documentAttributes:attrs error:&error];
        }
        if (!data) [self showError:error.localizedDescription ?: @"Export failed."];
        else [self writeLibrarySnapshot:data toURL:panel.URL package:NO];
    }];
}

- (void)saveSource:(id)sender { [self.tex exportProject:sender]; }
- (void)savePDF:(id)sender { [self.tex exportPDF:sender]; }
- (void)rename:(id)sender { (void)sender; [self performEntryAction:BLRename]; }
- (void)closeApp:(id)sender { [NSApp terminate:sender]; }

- (NSMenu *)fileMenu {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"File"];
    [menu addItemWithTitle:@"New" action:nil keyEquivalent:@""].submenu = self.creationMenu;
    [menu addItemWithTitle:@"Library" action:nil keyEquivalent:@""].submenu=self.libraryMenu;
    [menu addItemWithTitle:@"All files" action:@selector(backToEntries:) keyEquivalent:@"o"].target = self;
    [menu addItemWithTitle:@"Import…" action:@selector(importFiles:) keyEquivalent:@""].target = self;
    [menu addItem:NSMenuItem.separatorItem];
    if (!self.trashed) {
        [menu addItemWithTitle:self.isBook && self.scrivLink ? @"Save Back to Scrivener…" : @"Save"
            action:@selector(saveEntry:) keyEquivalent:@"s"].target = self;
        [self addAction:BLDuplicate title:@"Make a copy" toMenu:menu];
        [menu addItemWithTitle:@"Rename…" action:@selector(rename:) keyEquivalent:@""].target = self;
        [menu addItemWithTitle:@"Version history…" action:@selector(showHistory:) keyEquivalent:@""].target = self;
        [self addAction:BLSetDate title:@"Change date…" toMenu:menu];
    }
    [menu addItem:NSMenuItem.separatorItem];
    if (self.isBook) {
        if (!self.trashed && self.archiveReadable)
            [menu addItemWithTitle:@"Import into Manuscript…" action:@selector(importMaterial:) keyEquivalent:@""].target = self.book;
        [self addScrivenerCommands:menu];
        [menu addItemWithTitle:@"Back Up Manuscript…" action:@selector(backup:) keyEquivalent:@""].target = self.book;
        [menu addItemWithTitle:@"Compile" action:nil keyEquivalent:@""].submenu = self.book.compileMenu;
    } else if (self.isTeX) {
        [menu addItemWithTitle:@"Export project ZIP…" action:@selector(exportZIP:) keyEquivalent:@""].target = self.tex;
        [menu addItemWithTitle:@"Export project folder…" action:@selector(saveSource:) keyEquivalent:@""].target = self;
        [menu addItemWithTitle:@"Export PDF…" action:@selector(savePDF:) keyEquivalent:@""].target = self;
    } else {
        NSMenu *export = [[NSMenu alloc] initWithTitle:@"Export"];
        NSArray *extensions = @[@"docx",@"pdf",@"rtf",@"txt"];
        NSInteger i = 0;
        for (NSString *title in @[@"Microsoft Word (.docx)",@"PDF document (.pdf)",@"Rich text (.rtf)",@"Plain text (.txt)"]) {
            NSMenuItem *item = [export addItemWithTitle:title action:@selector(exportCopy:) keyEquivalent:@""];
            item.target = self;
            item.representedObject = extensions[i++];
        }
        [export addItemWithTitle:@"Rich text with images (.rtfd)" action:@selector(exportRichText:) keyEquivalent:@""].target = self;
        [self addAction:BLExport title:@"Markdown (.md)" toMenu:export];
        [export addItem:NSMenuItem.separatorItem];
        [export addItemWithTitle:@"All files as Markdown…" action:@selector(exportJournal:) keyEquivalent:@""].target = self;
        [menu addItemWithTitle:@"Export" action:nil keyEquivalent:@""].submenu = export;
        [menu addItemWithTitle:@"Print…" action:@selector(printEntry:) keyEquivalent:@"p"].target = self;
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSMenu *review=self.finderCopyReports;
    [review insertItemWithTitle:self.isTeX ? @"Project source" : @"All formats" action:@selector(inspectExport:) keyEquivalent:@"" atIndex:0].target=self;
    [menu addItemWithTitle:@"Review before exporting" action:nil keyEquivalent:@""].submenu=review;
    [menu addItemWithTitle:@"Print Booklet…" action:@selector(printBooklet:) keyEquivalent:@""].target=self;
    [menu addItem:NSMenuItem.separatorItem];
    if (!self.trashed) [self addAction:BLMoveToTrash title:@"Move to Trash" toMenu:menu];
    if (self.isTeX) [menu addItemWithTitle:@"Keyboard Shortcuts…" action:@selector(showShortcuts:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"Close document" action:@selector(closeDocument:) keyEquivalent:@"w"].target = self;
    [menu addItemWithTitle:@"Quit breathless" action:@selector(closeApp:) keyEquivalent:@"q"].target = self;
    return menu;
}

#pragma mark - Command bar and macOS menus

- (NSMenu *)commandsForName:(NSString *)name {
    if (self.isTeX && [name isEqual:@"Edit"]) return self.standardEditMenu;
    NSMenu *menu=[self editorCommands:name];
    if ([name isEqual:@"Edit"] && menu) [self addSuggestingCommand:menu];
    if ([name isEqual:@"View"] && menu) {
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Workspace" action:nil keyEquivalent:@""].submenu=self.workspaceMenu;
    }
    return menu;
}
- (NSMenu *)editorCommands:(NSString *)name {
    if ([name isEqual:@"File"]) return self.fileMenu;
    if (self.isBook) return [self.book commandsForName:name];
    if (self.isTeX) {
        if ([name isEqual:@"Project"]) return self.tex.projectMenu;
        if ([name isEqual:@"Compiler"]) return self.tex.compilerMenu;
        if ([name isEqual:@"View"]) return self.tex.layoutMenu;
    } else {
        NSMenu *menu=[self.formatBar documentMenuNamed:name];
        if ([name isEqual:@"View"] && self.canShowOutline) {
            NSMenuItem *toggle=[menu insertItemWithTitle:@"Show Outline Sidebar" action:@selector(toggleNavigation:) keyEquivalent:@"" atIndex:0];
            toggle.target=self;
            toggle.image=[NSImage imageWithSystemSymbolName:@"sidebar.left" accessibilityDescription:nil];
            toggle.state=!self.outline.hidden;
        }
        return menu;
    }
    return nil;
}

- (void)openMenu:(NSButton *)sender {
    NSMutableArray *visible = [NSMutableArray array];
    for (NSButton *button in self.menuButtons) if (!button.hidden) [visible addObject:button];
    if (!self.extraMenus.hidden) [visible addObject:self.extraMenus];
    NSMenu *menu;
    if (sender == self.extraMenus) {
        menu = [[NSMenu alloc] initWithTitle:@"More menus"];
        for (NSButton *button in self.menuButtons) {
            if (!button.hidden || (self.isTeX && button.tag >= 4)) continue;
            NSMenu *child = [self commandsForName:button.title];
            if (child) [menu addItemWithTitle:button.title action:nil keyEquivalent:@""].submenu = child;
        }
    } else menu = [self commandsForName:sender.title];
    if (menu) [BLGlassMenu show:menu below:sender trackingButtons:visible];
}

- (void)showSection:(NSMenuItem *)sender {
    if ([self leaveEntry] && [self send:BLSetSection entry:sender.tag value:nil])
        [self.browser.table scrollPoint:NSZeroPoint];
}

- (NSMenu *)libraryFileMenu {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"File"];
    [menu addItemWithTitle:@"New" action:nil keyEquivalent:@""].submenu = [self creationMenuIncludingFolder:NO];
    [self addFolderCommand:menu];
    [menu addItemWithTitle:@"Library" action:nil keyEquivalent:@""].submenu=[self libraryMenuIncludingSelection:NO];
    if (self.browser.selectedFolderPath) [menu addItemWithTitle:@"Open Folder" action:@selector(openSelected:) keyEquivalent:@"o"].target = self;
    else if (self.librarySelection.count) [menu addItemWithTitle:@"Open Document" action:@selector(openSelected:) keyEquivalent:@"o"].target = self;
    NSMenuItem *import = [menu addItemWithTitle:@"Import…" action:@selector(importFiles:) keyEquivalent:@"o"];
    import.target = self;
    import.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    if (self.librarySelection.count || self.section == BLTrashSection) {
        NSMenu *actions = [NSMenu new];
        [self populateEntryMenu:actions];
        if (actions.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
        for (NSMenuItem *item in actions.itemArray) { [actions removeItem:item]; [menu addItem:item]; }
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Export All Files as Markdown…" action:@selector(exportJournal:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"Close Window" action:@selector(closeDocument:) keyEquivalent:@"w"].target = self;
    return menu;
}

- (NSUndoManager *)commandUndoManager {
    NSResponder *focus=NSApp.keyWindow.firstResponder ?: self.window.firstResponder;
    if (self.window.attachedSheet || [focus isKindOfClass:NSTextView.class]) return focus.undoManager;
    if (!self.inEntry) return self.libraryUndo;
    return self.discussionSource.undoManager ?: focus.undoManager;
}
- (void)addSuggestingCommand:(NSMenu *)menu {
    if (!self.inEntry || self.window.attachedSheet || self.trashed || !self.archiveReadable) return;
    [menu addItem:NSMenuItem.separatorItem];
    NSMenuItem *item=[menu addItemWithTitle:@"Suggesting" action:@selector(toggleSuggesting:) keyEquivalent:@""];
    item.target=self.discussionPanel;
    item.state=self.discussionPanel.suggesting;
    item.image=[NSImage imageWithSystemSymbolName:@"pencil.line" accessibilityDescription:nil];
}
- (NSMenu *)standardEditMenu {
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"Edit"];
    NSUndoManager *undo = self.commandUndoManager;
    if (undo) {
        NSMenuItem *item = [edit addItemWithTitle:undo.undoMenuItemTitle action:@selector(undo) keyEquivalent:@"z"];
        item.target = undo;
        item.enabled = undo.canUndo;
        item = [edit addItemWithTitle:undo.redoMenuItemTitle action:@selector(redo) keyEquivalent:@"z"];
        item.target = undo;
        item.enabled = undo.canRedo;
        item.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
        [edit addItem:NSMenuItem.separatorItem];
    }
    [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    if (!self.window.attachedSheet) {
        [edit addItem:NSMenuItem.separatorItem];
        [edit addItemWithTitle:self.inEntry ? @"Find…" : @"Search Files…" action:@selector(find:) keyEquivalent:@"f"].target = self;
    }
    [self addSuggestingCommand:edit];
    return edit;
}

- (NSMenu *)menuBarCommands:(NSString *)title {
    if (NSApp.keyWindow && [self.referenceWindows containsObject:NSApp.keyWindow] &&
        ![title isEqual:@"Window"] && ![title isEqual:@"Help"]) {
        NSMenu *safe=[[NSMenu alloc]initWithTitle:title];
        if ([title isEqual:@"File"])
            [safe addItemWithTitle:@"Close reference" action:@selector(performClose:) keyEquivalent:@"w"].target=NSApp.keyWindow;
        else if ([title isEqual:@"Edit"]) {
            [safe addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
            [safe addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
        }
        return safe;
    }
    if ([title isEqual:@"File"]) {
        NSMenu *file = self.inEntry ? self.fileMenu : self.libraryFileMenu;
        NSMenuItem *quit = [file itemWithTitle:@"Quit breathless"];
        if (quit) [file removeItem:quit];
        NSMenuItem *import = [file itemWithTitle:@"Import…"];
        import.keyEquivalent = @"o";
        import.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
        return file;
    }
    if ([title isEqual:@"Edit"] && (!self.inEntry || self.isTeX || (self.isBook ? ![self.window.firstResponder isKindOfClass:BLWritingView.class] : self.window.firstResponder != self.writing) ||
        self.window.attachedSheet)) return self.standardEditMenu;
    if (self.inEntry) {
        NSMenu *shared = [self commandsForName:title];
        if (shared) {
            if ([title isEqual:@"Compiler"]) [shared itemAtIndex:0].keyEquivalent = @"\r";
            if (self.isTeX && [title isEqual:@"View"]) {
                [shared addItem:NSMenuItem.separatorItem];
                [self addFullScreen:shared];
            }
            return shared;
        }
    }
    NSMenu *menu = [[NSMenu alloc] initWithTitle:title];
    if ([title isEqual:@"View"]) {
        NSArray *labels = @[@"All Files",@"Favorites",@"Documents",@"LaTeX",@"Manuscripts",@"Trash"];
        NSInteger sections[] = {BLJournalSection,BLFavoritesSection,BLDocumentsSection,BLLatexSection,BLManuscriptsSection,BLTrashSection};
        for (NSUInteger i=0;i<labels.count;i++) {
            NSMenuItem *item = [menu addItemWithTitle:labels[i] action:@selector(showSection:) keyEquivalent:@""];
            item.target = self;
            item.tag = sections[i];
            item.state = self.section == sections[i] ? NSControlStateValueOn : NSControlStateValueOff;
        }
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Workspace" action:nil keyEquivalent:@""].submenu=self.workspaceMenu;
        [self addFullScreen:menu];
    } else if ([title isEqual:@"Window"]) {
        [menu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"].target = self.window;
        [menu addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""].target = self.window;
        [menu addItem:NSMenuItem.separatorItem];
        [menu addItemWithTitle:@"Bring All to Front" action:@selector(arrangeInFront:) keyEquivalent:@""].target = NSApp;
        [self listWindowFiles:menu];
    } else if ([title isEqual:@"Help"]) {
        [menu addItemWithTitle:@"Keyboard Shortcuts…" action:@selector(showShortcuts:) keyEquivalent:self.inEntry && self.isTeX ? @"" : @"/"].target = self;
    }
    return menu;
}

- (void)addFullScreen:(NSMenu *)menu {
    BOOL full = (self.window.styleMask & NSWindowStyleMaskFullScreen) != 0;
    NSMenuItem *item = [menu addItemWithTitle:full ? @"Exit Full Screen" : @"Enter Full Screen" action:@selector(toggleFullScreen:) keyEquivalent:@"f"];
    item.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagCommand;
    item.target = self.window;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    // Refresh checkmarks, selection-dependent commands and Undo without
    // changing the system menu bar's identity while the user is tracking it.
    NSMenu *commands = [self menuBarCommands:menu.title];
    [menu removeAllItems];
    menu.autoenablesItems = commands.autoenablesItems;
    BOOL modal = self.window.attachedSheet && ![menu.title isEqual:@"Edit"] && ![menu.title isEqual:@"Window"];
    if (modal) menu.autoenablesItems = NO;
    for (NSMenuItem *item in commands.itemArray) {
        [commands removeItem:item];
        if (modal) item.enabled = NO;
        [menu addItem:item];
    }
}

- (void)menuWillOpen:(NSMenu *)menu { (void)menu; [BLGlassMenu close]; }

- (void)installMainMenu {
    NSString *mode = !self.inEntry ? @"Library" : self.isBook ? @"Manuscript" : self.isTeX ? @"LaTeX" : @"Document";
    if ([self.mainMenuMode isEqual:mode]) return;
    self.mainMenuMode = mode;
    NSMenu *bar = [[NSMenu alloc] initWithTitle:@"Main"];
    NSMenu *app = [[NSMenu alloc] initWithTitle:@"breathless"];
    [bar addItemWithTitle:@"breathless" action:nil keyEquivalent:@""].submenu = app;
    [app addItemWithTitle:@"About breathless" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""].target = NSApp;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","].target=self;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Hide breathless" action:@selector(hide:) keyEquivalent:@"h"].target = NSApp;
    NSMenuItem *others = [app addItemWithTitle:@"Hide Others" action:@selector(hideOtherApplications:) keyEquivalent:@"h"];
    others.keyEquivalentModifierMask = NSEventModifierFlagOption|NSEventModifierFlagCommand;
    others.target = NSApp;
    [app addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""].target = NSApp;
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Quit breathless" action:@selector(terminate:) keyEquivalent:@"q"].target = NSApp;
    NSMutableArray *names = [@[@"File",@"Edit",@"View"] mutableCopy];
    if (self.inEntry) [names addObjectsFromArray:self.isBook ? @[@"Insert",@"Format",@"Project"] : self.isTeX ? @[@"Project",@"Compiler"] : @[@"Insert",@"Format",@"Tools"]];
    [names addObjectsFromArray:@[@"Window",@"Help"]];
    for (NSString *name in names) {
        NSMenu *menu = [[NSMenu alloc] initWithTitle:name];
        [bar addItemWithTitle:name action:nil keyEquivalent:@""].submenu = menu;
        [self menuNeedsUpdate:menu];
        menu.delegate = self;
    }
    NSApp.mainMenu = bar;
}

#pragma mark - Document magnification

- (void)fitPageZoom {
    if (self.explicitZoom || self.updatingZoom || self.kind != BLDocument || self.editor.hidden) return;
    CGFloat width = self.writing.paperSize.width;
    CGFloat viewport = NSWidth(self.writingScroll.contentView.frame);
    if (viewport < 1) return;
    CGFloat scale = width ? MIN(screenScale,viewport/(width+32)) : screenScale;
    if (width && self.writing.documentRulersVisible) {
        CGFloat gutter=NSWidth(self.writingScroll.verticalRulerView.frame);
        scale=MAX(self.writingScroll.minMagnification,MIN(scale,(viewport-2*gutter-4)/width));
    }
    if (fabs(scale - self.writingScroll.magnification) < 0.0001) return;
    self.updatingZoom = YES;
    [self applyZoom:scale];
    self.updatingZoom = NO;
}

- (void)adjustZoom:(CGFloat)step { [self setZoom:self.writingScroll.magnification/screenScale+step]; }
- (void)setZoom:(CGFloat)factor {
    self.explicitZoom = YES;
    [self applyZoom:factor*screenScale];
}

- (void)applyZoom:(CGFloat)factor {
    if (self.editor.hidden || self.kind != BLDocument) return;
    BLDocumentScrollView *scroll = self.writingScroll;
    factor = MAX(scroll.minMagnification, MIN(scroll.maxMagnification, factor));
    NSRect visible = scroll.documentVisibleRect;
    BOOL atTop = NSMinY(visible) <= 1;
    NSUInteger anchor = [self.writing characterIndexForInsertionAtPoint:NSMakePoint(self.writing.textContainerOrigin.x + 2, NSMinY(visible) + 2)];
    [scroll setMagnification:factor centeredAtPoint:visible.origin];
    [scroll fitDocument];
    NSPoint point = NSMakePoint(MAX(0,(NSWidth(self.writing.frame)-NSWidth(scroll.contentView.bounds))/2), -scroll.contentView.contentInsets.top);
    if (!atTop && anchor < self.writing.string.length) {
        NSLayoutManager *layout = self.writing.layoutManager;
        NSUInteger glyph = [layout glyphIndexForCharacterAtIndex:anchor];
        NSRect line = [layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
        point.y = NSMinY(line) + self.writing.textContainerOrigin.y;
    }
    [self.writing scrollPoint:point];
    self.formatBar.zoomPercent = factor / screenScale * 100;
    [self.formatBar refresh];
    [self.writing syncCaret];
}

#import "docfind.inc"

- (void)buildEditor:(NSView *)parent {
    self.editor = [[BLWorkspaceView alloc] init];
    add(parent, self.editor);
    pin(self.editor, parent, 0);

    self.writingScroll = [[BLDocumentScrollView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)];
    self.writingScroll.drawsBackground = NO;
    self.writingScroll.hasVerticalScroller = YES;
    self.writingScroll.autohidesScrollers = YES;
    self.writingScroll.hasHorizontalScroller = YES;
    self.writingScroll.minMagnification = 0.5;
    self.writingScroll.maxMagnification = 3;
    self.writingScroll.scrollerStyle = NSScrollerStyleOverlay;
    self.writingScroll.findBarPosition = NSScrollViewFindBarPositionAboveContent;
    [self.editor addSubview:self.writingScroll];
    self.writing = [[BLWritingView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)];
    self.writing.entryUndoManager = [[NSUndoManager alloc] init];
    self.writing.allowsUndo = YES;
    self.writing.richText = YES;
    self.writing.importsGraphics = YES;
    self.writing.usesFindBar = NO;
    self.writing.usesFontPanel = NO;
    self.writing.usesAdaptiveColorMappingForDarkAppearance = NO;
    self.writing.drawsBackground = NO;
    self.writing.continuousSpellCheckingEnabled = YES;
    self.writing.automaticQuoteSubstitutionEnabled = NO;
    self.writing.automaticDashSubstitutionEnabled = NO;
    self.writing.verticallyResizable = YES;
    self.writing.horizontallyResizable = YES;
    self.writing.autoresizingMask = NSViewNotSizable;
    self.writing.minSize = NSZeroSize;
    self.writing.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    // Use TextKit's layout manager and attachment cells for inline image reflow.
    (void)self.writing.layoutManager;
    self.writing.textContainer.containerSize = NSMakeSize(600, CGFLOAT_MAX);
    self.writing.textContainer.widthTracksTextView = YES;
    self.writing.textContainer.lineFragmentPadding = 0;
    self.writing.textContainerInset = NSMakeSize(24, 41);
    [self.writing setAccessibilityLabel:@"Document body"];
    self.writingScroll.documentView = self.writing;
    self.writing.documentRulersVisible = YES;
    self.writingScroll.magnification = screenScale;
    [self.writingScroll fitDocument];
    self.writing.delegate = self;

    [self buildFindBar];
    self.counter = [BLDocumentCounter new];
    self.counter.writing = self.writing;
    self.outline = [[BLDocumentOutline alloc] initWithWriting:self.writing];
    self.outline.closeButton.target = self;
    self.outline.closeButton.action = @selector(toggleNavigation:);
    [self.editor addSubview:self.outline];
    self.formatBar = [[BLFormatBar alloc] initWithEditor:self.writing];
    self.formatBar.zoomPercent = 100;
    self.tex = [[BLTeXEditor alloc] initWithFrame:NSMakeRect(0,0,850,500)];
    self.tex.hidden = YES;
    self.book = [[BLManuscriptEditor alloc] initWithFrame:NSMakeRect(0,0,1150,720)];
    self.book.hidden = YES;
    for (NSView *v in @[self.book,self.counter,self.formatBar,self.tex]) {
        [self.editor addSubview:v];
    }
    __weak BLController *controller = self;
    self.editor.arrange = ^{ [controller updateLayout]; };
    self.formatBar.fileCommands = ^NSMenu *{ return [controller fileMenu]; };
    self.writing.previewSections = ^{ [controller previewSectionLayout]; };
    self.formatBar.runAction = ^(NSString *action) { [controller ribbonAction:action]; };
    self.writingScroll.pointerZoom = ^(NSPoint location,CGFloat factor) {
        [controller zoomAroundPoint:location factor:factor];
    };
    self.tex.snapshotWriter=^(NSData *bytes,NSURL *url) { [controller writeLibrarySnapshot:bytes toURL:url package:NO]; };
    self.book.fileCommands = self.formatBar.fileCommands;
    self.book.globalAction = self.formatBar.runAction;
    [self initializeDiscussions];
    self.book.searchContextChanged = ^(BOOL sectionChanged) {
        if (sectionChanged && controller.isBook && !controller.rendering) {
            controller.book.activeWriting.reorderText=controller.writing.reorderText;
            controller.fixedSearchRange=nil;
            [controller.discussionPanel observeSource:controller.discussionSource];
        }
        if (!controller.isBook || controller.findView.hidden || controller.rendering) return;
        if (!sectionChanged) { [controller updateDocumentMatchLabel]; return; }
        if (!controller.book.activeWriting) {
            controller.findView.hidden=YES;
            [controller updateLayout];
        }
        [controller refreshDocumentSearch];
    };
    self.book.changed = ^{
        if (!controller || controller.rendering || !controller.isBook || controller.trashed) return;
        controller.pendingRichText = YES;
        [controller refreshDocumentSearch];
        if ([controller send:BLWriteBody entry:controller.editingID value:controller.book.searchableText]) [controller scheduleSave];
    };
    self.tex.changed = ^{
        if (!controller || controller.rendering || !controller.isTeX || controller.trashed) return;
        controller.pendingRichText = YES;
        if ([controller send:BLWriteBody entry:controller.editingID value:controller.tex.mainSource]) [controller scheduleSave];
    };
}

- (void)buildWindow {
    self.rows = [[NSMutableArray alloc] init];
    self.fullDate = [[NSDateFormatter alloc] init];
    self.fullDate.dateStyle = NSDateFormatterFullStyle;
    self.shortDate = [[NSDateFormatter alloc] init];
    self.shortDate.dateStyle = NSDateFormatterMediumStyle;
    self.dateKey = [[NSDateFormatter alloc] init];
    self.dateKey.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    self.dateKey.calendar = [NSCalendar calendarWithIdentifier:NSCalendarIdentifierGregorian];
    self.dateKey.timeZone = [NSTimeZone timeZoneForSecondsFromGMT:0];
    self.dateKey.dateFormat = @"yyyy-MM-dd";
    for (NSDateFormatter *formatter in @[self.fullDate, self.shortDate]) {
        formatter.timeZone = self.dateKey.timeZone;
    }

    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
        NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView;
    NSSize available = NSScreen.mainScreen.visibleFrame.size;
    NSRect frame = NSMakeRect(0, 0, 1160, 760);
    if (available.width > 0 && available.height > 0) {
        frame.size.width = MAX(360, MIN(frame.size.width, available.width));
        frame.size.height = MAX(340, MIN(frame.size.height, available.height - 34));
    }
    self.window = [[BLCommandWindow alloc] initWithContentRect:frame styleMask:style backing:NSBackingStoreBuffered defer:NO];
    self.window.title = @"breathless";
    self.window.titleVisibility = NSWindowTitleHidden;
    self.window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
    // There is no NSWindow toolbar. An empty unified toolbar can be
    // promoted to an opaque floating surface in a full-screen Space and
    // cover the real controls drawn by BLWindowStrip.
    self.window.titlebarAppearsTransparent = YES;
    self.window.backgroundColor = pageColor();
    self.window.contentMinSize = NSMakeSize(360, 340);
    self.window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    self.window.releasedWhenClosed = NO;
    self.window.tabbingMode = NSWindowTabbingModeDisallowed;

    NSView *canvas = fillView(pageColor());
    self.window.contentView = canvas;
    self.workspace = [[NSView alloc] init];
    add(canvas, self.workspace);
    self.windowBar = [BLWindowStrip new];
    self.windowBar.wantsLayer=YES;
    add(canvas,self.windowBar);
    self.barHeight = [self.windowBar.heightAnchor constraintEqualToConstant:40];
    NSLayoutGuide *safe = canvas.safeAreaLayoutGuide;
    self.stripTop=[self.windowBar.topAnchor constraintEqualToAnchor:canvas.topAnchor];
    self.stripSafeTop=[self.windowBar.topAnchor constraintEqualToAnchor:safe.topAnchor];
    [NSLayoutConstraint activateConstraints:@[
        self.stripTop,
        [self.windowBar.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [self.windowBar.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
        self.barHeight,
        [self.workspace.topAnchor constraintEqualToAnchor:self.windowBar.bottomAnchor],
        [self.workspace.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor],
        [self.workspace.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
        [self.workspace.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
    ]];
    self.browser = [[BLBrowser alloc] initWithTarget:self];
    [self initializeLibrary];
    add(self.workspace,self.browser);
    pin(self.browser,self.workspace,0);
    [self buildEditor:self.workspace];
    [self buildWindowBar];
    [self setupSessionTools];
    [self rescaleChrome];
    self.window.acceptsMouseMovedEvents = YES;
    self.window.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    self.window.delegate = self;
    __weak BLController *controller = self;
    self.window.shortcut = ^BOOL(NSEvent *event) { return [controller handleShortcut:event]; };
    [self updateLayout];
    breathless_ready(self.context, (__bridge void *)self);
    [self setWritingScreen:NO];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    if ([self libraryRequiresLogin]) {
        [NSRunningApplication.currentApplication activateWithOptions:0];
        [self requestLibraryLogin:@"open your breathless library" completion:^(BOOL ok,NSError *error){
            if (ok) [self finishLibraryLaunch];
            else {
                if (error.code!=LAErrorUserCancel && error.code!=LAErrorAppCancel && error.code!=LAErrorSystemCancel) {
                    NSString *message=[NSString stringWithFormat:@"%@\n\nSign in to this Mac and reopen breathless. If needed, use your Mac account recovery options.",error.localizedDescription ?: @"Authentication is unavailable."];
                    NSData *bytes=[message dataUsingEncoding:NSUTF8StringEncoding];
                    bl_startup_error((BLText){bytes.bytes,bytes.length});
                }
                [NSApp terminate:nil];
            }
        }];
        return;
    }
    [self finishLibraryLaunch];
}

- (void)finishLibraryLaunch {
    [self buildWindow];
    if (!self.pendingURLs.count && [self.libraryPreferences[@"resume"] boolValue]) {
        uint64_t last=[self.libraryPreferences[@"lastFile"] unsignedLongLongValue];
        if (last) [self openEntry:last];
    }
    [self openPendingFiles];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
    [NSRunningApplication.currentApplication activateWithOptions:0];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    if (![self closeLibraryPlanning]) return NO;
    if (!self.window) return YES;
    [self.saveTimer invalidate];
    [self.tex stop];
    if (![self send:BLSave entry:0 value:nil]) return NO;
    if (self.quietWriting) [self focusWorkspace:nil];
    self.libraryPreferences[@"lastFile"]=@(self.inEntry && !self.trashed ? self.editingID : 0);
    [self rememberWorkspace]; [self saveLibraryPreferences]; [self stopSpeech];
    if (self.inEntry && self.isBook) [self.book backupOnClose:self.editingID];
    [self.tex closePreviews];
    [self stopSessionTools];
    for (NSWindow *reference in self.referenceWindows.copy) [reference close];
    return YES;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    (void)sender;
    if (self.pendingLibraryExports) { self.terminateAfterExports=YES;return NSTerminateLater; }
    return [self windowShouldClose:self.window] ? NSTerminateNow : NSTerminateCancel;
}

- (void)updateFilters:(BLSection)section date:(NSString *)date tag:(NSString *)tag tags:(NSString *)tags {
    self.section = section;
    self.dateFilter = date;
    (void)tag;
    id folders=tags.length ? [NSJSONSerialization JSONObjectWithData:[tags dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL] : nil;
    self.browser.folderPaths=[folders isKindOfClass:NSArray.class] ? folders : @[];
}

- (void)finishList:(uint64_t)selected hasEntries:(BOOL)hasEntries {
    NSArray *visible=[self libraryVisibleRows];
    if ([self.browser receivePreview:visible]) return;
    if (self.section==BLJournalSection && !self.dateFilter.length && !self.browser.special.length && !self.browser.currentSearch.length) {
        NSString *path=self.browser.folderPath ?: @"";
        visible=[visible filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(BLListEntry *file,NSDictionary *bindings) {
            (void)bindings;
            return [(file.folder ?: @"") isEqual:path] || [file.organization[@"aliases"] containsObject:path];
        }]];
    }
    NSMutableArray *filters = [NSMutableArray array];
    NSDate *day = [self.dateKey dateFromString:self.dateFilter];
    if (day) [filters addObject:[self.shortDate stringFromDate:day]];
    self.hasEntries = hasEntries;
    self.browser.rows = visible;
    [self.browser reloadSection:self.section filter:[filters componentsJoinedByString:@"  ·  "]
                       selected:selected hasEntries:hasEntries];
    [self updateLibraryChips];
}

- (void)scheduleSave {
    [self.saveTimer invalidate];
    __weak BLController *controller = self;
    self.saveTimer = [NSTimer timerWithTimeInterval:0.4 repeats:NO block:^(NSTimer *timer) {
        (void)timer;
        [controller send:BLFlush entry:0 value:nil];
    }];
    [[NSRunLoop mainRunLoop] addTimer:self.saveTimer forMode:NSRunLoopCommonModes];
}

- (void)recordTitleChangeFrom:(NSString *)before to:(NSString *)after {
    if (!self.inEntry || self.rendering || !before || !after || [before isEqual:after]) return;
    uint64_t entry=self.editingID;
    NSUndoManager *manager=self.discussionSource.undoManager;
    [self.discussionSource breakUndoCoalescing];
    [manager registerUndoWithTarget:self handler:^(BLController *owner) {
        if (!owner.inEntry || owner.editingID!=entry || ![owner.titleField.stringValue isEqual:after]) return;
        if (![owner send:BLWriteTitle entry:entry value:before]) return;
        [owner recordTitleChangeFrom:after to:before];
        owner.titleField.stringValue=before;
        owner.window.title=owner.displayName;
        if (owner.isBook) owner.book.projectTitle=owner.displayName;
        if (owner.isTeX) owner.tex.projectName=owner.exportName;
        [owner scheduleSave];
        [owner updateWindowBar];
    }];
    [manager setActionName:@"Rename File"];
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
    if (notification.object==self.titleField) {
        [self recordTitleChangeFrom:self.titleField.beforeRename to:self.titleField.stringValue];
        self.titleField.beforeRename=nil;
    }
}
- (void)controlTextDidChange:(NSNotification *)notification {
    if (self.rendering) return;
    if (notification.object == self.findField) { [self refreshDocumentSearch]; return; }
    if (notification.object == self.titleField) {
        self.window.title = self.displayName;
        if (self.isBook) self.book.projectTitle = self.displayName;
        if (self.isTeX) self.tex.projectName = self.exportName;
        if ([self send:BLWriteTitle entry:self.editingID value:self.titleField.stringValue]) [self scheduleSave];
    }
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)command {
    (void)textView;
    if ((control == self.findField || control == self.replaceField) && [self handleSearchCommand:command inField:control]) return YES;
    if ((control == self.findField || control == self.replaceField) && command == @selector(cancelOperation:)) {
        [self closeFind:nil]; return YES;
    }
    if (control == self.titleField && (command == @selector(insertNewline:) || command == @selector(cancelOperation:))) {
        if (command == @selector(cancelOperation:)) {
            self.titleField.stringValue = self.titleField.beforeRename ?: @"";
            self.window.title = self.displayName;
            if (self.isBook) self.book.projectTitle = self.displayName;
            if (self.isTeX) self.tex.projectName = self.exportName;
            [self send:BLWriteTitle entry:self.editingID value:self.titleField.stringValue];
            [self scheduleSave];
        }
        if (self.isBook) { [self.book focusEditor]; return YES; }
        if (self.isTeX) { [self.tex focusSource]; return YES; }
        [self.window makeFirstResponder:self.writing];
        [self.writing scrollRangeToVisible:self.writing.selectedRange];
        return YES;
    }
    return NO;
}

- (void)textDidChange:(NSNotification *)notification {
    (void)notification;
    if (self.rendering || notification.object != self.writing || !self.writing.editable) return;
    self.pendingRichText = YES;
    self.writing.needsDisplay = YES;
    [self refreshDocumentSearch];
    [self fitPageZoom];
    [self.formatBar refresh];
    if ([self send:BLWriteBody entry:self.editingID value:self.writing.string]) {
        [self scheduleSave];
    }
}

- (void)showEditor:(uint64_t)entryID date:(NSString *)date title:(NSString *)title body:(NSString *)body
           archive:(NSString *)archive tags:(NSString *)tags favorite:(BOOL)favorite trashed:(BOOL)trashed kind:(BLFileKind)kind {
    self.rendering = YES;
    BOOL switched=entryID != self.editingID || self.restoring;
    if (switched) {
        // Rust can present another file synchronously, without crossing the library.
        if (self.editingID!=entryID && self.inEntry) {
            [self rememberWorkspace];
            self.presentedEntry=0;
            [self setDiscussionVisible:NO];
        }
        [self endProof]; [self closeLens];
        self.outline.filter.stringValue=@"";
        self.outline.hidden=YES;
        [self.discussionPanel observeSource:nil];
        [self.saveTimer invalidate];
        [self.window endEditingFor:self.titleField];
        [self.window.undoManager removeAllActions];
        [self.writing.entryUndoManager removeAllActions];
        self.titleField.stringValue = title;
        [self.tex stop];
        [self.book leave];
        self.findView.hidden = YES;
        [self refreshDocumentSearch];
        self.kind = kind;
        self.explicitZoom = NO;
        self.titleField.placeholderString = self.isBook ? @"Untitled manuscript" : self.isTeX ? @"Untitled project" : @"Untitled document";
        if (self.isBook) self.archiveReadable = [self.book loadProject:archive body:body];
        else if (self.isTeX) {
            [self.tex loadProject:archive body:body];
            self.archiveReadable = self.tex.projectReadable;
        } else self.archiveReadable = [self.writing loadBody:body archive:archive];
        self.pendingRichText = NO;
    } else if (![self.titleField.stringValue isEqualToString:title]) {
        [self.window endEditingFor:self.titleField];
        self.titleField.stringValue = title;
    }
    self.editingID = entryID;
    if (switched) [self refreshScrivenerLink];
    self.entryDate = date;
    (void)tags;
    self.favorite = favorite;
    self.trashed = trashed;
    BOOL locked=trashed || self.libraryArchived;
    self.discussionPanel.readOnly=locked || !self.archiveReadable || !entryID;
    if (switched) [self loadDiscussions];
    else if (!self.discussionPanel.hidden) [self.discussionPanel refresh];
    self.titleField.canRename = entryID && !locked;
    self.tex.readOnly = locked || (self.isTeX && !self.archiveReadable);
    if (self.isBook) self.book.readOnly = locked || !self.archiveReadable;
    self.writing.editable = entryID && !locked && self.archiveReadable && kind == BLDocument;
    self.writing.selectable = YES;
    NSString *favoriteLabel = favorite ? @"Remove from Favorites" : @"Add to Favorites";
    self.favoriteButton.image = [NSImage imageWithSystemSymbolName:favorite ? @"star.fill" : @"star" accessibilityDescription:nil];
    self.favoriteButton.toolTip = favoriteLabel;
    [self.favoriteButton setAccessibilityLabel:favoriteLabel];

    self.editor.hidden = !self.inEntry || !entryID;
    if (self.inEntry) self.window.title = self.displayName;
    if (self.isBook) self.book.projectTitle = self.displayName;
    if (self.isTeX) self.tex.projectName = self.exportName;
    [self updateLayout];
    [self.formatBar refresh];
    self.rendering = NO;
}

- (void)updateStatus:(BLStatus)status words:(size_t)words detail:(NSString *)detail {
    (void)words;
    if (status==BLSaved && self.saveWasPending) [self feedback:@"saveChime"];
    self.saveWasPending=status==BLSaving;
    if (self.kind == BLDocument) [self.counter refresh];
    self.saveLabel.stringValue = status == BLSaved ? @"Saved locally" : status == BLSaving ? @"Saving…" : @"Save failed";
    self.saveLabel.textColor = status == BLSaveFailed ? BLRGB(0xE7000B) : muted();
    self.saveLabel.toolTip = detail.length ? detail : nil;
    if (status==BLSaved && self.scrivLink && self.isBook) {
        self.saveLabel.stringValue=@"Local draft";
        self.saveLabel.toolTip=@"Edits save in breathless. Press ⌘S to update the Scrivener project.";
    }
    NSString *symbol = status == BLSaved ? @"checkmark.circle" : status == BLSaving ? @"clock" : @"exclamationmark.circle";
    if (self.editingID && !self.archiveReadable) {
        self.saveLabel.stringValue = self.isTeX ? @"Read only · Couldn’t load project" : @"Read only · Couldn’t load formatting";
        self.saveLabel.toolTip = self.isTeX ? @"The original project was preserved. Only the main source is visible." : @"The original rich text was preserved. The plain text is shown here.";
        symbol = @"exclamationmark.circle";
    } else if (self.trashed) {
        self.saveLabel.stringValue = @"In Trash";
        symbol = @"trash";
    }
    self.saveLabel.toolTip=[self librarySaveHint:status detail:self.saveLabel.toolTip];
    self.saveIcon.image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil];
    self.saveIcon.contentTintColor = status == BLSaved && !self.trashed && self.archiveReadable ? BLRGB(0x39816B) : self.saveLabel.textColor;
    self.saveIcon.toolTip = self.saveLabel.toolTip ?: self.saveLabel.stringValue;
}

@end

void bl_run(void *context) {
    @autoreleasepool {
        NSApplication *app = BLApplication.sharedApplication;
        app.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        if (![[NSBundle.mainBundle.bundlePath pathExtension] isEqual:@"app"]) app.applicationIconImage = BLMark(512,38.4);
        BLController *controller = [[BLController alloc] init];
        controller.context = context;
        app.delegate = controller;
        [app run];
        app.delegate = nil;
    }
}

void bl_startup_error(BLText detail) {
    @autoreleasepool {
        NSApplication *app = BLApplication.sharedApplication;
        app.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSRunningApplication.currentApplication activateWithOptions:0];
        NSAlert *alert = [[NSAlert alloc] init];
        alert.messageText = @"Couldn’t open your library";
        alert.informativeText = BLString(detail);
        [alert addButtonWithTitle:@"Quit"];
        [alert runModal];
    }
}

void bl_present_error(void *ui, BLText detail) { [(__bridge BLController *)ui showError:BLString(detail)]; }

void bl_clear_search(void *ui) {
    BLController *controller = (__bridge BLController *)ui;
    controller.rendering = YES;
    [controller.window endEditingFor:controller.browser.search];
    [controller.browser resetSearch];
    controller.rendering = NO;
}

void bl_focus_title(void *ui) {
    BLController *controller = (__bridge BLController *)ui;
    controller.rendering = YES;
    [controller setWritingScreen:YES];
    controller.rendering = NO;
}

void bl_filters(void *ui, BLSection section, BLText date, BLText tag, BLText tags, BLText counts) {
    (void)counts;
    [(__bridge BLController *)ui updateFilters:section date:BLString(date) tag:BLString(tag) tags:BLString(tags)];
}

void bl_list_begin(void *ui) { [((__bridge BLController *)ui).rows removeAllObjects]; }

void bl_list_add(void *ui, uint64_t entryID, BLText day, BLText title, BLText preview, BLText tags, bool favorite, BLFileKind kind, uint64_t modified, BLText folder, uint64_t pin, uint64_t bytes, uint64_t words, BLText scope, BLText target, BLText metadata) {
    BLController *controller = (__bridge BLController *)ui;
    BLListEntry *row = [[BLListEntry alloc] init];
    row.entryID = entryID;
    row.title = BLString(title);
    row.preview = BLString(preview);
    row.favorite = favorite;
    row.kind = kind;
    row.modified = modified;
    row.folder=BLString(folder); row.pin=pin; row.bytes=bytes; row.words=words;
    row.scope=BLString(scope); row.targetPath=BLString(target);
    (void)tags;
    row.opened=[controller.libraryPreferences[[@"opened-" stringByAppendingString:@(entryID).stringValue]] unsignedLongLongValue];
    row.comments=[controller.libraryPreferences[[@"comments-" stringByAppendingString:@(entryID).stringValue]] unsignedLongLongValue];
    NSDictionary *meta=metadata.len ? [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:metadata.data length:metadata.len] options:0 error:NULL] : nil;
    row.created=[meta[@"created"] unsignedLongLongValue];
    row.organization=meta[@"organization"] ?: @{};
    row.day=BLString(day);
    [controller.rows addObject:row];
}

void bl_list_end(void *ui, uint64_t selected, bool has_entries) {
    [(__bridge BLController *)ui finishList:selected hasEntries:has_entries];
}

void bl_editor(void *ui, uint64_t entryID, BLText date, BLText title, BLText body, BLText rtfd, BLText tags,
               bool favorite, bool trashed, BLFileKind kind, bool archived) {
    BLController *controller = (__bridge BLController *)ui;
    NSString *archive = (entryID != controller.editingID || controller.restoring) ? BLString(rtfd) : @"";
    controller.libraryArchived=archived;
    [controller showEditor:entryID date:BLString(date) title:BLString(title) body:BLString(body)
                   archive:archive tags:BLString(tags) favorite:favorite trashed:trashed kind:kind];
}

void bl_status(void *ui, BLStatus status, size_t words, BLText detail, BLText destination, double verified, uint32_t pending) {
    BLController *controller=(__bridge BLController *)ui;
    controller.librarySavePath=BLString(destination);
    controller.pendingLibraryWrites=pending;
    if (verified!=controller.libraryVerifiedTime) {
        controller.libraryVerifiedTime=verified;
        controller.libraryVerifiedStamp=verified>0 ? [NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:verified]
            dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterMediumStyle] : nil;
    }
    if (status==BLSaved && !pending && !controller.pendingRichText) [controller retireLibraryDraft];
    [controller updateStatus:status words:words detail:BLString(detail)];
}

bool bl_write_export(void *ui, BLText markdown) {
    return [(__bridge BLController *)ui writeExport:BLString(markdown)];
}

void bl_library_result(void *ui, BLText result) {
    ((BLController *)(__bridge id)ui).libraryResponse=BLString(result);
}

void bl_version(void *ui, uint64_t index, uint64_t captured, BLText title, BLText milestone) {
    if (milestone.len) ((BLController *)(__bridge id)ui).history.milestones[@(index)]=BLString(milestone);
    [((__bridge BLController *)ui).history addVersion:index captured:captured title:BLString(title)];
}

void bl_version_content(void *ui, BLText title, BLText date, BLText tags, BLText body, BLText rtfd) {
    BLController *controller = (__bridge BLController *)ui;
    NSDate *day = [controller.dateKey dateFromString:BLString(date)];
    NSString *label = day ? [controller.fullDate stringFromDate:day] : BLString(date);
    [controller.history displayTitle:BLString(title) date:label tags:BLString(tags)
                               body:BLString(body) archive:BLString(rtfd)];
}
