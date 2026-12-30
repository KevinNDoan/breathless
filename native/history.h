#import <AppKit/AppKit.h>

@interface BLHistory : NSView
@property BOOL latexHistory, manuscriptHistory;
@property (nonatomic,copy) void (^restoreSource)(NSString *archive, NSWindow *panel, dispatch_block_t done);
@property (nonatomic, strong) NSMutableDictionary<NSNumber *,NSString *> *milestones;
@property (nonatomic, copy) void (^preview)(uint64_t index);
@property (nonatomic, copy) void (^restore)(uint64_t index);
@property (nonatomic, copy) void (^makeCopy)(uint64_t index);
@property (nonatomic, copy) BOOL (^nameSnapshot)(uint64_t index, NSString *name);
@property (nonatomic, copy) void (^insertSelection)(NSAttributedString *text);
@property (nonatomic, copy) NSArray *(^search)(NSString *query);
- (void)addVersion:(uint64_t)index captured:(uint64_t)captured title:(NSString *)title;
- (void)displayTitle:(NSString *)title date:(NSString *)date tags:(NSString *)tags body:(NSString *)body archive:(NSString *)archive;
- (void)presentFrom:(NSWindow *)window;
@end

@interface BLFilePicker : NSView
@property (nonatomic,copy) NSDictionary *(^fetch)(NSNumber *entry);
@property (nonatomic,copy) void (^openFile)(NSNumber *entry);
@property (nonatomic,copy) void (^openReference)(NSNumber *entry);
- (void)present:(NSArray<NSDictionary *> *)items selected:(uint64_t)current quick:(BOOL)quick window:(NSWindow *)window;
@end


@interface BLCoverGallery : NSView
@property (nonatomic,copy) NSDictionary *(^fetch)(NSNumber *key);
@property (nonatomic,copy) void (^openFile)(NSNumber *key);
- (void)present:(NSArray<NSDictionary *> *)items selected:(uint64_t)current window:(NSWindow *)parent;
@end
