#import <Foundation/Foundation.h>

// Only the worker performing an interactive library import installs this
// context. Other parser callers retain their previous synchronous behavior.
static NSString *const BLImportTrackingKey=@"breathless.import.progress";
static inline NSProgress *BLImportProgress(void) {
    return NSThread.currentThread.threadDictionary[BLImportTrackingKey];
}
static inline NSData *BLReadImportBytes(NSURL *url,NSString *name,NSUInteger maxBytes,NSError **error) {
    NSProgress *progress=BLImportProgress();
    if (!progress) return [NSData dataWithContentsOfURL:url options:0 error:error];
    if (progress.cancelled) return nil;
    progress.localizedDescription=name;
    NSFileHandle *file=[NSFileHandle fileHandleForReadingFromURL:url error:error];
    if (!file) return nil;
    NSMutableData *bytes=[NSMutableData data];
    @try {
        while (!progress.cancelled) @autoreleasepool {
            NSError *readError=nil;
            NSData *chunk=[file readDataUpToLength:256*1024 error:&readError];
            if (readError) { if (error) *error=readError;return nil; }
            if (!chunk.length) return bytes;
            if (chunk.length>maxBytes-bytes.length) {
                if (error) *error=[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadTooLargeError userInfo:nil];
                return nil;
            }
            [bytes appendData:chunk];
            progress.completedUnitCount+=(int64_t)chunk.length;
        }
        return nil;
    } @finally { [file closeAndReturnError:NULL]; }
}
