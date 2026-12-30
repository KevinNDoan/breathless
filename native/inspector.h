#import <AppKit/AppKit.h>
@class BLPart;

@interface BLInspector : NSView
@property (nonatomic,copy) void (^changed)(void);
@property (nonatomic,copy) void (^action)(NSString *action);
@property (nonatomic,readonly) NSDictionary *selectedSnapshot;
@property (nonatomic,readonly) NSInteger activePage;
@property (nonatomic,readonly) NSView *focusTarget;
- (void)showPage:(NSInteger)page;
- (void)revealText:(NSString *)key range:(NSRange)range;
- (void)showAnnotations:(NSArray<NSDictionary *> *)annotations;
- (void)revealAnnotation:(NSString *)identifier;
- (void)inspect:(BLPart *)part readOnly:(BOOL)readOnly;
@end
