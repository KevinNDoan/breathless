#import <AppKit/AppKit.h>

// Preserve the original bytes whenever possible. A nil result means keeping
// the user's original Scrivener file is safer than writing the requested edit.
NSAttributedString *BLScrivReadRTF(NSData *rtf, NSError **error);
NSData *BLScrivWriteRTF(NSData *original, NSAttributedString *edited, NSError **error);
// baseline is the version initially shown in the editor after its RTFD round
// trip. A plain baseline and a plain edit preserve the styling of rich notes.
NSData *BLScrivUpdateRTF(NSData *original, NSAttributedString *baseline, NSAttributedString *edited, NSError **error);
NSData *BLScrivUpdateNotes(NSData *original, NSString *before, NSString *after, NSError **error);

// Each pair contains a local and project range. Nil means a safe fine-grained
// comparison could not be made. Never apply a guessed or truncated range.
NSArray<NSArray<NSValue *> *> *BLScrivenerSpans(NSAttributedString *local, NSAttributedString *project);
