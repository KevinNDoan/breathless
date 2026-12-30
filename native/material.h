#import "binder.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// Imports are self contained. Text becomes an editable section and other
// research stays in the binder as the original bytes, independent of its URL.
NSArray<UTType *> *BLMaterialTypes(void);
BLPart *BLReadMaterial(NSURL *url, NSError **error);
NSView *BLPreviewMaterial(BLPart *part);
NSView *BLPreviewWithCache(BLPart *part, NSCache<NSString *,NSImage *> *cache);
// Audio positions are seconds. PDF positions use one-based page numbers.
BOOL BLMediaAvailable(NSView *view);
double BLMaterialPosition(NSView *view);
void BLSeekMaterial(NSView *view,double position);
void BLControlMedia(NSView *view, NSString *command);
// Results are separated by form feeds to keep page destinations stable.
NSProgress *BLRecognizeScan(BLPart *part,void (^complete)(NSString *text,NSError *error));
BOOL BLMaterialLoop(NSView *view,double start,double end,BOOL play);
void BLAudioPeaks(NSView *view,void (^done)(NSArray<NSNumber *> *,double));
BLPart *BLScanCopy(BLPart *source,NSString *order);
