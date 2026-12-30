#import <AppKit/AppKit.h>

void BLPresentReviewOutline(NSWindow *parent, NSArray<NSDictionary *> *items, void (^open)(NSDictionary *));

// A scope identifies the body, a running header/footer, a scene UUID or a TeX file.
// Multiple scopes can share a text view in Edit Together.
@interface BLDiscussionPanel : NSView
@property (nonatomic,copy) void (^change)(NSString *json);
@property (nonatomic,copy) void (^writeReview)(NSData *data,NSURL *url);
@property (nonatomic,copy) void (^command)(NSString *action);
@property (nonatomic,copy) BOOL (^navigate)(NSString *scope);
@property (nonatomic,copy) NSString *(^scopeName)(NSString *scope);
@property (nonatomic,copy) NSDictionary<NSString *, NSValue *> *(^ranges)(void);
@property (nonatomic,copy) NSString *(^defaultScope)(void);
// A read-only project snapshot for review imports. Live TextKit ranges win.
@property (nonatomic,copy) NSDictionary<NSString *, NSString *> *(^reviewSources)(void);
@property (nonatomic) BOOL readOnly;
@property (nonatomic,copy) NSArray<NSString *> *(^scopeOrder)(void);
@property (nonatomic,readonly) NSUInteger openCount;
@property (nonatomic,readonly) BOOL suggesting;
- (void)toggleSuggesting:(id)sender;
@property (nonatomic,readonly) NSString *encoded;
@property (nonatomic,weak,readonly) NSTextView *source;
- (NSArray<NSDictionary *> *)reviewMarkers;
- (void)openReviewMarker:(NSString *)identity;
- (void)loadJSON:(NSString *)encoded;
- (void)observeSource:(NSTextView *)view;
- (void)renameScope:(NSString *)oldPath to:(NSString *)newPath;
- (NSDictionary *)anchorsForRemovedFiles:(NSSet<NSString *> *)paths;
- (void)restoreRemovedFileAnchors:(NSDictionary *)anchors;
- (void)trackReorder:(NSArray<NSValue *> *)ranges destination:(NSRange)dest perform:(void (^)(void))apply;
- (void)trackReplacements:(NSArray<NSValue *> *)hits values:(NSArray<NSString *> *)values perform:(void (^)(void))apply;
// Replace All can turn many edits into one TextKit notification.
- (void)trackReplacements:(NSArray<NSValue *> *)hits length:(NSUInteger)length perform:(void (^)(void))apply;
@property (nonatomic,copy) NSImage *(^pagePicture)(NSUInteger page);
- (void)composeOnPage:(NSUInteger)page;
- (void)compose;
- (void)refresh;
- (BOOL)handleShortcut:(NSEvent *)event;
- (void)openAt:(NSUInteger)offset;
@end
