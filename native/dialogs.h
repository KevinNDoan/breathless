#import <AppKit/AppKit.h>

void BLTextPromptWithAction(NSWindow *window, NSString *title, NSString *detail, NSString *initial,
                            NSString *action, void (^apply)(NSString *));
void BLTextPrompt(NSWindow *window, NSString *title, NSString *detail,
                  NSString *initial, void (^apply)(NSString *));
void BLDatePrompt(NSWindow *window, NSString *title, NSString *actionTitle, NSDateFormatter *dateKey,
                  NSString *initial, void (^apply)(NSString *));
void BLConfirmDeletion(NSWindow *window, NSString *title, NSString *detail,
                       NSString *actionTitle, void (^apply)(void));
void BLRevisionPreview(NSWindow *parent, NSString *title, NSAttributedString *body, void (^restore)(void));
void BLMessage(NSWindow *window, NSString *title, NSString *detail);
void BLChoice(NSWindow *window, NSString *title, NSString *detail, NSString *primary, NSString *secondary,
              void (^choice)(BOOL primary));

// Each row holds a primary label and an optional second line. A nil action
// gives a read-only report. Checkbox selection is independent of row focus.
void BLReviewRows(NSWindow *parent, NSString *title, NSString *subtitle, NSArray<NSArray<NSString *> *> *rows,
                  NSString *action, BOOL multiple, void (^chosen)(NSIndexSet *rows));
void BLExportReceipt(NSWindow *window, NSURL *url, NSString *revision);
