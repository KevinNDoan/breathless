#import <AppKit/AppKit.h>

// Binder nodes use immutable IDs. Moving a section never changes references
// from a collection, the back stack, a split pane or a snapshot.
@interface BLPart : NSObject
@property (nonatomic,strong) NSMutableDictionary *data;
@property (nonatomic,strong) NSMutableArray<BLPart *> *children;
@property (nonatomic,weak) BLPart *parent;
@property (nonatomic,readonly) NSString *uid, *title, *body, *icon, *role;
@property (nonatomic,readonly) BOOL folder, asset, discarded;
@property (nonatomic,readonly) NSDictionary *record;
@property (nonatomic,readonly) NSArray<BLPart *> *subtree;
@property (nonatomic,readonly) NSInteger level;
+ (instancetype)named:(NSString *)title folder:(BOOL)folder;
- (void)append:(BLPart *)part;
- (BOOL)moveTo:(BLPart *)parent at:(NSInteger)index;
- (BLPart *)copySection;
@end

@interface BLBinder : NSObject
@property (nonatomic,strong) BLPart *root;
@property (nonatomic,strong) NSMutableDictionary *options;
@property (nonatomic,readonly) NSArray<BLPart *> *all;
@property (nonatomic,readonly) NSString *encoded, *searchableText;
@property (nonatomic,readonly) BLPart *draft, *trash;
+ (instancetype)starter;
+ (instancetype)decode:(NSString *)string;
- (BLPart *)section:(NSString *)uid;
- (BLPart *)group:(NSString *)role;
- (NSArray<BLPart *> *)matches:(NSString *)query;
@end

// A project sheet can be reused for navigable reports, side-by-side comparisons
// and checked save previews. Links are opaque keys supplied by the caller.
void BLProjectReport(NSWindow *window, NSString *title, NSString *subtitle,
    NSArray<NSAttributedString *> *columns, NSString *primary, NSString *secondary, void (^choice)(id key));
void BLProjectForm(NSWindow *window, NSString *title, NSArray<NSArray *> *fields,
    NSString *action, void (^accept)(NSDictionary *values));
void BLReportLine(NSMutableAttributedString *report, NSString *title, NSString *detail, id key);

void BLProjectTimeline(NSWindow *window,NSArray<BLPart *> *scenes,void (^change)(BLPart *,NSString *),void (^select)(NSString *));
