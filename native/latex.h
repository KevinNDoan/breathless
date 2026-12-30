#import <AppKit/AppKit.h>

@class BLDiscussionPanel;
@interface BLTeXEditor : NSView
@property (nonatomic) BOOL hideProgress;
@property (nonatomic,copy) void (^failureSignal)(void);
@property (nonatomic, copy) void (^changed)(void);
@property (nonatomic,copy) void (^snapshotWriter)(NSData *,NSURL *);
@property (nonatomic,copy) NSString *projectName;
- (NSArray<NSDictionary *> *)reviewDiagnostics;
- (void)openReviewDiagnostic:(NSDictionary *)row;
- (NSData *)renderedPDF;
- (BOOL)currentPrintPDF;
- (NSData *)currentExportPDF;
- (void)openPath:(NSString *)path;
@property (nonatomic, readonly) NSTextView *source;
// Review discussions live beside the project, never in a compiler input.
@property (nonatomic, weak) BLDiscussionPanel *reviewPanel;
@property (nonatomic, copy) NSString *discussionJSON;
@property (nonatomic, copy) NSString *scholarJSON;
@property (nonatomic, copy) void (^discussionAction)(NSString *action);
@property (nonatomic, copy) void (^discussionScopeChanged)(NSString *oldPath, NSString *newPath);
@property (nonatomic, readonly) NSString *discussionPath;
- (BOOL)openDiscussionPath:(NSString *)path;
@property (nonatomic) BOOL readOnly;
+ (NSString *)starterSource;
+ (NSString *)projectForURL:(NSURL *)url error:(NSError **)error;
+ (NSString *)mainSourceForProject:(NSString *)serialized;
- (void)loadProject:(NSString *)serialized body:(NSString *)body;
- (NSString *)serializedProject;
- (NSString *)mainSource;
- (BOOL)projectReadable;
- (void)openProject;
- (void)chooseSourceFromHistory:(NSString *)archive panel:(NSWindow *)panel done:(dispatch_block_t)done;
- (void)focusSource;
- (BOOL)navigationPaneVisible;
- (NSDictionary *)workspaceState;
- (void)restoreWorkspace:(NSDictionary *)state;
- (NSImage *)libraryThumbnail;
- (NSImage *)reviewImageForPage:(NSUInteger)page;
- (void)closePreviews;
- (NSArray<NSString *> *)sourceOrder;
- (NSDictionary<NSString *,NSString *> *)reviewSources;
- (void)cyclePane:(BOOL)reverse;
- (void)toggleFocusLayout:(BOOL)focus;
- (void)compile:(id)sender;
- (void)stop;
- (void)exportPDF:(id)sender;
- (void)exportProject:(id)sender;
- (void)exportZIP:(id)sender;
- (void)importProject:(id)sender;
- (void)find:(BOOL)replace;
- (BOOL)handleShortcut:(NSEvent *)event;
- (NSMenu *)projectMenu;
- (NSMenu *)compilerMenu;
- (NSMenu *)layoutMenu;
- (void)showProjectMenu:(NSView *)sender;
- (void)showCompilerMenu:(NSView *)sender;
@end
