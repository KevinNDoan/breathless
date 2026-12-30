#import <AppKit/AppKit.h>
#import "dialogs.h"

// The application supplies the same serial queue and quit barrier as library
// exports. Standalone previews and formatter tests can run without a controller.
@protocol BLBookExportHost <NSObject>
- (void)writeLibrarySnapshot:(NSData *)data toURL:(NSURL *)url package:(BOOL)package;
- (void)writeBookDirectory:(NSURL *)url operation:(BOOL (^)(NSError **error))operation;
@end

static inline BOOL BLCheckBookDestination(NSWindow *window,NSURL *url) {
    if (!url.isFileURL) return NO;
    // A research asset or a manually named folder must not write into a live
    // Scrivener package, even through a symlink to a directory inside one.
    for (NSString *component in url.URLByResolvingSymlinksInPath.pathComponents) {
        if (![component.pathExtension.lowercaseString isEqual:@"scriv"]) continue;
        BLMessage(window,@"Choose another location",@"Save outside the Scrivener project. Use Save to .scriv to update a project with conflict checks and a backup.");
        return NO;
    }
    return YES;
}

static inline void BLWriteBookData(NSWindow *window,NSData *bytes,NSURL *url) {
    if (!BLCheckBookDestination(window,url)) return;
    if (!bytes.length) {
        BLMessage(window,@"No output",@"The export is empty. The destination is unchanged.");
        return;
    }
    id<BLBookExportHost> host=(id)window.delegate;
    if ([host respondsToSelector:@selector(writeLibrarySnapshot:toURL:package:)]) {
        [host writeLibrarySnapshot:[bytes copy] toURL:url package:NO];
        return;
    }
    NSError *error=nil;
    if (![bytes writeToURL:url options:NSDataWritingAtomic error:&error])
        BLMessage(window,@"Couldn’t write the export",error.localizedDescription);
    else BLExportReceipt(window,url,nil);
}
