#import "latex.h"
#import "manuscriptwriter.h"
#import "importprogress.h"
#import "discussion.h"
#import "texcompiler.h"
#import "glass.h"
#import "dialogs.h"
#import "appearance.h"
#import <PDFKit/PDFKit.h>
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <sys/stat.h>

// The macOS SDK distributes libarchive and its manual pages without headers.
// Read ZIP members directly into memory. No untrusted path is ever extracted.
#if __has_include(<archive.h>)
#include <archive.h>
#include <archive_entry.h>
#else
struct archive;
struct archive_entry;
extern struct archive *archive_read_new(void);
extern int archive_read_support_format_zip(struct archive *);
extern int archive_read_open_filename(struct archive *, const char *, size_t);
extern int archive_read_next_header(struct archive *, struct archive_entry **);
extern const char *archive_entry_pathname(struct archive_entry *);
extern mode_t archive_entry_filetype(struct archive_entry *);
extern const char *archive_entry_hardlink(struct archive_entry *);
extern ssize_t archive_read_data(struct archive *, void *, size_t);
extern int archive_read_free(struct archive *);
extern struct archive *archive_write_new(void);
extern int archive_write_set_format_zip(struct archive *);
extern int archive_write_set_bytes_per_block(struct archive *, int);
extern int archive_write_open(struct archive *, void *, int (*)(struct archive *, void *),
    ssize_t (*)(struct archive *, void *, const void *, size_t), int (*)(struct archive *, void *));
extern int archive_write_header(struct archive *, struct archive_entry *);
extern ssize_t archive_write_data(struct archive *, const void *, size_t);
extern int archive_write_close(struct archive *);
extern int archive_write_free(struct archive *);
extern struct archive_entry *archive_entry_new(void);
extern void archive_entry_free(struct archive_entry *);
extern void archive_entry_set_pathname_utf8(struct archive_entry *, const char *);
extern void archive_entry_set_filetype(struct archive_entry *, unsigned int);
extern void archive_entry_set_perm(struct archive_entry *, mode_t);
extern void archive_entry_set_size(struct archive_entry *, int64_t);
#endif

typedef NSDictionary<NSString *,NSData *> BLFiles;
static const NSUInteger maxProjectBytes = 256 * 1024 * 1024;
static const NSUInteger maxFiles = 10000;

static NSError *projectError(NSString *detail) {
    return [NSError errorWithDomain:@"breathless.LaTeX" code:1 userInfo:@{NSLocalizedDescriptionKey:detail}];
}

// Keep file names and inferred directories distinct on case-insensitive volumes.
static BOOL reservePath(NSMutableSet<NSString *> *names, NSString *path) {
    if (![BLTeXCompiler isValidProjectPath:path]) return NO;
    NSString *key = path.lowercaseString.precomposedStringWithCanonicalMapping;
    if ([names containsObject:key] || [names containsObject:[key stringByAppendingString:@"/"]]) return NO;
    [names addObject:key];
    for (NSString *parent = key.stringByDeletingLastPathComponent; parent.length; parent = parent.stringByDeletingLastPathComponent) {
        if ([names containsObject:parent]) return NO;
        [names addObject:[parent stringByAppendingString:@"/"]];
    }
    return YES;
}

static BOOL pathAvailable(NSDictionary *files, NSString *path) {
    if (![BLTeXCompiler isValidProjectPath:path]) return NO;
    NSString *key = path.lowercaseString.precomposedStringWithCanonicalMapping;
    NSString *prefix = [key stringByAppendingString:@"/"];
    for (NSString *name in files) {
        NSString *other = name.lowercaseString.precomposedStringWithCanonicalMapping;
        if ([other isEqual:key] || [other hasPrefix:prefix] || [key hasPrefix:[other stringByAppendingString:@"/"]]) return NO;
    }
    return YES;
}

static BOOL isMain(NSString *path) {
    return [@[@"tex",@"ltx"] containsObject:path.pathExtension.lowercaseString];
}

static BOOL isSource(NSString *path) {
    return [@[@"tex",@"ltx",@"bib",@"sty",@"cls",@"dtx",@"ins",@"bst",@"txt",@"csv",@"tsv",@"md",@"tikz",@"pgf",
              @"cfg",@"def",@"clo",@"bbx",@"cbx",@"lbx",@"fd",@"lua",@"py",@"r",@"dat",@"bbl",@"ist",@"svg",
              @"json",@"xml",@"yaml",@"yml",@"log",@"asy",@"gnuplot",@"m",@"c",@"cpp",@"h",@"java",@"js"]
            containsObject:path.pathExtension.lowercaseString];
}

// Keep the on-disk encoding and any byte-order mark across edits. TeX's
// inputenc option can disambiguate all-ASCII documents before the first edit.
static NSRegularExpression *encodingDeclaration(void) {
    static NSRegularExpression *declaration;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        declaration = [NSRegularExpression regularExpressionWithPattern:
            @"(?im)^[ \\t]*(?:%[ \\t]*![ \\t]*tex[ \\t]+encoding[ \\t]*=[ \\t]*([\\w.-]+)|"
            @"\\\\usepackage\\s*\\[\\s*([\\w.-]+)\\s*\\]\\s*\\{inputenc\\})" options:0 error:NULL];
    });
    return declaration;
}
static NSString *decodeSource(NSData *data, NSStringEncoding *encodingOut, NSData **prefixOut) {
    if (!data) return nil;
    NSStringEncoding encoding = NSUTF8StringEncoding;
    NSUInteger skip = 0;
    const unsigned char *p = data.bytes;
    if (data.length >= 4 && !memcmp(p,"\xff\xfe\x00\x00",4)) { skip = 4; encoding = NSUTF32LittleEndianStringEncoding; }
    else if (data.length >= 4 && !memcmp(p,"\x00\x00\xfe\xff",4)) { skip = 4; encoding = NSUTF32BigEndianStringEncoding; }
    else if (data.length >= 3 && !memcmp(p,"\xef\xbb\xbf",3)) skip = 3;
    else if (data.length >= 2 && !memcmp(p,"\xff\xfe",2)) { skip = 2; encoding = NSUTF16LittleEndianStringEncoding; }
    else if (data.length >= 2 && !memcmp(p,"\xfe\xff",2)) { skip = 2; encoding = NSUTF16BigEndianStringEncoding; }
    else if (data.length) {
        NSString *head = [[NSString alloc] initWithBytes:p length:MIN(8192,data.length) encoding:NSISOLatin1StringEncoding];
        NSTextCheckingResult *match = [encodingDeclaration() firstMatchInString:head options:0 range:NSMakeRange(0,head.length)];
        if (match) {
            NSRange range = [match rangeAtIndex:1];
            NSString *name = [head substringWithRange:range.location == NSNotFound ? [match rangeAtIndex:2] : range].lowercaseString;
            if ([name isEqual:@"ansinew"] || [name isEqual:@"cp1252"]) encoding = NSWindowsCP1252StringEncoding;
            else if ([name isEqual:@"macroman"] || [name isEqual:@"applemac"]) encoding = NSMacOSRomanStringEncoding;
            else if ([name isEqual:@"latin1"]) encoding = NSISOLatin1StringEncoding;
            else {
                CFStringEncoding value = CFStringConvertIANACharSetNameToEncoding((__bridge CFStringRef)name);
                if (value != kCFStringEncodingInvalidId && value != kCFStringEncodingASCII)
                    encoding = CFStringConvertEncodingToNSStringEncoding(value);
            }
        }
    }
    NSData *text = skip ? [data subdataWithRange:NSMakeRange(skip,data.length-skip)] : data;
    NSString *decoded = [[NSString alloc] initWithData:text encoding:encoding];
    if (!decoded) {
        skip = 0;
        encoding = NSISOLatin1StringEncoding;
        decoded = [[NSString alloc] initWithData:data encoding:encoding];
    }
    if (encodingOut) *encodingOut = encoding;
    if (prefixOut) *prefixOut = [data subdataWithRange:NSMakeRange(0,skip)];
    return decoded;
}
static NSString *decodeText(NSData *data) { return decodeSource(data,NULL,NULL); }

static NSString *packProjectWithDiscussion(BLFiles *files, NSString *main, NSString *engine, NSString *discussion, NSDictionary *preferences) {
    NSMutableDictionary *encoded = [NSMutableDictionary dictionaryWithCapacity:files.count];
    for (NSString *name in files) encoded[name] = [files[name] base64EncodedStringWithOptions:0];
    NSMutableDictionary *payload = [@{@"files":encoded,@"main":main,@"engine":engine,@"version":@1} mutableCopy];
    if (preferences.count) payload[@"preferences"]=preferences;
    if (discussion.length) payload[@"discussion"] = discussion;
    NSData *json = [NSJSONSerialization dataWithJSONObject:payload
        options:NSJSONWritingSortedKeys | NSJSONWritingWithoutEscapingSlashes error:NULL];
    return [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
}

static NSString *packProject(BLFiles *files, NSString *main, NSString *engine) {
    return packProjectWithDiscussion(files,main,engine,nil,nil);
}

static NSDictionary *parseProject(NSString *serialized) {
    if (!serialized.length) return nil;
    id payload = [NSJSONSerialization JSONObjectWithData:[serialized dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![payload isKindOfClass:NSDictionary.class] || ![payload[@"version"] isEqual:@1] ||
        ![payload[@"main"] isKindOfClass:NSString.class] || !isMain(payload[@"main"]) ||
        ![BLTeXCompiler isValidProjectPath:payload[@"main"]] || ![payload[@"files"] isKindOfClass:NSDictionary.class] ||
        ![payload[@"files"][payload[@"main"]] isKindOfClass:NSString.class]) return nil;
    return payload;
}

static BOOL ignoredPath(NSString *name) {
    if ([name hasPrefix:@"__MACOSX/"] || [name.lastPathComponent hasPrefix:@"."]) return YES;
    return [@[@"aux",@"fls",@"fdb_latexmk",@"synctex",@"toc",@"blg",@"bcf"] containsObject:name.pathExtension.lowercaseString];
}

static BLFiles *readZip(NSURL *url, NSError **error) {
    NSProgress *progress=BLImportProgress();
    struct archive *zip = archive_read_new();
    archive_read_support_format_zip(zip);
    int result = archive_read_open_filename(zip,url.fileSystemRepresentation,65536);
    NSMutableDictionary *files = [NSMutableDictionary dictionary];
    NSMutableSet *names = [NSMutableSet set];
    NSUInteger count = 0;
    NSUInteger bytes = 0;
    struct archive_entry *entry;
    while (result == 0 && (result = archive_read_next_header(zip,&entry)) == 0) {
        if (progress.cancelled || ++count > maxFiles) break;
        if (archive_entry_filetype(entry) == S_IFDIR) continue;
        if (archive_entry_filetype(entry) != S_IFREG || archive_entry_hardlink(entry)) break;
        const char *name = archive_entry_pathname(entry);
        NSString *path = name ? [NSString stringWithUTF8String:name] : nil;
        while ([path hasPrefix:@"./"]) path = [path substringFromIndex:2];
        if (!path.length) break;
        if (ignoredPath(path)) continue;
        if (!reservePath(names,path)) break;
        progress.localizedDescription=path;
        NSMutableData *content = [NSMutableData data];
        char buffer[65536];
        ssize_t length;
        while ((length = archive_read_data(zip,buffer,sizeof(buffer))) > 0) {
            bytes += length;
            if (progress.cancelled || bytes > maxProjectBytes) break;
            progress.completedUnitCount=(int64_t)bytes;
            [content appendBytes:buffer length:length];
        }
        if (length != 0) break;
        files[path] = content;
    }
    archive_read_free(zip);
    if (result != 1) {
        if (error) *error = projectError(@"The ZIP could not be imported. Use a valid project with regular files, unique relative paths and at most 256 MiB of data.");
        return nil;
    }
    // Some ZIP writers add the project directory itself as an outer wrapper.
    NSString *common = [files.allKeys.firstObject componentsSeparatedByString:@"/"].firstObject;
    if (common.length) {
        NSString *prefix = [common stringByAppendingString:@"/"];
        for (NSString *name in files) if (![name hasPrefix:prefix]) return files;
        NSMutableDictionary *flat = [NSMutableDictionary dictionary];
        for (NSString *name in files) flat[[name substringFromIndex:prefix.length]] = files[name];
        return flat;
    }
    return files;
}

static ssize_t appendZIP(struct archive *archive, void *context, const void *buffer, size_t length) {
    (void)archive;
    [(__bridge NSMutableData *)context appendBytes:buffer length:length];
    return (ssize_t)length;
}

static NSData *zipProject(BLFiles *files) {
    NSMutableData *data = [NSMutableData data];
    struct archive *zip = archive_write_new();
    if (!zip) return nil;
    archive_write_set_format_zip(zip);
    archive_write_set_bytes_per_block(zip,0);
    int result = archive_write_open(zip,(__bridge void *)data,NULL,appendZIP,NULL);
    for (NSString *name in files) {
        if (result != 0) break;
        NSData *payload = files[name];
        struct archive_entry *entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry,name.UTF8String);
        archive_entry_set_filetype(entry,S_IFREG);
        archive_entry_set_perm(entry,0644);
        archive_entry_set_size(entry,(int64_t)payload.length);
        result = archive_write_header(zip,entry);
        if (result == 0 && payload.length &&
            archive_write_data(zip,payload.bytes,payload.length) != (ssize_t)payload.length) result = -1;
        archive_entry_free(entry);
    }
    int closed = archive_write_close(zip);
    archive_write_free(zip);
    return result == 0 && closed == 0 ? data : nil;
}

static BLFiles *readFiles(NSURL *url, NSError **error) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSNumber *isDirectory = nil;
    if (![url getResourceValue:&isDirectory forKey:NSURLIsDirectoryKey error:error]) return nil;
    if (!isDirectory.boolValue && [url.pathExtension.lowercaseString isEqual:@"zip"]) return readZip(url,error);
    NSArray *keys = @[NSURLIsSymbolicLinkKey,NSURLIsRegularFileKey,NSURLFileSizeKey];
    __block NSError *failure;
    id<NSFastEnumeration> urls = @[url];
    if (isDirectory.boolValue) {
        urls = [fm enumeratorAtURL:url includingPropertiesForKeys:keys
                           options:NSDirectoryEnumerationSkipsHiddenFiles | NSDirectoryEnumerationSkipsPackageDescendants
                      errorHandler:^BOOL(NSURL *item, NSError *problem) { (void)item; failure = problem; return NO; }];
    }
    NSMutableDictionary *files = [NSMutableDictionary dictionary];
    NSUInteger bytes = 0;
    NSMutableSet *names = [NSMutableSet set];
    // The enumerator can expand a /var prefix to /private/var even
    // when the selected URL uses its short spelling. Compare like paths.
    NSString *root=url.URLByResolvingSymlinksInPath.path;
    NSString *prefix = [root hasSuffix:@"/"] ? root : [root stringByAppendingString:@"/"];
    NSProgress *progress=BLImportProgress();
    for (NSURL *item in urls) {
        if (progress.cancelled) return nil;
        NSDictionary *info = [item resourceValuesForKeys:keys error:error];
        if (!info) return nil;
        if ([info[NSURLIsSymbolicLinkKey] boolValue] || ![info[NSURLIsRegularFileKey] boolValue]) continue;
        NSString *member=isDirectory.boolValue ? item.URLByResolvingSymlinksInPath.path : item.path;
        if (isDirectory.boolValue && ![member hasPrefix:prefix]) {
            if (error) *error = projectError(@"A project member could not be resolved relative to its folder.");
            return nil;
        }
        NSString *path = isDirectory.boolValue ? [member substringFromIndex:prefix.length] : item.lastPathComponent;
        if (ignoredPath(path)) continue;
        if (!reservePath(names,path)) {
            if (error) *error = projectError([NSString stringWithFormat:@"Invalid or duplicate project path “%@”.",path]);
            return nil;
        }
        if (files.count >= maxFiles || [info[NSURLFileSizeKey] unsignedLongLongValue] > maxProjectBytes-bytes) {
            if (error) *error = projectError(@"Choose a project with at most 10,000 files and 256 MiB of data.");
            return nil;
        }
        NSData *data = BLReadImportBytes(item,path,maxProjectBytes-bytes,error);
        if (!data) return nil;
        bytes += data.length;
        files[path] = data;
    }
    if (failure) { if (error) *error = failure; return nil; }
    return files;
}

static NSArray<NSString *> *sortedPaths(NSDictionary *files) {
    return [files.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
}

static NSString *chooseMain(BLFiles *files) {
    NSArray *names = sortedPaths(files);
    NSString *tex;
    NSString *document;
    for (NSString *name in names) {
        if (!isMain(name)) continue;
        if ([name.lowercaseString isEqual:@"main.tex"]) return name;
        if (!tex) tex = name;
        if (!document && [decodeText(files[name]) containsString:@"\\documentclass"]) document = name;
    }
    return document ?: tex;
}

static NSColor *green(void) { return BLRGB(0x137A50); }
static NSColor *slate(void) { return BLRGB(0x304254); }
static NSColor *rule(void) { return BLRGB(0xDDE3E8); }
static NSColor *panel(void) { return BLRGB(0xF5F7F9); }

static NSImage *icon(NSString *systemName) {
    NSImage *image = [NSImage imageWithSystemSymbolName:systemName accessibilityDescription:nil];
    return [image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:14 weight:NSFontWeightRegular]];
}

static NSTextField *label(NSString *title, CGFloat size, NSColor *color) {
    NSTextField *field = [NSTextField labelWithString:title];
    BLUseInterfaceType(field,size);
    field.textColor = color;
    field.maximumNumberOfLines = 1;
    field.lineBreakMode = NSLineBreakByTruncatingTail;
    return field;
}

static NSMenu *actions(NSString *title) {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:title];
    menu.autoenablesItems = NO;
    return menu;
}

static NSMenuItem *item(NSMenu *menu, NSString *title, NSString *symbol, id target, SEL action) {
    NSMenuItem *entry = [menu addItemWithTitle:title action:action keyEquivalent:@""];
    entry.target = target;
    if (symbol) entry.image = icon(symbol);
    return entry;
}

static NSMenu *childMenu(NSMenu *menu, NSString *title, NSString *image) {
    NSMenu *child = actions(title);
    item(menu,title,image,nil,NULL).submenu = child;
    return child;
}

static NSRegularExpression *pattern(NSString *expression) {
    return [NSRegularExpression regularExpressionWithPattern:expression options:NSRegularExpressionAnchorsMatchLines error:NULL];
}

static NSUInteger lineNumber(NSString *text, NSUInteger index) {
    NSUInteger start = 0, line = 1;
    index = MIN(text.length,index);
    while (start < index) {
        NSUInteger end = NSMaxRange([text lineRangeForRange:NSMakeRange(start,0)]);
        if (end > index) break;
        if (end == text.length && end && ![NSCharacterSet.newlineCharacterSet characterIsMember:[text characterAtIndex:end-1]]) break;
        line++;
        start = end;
    }
    return line;
}

static BOOL texVerbatimEnvironment(NSString *name);
#import "texsyntax.inc"

static const CGFloat BLTeXGutterWidth=55;
static const CGFloat BLTeXDiagnosticColumn=44;

// Reveal content without moving the editing surface or changing hit tests.
static void reveal(NSView *view) {
    if (!view.window.visible || view.hidden || !BLMotionEnabled()) return;
    view.wantsLayer = YES;
    CABasicAnimation *fade = [CABasicAnimation animationWithKeyPath:@"opacity"];
    fade.fromValue = @0.45;
    fade.toValue = @1;
    fade.duration = 0.16;
    fade.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    [view.layer addAnimation:fade forKey:@"breathlessReveal"];
}

@interface BLTeXButton : BLHoverButton
@property BOOL primary;
@property (nonatomic) BOOL active;
@end
@implementation BLTeXButton
- (void)refreshBackground {
    [super refreshBackground];
    self.needsDisplay = YES;
}
- (void)setActive:(BOOL)active {
    if (active == _active) return;
    _active = active;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    if (self.primary || self.active || (self.highlighted && self.enabled)) {
        NSColor *fill = self.primary ? (!self.enabled ? BLRGB(0x95B4A7) : self.highlighted ? BLRGB(0x105B41) :
            self.hovering ? BLRGB(0x0F6945) : green()) : self.active ? BLRGB(0xDDEEE7) : BLRGB(0xE5EAF0);
        [fill setFill];
        [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:6 yRadius:6] fill];
    }
    [super drawRect:dirty];
}
@end

// Use the point under the viewport center as the anchor. Saving a page
// number alone loses both the reading position and horizontal panning.
typedef struct {
    NSUInteger page;
    NSPoint fraction;
    CGFloat zoom;
    BOOL fit;
} BLPreviewAnchor;

static BLPreviewAnchor previewAnchor(PDFView *view) {
    BLPreviewAnchor anchor = {.page=NSNotFound, .zoom=view.scaleFactor, .fit=view.autoScales};
    NSClipView *clip = view.documentView.enclosingScrollView.contentView;
    if (!view.document.pageCount || !clip || NSIsEmptyRect(clip.bounds)) return anchor;
    NSPoint center = [view convertPoint:NSMakePoint(NSMidX(clip.bounds),NSMidY(clip.bounds)) fromView:clip];
    PDFPage *page = [view pageForPoint:center nearest:YES];
    NSRect box = [page boundsForBox:view.displayBox];
    if (!page || NSIsEmptyRect(box)) return anchor;
    NSPoint p = [view convertPoint:center toPage:page];
    anchor.page = [view.document indexForPage:page];
    anchor.fraction = NSMakePoint((p.x-NSMinX(box))/NSWidth(box),(p.y-NSMinY(box))/NSHeight(box));
    return anchor;
}

static void scrollPane(NSScrollView *scroll, NSPoint point) {
    NSClipView *clip = scroll.contentView;
    NSRect rect = clip.bounds;
    rect.origin = point;
    point = [clip constrainBoundsRect:rect].origin;
    if (NSEqualPoints(point,clip.bounds.origin)) return;
    [clip scrollToPoint:point];
    [scroll reflectScrolledClipView:clip];
}

static void restorePreview(PDFView *view, BLPreviewAnchor anchor) {
    PDFDocument *document = view.document;
    view.autoScales = anchor.fit;
    if (!anchor.fit && isfinite(anchor.zoom) && anchor.zoom>0) view.scaleFactor = anchor.zoom;
    [view layoutSubtreeIfNeeded];
    if (anchor.page==NSNotFound || !document.pageCount) return;
    PDFPage *page = [document pageAtIndex:MIN(anchor.page,document.pageCount-1)];
    NSRect box = [page boundsForBox:view.displayBox];
    if (anchor.page>=document.pageCount) {
        // A shorter build can leave PDFKit's scroll view positioned beyond
        // the new document until it lays out a surviving page.
        [view goToPage:page];
        if (!anchor.fit && isfinite(anchor.zoom) && anchor.zoom>0) view.scaleFactor=anchor.zoom;
        [view layoutSubtreeIfNeeded];
        anchor.fraction.y = 0;
    }
    NSPoint point = NSMakePoint(NSMinX(box)+NSWidth(box)*anchor.fraction.x,
                                NSMinY(box)+NSHeight(box)*anchor.fraction.y);
    NSScrollView *scroll = view.documentView.enclosingScrollView;
    NSClipView *clip = scroll.contentView;
    if (!clip) {
        [view goToDestination:[[PDFDestination alloc] initWithPage:page atPoint:point]];
        return;
    }
    NSPoint target = [clip convertPoint:[view convertPoint:point fromPage:page] fromView:view];
    scrollPane(scroll, NSMakePoint(target.x-NSWidth(clip.bounds)/2, target.y-NSHeight(clip.bounds)/2));
}

static const CGFloat minPreviewScale = .1;
static const CGFloat maxPreviewScale = 10;

static void setPreviewScale(PDFView *view, CGFloat scale) {
    if (!view.document.pageCount || !isfinite(scale)) return;
    BLPreviewAnchor anchor = previewAnchor(view);
    anchor.fit = NO;
    anchor.zoom = MAX(minPreviewScale,MIN(maxPreviewScale,scale));
    restorePreview(view,anchor);
}

static NSString *previewPercentageForScale(CGFloat scale) {
    static NSNumberFormatter *formatter;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        formatter=[NSNumberFormatter new];
        formatter.locale=NSLocale.autoupdatingCurrentLocale;
        formatter.numberStyle=NSNumberFormatterDecimalStyle;
        formatter.maximumFractionDigits=1;
        formatter.usesGroupingSeparator=NO;
    });
    return [[formatter stringFromNumber:@(scale*100)] stringByAppendingString:@"%"];
}

static NSString *previewPercentage(PDFView *view) {
    return previewPercentageForScale(view.scaleFactor);
}

static BOOL parsePreviewScale(NSString *input, CGFloat *scale) {
    NSCharacterSet *whitespace = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    NSString *value = [input stringByTrimmingCharactersInSet:whitespace];
    if ([value hasSuffix:@"%"]) value = [[value substringToIndex:value.length-1] stringByTrimmingCharactersInSet:whitespace];
    NSScanner *scanner = [NSScanner scannerWithString:value];
    scanner.locale = NSLocale.currentLocale;
    double percent;
    if (![scanner scanDouble:&percent] || !scanner.isAtEnd || !isfinite(percent) || percent<10 || percent>1000) return NO;
    *scale = percent/100;
    return YES;
}

// In editor-only mode a failed build opens the diagnostic pane, so lines
// may wrap differently. Anchor to the first visible glyph in that case.
static CGFloat sourceLineY(NSTextView *source, NSUInteger character) {
    NSLayoutManager *layout = source.layoutManager;
    [layout ensureLayoutForCharacterRange:NSMakeRange(character,1)];
    NSUInteger glyph = [layout glyphIndexForCharacterAtIndex:character];
    return source.textContainerOrigin.y+NSMinY([layout lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL]);
}

static NSUInteger previewPage(PDFView *view) {
    // PDFKit's currentPage can still be the first page in the transaction
    // that installs a new output, before the next page-change notification.
    NSUInteger page = previewAnchor(view).page;
    if (page==NSNotFound && view.currentPage) page = [view.document indexForPage:view.currentPage];
    return page==NSNotFound ? 0 : page;
}

#import "texstrip.inc"

// A newly created file opens immediately. When it has no edits to undo,
// hand that one operation back to the source that initiated creation.
// Each file still has its own native TextKit undo and redo stacks.
@interface BLTeXFileHistory : NSUndoManager
@property (nonatomic,weak) NSUndoManager *creator;
@property (nonatomic,copy) NSString *creation;
@end
@implementation BLTeXFileHistory
- (BOOL)canUndoCreation {
    return self.creator && ![super canUndo] && [self.creator.undoActionName isEqual:self.creation];
}
- (BOOL)canUndo { return [super canUndo] || self.canUndoCreation; }
- (NSString *)undoActionName { return self.canUndoCreation ? self.creation : [super undoActionName]; }
- (NSString *)undoMenuItemTitle { return self.canUndoCreation ? self.creator.undoMenuItemTitle : [super undoMenuItemTitle]; }
- (void)undo {
    if (self.canUndoCreation) [self.creator undo];
    else [super undo];
}
@end

@interface BLTeXEditor () <NSLayoutManagerDelegate,NSTextViewDelegate,NSTableViewDelegate,NSTableViewDataSource,NSTextFieldDelegate>
@property (nonatomic,strong,readwrite) NSTextView *source;
@property (nonatomic,strong) NSTextView *log;
@property (nonatomic,strong) NSScrollView *sourceScroll, *logScroll, *filesScroll, *outlineScroll;
@property (nonatomic,strong) NSScrollView *tabScroll;
@property (nonatomic,strong) NSMutableArray<NSString *> *openTabs;
@property (nonatomic,copy) NSDictionary<NSString *,NSView *> *tabViews;
@property BOOL revealActiveTab;
@property (nonatomic,strong) NSTableView *tree, *outline;
@property (nonatomic,strong) NSTextField *fileTitle, *outlineTitle, *position, *status, *pages, *empty, *emptyDetail, *emptyOutline;
@property (nonatomic,strong) NSTextField *zoomPercent;
@property (nonatomic,strong) NSImageView *emptyIcon, *asset, *errorIcon;
@property (nonatomic,strong) NSTextField *errorLocation, *errorDetail;
@property (nonatomic,strong) NSButton *errorButton, *repairButton;
@property (nonatomic,strong) BLTeXButton *add, *upload, *projectSearch, *sidebar, *filename, *undo, *redo, *insert, *search, *comment, *sourceOverflow, *compileButton, *settings, *logs, *download, *layoutButton, *previous, *next, *zoomIn, *zoomOut, *fit, *clearResults;
@property (nonatomic,strong) NSView *divider;
@property (nonatomic,strong) NSTextField *query, *replacement, *matchCount, *projectQuery;
@property (nonatomic,strong) NSOperationQueue *searchQueue;
@property (nonatomic) NSUInteger projectSearchID;
@property (nonatomic) BOOL jumpOnResults;
@property (nonatomic,strong) BLTeXButton *findExpand, *sourceCount;
@property (nonatomic,strong) NSArray<NSValue *> *hits;
@property (nonatomic,copy) NSString *lastNeedle, *pdfNeedle;
@property NSUInteger countMetric;
@property BOOL wholeWord, searchStale;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSUndoManager *> *fileUndo;
@property (nonatomic,strong) NSMutableArray<NSDictionary *> *back, *forward;
@property BOOL navigating;
@property (nonatomic) CGFloat sourceSize;
@property (nonatomic,strong) BLTeXButton *findPrevious, *findNext, *findClose, *findCase, *findReplace, *findReplaceAll;
@property (nonatomic) BOOL finding, replacing, matchCase;
@property (nonatomic,strong) PDFView *pdf;
@property (nonatomic,strong) BLTeXMap *map;
@property (nonatomic,strong) NSDictionary *waitingJump;
@property NSUInteger syncSerial;
@property (strong) NSMutableDictionary *settingsData,*profileList;
@property (strong) NSDictionary *savedViewport,*revisionBefore,*revisionAfter;
@property (strong) NSData *priorPDF;
@property (strong) BLTeXCompiler *isolation;
@property (copy) NSDictionary *successfulRecord;
@property (copy) NSString *recordTree;
@property (strong) NSPanel *gridPreview;
@property (strong) NSTextView *gridText;
- (NSMenu *)sectionCommands:(NSUInteger)index;
@property (strong) NSString *buildStats,*partial,*editingSnippet;
@property (strong) NSArray *buildWarnings;
@property (nonatomic,strong) NSOperationQueue *syntaxQueue;
@property (nonatomic,strong) BLTeXSyntax *syntax;
@property (nonatomic,copy) NSString *syntaxPath,*syntaxText;
@property (nonatomic,copy) NSArray<NSDictionary *> *sourceIssues;
@property (nonatomic,copy) NSDictionary<NSNumber *,NSArray<NSDictionary *> *> *gutterIssues;
@property (nonatomic,strong) BLTeXButton *sourceIssueButton;
@property NSUInteger syntaxTicket,warningRevision;
@property (strong) NSWindow *detached,*comparison;
@property (strong) PDFView *external,*oldOutput;
@property (strong) BLTeXPageStrip *thumbs;
@property (strong) NSPopover *referencePreview;
@property (strong) id previewObserver;
@property (strong) NSMutableDictionary *regions;
@property (strong) NSMutableIndexSet *closedRegions;
@property (strong) NSArray *matchingRanges;
@property (strong) NSDictionary<NSString *,NSData *> *mappedInputs;
@property BOOL partialOutput,pausedAuto,showBoxes,pendingPDFExport;
@property NSUInteger overlaySerial;
@property (strong) NSMutableArray<PDFAnnotation *> *warningMarks;
@property (strong) NSMutableIndexSet *hiddenCharacters;
@property NSUInteger snippetEnd;
@property (strong) NSDictionary *focusState;
@property (strong) NSMutableDictionary<NSString *,NSDictionary *> *completionIndex;
- (void)updateCompletions:(BOOL)explicit;
- (BOOL)advanceCompletionArgument;
- (void)resetSplit:(id)sender;
- (void)toggleRegion:(NSUInteger)start;
- (void)syncCursor:(id)sender;
- (BOOL)expandMarker:(BOOL)previous;
- (void)syncSource:(NSRange)r;
- (void)syncPoint:(NSPoint)p inPDF:(PDFView *)view;
@property (nonatomic,strong) BLTeXCompiler *compiler;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSData *> *files;
@property (nonatomic,copy) NSString *root, *active, *engine, *brokenProject;
@property (nonatomic,strong) NSArray<NSDictionary *> *fileRows, *outlineRows;
@property (nonatomic,strong) NSMutableSet<NSString *> *folded;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSValue *> *selections;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSString *> *sourceOffsets;
@property (nonatomic,strong) NSUndoManager *sourceUndo;
@property (nonatomic,strong) NSData *renderedPDF, *encodingPrefix;
@property (nonatomic) NSStringEncoding sourceEncoding;
@property (nonatomic,strong) NSArray<NSDictionary *> *issues;
@property (nonatomic,strong) NSTimer *pendingCompile;
@property (nonatomic) NSInteger layoutMode, sidePreference;
@property (nonatomic) NSUInteger job, revision, renderedRevision, currentIssue;
@property (nonatomic) BOOL busy, openingPreview, showLogs, automatic, liveSearch, preferPDF, loaded;
@property BOOL endingZoomEdit;
@property (nonatomic) CGFloat sideWidth, requestedSideWidth, split, previewStart;
- (NSMenu *)sourceMenu;
- (NSMenu *)fileMenu:(NSString *)path;
- (NSMenu *)treeMenuForFolder:(NSString *)folder;
- (void)openPath:(NSString *)name;
- (void)updateMatches:(BOOL)select;
- (void)updateMatchCount;
- (void)updateSourceCount;
- (void)goToDefinition:(id)sender;
- (void)smartReturn;
- (void)resizeSplit:(CGFloat)x;
- (void)jumpToLine:(NSUInteger)line;
- (void)showProjectMenu:(NSView *)sender;
- (void)updatePreviewScale:(NSNotification *)notification;
- (void)refreshSourceTabs;
- (void)restoreOpenTabs:(NSArray *)paths;
- (BOOL)canCloseTab:(NSString *)path;
- (void)refreshSyntax;
- (void)refreshSourceIssues;
- (BOOL)showIssuesAtLineStart:(NSUInteger)start point:(NSPoint)point;
@end


@interface BLTeXText : NSTextView
@property (nonatomic,weak) BLTeXEditor *project;
@property BOOL typingKey;
@end
static BOOL commentedAt(NSString *text, NSUInteger offset);
static BOOL texLiteralAt(NSString *text, NSUInteger offset);
static NSString * const BLTeXArgumentEnd = @"BLTeXArgumentEnd";

static BOOL texAssistsPath(NSString *path) {
    return [@[@"tex",@"ltx",@"sty",@"cls",@"tikz",@"pgf",@"dtx",@"ins",@"cfg",@"def",@"clo"]
        containsObject:path.pathExtension.lowercaseString];
}

static BOOL texEscapedAt(NSString *text, NSUInteger location) {
    NSUInteger start=location;
    while (start && [text characterAtIndex:start-1]=='\\') start--;
    return (location-start)%2;
}

static BOOL texHasAt(NSString *text, NSString *value, NSUInteger location) {
    return location<=text.length && value.length<=text.length-location &&
        [text compare:value options:NSLiteralSearch range:NSMakeRange(location,value.length)]==NSOrderedSame;
}

@implementation BLTeXText
- (NSPoint)textContainerOrigin {
    NSPoint p = super.textContainerOrigin;
    if (self == self.project.source) p.x = 55;
    return p;
}
- (NSUndoManager *)undoManager { return self == self.project.source ? self.project.sourceUndo : super.undoManager; }
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    [self.window makeFirstResponder:self];
    NSUInteger index = [self characterIndexForInsertionAtPoint:p];
    if (index < self.string.length && !NSLocationInRange(index,self.selectedRange))
        self.selectedRange = [self selectionRangeForProposedRange:NSMakeRange(index,0) granularity:NSSelectByWord];
    NSMenu *menu;
    if (self == self.project.source) menu = self.project.sourceMenu;
    else {
        menu = actions(@"Log");
        item(menu,@"Copy",@"doc.on.doc",self,@selector(copy:)).enabled = self.selectedRange.length > 0;
        item(menu,@"Select All",@"selection.pin.in.out",self,@selector(selectAll:));
    }
    [BLGlassMenu show:menu at:p inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:event]; return; }
    if (self == self.project.source) {
        NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
        if (p.x>=BLTeXGutterWidth && (event.modifierFlags & NSEventModifierFlagCommand)) {
            self.selectedRange = NSMakeRange(MIN(self.string.length,[self characterIndexForInsertionAtPoint:p]),0);
            [self.project goToDefinition:nil];
            return;
        }
        if (p.x>=BLTeXGutterWidth && event.clickCount==2 && !(event.modifierFlags & (NSEventModifierFlagOption|NSEventModifierFlagShift))) {
            NSUInteger offset=MIN(self.string.length,[self characterIndexForInsertionAtPoint:p]);
            [self.window makeFirstResponder:self];
            self.selectedRange=[self selectionRangeForProposedRange:NSMakeRange(offset,0) granularity:NSSelectByWord];
            [self.project syncSource:self.selectedRange];
            return;
        }
        if (p.x<15) {
            NSUInteger i=MIN(self.string.length,[self characterIndexForInsertionAtPoint:p]);
            NSUInteger start=[self.string lineRangeForRange:NSMakeRange(i,0)].location;
            if (self.project.regions[@(start)]) { [self.project toggleRegion:start]; return; }
        }
        if (p.x>=BLTeXDiagnosticColumn && p.x<BLTeXGutterWidth) {
            NSUInteger i=MIN(self.string.length,[self characterIndexForInsertionAtPoint:NSMakePoint(self.textContainerOrigin.x+1,p.y)]);
            if ([self.project showIssuesAtLineStart:[self.string lineRangeForRange:NSMakeRange(i,0)].location point:p]) return;
        }
        if (p.x < BLTeXGutterWidth) {
            [self.window makeFirstResponder:self];
            NSUInteger i = MIN(self.string.length,[self characterIndexForInsertionAtPoint:p]);
            self.selectedRange = [self.string lineRangeForRange:NSMakeRange(i,0)];
            return;
        }
    }
    [super mouseDown:event];
}
- (void)insertNewline:(id)sender {
    if (self==self.project.source && self.editable && !self.hasMarkedText && !self.selectedRange.length &&
        ![NSUserDefaults.standardUserDefaults boolForKey:@"TeXPlainReturn"] &&
        [@[@"tex",@"ltx",@"sty",@"cls",@"tikz"] containsObject:self.project.active.pathExtension.lowercaseString])
        [self.project smartReturn];
    else [super insertNewline:sender];
}
- (void)keyDown:(NSEvent *)event {
    if (self != self.project.source) { [super keyDown:event]; return; }
    if ([self.project handleShortcut:event]) return;
    NSEventModifierFlags commands=NSEventModifierFlagCommand|NSEventModifierFlagControl;
    BOOL textKey=event.characters.length &&
        ![NSCharacterSet.controlCharacterSet characterIsMember:[event.characters characterAtIndex:0]] &&
        (event.keyCode<115 || event.keyCode>126);
    self.typingKey=self.editable && !(event.modifierFlags & commands) && (textKey || event.keyCode==51) &&
        !self.hasMarkedText && texAssistsPath(self.project.active);
    [super keyDown:event];
    BOOL refresh=self.typingKey;
    self.typingKey=NO;
    if (refresh) [self.project updateCompletions:NO];
}
- (BOOL)resignFirstResponder {
    BOOL resigned=[super resignFirstResponder];
    if (resigned) [BLGlassMenu closeCompletionsInTextView:self];
    return resigned;
}
- (void)insertText:(id)insert replacementRange:(NSRange)range {
    if (!self.typingKey || self.hasMarkedText || ![insert isKindOfClass:NSString.class] ||
        [(NSString *)insert length]!=1 || self.selectedRanges.count!=1 ||
        [NSUserDefaults.standardUserDefaults boolForKey:@"TeXNoPairs"]) {
        [super insertText:insert replacementRange:range];
        return;
    }
    NSString *typed=insert;
    NSString *text=self.string;
    NSRange selection=range.location==NSNotFound ? self.selectedRange : range;
    if (NSMaxRange(selection)>text.length || [@"$()[]{}" rangeOfString:typed].location==NSNotFound ||
        texLiteralAt(text,selection.location)) {
        [super insertText:insert replacementRange:range];
        return;
    }
    NSUInteger start=selection.location;
    BOOL escaped=texEscapedAt(text,start);
    if (!selection.length) {
        // A second dollar typed into an empty inline pair starts display math.
        if ([typed isEqual:@"$"] && !escaped && start && texHasAt(text,@"$$",start-1) &&
            !texEscapedAt(text,start-1) && !(start>1 && [text characterAtIndex:start-2]=='$') &&
            !texHasAt(text,@"$",start+1)) {
            [super insertText:@"$$$$" replacementRange:NSMakeRange(start-1,2)];
            self.selectedRange=NSMakeRange(start+1,0);
            return;
        }
        if (escaped && ([typed isEqual:@"]"] || [typed isEqual:@")"]) &&
            texHasAt(text,[@"\\" stringByAppendingString:typed],start)) {
            [super insertText:@"" replacementRange:NSMakeRange(start-1,1)];
            self.selectedRange=NSMakeRange(start+1,0);
            return;
        }
        if (!escaped && [@"$)]}" containsString:typed] && texHasAt(text,typed,start)) {
            self.selectedRange=NSMakeRange(start+1,0);
            [self scrollRangeToVisible:self.selectedRange];
            return;
        }
    }
    NSString *closer=@{@"$":@"$", @"(":@")", @"[":@"]", @"{":@"}"}[typed];
    if (escaped) closer=[@"([" containsString:typed] ? [@"\\" stringByAppendingString:closer] : nil;
    if (!closer) { [super insertText:insert replacementRange:range]; return; }
    NSString *selected=[text substringWithRange:selection];
    [super insertText:[NSString stringWithFormat:@"%@%@%@",typed,selected,closer] replacementRange:selection];
    self.selectedRange=NSMakeRange(start+1,selection.length);
}
- (void)deleteBackward:(id)sender {
    if (self.typingKey && !self.hasMarkedText && !self.selectedRange.length &&
        ![NSUserDefaults.standardUserDefaults boolForKey:@"TeXNoPairs"]) {
        NSUInteger offset=self.selectedRange.location;
        NSString *text=self.string;
        for (NSArray<NSString *> *pair in @[@[@"\\[",@"\\]"],@[@"\\(",@"\\)"],@[@"$$",@"$$"],
                                            @[@"{",@"}"],@[@"[",@"]"],@[@"(",@")"],@[@"$",@"$"]]) {
            NSString *left=pair[0], *right=pair[1];
            if (offset>=left.length && texHasAt(text,left,offset-left.length) && texHasAt(text,right,offset) &&
                !texEscapedAt(text,offset-left.length) && !texLiteralAt(text,offset-left.length)) {
                [super insertText:@"" replacementRange:NSMakeRange(offset-left.length,left.length+right.length)];
                return;
            }
        }
    }
    [super deleteBackward:sender];
}
- (void)drawViewBackgroundInRect:(NSRect)dirty {
    [super drawViewBackgroundInRect:dirty];
    if (self != self.project.source || !self.project.loaded) return;
    NSRect area = NSIntersectionRect(self.bounds,dirty);
    [BLRGB(0xF5F7F9) setFill];
    NSRectFill(NSIntersectionRect(area,NSMakeRect(0,0,BLTeXGutterWidth,NSHeight(self.bounds))));
    NSLayoutManager *lm = self.layoutManager;
    NSPoint origin = self.textContainerOrigin;
    NSRect visible = NSOffsetRect(area,-origin.x,-origin.y);
    NSRange glyphs = [lm glyphRangeForBoundingRect:visible inTextContainer:self.textContainer];
    NSRange chars = [lm characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    NSUInteger number = lineNumber(self.string,chars.location);
    NSUInteger start = [self.string lineRangeForRange:NSMakeRange(chars.location,0)].location;
    NSRange current = [self.string lineRangeForRange:NSMakeRange(MIN(self.string.length,self.selectedRange.location),0)];
    NSFont *font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
    NSUInteger index = self.project.currentIssue;
    NSDictionary *issue = index < self.project.issues.count ? self.project.issues[index] : nil;
    NSUInteger errorLine = [issue[@"file"] isEqual:self.project.active] ? [issue[@"line"] unsignedIntegerValue] : 0;
    while (start <= self.string.length && start <= NSMaxRange(chars)) {
        if ([self.project.hiddenCharacters containsIndex:start] && start < self.string.length) {
            start=NSMaxRange([self.string lineRangeForRange:NSMakeRange(start,0)]); number++; continue;
        }
        NSRect row = start == self.string.length ? lm.extraLineFragmentRect :
            [lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:start] effectiveRange:NULL];
        row = NSOffsetRect(row,0,origin.y);
        BOOL here = current.location == start;
        BOOL error = number == errorLine;
        if (error || (here && self.window.firstResponder == self && !self.selectedRange.length)) {
            [BLRGB(error ? 0xFFF2F0 : 0xF0F7F5) setFill];
            NSRectFill(NSIntersectionRect(area,NSMakeRect(BLTeXGutterWidth,NSMinY(row),NSWidth(self.bounds)-BLTeXGutterWidth,NSHeight(row))));
        }
        NSArray *diagnostics=self.project.gutterIssues[@(start)];
        if (diagnostics.count) {
            BOOL failed=[diagnostics.firstObject[@"error"] boolValue];
            [BLRGB(failed ? 0xB63731 : 0x97630E) setFill];
            NSRect mark=NSMakeRect(BLTeXDiagnosticColumn+2,round(NSMidY(row))-3,6,6);
            if (failed) [[NSBezierPath bezierPathWithOvalInRect:mark] fill];
            else {
                NSBezierPath *triangle=[NSBezierPath bezierPath];
                [triangle moveToPoint:NSMakePoint(NSMidX(mark),NSMinY(mark))];
                [triangle lineToPoint:NSMakePoint(NSMaxX(mark),NSMaxY(mark))];
                [triangle lineToPoint:NSMakePoint(NSMinX(mark),NSMaxY(mark))];
                [triangle closePath]; [triangle fill];
            }
        }
        if (self.project.regions[@(start)]) {
            NSString *sign=[self.project.closedRegions containsIndex:start] ? @"▸" : @"▾";
            [sign drawAtPoint:NSMakePoint(3,NSMinY(row)+1) withAttributes:@{NSFontAttributeName:font, NSForegroundColorAttributeName:green()}];
        }
        NSString *value = @(number).stringValue;
        NSDictionary *attrs = @{NSFontAttributeName:font,NSForegroundColorAttributeName:error ? BLRGB(0xBA3C35) : here ? green() : BLRGB(0x8493A1)};
        [value drawAtPoint:NSMakePoint(BLTeXDiagnosticColumn-3-[value sizeWithAttributes:attrs].width,NSMinY(row)+2) withAttributes:attrs];
        if (start == self.string.length) break;
        start = NSMaxRange([self.string lineRangeForRange:NSMakeRange(start,0)]);
        if (start == self.string.length && ![NSCharacterSet.newlineCharacterSet characterIsMember:[self.string characterAtIndex:start-1]]) break;
        number++;
    }
}
@end

@interface BLTeXTree : NSTableView
@property (nonatomic,weak) BLTeXEditor *project;
@end
@implementation BLTeXTree
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger row = [self rowAtPoint:p];
    if (self==self.project.outline) {
        NSMenu *sections=[self.project sectionCommands:(NSUInteger)row];
        if (sections.numberOfItems) [BLGlassMenu show:sections at:p inView:self];
        return;
    }
    if (self != self.project.tree) return;
    NSDictionary *entry = (NSUInteger)row < self.project.fileRows.count ? self.project.fileRows[row] : nil;
    NSMenu *menu = entry && ![entry[@"folder"] boolValue] ? [self.project fileMenu:entry[@"path"]] :
        [self.project treeMenuForFolder:entry[@"path"]];
    [BLGlassMenu show:menu at:p inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 36 && self.selectedRow >= 0) [NSApp sendAction:self.action to:self.target from:self];
    else [super keyDown:event];
}
@end

@interface BLTeXRow : NSTableRowView
@end
@implementation BLTeXRow
- (NSBackgroundStyle)interiorBackgroundStyle { return NSBackgroundStyleNormal; }
- (void)drawSelectionInRect:(NSRect)dirty {
    (void)dirty;
    [BLRGB(0xDCEDE6) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,5,1) xRadius:5 yRadius:5] fill];
}
@end

@interface BLTeXDivider : NSView
@property (nonatomic,weak) BLTeXEditor *project;
@end
@implementation BLTeXDivider
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.resizeLeftRightCursor]; }
- (void)mouseDown:(NSEvent *)event { if (event.clickCount==2) [self.project resetSplit:nil]; }
- (void)mouseDragged:(NSEvent *)event {
    [self.project resizeSplit:[self.project convertPoint:event.locationInWindow fromView:nil].x];
}
- (void)drawRect:(NSRect)dirty {
    [rule() setFill]; NSRectFill(NSIntersectionRect(self.bounds,dirty));
    [BLRGB(0x96A5B2) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(2,NSMidY(self.bounds)-16,2,32) xRadius:1 yRadius:1] fill];
}
@end

@interface BLTeXPDF : PDFView
@property (nonatomic,weak) BLTeXEditor *project;
@end
@implementation BLTeXPDF
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self=[super initWithFrame:frame])) {
        self.minScaleFactor=minPreviewScale;
        self.maxScaleFactor=maxPreviewScale;
    }
    return self;
}
- (void)zoomIn:(id)sender {
    (void)sender;
    setPreviewScale(self,self.scaleFactor*M_SQRT2);
}
- (void)zoomOut:(id)sender {
    (void)sender;
    setPreviewScale(self,self.scaleFactor/M_SQRT2);
}
- (NSView *)hitTest:(NSPoint)point {
    NSView *hit = [super hitTest:point];
    NSEvent *event = self.window.currentEvent ?: NSApp.currentEvent;
    BOOL context = event.type == NSEventTypeRightMouseDown ||
        (event.type == NSEventTypeLeftMouseDown && (event.modifierFlags & NSEventModifierFlagControl));
    BOOL jump=event.type==NSEventTypeLeftMouseDown && event.clickCount==2 && self.project.map &&
        !(event.modifierFlags & (NSEventModifierFlagOption|NSEventModifierFlagCommand|NSEventModifierFlagShift));
    return (context || jump) && hit ? self : hit;
}
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    NSMenu *menu = actions(@"PDF");
    item(menu,@"Copy",@"doc.on.doc",self,@selector(copy:)).enabled = self.currentSelection.string.length > 0;
    item(menu,@"Select All",nil,self,@selector(selectAll:));
    item(menu,@"Find selection in source",@"chevron.left",self.project,@selector(findInSource:)).enabled = self.currentSelection.string.length > 0;
    if (self.project.discussionAction && !self.project.readOnly) {
        NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
        PDFPage *page=[self pageForPoint:p nearest:NO];
        if (page) item(menu,@"Comment on an area…",@"rectangle.dashed",self.project,@selector(runDiscussion:)).representedObject=
            [NSString stringWithFormat:@"page:%lu",[self.document indexForPage:page]+1];
    }
    item(menu,@"Search PDF…",@"magnifyingglass",self.project,@selector(searchPDF:));
    item(menu,@"Go to Page…",@"number",self.project,@selector(goToPDFPage:));
    item(menu,@"PDF Statistics…",@"chart.bar",self.project,@selector(pdfStatistics:));
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Zoom In",@"plus.magnifyingglass",self,@selector(zoomIn:));
    item(menu,@"Zoom Out",@"minus.magnifyingglass",self,@selector(zoomOut:));
    item(menu,@"Export PDF…",@"arrow.down.doc",self.project,@selector(exportPDF:));
    item(menu,@"Print PDF…",@"printer",self.project,@selector(printPDF:));
    [BLGlassMenu show:menu at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else if (event.clickCount==2 && self.project.map && !(event.modifierFlags & (NSEventModifierFlagOption|NSEventModifierFlagCommand|NSEventModifierFlagShift)))
        [self.project syncPoint:[self convertPoint:event.locationInWindow fromView:nil] inPDF:self];
    else [super mouseDown:event];
}
@end

@interface BLTeXTabButton : BLTeXButton
@property (nonatomic,copy) NSString *path;
@property (nonatomic,weak) BLTeXEditor *project;
@end
@implementation BLTeXTabButton
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    [BLGlassMenu show:[self.project fileMenu:self.path] at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags&NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
@end

@interface BLTeXTab : NSView
@property (nonatomic,strong) BLTeXTabButton *nameButton,*closeButton;
@end
@implementation BLTeXTab
@end

@implementation BLTeXEditor
#import "texinlinechecks.inc"
#import "textabs.inc"
#import "texedit.inc"
#import "textoolbar.inc"
#import "texnavigation.inc"
#import "textools.inc"
#import "texreports.inc"
#import "texdiagnostics.inc"
#import "texbuilds.inc"
#import "texcompletion.inc"
- (BOOL)isFlipped { return YES; }

+ (NSString *)starterSource {
    return @"\\documentclass[11pt]{article}\n"
           @"\\usepackage{amsmath}\n"
           @"\\usepackage{graphicx}\n\n"
           @"\\title{Untitled document}\n"
           @"\\author{}\n"
           @"\\date{}\n\n"
           @"\\begin{document}\n"
           @"\\maketitle\n\n"
           @"\\section{Introduction}\n"
           @"Write your first paragraph here.\n\n"
           @"\\end{document}\n";
}

+ (NSString *)projectForURL:(NSURL *)url error:(NSError **)error {
    BLFiles *files = readFiles(url,error);
    if (!files) return nil;
    NSString *main = chooseMain(files);
    if (!main) {
        if (error) *error = projectError(@"Choose a .tex or .ltx file, a project folder or a ZIP containing a main file.");
        return nil;
    }
    return packProject(files,main,@"Automatic");
}

+ (NSString *)mainSourceForProject:(NSString *)serialized {
    NSDictionary *payload = parseProject(serialized);
    if (!payload) return nil;
    return decodeText([[NSData alloc] initWithBase64EncodedString:payload[@"files"][payload[@"main"]] options:0]);
}

- (BLTeXButton *)button:(NSString *)name image:(NSString *)symbol action:(SEL)action {
    BLTeXButton *button = [[BLTeXButton alloc] initWithFrame:NSZeroRect];
    button.title = symbol ? @"" : name;
    if (symbol) button.image = icon(symbol);
    button.imagePosition = symbol ? NSImageOnly : NSNoImage;
    BLUseInterfaceType(button,13);
    button.bordered = NO;
    button.toolTip = name;
    button.cell.lineBreakMode = NSLineBreakByTruncatingTail;
    button.target = self;
    button.action = action;
    button.contentTintColor = slate();
    [button setAccessibilityLabel:name];
    [self addSubview:button];
    return button;
}

- (NSScrollView *)scrollWithView:(NSView *)document {
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,350,400)];
    scroll.drawsBackground = NO;
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.documentView = document;
    [self addSubview:scroll];
    return scroll;
}

- (NSTableView *)list:(NSString *)name {
    BLTeXTree *table = [BLTeXTree new];
    table.project = self;
    table.headerView = nil;
    table.style = NSTableViewStylePlain;
    table.rowHeight = 29;
    table.intercellSpacing = NSZeroSize;
    table.backgroundColor = NSColor.clearColor;
    table.focusRingType = NSFocusRingTypeNone;
    table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    table.autoresizingMask = NSViewWidthSizable;
    NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:name];
    column.minWidth = 30;
    [table addTableColumn:column];
    [table setAccessibilityLabel:name];
    table.dataSource = self;
    table.delegate = self;
    table.target = self;
    table.action = @selector(rowAction:);
    return table;
}

- (NSTextView *)editor:(BOOL)editable {
    BLTeXText *text = [[BLTeXText alloc] initWithFrame:NSMakeRect(0,0,350,400)];
    text.project = self;
    text.richText = NO;
    text.editable = editable;
    text.selectable = YES;
    text.importsGraphics = NO;
    text.usesFontPanel = NO;
    text.allowsUndo = editable;
    text.usesFindBar = NO;
    text.automaticQuoteSubstitutionEnabled = NO;
    text.automaticDashSubstitutionEnabled = NO;
    text.automaticTextReplacementEnabled = NO;
    text.automaticSpellingCorrectionEnabled = NO;
    text.automaticTextCompletionEnabled = NO;
    text.continuousSpellCheckingEnabled = NO;
    text.automaticLinkDetectionEnabled = NO;
    text.smartInsertDeleteEnabled = NO;
    text.usesAdaptiveColorMappingForDarkAppearance = NO;
    text.font = [NSFont monospacedSystemFontOfSize:editable ? self.sourceSize : 12 weight:NSFontWeightRegular];
    text.textColor = BLRGB(0x243542);
    text.insertionPointColor = slate();
    text.selectedTextAttributes = @{NSBackgroundColorAttributeName:BLRGB(0xCDE8DD),NSForegroundColorAttributeName:BLRGB(0x173E30)};
    text.backgroundColor = NSColor.whiteColor;
    text.verticallyResizable = YES;
    text.horizontallyResizable = NO;
    text.autoresizingMask = NSViewWidthSizable;
    text.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    text.minSize = NSZeroSize;
    (void)text.layoutManager;
    text.textContainer.widthTracksTextView = YES;
    text.textContainer.containerSize = NSMakeSize(350,CGFLOAT_MAX);
    text.textContainer.lineFragmentPadding = 0;
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineSpacing = editable ? 3 : 2;
    style.lineBreakMode = NSLineBreakByCharWrapping;
    style.defaultTabInterval = 32;
    style.tabStops = @[];
    text.defaultParagraphStyle = style;
    text.textContainerInset = NSMakeSize(editable ? BLTeXGutterWidth-9 : 13,14);
    [text setAccessibilityLabel:editable ? @"LaTeX source" : @"Compiler log"];
    return text;
}

- (instancetype)initWithFrame:(NSRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    self.compiler = [BLTeXCompiler new];
    self.split = 0.52;
    self.sourceUndo = [NSUndoManager new];
    self.sourceSize = [NSUserDefaults.standardUserDefaults doubleForKey:@"TeXSourceSize"];
    if (self.sourceSize<10 || self.sourceSize>24) self.sourceSize = 12.5;
    self.source = [self editor:YES];
    self.sourceScroll = [self scrollWithView:self.source];
    [self makeSourceTabs];
    self.sourceIssueButton=[self button:@"Source diagnostics" image:@"exclamationmark.triangle" action:@selector(showSourceIssues:)];
    self.sourceIssueButton.hidden=YES;
    self.source.delegate = self;
    self.source.layoutManager.delegate=self;
    self.log = [self editor:NO];
    self.logScroll = [self scrollWithView:self.log];
    self.tree = [self list:@"Project files"];
    self.filesScroll = [self scrollWithView:self.tree];
    self.outline = [self list:@"File outline"];
    self.outlineScroll = [self scrollWithView:self.outline];
    self.asset = [NSImageView new];
    self.asset.imageScaling = NSImageScaleProportionallyDown;
    self.pdf = [[BLTeXPDF alloc] initWithFrame:NSMakeRect(0,0,390,480)];
    ((BLTeXPDF *)self.pdf).project = self;
    self.pdf.displayMode = kPDFDisplaySinglePageContinuous;
    self.pdf.autoScales = YES;
    self.pdf.backgroundColor = BLRGB(0xE8ECF0);
    self.pdf.pageBreakMargins = NSEdgeInsetsMake(12,12,12,12);
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(pageChanged:) name:PDFViewPageChangedNotification object:self.pdf];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(updatePreviewScale:) name:PDFViewScaleChangedNotification object:self.pdf];
    BLTeXDivider *divider = [BLTeXDivider new];
    divider.project = self;
    self.divider = divider;
    self.fileTitle = label(@"Files",14,slate());
    self.outlineTitle = label(@"File outline",14,slate());
    self.position = label(@"",12,slate());
    self.sourceCount = [self button:@"Source count" image:nil action:@selector(showCounts:)];
    BLUseInterfaceFont(self.sourceCount,[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular]);
    self.sourceCount.toolTip = @"Count words, characters or lines in this source file or selection";
    self.countMetric = MIN(3,MAX(0,[NSUserDefaults.standardUserDefaults integerForKey:@"TeXSourceCount"]));
    self.status = label(@"",12,slate());
    self.pages = label(@"",12,slate());
    self.pages.alignment = NSTextAlignmentCenter;
    self.empty = label(@"PDF preview",18,slate());
    self.emptyDetail = label(@"Choose Compile to typeset your project.",13,slate());
    self.empty.alignment = self.emptyDetail.alignment = NSTextAlignmentCenter;
    self.emptyOutline = label(@"No sections in this file",12,muted());
    self.emptyIcon = [NSImageView imageViewWithImage:icon(@"doc.text")];
    self.emptyIcon.imageScaling = NSImageScaleProportionallyUpOrDown;
    self.emptyIcon.contentTintColor = BLRGB(0x8095A4);
    for (NSView *view in @[self.asset,self.pdf,self.divider,self.fileTitle,self.outlineTitle,self.position,
                           self.status,self.pages,self.empty,self.emptyDetail,self.emptyIcon,self.emptyOutline]) [self addSubview:view];
    self.add = [self button:@"New file" image:@"doc.badge.plus" action:@selector(newFile:)];
    self.upload = [self button:@"Add files or folders" image:@"arrow.up.to.line" action:@selector(importProject:)];
    self.projectSearch = [self button:@"Search project" image:@"magnifyingglass" action:@selector(searchProject:)];
    self.clearResults = [self button:@"Show file outline" image:@"xmark" action:@selector(resetOutline:)];
    self.sidebar = [self button:@"Project files and outline" image:@"sidebar.left" action:@selector(toggleSidebar:)];
    self.filename = [self button:@"main.tex" image:@"chevron.down" action:@selector(showProjectMenu:)];
    self.filename.imagePosition = NSImageTrailing;
    self.filename.alignment = NSTextAlignmentLeft;
    self.undo = [self button:@"Undo" image:@"arrow.uturn.backward" action:@selector(undo:)];
    self.redo = [self button:@"Redo" image:@"arrow.uturn.forward" action:@selector(redo:)];
    self.insert = [self button:@"Insert LaTeX" image:@"plus.circle" action:@selector(showInsert:)];
    self.search = [self button:@"Find and replace" image:@"magnifyingglass" action:@selector(searchFile:)];
    self.comment = [self button:@"Toggle source comment (⌘/)" image:@"percent" action:@selector(commentLines:)];
    self.sourceOverflow = [self button:@"More source tools" image:@"chevron.right.2" action:@selector(showSourceOverflow:)];
    self.sourceOverflow.overflowHint=YES;
    self.compileButton = [self button:@"Compile" image:nil action:@selector(compile:)];
    self.compileButton.primary = YES;
    self.settings = [self button:@"Compiler settings" image:@"chevron.down" action:@selector(showCompilerMenu:)];
    self.logs = [self button:@"Logs and errors" image:@"doc.text.magnifyingglass" action:@selector(toggleLog:)];
    self.download = [self button:@"Export PDF" image:@"arrow.down.to.line" action:@selector(exportPDF:)];
    self.layoutButton = [self button:@"Layout" image:@"rectangle.split.2x1" action:@selector(showLayout:)];
    self.previous = [self button:@"Previous page" image:@"chevron.up" action:@selector(pageAction:)];
    self.next = [self button:@"Next page" image:@"chevron.down" action:@selector(pageAction:)];
    self.zoomOut = [self button:@"Zoom out" image:@"minus" action:@selector(pageAction:)];
    self.zoomIn = [self button:@"Zoom in" image:@"plus" action:@selector(pageAction:)];
    self.fit = [self button:@"Fit to preview" image:@"arrow.up.left.and.arrow.down.right" action:@selector(pageAction:)];
    self.zoomPercent = [NSTextField textFieldWithString:@"100%"];
    self.zoomPercent.usesSingleLineMode = YES;
    self.zoomPercent.alignment = NSTextAlignmentCenter;
    self.zoomPercent.delegate = self;
    self.zoomPercent.toolTip = @"Enter a zoom percentage from 10% to 1000%.";
    [self.zoomPercent setAccessibilityLabel:@"PDF zoom percentage"];
    BLUseInterfaceFont(self.zoomPercent,[NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular]);
    BLStyleInput(self.zoomPercent);
    [self addSubview:self.zoomPercent];
    self.searchQueue = [NSOperationQueue new];
    self.searchQueue.maxConcurrentOperationCount = 1;
    self.searchQueue.qualityOfService = NSQualityOfServiceUserInitiated;
    self.projectQuery = [NSTextField textFieldWithString:@""];
    self.projectQuery.placeholderString = @"Find in project";
    self.query = [NSTextField textFieldWithString:@""];
    self.query.placeholderString = @"Find";
    self.replacement = [NSTextField textFieldWithString:@""];
    self.replacement.placeholderString = @"Replace with";
    for (NSTextField *field in @[self.query,self.replacement,self.projectQuery]) {
        field.delegate = self;
        BLUseInterfaceType(field,13);
        BLStyleInput(field);
        field.usesSingleLineMode = YES;
        [field setAccessibilityLabel:field.placeholderString];
        [self addSubview:field];
    }
    self.matchCount = label(@"",11,muted());
    self.matchCount.alignment = NSTextAlignmentCenter;
    BLUseInterfaceFont(self.matchCount,[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular]);
    [self addSubview:self.matchCount];
    self.findExpand = [self button:@"Show replace" image:@"chevron.right" action:@selector(findAction:)];
    self.findPrevious = [self button:@"Previous match" image:@"chevron.up" action:@selector(findAction:)];
    self.findNext = [self button:@"Next match" image:@"chevron.down" action:@selector(findAction:)];
    self.findClose = [self button:@"Close search" image:@"xmark" action:@selector(findAction:)];
    self.findCase = [self button:@"Search options" image:@"slider.horizontal.3" action:@selector(findAction:)];
    self.findReplace = [self button:@"Replace" image:nil action:@selector(findAction:)];
    self.findReplaceAll = [self button:@"All" image:nil action:@selector(findAction:)];
    self.findReplaceAll.toolTip = @"Replace all";
    self.errorIcon = [NSImageView imageViewWithImage:icon(@"exclamationmark.circle.fill")];
    self.errorIcon.contentTintColor = BLRGB(0xB43831);
    self.errorLocation = label(@"",13,BLRGB(0x9C3129));
    self.errorLocation.lineBreakMode = NSLineBreakByTruncatingMiddle;
    self.errorDetail = [NSTextField wrappingLabelWithString:@""];
    BLUseInterfaceType(self.errorDetail,13);
    self.errorDetail.textColor = BLRGB(0x56332E);
    self.errorDetail.maximumNumberOfLines = 4;
    self.errorButton = BLActionButton(@"Go to line",self,@selector(nextIssue:),NO);
    self.repairButton = BLActionButton(@"Fix & compile",self,@selector(repairIssue:),YES);
    for (NSView *view in @[self.errorLocation,self.errorIcon,self.errorDetail,self.errorButton,self.repairButton])
        [self addSubview:view];
    [self registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
    [self updateControls];
    return self;
}


#pragma mark - Workspace layout

- (void)layout {
    [super layout];
    CGFloat w = MAX(1,NSWidth(self.bounds)), h = MAX(1,NSHeight(self.bounds));
    BOOL side = self.sidePreference > 0 ? w >= 575 : self.sidePreference == 0 && w >= 965;
    CGFloat preferredWidth=self.requestedSideWidth ?: MIN(248,MAX(189,round(w*.178)));
    CGFloat left=self.sideWidth=side ? MIN(MAX(120,preferredWidth),MAX(120,w-385)) : 0;
    CGFloat available = w-left;
    BOOL split = self.layoutMode == 0 && available >= 704;
    BOOL editor = split || (self.layoutMode != 2 && (self.layoutMode == 1 || !self.preferPDF));
    BOOL preview = split || !editor;
    CGFloat x = self.previewStart = split ? left + MAX(330,MIN(available-315,round(available*self.split))) : editor ? w : left;
    CGFloat previewW = w-x;
    CGFloat bodyH = MAX(1,h-75);
    NSRect leftFrame = NSMakeRect(left,43,MAX(1,x-left-(split ? 6 : 0)),bodyH);
    NSRect rightFrame = NSMakeRect(x,43,MAX(1,previewW),bodyH);
    CGFloat tabHeight=editor && self.openTabs.count && bodyH>=70 ? 34 : 0;
    self.tabScroll.hidden=tabHeight==0;
    if (tabHeight) {
        self.tabScroll.frame=NSMakeRect(left,43,NSWidth(leftFrame),tabHeight);
        [self layoutSourceTabs];
        leftFrame.origin.y+=tabHeight;
        leftFrame.size.height-=tabHeight;
    }
    self.divider.hidden = !split;
    self.divider.frame = NSMakeRect(x-6,43,6,bodyH);
    self.sourceScroll.hidden = !editor || self.asset.image != nil;
    self.asset.hidden = !editor || !self.asset.image;
    self.logScroll.hidden = !preview || !self.showLogs;
    self.pdf.hidden = !preview || self.showLogs || !self.renderedPDF;
    if (self.thumbs) {
        self.thumbs.hidden=self.pdf.hidden || previewW<380;
        if (!self.thumbs.hidden) {
            self.thumbs.frame=NSMakeRect(x,43,105,bodyH);
            rightFrame.origin.x+=105; rightFrame.size.width-=105;
        }
    }
    BOOL find = editor && self.finding && !self.sourceScroll.hidden;
    BOOL replace = find && self.replacing && self.source.editable;
    for (NSView *v in @[self.query,self.findPrevious,self.findNext,self.findClose,self.findCase,self.matchCount]) v.hidden = !find;
    self.findExpand.hidden = !find || !self.source.editable;
    for (NSView *v in @[self.replacement,self.findReplace,self.findReplaceAll]) v.hidden = !replace;
    if (find) {
        CGFloat maxX = NSMaxX(leftFrame)-6;
        CGFloat fieldX = self.findExpand.hidden ? left+9 : left+33;
        CGFloat countW = NSWidth(leftFrame)>440 ? 78 : 55;
        self.findExpand.frame = NSMakeRect(left+4,48+tabHeight,26,27);
        self.query.frame = NSMakeRect(fieldX,49+tabHeight,maxX-118-countW-fieldX,26);
        self.matchCount.frame = NSMakeRect(maxX-118-countW,53+tabHeight,countW,18);
        self.findCase.frame = NSMakeRect(maxX-114,48+tabHeight,28,27);
        self.findPrevious.frame = NSMakeRect(maxX-85,48+tabHeight,28,27);
        self.findNext.frame = NSMakeRect(maxX-56,48+tabHeight,28,27);
        self.findClose.frame = NSMakeRect(maxX-27,48+tabHeight,27,27);
        self.replacement.frame = NSMakeRect(fieldX,80+tabHeight,maxX-120-fieldX,26);
        self.findReplace.frame = NSMakeRect(maxX-114,79+tabHeight,70,27);
        self.findReplaceAll.frame = NSMakeRect(maxX-42,79+tabHeight,42,27);
        CGFloat offset = replace ? 70 : 38;
        leftFrame.origin.y += offset;
        leftFrame.size.height = MAX(1,leftFrame.size.height-offset);
    }
    if (editor) { self.sourceScroll.frame = leftFrame; self.asset.frame = NSInsetRect(leftFrame,12,12); }
    BOOL error = preview && self.showLogs && self.issues.count && bodyH >= 114;
    for (NSView *view in @[self.errorIcon,self.errorLocation,self.errorDetail,self.errorButton]) view.hidden = !error;
    BOOL repair = error && !self.readOnly && !self.brokenProject && self.currentIssue < self.issues.count &&
        self.issues[self.currentIssue][@"insert"] != nil;
    self.repairButton.hidden = !repair;
    self.repairButton.enabled = !self.busy;
    if (preview) {
        if (!NSEqualRects(self.pdf.frame,rightFrame)) {
            // PDFKit can re-center its scroll view during a pane resize.
            // Keep the page point and the scale of a manually zoomed preview.
            BLPreviewAnchor anchor = previewAnchor(self.pdf);
            self.pdf.frame = rightFrame;
            if (!anchor.fit && self.pdf.document.pageCount) restorePreview(self.pdf,anchor);
        }
        if (error) {
            self.errorIcon.frame = NSMakeRect(x+14,58,17,17);
            BOOL stacked = repair && previewW < 465 && bodyH >= 155;
            CGFloat buttons = repair ? 236 : 108;
            self.errorLocation.frame = NSMakeRect(x+37,57,MAX(1,previewW-59-(stacked ? 0 : buttons)),20);
            self.errorButton.frame = NSMakeRect(w-13-buttons,52,108,29);
            if (repair) self.repairButton.frame = NSMakeRect(w-133,52,120,29);
            CGFloat textWidth = MAX(1,previewW-30);
            CGFloat height = ceil([self.errorDetail.cell cellSizeForBounds:NSMakeRect(0,0,textWidth,100)].height);
            CGFloat extra = stacked ? 31 : 0;
            height = MAX(18,MIN(MIN(68,bodyH-90-extra),height));
            self.errorDetail.frame = NSMakeRect(x+14,stacked ? 82 : 90,textWidth,height);
            if (stacked) {
                [self.errorButton setFrameOrigin:NSMakePoint(x+14,90+height)];
                [self.repairButton setFrameOrigin:NSMakePoint(x+130,90+height)];
            }
            rightFrame.origin.y += height+62+extra;
            rightFrame.size.height -= height+62+extra;
        }
        self.logScroll.frame = rightFrame;
    }
    if (self.sourceScroll.hidden && self.window.firstResponder == self.source) {
        NSView *focus = !preview ? nil : (self.showLogs ? (NSView *)self.log : (NSView *)self.pdf);
        if (![self.window makeFirstResponder:focus]) [self.window makeFirstResponder:nil];
    }
    for (NSView *v in @[self.empty,self.emptyDetail,self.emptyIcon]) v.hidden = !preview || self.showLogs || self.renderedPDF;
    self.empty.frame = NSMakeRect(x+5,NSMidY(rightFrame),MAX(0,previewW-10),25);
    self.emptyDetail.frame = NSMakeRect(x+5,NSMidY(rightFrame)+30,MAX(0,previewW-10),20);
    self.emptyIcon.frame = NSMakeRect(NSMidX(rightFrame)-18,NSMidY(rightFrame)-47,36,36);
    for (NSView *v in @[self.fileTitle,self.add,self.upload,self.projectSearch,self.filesScroll,
                         self.outlineTitle,self.outlineScroll]) v.hidden = !side;
    self.emptyOutline.hidden = !side || self.outlineRows.count;
    self.projectQuery.hidden = !side || !self.liveSearch;
    self.outlineTitle.hidden = !side || self.liveSearch;
    self.projectSearch.active = self.liveSearch;
    self.clearResults.hidden = !side || !self.liveSearch;
    if (side) {
        CGFloat mid = round(h*0.54);
        self.fileTitle.frame = NSMakeRect(14,11,left-103,22);
        self.add.frame = NSMakeRect(left-91,7,28,29);
        self.upload.frame = NSMakeRect(left-63,7,28,29);
        self.projectSearch.frame = NSMakeRect(left-35,7,28,29);
        self.filesScroll.frame = NSMakeRect(0,48,left-1,MAX(1,mid-54));
        self.outlineTitle.frame = NSMakeRect(14,mid+10,left-50,20);
        self.projectQuery.frame = NSMakeRect(8,mid+6,left-46,26);
        self.clearResults.frame = NSMakeRect(left-35,mid+5,28,29);
        self.outlineScroll.frame = NSMakeRect(0,mid+38,left-1,MAX(1,h-mid-40));
        self.emptyOutline.frame = NSMakeRect(14,mid+43,left-25,20);
        self.tree.tableColumns.firstObject.width = self.filesScroll.contentSize.width;
        self.outline.tableColumns.firstObject.width = self.outlineScroll.contentSize.width;
    }

    CGFloat compileX = split ? x+9 : w-(available < 455 ? (self.issues.count ? 201 : 174) : 233);
    self.compileButton.frame = NSMakeRect(compileX,6,96,30);
    self.settings.frame = NSMakeRect(compileX+98,6,26,30);
    self.layoutButton.frame = NSMakeRect(w-38,6,30,30);
    self.logs.hidden = available < 455 && !self.issues.count;
    self.download.hidden = !split && available < 515;
    self.logs.frame = NSMakeRect(compileX+128,6,29,30);
    self.download.frame = NSMakeRect(compileX+158,6,29,30);
    self.sidebar.frame = NSMakeRect(left+6,6,30,30);
    self.sidebar.active = side;
    CGFloat right = split ? x-12 : compileX-7;
    right=[self placeSourceButtons:right left:left visible:editor];
    self.filename.frame = NSMakeRect(left+43,6,MAX(0,MIN(260,right-left-47)),30);
    self.position.hidden = !editor || self.hideProgress;
    self.position.toolTip = self.root;
    self.sourceIssueButton.hidden=!editor || !self.sourceIssues.count;
    CGFloat issueWidth=self.sourceIssueButton.hidden ? 0 : 32;
    self.sourceIssueButton.frame=NSMakeRect(x-37,h-28,29,24);
    self.sourceCount.hidden = self.hideProgress || !editor || !isSource(self.active) || x-left-issueWidth < 245;
    CGFloat countWidth = self.sourceCount.hidden ? 0 : MIN(x-left-116-issueWidth,MAX(76,ceil([self.sourceCount.title
        sizeWithAttributes:@{NSFontAttributeName:self.sourceCount.font}].width)+19));
    self.sourceCount.frame = NSMakeRect(x-countWidth-10-issueWidth,h-28,countWidth,24);
    self.position.frame = NSMakeRect(left+12,h-24,MAX(1,x-left-28-countWidth-issueWidth),18);
    self.status.hidden = !preview;
    BOOL pdfControls = preview && !self.showLogs && self.renderedPDF;
    CGFloat percentageWidth = ceil(60*MAX(1,BLInterfaceScale()));
    CGFloat controlsWidth = 199+percentageWidth;
    CGFloat pX = w-controlsWidth;
    self.status.frame = NSMakeRect(x+9,h-24,MAX(0,previewW-(pdfControls ? controlsWidth+16 : 18)),18);
    for (NSView *v in @[self.previous,self.next,self.pages,self.zoomOut,self.zoomPercent,self.zoomIn,self.fit])
        v.hidden = !pdfControls;
    if (self.hideProgress) self.pages.hidden = YES;
    self.previous.frame = NSMakeRect(pX,h-29,26,26);
    self.pages.frame = NSMakeRect(pX+27,h-24,52,18);
    self.next.frame = NSMakeRect(pX+80,h-29,26,26);
    self.zoomOut.frame = NSMakeRect(pX+112,h-29,25,26);
    self.zoomPercent.frame = NSMakeRect(pX+139,h-28,percentageWidth,24);
    self.zoomIn.frame = NSMakeRect(NSMaxX(self.zoomPercent.frame)+2,h-29,25,26);
    self.fit.frame = NSMakeRect(NSMaxX(self.zoomIn.frame)+2,h-29,25,26);
    [self updatePreviewScale:nil];
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty {
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    [NSColor.whiteColor setFill]; NSRectFill(NSIntersectionRect(self.bounds,dirty));
    [panel() setFill];
    NSRectFill(NSMakeRect(0,0,self.sideWidth,h));
    NSRectFill(NSMakeRect(self.sideWidth,h-31,w-self.sideWidth,31));
    if (!self.showLogs && self.previewStart < w) {
        [BLRGB(0xE8ECF0) setFill]; NSRectFill(NSMakeRect(self.previewStart,43,w-self.previewStart,MAX(0,h-75)));
    }
    if (!self.errorIcon.hidden) {
        CGFloat end = NSMinY(self.logScroll.frame);
        [BLRGB(0xFFF6F4) setFill]; NSRectFill(NSMakeRect(self.previewStart,43,w-self.previewStart,end-43));
        [BLRGB(0xF2DAD6) setFill]; NSRectFill(NSMakeRect(self.previewStart,end-1,w-self.previewStart,1));
    }
    if (!self.query.hidden) {
        CGFloat start=self.tabScroll.hidden ? 43 : NSMaxY(self.tabScroll.frame);
        CGFloat end = NSMinY(self.sourceScroll.frame);
        [BLRGB(0xF8FAFB) setFill];
        NSRectFill(NSMakeRect(self.sideWidth,start,NSWidth(self.sourceScroll.frame),end-start));
        [rule() setFill];
        NSRectFill(NSMakeRect(self.sideWidth,end-1,NSWidth(self.sourceScroll.frame),1));
    }
    [rule() setFill]; NSRectFill(NSMakeRect(0,42,w,1));
    NSRectFill(NSMakeRect(self.sideWidth,h-32,w-self.sideWidth,1));
    if (self.sideWidth) {
        NSRectFill(NSMakeRect(self.sideWidth-1,0,1,h));
        NSRectFill(NSMakeRect(0,round(h*0.54),self.sideWidth,1));
    }
}

- (void)resizeSplit:(CGFloat)x {
    self.split = MAX(0.15,MIN(0.85,(x-self.sideWidth)/MAX(1,NSWidth(self.bounds)-self.sideWidth)));
    self.needsLayout = YES;
}

- (void)toggleSidebar:(NSView *)sender {
    if (NSWidth(self.bounds) < 575) { [self showProjectMenu:sender]; return; }
    self.sidePreference = self.sideWidth ? -1 : 1;
    self.needsLayout = YES;
    [self layoutSubtreeIfNeeded];
    if (self.sideWidth) { reveal(self.filesScroll); reveal(self.outlineScroll); }
}

- (void)showLayout:(NSView *)sender {
    [BLGlassMenu show:self.layoutMenu below:sender];
}
- (NSMenu *)layoutMenu {
    NSMenu *menu = actions(@"Layout");
    NSArray *names = @[@"Split editor and PDF",@"Editor only",@"PDF only"];
    for (NSInteger i=0;i<3;i++) {
        NSMenuItem *layout = item(menu,names[i],@[@"rectangle.split.2x1",@"chevron.left.forwardslash.chevron.right",@"doc.text"][i],self,@selector(setLayoutAction:));
        layout.tag = i;
        layout.enabled = i || NSWidth(self.bounds) >= 704;
        layout.state = self.layoutMode == i ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Customize Toolbar",@"slider.horizontal.3",nil,NULL).submenu=self.toolArrangement;
    item(menu,@"Preview tools",@"rectangle.on.rectangle",nil,NULL).submenu=self.previewMenu;
    item(menu,@"Set pane sizes…",@"ruler",self,@selector(sizePanes:));
    item(menu,@"Reset split",@"arrow.counterclockwise",self,@selector(resetSplit:)).keyEquivalent=@"0";
    menu.itemArray.lastObject.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption;
    item(menu,@"Files and outline",@"sidebar.left",self,@selector(sideAction:));
    NSMenu *sizes = childMenu(menu,@"Source text size",@"textformat.size");
    for (NSNumber *size in @[@10,@11,@12,@12.5,@13,@14,@16,@18,@20,@24]) {
        NSString *title = [NSString stringWithFormat:@"%@ pt%@",size,size.doubleValue==12.5 ? @" (default)" : @""];
        NSMenuItem *row = item(sizes,title,nil,self,@selector(setSourcePointSize:));
        row.representedObject = size;
        row.state = size.doubleValue == self.sourceSize;
    }
    item(menu,@"Source count",@"number",nil,NULL).submenu = self.countMenu;
    item(menu,@"Smart indentation",@"increase.indent",self,@selector(toggleIndentation:)).state =
        ![NSUserDefaults.standardUserDefaults boolForKey:@"TeXPlainReturn"];
    [self addTypingOptions:menu];
    [self addSourceCheckItems:menu];
    item(menu,@"Logs and errors",@"doc.text.magnifyingglass",self,@selector(toggleLog:));
    item(menu,@"Compiler settings",@"gearshape",self,@selector(compilerAction:));
    item(menu,@"Export PDF…",@"arrow.down.doc",self,@selector(exportPDF:)).enabled = !self.brokenProject && !self.readOnly && self.root!=nil;
    return menu;
}
- (void)toggleIndentation:(id)sender {
    (void)sender;
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    [defaults setBool:![defaults boolForKey:@"TeXPlainReturn"] forKey:@"TeXPlainReturn"];
}
- (void)setSourcePointSize:(NSMenuItem *)sender {
    CGFloat size = [sender.representedObject doubleValue];
    if (size<10 || size>24) return;
    self.sourceSize = size;
    [NSUserDefaults.standardUserDefaults setDouble:size forKey:@"TeXSourceSize"];
    self.source.font = [NSFont monospacedSystemFontOfSize:size weight:NSFontWeightRegular];
    [self.source scrollRangeToVisible:self.source.selectedRange];
    [self refreshSource];
}
- (void)sideAction:(id)sender { (void)sender; [self toggleSidebar:self.sidebar]; }
- (void)compilerAction:(id)sender { (void)sender; [self showCompilerMenu:self.settings]; }
- (void)setLayoutAction:(NSMenuItem *)sender {
    self.layoutMode = sender.tag;
    if (!sender.tag && NSWidth(self.bounds)-self.sideWidth < 704) self.sidePreference = -1;
    self.preferPDF = sender.tag == 2;
    self.showLogs = NO;
    self.needsLayout = YES;
    if (sender.tag != 2) [self focusSource];
    [self layoutSubtreeIfNeeded];
    reveal(self.pdf);
    reveal(self.sourceScroll);
}

- (void)updateControls {
    BOOL editable = self.source.editable && !self.readOnly && !self.brokenProject;
    self.add.enabled = self.upload.enabled = !self.readOnly && !self.brokenProject;
    self.undo.enabled = self.add.enabled && self.sourceUndo.canUndo;
    self.redo.enabled = self.add.enabled && self.sourceUndo.canRedo;
    self.insert.enabled = self.comment.enabled = editable;
    self.download.enabled = !self.brokenProject && !self.readOnly && self.root!=nil;
    self.compileButton.enabled = !self.readOnly && !self.brokenProject;
    self.logs.active = self.showLogs;
    self.logs.needsDisplay = YES;
    self.logs.image = icon(self.issues.count ? @"exclamationmark.circle.fill" : @"doc.text.magnifyingglass");
    self.logs.contentTintColor = self.issues.count ? BLRGB(0xBC483B) : slate();
    self.filename.title = self.active.lastPathComponent ?: @"main.tex";
    self.filename.toolTip = self.active;
    self.compileButton.attributedTitle = [[NSAttributedString alloc] initWithString:self.busy ? @"Stop" : self.renderedPDF ? @"Recompile" : @"Compile"
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13*BLInterfaceScale()], NSForegroundColorAttributeName:NSColor.whiteColor}];
    self.compileButton.toolTip = self.busy ? @"Stop compilation" : @"Compile project (⌘Return)";
    self.empty.stringValue = self.busy ? @"Compiling…" : @"PDF preview";
    self.emptyDetail.stringValue = self.busy ? self.root : @"Choose Compile to typeset your project.";
    self.needsLayout = YES;
}

#pragma mark - Project and file navigation

- (void)loadProject:(NSString *)serialized body:(NSString *)body {
    [BLGlassMenu closeCompletionsInTextView:self.source];
    [self.completionIndex removeAllObjects];
    [self stop];
    self.loaded = NO;
    self.syntaxPath=self.syntaxText=nil;
    self.syntax=nil;
    self.syntaxTicket++;
    [self.syntaxQueue cancelAllOperations];
    self.warningRevision=0;
    self.discussionJSON = nil;
    self.fileUndo = [NSMutableDictionary dictionary];
    self.back = [NSMutableArray array];
    self.forward = [NSMutableArray array];
    self.files = [NSMutableDictionary dictionary];
    self.folded = [NSMutableSet set];
    self.selections = [NSMutableDictionary dictionary];
    self.sourceOffsets=[NSMutableDictionary dictionary];
    self.openTabs=[NSMutableArray array];
    self.active = nil;
    self.automatic = self.showLogs = self.preferPDF = self.liveSearch = NO;
    [self cancelProjectSearch];
    self.outline.rowHeight = 29;
    self.query.stringValue = self.replacement.stringValue = self.projectQuery.stringValue = @"";
    self.matchCase = self.wholeWord = self.findCase.active = NO;
    self.layoutMode = 0;
    self.brokenProject = nil;
    [self closePreviews];
    [self clearBoxMarks]; self.showBoxes=NO;
    [self.referencePreview close]; self.referencePreview=nil; self.requestedSideWidth=0;
    [self.isolation cancel]; self.isolation=nil; self.successfulRecord=nil; self.recordTree=nil;
    self.compiler.limits=nil;
    self.priorPDF=nil; self.partial=nil; self.partialOutput=NO; self.buildStats=nil;
    self.buildWarnings=nil; self.settingsData=[NSMutableDictionary dictionary];
    self.revisionBefore=self.revisionAfter=nil; self.savedViewport=nil; self.focusState=nil;
    self.map=nil; self.mappedInputs=nil;
    self.waitingJump=nil;
    self.renderedPDF = nil;
    self.pdf.document = nil;
    self.pdf.autoScales = YES;
    self.log.string = @"";
    self.issues = @[];
    [self refreshSourceIssues];
    self.revision = 1;
    self.renderedRevision = 0;
    self.pdfNeedle = nil;
    NSDictionary *payload = parseProject(serialized);
    BOOL valid = payload != nil;
    NSMutableSet *names = [NSMutableSet set];
    for (NSString *name in payload[@"files"]) {
        NSString *base64 = payload[@"files"][name];
        NSData *data = [base64 isKindOfClass:NSString.class] ? [[NSData alloc] initWithBase64EncodedString:base64 options:0] : nil;
        if (!data || !reservePath(names,name)) { valid = NO; break; }
        self.files[name] = data;
    }
    [self loadSettings:valid ? payload[@"preferences"] : nil];
    [self syncDictionary];
    if (valid) {
        if ([payload[@"discussion"] isKindOfClass:NSString.class]) self.discussionJSON = payload[@"discussion"];
        self.root = payload[@"main"];
        self.engine = [[BLTeXCompiler engines] containsObject:payload[@"engine"]] ? payload[@"engine"] : @"Automatic";
    } else {
        if (serialized.length) self.brokenProject = serialized;
        self.root = @"main.tex";
        self.engine = @"Automatic";
        [self.files removeAllObjects];
        self.files[self.root] = [(body ?: @"") dataUsingEncoding:NSUTF8StringEncoding];
    }
    self.status.textColor = slate();
    self.status.stringValue = self.brokenProject ? @"Unreadable project · read only" : @"Ready to compile";
    [self openPath:self.root];
}

- (BOOL)projectReadable { return !self.brokenProject; }
- (NSString *)serializedProject {
    return self.brokenProject ?: packProjectWithDiscussion(self.files,self.root,self.engine,self.discussionJSON,self.settingsData);
}
- (NSDictionary<NSString *,NSString *> *)reviewSources {
    NSMutableDictionary *result=[NSMutableDictionary dictionary];
    if (self.brokenProject) return result;
    for (NSString *path in self.sourceOrder) if (isSource(path)) {
        NSNumber *override=self.settingsData[@"encodings"][path];
        NSString *text=override ? [[NSString alloc] initWithData:self.files[path] encoding:override.unsignedIntegerValue] : nil;
        result[path]=text ?: decodeText(self.files[path]);
    }
    return result;
}
- (NSString *)discussionPath {
    return self.loaded && self.active && isSource(self.active) && !self.brokenProject ? self.active : nil;
}
- (BOOL)openDiscussionPath:(NSString *)path {
    if (!path.length || !self.files[path] || !isSource(path) || self.brokenProject) return NO;
    [self openPath:path];
    [self focusSource];
    return [self.discussionPath isEqual:path];
}
- (void)runDiscussion:(NSMenuItem *)sender {
    if (self.discussionAction) self.discussionAction(sender.representedObject);
}
- (void)addDiscussionItems:(NSMenu *)menu {
    if (!self.discussionAction || self.brokenProject) return;
    if (!self.readOnly) {
        NSMenuItem *add = item(menu,@"Add Comment…",@"text.bubble",self,@selector(runDiscussion:));
        add.representedObject = @"comment";
        add.enabled = self.discussionPath != nil;
        add.keyEquivalent = @"m";
        add.keyEquivalentModifierMask = NSEventModifierFlagCommand|NSEventModifierFlagOption;
    }
    item(menu,@"Comments",@"bubble.left.and.bubble.right",self,@selector(runDiscussion:)).representedObject = @"comments";
    [menu addItem:NSMenuItem.separatorItem];
}
- (NSString *)mainSource {
    if ([self.root isEqual:self.active]) return [self.source.string copy];
    return decodeText(self.files[self.root]) ?: @"";
}

- (void)setReadOnly:(BOOL)readOnly {
    _readOnly = readOnly;
    self.source.editable = !readOnly && !self.brokenProject && isSource(self.active);
    [self updateControls];
}

- (void)openProject {
    [self focusSource];
    // Called only when entering the editor. Selecting files in the
    // library, reading history and refocusing source never execute TeX.
    if (!self.brokenProject && !self.readOnly && self.root) {
        [self compile:nil];
        self.openingPreview = YES;
    }
}
- (void)focusSource {
    if (self.layoutMode == 2) self.layoutMode = 0;
    self.preferPDF = NO;
    self.needsLayout = YES;
    [self layoutSubtreeIfNeeded];
    if (!self.sourceScroll.hidden) [self.window makeFirstResponder:self.source];
}

- (void)rememberLocation:(NSMutableArray *)stack {
    if (!self.active || !self.files[self.active]) return;
    NSDictionary *here = @{@"path":self.active,@"range":[NSValue valueWithRange:self.source.selectedRange]};
    if ([stack.lastObject isEqual:here]) return;
    [stack addObject:here];
    if (stack.count > 100) [stack removeObjectAtIndex:0];
}
- (void)navigate:(BOOL)back {
    NSMutableArray *stack = back ? self.back : self.forward;
    while (stack.count) {
        NSDictionary *target = stack.lastObject;
        [stack removeLastObject];
        if (!self.files[target[@"path"]]) continue;
        [self rememberLocation:back ? self.forward : self.back];
        self.navigating = YES;
        [self openPath:target[@"path"]];
        self.navigating = NO;
        [self focusSource];
        NSRange range = [target[@"range"] rangeValue];
        if (NSMaxRange(range)<=self.source.string.length) {
            self.source.selectedRange = range;
            [self.source scrollRangeToVisible:range];
        }
        return;
    }
}
- (void)navigateBack:(id)sender { (void)sender; [self navigate:YES]; }
- (void)navigateForward:(id)sender { (void)sender; [self navigate:NO]; }
- (void)retirePath:(NSString *)old replacingWith:(NSString *)path {
    NSMutableArray *unchecked=self.settingsData[@"unchecked"];
    if ([unchecked containsObject:old]) {
        [unchecked removeObject:old];
        if (isMain(path)) [unchecked addObject:path];
    }
    NSUInteger tab=[self.openTabs indexOfObject:old];
    if (tab!=NSNotFound) {
        if (path) self.openTabs[tab]=path;
        else [self.openTabs removeObjectAtIndex:tab];
    }
    if (self.discussionScopeChanged) self.discussionScopeChanged(old,path);
    if (path && isSource(old)==isSource(path)) {
        self.fileUndo[path] = self.fileUndo[old];
        self.sourceOffsets[path]=[old isEqual:self.active] ? NSStringFromPoint(self.sourceScroll.contentView.bounds.origin) : self.sourceOffsets[old];
        self.selections[path] = [old isEqual:self.active] ? [NSValue valueWithRange:self.source.selectedRange] : self.selections[old];
    }
    NSMutableDictionary *encodings=self.settingsData[@"encodings"];
    if (path && encodings[old]) encodings[path]=encodings[old];
    [encodings removeObjectForKey:old];
    [self.fileUndo removeObjectForKey:old];
    [self.sourceOffsets removeObjectForKey:old];
    [self.selections removeObjectForKey:old];
    [self.completionIndex removeObjectForKey:old];
    for (NSMutableArray *stack in @[self.back,self.forward]) {
        for (NSInteger i=(NSInteger)stack.count-1; i>=0; i--) {
            NSDictionary *mark = stack[i];
            if (![mark[@"path"] isEqual:old]) continue;
            if (path) stack[i] = @{@"path":path,@"range":mark[@"range"]};
            else [stack removeObjectAtIndex:i];
        }
    }
}

- (void)openPath:(NSString *)name {
    NSData *data = self.files[name];
    if (!data) return;
    if ([name isEqual:self.active]) { [self focusSource]; return; }
    [BLGlassMenu closeCompletionsInTextView:self.source];
    self.syncSerial++; self.waitingJump=nil;
    if (self.active && self.files[self.active]) {
        self.selections[self.active] = [NSValue valueWithRange:self.source.selectedRange];
        self.sourceOffsets[self.active]=NSStringFromPoint(self.sourceScroll.contentView.bounds.origin);
        if (!self.navigating) {
            [self rememberLocation:self.back];
            [self.forward removeAllObjects];
        }
    }
    // NSTextView clears the current manager when replacing the backing string.
    // Park it first. Undo records remain local to the same file and project.
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshSource) object:nil];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshMatches) object:nil];
    [self.source breakUndoCoalescing];
    self.loaded = NO;
    self.sourceUndo = [NSUndoManager new];
    [self expandEverything];
    self.editingSnippet=nil;
    self.active = name;
    if (![self.openTabs containsObject:name]) [self.openTabs addObject:name];
    self.hits = nil;
    self.lastNeedle = nil;
    for (NSString *folder in self.folded.copy)
        if ([name hasPrefix:[folder stringByAppendingString:@"/"]]) [self.folded removeObject:folder];
    self.finding = self.replacing = NO;
    self.asset.image = isSource(name) ? nil : [[NSImage alloc] initWithData:data];
    self.source.editable = !self.readOnly && !self.brokenProject && isSource(name);
    self.source.textContainerInset = NSMakeSize(BLTeXGutterWidth-9,14);
    NSData *prefix = nil;
    NSStringEncoding encoding = NSUTF8StringEncoding;
    NSString *source = isSource(name) ? decodeSource(data,&encoding,&prefix) : [NSString stringWithFormat:@"%@\n\n%@\n\nThis file is included when the project compiles.",
        name,[NSByteCountFormatter stringFromByteCount:data.length countStyle:NSByteCountFormatterCountStyleFile]];
    NSNumber *override=self.settingsData[@"encodings"][name];
    if (override) {
        NSString *read=[[NSString alloc] initWithData:data encoding:override.unsignedIntegerValue];
        if (read) { source=read; encoding=override.unsignedIntegerValue; prefix=nil; }
    }
    self.sourceEncoding = encoding;
    self.encodingPrefix = prefix;
    self.source.string = self.brokenProject ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : source;
    if (!self.fileUndo[name]) {
        NSUndoManager *manager = [BLTeXFileHistory new];
        manager.levelsOfUndo = 200;
        self.fileUndo[name] = manager;
    }
    self.sourceUndo = self.fileUndo[name];
    [self.source.layoutManager removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:NSMakeRange(0,self.source.string.length)];
    [self.source.layoutManager removeTemporaryAttribute:BLTeXArgumentEnd forCharacterRange:NSMakeRange(0,self.source.string.length)];
    NSRange old = self.selections[name].rangeValue;
    self.source.selectedRange = NSMaxRange(old) <= self.source.string.length ? old : NSMakeRange(0,0);
    [self refreshSourceTabs];
    [self layoutSubtreeIfNeeded];
    if (self.sourceOffsets[name]) {
        [self.source.layoutManager ensureLayoutForTextContainer:self.source.textContainer];
        scrollPane(self.sourceScroll,NSPointFromString(self.sourceOffsets[name]));
    } else [self.source scrollRangeToVisible:self.source.selectedRange];
    self.loaded = YES;
    [self refreshTree];
    [self refreshSource];
    [self updateControls];
    if (self.discussionScopeChanged) self.discussionScopeChanged(nil,nil);
    reveal(self.asset.image ? (NSView *)self.asset : self.sourceScroll);
}

- (void)refreshTree {
    NSMutableArray *rows = [NSMutableArray array];
    NSMutableSet *seen = [NSMutableSet set];
    NSInteger selected = -1;
    for (NSString *path in sortedPaths(self.files)) {
        NSArray *segments = path.pathComponents;
        NSString *name = @"";
        for (NSUInteger i = 0; i<segments.count; i++) {
            name = [name stringByAppendingPathComponent:segments[i]];
            BOOL folder = i+1 < segments.count;
            if (![seen containsObject:name]) {
                NSString *image = folder ? ([self.folded containsObject:name] ? @"folder" : @"folder.fill") :
                    [name isEqual:self.root] ? @"doc.text.fill" : isSource(name) ? @"doc.text" : @"photo";
                if ([name isEqual:self.active]) selected = rows.count;
                [rows addObject:@{@"title":segments[i],@"path":name,@"icon":image,@"depth":@(i),@"folder":@(folder)}];
                [seen addObject:name];
            }
            if ([self.folded containsObject:name]) break;
        }
    }
    self.fileRows = rows;
    [self.tree reloadData];
    if (selected >= 0) {
        [self.tree selectRowIndexes:[NSIndexSet indexSetWithIndex:selected] byExtendingSelection:NO];
        [self.tree scrollRowToVisible:selected];
    }
    else [self.tree deselectAll:nil];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    return tableView == self.tree ? self.fileRows.count : self.outlineRows.count;
}
- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {
    (void)table; (void)row;
    return [BLTeXRow new];
}
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    NSDictionary *info = (table == self.tree ? self.fileRows : self.outlineRows)[row];
    NSView *cell = [[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,table.rowHeight)];
    if (info[@"snippet"]) {
        NSTextField *title = label(info[@"title"],11,muted());
        title.frame = NSMakeRect(14,24,MAX(15,column.width-25),15);
        title.autoresizingMask = NSViewWidthSizable;
        [cell addSubview:title];
        NSTextField *snippet = label(info[@"snippet"],12,slate());
        snippet.frame = NSMakeRect(14,5,MAX(15,column.width-25),18);
        snippet.autoresizingMask = NSViewWidthSizable;
        NSMutableAttributedString *line = snippet.attributedStringValue.mutableCopy;
        NSRange hit = [line.string rangeOfString:self.projectQuery.stringValue options:NSCaseInsensitiveSearch];
        if (hit.length && hit.location!=NSNotFound)
            [line addAttribute:NSBackgroundColorAttributeName value:BLRGB(0xFFEBAC) range:hit];
        snippet.attributedStringValue = line;
        [cell addSubview:snippet];
        cell.toolTip = [NSString stringWithFormat:@"%@\n%@",info[@"path"],info[@"snippet"]];
        return cell;
    }
    cell.toolTip = info[@"path"] ?: info[@"title"];
    CGFloat x = 14+MIN(6,[info[@"depth"] integerValue])*13;
    if (info[@"icon"]) {
        NSImageView *image = [NSImageView imageViewWithImage:icon(info[@"icon"])];
        image.frame = NSMakeRect(x,6,16,17);
        image.contentTintColor = [info[@"path"] isEqual:self.root] ? green() : BLRGB(0x687D8F);
        [cell addSubview:image];
        x += 23;
    }
    NSTextField *text = label(info[@"title"],13,slate());
    text.frame = NSMakeRect(x,4,MAX(15,column.width-x-10),20);
    text.autoresizingMask = NSViewWidthSizable;
    [cell addSubview:text];
    return cell;
}

- (void)rowAction:(NSTableView *)table {
    NSInteger index = table.clickedRow >= 0 ? table.clickedRow : table.selectedRow;
    NSArray *rows = table == self.tree ? self.fileRows : self.outlineRows;
    if ((NSUInteger)index >= rows.count) return;
    NSDictionary *row = rows[index];
    NSString *path = row[@"path"];
    if ([row[@"folder"] boolValue]) {
        [self toggleFolder:path];
        return;
    }
    if (row[@"range"] && (!path || [path isEqual:self.active])) {
        [self rememberLocation:self.back];
        [self.forward removeAllObjects];
    }
    if (path) [self openPath:path];
    [self focusSource];
    if (row[@"range"]) {
        NSRange range = [row[@"range"] rangeValue];
        if (NSMaxRange(range) <= self.source.string.length) {
            self.source.selectedRange = range;
            [self.source scrollRangeToVisible:range];
            if (table==self.outline && !self.liveSearch) [self syncSource:range];
        }
    }
}


- (void)showError:(NSString *)message {
    BLMessage(self.window,@"LaTeX project",message);
}

- (void)projectChanged {
    if (self.openingPreview && !self.pendingPDFExport) [self stop];
    self.revision++;
    if (self.liveSearch) [self scheduleProjectSearch]; else [self cancelProjectSearch];
    self.issues = @[];
    [self refreshSourceIssues];
    self.source.needsDisplay = YES;
    self.status.textColor = slate();
    self.status.stringValue = self.renderedPDF ? @"Preview out of date" : @"Ready to compile";
    if (self.changed) self.changed();
    if (self.automatic) [self scheduleCompilation];
    [self updateControls];
}

- (void)openFile:(NSMenuItem *)sender {
    [self openPath:sender.representedObject];
    [self focusSource];
}
#import "texundo.inc"
- (void)setMainFile:(NSMenuItem *)sender { [self setCompilerValue:sender.representedObject main:YES]; }
- (NSMenu *)fileMenu:(NSString *)path {
    NSMenu *menu = actions(path.lastPathComponent);
    item(menu,@"Open file",@"doc",self,@selector(openFile:)).representedObject = path;
    if ([self canCloseTab:path]) item(menu,@"Close tab",@"xmark",self,@selector(closeFileTab:)).representedObject=path;
    if (!self.readOnly && !self.brokenProject) {
        if (isMain(path) && ![self.root isEqual:path])
            item(menu,@"Set as main file",@"doc.text.fill",self,@selector(setMainFile:)).representedObject = path;
        item(menu,@"Rename or move…",@"pencil",self,@selector(renameFile:)).representedObject = path;
        item(menu,@"Duplicate file…",@"doc.on.doc",self,@selector(duplicateFile:)).representedObject = path;
        if (![self.root isEqual:path]) item(menu,@"Delete file…",@"trash",self,@selector(deleteFile:)).representedObject = path;
    }
    item(menu,@"Export file…",@"square.and.arrow.up",self,@selector(exportFile:)).representedObject = path;
    return menu;
}

- (void)toggleFolder:(NSString *)path {
    if ([self.folded containsObject:path]) [self.folded removeObject:path];
    else [self.folded addObject:path];
    [self refreshTree];
}
- (void)toggleFolderAction:(NSMenuItem *)sender { [self toggleFolder:sender.representedObject]; }
- (NSMenu *)treeMenuForFolder:(NSString *)folder {
    NSMenu *menu = actions(folder.lastPathComponent ?: @"Files");
    if (folder) {
        BOOL folded = [self.folded containsObject:folder];
        item(menu,folded ? @"Expand folder" : @"Collapse folder",folded ? @"chevron.right" : @"chevron.down",
             self,@selector(toggleFolderAction:)).representedObject = folder;
    }
    if (!self.readOnly && !self.brokenProject) {
        item(menu,@"New file…",@"doc.badge.plus",self,@selector(newFile:)).representedObject = folder;
        if (!folder) item(menu,@"Add files or folders…",@"arrow.up.to.line",self,@selector(importProject:));
    }
    if (menu.numberOfItems) [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Find in project…",@"magnifyingglass",self,@selector(searchProject:));
    item(menu,@"Export project ZIP…",@"doc.zipper",self,@selector(exportZIP:));
    return menu;
}

- (void)showProjectMenu:(NSView *)sender {
    [BLGlassMenu show:self.projectMenu below:sender];
}
- (NSMenu *)projectMenu {
    NSMenu *menu = actions(@"Project");
    item(menu,@"Structure & input",@"chevron.left.forwardslash.chevron.right",nil,NULL).submenu=self.structuralCommands;
    item(menu,@"Source tools",@"wrench.and.screwdriver",nil,NULL).submenu=self.sourceTools;
    item(menu,@"Project structure…",@"list.bullet.indent",self,@selector(includeReport:));
    [menu addItem:NSMenuItem.separatorItem];
    if (!self.readOnly && !self.brokenProject) {
        item(menu,@"New file…",@"doc.badge.plus",self,@selector(newFile:));
        item(menu,@"Add files or folders…",@"arrow.up.to.line",self,@selector(importProject:));
        [menu addItem:NSMenuItem.separatorItem];
    }
    if (self.brokenProject) item(menu,@"Export original archive…",@"doc.badge.arrow.up",self,@selector(exportRecovery:));
    if (self.source.editable && self.sourceEncoding != NSUTF8StringEncoding)
        item(menu,@"Convert file to UTF-8",@"character",self,@selector(convertSource:));
    NSMenu *files = childMenu(menu,@"Project files",@"folder");
    for (NSString *path in sortedPaths(self.files)) {
        NSMenuItem *file = item(files,path,@"doc.text",self,@selector(openFile:));
        file.representedObject = path;
        file.state = [self.active isEqual:path] ? NSControlStateValueOn : NSControlStateValueOff;
    }
    if (self.active) item(menu,self.active.lastPathComponent,@"doc",nil,NULL).submenu = [self fileMenu:self.active];
    if (self.openTabs.count>1) item(menu,@"Open tabs",@"rectangle.on.rectangle",nil,NULL).submenu=self.sourceTabsMenu;
    if (self.outlineRows.count) {
        NSMenu *outline = childMenu(menu,self.liveSearch ? @"Search results" : @"File outline",@"list.bullet.indent");
        for (NSDictionary *row in self.outlineRows) {
            NSMutableDictionary *target = [row mutableCopy];
            if (!target[@"path"]) target[@"path"] = self.active;
            item(outline,row[@"title"],nil,self,@selector(searchHit:)).representedObject = target;
        }
    }
    [menu addItem:NSMenuItem.separatorItem];
    [self addDiscussionItems:menu];
    NSMenu *navigation = childMenu(menu,@"Navigate",@"arrow.left.arrow.right");
    NSMenuItem *back = item(navigation,@"Go Back",@"chevron.left",self,@selector(navigateBack:));
    back.enabled = self.back.count>0;
    back.keyEquivalent = @"[";
    NSMenuItem *forward = item(navigation,@"Go Forward",@"chevron.right",self,@selector(navigateForward:));
    forward.enabled = self.forward.count>0;
    forward.keyEquivalent = @"]";
    item(navigation,@"Show Source in PDF",@"arrow.right.doc.on.clipboard",self,@selector(syncCursor:)).enabled=self.discussionPath!=nil;
    item(navigation,@"Go to Definition",@"arrow.turn.down.right",self,@selector(goToDefinition:)).keyEquivalent = @"j";
    item(menu,@"Find in file…",@"magnifyingglass",self,@selector(searchFile:));
    item(menu,@"Find in project…",@"folder.badge.questionmark",self,@selector(searchProject:));
    item(menu,@"Go to line…",@"number",self,@selector(goToLine:));
    if (self.source.editable) {
        item(menu,@"Insert LaTeX",@"plus.circle",nil,NULL).submenu = self.insertMenu;
        item(menu,@"Toggle source comment",@"percent",self,@selector(commentLines:)).keyEquivalent = @"/";
    }
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Search PDF…",@"magnifyingglass",self,@selector(searchPDF:)).enabled = self.renderedPDF != nil;
    item(menu,@"Go to Page…",@"number",self,@selector(goToPDFPage:)).enabled = self.renderedPDF != nil;
    item(menu,@"PDF Statistics…",@"chart.bar",self,@selector(pdfStatistics:)).enabled = self.renderedPDF != nil;
    item(menu,@"Print PDF…",@"printer",self,@selector(printPDF:)).enabled = self.renderedPDF != nil;
    item(menu,@"Export project folder…",@"square.and.arrow.up",self,@selector(exportProject:));
    item(menu,@"Export project ZIP…",@"doc.zipper",self,@selector(exportZIP:));
    item(menu,@"Export PDF…",@"arrow.down.doc",self,@selector(exportPDF:)).enabled = !self.brokenProject && !self.readOnly && self.root!=nil;
    return menu;
}

- (void)promptFile:(NSString *)old duplicate:(BOOL)duplicate folder:(NSString *)folder {
    if (self.readOnly || self.brokenProject) return;
    NSString *initial = old ?: (folder ? [folder stringByAppendingPathComponent:@"section.tex"] : @"section.tex");
    if (duplicate) initial = [[old.stringByDeletingPathExtension stringByAppendingString:@" copy"] stringByAppendingPathExtension:old.pathExtension];
    BLTextPromptWithAction(self.window,duplicate ? @"Duplicate file" : old ? @"Rename or move file" : @"New file",
        @"Use a relative path to create a folder, for example chapters/intro.tex.",initial,old && !duplicate ? @"Save" : @"Create",
        ^(NSString *value) {
            NSString *path = [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if ([path isEqual:old] && !duplicate) return;
            if (![self updatePath:old to:path duplicate:duplicate])
                [self showError:@"Choose a unique relative filename. The main file needs a .tex or .ltx extension."];
        });
}
- (void)newFile:(id)sender {
    NSString *folder = [sender isKindOfClass:NSMenuItem.class] ? [sender representedObject] : nil;
    [self promptFile:nil duplicate:NO folder:folder];
}
- (void)duplicateFile:(NSMenuItem *)sender { [self promptFile:sender.representedObject duplicate:YES folder:nil]; }
- (void)renameFile:(NSMenuItem *)sender { [self promptFile:sender.representedObject duplicate:NO folder:nil]; }
- (void)deleteFile:(NSMenuItem *)sender {
    NSString *path = sender.representedObject;
    if (self.readOnly || self.brokenProject || [self.root isEqual:path]) return;
    BLConfirmDeletion(self.window,@"Delete file?",[NSString stringWithFormat:@"Remove “%@” from this project?",path],@"Delete",^{
        [self removeProjectFile:path];
    });
}

- (BOOL)addFiles:(NSArray<NSURL *> *)URLs {
    if (self.readOnly || self.brokenProject) return NO;
    NSMutableDictionary *added = [NSMutableDictionary dictionary];
    NSMutableSet *names = [NSMutableSet set];
    for (NSString *path in self.files) if (!reservePath(names,path)) return NO;
    for (NSURL *url in URLs) {
        NSError *error = nil;
        BLFiles *imported = readFiles(url,&error);
        if (!imported) { [self showError:error.localizedDescription]; return NO; }
        for (NSString *name in imported) {
            NSString *path = url.hasDirectoryPath ? [url.lastPathComponent stringByAppendingPathComponent:name] : name;
            if (!reservePath(names,path)) {
                [self showError:[NSString stringWithFormat:@"“%@” conflicts with an existing file. Rename the file and try again.",path]];
                return NO;
            }
            added[path] = imported[name];
        }
    }
    return [self changeProjectFiles:added.copy adding:YES title:@"Add Project Files" open:nil restoring:nil];
}

- (void)importProject:(id)sender {
    (void)sender;
    NSOpenPanel *picker = NSOpenPanel.openPanel;
    picker.canChooseDirectories = YES;
    picker.canChooseFiles = YES;
    picker.allowsMultipleSelection = YES;
    picker.prompt = @"Add to project";
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK) [self addFiles:picker.URLs];
    }];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    (void)sender;
    return self.readOnly || self.brokenProject ? NSDragOperationNone : NSDragOperationCopy;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray *urls = [sender.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
    return urls.count && [self addFiles:urls];
}

#import "texexports.inc"
- (void)confirmPDFOutput:(void (^)(void))perform {
    if (!self.partialOutput) { perform(); return; }
    NSUInteger job=self.job;
    BLChoice(self.window,@"This preview contains only one chapter",@"Recompile the whole project first, or use only the chapter shown here.",@"Recompile all",@"Use this chapter",^(BOOL full){
        if (job!=self.job) return;
        if (full) { if (!self.busy) [self compile:nil]; }
        else perform();
    });
}
- (void)printPDF:(id)sender {
    (void)sender;
    [self confirmPDFOutput:^{ [self printCurrentPDF]; }];
}
- (void)printCurrentPDF {
    if (!self.pdf.document) { [self showError:@"Compile the project to print its PDF."]; return; }
    NSPrintOperation *operation = [self.pdf.document printOperationForPrintInfo:NSPrintInfo.sharedPrintInfo
        scalingMode:kPDFPrintPageScaleDownToFit autoRotate:YES];
    [operation runOperationModalForWindow:self.window delegate:nil didRunSelector:NULL contextInfo:NULL];
}

- (void)showPDF {
    self.showLogs = NO;
    self.preferPDF = YES;
    if (self.layoutMode==1) self.layoutMode = 0;
    [self updateControls];
    [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.pdf];
}
- (void)goToPDFPage:(id)sender {
    (void)sender;
    if (!self.pdf.document.pageCount) return;
    NSUInteger count = self.pdf.document.pageCount;
    NSUInteger current = previewPage(self.pdf)+1;
    BLTextPromptWithAction(self.window,@"Go to PDF page",[NSString stringWithFormat:@"Enter a page from 1 to %lu.",count],
        @(current).stringValue,@"Go",^(NSString *value){
            NSInteger page = value.integerValue;
            if (page<=0 || (NSUInteger)page>self.pdf.document.pageCount) {
                [self showError:@"Choose a page in the current PDF."];
                return;
            }
            [self showPDF];
            [self.pdf goToPage:[self.pdf.document pageAtIndex:page-1]];
        });
}
- (NSString *)pdfSummary {
    NSUInteger pages = self.pdf.document.pageCount;
    __block NSUInteger words = 0, characters = 0;
    for (NSUInteger i=0;i<pages;i++) @autoreleasepool {
        NSString *text = [self.pdf.document pageAtIndex:i].string;
        NSRange range = NSMakeRange(0,text.length);
        [text enumerateSubstringsInRange:range options:NSStringEnumerationByWords|NSStringEnumerationSubstringNotRequired
            usingBlock:^(NSString *s,NSRange r,NSRange all,BOOL *stop){ (void)s; (void)r; (void)all; (void)stop; words++; }];
        [text enumerateSubstringsInRange:range options:NSStringEnumerationByComposedCharacterSequences|NSStringEnumerationSubstringNotRequired
            usingBlock:^(NSString *s,NSRange r,NSRange all,BOOL *stop){ (void)s; (void)r; (void)all; (void)stop; characters++; }];
    }
    return [NSString stringWithFormat:@"%@%lu %@\n%lu %@\n%lu %@\n\nCounts include the text extracted from headers and footers.",
        self.renderedRevision==self.revision ? @"" : @"The latest source changes have not been compiled.\n\n",
        pages,pages==1 ? @"page" : @"pages",words,words==1 ? @"word" : @"words",
        characters,characters==1 ? @"character" : @"characters"];
}
- (void)pdfStatistics:(id)sender {
    (void)sender;
    if (self.pdf.document.pageCount) BLMessage(self.window,@"Compiled PDF",self.pdfSummary);
}
- (BOOL)pdfHasFocus {
    NSResponder *responder = self.window.firstResponder;
    return !self.pdf.hidden && (self.sourceScroll.hidden || responder==self.pdf ||
        ([responder isKindOfClass:NSView.class] && [(NSView *)responder isDescendantOf:self.pdf]));
}
- (void)findPDFText:(NSString *)query backwards:(BOOL)previous {
    if (!query.length || !self.pdf.document) return;
    self.pdfNeedle = query;
    NSStringCompareOptions options = NSCaseInsensitiveSearch | (previous ? NSBackwardsSearch : 0);
    PDFSelection *selection = [self.pdf.document findString:query fromSelection:self.pdf.currentSelection withOptions:options]
        ?: [self.pdf.document findString:query fromSelection:nil withOptions:options];
    if (!selection) { [self showError:@"No matching text in the compiled PDF."]; return; }
    [self showPDF];
    [self.pdf setCurrentSelection:selection animate:BLMotionEnabled()];
    [self.pdf scrollSelectionToVisible:nil];
}
- (void)searchPDF:(id)sender {
    (void)sender;
    BLTextPromptWithAction(self.window,@"Find in PDF",@"Use ⌘G for the next match and ⇧⌘G for the previous one.",
        self.pdf.currentSelection.string ?: self.pdfNeedle ?: @"",@"Find",^(NSString *value) { [self findPDFText:value backwards:NO]; });
}
- (void)findInPDF:(id)sender {
    (void)sender;
    [self findPDFText:[self.source.string substringWithRange:self.source.selectedRange] backwards:NO];
}
- (void)findInSource:(id)sender {
    (void)sender;
    NSString *query = [self.pdf.currentSelection.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!query.length) return;
    NSMutableOrderedSet *files = [NSMutableOrderedSet orderedSetWithObjects:self.active,self.root,nil];
    [files addObjectsFromArray:sortedPaths(self.files)];
    NSArray *words = [query componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSMutableArray *parts = [NSMutableArray array];
    for (NSString *word in words) if (word.length) [parts addObject:[NSRegularExpression escapedPatternForString:word]];
    NSRegularExpression *expression = pattern([parts componentsJoinedByString:@"\\s+"]);
    for (NSString *file in files) {
        if (!isSource(file)) continue;
        NSString *text = decodeText(self.files[file]);
        NSTextCheckingResult *hit = [expression firstMatchInString:text options:0 range:NSMakeRange(0,text.length)];
        if (!hit) continue;
        [self openPath:file];
        [self focusSource];
        self.source.selectedRange = hit.range;
        [self.source scrollRangeToVisible:hit.range];
        return;
    }
    [self showError:@"No exact match in the source. Try selecting a shorter phrase."];
}

- (NSData *)currentExportPDF { return self.currentPrintPDF && !self.partialOutput ? self.renderedPDF : nil; }
- (BOOL)currentPrintPDF { return self.renderedPDF.length && self.renderedRevision==self.revision; }
#pragma mark - Source editing

- (void)refreshSource {
    [self refreshSyntax];
    [self updateRegions];
    if (self.gridPreview.visible) self.gridText.string=self.alignedMatrix ?: @"Place the caret in a table or matrix.";
    [self showSyntaxOutline];
    [self updatePosition];
    [self updateSourceCount];
}

// Count the literal source, not the output PDF. A selection temporarily
// replaces the file total without changing the chosen metric.
- (NSString *)sourceCountForMetric:(NSUInteger)metric {
    NSString *text = self.source.string;
    NSRange selected = self.source.selectedRange;
    BOOL selection = selected.length && NSMaxRange(selected)<=text.length;
    NSRange range = selection ? selected : NSMakeRange(0,text.length);
    NSStringEnumerationOptions option = metric==0 ? NSStringEnumerationByWords :
        metric==3 ? NSStringEnumerationByLines : NSStringEnumerationByComposedCharacterSequences;
    if (metric!=2) option |= NSStringEnumerationSubstringNotRequired;
    __block NSUInteger count = 0;
    [text enumerateSubstringsInRange:range options:option usingBlock:^(NSString *word,NSRange r,NSRange all,BOOL *stop){
        (void)r; (void)all; (void)stop;
        if (metric!=2 || ![NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[word characterAtIndex:0]]) count++;
    }];
    NSString *unit = (count==1 ? @[@"word",@"character",@"character without spaces",@"line"] :
        @[@"words",@"characters",@"characters without spaces",@"lines"])[metric];
    return [NSString stringWithFormat:@"%@ %@%@",[NSNumberFormatter localizedStringFromNumber:@(count)
        numberStyle:NSNumberFormatterDecimalStyle],unit,selection ? @" selected" : @""];
}
- (void)updateSourceCount {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(updateSourceCount) object:nil];
    if (!self.loaded || !isSource(self.active)) return;
    NSString *count = [self sourceCountForMetric:self.countMetric];
    if (![self.sourceCount.title isEqual:count]) {
        self.sourceCount.title = count;
        self.sourceCount.toolTip = [NSString stringWithFormat:@"Source · %@",count];
        [self.sourceCount setAccessibilityLabel:self.sourceCount.toolTip];
        self.needsLayout = YES;
    }
}
- (NSMenu *)countMenu {
    NSMenu *menu = actions(@"Source count");
    for (NSInteger metric=0; metric<4; metric++) {
        NSMenuItem *row = item(menu,[self sourceCountForMetric:metric],nil,self,@selector(changeCount:));
        row.tag = metric;
        row.state = self.countMetric==(NSUInteger)metric;
    }
    return menu;
}
- (void)changeCount:(NSMenuItem *)row {
    self.countMetric = row.tag;
    [NSUserDefaults.standardUserDefaults setInteger:row.tag forKey:@"TeXSourceCount"];
    [self updateSourceCount];
}
- (void)showCounts:(NSButton *)sender { [BLGlassMenu show:self.countMenu below:sender]; }

- (void)updatePosition {
    NSRange position = self.source.selectedRange;
    NSString *text = self.source.string;
    if (position.location > text.length) return;
    NSUInteger line = lineNumber(text,position.location);
    NSRange current = [text lineRangeForRange:NSMakeRange(position.location,0)];
    NSString *label=self.engine ?: @"Automatic";
    NSUInteger inner=0;
    for (NSNumber *origin in self.regions) {
        NSDictionary *region=self.regions[origin];
        NSRange extent=[region[@"range"] rangeValue]; NSString *environment=region[@"name"];
        if (origin.unsignedIntegerValue>=inner && NSLocationInRange(position.location,extent) && ![environment isEqual:@"document"]) {
            label=environment; inner=origin.unsignedIntegerValue;
        }
    }
    self.position.stringValue = [NSString stringWithFormat:@"Ln %lu, Col %lu     ·     %@",
        (unsigned long)line,(unsigned long)(position.location-current.location+1),label];
    self.source.needsDisplay = YES;
}
- (void)textViewDidChangeSelection:(NSNotification *)notification {
    (void)notification;
    if (self.loaded) {
        if (!((BLTeXText *)self.source).typingKey) [BLGlassMenu closeCompletionsInTextView:self.source];
        [self updatePosition];
        [self showDelimiters];
        if (self.finding) [self updateMatchCount];
        if (self.source.selectedRange.length || [self.sourceCount.title hasSuffix:@" selected"]) {
            [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(updateSourceCount) object:nil];
            [self performSelector:@selector(updateSourceCount) withObject:nil afterDelay:.09];
        }
    }
}
- (BOOL)textView:(NSTextView *)view shouldChangeTextInRange:(NSRange)range replacementString:(NSString *)replacement {
    (void)range;
    if (view != self.source || !self.loaded || self.sourceEncoding == NSUTF8StringEncoding ||
        !replacement || [replacement canBeConvertedToEncoding:self.sourceEncoding]) return YES;
    [self showError:@"This file’s encoding cannot store those characters. Choose “Convert file to UTF-8” from the filename menu, then try again."];
    return NO;
}
- (void)convertSource:(id)sender {
    (void)sender;
    if (!self.source.editable || self.sourceEncoding == NSUTF8StringEncoding) return;
    NSMutableString *converted = self.source.string.mutableCopy;
    NSArray *matches = [encodingDeclaration() matchesInString:converted options:0 range:NSMakeRange(0,converted.length)];
    for (NSTextCheckingResult *match in matches.reverseObjectEnumerator) {
        NSRange range = [match rangeAtIndex:1];
        if (range.location != NSNotFound) [converted replaceCharactersInRange:range withString:@"UTF-8"];
        else [converted replaceCharactersInRange:[match rangeAtIndex:2] withString:@"utf8"];
    }
    self.sourceEncoding = NSUTF8StringEncoding;
    [self.settingsData[@"encodings"] removeObjectForKey:self.active];
    self.encodingPrefix = nil;
    NSRange old = self.source.selectedRange;
    self.source.string = converted;
    self.source.selectedRange = NSMakeRange(MIN(old.location,converted.length),0);
    [self.sourceUndo removeAllActions];
    self.files[self.active] = [converted dataUsingEncoding:NSUTF8StringEncoding];
    [self projectChanged];
    [self refreshSource];
    [self focusSource];
}
- (void)textDidChange:(NSNotification *)notification {
    if (!self.loaded || notification.object != self.source || !self.source.editable) return;
    if (!((BLTeXText *)self.source).typingKey) [BLGlassMenu closeCompletionsInTextView:self.source];
    [self expandEverything];
    NSData *data = [self.source.string dataUsingEncoding:self.sourceEncoding];
    if (!data) { [self convertSource:nil]; return; }
    if (self.encodingPrefix.length) {
        NSMutableData *marked = self.encodingPrefix.mutableCopy;
        [marked appendData:data];
        data = marked;
    }
    self.files[self.active] = data;
    self.syntax=nil;
    self.syntaxPath=nil;
    [self projectChanged];
    if (self.finding) {
        self.searchStale = YES;
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshMatches) object:nil];
        [self performSelector:@selector(refreshMatches) withObject:nil afterDelay:.09];
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshSource) object:nil];
    [self performSelector:@selector(refreshSource) withObject:nil afterDelay:0.09];
}
- (void)undo:(id)sender { (void)sender; if (!self.readOnly && !self.brokenProject) [self.sourceUndo undo]; [self updateControls]; }
- (void)redo:(id)sender { (void)sender; if (!self.readOnly && !self.brokenProject) [self.sourceUndo redo]; [self updateControls]; }

- (void)jumpToLine:(NSUInteger)line {
    [self focusSource];
    NSString *text = self.source.string;
    NSUInteger pos = 0;
    for (NSUInteger i=1; i<line && pos<text.length; i++) pos = NSMaxRange([text lineRangeForRange:NSMakeRange(pos,0)]);
    self.source.selectedRange = [text lineRangeForRange:NSMakeRange(pos,0)];
    [self.source scrollRangeToVisible:self.source.selectedRange];
    if (self.source.selectedRange.length && BLMotionEnabled()) [self.source showFindIndicatorForRange:self.source.selectedRange];
}
- (void)goToLine:(id)sender {
    (void)sender;
    BLTextPromptWithAction(self.window,@"Go to line",self.active,@"1",@"Go",^(NSString *value) {
        if (value.integerValue > 0) [self jumpToLine:value.integerValue];
    });
}
- (void)find:(BOOL)replace {
    [self focusSource];
    if (self.sourceScroll.hidden) return;
    NSRange range = self.source.selectedRange;
    if (range.length && range.length < 200) {
        NSString *term = [self.source.string substringWithRange:range];
        if ([term rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location==NSNotFound)
            self.query.stringValue = term;
    }
    BOOL opening = !self.finding;
    self.finding = YES;
    self.replacing = replace && self.source.editable;
    [self updateMatches:YES];
    self.needsLayout = YES;
    [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.query];
    [self.query selectText:nil];
    if (opening) { reveal(self.query); reveal(self.replacement); }
}

- (void)refreshMatches { [self updateMatches:NO]; }
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==self.query && self.finding) [self updateMatches:YES];
    if (note.object==self.projectQuery && self.liveSearch) [self scheduleProjectSearch];
}
- (void)updateMatches:(BOOL)select {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshMatches) object:nil];
    self.searchStale = NO;
    NSString *text = self.source.string;
    NSString *term = self.finding ? self.query.stringValue : @"";
    self.lastNeedle = term;
    NSLayoutManager *layout = self.source.layoutManager;
    NSRange all = NSMakeRange(0,text.length);
    NSColor *searchMark = BLRGB(0xFFF0B6);
    for (NSUInteger i=0;i<text.length;) {
        NSRange run;
        id color = [layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&run];
        if (run.location==NSNotFound || NSMaxRange(run)<=i) break;
        if ([color isEqual:searchMark]) [layout removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:run];
        i = NSMaxRange(run);
    }
    NSMutableArray *hits = [NSMutableArray array];
    if (term.length) {
        NSString *escaped = [NSRegularExpression escapedPatternForString:term];
        if (self.wholeWord)
            escaped = [NSString stringWithFormat:@"(?<![\\p{L}\\p{M}\\p{N}_])%@(?![\\p{L}\\p{M}\\p{N}_])",escaped];
        NSRegularExpression *search = [NSRegularExpression regularExpressionWithPattern:escaped
            options:self.matchCase ? 0 : NSRegularExpressionCaseInsensitive error:NULL];
        [search enumerateMatchesInString:text options:0 range:all usingBlock:^(NSTextCheckingResult *match,NSMatchingFlags flags,BOOL *stop){
            (void)flags; (void)stop;
            if (!match.range.length) return;
            [hits addObject:[NSValue valueWithRange:match.range]];
            // Keep the text system responsive on generated source with thousands
            // of matches. Navigation and Replace All still visit every match.
            // Avoid overwriting the review highlight when the same text matches.
            for (NSUInteger i=match.range.location;hits.count<=1000 && i<NSMaxRange(match.range);) {
                NSRange run;
                id color = [layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:&run];
                if (run.location==NSNotFound || NSMaxRange(run)<=i) break;
                if (!color) [layout addTemporaryAttribute:NSBackgroundColorAttributeName value:searchMark
                    forCharacterRange:NSIntersectionRange(run,match.range)];
                i = NSMaxRange(run);
            }
        }];
    }
    self.hits = hits;
    self.findExpand.image = icon(self.replacing ? @"chevron.down" : @"chevron.right");
    self.findExpand.toolTip = self.replacing ? @"Hide replace" : @"Show replace";
    [self.findExpand setAccessibilityLabel:self.findExpand.toolTip];
    self.findPrevious.enabled = self.findNext.enabled = hits.count>0;
    self.findReplace.enabled = self.findReplaceAll.enabled = hits.count>0 && self.source.editable;
    if (select && hits.count) [self chooseMatchBackwards:NO includeSelection:YES];
    [self updateMatchCount];
}
- (void)updateMatchCount {
    if (!self.finding || self.searchStale) return;
    NSUInteger n = self.hits.count;
    NSRange selection = self.source.selectedRange;
    NSUInteger i = selection.length ? [self.hits indexOfObject:[NSValue valueWithRange:selection]] : NSNotFound;
    NSString *count = !self.lastNeedle.length ? @"" : !n ? @"None" : i==NSNotFound ?
        [NSString stringWithFormat:@"%lu",n] : [NSString stringWithFormat:@"%lu / %lu",i+1,n];
    self.matchCount.stringValue = count;
    self.matchCount.toolTip = [NSString stringWithFormat:@"%lu matches in %@",n,self.active.lastPathComponent];
    self.matchCount.textColor = n ? muted() : BLRGB(0xAD443B);
}
- (void)chooseMatchBackwards:(BOOL)back includeSelection:(BOOL)include {
    if (!self.hits.count) return;
    NSRange old = self.source.selectedRange;
    NSValue *next = back ? self.hits.lastObject : self.hits.firstObject;
    NSEnumerator *items = back ? self.hits.reverseObjectEnumerator : self.hits.objectEnumerator;
    for (NSValue *hit in items) {
        NSRange r = hit.rangeValue;
        if (back ? NSMaxRange(r)<=old.location : r.location>=(include ? old.location : NSMaxRange(old))) {
            next = hit;
            break;
        }
    }
    self.source.selectedRange = next.rangeValue;
    [self.source scrollRangeToVisible:next.rangeValue];
    [self updateMatchCount];
}
- (void)changeSearchOption:(NSMenuItem *)row {
    if (row.tag==1) self.wholeWord = !self.wholeWord;
    else self.matchCase = !self.matchCase;
    self.findCase.active = self.matchCase || self.wholeWord;
    [self updateMatches:YES];
}
- (void)findAction:(NSButton *)button {
    if (button == self.findClose) {
        self.finding = self.replacing = NO;
        [self updateMatches:NO];
        [self focusSource];
        return;
    }
    if (button == self.findExpand) {
        self.replacing = !self.replacing && self.source.editable;
        [self updateMatches:NO];
        self.needsLayout = YES;
        [self layoutSubtreeIfNeeded];
        if (self.replacing) reveal(self.replacement);
        else [self.window makeFirstResponder:self.query];
        return;
    }
    if (button == self.findCase) {
        NSMenu *menu = actions(@"Search options");
        item(menu,@"Match case",@"textformat",self,@selector(changeSearchOption:)).state = self.matchCase;
        NSMenuItem *whole = item(menu,@"Whole words",@"text.word.spacing",self,@selector(changeSearchOption:));
        whole.state = self.wholeWord;
        whole.tag = 1;
        [BLGlassMenu show:menu below:button];
        return;
    }
    if (self.searchStale || ![self.lastNeedle isEqual:self.query.stringValue]) [self updateMatches:NO];
    if (!self.hits.count) { [self.query selectText:nil]; return; }
    BOOL all = button == self.findReplaceAll;
    if (all || button == self.findReplace) {
        if (!self.source.editable) return;
        NSRange range = self.source.selectedRange;
        if (all || [self.hits containsObject:[NSValue valueWithRange:range]]) {
            NSString *replacement = self.replacement.stringValue;
            if (all) {
                NSString *text = self.source.string;
                NSMutableString *changed = [NSMutableString string];
                NSUInteger cursor = 0;
                for (NSValue *hit in self.hits) {
                    NSRange r = hit.rangeValue;
                    [changed appendString:[text substringWithRange:NSMakeRange(cursor,r.location-cursor)]];
                    [changed appendString:replacement];
                    cursor = NSMaxRange(r);
                }
                [changed appendString:[text substringFromIndex:cursor]];
                if ([changed isEqual:text]) return;
                replacement = changed;
                range = NSMakeRange(0,text.length);
            }
            [self.source breakUndoCoalescing];
            void (^apply)(void)=^{ [self.source insertText:replacement replacementRange:range]; };
            if (all && self.reviewPanel.source==self.source)
                [self.reviewPanel trackReplacements:self.hits length:self.replacement.stringValue.length perform:apply];
            else apply();
            [self.source breakUndoCoalescing];
            [self updateMatches:NO];
            if (all) return;
        }
    }
    [self chooseMatchBackwards:button==self.findPrevious includeSelection:NO];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)action {
    if (control==self.zoomPercent) {
        BOOL apply=action==@selector(insertNewline:) || action==@selector(insertNewlineIgnoringFieldEditor:);
        if (!apply && action!=@selector(cancelOperation:)) return NO;
        CGFloat scale;
        if (apply && !parsePreviewScale(textView.string,&scale)) {
            NSBeep();
            [textView selectAll:nil];
            return YES;
        }
        self.endingZoomEdit=YES;
        [self.window makeFirstResponder:self.pdf];
        self.endingZoomEdit=NO;
        if (apply) setPreviewScale(self.pdf,scale);
        [self updatePreviewScale:nil];
        return YES;
    }
    if (control==self.projectQuery) {
        if (action==@selector(cancelOperation:)) { [self resetOutline:nil]; [self focusSource]; return YES; }
        if (action==@selector(insertNewline:)) {
            if (self.outlineRows.count) [self openSearchRow:MAX(0,self.outline.selectedRow)];
            else if (self.projectQuery.stringValue.length) self.jumpOnResults = YES;
            return YES;
        }
        if (self.outlineRows.count && (action==@selector(moveDown:) || action==@selector(moveUp:))) {
            NSInteger count = self.outlineRows.count, index = self.outline.selectedRow;
            NSInteger next = action==@selector(moveDown:) ? (index+1)%count : (index<=0 ? count-1 : index-1);
            [self.outline selectRowIndexes:[NSIndexSet indexSetWithIndex:next] byExtendingSelection:NO];
            [self.outline scrollRowToVisible:next];
            return YES;
        }
        return NO;
    }
    if (action == @selector(cancelOperation:)) { [self findAction:self.findClose]; return YES; }
    if (action == @selector(insertNewline:) || action == @selector(insertNewlineIgnoringFieldEditor:)) {
        BOOL previous = (NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift)!=0;
        [self findAction:control == self.replacement ? self.findReplace : previous ? self.findPrevious : self.findNext];
        return YES;
    }
    return NO;
}
- (void)searchFile:(id)sender { (void)sender; [self find:YES]; }
- (void)cancelProjectSearch {
    self.projectSearchID++;
    [self.searchQueue cancelAllOperations];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(runProjectSearch) object:nil];
    self.jumpOnResults = NO;
}
- (void)viewDidHide {
    [super viewDidHide];
    [self cancelProjectSearch];
}
- (void)viewDidUnhide {
    [super viewDidUnhide];
    if (self.liveSearch) [self scheduleProjectSearch];
}
- (void)resetOutline:(id)sender {
    (void)sender;
    [self cancelProjectSearch];
    self.liveSearch = NO;
    self.outline.rowHeight = 29;
    [self refreshSource];
    [self layoutSubtreeIfNeeded];
    reveal(self.outlineScroll);
}
- (void)openSearchRow:(NSUInteger)index {
    if (!self.liveSearch || index>=self.outlineRows.count) return;
    NSDictionary *row = self.outlineRows[index];
    if ([row[@"path"] isEqual:self.active]) {
        [self rememberLocation:self.back];
        [self.forward removeAllObjects];
    }
    [self openPath:row[@"path"]];
    [self focusSource];
    NSRange range = [row[@"range"] rangeValue];
    if (NSMaxRange(range)<=self.source.string.length) {
        self.source.selectedRange = range;
        [self.source scrollRangeToVisible:range];
    }
}
- (void)scheduleProjectSearch {
    [self cancelProjectSearch];
    self.outlineRows = @[];
    [self.outline reloadData];
    self.emptyOutline.stringValue = self.projectQuery.stringValue.length ? @"Searching…" : @"Search all source files";
    self.needsLayout = YES;
    if (self.projectQuery.stringValue.length) [self performSelector:@selector(runProjectSearch) withObject:nil afterDelay:.16];
}

// Scan immutable project data off the main thread. An edit invalidates any
// pending ranges, so an old request can never jump into a changed file.
- (void)runProjectSearch {
    NSString *query = self.projectQuery.stringValue.copy;
    if (!query.length) return;
    BLFiles *files = self.files.copy;
    NSUInteger token = self.projectSearchID;
    BOOL panelSearch = self.liveSearch;
    __weak BLTeXEditor *owner = self;
    NSBlockOperation *request = [NSBlockOperation new];
    __weak NSBlockOperation *weakRequest = request;
    [request addExecutionBlock:^{
        NSMutableArray *results = [NSMutableArray array];
        for (NSString *path in sortedPaths(files)) @autoreleasepool {
            if (weakRequest.cancelled) return;
            if (results.count>=500) break;
            if (!isSource(path)) continue;
            NSString *text = decodeText(files[path]);
            NSRange remaining = NSMakeRange(0,text.length);
            NSUInteger offset = 0, line = 1;
            while (remaining.length && results.count<500) {
                if (weakRequest.cancelled) return;
                NSRange match = [text rangeOfString:query options:NSCaseInsensitiveSearch range:remaining];
                if (match.location==NSNotFound || !match.length) break;
                NSRange current = [text lineRangeForRange:match];
                while (offset<current.location) {
                    offset = NSMaxRange([text lineRangeForRange:NSMakeRange(offset,0)]);
                    line++;
                }
                NSUInteger start = MAX(current.location,match.location-MIN(match.location,12));
                NSUInteger end = MIN(NSMaxRange(current),NSMaxRange(match)+74);
                NSRange excerpt = [text rangeOfComposedCharacterSequencesForRange:NSMakeRange(start,end-start)];
                NSString *snippet = [[text substringWithRange:excerpt]
                    stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (start>current.location) snippet = [@"…" stringByAppendingString:snippet];
                NSString *title = [NSString stringWithFormat:@"%@ · %lu",path.lastPathComponent,line];
                [results addObject:@{@"path":path,@"title":title,@"range":[NSValue valueWithRange:match],@"snippet":snippet}];
                remaining = NSMakeRange(NSMaxRange(match),text.length-NSMaxRange(match));
            }
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            BLTeXEditor *editor = owner;
            if (!editor || editor.projectSearchID!=token) return;
            if (!panelSearch) {
                if (!results.count) { [editor showError:@"No results in this project."]; return; }
                NSMenu *menu = actions(@"Search results");
                for (NSDictionary *row in results) {
                    NSString *label = [NSString stringWithFormat:@"%@    %@",row[@"title"],row[@"snippet"]];
                    item(menu,label,@"doc.text",editor,@selector(searchHit:)).representedObject = row;
                }
                [BLGlassMenu show:menu below:editor.sidebar];
                return;
            }
            editor.outlineRows = results;
            editor.emptyOutline.stringValue = @"No matches";
            editor.projectQuery.toolTip = [NSString stringWithFormat:@"%lu%@ matches",results.count,results.count>=500 ? @"+" : @""];
            [editor.outline reloadData];
            [editor.outline deselectAll:nil];
            if (results.count) [editor.outline scrollRowToVisible:0];
            editor.needsLayout = YES;
            if (editor.jumpOnResults && results.count && editor.projectQuery.currentEditor) [editor openSearchRow:0];
            editor.jumpOnResults = NO;
        });
    }];
    [self.searchQueue addOperation:request];
}
- (void)searchProject:(id)sender {
    (void)sender;
    if (self.source.selectedRange.length && self.source.selectedRange.length<120) {
        NSString *selected = [self.source.string substringWithRange:self.source.selectedRange];
        if ([selected rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location==NSNotFound)
            self.projectQuery.stringValue = selected;
    }
    if (NSWidth(self.bounds)<575) {
        [self resetOutline:nil];
        BLTextPromptWithAction(self.window,@"Search project",@"Find text in all project source files.",
            self.projectQuery.stringValue,@"Find",^(NSString *query) {
                [self cancelProjectSearch];
                self.projectQuery.stringValue = query;
                [self runProjectSearch];
            });
        return;
    }
    self.liveSearch = YES;
    self.sidePreference = 1;
    self.outline.rowHeight = 44;
    [self scheduleProjectSearch];
    [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.projectQuery];
    [self.projectQuery selectText:nil];
    reveal(self.projectQuery);
}
- (void)searchHit:(NSMenuItem *)sender {
    if ([sender.representedObject[@"path"] isEqual:self.active]) {
        [self rememberLocation:self.back];
        [self.forward removeAllObjects];
    }
    [self openPath:sender.representedObject[@"path"]];
    [self focusSource];
    NSRange hit = [sender.representedObject[@"range"] rangeValue];
    if (NSMaxRange(hit) <= self.source.string.length) {
        self.source.selectedRange = hit;
        [self.source scrollRangeToVisible:self.source.selectedRange];
        if (sender.representedObject[@"depth"]) [self syncSource:hit];
    }
}


// Resolve ordinary project references entirely in memory. No source path
// or macro expansion is ever handed to the host filesystem.
static BOOL commentedAt(NSString *text, NSUInteger offset) {
    NSUInteger start = [text lineRangeForRange:NSMakeRange(offset,0)].location;
    BOOL escaped = NO;
    for (NSUInteger i=start; i<offset; i++) {
        unichar c = [text characterAtIndex:i];
        if (c=='%' && !escaped) return YES;
        escaped = c=='\\' && !escaped;
    }
    return NO;
}
- (NSDictionary *)definitionAt:(NSUInteger)index {
    NSString *text = self.source.string;
    if (index>text.length || commentedAt(text,index)) return nil;
    NSRange line = [text lineRangeForRange:NSMakeRange(index,0)];
    NSRegularExpression *references = pattern(@"\\\\(input|include|subfile|includegraphics|bibliography|addbibresource|"
        @"[A-Za-z]*ref|[A-Za-z]*cite[a-z]*)\\*?(?:\\[[^\\]\\r\\n]*\\])*\\s*\\{([^{}\\n\\r]+)\\}");
    NSString *lookup = nil, *kind = nil;
    for (NSTextCheckingResult *match in [references matchesInString:text options:0 range:line]) {
        if (index < match.range.location || index>NSMaxRange(match.range)) continue;
        kind = [text substringWithRange:[match rangeAtIndex:1]];
        NSRange keys = [match rangeAtIndex:2];
        NSUInteger cursor = keys.location;
        for (NSString *value in [[text substringWithRange:keys] componentsSeparatedByString:@","]) {
            lookup = [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (index <= cursor+value.length) break;
            cursor += value.length+1;
        }
        break;
    }
    BOOL citation = [kind.lowercaseString containsString:@"cite"];
    BOOL reference = [kind.lowercaseString hasSuffix:@"ref"];
    if (kind && !citation && !reference) {
        NSArray *types = [kind isEqual:@"includegraphics"] ? @[@"pdf",@"png",@"jpg",@"jpeg",@"eps"] :
            [kind isEqual:@"bibliography"] || [kind isEqual:@"addbibresource"] ? @[@"bib"] : @[@"tex",@"ltx"];
        for (NSString *base in @[self.root.stringByDeletingLastPathComponent,self.active.stringByDeletingLastPathComponent,@""]) {
            NSString *path = [base stringByAppendingPathComponent:lookup];
            NSMutableArray *segments = [NSMutableArray array];
            for (NSString *component in path.pathComponents) {
                if ([component isEqual:@"."]) continue;
                if ([component isEqual:@".."] && segments.count) [segments removeLastObject];
                else [segments addObject:component];
            }
            NSString *normal = [NSString pathWithComponents:segments];
            if (self.files[normal]) return @{@"path":normal};
            for (NSString *type in types) {
                NSString *key = [normal stringByAppendingPathExtension:type];
                if (self.files[key]) return @{@"path":key};
            }
        }
        return nil;
    }
    if (!kind) {
        NSRegularExpression *commands = pattern(@"\\\\([A-Za-z@]+)");
        for (NSTextCheckingResult *match in [commands matchesInString:text options:0 range:line]) {
            if (index >= match.range.location && index<=NSMaxRange(match.range)) {
                lookup = [text substringWithRange:[match rangeAtIndex:1]];
                break;
            }
        }
    }
    if (!lookup.length) return nil;
    NSString *expression = citation ? @"@\\w+\\s*[({]\\s*([^\\s,]+)\\s*," :
        reference ? @"\\\\label\\s*\\{([^}]+)\\}" :
        @"\\\\(?:newcommand|renewcommand|providecommand|DeclareMathOperator|DeclareRobustCommand|def|gdef)\\*?\\s*\\{?\\\\([A-Za-z@]+)";
    NSRegularExpression *definitions = pattern(expression);
    NSMutableOrderedSet *paths = [NSMutableOrderedSet orderedSetWithObjects:self.active,self.root,nil];
    [paths addObjectsFromArray:sortedPaths(self.files)];
    for (NSString *path in paths) {
        if (citation ? ![path.pathExtension.lowercaseString isEqual:@"bib"] : !isSource(path)) continue;
        NSString *contents = decodeText(self.files[path]);
        for (NSTextCheckingResult *match in [definitions matchesInString:contents options:0 range:NSMakeRange(0,contents.length)]) {
            NSRange key = [match rangeAtIndex:1];
            if ([[contents substringWithRange:key] isEqual:lookup] && !commentedAt(contents,key.location))
                return @{@"path":path,@"range":[NSValue valueWithRange:key]};
        }
    }
    return nil;
}
- (void)goToDefinition:(id)sender {
    (void)sender;
    NSDictionary *target = [self definitionAt:self.source.selectedRange.location];
    if (!target) {
        [self showError:@"Place the cursor on a reference, citation, custom command or included file in this project."];
        return;
    }
    if ([target[@"path"] isEqual:self.active]) {
        [self rememberLocation:self.back];
        [self.forward removeAllObjects];
    }
    [self openPath:target[@"path"]];
    [self focusSource];
    if (target[@"range"]) {
        self.source.selectedRange = [target[@"range"] rangeValue];
        [self.source scrollRangeToVisible:self.source.selectedRange];
    }
}

- (void)smartReturn {
    if (!self.source.editable) return;
    NSRange range = self.source.selectedRange;
    NSString *text = self.source.string;
    NSUInteger start, end, content;
    [text getLineStart:&start end:&end contentsEnd:&content forRange:range];
    NSString *newline = end>content ? [text substringWithRange:NSMakeRange(content,end-content)] : @"\n";
    if (end==content && start>0) {
        NSRange prior = [text lineRangeForRange:NSMakeRange(start-1,0)];
        [text getLineStart:NULL end:&end contentsEnd:&content forRange:prior];
        newline = [text substringWithRange:NSMakeRange(content,end-content)];
        content = text.length;
    }
    NSString *before = [text substringWithRange:NSMakeRange(start,range.location-start)];
    NSString *after = [text substringWithRange:NSMakeRange(range.location,MAX(range.location,content)-range.location)];
    NSUInteger indent = 0;
    while (indent<before.length && [NSCharacterSet.whitespaceCharacterSet characterIsMember:[before characterAtIndex:indent]]) indent++;
    NSString *prefix = [before substringToIndex:indent];
    NSString *line = [before substringFromIndex:indent];
    NSString *next = prefix;
    NSString *tail = @"";
    NSTextCheckingResult *environment = [pattern(@"^\\\\begin\\{([^}]+)\\}(?:\\[[^\\]]*\\])?\\s*(?:%.*)?$")
        firstMatchInString:line options:0 range:NSMakeRange(0,line.length)];
    if (environment) {
        NSString *name = [line substringWithRange:[environment rangeAtIndex:1]];
        next = [prefix stringByAppendingString:self.indentString];
        if ([after hasPrefix:[NSString stringWithFormat:@"\\end{%@}",name]])
            tail = [newline stringByAppendingString:prefix];
    } else if (!after.length && ([line isEqual:@"\\item"] || [line hasPrefix:@"\\item "] || [line hasPrefix:@"\\item\t"])) {
        if (![line substringFromIndex:5].length ||
            ![[line substringFromIndex:5] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet].length) {
            [self.source insertText:@"" replacementRange:NSMakeRange(start+indent,line.length)];
            return;
        }
        next = [prefix stringByAppendingString:@"\\item "];
    } else if ([line hasSuffix:@"{"] && ![line hasSuffix:@"\\{"] && !commentedAt(text,range.location)) {
        next = [prefix stringByAppendingString:self.indentString];
        if ([after hasPrefix:@"}"]) tail = [newline stringByAppendingString:prefix];
    }
    NSString *insert = [NSString stringWithFormat:@"%@%@%@",newline,next,tail];
    [self.source insertText:insert replacementRange:range];
    if (tail.length) self.source.selectedRange = NSMakeRange(range.location+insert.length-tail.length,0);
}

- (NSMenu *)insertMenu {
    NSMenu *menu = actions(@"Insert");
    NSArray *snippets = @[
        @[@"Section",@"\\section{¦}"], @[@"Subsection",@"\\subsection{¦}"],
        @[@"Emphasis",@"\\emph{¦}"], @[@"Bold text",@"\\textbf{¦}"], @[@"Italic text",@"\\textit{¦}"],
        @[@"Inline math",@"$¦$"], @[@"Display math",@"\\[\n  ¦\n\\]"],
        @[@"Equation",@"\\begin{equation}\n  ¦\n\\end{equation}"],
        @[@"Align",@"\\begin{align}\n  ¦ &= \\\\\n\\end{align}"],
        @[@"Figure",@"\\begin{figure}[ht]\n  \\centering\n  \\includegraphics[width=0.8\\linewidth]{¦}\n  \\caption{}\n\\end{figure}"],
        @[@"Table",@"\\begin{tabular}{ll}\n  ¦ & \\\\\n  \\hline\n   & \\\\\n\\end{tabular}"],
        @[@"Bullet list",@"\\begin{itemize}\n  \\item ¦\n\\end{itemize}"],
        @[@"Numbered list",@"\\begin{enumerate}\n  \\item ¦\n\\end{enumerate}"],
        @[@"Code block",@"\\begin{verbatim}\n¦\n\\end{verbatim}"],
        @[@"Include file",@"\\input{¦}"], @[@"Citation",@"\\cite{¦}"], @[@"Reference",@"\\ref{¦}"],
        @[@"Label",@"\\label{¦}"], @[@"Page break",@"\\newpage\n¦"]
    ];
    for (NSArray *snippet in snippets) item(menu,snippet[0],nil,self,@selector(insertSnippet:)).representedObject = snippet[1];
    return menu;
}
- (void)showInsert:(NSView *)sender { [BLGlassMenu show:self.insertMenu below:sender]; }
- (void)insertSnippet:(NSMenuItem *)sender { [self wrap:sender.representedObject]; }
- (void)wrap:(NSString *)snippet {
    if (!self.source.editable) return;
    [self.window makeFirstResponder:self.source];
    NSRange selection = self.source.selectedRange;
    NSString *text = [self.source.string substringWithRange:selection];
    NSRange marker = [snippet rangeOfString:@"¦"];
    if (marker.location == NSNotFound) return;
    [self.source insertText:[snippet stringByReplacingCharactersInRange:marker withString:text] replacementRange:selection];
    self.source.selectedRange = NSMakeRange(selection.location+marker.location,text.length);
}

- (void)editLines:(NSInteger)mode {
    if (!self.source.editable) return;
    NSString *text = self.source.string;
    NSRange selection = self.source.selectedRange;
    NSRange range = [text lineRangeForRange:selection];
    NSString *lines = [text substringWithRange:range];
    BOOL uncomment = mode == 0 && ![pattern(@"^[ \\t]*(?![% \\t\\r\\n]).") firstMatchInString:lines options:0 range:NSMakeRange(0,lines.length)];
    NSMutableString *changed = [NSMutableString string];
    NSUInteger start = 0;
    do {
        NSRange line = [lines lineRangeForRange:NSMakeRange(start,0)];
        NSString *part = [lines substringWithRange:line];
        if (mode > 0) [changed appendFormat:@"%@%@",self.indentString,part];
        else if (mode < 0) [changed appendString:[part substringFromIndex:[part hasPrefix:self.indentString] ? self.indentString.length : ([part hasPrefix:@" "] || [part hasPrefix:@"\t"]) ? 1 : 0]];
        else if (uncomment) [changed appendString:[pattern(@"^([ \\t]*)% ?") stringByReplacingMatchesInString:part options:0 range:NSMakeRange(0,part.length) withTemplate:@"$1"]];
        else [changed appendFormat:@"%% %@",part];
        start = NSMaxRange(line);
    } while (start < lines.length);
    [self.source insertText:changed replacementRange:range];
    if (selection.length) self.source.selectedRange = NSMakeRange(range.location,changed.length);
    else {
        NSInteger delta = (NSInteger)changed.length-(NSInteger)range.length;
        self.source.selectedRange = NSMakeRange(MAX((NSInteger)range.location,(NSInteger)selection.location+delta),0);
    }
}
- (void)commentLines:(id)sender { (void)sender; [self editLines:0]; }

- (NSMenu *)sourceMenu {
    NSMenu *menu = actions(@"Code");
    NSTextView *v = self.source;
    if (v.editable) {
        item(menu,@"Undo",@"arrow.uturn.backward",self,@selector(undo:)).enabled = self.sourceUndo.canUndo;
        item(menu,@"Redo",@"arrow.uturn.forward",self,@selector(redo:)).enabled = self.sourceUndo.canRedo;
        [menu addItem:NSMenuItem.separatorItem];
        item(menu,@"Cut",@"scissors",v,@selector(cut:)).enabled = v.selectedRange.length != 0;
    }
    item(menu,@"Copy",@"doc.on.doc",v,@selector(copy:)).enabled = v.selectedRange.length != 0;
    if (v.editable) item(menu,@"Paste",@"clipboard",v,@selector(paste:));
    item(menu,@"Select All",nil,v,@selector(selectAll:));
    [menu addItem:NSMenuItem.separatorItem];
    [self addDiscussionItems:menu];
    if (v.editable) {
        item(menu,@"Insert",@"plus",nil,NULL).submenu = self.insertMenu;
        item(menu,@"Toggle source comment",@"percent",self,@selector(commentLines:)).keyEquivalent = @"/";
        NSMenuItem *complete=item(menu,@"Complete LaTeX",@"chevron.right",self,@selector(completeCommand:));
        complete.keyEquivalent=@" ";
        complete.keyEquivalentModifierMask=NSEventModifierFlagControl;
    }
    item(menu,@"Go to Definition",@"arrow.turn.down.right",self,@selector(goToDefinition:)).keyEquivalent = @"j";
    item(menu,@"Find selection in PDF",@"chevron.right",self,@selector(findInPDF:)).enabled = self.renderedPDF && v.selectedRange.length;
    item(menu,@"Find and replace…",@"magnifyingglass",self,@selector(searchFile:));
    item(menu,@"Go to line…",@"number",self,@selector(goToLine:));
    [self addSourceCheckItems:menu];
    return menu;
}

- (void)completeCommand:(id)sender {
    (void)sender;
    [self focusSource];
    [self updateCompletions:YES];
}

- (BOOL)handleShortcut:(NSEvent *)event {
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    NSEventModifierFlags cmd = NSEventModifierFlagCommand, shift = NSEventModifierFlagShift, ctrl = NSEventModifierFlagControl;
    NSEventModifierFlags flags = event.modifierFlags & (cmd|shift|ctrl|NSEventModifierFlagOption);
    if (event.keyCode==48 && (flags==ctrl || flags==(ctrl|shift)) && self.openTabs.count>1) {
        [self cycleFileTab:flags==(ctrl|shift)];return YES;
    }
    if (flags==(cmd|NSEventModifierFlagOption) && [key isEqual:@"w"] && [self canCloseTab:self.active]) {
        [self closeActiveFileTab:nil];return YES;
    }
    if (flags==(cmd|NSEventModifierFlagOption) && [key isEqual:@"0"]) { [self resetSplit:nil]; return YES; }
    if (flags==(cmd|shift) && [key isEqual:@"j"]) { [self syncCursor:nil]; return YES; }
    if (flags==(cmd|NSEventModifierFlagOption) && ([key isEqual:@"["] || [key isEqual:@"]"])) {
        [self foldLevel:[key isEqual:@"["] ? 0 : -1]; return YES;
    }
    if (flags == cmd && [key isEqual:@"\r"]) { [self compile:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"f"]) {
        if (self.pdfHasFocus && self.renderedPDF) [self searchPDF:nil];
        else [self find:NO];
        return YES;
    }
    if (flags == cmd && [key isEqual:@"p"]) { [self printPDF:nil]; return YES; }
    if (flags == cmd && ([key isEqual:@"["] || [key isEqual:@"]"])) { [self navigate:[key isEqual:@"["]]; return YES; }
    if (self.renderedPDF && (flags & ~shift) == cmd) {
        if ([key isEqual:@"+"] || [key isEqual:@"="]) { [self pageAction:self.zoomIn]; return YES; }
        if ([key isEqual:@"-"]) { [self pageAction:self.zoomOut]; return YES; }
        if ([key isEqual:@"0"]) { [self pageAction:self.fit]; return YES; }
    }
    if ((flags & ~shift) == cmd && [key isEqual:@"g"]) {
        if (self.pdfHasFocus && self.renderedPDF) {
            if (self.pdfNeedle.length) [self findPDFText:self.pdfNeedle backwards:(flags & shift)!=0];
            else [self searchPDF:nil];
            return YES;
        }
        if (!self.finding) [self find:NO];
        [self findAction:(flags & shift) ? self.findPrevious : self.findNext];
        return YES;
    }
    if (self.liveSearch && self.projectQuery.currentEditor && event.keyCode==53) { [self resetOutline:nil]; [self focusSource]; return YES; }
    if (self.finding && event.keyCode == 53) { [self findAction:self.findClose]; return YES; }
    if ((flags == ctrl || flags == (cmd|NSEventModifierFlagOption)) && [key isEqual:@"h"]) { [self find:YES]; return YES; }
    if (flags == (cmd|shift) && [key isEqual:@"f"]) { [self searchProject:nil]; return YES; }
    if (flags == (cmd|shift) && [key isEqual:@"l"]) { [self goToLine:nil]; return YES; }
    NSTextView *source = self.source;
    if (self.window.firstResponder != source || source.hasMarkedText) return NO;
    if (event.keyCode==48 && !(flags & ~shift) && [self expandMarker:flags==shift]) return YES;
    if (flags == shift && event.keyCode == 109) {
        NSRect rect = [source firstRectForCharacterRange:source.selectedRange actualRange:NULL];
        NSRect local = [source convertRect:[self.window convertRectFromScreen:rect] fromView:nil];
        [BLGlassMenu show:self.sourceMenu at:NSMakePoint(NSMinX(local),NSMaxY(local)) inView:source];
        return YES;
    }
    if (flags == cmd && event.keyCode == 115) { [source moveToBeginningOfDocument:nil]; return YES; }
    if (flags == cmd && event.keyCode == 119) { [source moveToEndOfDocument:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"j"]) { [self goToDefinition:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"c"]) { [source copy:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"a"]) { [source selectAll:nil]; return YES; }
    if (!source.editable) return NO;
    if (flags == shift && (event.keyCode==36 || event.keyCode==76)) {
        [source insertText:@"\n" replacementRange:source.selectedRange]; return YES;
    }
    if (flags == cmd && [key isEqual:@"x"]) { [source cut:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"v"]) { [source paste:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"z"]) { [self undo:nil]; return YES; }
    if ((flags == cmd && [key isEqual:@"y"]) || (flags == (cmd|shift) && [key isEqual:@"z"])) { [self redo:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"/"]) { [self commentLines:nil]; return YES; }
    if (flags == cmd && [key isEqual:@"b"]) { [self wrap:@"\\textbf{¦}"]; return YES; }
    if (flags == cmd && [key isEqual:@"i"]) { [self wrap:@"\\textit{¦}"]; return YES; }
    if (flags == cmd && [key isEqual:@"d"]) { [source insertText:@"" replacementRange:[source.string lineRangeForRange:source.selectedRange]]; return YES; }
    if ((flags & ~shift) == cmd && [key isEqual:@"u"]) {
        if (flags & shift) [source lowercaseWord:nil]; else [source uppercaseWord:nil];
        return YES;
    }
    if (flags == ctrl && [key isEqual:@" "]) { [self completeCommand:nil]; return YES; }
    if (!(flags & ~shift) && event.keyCode == 48) {
        if (!flags && [self advanceCompletionArgument]) return YES;
        if ((flags & shift) || source.selectedRange.length) [self editLines:(flags & shift) ? -1 : 1];
        else [source insertText:self.indentString replacementRange:source.selectedRange];
        return YES;
    }
    return NO;
}

#pragma mark - Local compilation and PDF preview

- (void)showCompilerMenu:(NSView *)sender {
    [BLGlassMenu show:self.compilerMenu below:sender];
}
- (NSMenu *)compilerMenu {
    NSMenu *menu = actions(@"Compiler settings");
    item(menu,self.busy ? @"Stop compilation" : @"Compile",@"play",self,@selector(compile:)).enabled = !self.readOnly && !self.brokenProject;
    NSMenuItem *autoCompile = item(menu,@"Auto compile",@"arrow.triangle.2.circlepath",self,@selector(toggleAutomatic:));
    autoCompile.state = self.automatic ? NSControlStateValueOn : NSControlStateValueOff;
    [self addBuildOptions:menu];
    autoCompile.enabled = !self.readOnly && !self.brokenProject;
    NSMenu *engines = childMenu(menu,@"Compiler",@"gearshape");
    for (NSString *engine in BLTeXCompiler.engines) {
        NSMenuItem *option = item(engines,engine,nil,self,@selector(changeEngine:));
        option.representedObject = engine;
        option.state = [engine isEqual:self.engine] ? NSControlStateValueOn : NSControlStateValueOff;
        option.enabled = !self.readOnly && !self.brokenProject;
    }
    NSMenu *main = childMenu(menu,@"Main file",@"doc.text");
    for (NSString *path in sortedPaths(self.files)) {
        if (!isMain(path)) continue;
        NSMenuItem *option = item(main,path,nil,self,@selector(setMainFile:));
        option.representedObject = path;
        option.state = [path isEqual:self.root] ? NSControlStateValueOn : NSControlStateValueOff;
        option.enabled = !self.readOnly && !self.brokenProject;
    }
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Logs and errors",@"doc.text.magnifyingglass",self,@selector(toggleLog:));
    item(menu,@"Export PDF…",@"arrow.down.doc",self,@selector(exportPDF:)).enabled = !self.brokenProject && !self.readOnly && self.root!=nil;
    return menu;
}
- (void)changeEngine:(NSMenuItem *)sender { [self setCompilerValue:sender.representedObject main:NO]; }
- (void)toggleAutomatic:(id)sender {
    (void)sender;
    self.automatic = !self.automatic;
    if (self.automatic) [self scheduleCompilation];
    else [self.pendingCompile invalidate];
}
- (void)scheduleCompilation {
    [self.pendingCompile invalidate];
    if (self.pausedAuto) return;
    __weak BLTeXEditor *weakSelf = self;
    self.pendingCompile = [NSTimer scheduledTimerWithTimeInterval:[self buildDelay] repeats:NO block:^(NSTimer *timer) {
        (void)timer;
        if (!weakSelf.busy && weakSelf.automatic) [weakSelf compile:nil];
    }];
}
- (void)stop {
    self.job++; self.syncSerial++; self.waitingJump=nil;
    [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowDidEndSheetNotification object:nil];
    self.pendingPDFExport=NO;
    [self.pendingCompile invalidate];
    [self.compiler cancel];
    self.busy = self.openingPreview = NO;
    [self updateControls];
}

// TeX reports where its argument scanner gave up, which may be the \par
// following an incomplete parameter count. Only propose a change for a
// matching, uncommented declaration. Never rewrite the input to a build.
- (NSDictionary *)diagnoseIssue:(NSDictionary *)issue {
    NSString *message = issue[@"message"];
    NSUInteger line = [issue[@"line"] unsignedIntegerValue];
    if (line < 2 || ![message containsString:@"Paragraph ended before \\@newcommand was complete"])
        return issue;
    NSString *text = decodeText(self.files[issue[@"file"]]);
    NSUInteger pos = 0;
    for (NSUInteger i = 1; i < line-1 && pos < text.length; i++)
        pos = NSMaxRange([text lineRangeForRange:NSMakeRange(pos,0)]);
    if (pos >= text.length) return issue;
    NSUInteger end, next;
    [text getLineStart:NULL end:&next contentsEnd:&end forRange:NSMakeRange(pos,0)];
    if (next >= text.length) return issue;
    NSString *header = [text substringWithRange:NSMakeRange(pos,end-pos)];
    NSRegularExpression *declaration = pattern(@"^[ \\t]*\\\\(?:newcommand|renewcommand|providecommand)\\*?"
        @"[ \\t]*\\{[ \\t]*(\\\\[a-zA-Z@]+)[ \\t]*\\}[ \\t]*(\\[[0-9])([ \\t]*)(\\{?)(%.*)?$");
    NSTextCheckingResult *match = [declaration firstMatchInString:header options:0 range:NSMakeRange(0,header.length)];
    if (!match) return issue;
    NSString *body = [text substringWithRange:[text lineRangeForRange:NSMakeRange(next,0)]];
    if (![pattern(@"^[ \\t]*\\\\par\\b") firstMatchInString:body options:0 range:NSMakeRange(0,body.length)]) return issue;
    BOOL brace = [match rangeAtIndex:4].length > 0;
    NSString *insert = brace ? @"]" : [match rangeAtIndex:5].location != NSNotFound ? @"]{" : @"]{%";
    NSString *name = [header substringWithRange:[match rangeAtIndex:1]];
    NSString *count = [header substringWithRange:[match rangeAtIndex:2]];
    NSMutableDictionary *diagnosis = issue.mutableCopy;
    diagnosis[@"message"] = [NSString stringWithFormat:@"Incomplete definition of %@. Insert “%@” after “%@”.",name,insert,count];
    diagnosis[@"line"] = @(line-1);
    diagnosis[@"insert"] = insert;
    diagnosis[@"offset"] = @(pos+NSMaxRange([match rangeAtIndex:2]));
    return diagnosis;
}

// pdfTeX, XeTeX and LuaTeX use file:line: diagnostics. For errors without
// a location (including missing fonts), preserve the engine's error rather
// than the generic status reported by latexmk at the end of the log.
- (NSArray<NSDictionary *> *)issuesForLog:(NSString *)log {
    NSMutableArray *issues = [NSMutableArray array];
    NSRegularExpression *rx = pattern(@"^(?:\\./)?([^:\\r\\n]+?\\.\\w+):(\\d+):[ \\t]*(.+)$");
    [rx enumerateMatchesInString:log options:0 range:NSMakeRange(0,log.length) usingBlock:^(NSTextCheckingResult *m, NSMatchingFlags flags, BOOL *stop) {
        (void)flags;
        NSString *path = [log substringWithRange:[m rangeAtIndex:1]];
        NSString *message = [log substringWithRange:[m rangeAtIndex:3]];
        if ([message containsString:@"Fatal error occurred"] || [message hasPrefix:@"warning:"]) return;
        // A log may contain an absolute path into the temporary workspace.
        // Navigate only to exact project paths, never arbitrary log paths.
        if (path.isAbsolutePath) {
            NSRange prefix = [path rangeOfString:@"/project/" options:NSBackwardsSearch];
            if (prefix.location != NSNotFound) path = [path substringFromIndex:NSMaxRange(prefix)];
        }
        NSUInteger line = [log substringWithRange:[m rangeAtIndex:2]].integerValue;
        BOOL known = self.files[path] && isSource(path);
        NSDictionary *issue = [self diagnoseIssue:@{@"file":known ? path : @"", @"line":@(known ? line : 0),
                                @"message":message, @"range":[NSValue valueWithRange:m.range]}];
        if (![issues.lastObject[@"file"] isEqual:issue[@"file"]] || ![issues.lastObject[@"line"] isEqual:issue[@"line"]])
            [issues addObject:issue];
        if (issues.count >= 100) *stop = YES;
    }];
    if (issues.count) return issues;
    NSRange error = [log rangeOfString:@"(?im)^(?:!|error:|fatal:|ERROR - |.*: (?:fatal )?error:).+"
                               options:NSRegularExpressionSearch];
    NSUInteger line = 0;
    if (error.location != NSNotFound) {
        NSRange rest = NSMakeRange(NSMaxRange(error),log.length-NSMaxRange(error));
        NSTextCheckingResult *context = [pattern(@"^l\\.(\\d+)\\s") firstMatchInString:log options:0 range:rest];
        if (context) line = [log substringWithRange:[context rangeAtIndex:1]].integerValue;
    } else {
        // Setup, sandbox, timeout and output validation errors are returned
        // directly by the build runner, outside TeX's own diagnostic format.
        NSRange last = [log rangeOfCharacterFromSet:NSCharacterSet.whitespaceAndNewlineCharacterSet.invertedSet
                                             options:NSBackwardsSearch];
        if (last.location != NSNotFound) error = [log lineRangeForRange:last];
    }
    NSString *message = error.location != NSNotFound ? [log substringWithRange:error] : @"No readable PDF was produced.";
    if ([message hasPrefix:@"! "]) message = [message substringFromIndex:2];
    return @[[self diagnoseIssue:@{@"file":line ? self.root : @"", @"line":@(line), @"message":message,
               @"range":[NSValue valueWithRange:error]}]];
}

- (void)displayIssue:(NSUInteger)index {
    NSDictionary *issue = self.issues[index];
    BOOL located = [issue[@"line"] unsignedIntegerValue] > 0;
    self.errorLocation.stringValue = located ? [NSString stringWithFormat:@"%@  ·  Line %@",issue[@"file"],issue[@"line"]] : @"Compilation failed";
    self.errorLocation.toolTip = self.errorLocation.stringValue;
    self.errorDetail.stringValue = issue[@"message"];
    self.errorDetail.toolTip = issue[@"message"];
    self.errorButton.title = located ? (self.issues.count > 1 ? @"Next issue" : @"Go to line") : @"Show source";
    [self.errorButton setAccessibilityLabel:self.errorButton.title];
    self.errorButton.toolTip = located ? @"Open the file and select the line that failed" : @"Return to the source editor";
    self.repairButton.toolTip = issue[@"insert"] ? [NSString stringWithFormat:
        @"Insert “%@” on line %@ and recompile. Press ⌘Z to undo.",issue[@"insert"],issue[@"line"]] : nil;
    NSRange range = [issue[@"range"] rangeValue];
    if (range.location != NSNotFound && NSMaxRange(range) <= self.log.string.length) {
        [self.log.layoutManager addTemporaryAttribute:NSForegroundColorAttributeName value:BLRGB(0xB43831)
                                     forCharacterRange:range];
    }
    self.needsLayout = YES;
    [self layoutSubtreeIfNeeded];
    if (range.location != NSNotFound) [self.log scrollRangeToVisible:range];
    self.source.needsDisplay = YES;
}

- (void)repairIssue:(id)sender {
    (void)sender;
    if (self.busy || self.readOnly || self.brokenProject || self.currentIssue >= self.issues.count) return;
    NSDictionary *issue = self.issues[self.currentIssue];
    NSString *insert = issue[@"insert"], *path = issue[@"file"];
    if (!insert.length || !self.files[path]) return;
    [self revealIssue:issue];
    NSUInteger offset = [issue[@"offset"] unsignedIntegerValue];
    // Edits clear the issue list. Verify the offset still refers to the
    // exact file that failed, including its original line endings.
    if (![self.active isEqual:path] || !self.source.editable || offset > self.source.string.length ||
        ![self.source.string isEqual:decodeText(self.files[path])] || ![self.issues containsObject:issue]) return;
    [self.source breakUndoCoalescing];
    [self.source insertText:insert replacementRange:NSMakeRange(offset,0)];
    [self.source breakUndoCoalescing];
    [self.sourceUndo setActionName:@"Fix LaTeX command"];
    [self.source scrollRangeToVisible:self.source.selectedRange];
    [self compile:nil];
}

- (void)nextIssue:(id)sender {
    (void)sender;
    if (!self.issues.count) return;
    NSUInteger index = self.currentIssue;
    if ([self.issues[index][@"file"] isEqual:self.active] && self.source.selectedRange.length &&
        lineNumber(self.source.string,self.source.selectedRange.location) == [self.issues[index][@"line"] unsignedIntegerValue])
        self.currentIssue = index = (index+1) % self.issues.count;
    NSDictionary *issue = self.issues[index];
    [self displayIssue:index];
    [self revealIssue:issue];
}

- (void)revealIssue:(NSDictionary *)issue {
    if (![issue[@"line"] unsignedIntegerValue]) { [self focusSource]; return; }
    NSString *path = issue[@"file"];
    if (!self.files[path]) return;
    for (NSString *folder in self.folded.copy) {
        if ([path hasPrefix:[folder stringByAppendingString:@"/"]]) [self.folded removeObject:folder];
    }
    [self openPath:path];
    [self jumpToLine:[issue[@"line"] unsignedIntegerValue]];
}
- (void)toggleLog:(id)sender {
    (void)sender;
    self.showLogs = !self.showLogs;
    self.preferPDF = self.showLogs || self.renderedPDF;
    if (self.layoutMode == 1) self.layoutMode = 0;
    [self updateControls];
    [self layoutSubtreeIfNeeded];
    reveal(self.showLogs ? (NSView *)self.logScroll : self.pdf);
}
- (void)compile:(id)sender {
    if (self.busy) {
        BOOL resume=self.pendingPDFExport && !sender;
        [self stop]; self.pendingPDFExport=resume;
        if (sender) {
            self.status.stringValue = @"Compilation stopped";
            return;
        }
    }
    if (!self.root || self.brokenProject || self.readOnly) return;
    [self.pendingCompile invalidate];
    NSUInteger job = ++self.job;
    NSUInteger revision = self.revision;
    self.busy = YES;
    self.status.textColor = slate();
    self.status.stringValue = @"Compiling…";
    [self updateControls];
    __weak BLTeXEditor *owner = self;
    NSTimeInterval started=NSProcessInfo.processInfo.systemUptime;
    NSString *partial=self.partial; self.partial=nil;
    NSDictionary *inputs=[self inputsForChapter:partial];
    self.compiler.limits=self.settingsData[@"limits"];
    [self.compiler compileFiles:inputs main:self.root engine:self.engine completion:^(NSData *pdf, NSString *log) {
        BLTeXEditor *editor = owner;
        if (!editor || editor.job != job) return;
        BOOL opening = editor.openingPreview;
        editor.busy = editor.openingPreview = NO;
        BOOL current = revision == editor.revision;
        PDFDocument *document = pdf.length ? [[PDFDocument alloc] initWithData:pdf] : nil;
        // Capture only now. The user may have navigated while TeX was running.
        BOOL replacing = editor.pdf.document != nil;
        BLPreviewAnchor anchor = previewAnchor(editor.pdf);
        NSRect sourceBounds = editor.sourceScroll.contentView.bounds;
        NSUInteger first = NSNotFound;
        CGFloat lineY = 0;
        if (current && !document.pageCount && editor.layoutMode==1 && editor.source.string.length &&
            !editor.sourceScroll.hidden && NSMinY(sourceBounds)>0) {
            NSPoint p = NSMakePoint(editor.source.textContainerOrigin.x+1,NSMinY(sourceBounds)+1);
            first = MIN(editor.source.string.length-1,[editor.source characterIndexForInsertionAtPoint:p]);
            lineY = sourceLineY(editor.source,first);
        }
        editor.log.string = log ?: @"";
        [editor captureBuild:log pdf:pdf start:started partial:partial];
        editor.currentIssue = 0;
        editor.issues = current && !document.pageCount ? [editor issuesForLog:editor.log.string] : @[];
        editor.warningRevision=current ? revision : 0;
        [editor refreshSourceIssues];
        editor.status.textColor = editor.issues.count ? BLRGB(0xB43831) : slate();
        editor.source.needsDisplay = YES;
        [editor.log scrollPoint:NSZeroPoint];
        if (document.pageCount) {
            [editor clearBoxMarks];
            editor.priorPDF=editor.renderedPDF;
            [editor noteSuccessfulBuild:started];
            editor.partialOutput=partial.length>0;
            editor.map=editor.compiler.sourceMap; editor.mappedInputs=inputs;
            editor.renderedPDF = pdf;
            editor.renderedRevision = revision;
        }
        if (current) {
            editor.showLogs = !document.pageCount;
            if (editor.showLogs) {
                editor.status.stringValue = @"Compilation failed";
                if (editor.failureSignal) editor.failureSignal();
                if (editor.layoutMode == 1) editor.layoutMode = 0;
                editor.preferPDF = YES;
            } else {
                editor.status.stringValue = partial ? [@"Partial · " stringByAppendingString:partial] : @"Compiled";
                if (!replacing && !editor.automatic && !editor.layoutMode) editor.preferPDF = !opening && editor.divider.hidden;
            }
        } else editor.status.stringValue = editor.renderedPDF ? @"Preview out of date" : @"Ready to compile";
        [editor updateControls];
        if (editor.issues.count) [editor displayIssue:0];
        [editor layoutSubtreeIfNeeded];
        if (document.pageCount) editor.pdf.document = document;
        if (editor.pdf.document) {
            if (!replacing && editor.savedViewport) {
                anchor=[editor restoredAnchor]; editor.savedViewport=nil;
            }
            restorePreview(editor.pdf,anchor);
            if (document.pageCount) { [editor synchronizePreviews]; [editor drawBoxMarks]; }
            [editor pageChanged:nil];
        }
        if (first!=NSNotFound && NSWidth(sourceBounds)!=NSWidth(editor.sourceScroll.contentView.bounds))
            sourceBounds.origin.y += sourceLineY(editor.source,first)-lineY;
        scrollPane(editor.sourceScroll,sourceBounds.origin);
        if (current && !editor.automatic && (!replacing || editor.showLogs))
            reveal(editor.showLogs ? (NSView *)editor.logScroll : editor.pdf);
        if (editor.automatic && editor.revision != revision) [editor scheduleCompilation];
        [editor finishPendingJump:document.pageCount>0 || !current];
        if (!editor.busy) [editor finishPDFExport:current success:document.pageCount>0];
    }];
}
- (void)pageChanged:(NSNotification *)note {
    (void)note;
    NSUInteger page = previewPage(self.pdf)+1;
    self.pages.stringValue = [NSString stringWithFormat:@"%lu / %lu",(unsigned long)page,(unsigned long)self.pdf.document.pageCount];
    self.next.enabled = page < self.pdf.document.pageCount;
    self.previous.enabled = page > 1;
}
- (void)controlTextDidEndEditing:(NSNotification *)notification {
    if (notification.object != self.zoomPercent || self.endingZoomEdit) return;
    CGFloat scale;
    if (![self.zoomPercent.stringValue isEqual:previewPercentage(self.pdf)] &&
        parsePreviewScale(self.zoomPercent.stringValue,&scale)) setPreviewScale(self.pdf,scale);
    [self updatePreviewScale:nil];
}
- (void)updatePreviewScale:(NSNotification *)notification {
    (void)notification;
    if (!self.pdf.document.pageCount) return;
    if (!self.zoomPercent.currentEditor) {
        NSString *label=previewPercentage(self.pdf);
        if (![self.zoomPercent.stringValue isEqual:label]) self.zoomPercent.stringValue=label;
    }
    self.zoomIn.enabled = self.pdf.scaleFactor<maxPreviewScale-.00001;
    self.zoomOut.enabled = self.pdf.scaleFactor>minPreviewScale+.00001;
    self.fit.active = self.pdf.autoScales;
}
- (void)pageAction:(NSButton *)sender {
    if (sender == self.previous) [self.pdf goToPreviousPage:nil];
    else if (sender == self.next) [self.pdf goToNextPage:nil];
    else if (sender == self.zoomOut) [self.pdf zoomOut:nil];
    else if (sender == self.zoomIn) [self.pdf zoomIn:nil];
    else {
        BLPreviewAnchor anchor = previewAnchor(self.pdf);
        anchor.fit = YES;
        restorePreview(self.pdf,anchor);
    }
    [self updatePreviewScale:nil];
}
@end
