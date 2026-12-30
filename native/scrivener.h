#import "binder.h"

// An import is a self-contained working copy. Write access is separately
// associated with a local library ID, never with a path in imported JSON.
BLBinder *BLReadScrivener(NSURL *url, NSString **fingerprint, NSError **error);
NSString *BLWriteScrivener(BLBinder *book, NSURL *destination, NSString *expected,
                            NSURL **backup, NSError **error);
NSURL *BLScrivenerRoot(NSURL *url);


// Cursor movement and view settings do not change the exported project.
NSString *BLScrivenerDraftID(BLBinder *book);
BOOL BLScrivenerMatches(NSURL *url, NSString *expected, NSError **error);

// Preview functions never write to a linked destination. A validation run
// stages and rereads a private temporary copy, then removes it.
NSDictionary *BLScrivenerPreflight(BLBinder *book, BOOL validate, NSError **error);
NSArray<NSDictionary *> *BLScrivenerChanges(BLBinder *draft, BLBinder *other);
BOOL BLScrivenerSameProject(BLBinder *draft, BLBinder *candidate);
NSString *BLScrivenerLocation(BLPart *part);
NSDictionary<NSString *,NSArray<BLPart *> *> *BLScrivenerCompatibility(BLBinder *book);
NSAttributedString *BLScrivenerSceneText(BLPart *part);
BLBinder *BLScrivenerSceneCopy(BLBinder *book, BLPart *external);
NSArray<NSURL *> *BLScrivenerBackups(NSURL *url, NSError **error);

#import "scrivrtf.h"
BLBinder *BLScrivenerPatchCopy(BLBinder *book, BLPart *external, NSArray *reviewed, NSIndexSet *selected);

BLBinder *BLScrivenerBackup(NSURL *url,NSError **error);
NSArray<NSString *> *BLScrivenerCollisions(NSArray<NSString *> *names);
NSArray<NSArray *> *BLScrivenerInspection(BLBinder *book,NSString *mode,NSString *scope);
NSArray<NSArray *> *BLScrivenerConversion(NSURL *url,NSError **error);
BLBinder *BLScrivenerSelection(BLBinder *book, NSSet<NSString *> *selected);
BLBinder *BLScrivenerSample(BLBinder *book);
NSDictionary *BLScrivenerReceipt(NSURL *url,NSURL *backup,NSString *token);
NSInteger BLScrivenerBlockedChange(BLBinder *local,BLBinder *project,NSString *section,NSArray *spans);
BLBinder *BLScrivenerSelectivePatch(BLBinder *book,BLPart *external,NSArray *reviewed,NSIndexSet *selected);
NSUInteger BLScrivenerMapField(BLBinder *book, NSString *identifier, NSString *property);
NSAttributedString *BLScrivenerLinkPreview(BLBinder *book,BLPart *first,BLPart *second,NSUInteger split,BOOL metadata);
