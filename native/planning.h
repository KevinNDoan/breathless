#import "binder.h"

typedef NS_ENUM(NSInteger, BLPlanMode) { BLTree, BLCards, BLTable };
@interface BLPlanner : NSView
@property (nonatomic, readonly) BLPlanMode mode;
@property (nonatomic, readonly) NSOutlineView *outline;
@property (nonatomic, readonly) NSView *focusTarget;
@property (nonatomic, readonly) NSDictionary *viewState;
- (void)restoreViewState:(NSDictionary *)state;
@property (nonatomic, copy) void (^activate)(BLPart *part,BOOL open);
@property (nonatomic, copy) void (^moved)(BLPart *part);
@property (nonatomic, copy) NSMenu *(^commands)(BLPart *part);
@property (nonatomic) BOOL readOnly;
@property (nonatomic) NSInteger cardLayout, cardDensity;
@property (nonatomic) BOOL showCounts,showProgress;
@property (nonatomic,copy) NSDictionary *palette;
@property (nonatomic,copy) NSSet<NSString *> *dividers;
- (NSRect)cardFrame:(BLPart *)part;
- (BOOL)placeCard:(BLPart *)part at:(NSPoint)position;
- (void)fitBoard;
- (void)resetBoard;
@property (nonatomic,copy) NSString *column;
- (instancetype)initWithMode:(BLPlanMode)mode;
- (void)show:(NSArray<BLPart *> *)parts select:(BLPart *)part flat:(BOOL)flat;
- (void)select:(BLPart *)part;
- (void)refresh:(BLPart *)part;
- (void)refreshReviewPatterns;
@end
