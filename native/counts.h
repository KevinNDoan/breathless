#import "appearance.h"
@class BLWritingView;

// Count graphemes so a letter with a combining mark or an emoji counts once.
NSUInteger BLTextCount(NSString *text, NSInteger metric);

@interface BLDocumentCounter : BLHoverButton
@property (nonatomic,weak) BLWritingView *writing;
@property (nonatomic) NSInteger metric;
@property (nonatomic) BOOL shown;
- (NSString *)sample;
- (void)refresh;
- (void)showOptions:(id)sender;
@end
