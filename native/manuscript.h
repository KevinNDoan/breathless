#import <AppKit/AppKit.h>

@class BLBinder, BLWritingView;
@interface BLManuscriptEditor : NSView
@property (nonatomic) BOOL hideProgress;
@property (nonatomic,copy) void (^changed)(void);
@property (nonatomic,copy) void (^globalAction)(NSString *name);
@property (nonatomic,copy) NSMenu *(^fileCommands)(void);
@property (nonatomic) BOOL readOnly;
@property (nonatomic,copy) NSString *projectTitle;
@property (nonatomic,readonly) BLWritingView *activeWriting;
@property (nonatomic,readonly) NSDictionary<NSString *,NSValue *> *discussionScopes;
@property (nonatomic,readonly) NSString *discussionSection;
- (BOOL)openDiscussionSection:(NSString *)uid;
@property (nonatomic,copy) void (^searchContextChanged)(BOOL sectionChanged);
@property (nonatomic,readonly) NSString *serializedProject;
@property (nonatomic,readonly) BLBinder *binder;
@property (nonatomic,readonly) NSString *searchableText;
@property (nonatomic,readonly) NSMenu *compileMenu;
+ (NSString *)starterProject;
+ (NSString *)textForProject:(NSString *)archive;
- (BOOL)loadProject:(NSString *)archive body:(NSString *)body;
- (void)chooseSceneFromHistory:(NSString *)archive panel:(NSWindow *)panel done:(dispatch_block_t)done;
- (void)focusEditor;
- (NSArray<NSDictionary *> *)sections;
- (BOOL)navigationPaneVisible;
- (NSDictionary *)workspaceState;
- (void)restoreWorkspace:(NSDictionary *)state;
- (void)cyclePane:(BOOL)reverse;
- (void)refreshReviewPatterns;
- (void)leave;
- (void)find:(BOOL)replace;
- (BOOL)handleShortcut:(NSEvent *)event;
- (NSMenu *)commandsForName:(NSString *)name;
- (void)backupOnClose:(uint64_t)entry;
- (void)backup:(id)sender;
- (void)importMaterial:(id)sender;
@end
