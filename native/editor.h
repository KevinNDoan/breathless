#import <AppKit/AppKit.h>

NSArray *BLInvalidDataCells(NSAttributedString *content);
void BLStoreComments(NSAttributedString *text, NSFileWrapper *package);
void BLRestoreComments(NSMutableAttributedString *text, NSFileWrapper *package);
void BLShowShortcutGuide(NSWindow *parent);
extern NSString *const BLBookmarkAttribute;
void BLEnumerateHeadings(NSTextStorage *text, void (^visit)(NSString *, NSRange, NSInteger, NSUInteger, BOOL *));

@interface BLWritingView : NSTextView
@property (nonatomic, copy) NSString *discussionJSON;
@property (nonatomic,copy) NSDictionary<NSString *,NSString *> *publicationOptions;
- (void)setPublicationValue:(NSString *)value key:(NSString *)key;
@property (nonatomic, copy, readonly) NSString *spellingLanguage;
- (void)ignoreDocumentWord:(NSString *)word;
- (BOOL)spellingExcluded:(NSRange)range;
@property (nonatomic, strong) NSUndoManager *entryUndoManager;
@property (nonatomic, readonly) NSDictionary *bodyAttributes;
@property (nonatomic, readonly) NSDictionary *currentAttributes;
@property (nonatomic, readonly) BOOL hasSelectedImage;
@property (nonatomic, readonly) BOOL inBulletedList;
@property (nonatomic, readonly) BOOL inNumberedList;
@property (nonatomic, readonly) NSString *listStyle;
@property (nonatomic, readonly) BOOL animatingCaret;
@property (nonatomic, copy) void (^showFonts)(void);
@property (nonatomic, copy) void (^formatChanged)(void);
@property (nonatomic, copy) void (^appendTableRow)(void);
@property (nonatomic, copy) void (^moveTableRow)(NSInteger target);
@property (nonatomic,copy) void (^reorderText)(NSArray<NSValue *> *sourceRanges, NSRange destination, void (^apply)(void));
@property (nonatomic, copy) NSMenu *(^contextCommands)(NSUInteger index);
@property (nonatomic, readonly) NSRect selectedImageRect;
@property (class, nonatomic, readonly) NSArray<NSString *> *paperNames;
@property (nonatomic, readonly) NSString *paperName;
@property (nonatomic, readonly) NSSize paperSize;
@property (nonatomic, readonly) NSDictionary *paperAttributes;
@property (nonatomic, readonly) BLWritingView *pageElementEditor;
@property (nonatomic) NSEdgeInsets paperMargins;
- (void)choosePaper:(NSString *)name;
- (NSArray<NSString *> *)headingNumbersWithContents:(NSAttributedString *)contents range:(NSRange)range;
- (void)applyNewDocumentDefaults;
- (NSMenu *)writingTools:(NSString *)group;
- (void)writingCommand:(NSMenuItem *)item;
- (void)fitDocumentToSize:(NSSize)visible;
- (NSView *)printViewWithInfo:(NSPrintInfo *)info;
- (void)syncCaret;
- (void)setImageWidth:(NSInteger)width;
- (void)customImageWidth:(id)sender;
- (BOOL)editingShortcut:(NSEvent *)event;
- (void)pasteSpecial:(id)sender;
- (void)goToLine:(id)sender;
- (void)copyStyle:(id)sender;
- (void)pasteStyle:(id)sender;
- (void)applyScript:(NSInteger)script;
- (void)changeSizeBy:(CGFloat)step;
- (void)changeHangingIndent:(CGFloat)step;
- (BOOL)loadBody:(NSString *)body archive:(NSString *)archive;
- (NSString *)encodedDocument:(NSError **)error;
- (NSFileWrapper *)exportDocumentWithTitle:(NSString *)title date:(NSString *)date error:(NSError **)error;
- (void)changeFamily:(NSString *)family;
- (void)changePointSize:(CGFloat)size;
- (void)applyStyle:(NSInteger)style;
- (void)toggleBold:(id)sender;
- (void)toggleItalic:(id)sender;
- (void)toggleUnderline:(id)sender;
- (void)toggleStrike:(id)sender;
- (void)clearStyle:(id)sender;
- (void)applyColor:(NSColor *)color highlight:(BOOL)highlight;
- (void)setParagraphAlignment:(NSTextAlignment)alignment;
- (NSRange)rowGroupAt:(NSUInteger)index;
- (CGFloat)unbrokenTableHeight:(NSRange)range;
- (NSTextTableBlock *)tableCellAt:(NSUInteger)index;
- (void)adjustIndent:(CGFloat)delta;
- (void)setLineSpacingFactor:(CGFloat)factor;
- (void)toggleList:(BOOL)numbered;
- (void)applyListStyle:(NSString *)style;
- (void)toggleChecklist:(BOOL)mark;
- (void)numberListFrom:(NSUInteger)start;
- (NSString *)textWithoutListMarkersInRange:(NSRange)range;
- (void)editLink:(id)sender;
- (void)removeLink:(id)sender;
- (void)chooseImage:(id)sender;
- (BOOL)insertImage:(NSImage *)image;
- (BOOL)insertEquation:(NSData *)pdf source:(NSString *)source;
- (NSMenu *)imageMenu;
@property (nonatomic,copy) void (^previewSections)(void);
- (NSMenu *)typeMenu;
- (NSMenu *)paperTools;
- (NSMenu *)figureTools;
- (NSMenu *)formTools;
- (NSMenu *)sectionLayoutMenu;
- (NSData *)sectionPDF;
- (NSData *)proofPDF;
- (BOOL)usesSectionLayout;
- (void)selectImageAtIndex:(NSUInteger)index;
@end

@interface BLWritingView (Footnotes)
- (void)insertFootnote:(id)sender;
- (void)showFootnotes:(id)sender;
- (NSMenu *)noteActions;
- (BOOL)putFootnote:(NSString *)note range:(NSRange)range;
- (void)refreshFootnoteNumbers;
- (NSArray<NSDictionary *> *)linkedFootnotes;
- (NSAttributedString *)flowingNotesForText:(NSAttributedString *)text;
@end

@interface BLWritingView (RunningPages)
@property (nonatomic, readonly) BOOL supportsPageElements;
@property (nonatomic, readonly) NSMenu *pageElementsMenu;
@property (nonatomic, readonly) NSMenu *pageNumberMenu;
- (void)editPageElement:(BOOL)footer page:(NSUInteger)page;
- (void)endPageElementEditing;
- (NSString *)pageDiscussionScope;
- (BOOL)openPageDiscussionScope:(NSString *)scope;
@end

@interface BLWritingView (DocumentRulers)
@property (nonatomic) BOOL documentRulersVisible;
- (NSMenu *)measurementMenu;
@end

void BLEditEquation(BLWritingView *editor);

@interface BLFormatBar : NSView
@property (nonatomic, copy) NSMenu *(^fileCommands)(void);
@property (nonatomic, copy) void (^runAction)(NSString *name);
@property (nonatomic) BOOL collapsed;
@property (nonatomic) CGFloat zoomPercent;
- (NSArray<NSMenu *> *)documentMenus;
- (NSMenu *)exampleMenu;
- (BOOL)inspectTool:(NSView *)tool;
- (NSMenu *)documentMenuNamed:(NSString *)name;
- (void)run:(NSString *)key;
- (BOOL)followDocumentLink:(id)link;
- (void)showFonts:(id)sender;
- (void)addComment:(id)sender;
- (void)showToolFinder:(id)sender;
- (instancetype)initWithEditor:(BLWritingView *)editor;
- (void)refresh;
- (NSMenu *)formatMenu;
- (NSMenu *)insertMenu;
- (NSMenu *)contextMenu:(NSMenu *)menu atIndex:(NSUInteger)index;
@end
