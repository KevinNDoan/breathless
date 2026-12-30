#import "material.h"
#import "appearance.h"
#import "dialogs.h"
#import "manuscriptwriter.h"
#import "editor.h"
#import "glass.h"
#import <AVFoundation/AVFoundation.h>
#import <PDFKit/PDFKit.h>
#import <ImageIO/ImageIO.h>

static NSArray *mediaExtensions(void) {
    return @[@"m4v",@"mov",@"mp4",@"mp3",@"m4a",@"wav",@"aif",@"aiff",@"flac",@"aac"];
}

static BOOL imageType(UTType *type, NSString *ext) {
    return [type conformsToType:UTTypeImage] || [@[@"tiff",@"tif",@"jpg",@"jpeg",@"png",@"gif",@"webp",
        @"heic",@"heif",@"svg",@"bmp"] containsObject:ext];
}
static BOOL audioType(NSString *ext) {
    return [mediaExtensions() containsObject:ext] && ![@[@"m4v",@"mov",@"mp4"] containsObject:ext];
}

// File-type lookups via Launch Services can be unavailable to an offline
// preview helper. Use known types for the standard research formats.
static UTType *materialType(NSString *ext) {
    return @{@"tif":UTTypeTIFF,@"tiff":UTTypeTIFF,@"jpg":UTTypeJPEG,@"jpeg":UTTypeJPEG,
             @"png":UTTypePNG,@"heic":UTTypeHEIC,@"gif":UTTypeGIF,@"webp":UTTypeWebP,
             @"svg":UTTypeSVG,@"bmp":UTTypeBMP,@"wav":UTTypeWAV,@"aif":UTTypeAIFF,
             @"aiff":UTTypeAIFF,@"mp3":UTTypeMP3,@"m4a":UTTypeMPEG4Audio,@"mp4":UTTypeMPEG4Movie,
             @"mov":UTTypeQuickTimeMovie}[ext] ?: [UTType typeWithFilenameExtension:ext];
}

NSArray<UTType *> *BLMaterialTypes(void) {
    NSMutableOrderedSet *types = [NSMutableOrderedSet orderedSetWithArray:@[UTTypePlainText,UTTypeImage,UTTypePDF,UTTypeRTF,UTTypeRTFD]];
    NSArray *extensions = @[@"md",@"markdown",@"txt",@"doc",@"docx",@"odt",@"fdx",@"fountain",@"html",@"htm",@"webarchive"];
    for (NSString *ext in [extensions arrayByAddingObjectsFromArray:mediaExtensions()]) {
        UTType *type = materialType(ext);
        if (type) [types addObject:type];
    }
    return types.array;
}

static NSError *readError(NSString *message) {
    return [NSError errorWithDomain:@"com.breathless.manuscript" code:1 userInfo:@{NSLocalizedDescriptionKey:message}];
}

static NSFont *writingFont(CGFloat size) {
    return [NSFont fontWithName:@"Palatino" size:size] ?: [NSFont systemFontOfSize:size];
}

static NSFont *traits(NSFont *font, BOOL bold, BOOL italic) {
    NSFontManager *fonts = NSFontManager.sharedFontManager;
    if (bold) font = [fonts convertFont:font toHaveTrait:NSBoldFontMask] ?: font;
    if (italic) font = [fonts convertFont:font toHaveTrait:NSItalicFontMask] ?: font;
    return font;
}

static NSAttributedString *markdown(NSString *source) {
    NSMutableAttributedString *result = [NSMutableAttributedString new];
    NSAttributedStringMarkdownParsingOptions *options = [NSAttributedStringMarkdownParsingOptions new];
    options.interpretedSyntax = NSAttributedStringMarkdownInterpretedSyntaxInlineOnlyPreservingWhitespace;
    NSFont *mono = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    BOOL code = NO;
    NSArray *lines = [source componentsSeparatedByString:@"\n"];
    for (NSUInteger i=0;i<lines.count;i++) {
        NSString *line = lines[i];
        if ([line hasPrefix:@"```"] || [line hasPrefix:@"~~~"]) { code = !code; continue; }
        NSInteger heading = 0;
        while (!code && heading<6 && (NSUInteger)heading<line.length && [line characterAtIndex:heading]=='#') heading++;
        if (heading && (NSUInteger)heading<line.length && [line characterAtIndex:heading]==' ') line = [line substringFromIndex:heading+1];
        else heading = 0;
        NSMutableParagraphStyle *paragraph = [NSMutableParagraphStyle new];
        paragraph.paragraphSpacing = heading ? 8 : 4;
        paragraph.headerLevel = heading;
        if (!code && [line hasPrefix:@"> "]) {
            paragraph.firstLineHeadIndent = paragraph.headIndent = 24;
            line = [line substringFromIndex:2];
        }
        if (!code && ([line hasPrefix:@"* "] || [line hasPrefix:@"- "] || [line hasPrefix:@"+ "]))
            line = [@"• " stringByAppendingString:[line substringFromIndex:2]];
        NSFont *font = code ? mono : writingFont(heading ? MAX(14,24-heading*2) : 13);
        NSAttributedString *parsed = code ? nil : [[NSAttributedString alloc] initWithMarkdownString:line
            options:options baseURL:nil error:NULL];
        NSMutableAttributedString *row = parsed.mutableCopy ?: [[NSMutableAttributedString alloc] initWithString:line];
        if (i+1 < lines.count) [row appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"]];
        [row addAttributes:@{NSFontAttributeName:font,NSParagraphStyleAttributeName:paragraph} range:NSMakeRange(0,row.length)];
        [parsed enumerateAttribute:NSInlinePresentationIntentAttributeName inRange:NSMakeRange(0,parsed.length) options:0
                        usingBlock:^(NSNumber *intent, NSRange range, BOOL *stop) {
            (void)stop;
            NSUInteger flags = intent.unsignedIntegerValue;
            if (!flags) return;
            NSFont *face = flags & NSInlinePresentationIntentCode ? mono : font;
            face = traits(face, flags & NSInlinePresentationIntentStronglyEmphasized, flags & NSInlinePresentationIntentEmphasized);
            [row addAttribute:NSFontAttributeName value:face range:range];
            if (flags & NSInlinePresentationIntentStrikethrough)
                [row addAttribute:NSStrikethroughStyleAttributeName value:@(NSUnderlineStyleSingle) range:range];
        }];
        [result appendAttributedString:row];
    }
    return result;
}

// Parse the screenplay itself, never title-page fields and notes buried
// elsewhere in the Final Draft XML. Keep script-specific margins and runs.
static NSAttributedString *screenplay(NSData *data, NSError **error) {
    NSXMLDocument *xml = [[NSXMLDocument alloc] initWithData:data options:NSXMLNodeLoadExternalEntitiesNever|NSXMLNodePreserveWhitespace error:error];
    if (!xml) return nil;
    NSArray *paragraphs = [xml nodesForXPath:@"/FinalDraft/Content/Paragraph | /FinalDraft/Content/Paragraph/DualDialogue/Paragraph" error:error];
    if (!paragraphs.count) {
        if (error) *error = readError(@"No screenplay text was found in this Final Draft file.");
        return nil;
    }
    NSMutableAttributedString *text = [NSMutableAttributedString new];
    NSFont *font = [NSFont fontWithName:@"Courier" size:12] ?: [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    for (NSXMLElement *p in paragraphs) {
        NSString *kind = [p attributeForName:@"Type"].stringValue ?: @"";
        NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
        style.firstLineHeadIndent = style.headIndent =
            [@{@"Character":@144,@"Dialogue":@72,@"Parenthetical":@108}[kind] doubleValue];
        if ([kind isEqual:@"Transition"]) style.alignment = NSTextAlignmentRight;
        if ([kind isEqual:@"Scene Heading"]) style.headerLevel = 2;
        if ([kind isEqual:@"Dialogue"]) style.tailIndent = -72;
        style.paragraphSpacing = [@[@"Character",@"Parenthetical"] containsObject:kind] ? 0 : 12;
        for (NSXMLElement *run in [p elementsForName:@"Text"]) {
            NSString *format = [run attributeForName:@"Style"].stringValue;
            NSFont *face = traits(font,[format containsString:@"Bold"],[format containsString:@"Italic"]);
            NSMutableDictionary *attrs = [@{NSFontAttributeName:face,NSParagraphStyleAttributeName:style} mutableCopy];
            if ([format containsString:@"Underline"]) attrs[NSUnderlineStyleAttributeName] = @(NSUnderlineStyleSingle);
            [text appendAttributedString:[[NSAttributedString alloc] initWithString:run.stringValue ?: @"" attributes:attrs]];
        }
        [text appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"
            attributes:@{NSFontAttributeName:font,NSParagraphStyleAttributeName:style}]];
    }
    return text;
}

// Extract readable text from a saved web page without a browser, JavaScript,
// linked stylesheets or remote images.
static void collectHTML(NSXMLNode *node, NSMutableString *output) {
    if (node.kind == NSXMLTextKind) { [output appendString:node.stringValue ?: @""]; return; }
    if (node.kind != NSXMLElementKind) return;
    NSString *name = node.name.lowercaseString;
    if ([@[@"script",@"style",@"noscript",@"iframe",@"head",@"svg",@"template"] containsObject:name]) return;
    BOOL block = [@[@"p",@"div",@"section",@"article",@"li",@"tr",@"h1",@"h2",@"h3",@"h4",@"h5",@"h6"] containsObject:name];
    if (block && output.length && ![output hasSuffix:@"\n"]) [output appendString:@"\n"];
    if ([name isEqual:@"li"]) [output appendString:@"• "];
    for (NSXMLNode *child in node.children) collectHTML(child,output);
    if ([name isEqual:@"br"] || (block && ![output hasSuffix:@"\n"])) [output appendString:@"\n"];
}

static NSAttributedString *savedPage(NSData *data, BOOL archive, BLPart *part, NSError **error) {
    if (archive) {
        id plist = [NSPropertyListSerialization propertyListWithData:data options:NSPropertyListImmutable format:NULL error:error];
        id resource = [plist isKindOfClass:NSDictionary.class] ? plist[@"WebMainResource"] : nil;
        data = [resource isKindOfClass:NSDictionary.class] ? resource[@"WebResourceData"] : nil;
        if ([resource isKindOfClass:NSDictionary.class] && [resource[@"WebResourceURL"] isKindOfClass:NSString.class])
            part.data[@"sourceAddress"]=resource[@"WebResourceURL"];
        if (![data isKindOfClass:NSData.class]) {
            if (error) *error = readError(@"The web archive has no saved page.");
            return nil;
        }
    }
    NSXMLDocument *doc = [[NSXMLDocument alloc] initWithData:data options:NSXMLNodeLoadExternalEntitiesNever|NSXMLDocumentTidyHTML error:error];
    if (!doc.rootElement) return nil;
    if (![part.data[@"sourceAddress"] length]) {
        NSXMLElement *link=(id)[[doc nodesForXPath:@"//link[@rel='canonical']" error:NULL] firstObject];
        NSString *canonical=[link attributeForName:@"href"].stringValue;
        if (canonical.length) part.data[@"sourceAddress"]=canonical;
    }
    NSMutableString *plain = [NSMutableString string];
    collectHTML(doc.rootElement,plain);
    return [[NSAttributedString alloc] initWithString:[plain stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]
                                         attributes:@{NSFontAttributeName:writingFont(13)}];
}

BLPart *BLReadMaterial(NSURL *url, NSError **error) {
    if (!url.fileURL) {
        if (error) *error = readError(@"Choose a file saved on this Mac.");
        return nil;
    }
    NSString *ext = url.pathExtension.lowercaseString;
    NSString *title = url.lastPathComponent.stringByDeletingPathExtension;
    BLPart *part = [BLPart named:title.length ? title : url.lastPathComponent folder:NO];
    NSDictionary *formats = @{@"doc":NSDocFormatTextDocumentType,@"docx":NSOfficeOpenXMLTextDocumentType,
        @"odt":NSOpenDocumentTextDocumentType,@"rtf":NSRTFTextDocumentType,@"rtfd":NSRTFDTextDocumentType};
    NSAttributedString *text;
    if (formats[ext]) {
        text = [[NSAttributedString alloc] initWithURL:url options:@{NSDocumentTypeDocumentOption:formats[ext]}
                                      documentAttributes:NULL error:error];
    } else {
        UTType *type = materialType(ext);
        BOOL pdf = [ext isEqual:@"pdf"];
        BOOL image = imageType(type,ext);
        BOOL media = [mediaExtensions() containsObject:ext];
        if (pdf || image || media) {
            NSData *data = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:error];
            if (!data) return nil;
            PDFDocument *document = pdf ? [[PDFDocument alloc] initWithData:data] : nil;
            if (!data.length || (pdf && !document.pageCount) || (image && ![[NSImage alloc] initWithData:data].isValid)) {
                if (error) *error = readError(document.isLocked ? @"Unlock the PDF before importing it." : @"Unable to read this research file.");
                return nil;
            }
            part.data[@"asset"] = [data base64EncodedStringWithOptions:0];
            part.data[@"extension"] = ext;
            part.data[@"exclude"] = @YES;
            part.data[@"icon"] = pdf ? @"doc.richtext" : image ? @"photo" :
                audioType(ext) ? @"waveform" : @"film";
            if (pdf) part.data[@"body"] = document.string ?: @"";
            return part;
        }
        if ([@[@"fdx",@"html",@"htm",@"webarchive"] containsObject:ext]) {
            NSData *data = [NSData dataWithContentsOfURL:url options:0 error:error];
            if (!data) return nil;
            if ([ext isEqual:@"fdx"]) {
                text = screenplay(data,error);
                part.data[@"icon"] = @"theatermasks";
            } else {
                text = savedPage(data,[ext isEqual:@"webarchive"],part,error);
                part.data[@"articleBody"]=text.string ?: @"";
                part.data[@"webCapture"]=[data base64EncodedStringWithOptions:0];
                part.data[@"captured"]=[[NSISO8601DateFormatter new] stringFromDate:NSDate.date];
                if (![part.data[@"sourceAddress"] length]) part.data[@"sourceAddress"]=url.lastPathComponent;
                part.data[@"icon"] = @"globe";
            }
        } else {
            NSString *source = [NSString stringWithContentsOfURL:url usedEncoding:NULL error:error];
            if (!source) return nil;
            source = [[source stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"]
                stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
            if ([ext isEqual:@"md"] || [ext isEqual:@"markdown"]) text = markdown(source);
            else {
                part.data[@"body"] = source;
                part.data[@"rtfd"] = @"";
                return part;
            }
        }
    }
    if (!text) return nil;
    // Use the same serializer as the editor so heading levels, paragraph
    // margins and embedded figures survive the first project reload.
    BLWritingView *view = [[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,500,500)];
    view.richText = view.importsGraphics = YES;
    [view.textStorage setAttributedString:text];
    NSString *archive = [view encodedDocument:error];
    if (!archive) return nil;
    part.data[@"body"] = text.string;
    part.data[@"rtfd"] = archive;
    return part;
}

#pragma mark - Embedded research

// Serve AVFoundation byte ranges directly from the binder. No original URL,
// temporary file, or untrusted external media reference is needed for playback.
@interface BLMediaSource : NSObject <AVAssetResourceLoaderDelegate>
@property (nonatomic,strong) NSData *bytes;
@property (nonatomic,strong) UTType *type;
@end
@implementation BLMediaSource
- (BOOL)resourceLoader:(AVAssetResourceLoader *)loader shouldWaitForLoadingOfRequestedResource:(AVAssetResourceLoadingRequest *)request {
    (void)loader;
    AVAssetResourceLoadingContentInformationRequest *info = request.contentInformationRequest;
    if (info.allowedContentTypes.count && ![info.allowedContentTypes containsObject:self.type.identifier]) return NO;
    info.contentType = self.type.identifier;
    info.contentLength = self.bytes.length;
    info.byteRangeAccessSupported = YES;
    AVAssetResourceLoadingDataRequest *read = request.dataRequest;
    if (read) {
        NSUInteger start = (NSUInteger)read.requestedOffset;
        if (start > self.bytes.length) return NO;
        NSUInteger amount = self.bytes.length-start;
        if (!read.requestsAllDataToEndOfResource) amount = MIN(amount,(NSUInteger)read.requestedLength);
        [read respondWithData:[self.bytes subdataWithRange:NSMakeRange(start,amount)]];
    }
    [request finishLoading];
    return YES;
}
@end

@interface BLMaterialView : NSView
@property (strong) BLPart *part;
@property (strong) NSData *bytes;
@property (strong) PDFView *pdf;
@property (strong) NSScrollView *scroll;
@property (strong) NSImageView *picture;
@property (strong) BLMediaSource *source;
@property (strong) AVPlayer *player;
@property (strong) AVPlayerLayer *video;
@property (strong) id clock,loopToken;
@property CMTime loopStart;
@property (strong) NSButton *play, *save, *smaller, *larger, *fit, *previous, *next;
@property (strong) NSTextField *status, *message;
@property (strong) NSSlider *seek;
@property CGFloat zoom;
@end

@implementation BLMaterialView
- (NSButton *)button:(NSString *)symbol label:(NSString *)label action:(SEL)action {
    BLHoverButton *b = [BLHoverButton new];
    b.target = self;
    b.action = action;
    b.image = [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:label];
    b.imagePosition = NSImageOnly;
    b.contentTintColor = BLRGB(0x405064);
    b.toolTip = label;
    [b setAccessibilityLabel:label];
    [self addSubview:b];
    return b;
}
- (void)loadPictureWithCache:(NSCache<NSString *,NSImage *> *)cache {
    NSString *uid=self.part.uid;
    NSData *bytes=self.bytes;
    NSImage *cached=[cache objectForKey:uid];
    if (cached) self.picture.image=cached;
    else { self.message.hidden=NO; self.message.stringValue=@"Loading image…"; }
    __weak BLMaterialView *target=self;
    static NSOperationQueue *decoders;
    static dispatch_once_t once;
    dispatch_once(&once,^{ decoders=[NSOperationQueue new]; decoders.maxConcurrentOperationCount=2; });
    [decoders addOperationWithBlock:^{
        if (!target) return;
        @autoreleasepool {
            if (!cached) {
                CGImageSourceRef source=CGImageSourceCreateWithData((__bridge CFDataRef)bytes,NULL);
                if (source) {
                    NSDictionary *settings=@{(__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform:@YES,
                        (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
                        (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize:@512,
                        (__bridge NSString *)kCGImageSourceShouldCacheImmediately:@YES};
                    CGImageRef pixels=CGImageSourceCreateThumbnailAtIndex(source,0,(__bridge CFDictionaryRef)settings);
                    CFRelease(source);
                    if (pixels) [NSOperationQueue.mainQueue addOperationWithBlock:^{
                        NSImage *tiny=[[NSImage alloc] initWithCGImage:pixels size:NSZeroSize];
                        [cache setObject:tiny forKey:uid cost:CGImageGetBytesPerRow(pixels)*CGImageGetHeight(pixels)];
                        CGImageRelease(pixels);
                        BLMaterialView *view=target;
                        if (!view || view.picture.image) return;
                        view.picture.image=tiny; view.message.hidden=YES; view.needsLayout=YES;
                    }];
                }
            }
            if (!target) return;
            NSImage *image=[[NSImage alloc] initWithData:bytes];
            BOOL valid=image.isValid;
            [NSOperationQueue.mainQueue addOperationWithBlock:^{
                BLMaterialView *view=target;
                if (!view) return;
                if (valid) view.picture.image=image;
                view.message.stringValue=@"This preview is unavailable.";
                view.message.hidden=view.picture.image!=nil; view.needsLayout=YES;
            }];
        }
    }];
}
- (instancetype)initWithPart:(BLPart *)part cache:(NSCache<NSString *,NSImage *> *)cache {
    if (!(self = [super initWithFrame:NSMakeRect(0,0,520,420)])) return nil;
    self.autoresizingMask = NSViewWidthSizable|NSViewHeightSizable;
    self.wantsLayer = YES;
    self.layer.backgroundColor = sidebarColor().CGColor;
    _part = part;
    _bytes = [[NSData alloc] initWithBase64EncodedString:part.data[@"asset"] options:0];
    NSString *ext = part.data[@"extension"] ?: @"";
    UTType *type = materialType(ext);
    _message = [NSTextField labelWithString:@"This preview is unavailable."];
    _message.textColor = muted();
    _message.alignment = NSTextAlignmentCenter;
    _message.lineBreakMode = NSLineBreakByTruncatingTail;
    [self addSubview:_message];
    _save = [self button:@"square.and.arrow.down" label:@"Save original…" action:@selector(saveOriginal:)];
    _save.enabled = _bytes.length>0;
    _status = [NSTextField labelWithString:@""];
    _status.textColor = muted();
    _status.alignment = NSTextAlignmentCenter;
    _status.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
    [self addSubview:_status];
    if (!_bytes.length) return self;
    if ([mediaExtensions() containsObject:ext]) {
        [self setUpMedia:type];
        return self;
    }
    if ([ext isEqual:@"pdf"]) {
        PDFDocument *document = [[PDFDocument alloc] initWithData:_bytes];
        if (!document.pageCount) return self;
        _pdf = [[PDFView alloc] initWithFrame:self.bounds];
        _pdf.displayMode = kPDFDisplaySinglePageContinuous;
        _pdf.backgroundColor = BLRGB(0xEBEDF1);
        _pdf.document = document;
        _pdf.autoScales = YES;
        [self addSubview:_pdf];
        _previous = [self button:@"chevron.up" label:@"Previous page" action:@selector(previousPage:)];
        _next = [self button:@"chevron.down" label:@"Next page" action:@selector(nextPage:)];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(pageChanged:) name:PDFViewPageChangedNotification object:_pdf];
        [self pageChanged:nil];
    } else if (imageType(type,ext)) {
        BOOL progressive=cache && _bytes.length>512*1024;
        NSImage *image = progressive ? nil : [[NSImage alloc] initWithData:_bytes];
        if (!progressive && !image.isValid) return self;
        _picture=[NSImageView new]; _picture.image=image;
        _picture.imageScaling = NSImageScaleProportionallyUpOrDown;
        _scroll = [[NSScrollView alloc] initWithFrame:self.bounds];
        _scroll.hasVerticalScroller = _scroll.hasHorizontalScroller = _scroll.autohidesScrollers = YES;
        _scroll.drawsBackground = NO;
        _scroll.documentView = [NSView new];
        [_scroll.documentView addSubview:_picture];
        _zoom = 1;
        [self addSubview:_scroll];
    } else return self;
    _message.hidden = YES;
    if (_picture && !_picture.image && cache) [self loadPictureWithCache:cache];
    _smaller = [self button:@"minus" label:@"Zoom out" action:@selector(zoomOut:)];
    _larger = [self button:@"plus" label:@"Zoom in" action:@selector(zoomIn:)];
    _fit = [self button:@"arrow.down.right.and.arrow.up.left" label:@"Fit to view" action:@selector(fitView:)];
    return self;
}

- (void)setUpMedia:(UTType *)type {
    _source = [BLMediaSource new];
    _source.bytes = _bytes;
    _source.type = type;
    NSURL *url = [NSURL URLWithString:[@"breathless-media://research/clip." stringByAppendingString:_part.data[@"extension"]]];
    AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:@{AVURLAssetReferenceRestrictionsKey:@(AVAssetReferenceRestrictionForbidAll)}];
    [asset.resourceLoader setDelegate:_source queue:dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0)];
    _player = [AVPlayer playerWithPlayerItem:[AVPlayerItem playerItemWithAsset:asset]];
    _player.allowsExternalPlayback = NO;
    if (!audioType(_part.data[@"extension"])) {
        _video = [AVPlayerLayer playerLayerWithPlayer:_player];
        _video.backgroundColor = NSColor.blackColor.CGColor;
        [self.layer insertSublayer:_video atIndex:0];
    }
    _message.stringValue = _video ? @"Opening movie…" : _part.title;
    _play = [self button:@"play.fill" label:@"Play" action:@selector(togglePlayback:)];
    _seek = [NSSlider sliderWithValue:0 minValue:0 maxValue:1 target:self action:@selector(scrub:)];
    _seek.enabled = NO;
    [_seek setAccessibilityLabel:@"Playback position"];
    [self addSubview:_seek];
    [_player.currentItem addObserver:self forKeyPath:@"status" options:NSKeyValueObservingOptionInitial|NSKeyValueObservingOptionNew context:NULL];
    __weak BLMaterialView *weak = self;
    _clock = [_player addPeriodicTimeObserverForInterval:CMTimeMake(1,4) queue:dispatch_get_main_queue()
        usingBlock:^(CMTime time) { (void)time; [weak updatePlayer]; }];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(finished:) name:AVPlayerItemDidPlayToEndTimeNotification object:_player.currentItem];
}
- (void)dealloc {
    [_player.currentItem removeObserver:self forKeyPath:@"status"];
    if (_clock) [_player removeTimeObserver:_clock];
    if (_loopToken) [_player removeTimeObserver:_loopToken];
    [_player pause];
}
- (void)viewDidHide { [super viewDidHide]; [self.player pause]; }
- (void)viewWillMoveToWindow:(NSWindow *)window { if (!window) [self.player pause]; [super viewWillMoveToWindow:window]; }

static NSString *timeString(Float64 seconds) {
    NSUInteger total = isfinite(seconds) && seconds>0 ? (NSUInteger)seconds : 0;
    return [NSString stringWithFormat:@"%lu:%02lu",(unsigned long)total/60,(unsigned long)total%60];
}
- (void)observeValueForKeyPath:(NSString *)key ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    if (object == self.player.currentItem && [key isEqual:@"status"]) [self updatePlayer];
    else [super observeValueForKeyPath:key ofObject:object change:change context:context];
}
- (void)updatePlayer {
    AVPlayerItem *item = self.player.currentItem;
    BOOL ready = item.status == AVPlayerItemStatusReadyToPlay;
    if (item.status == AVPlayerItemStatusFailed) {
        self.message.stringValue = @"Unable to play this media format.";
        self.message.toolTip = item.error.localizedDescription;
        self.video.hidden = YES;
    }
    self.message.hidden = ready && self.video;
    self.play.enabled = ready;
    BOOL playing = self.player.rate>0;
    NSString *label = playing ? @"Pause" : @"Play";
    self.play.toolTip = label;
    [self.play setAccessibilityLabel:label];
    self.play.image = [NSImage imageWithSystemSymbolName:playing ? @"pause.fill" : @"play.fill" accessibilityDescription:label];
    Float64 current = CMTimeGetSeconds(self.player.currentTime), duration = CMTimeGetSeconds(item.duration);
    self.seek.enabled = isfinite(duration) && duration>0;
    if (self.seek.enabled && !self.seek.highlighted && isfinite(current)) self.seek.doubleValue = current/duration;
    self.status.stringValue = [NSString stringWithFormat:@"%@ / %@",timeString(current),timeString(duration)];
}
- (void)finished:(NSNotification *)note { (void)note;
    if (self.loopToken) { [self.player seekToTime:self.loopStart toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero]; [self.player play]; return; }
    [self.player pause]; [self.player seekToTime:kCMTimeZero]; [self updatePlayer]; }
- (void)togglePlayback:(id)sender {
    (void)sender;
    if (self.player.rate>0) [self.player pause]; else [self.player play];
    [self updatePlayer];
}
- (void)scrub:(NSSlider *)sender {
    [self.player seekToTime:CMTimeMultiplyByFloat64(self.player.currentItem.duration,sender.doubleValue)];
}
- (void)pageChanged:(id)sender {
    (void)sender;
    self.previous.enabled = self.pdf.canGoToPreviousPage;
    self.next.enabled = self.pdf.canGoToNextPage;
    NSUInteger current = self.pdf.currentPage ? [self.pdf.document indexForPage:self.pdf.currentPage] : 0;
    self.status.stringValue = [NSString stringWithFormat:@"%lu / %lu",(unsigned long)current+1,(unsigned long)self.pdf.document.pageCount];
}
- (void)previousPage:(id)sender { [self.pdf goToPreviousPage:sender]; }
- (void)nextPage:(id)sender { [self.pdf goToNextPage:sender]; }
- (void)fitView:(id)sender { (void)sender; self.pdf.autoScales = YES; self.zoom = 1; self.needsLayout = YES; }
- (void)zoomIn:(id)sender { [self.pdf zoomIn:sender]; self.zoom = MIN(12,self.zoom*1.25); self.needsLayout = YES; }
- (void)zoomOut:(id)sender { [self.pdf zoomOut:sender]; self.zoom = MAX(0.2,self.zoom/1.25); self.needsLayout = YES; }

- (void)layout {
    [super layout];
    CGFloat width = NSWidth(self.bounds), height = NSHeight(self.bounds);
    NSRect area = NSMakeRect(0,36,width,MAX(0,height-36));
    self.pdf.frame = self.scroll.frame = self.video.frame = area;
    self.message.frame = NSMakeRect(8,NSMidY(area)-10,MAX(0,width-16),22);
    self.save.frame = NSMakeRect(MAX(0,width-38),4,28,28);
    if (self.picture) {
        NSSize size = self.picture.image.size;
        CGFloat factor = self.zoom*MIN(MAX(1,width-24)/MAX(1,size.width),MAX(1,NSHeight(area)-24)/MAX(1,size.height));
        CGFloat w = MAX(1,size.width*factor), h = MAX(1,size.height*factor);
        NSSize canvas = NSMakeSize(MAX(width,w),MAX(NSHeight(area),h));
        [self.scroll.documentView setFrameSize:canvas];
        self.picture.frame = NSMakeRect((canvas.width-w)/2,(canvas.height-h)/2,w,h);
        self.status.stringValue = [NSString stringWithFormat:@"%.0f%%",100*factor];
    }
    if (self.player) {
        self.play.frame = NSMakeRect(6,4,28,28);
        self.status.hidden = width < 260;
        self.seek.frame = NSMakeRect(40,7,MAX(0,width-(self.status.hidden ? 86 : 198)),22);
        self.status.frame = NSMakeRect(width-155,9,110,18);
    } else {
        self.previous.hidden = self.next.hidden = width < 305;
        self.status.hidden = width < 206;
        self.previous.frame = NSMakeRect(7,4,27,28);
        self.next.frame = NSMakeRect(110,4,27,28);
        self.status.frame = NSMakeRect(self.pdf && width>=305 ? 33 : 5,9,78,18);
        self.smaller.frame = NSMakeRect(width-135,4,28,28);
        self.larger.frame = NSMakeRect(width-105,4,28,28);
        self.fit.frame = NSMakeRect(width-72,4,28,28);
    }
}

- (void)saveOriginal:(id)sender {
    (void)sender;
    NSData *bytes=[self.bytes copy];
    NSWindow *window=self.window;
    NSString *ext=self.part.data[@"extension"];
    NSString *name=ext.length ? [self.part.title stringByAppendingPathExtension:ext] : self.part.title;
    NSMutableAttributedString *review=[NSMutableAttributedString new];
    BLReportLine(review,name,[NSByteCountFormatter stringFromByteCount:bytes.length countStyle:NSByteCountFormatterCountStyleFile],nil);
    if ([self.part.data[@"confidential"] boolValue]) BLReportLine(review,@"Confidential source",@"This research item is marked private.",nil);
    if ([self.part.data[@"rights"] length]) BLReportLine(review,@"Rights",self.part.data[@"rights"],nil);
    BLReportLine(review,@"Original file",@"The complete file is copied with all embedded metadata and annotations. Separate binder notes and transcripts stay in the project.",nil);
    BLProjectReport(window,@"Export original research",@"Review before distributing this copy.",@[review],@"Save Original…",nil,^(id key) {
        if (![key isEqual:@"accept"]) return;
        NSSavePanel *panel=NSSavePanel.savePanel;
        panel.nameFieldStringValue=name;
        [panel beginSheetModalForWindow:window completionHandler:^(NSModalResponse response) {
            if (response==NSModalResponseOK) BLWriteBookData(window,bytes,panel.URL);
        }];
    });
}
- (NSView *)hitTest:(NSPoint)point {
    NSView *hit = [super hitTest:point];
    NSEvent *event = self.window.currentEvent ?: NSApp.currentEvent;
    BOOL right = event.type == NSEventTypeRightMouseDown ||
        (event.type == NSEventTypeLeftMouseDown && (event.modifierFlags & NSEventModifierFlagControl));
    return right && hit ? self : hit;
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
- (void)rightMouseDown:(NSEvent *)event {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Research"];
    menu.autoenablesItems = NO;
    if (self.pdf) {
        NSMenuItem *copy = [menu addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
        copy.target = self.pdf;
        copy.enabled = self.pdf.currentSelection.string.length>0;
        [menu addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"].target = self.pdf;
        [menu addItem:NSMenuItem.separatorItem];
    }
    if (self.pdf || self.picture) {
        [menu addItemWithTitle:@"Zoom In" action:@selector(zoomIn:) keyEquivalent:@""].target = self;
        [menu addItemWithTitle:@"Zoom Out" action:@selector(zoomOut:) keyEquivalent:@""].target = self;
        [menu addItemWithTitle:@"Fit to View" action:@selector(fitView:) keyEquivalent:@""].target = self;
    }
    if (self.player) [menu addItemWithTitle:self.play.toolTip action:@selector(togglePlayback:) keyEquivalent:@""].target = self;
    if (self.save.enabled) [menu addItemWithTitle:@"Save Original…" action:@selector(saveOriginal:) keyEquivalent:@""].target = self;
    [BLGlassMenu show:menu at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
@end

NSView *BLPreviewMaterial(BLPart *part) {
    return BLPreviewWithCache(part,nil);
}
NSView *BLPreviewWithCache(BLPart *part,NSCache<NSString *,NSImage *> *cache) {
    return part.asset ? [[BLMaterialView alloc] initWithPart:part cache:cache] : nil;
}
BOOL BLMediaAvailable(NSView *view) {
    return [view isKindOfClass:BLMaterialView.class] && [(BLMaterialView *)view player]!=nil;
}
double BLMaterialPosition(NSView *view) {
    if (![view isKindOfClass:BLMaterialView.class]) return 0;
    BLMaterialView *v=(BLMaterialView *)view;
    if (v.pdf.currentPage) return [v.pdf.document indexForPage:v.pdf.currentPage]+1;
    double n=v.player ? CMTimeGetSeconds(v.player.currentTime) : 0;
    return isfinite(n) ? MAX(n,0) : 0;
}
void BLSeekMaterial(NSView *view,double position) {
    if (![view isKindOfClass:BLMaterialView.class] || !isfinite(position)) return;
    BLMaterialView *v=(BLMaterialView *)view;
    if (v.player) [v.player seekToTime:CMTimeMakeWithSeconds(MAX(0,position),600)];
    if (v.pdf && position>=1 && position<=v.pdf.document.pageCount)
        [v.pdf goToPage:[v.pdf.document pageAtIndex:(NSUInteger)position-1]];
}
void BLControlMedia(NSView *view,NSString *command) {
    if (!BLMediaAvailable(view)) return;
    BLMaterialView *v=(BLMaterialView *)view;
    if ([command isEqual:@"play"]) [v togglePlayback:nil];
    else if ([command isEqual:@"rewind"]) BLSeekMaterial(v,BLMaterialPosition(v)-5);
    else if ([command hasPrefix:@"speed:"]) v.player.rate=MAX(.5,MIN(2,[[command substringFromIndex:6] floatValue]));
    else if ([command hasPrefix:@"recall:"]) {
        BLSeekMaterial(v,[[command substringFromIndex:7] doubleValue]-3);
        [v.player play];
    }
}

#import "mediaevidence.inc"
#import <Vision/Vision.h>

NSProgress *BLRecognizeScan(BLPart *part,void (^complete)(NSString *,NSError *)) {
    NSString *asset=part.data[@"asset"];
    NSProgress *progress=[NSProgress progressWithTotalUnitCount:1];
    progress.cancellable=YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSError *error=nil;
        NSMutableArray *pages=[NSMutableArray array];
        @try {
            NSData *bytes=[[NSData alloc] initWithBase64EncodedString:asset ?: @"" options:0];
            PDFDocument *pdf=bytes.length ? [[PDFDocument alloc] initWithData:bytes] : nil;
            progress.totalUnitCount=pdf.pageCount;
            for (NSUInteger i=0;i<pdf.pageCount && !progress.cancelled;i++) @autoreleasepool {
                PDFPage *page=[pdf pageAtIndex:i];
                NSImage *thumb=[page thumbnailOfSize:NSMakeSize(1800,2200) forBox:kPDFDisplayBoxCropBox];
                CGImageRef image=[thumb CGImageForProposedRect:NULL context:nil hints:nil];
                if (!image) break;
                VNRecognizeTextRequest *request=[VNRecognizeTextRequest new];
                request.recognitionLevel=VNRequestTextRecognitionLevelAccurate;
                request.automaticallyDetectsLanguage=YES;
                request.usesLanguageCorrection=YES;
                VNImageRequestHandler *handler=[[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
                if (![handler performRequests:@[request] error:&error]) break;
                NSMutableArray *lines=[NSMutableArray array];
                for (VNRecognizedTextObservation *result in request.results) {
                    NSString *line=[result topCandidates:1].firstObject.string;
                    if (line.length) [lines addObject:line];
                }
                [pages addObject:[lines componentsJoinedByString:@"\n"]];
                progress.completedUnitCount=i+1;
            }
        } @catch (NSException *ex) { (void)ex; [pages removeAllObjects]; }
        if ((!pages.count || (int64_t)pages.count!=progress.totalUnitCount) && !error)
            error=[NSError errorWithDomain:@"com.breathless.material" code:2 userInfo:@{
                NSLocalizedDescriptionKey:@"Couldn’t read every page of this PDF. Its search index has not changed."}];
        dispatch_async(dispatch_get_main_queue(),^{
            complete(error || progress.cancelled ? nil : [pages componentsJoinedByString:@"\f"],error);
        });
    });
    return progress;
}

