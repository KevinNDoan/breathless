#import <AppKit/AppKit.h>

// Resolve draft content when the user selects an output format. The main
// menu may have been built before the latest changes to the binder.
typedef NSArray<NSDictionary *> *(^BLManuscriptSections)(void);
NSMenu *BLPublishMenu(NSWindow *window, NSString *title, BLManuscriptSections sections);
NSMenu *BLPublishPresets(NSWindow *window, NSString *title, BLManuscriptSections sections);

typedef void (^BLExportJump)(NSString *scope,NSRange range);
void BLReviewExport(NSWindow *window,NSString *format,NSArray<NSDictionary *> *sections,NSString *discussion,
    NSString *texJSON,NSData *compiledPDF,BLExportJump jump,void (^proceed)(void));
NSData *BLSubmissionData(NSArray *sections,NSString *title,NSString *format,NSArray *credits);
void BLConfirmSourceExport(NSWindow *window,NSArray<NSDictionary *> *sections,dispatch_block_t proceed);
void BLPrintBooklet(NSWindow *window,NSString *title,NSData *pdf);
void BLBindPublicationMenu(NSMenu *menu, NSString *discussion, BLExportJump jump);
void BLPublishBooklet(NSWindow *window, NSString *title, NSArray<NSDictionary *> *sections);
