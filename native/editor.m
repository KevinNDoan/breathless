#import "editor.h"
#import "glass.h"
#import <CoreText/SFNTLayoutTypes.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#import "appearance.h"
#import "dialogs.h"
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSFont *bodyFont(void) {
    return [NSFont fontWithName:@"Helvetica Neue" size:11] ?: [NSFont systemFontOfSize:11];
}

static NSParagraphStyle *bodyParagraph(void) {
    NSMutableParagraphStyle *style = [[NSMutableParagraphStyle alloc] init];
    style.lineSpacing = 2;
    style.paragraphSpacing = 4;
    return style;
}

@interface BLLineLayout : NSObject <NSLayoutManagerDelegate>
@end

@implementation BLLineLayout
- (BOOL)layoutManager:(NSLayoutManager *)layout shouldSetLineFragmentRect:(inout NSRect *)line
    lineFragmentUsedRect:(inout NSRect *)used baselineOffset:(inout CGFloat *)baseline
    inTextContainer:(NSTextContainer *)container forGlyphRange:(NSRange)glyphs {
    (void)container;
    NSTextStorage *storage=layout.textStorage;
    NSRange range=[layout characterRangeForGlyphRange:glyphs actualGlyphRange:NULL];
    if (!range.length || NSMaxRange(range)>storage.length) return NO;
    NSParagraphStyle *style=[storage attribute:NSParagraphStyleAttributeName atIndex:range.location effectiveRange:NULL];
    if (style.lineSpacing<=0 && style.lineHeightMultiple<=1 && style.minimumLineHeight<=0) return NO;

    // TextKit adds line-height multiples above the baseline and additive
    // spacing below it. Balance that space without changing line breaks or
    // including the separate space before and after a paragraph.
    __block CGFloat ascent=0, descent=0;
    __block BOOL attachment=NO;
    [storage enumerateAttributesInRange:range options:0 usingBlock:^(NSDictionary *attrs,NSRange run,BOOL *stop) {
        (void)run;
        if (attrs[NSAttachmentAttributeName]) { attachment=YES; *stop=YES; return; }
        NSFont *font=attrs[NSFontAttributeName] ?: bodyFont();
        CGFloat offset=[layout defaultBaselineOffsetForFont:font]+[attrs[NSBaselineOffsetAttributeName] doubleValue];
        ascent=MAX(ascent,offset);
        descent=MAX(descent,[layout defaultLineHeightForFont:font]-offset);
    }];
    CGFloat leading=NSHeight(*used)-ascent-descent;
    if (attachment || leading<=0.125) return NO;
    CGFloat center=NSMinY(*used)-NSMinY(*line)+ascent+leading/2;
    if (fabs(center-*baseline)<=0.0625) return NO;
    *baseline=center;
    return YES;
}
@end

static void balanceLineSpacing(NSLayoutManager *layout) {
    static BLLineLayout *delegate;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ delegate=[BLLineLayout new]; });
    layout.delegate=delegate;
}

// Distinguish the journal's default ink from an explicitly chosen color
// when opening RTFD documents or changing their highlights.
static BOOL isAutomaticInk(NSColor *color) {
    if (!color) return YES;
    __block NSColor *rgb;
    [[NSAppearance appearanceNamed:NSAppearanceNameAqua] performAsCurrentDrawingAppearance:^{
        rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    }];
    return rgb && round(rgb.redComponent * 255) == 26 && round(rgb.greenComponent * 255) == 22 &&
           round(rgb.blueComponent * 255) == 18;
}

static NSColor *automaticInk(NSColor *background) {
    NSColor *rgb = [background colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (rgb && rgb.alphaComponent > 0.5) {
        CGFloat brightness = 0.21 * rgb.redComponent + 0.72 * rgb.greenComponent + 0.07 * rgb.blueComponent;
        return brightness > 0.55 ? BLRGB(0x1A1612) : BLRGB(0xFAFAFA);
    }
    return ink();
}

// All layout, including PDF and print, uses 72 points per inch. The scroll
// view magnifies the result for display without touching the stored fonts.
static const CGFloat pageGap = 16, minimumMargin = 9, minimumColumn = 108;
static const NSEdgeInsets defaultMargins = {54,54,54,54};
static NSString *const layoutMetadata = @"breathless-layout.txt";
static NSString *const marginMetadata = @"breathless-margins.json";
static NSString *const tableMetadata = @"breathless-table-widths.json";

// Store dimensions alongside the preset name, so a file opened on another
// Mac or after deleting a local preset retains its physical paper size.
static NSSize customPaper(NSString *name) {
    if (![name hasSuffix:@" pt"]) return NSZeroSize;
    NSString *spec=[name componentsSeparatedByString:@" · "].lastObject;
    NSScanner *scan=[NSScanner scannerWithString:spec];
    double width=0,height=0;
    if (![scan scanDouble:&width] || ![scan scanString:@"×" intoString:nil] ||
        ![scan scanDouble:&height] || ![scan scanString:@"pt" intoString:nil] || !scan.isAtEnd ||
        !(width>=144 && width<=3600 && height>=144 && height<=3600)) return NSZeroSize;
    return NSMakeSize(width,height);
}
static NSSize sizeForPaper(NSString *name) {
    NSSize custom=customPaper(name);
    if (custom.width) return custom;
    if ([name isEqual:@"Pageless"]) return NSZeroSize;
    if ([name isEqual:@"Legal"]) return NSMakeSize(612,1008);
    if ([name isEqual:@"A4"]) return NSMakeSize(210*72/25.4,297*72/25.4);
    if ([name isEqual:@"A5"]) return NSMakeSize(148*72/25.4,210*72/25.4);
    return NSMakeSize(612,792);
}

// Retain the requested margins when moving to a smaller sheet, but always
// leave a usable body on the current page. Switching back restores the rest.
static NSEdgeInsets constrainedMargins(NSEdgeInsets m, NSSize paper) {
    if (!paper.width) paper = sizeForPaper(@"Letter");
    if (!isfinite(m.top) || !isfinite(m.bottom) || !isfinite(m.left) || !isfinite(m.right))
        return defaultMargins;
    m.left = MAX(minimumMargin,MIN(m.left,paper.width-minimumColumn-minimumMargin));
    m.right = MAX(minimumMargin,MIN(m.right,paper.width-minimumColumn-m.left));
    m.top = MAX(minimumMargin,MIN(m.top,paper.height-minimumColumn-minimumMargin));
    m.bottom = MAX(minimumMargin,MIN(m.bottom,paper.height-minimumColumn-m.top));
    return m;
}

// Keep a single TextKit selection, undo stack and input method across pages.
// A line that won't fit in the current printable area starts on the next sheet.
@interface BLPageContainer : NSTextContainer
@property CGFloat sheetHeight,balanceHeight;
@property (nonatomic,strong) NSMutableDictionary<NSNumber *,NSNumber *> *initialTops;
@property NSUInteger balanceFrom;
@property CGFloat printableHeight;
@property (readonly) NSUInteger pageCount;
@property NSUInteger retainedPageCount,notePages;
@property (nonatomic,copy) NSDictionary<NSNumber *,NSNumber *> *noteReserves;
@property (nonatomic,copy) NSArray *noteRuns,*notePlan;
@property (nonatomic,strong) NSMutableDictionary *floatFrames;
@end

@interface BLPageContainer (NotePages)
- (void)paginateNotes;
- (void)drawNotes:(NSRect)dirty origin:(NSPoint)origin;
- (NSRange)noteAtPoint:(NSPoint)point;
- (NSUInteger)bodyPageForIndex:(NSUInteger)at;
@end
#import "tablerows.inc"

// Measure in a separate TextKit stack, with real font runs and attachment
// cells. Asking the main layout manager here would recursively reenter it.
static CGFloat paragraphExtent(NSTextStorage *text,NSRange range,CGFloat width,NSUInteger maxLines) {
    if (!range.length || width<8) return 0;
    NSParagraphStyle *p=[text attribute:NSParagraphStyleAttributeName atIndex:range.location effectiveRange:NULL];
    if (p.textBlocks.count) {
        NSRange row=rowExtent(text,range.location);
        return row.length ? rowExtentHeight(text,row,width) : 0;
    }
    NSUInteger end=NSMaxRange(range);
    while (end>range.location+1 && [NSCharacterSet.newlineCharacterSet characterIsMember:[text.string characterAtIndex:end-1]]) end--;
    NSTextStorage *piece=[[NSTextStorage alloc] initWithAttributedString:
        [text attributedSubstringFromRange:NSMakeRange(range.location,end-range.location)]];
    NSLayoutManager *layout=[NSLayoutManager new];
    NSTextContainer *container=[[NSTextContainer alloc] initWithSize:NSMakeSize(width,CGFLOAT_MAX)];
    container.lineFragmentPadding=0; container.maximumNumberOfLines=maxLines;
    [piece addLayoutManager:layout]; [layout addTextContainer:container];
    [layout ensureLayoutForTextContainer:container];
    NSRect used=[layout usedRectForTextContainer:container];
    return ceil(NSMaxY(used))+(maxLines ? 0 : p.paragraphSpacing);
}
static BOOL moveForParagraphRule(NSTextStorage *text,NSUInteger index,NSRect line,CGFloat remaining,CGFloat available) {
    if (index>=text.length || remaining<1) return NO;
    NSDictionary *attrs=[text attributesAtIndex:index effectiveRange:NULL];
    if (!attrs[@"BLKeepNext"] && !attrs[@"BLKeepTogether"] && !attrs[@"BLWidowControl"]) return NO;
    NSRange range=[text.string paragraphRangeForRange:NSMakeRange(index,0)];
    BOOL atStart=range.location==index;
    if (!atStart && (!attrs[@"BLWidowControl"] || remaining>NSHeight(line)*2)) return NO;
    NSRange rest=NSMakeRange(index,NSMaxRange(range)-index);
    CGFloat height=paragraphExtent(text,rest,NSWidth(line),0);
    if (!height) return NO;
    if (atStart && attrs[@"BLKeepNext"] && NSMaxRange(range)<text.length) {
        CGFloat pair=height;
        NSUInteger next=NSMaxRange(range);
        while (next<text.length && pair<=available) {
            NSRange other=[text.string paragraphRangeForRange:NSMakeRange(next,0)];
            NSDictionary *adjacent=[text attributesAtIndex:next effectiveRange:NULL];
            BOOL full=adjacent[@"BLKeepTogether"] || adjacent[@"BLKeepNext"];
            CGFloat extra=paragraphExtent(text,other,NSWidth(line),full ? 0 : adjacent[@"BLWidowControl"] ? 2 : 1);
            if (pair+extra>available && full) {
                extra=paragraphExtent(text,other,NSWidth(line),1);
                full=NO;
            }
            pair+=extra;
            if (pair<=available && pair>remaining) return YES;
            if (!full || !adjacent[@"BLKeepNext"] || !other.length) break;
            next=NSMaxRange(other);
        }
    }
    if (atStart && attrs[@"BLKeepTogether"] && height<=available && height>remaining) return YES;
    if (attrs[@"BLWidowControl"] && height>remaining) {
        CGFloat firstPair=paragraphExtent(text,rest,NSWidth(line),2);
        if (atStart && firstPair>remaining && firstPair<=available) return YES;
        if (!atStart && height<=firstPair+8 && height<=available) return YES;
    }
    return NO;
}

#import "imagewrap.inc"

@implementation BLPageContainer
- (BOOL)isSimpleRectangularTextContainer { return NO; }

- (NSRect)lineFragmentRectForProposedRect:(NSRect)rect atIndex:(NSUInteger)index
                         writingDirection:(NSWritingDirection)direction remainingRect:(NSRect *)remaining {
    NSRect line = [super lineFragmentRectForProposedRect:rect atIndex:index
                                      writingDirection:direction remainingRect:remaining];
    if (NSIsEmptyRect(line)) return line;
    NSTextStorage *body=self.layoutManager.textStorage;
    if (index<body.length && [body attribute:@"BLHanging" atIndex:index effectiveRange:NULL]) {
        NSFont *f=[body attribute:NSFontAttributeName atIndex:index effectiveRange:NULL] ?: bodyFont();
        unichar initial=[body.string characterAtIndex:index];
        if ([NSCharacterSet.punctuationCharacterSet characterIsMember:initial]) {
            CGFloat amount=MIN(f.pointSize*.5,[[NSString stringWithCharacters:&initial length:1] sizeWithAttributes:@{NSFontAttributeName:f}].width*.75);
            line.origin.x-=amount; line.size.width+=amount;
        }
        // Measure a candidate line with its actual typeface runs. Give back
        // extra width only when that line ends in a punctuation glyph.
        NSRange p=[body.string paragraphRangeForRange:NSMakeRange(index,0)];
        NSRange span=NSMakeRange(index,MIN(4096,NSMaxRange(p)-index));
        NSAttributedString *piece=[body attributedSubstringFromRange:span];
        NSParagraphStyle *style=[piece attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
        CGFloat measure=NSWidth(line)-(index==p.location ? style.firstLineHeadIndent : style.headIndent)+MIN(0,style.tailIndent);
        CTTypesetterRef setter=CTTypesetterCreateWithAttributedString((__bridge CFAttributedStringRef)piece);
        CFIndex end=CTTypesetterSuggestLineBreak(setter,0,MAX(1,measure+f.pointSize*.5));
        CFRelease(setter);
        while (end>0 && [NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[piece.string characterAtIndex:end-1]]) end--;
        if (end>0 && [NSCharacterSet.punctuationCharacterSet characterIsMember:[piece.string characterAtIndex:end-1]]) {
            NSRange terminal=[piece.string rangeOfComposedCharacterSequenceAtIndex:end-1];
            CGFloat advance=[piece attributedSubstringFromRange:terminal].size.width;
            line.size.width+=MIN(advance*.7,f.pointSize*.5);
        }
    }
    if (!self.sheetHeight) return [self flowLine:[self clearInitial:line atIndex:index] atIndex:index];
    CGFloat stride = self.sheetHeight + pageGap;
    CGFloat offset = fmod(NSMinY(line), stride);
    CGFloat usable=self.printableHeight-self.noteReserves[@((NSUInteger)floor(NSMinY(line)/stride))].doubleValue;
    if (self.balanceHeight>0 && NSMinY(line)>=self.balanceFrom*stride)
        usable=MIN(usable,self.balanceHeight);
    NSString *text = self.layoutManager.textStorage.string;
    BOOL pageBreak = index && index <= text.length && [text characterAtIndex:index-1] == '\f';
    if (offset > 0.001 && (pageBreak || offset + NSHeight(line) > usable ||
        moveForParagraphRule(self.layoutManager.textStorage,index,line,usable-offset,usable) ||
        moveTableRow(self.layoutManager.textStorage,index,usable-offset,usable,self.size.width))) {
        line.origin.y += stride - offset + reservedHeader(self.layoutManager.textStorage,index,self.printableHeight,self.size.width);
    }
    return [self flowLine:[self clearInitial:line atIndex:index] atIndex:index];
}
- (NSRect)clearInitial:(NSRect)line atIndex:(NSUInteger)index {
    NSTextStorage *body=self.layoutManager.textStorage;
    if (index>=body.length || ![body attribute:@"BLDropSpan" atIndex:index effectiveRange:NULL]) return line;
    NSRange p=[body.string paragraphRangeForRange:NSMakeRange(index,0)];
    NSString *record=[body attribute:@"BLDrop" atIndex:p.location effectiveRange:NULL];
    NSArray *parts=[record componentsSeparatedByString:@"/"];
    if (parts.count!=4) return line;
    if (!self.initialTops) self.initialTops=[NSMutableDictionary dictionary];
    NSNumber *key=@(p.location);
    if (p.location==index) {
        if (self.initialTops.count>2000) [self.initialTops removeAllObjects];
        self.initialTops[key]=@(NSMinY(line)); return line;
    }
    if (!self.initialTops[key]) return line;
    CGFloat top=self.initialTops[key].doubleValue;
    CGFloat width=[[body attribute:@"BLDropSpan" atIndex:index effectiveRange:NULL] doubleValue];
    NSParagraphStyle *style=[body attribute:NSParagraphStyleAttributeName atIndex:index effectiveRange:NULL];
    CGFloat height=style.maximumLineHeight*[parts[3] integerValue];
    if (NSMinY(line)<top+height-.5 && isfinite(width) && width>0 && width<NSWidth(line)-18) {
        line.origin.x+=width; line.size.width-=width;
    }
    return line;
}

- (NSUInteger)pageCount {
    if (!self.sheetHeight) return 0;
    if (self.retainedPageCount) return self.retainedPageCount;
    CGFloat bottom = NSMaxY([self.layoutManager usedRectForTextContainer:self]);
    return MAX(MAX(1,self.notePages), (NSUInteger)ceil(bottom / (self.sheetHeight + pageGap)));
}
@end

#import "typedrawing.inc"
#import "pagemodel.inc"
#import "papersurfaces.inc"

// Use the same line-breaking rules for printing without drawing the editing
// canvas, zoom, selection, comments or hover affordances into the output.
@interface BLPrintedPages : NSView
@property BOOL tagged;
@property (nonatomic, strong) NSTextStorage *content;
@property (nonatomic, strong) BLPageContainer *pages;
@property (nonatomic, copy) NSDictionary *running;
@property (nonatomic, copy) NSArray *sections;
@property NSEdgeInsets margins;
@end

@implementation BLPrintedPages
- (BOOL)isFlipped { return YES; }
- (BOOL)knowsPageRange:(NSRange *)range {
    *range = NSMakeRange(1,self.pages.pageCount);
    return YES;
}
- (NSRect)rectForPage:(NSInteger)page {
    if (self.running.count)
        return NSMakeRect(0,(page-1)*(self.pages.sheetHeight+pageGap),self.frame.size.width,self.pages.sheetHeight);
    return NSMakeRect(0,(page-1)*(self.pages.sheetHeight + pageGap),
                      self.pages.size.width,self.pages.printableHeight);
}
- (void)drawRect:(NSRect)rect {
    NSLayoutManager *layout = self.pages.layoutManager;
    NSPoint origin=NSMakePoint(self.margins.left,self.margins.top);
    NSRange glyphs=[layout glyphRangeForBoundingRect:NSOffsetRect(rect,-origin.x,-origin.y) inTextContainer:self.pages];
    [layout drawBackgroundForGlyphRange:glyphs atPoint:origin];
    if (self.tagged) drawAccessibleRuns(layout,glyphs,origin);
    else [layout drawGlyphsForGlyphRange:glyphs atPoint:origin];
    [self.pages drawPicturesInView:self rect:rect origin:origin];
    drawTableHeaders(layout,self.pages,rect,origin);
    [self.pages drawNotes:rect origin:origin];
    drawTypeDetails(layout,self.pages,origin,rect,NO);
    if (!self.running.count) return;
    CGFloat stride=self.pages.sheetHeight+pageGap;
    NSUInteger first=1+MAX(0,floor(NSMinY(rect)/stride)),count=self.pages.pageCount;
    for (NSUInteger page=first;page<=count && (page-1)*stride<NSMaxY(rect);page++)
        drawRunningText(self.running,self.sections,page,count,[self rectForPage:page],self.margins,0,NO,YES);
}
@end

// AppKit restores RTFD attachments at their pixel size. Keep the chosen width
// in the internal filename and let TextKit fit each image to its line fragment.
@interface BLImageCell : NSTextAttachmentCell
@property CGFloat preferredWidth;
@property NSSize imageSize;
@property BOOL loading;
@property (nonatomic,strong) NSData *original;
@property (nonatomic,weak) NSView *displayView;
@end

@implementation BLImageCell
- (NSSize)cellSize {
    NSSize size = self.imageSize.width>0 ? self.imageSize : self.image.size;
    if (size.width <= 0 || size.height <= 0) return NSZeroSize;
    CGFloat width = self.preferredWidth ?: MIN(620, size.width);
    return NSMakeSize(width, round(width * size.height / size.width));
}

- (NSRect)cellFrameForTextContainer:(NSTextContainer *)container proposedLineFragment:(NSRect)line
                     glyphPosition:(NSPoint)point characterIndex:(NSUInteger)index {
    (void)point;
    if ([container isKindOfClass:BLPageContainer.class] && startsPicture(container.layoutManager.textStorage,index))
        return NSMakeRect(0,0,.1,.1);
    NSSize size = self.cellSize;
    CGFloat width = MAX(1, MIN(container.containerSize.width, line.size.width) - 2 * container.lineFragmentPadding);
    CGFloat scale = MIN(1,width / MAX(1,size.width));
    if ([container isKindOfClass:BLPageContainer.class]) {
        CGFloat height = ((BLPageContainer *)container).printableHeight;
        if (height) scale = MIN(scale,(height - 24) / MAX(1,size.height));
    }
    if (scale < 1) {
        size.height = round(size.height * scale);
        size.width = floor(size.width * scale);
    }
    return NSMakeRect(0, 0, size.width, size.height);
}

- (void)drawWithFrame:(NSRect)frame inView:(NSView *)view {
    if (NSWidth(frame)<.5 && NSHeight(frame)<.5) return;
    BOOL screen=NSGraphicsContext.currentContext.isDrawingToScreen;
    if (screen && self.original && (self.loading || !self.image)) {
        self.displayView=view;
        [BLRGB(0xEDF1F6) setFill];
        [[NSBezierPath bezierPathWithRoundedRect:frame xRadius:5 yRadius:5] fill];
        NSString *message=self.loading ? @"Preparing image…" : @"Preview unavailable";
        NSDictionary *attrs=@{NSFontAttributeName:[NSFont systemFontOfSize:11],NSForegroundColorAttributeName:muted()};
        NSSize size=[message sizeWithAttributes:attrs];
        if (NSWidth(frame)>size.width+10 && NSHeight(frame)>size.height+6)
            [message drawAtPoint:NSMakePoint(NSMidX(frame)-size.width/2,NSMidY(frame)-size.height/2) withAttributes:attrs];
        return;
    }
    NSImage *display=!screen && self.original ? [[NSImage alloc] initWithData:self.original] : self.image;
    [display drawInRect:frame fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
                  fraction:1 respectFlipped:YES hints:@{NSImageHintInterpolation: @(NSImageInterpolationHigh)}];
}
@end

@interface BLCountCell : NSTextAttachmentCell
@property (nonatomic,weak) BLPageContainer *pages;
@property NSUInteger proofCount;
@end
@implementation BLCountCell
- (NSSize)cellSize { return NSMakeSize(ceil([@"888" sizeWithAttributes:@{NSFontAttributeName:self.font}].width),ceil(self.font.ascender-self.font.descender)); }
- (NSRect)cellFrameForTextContainer:(NSTextContainer *)container proposedLineFragment:(NSRect)line
                     glyphPosition:(NSPoint)pos characterIndex:(NSUInteger)index {
    (void)line; (void)pos; (void)index;
    self.pages=[container isKindOfClass:BLPageContainer.class] ? (BLPageContainer *)container : nil;
    return NSMakeRect(0,self.font.descender,self.cellSize.width,self.cellSize.height);
}
- (void)drawWithFrame:(NSRect)frame inView:(NSView *)view {
    NSUInteger count=self.proofCount ?: self.pages.pageCount;
    if ([view isKindOfClass:BLWritingView.class] && [((BLWritingView *)view).textContainer isKindOfClass:BLPageContainer.class])
        count=[(BLPageContainer *)((BLWritingView *)view).textContainer pageCount];
    [@(MAX(1,count)).stringValue drawInRect:frame withAttributes:@{NSFontAttributeName:self.font,NSForegroundColorAttributeName:ink()}];
}
@end

#import "imagepreparation.inc"
@interface BLWritingView (NotesNavigation)
- (void)visitNote:(NSUInteger)reference;
@end
#import "footnotes.inc"
#import "notepages.inc"

static void prepareAttachment(NSTextAttachment *attachment) {
    if (!attachment || [attachment.attachmentCell isKindOfClass:BLImageCell.class]) return;
    NSFileWrapper *file = attachment.fileWrapper;
    if (isFootnoteAttachment(attachment)) {
        prepareFootnote(attachment,1);
        return;
    }
    if ([file.preferredFilename.pathExtension isEqual:@"blpagecount"] && file.isRegularFile) {
        BLCountCell *cell=[[BLCountCell alloc] initTextCell:@""];
        NSString *size=[[NSString alloc] initWithData:file.regularFileContents encoding:NSUTF8StringEncoding];
        cell.font=[NSFontManager.sharedFontManager convertFont:bodyFont() toSize:MAX(6,MIN(96,size.doubleValue))];
        attachment.attachmentCell=cell;
        return;
    }
    BLImageCell *cell=nil;
    if (prepareLargePicture(attachment,file)) cell=(BLImageCell *)attachment.attachmentCell;
    else {
        NSImage *image = file.isRegularFile ? [[NSImage alloc] initWithData:file.regularFileContents] : attachment.image;
        if (!image.isValid || image.size.width <= 0 || image.size.height <= 0) return;
        cell=[[BLImageCell alloc] initImageCell:image];
    }
    NSString *name = file.preferredFilename;
    if ([name hasPrefix:@"breathless-"]) {
        NSInteger width = [name substringFromIndex:@"breathless-".length].integerValue;
        if (width >= 1 && width <= 2000) cell.preferredWidth = width;
    }
    attachment.attachmentCell = cell;
}

static NSTextAttachment *imageAttachment(NSData *data, NSString *extension, NSInteger width) {
    NSFileWrapper *file = [[NSFileWrapper alloc] initRegularFileWithContents:data];
    file.preferredFilename = [NSString stringWithFormat:@"breathless-%ld-%@.%@",
                             (long)width, NSUUID.UUID.UUIDString, extension];
    NSTextAttachment *attachment = [[NSTextAttachment alloc] initWithFileWrapper:file];
    prepareAttachment(attachment);
    return attachment;
}

// A single persistent layer owns the caret from focus to blur. TextKit
// still supplies the insertion geometry, selection, IME and accessibility.
@interface BLMovingCaret : NSView
@end

@implementation BLMovingCaret
- (NSView *)hitTest:(NSPoint)point { (void)point; return nil; }
- (void)drawRect:(NSRect)rect {
    [self.layer.backgroundColor ? [NSColor colorWithCGColor:self.layer.backgroundColor] : ink() setFill];
    NSRectFill(NSIntersectionRect(rect, self.bounds));
}
@end

@class BLThumbnailCache;
@interface BLWritingView ()
@property (strong) NSMutableArray<NSValue *> *expansions;
@property (strong) NSMutableArray<NSDictionary *> *passages,*steps;
@property (strong) NSMutableArray<NSArray *> *pendingRevisions;
@property (copy) NSString *pendingSource;
@property (strong) NSAttributedString *lastStep;
@property (weak) NSUndoManager *stepManager;
@property BOOL hasLocks;
@property (strong) NSMutableDictionary *auditOptions;
@property (copy) NSString *comparisonChapter;
- (NSMenu *)auditMenu;
- (NSMenu *)revisionMenu;
- (void)storeCut:(NSDictionary *)cut;
- (NSDictionary *)captureCut;
@property (nonatomic,strong) BLThumbnailCache *pageCache;
@property (nonatomic, strong) BLMovingCaret *movingCaret;
@property (nonatomic, strong) BLImageCell *dragCell;
@property NSInteger dragCorner;
@property (nonatomic,strong) NSTextAttachment *pictureGesture, *cropAttachment;
@property (nonatomic,strong) NSView *pictureBar;
@property (nonatomic,weak) NSClipView *pictureClip;
@property NSRect initialCut;
- (void)refreshPictureBar;
- (BOOL)canAdjustPicture:(NSRect)frame;
- (void)beginPictureCrop;
- (void)endPictureCrop:(BOOL)apply;
@property NSInteger pictureGrip,pictureAngle;
@property NSRect pictureCut;
@property (nonatomic,strong) NSNumber *grabRow,*dropRow;
@property (nonatomic,strong) NSTextTableBlock *dragColumn;
@property CGFloat columnPoints;
@property (nonatomic,strong) NSView *dropGuide;
@property NSUInteger columnAnchor;
@property NSPoint dragOrigin;
@property NSRect dragFrame;
@property CGFloat originalWidth;
@property (nonatomic, copy) NSDictionary *copiedStyle;
@property (nonatomic, strong) NSMutableAttributedString *spike;
@property (nonatomic, strong) NSMutableArray<NSValue *> *selectionSteps;
@property (nonatomic, readwrite) BOOL animatingCaret;
@property BOOL applyingKey, placingCaret;
@property (nonatomic, copy) NSString *storedPaper;
@property NSEdgeInsets storedMargins;
@property NSSize viewport;
@property CGFloat canvasWidth;
@property BOOL fittingPaper,pendingPagination;
- (void)finishIdlePagination;
- (void)cancelIdlePagination;
@property (nonatomic,copy) NSDictionary *running;
@property (nonatomic,copy) NSArray *sections;
@property (nonatomic,readwrite,strong) BLWritingView *pageElementEditor;
@property (nonatomic,strong) NSView *pageStrip;
@property NSUInteger editingSheet;
@property BOOL editingFooter, syncingPageText;
@property NSEdgeInsets reserved;
@property NSUInteger renderedPages;
@property (nonatomic,copy) NSDictionary *documentDefaults;
@property (nonatomic,copy) NSAttributedString *lastRichPaste;
@property (nonatomic,copy) NSDictionary *pasteDestination;
@property (nonatomic,strong) NSButton *pasteButton;
@property (nonatomic,copy) NSArray<NSValue *> *occurrences;
@property (nonatomic,copy) NSString *occurrenceTerm;
@property NSRange pastedRange;
@property (nonatomic,strong) NSColor *pageTint;
@property BOOL readingGuide;
@property CGFloat linePosition;
@property BOOL adjustingScroll;
@property (nonatomic,strong) NSView *lineGuide;
@property BOOL steadyCaret, darkCaret;
@property CGFloat caretThickness;
@property (nonatomic,strong) NSPopover *gallery;
@property (nonatomic,copy) NSString *spellingLanguage;
@property (nonatomic,copy) NSArray *ignoredSpelling;
- (void)applyPreferences;
- (void)trackReadingLine:(NSRect)line typing:(BOOL)typing;
- (NSMenu *)pasteChoices;
- (void)clearPasteChoices;
- (void)offerPasteChoices:(NSRange)range attributes:(NSDictionary *)attributes;
- (void)captureClipboardSelection;
- (void)selectOccurrence:(BOOL)skip;
- (void)moveParagraphs:(BOOL)down;
- (void)applyStyleRecord:(NSDictionary *)record toRange:(NSRange)range level:(NSInteger)level;
- (void)applyFollowingStyle:(NSInteger)level;
- (NSArray *)figureKeys;
- (void)addImageCommands:(NSMenu *)menu;
- (void)runImageCommand:(NSMenuItem *)item;

@end

@interface BLWritingView (ListOperations)
- (BOOL)replaceRange:(NSRange)range with:(NSAttributedString *)text name:(NSString *)name;
@end

#import "columnwriting.inc"
#import "figureassets.inc"
#import "lists.inc"
#import "pagecontrols.inc"

#import "pagegallery.inc"
#import "illustration.inc"
#import "picturestudio.inc"
#import "writingtools.inc"
#import "revision.inc"
#import "styleaudit.inc"
#import "picturetools.inc"
#import "picturehandles.inc"
#import "sectionlayout.inc"
#import "typography.inc"
#import "prooftools.inc"
#import "cellvalidation.inc"
#import "assettools.inc"
#import "formfields.inc"
#import "dragtools.inc"
#import "rowhandles.inc"

- (NSRange)rowGroupAt:(NSUInteger)index { return rowExtent(self.textStorage,index); }
- (CGFloat)unbrokenTableHeight:(NSRange)range {
    return rowExtentHeight(self.textStorage,range,self.textContainer.size.width);
}
- (NSUndoManager *)undoManager { return self.entryUndoManager; }

+ (NSArray<NSString *> *)paperNames {
    NSMutableArray *names=[@[@"Letter",@"Legal",@"A4",@"A5"] mutableCopy];
    for (NSString *name in [NSUserDefaults.standardUserDefaults stringArrayForKey:@"BLPaperPresets"])
        if (customPaper(name).width) [names addObject:name];
    [names addObject:@"Pageless"];
    return names;
}
- (NSString *)paperName { return self.storedPaper ?: @"Letter"; }
- (NSSize)paperSize { return sizeForPaper(self.paperName); }
- (NSEdgeInsets)paperMargins {
    NSEdgeInsets m=constrainedMargins(self.storedMargins.top > 0 ? self.storedMargins : defaultMargins,sizeForPaper(self.paperName));
    if (self.paperSize.height && self.running.count) {
        m.top=MAX(m.top,self.reserved.top);
        m.bottom=MAX(m.bottom,self.reserved.bottom);
        m=constrainedMargins(m,self.paperSize);
    }
    return m;
}
- (void)setPaperMargins:(NSEdgeInsets)values {
    if (!self.editable) return;
    NSEdgeInsets margins = constrainedMargins(values,sizeForPaper(self.paperName));
    if (NSEdgeInsetsEqual(self.paperMargins,margins)) return;
    [self breakUndoCoalescing];
    [[self.undoManager prepareWithInvocationTarget:self] setPaperMargins:self.paperMargins];
    [self.undoManager setActionName:@"Page Margins"];
    self.storedMargins = margins;
    [self didChangeText];
    self.needsDisplay = YES;
    [self syncCaret];
}
- (NSDictionary *)paperAttributes {
    // Compact and composition views can temporarily reflow a physical sheet.
    NSSize paper = sizeForPaper(self.paperName);
    if (!paper.width) paper = sizeForPaper(@"Letter");
    NSEdgeInsets m = self.paperMargins;
    return @{NSPaperSizeDocumentAttribute:[NSValue valueWithSize:paper],
             NSLeftMarginDocumentAttribute:@(m.left),NSRightMarginDocumentAttribute:@(m.right),
             NSTopMarginDocumentAttribute:@(m.top),NSBottomMarginDocumentAttribute:@(m.bottom)};
}

- (void)choosePaper:(NSString *)name {
    if (!self.editable || [name isEqual:self.paperName] || (![BLWritingView.paperNames containsObject:name] && !customPaper(name).width)) return;
    [self breakUndoCoalescing];
    [self endPageElementEditing];
    [[self.undoManager prepareWithInvocationTarget:self] choosePaper:self.paperName];
    [self.undoManager setActionName:@"Page Layout"];
    self.storedPaper = name;
    [self didChangeText];
    [self scrollRangeToVisible:self.selectedRange];
    [self syncCaret];
}

- (void)setFrameSize:(NSSize)size {
    // NSTextView can ask to shrink to its longest line after editing. Keep
    // the paper centered and at its physical width, even in a narrow window.
    if (self.canvasWidth > 0) size.width = self.canvasWidth;
    [super setFrameSize:size];
}

#import "pagination.inc"

- (void)fitDocumentToSize:(NSSize)visible {
    if (self.fittingPaper || visible.width < 1 || visible.height < 1) return;
    if (self.pendingPagination) {
        if (NSEqualSizes(visible,self.viewport) && self.applyingKey) return;
        [self cancelIdlePagination];
    }
    self.fittingPaper = YES;
    self.viewport = visible;
    NSSize sheet = self.paperSize;
    if (self.running.count) [self measurePageElements];
    NSEdgeInsets m = self.paperMargins;
    CGFloat width = sheet.width ? MAX(visible.width,sheet.width + 2*pageGap) : visible.width;
    CGFloat column = sheet.width ? sheet.width - m.left - m.right : MAX(1, MIN(504, width - 36));
    CGFloat top = sheet.height ? m.top + pageGap : (visible.height < 260 ? 16 : 28);
    CGFloat bodyHeight = sheet.height ? sheet.height - m.top - m.bottom : 0;
    self.canvasWidth = width;
    BLPageContainer *container = (BLPageContainer *)self.textContainer;
    if (![container isKindOfClass:BLPageContainer.class]) {
        container = [[BLPageContainer alloc] initWithSize:NSMakeSize(column,CGFLOAT_MAX)];
        container.lineFragmentPadding = 0;
        [self replaceTextContainer:container];
    }
    if (container.sheetHeight != sheet.height || container.printableHeight != bodyHeight) {
        container.sheetHeight = sheet.height;
        container.printableHeight = bodyHeight;
        [self.layoutManager textContainerChangedGeometry:container];
    }
    NSSize inset = NSMakeSize(sheet.width ? (width-sheet.width)/2 + m.left : (width-column)/2,top);
    if (!NSEqualSizes(self.textContainerInset,inset)) self.textContainerInset = inset;
    if (container.size.width != column) container.size = NSMakeSize(column,CGFLOAT_MAX);
    [container paginateNotes];
    [self.layoutManager ensureLayoutForTextContainer:container];
    CGFloat height = sheet.height ? container.pageCount*(sheet.height+pageGap) + pageGap :
        ceil(MAX(container.pictureBottom,NSMaxY([self.layoutManager usedRectForTextContainer:container]))) + 2*top;
    if (self.linePosition>0) {
        CGFloat bottom=NSMaxY([self.layoutManager usedRectForTextContainer:container])+inset.height;
        height=MAX(height,bottom+visible.height*(1-self.linePosition));
    }
    NSSize canvas = NSMakeSize(width,MAX(visible.height,height));
    if (!NSEqualSizes(self.minSize,canvas)) self.minSize = canvas;
    if (!NSEqualSizes(self.frame.size,canvas)) [self setFrameSize:canvas];
    if ((self.running.count || self.pageElementEditor) && sheet.height) {
        self.sections=pageSections(self.layoutManager,sheet.height+pageGap,self.running);
        if (self.editingSheet>container.pageCount) [self endPageElementEditing];
        [self layoutPageElements];
    }
    if (container.pageCount!=self.renderedPages) {
        self.renderedPages=container.pageCount;
        self.needsDisplay=YES;
    }
    self.fittingPaper = NO;
}

- (void)didChangeText {
    self.expansions=nil;
    [self clearPasteChoices];
    [self refreshFootnoteNumbers];
    if (![self prioritizeVisibleText:self.viewport]) {
        [self cancelIdlePagination];
        [self fitDocumentToSize:self.viewport];
    }
    [super didChangeText];
    if (self.pictureBar) [self refreshPictureBar];
}

- (NSView *)printViewWithInfo:(NSPrintInfo *)info {
    NSSize sheet = [self.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue];
    NSEdgeInsets m = self.paperMargins;
    info.paperSize = sheet;
    info.leftMargin = m.left;
    info.rightMargin = m.right;
    info.topMargin = m.top;
    info.bottomMargin = m.bottom;
    info.horizontallyCentered = info.verticallyCentered = NO;
    info.horizontalPagination = info.verticalPagination = NSPrintingPaginationModeClip;
    CGFloat width = sheet.width - m.left - m.right;
    BLPrintedPages *print = [BLPrintedPages new];
    print.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    print.content = [[NSTextStorage alloc] initWithAttributedString:self.portableDocument];
    NSLayoutManager *layout = [NSLayoutManager new];
    balanceLineSpacing(layout);
    [print.content addLayoutManager:layout];
    print.pages = [[BLPageContainer alloc] initWithSize:NSMakeSize(width,CGFLOAT_MAX)];
    print.pages.sheetHeight = sheet.height;
    print.pages.printableHeight = sheet.height - m.top - m.bottom;
    print.pages.lineFragmentPadding = 0;
    [layout addTextContainer:print.pages];
    [print.pages paginateNotes];
    [layout ensureLayoutForTextContainer:print.pages];
    if (self.running.count && self.paperSize.width) {
        // Draw a full physical sheet. The body is offset once, in drawRect:.
        info.leftMargin=info.rightMargin=info.topMargin=info.bottomMargin=0;
        print.running=self.running;
        print.sections=pageSections(layout,sheet.height+pageGap,self.running);
        print.margins=m;
        width=sheet.width;
    }
    [print setFrameSize:NSMakeSize(width,NSMaxY([print rectForPage:print.pages.pageCount]))];
    return print;
}

- (NSDictionary *)bodyAttributes {
    NSFont *font=bodyFont();
    NSParagraphStyle *paragraph=self.defaultParagraphStyle ?: bodyParagraph();
    if (self.documentDefaults) {
        font=[NSFont fontWithName:self.documentDefaults[@"font"] size:[self.documentDefaults[@"size"] doubleValue]] ?: font;
        NSMutableParagraphStyle *style=[paragraph mutableCopy];
        style.lineHeightMultiple=[self.documentDefaults[@"spacing"] doubleValue];
        if (style.lineHeightMultiple>0) style.lineSpacing=0;
        paragraph=style;
    }
    return @{ NSFontAttributeName: font, NSForegroundColorAttributeName: ink(), NSParagraphStyleAttributeName: paragraph, @"BLRequestedFont":font.fontName };
}

- (NSDictionary *)currentAttributes {
    NSRange range = self.selectedRange;
    if (range.length && range.location < self.textStorage.length) {
        return [self.textStorage attributesAtIndex:range.location effectiveRange:NULL];
    }
    return self.typingAttributes;
}

- (void)drawRect:(NSRect)rect {
    NSSize paper = self.paperSize;
    if (paper.width && self.viewport.width > 0) {
        [BLRGB(0xF3F4F6) setFill];
        NSRectFill(NSIntersectionRect(self.bounds,rect));
        CGFloat stride = paper.height + pageGap;
        NSUInteger first = MAX(0, floor(NSMinY(rect)/stride));
        NSUInteger count = [(BLPageContainer *)self.textContainer pageCount];
        for (NSUInteger i=first; i<count && i*stride<NSMaxY(rect); i++) {
            NSRect page = NSMakeRect((NSWidth(self.bounds)-paper.width)/2,pageGap+i*stride,paper.width,paper.height);
            [(self.pageTint ?: NSColor.whiteColor) setFill];
            NSRectFillUsingOperation(page,NSCompositingOperationSourceOver);
            if (self.publicationOptions.count || self.string.length) {
                NSRange glyphs=[self.layoutManager glyphRangeForBoundingRect:NSOffsetRect(page,-self.textContainerOrigin.x,-self.textContainerOrigin.y) inTextContainer:self.textContainer];
                NSUInteger at=glyphs.length ? [self.layoutManager characterIndexForGlyphAtIndex:glyphs.location] : NSNotFound;
                NSString *mark=at<self.string.length ? [self.textStorage attribute:@"BLWatermark" atIndex:at effectiveRange:NULL] : nil;
                decoratePaper(self.publicationOptions,mark,page,YES,NO);
                flowBoxes(self.publicationOptions,i+1,page,YES);
            }
            [BLRGB(0xDADCE0) setStroke];
            NSBezierPath *border = [NSBezierPath bezierPathWithRect:page];
            border.lineWidth = 0.5;
            [border stroke];
            if (self.running.count) drawRunningText(self.running,self.sections,i+1,count,page,self.paperMargins,
                self.editingSheet,self.editingFooter,NO);
            if (self.editingSheet==i+1) {
                CGFloat y=self.editingFooter ? NSMaxY(page)-self.paperMargins.bottom : NSMinY(page)+self.paperMargins.top;
                [BLRGB(0x94B9F4) setFill];
                NSRectFill(NSMakeRect(NSMinX(page),y,NSWidth(page),0.65));
            }
        }
    }
    if (!paper.width && self.pageTint) { [self.pageTint setFill]; NSRectFill(rect); }
    // NSTextView clips to its text container. Restore the canvas clip so
    // handles on the first line and at the margins remain fully visible.
    [NSGraphicsContext saveGraphicsState];
    [super drawRect:rect];
    [NSGraphicsContext restoreGraphicsState];
    if ([self.textContainer isKindOfClass:BLPageContainer.class])
        [(BLPageContainer *)self.textContainer drawPicturesInView:self rect:rect origin:self.textContainerOrigin];
    if (paper.height && [self.textContainer isKindOfClass:BLPageContainer.class])
        drawTableHeaders(self.layoutManager,(BLPageContainer *)self.textContainer,rect,self.textContainerOrigin);
    if (paper.height && [self.textContainer isKindOfClass:BLPageContainer.class])
        [(BLPageContainer *)self.textContainer drawNotes:rect origin:self.textContainerOrigin];
    drawTypeDetails(self.layoutManager,self.textContainer,self.textContainerOrigin,rect,YES);
    if (self.hasSelectedImage && self.editable) [self drawImageSelection];
    [self drawParagraphLocks:rect];
    if (self.dragCell || self.dragColumn) [self drawDragGuide];
    if (self.moveTableRow) [self drawRowHandles];
}

- (BOOL)shouldDrawInsertionPoint { return self.hasMarkedText && super.shouldDrawInsertionPoint; }
- (NSColor *)insertionPointColor { return self.hasMarkedText ? ink() : NSColor.clearColor; }

- (void)stopCaretMotion {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(idleCaret) object:nil];
    self.animatingCaret = NO;
    self.movingCaret.hidden = YES;
    self.lineGuide.hidden=YES;
    [self.movingCaret.layer removeAllAnimations];
}

- (void)idleCaret {
    self.animatingCaret = NO;
    if (self.steadyCaret || self.movingCaret.hidden || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) return;
    CAKeyframeAnimation *pulse = [CAKeyframeAnimation animationWithKeyPath:@"opacity"];
    pulse.values = @[@1,@1,@0.20,@0.20,@1];
    pulse.keyTimes = @[@0,@0.33,@0.53,@0.8,@1];
    pulse.duration = 1.15;
    pulse.repeatCount = HUGE_VALF;
    [self.movingCaret.layer addAnimation:pulse forKey:@"idle"];
}

- (void)placeCaret:(BOOL)typing {
    if (self.placingCaret || self.applyingKey) return;
    if (!self.window || self.window.firstResponder != self || !self.editable || self.hiddenOrHasHiddenAncestor ||
        self.hasMarkedText || self.selectedRange.length || self.selectedRange.location == NSNotFound ||
        (self.window.visible && !self.window.keyWindow)) {
        [self stopCaretMotion];
        return;
    }
    self.placingCaret = YES;
    NSRect screen = [self firstRectForCharacterRange:self.selectedRange actualRange:NULL];
    NSRect next = [self convertRect:[self.window convertRectFromScreen:screen] fromView:nil];
    next.size.width = self.caretThickness ?: 1.5;
    next = [self backingAlignedRect:next options:NSAlignAllEdgesNearest];
    if (!self.movingCaret) {
        self.movingCaret = [BLMovingCaret new];
        self.movingCaret.wantsLayer = YES;
        self.movingCaret.hidden = YES;
        [self.movingCaret setAccessibilityElement:NO];
        [self addSubview:self.movingCaret];
    }
    self.movingCaret.layer.backgroundColor=(self.darkCaret ? NSColor.blackColor : ink()).CGColor;
    [self trackReadingLine:next typing:typing];
    if (!typing && !self.movingCaret.hidden && NSEqualRects(self.movingCaret.frame,next)) {
        self.placingCaret = NO;
        return;
    }
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(idleCaret) object:nil];
    CALayer *layer = self.movingCaret.layer;
    BOOL visible = !self.movingCaret.hidden;
    CGPoint from = layer.presentationLayer ? layer.presentationLayer.position : layer.position;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    [layer removeAnimationForKey:@"idle"];
    [layer removeAnimationForKey:@"typing"];
    self.movingCaret.frame = next;
    self.movingCaret.hidden = NO;
    layer.opacity = 1;
    self.animatingCaret = typing && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    if (visible && self.animatingCaret && fabs(from.y-layer.position.y)<2 && fabs(from.x-layer.position.x)<100) {
        CABasicAnimation *move = [CABasicAnimation animationWithKeyPath:@"position"];
        move.fromValue = [NSValue valueWithPoint:from];
        move.toValue = [NSValue valueWithPoint:layer.position];
        move.duration = 0.055;
        move.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
        [layer addAnimation:move forKey:@"typing"];
    }
    [CATransaction commit];
    [self performSelector:@selector(idleCaret) withObject:nil afterDelay:1.15 inModes:@[NSRunLoopCommonModes]];
    self.placingCaret = NO;
}

- (void)syncCaret { [self placeCaret:NO]; }
- (BOOL)becomeFirstResponder {
    if (![super becomeFirstResponder]) return NO;
    [self syncCaret];
    dispatch_async(dispatch_get_main_queue(), ^{ [self syncCaret]; });
    return YES;
}
- (void)layout {
    [super layout];
    [self syncCaret];
    if (self.pictureBar) [self refreshPictureBar];
}
- (void)separateConversion {
    [self breakUndoCoalescing];
    // Preserve the surrounding event's implicit group depth.
    if (self.undoManager.groupsByEvent && self.undoManager.groupingLevel==1) {
        [self.undoManager endUndoGrouping];
        [self.undoManager beginUndoGrouping];
    }
}
- (BOOL)convertPunctuation:(NSString *)text range:(NSRange)range {
    if (text.length!=1 || self.selectedRange.length || self.hasMarkedText || !self.editable ||
        (range.location!=NSNotFound && !NSEqualRanges(range,self.selectedRange))) return NO;
    NSUInteger index=self.selectedRange.location;
    unichar previous=index ? [self.string characterAtIndex:index-1] : 0;
    BOOL dash=self.automaticDashSubstitutionEnabled && previous=='-' && [text isEqual:@"-"];
    BOOL quote=self.automaticQuoteSubstitutionEnabled && ([text isEqual:@"\""] || [text isEqual:@"'"]);
    if (!dash && !quote) return NO;
    NSString *replacement=@"—";
    if (quote) {
        BOOL open=!index || [NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:previous] ||
            [[NSCharacterSet characterSetWithCharactersInString:@"([{\u2014"] characterIsMember:previous];
        NSLocale *locale=NSLocale.currentLocale;
        if ([text isEqual:@"\""]) replacement=open ? locale.quotationBeginDelimiter : locale.quotationEndDelimiter;
        else replacement=open ? locale.alternateQuotationBeginDelimiter : locale.alternateQuotationEndDelimiter;
    }
    if (!replacement.length || [text isEqual:replacement]) return NO;
    // Insert the literal punctuation first, with its undo record. A smart
    // substitution is an independent operation, never part of the prior word.
    if (dash) self.automaticDashSubstitutionEnabled=NO;
    if (quote) self.automaticQuoteSubstitutionEnabled=NO;
    [super insertText:text replacementRange:range];
    if (quote) self.automaticQuoteSubstitutionEnabled=YES;
    if (dash) self.automaticDashSubstitutionEnabled=YES;
    if (self.selectedRange.location!=index+1) return YES;
    [self separateConversion];
    NSRange literal=NSMakeRange(index-dash,1+dash);
    NSDictionary *attributes=[self.textStorage attributesAtIndex:index effectiveRange:NULL];
    [self replaceRange:literal with:[[NSAttributedString alloc] initWithString:replacement attributes:attributes]
                  name:dash ? @"Smart Dash" : @"Smart Quote"];
    return YES;
}

- (void)setMarkedText:(id)string selectedRange:(NSRange)selected replacementRange:(NSRange)replacement {
    BOOL prior=self.applyingKey;
    self.applyingKey=YES;
    [super setMarkedText:string selectedRange:selected replacementRange:replacement];
    self.applyingKey=prior;
}
- (void)insertText:(id)text replacementRange:(NSRange)range {
    if ([text isEqual:@" "] && [self.publicationOptions[@"protected"] boolValue]) {
        for (NSDictionary *entry in self.formFields) if ([entry[@"type"] isEqual:@"Checkbox"] && NSEqualRanges([entry[@"range"] rangeValue],self.selectedRange)) {
            [self toggleField]; return;
        }
    }
    if (self.occurrences.count>1 && self.editable && !self.hasMarkedText && [self.selectedRanges isEqual:self.occurrences] &&
        [text isKindOfClass:NSString.class] && (range.location==NSNotFound || NSEqualRanges(range,self.selectedRange))) {
        NSArray *ranges=self.occurrences;
        self.occurrences=nil;
        NSMutableArray *values=[NSMutableArray array];
        for (NSUInteger i=0;i<ranges.count;i++) [values addObject:text];
        if (![self shouldChangeTextInRanges:ranges replacementStrings:values]) return;
        [self.textStorage beginEditing];
        for (NSValue *v in ranges.reverseObjectEnumerator) [self.textStorage replaceCharactersInRange:v.rangeValue withString:text];
        [self.textStorage endEditing];
        NSMutableArray *carets=[NSMutableArray array];
        NSInteger offset=0;
        for (NSValue *v in ranges) {
            NSRange r=v.rangeValue;
            [carets addObject:[NSValue valueWithRange:NSMakeRange(r.location+offset+[text length],0)]];
            offset+=[text length]-(NSInteger)r.length;
        }
        self.selectedRanges=carets;
        self.occurrences=self.selectedRanges;
        [self didChangeText]; [self.undoManager setActionName:@"Edit Occurrences"];
        return;
    }
    self.occurrences=nil;
    if (self.editable && !self.hasMarkedText && [text isKindOfClass:NSString.class] &&
        (range.location == NSNotFound || NSEqualRanges(range,self.selectedRange)) &&
        [text isEqual:@" "] && [self startListAtSpace]) return;
    if ([text isKindOfClass:NSString.class] && [self convertPunctuation:text range:range]) { [self placeCaret:YES]; return; }
    self.applyingKey = YES;
    [super insertText:text replacementRange:range];
    self.applyingKey = NO;
    [self placeCaret:[text length] <= 4];
}
- (void)deleteBackward:(id)sender {
    if ([self deleteInList:NO]) return;
    self.applyingKey = YES;
    [super deleteBackward:sender];
    self.applyingKey = NO;
    [self placeCaret:YES];
}
- (void)doCommandBySelector:(SEL)selector {
    [super doCommandBySelector:selector];
    [self syncCaret];
}

- (NSRect)selectedImageRect {
    if (!self.hasSelectedImage) return NSZeroRect;
    NSRange glyphs = [self.layoutManager glyphRangeForCharacterRange:self.selectedRange actualCharacterRange:NULL];
    if (!glyphs.length) return NSZeroRect;
    // TextKit's glyph bounds include the line's leading, descenders and
    // neighboring text. Match the cell baseline and its fitted size instead.
    NSUInteger glyph=glyphs.location;
    NSRect line=[self.layoutManager lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
    NSPoint baseline=[self.layoutManager locationForGlyphAtIndex:glyph];
    NSSize size=[self.layoutManager attachmentSizeForGlyphAtIndex:glyph];
    NSRect frame=NSMakeRect(NSMinX(line)+baseline.x,NSMinY(line)+baseline.y-size.height,size.width,size.height);
    if ([self.textContainer isKindOfClass:BLPageContainer.class]) {
        BLWrappedPicture *picture=[(BLPageContainer *)self.textContainer pictureAtIndex:self.selectedRange.location];
        if (picture) frame=picture.frame;
    }
    return NSOffsetRect(frame,self.textContainerOrigin.x,self.textContainerOrigin.y);
}

- (NSInteger)imageCornerAt:(NSPoint)p {
    if (!self.editable || !self.hasSelectedImage || self.cropAttachment) return -1;
    NSRect frame=self.selectedImageRect;
    if (NSIsEmptyRect(frame)) return -1;
    for (int i = 0; i < 4; i++) {
        CGFloat x = (i&1) ? NSMaxX(frame) : NSMinX(frame);
        CGFloat y = (i&2) ? NSMaxY(frame) : NSMinY(frame);
        if (fabs(x-p.x) <= 8 && fabs(y-p.y) <= 8) return i;
    }
    return -1;
}

- (void)drawImageSelection {
    NSRect frame = self.selectedImageRect;
    if (NSIsEmptyRect(frame)) return;
    if (self.pictureGesture || self.cropAttachment) { [self drawPictureGesture]; return; }
    if (!self.dragCell && [self canAdjustPicture:frame]) [self drawPictureGrips:frame];
    if (self.publicationOptions[@"resolution"]) [self drawResolutionWarning:frame];
    [BLAccent() setStroke];
    [NSBezierPath strokeRect:frame];
    for (int i = 0; i < 4; i++) {
        CGFloat x = (i&1) ? NSMaxX(frame) : NSMinX(frame);
        CGFloat y = (i&2) ? NSMaxY(frame) : NSMinY(frame);
        NSBezierPath *handle = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x-4.5,y-4.5,9,9)];
        [NSColor.whiteColor setFill];
        [handle fill];
        handle.lineWidth = 1.5;
        [handle stroke];
    }
}

- (NSUInteger)indexAtPoint:(NSPoint)point {
    NSPoint line = NSMakePoint(point.x-self.textContainerOrigin.x,point.y-self.textContainerOrigin.y);
    if ([self.textContainer isKindOfClass:BLPageContainer.class]) {
        BLPageContainer *pages=(BLPageContainer *)self.textContainer;
        for (NSNumber *key in pages.floatFrames.allKeys) {
            BLWrappedPicture *image=[pages pictureAtIndex:key.unsignedIntegerValue];
            if (image && NSPointInRect(line,image.frame)) return key.unsignedIntegerValue;
        }
    }
    if (self.string.length) {
        NSUInteger glyph = [self.layoutManager glyphIndexForPoint:line inTextContainer:self.textContainer];
        if (glyph < self.layoutManager.numberOfGlyphs) {
            NSUInteger index = [self.layoutManager characterIndexForGlyphAtIndex:glyph];
            NSRect box = [self.layoutManager boundingRectForGlyphRange:NSMakeRange(glyph,1) inTextContainer:self.textContainer];
            if (NSPointInRect(line,box)) return index;
        }
    }
    return [self characterIndexForInsertionAtPoint:point];
}

- (void)rightMouseDown:(NSEvent *)event {
    [self.window makeFirstResponder:self];
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    NSUInteger index = MIN(self.string.length,[self indexAtPoint:point]);
    if (!NSLocationInRange(index,self.selectedRange)) {
        if (index == self.string.length || [NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[self.string characterAtIndex:index]]) {
            self.selectedRange = NSMakeRange(index,0);
        } else {
            self.selectedRange = [self selectionRangeForProposedRange:NSMakeRange(index,0) granularity:NSSelectByWord];
        }
    }
    [self selectImageAtIndex:index];
    NSMenu *commands = self.contextCommands ? self.contextCommands(index) : [NSMenu new];
    if (!commands.numberOfItems) {
        [commands addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"].target = self;
        [commands addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"].target = self;
    }
    [BLGlassMenu show:commands at:point inView:self];
}

- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }

- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:event]; return; }
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    if ([self.textContainer isKindOfClass:BLPageContainer.class]) {
        NSRange note=[(BLPageContainer *)self.textContainer noteAtPoint:NSMakePoint(p.x-self.textContainerOrigin.x,p.y-self.textContainerOrigin.y)];
        if (note.length && NSMaxRange(note)<=self.string.length) {
            self.selectedRange=note; [self scrollRangeToVisible:note]; [self showFindIndicatorForRange:note]; return;
        }
    }
    if ([self startPictureGesture:p]) return;
    if (self.cropAttachment) {
        [self endPictureCrop:YES];
        return;
    }
    if ([self handlePageClick:p count:event.clickCount]) return;
    if ([self beginRowDragAt:p]) return;
    if (self.selectionSteps) {
        NSUInteger anchor = self.selectionSteps.firstObject.rangeValue.location;
        NSUInteger index = MIN(self.string.length,[self characterIndexForInsertionAtPoint:p]);
        self.selectedRange = NSMakeRange(MIN(anchor,index),MAX(anchor,index)-MIN(anchor,index));
        return;
    }
    NSInteger corner = [self imageCornerAt:p];
    if (corner >= 0) {
        NSTextAttachment *attachment = self.currentAttributes[NSAttachmentAttributeName];
        if ([attachment.attachmentCell isKindOfClass:BLImageCell.class]) {
            self.dragCell = (BLImageCell *)attachment.attachmentCell;
            self.dragCorner = corner;
            self.dragOrigin = p;
            self.originalWidth = self.dragCell.preferredWidth;
            self.dragFrame = self.selectedImageRect;
            self.pictureBar.hidden=YES;
            self.needsDisplay=YES;
            return;
        }
    }
    NSRect frame;
    NSTextTableBlock *border=[self borderAt:p frame:&frame];
    if (border) {
        NSPoint local=NSMakePoint(NSMidX(frame)-self.textContainerOrigin.x,NSMidY(frame)-self.textContainerOrigin.y);
        NSUInteger glyph=[self.layoutManager glyphIndexForPoint:local inTextContainer:self.textContainer];
        if (glyph<self.layoutManager.numberOfGlyphs) {
            self.columnAnchor=[self.layoutManager characterIndexForGlyphAtIndex:glyph];
            self.dragFrame=frame; self.dragOrigin=p;
            self.dragColumn=border; self.columnPoints=NSWidth(frame);
            [NSCursor.resizeLeftRightCursor set];
            return;
        }
    }
    NSUInteger index = [self indexAtPoint:p];
    if (index<self.string.length && isFootnoteAttachment([self.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL])) {
        self.selectedRange=NSMakeRange(index,1);
        [self insertFootnote:nil];
        return;
    }
    if (index < self.string.length && self.editable && event.clickCount == 1 &&
        [self.string paragraphRangeForRange:NSMakeRange(index,0)].location == index &&
        isBox(listMetadata(self.textStorage,index)[@"style"])) {
        [self.window makeFirstResponder:self];
        self.selectedRange = NSMakeRange(index+2,0);
        [self toggleChecklist:YES];
        return;
    }
    if (index < self.string.length && [self.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL]) {
        [self.window makeFirstResponder:self];
        [self selectImageAtIndex:index];
        self.needsDisplay = YES;
        if (event.clickCount > 1 && self.editable) {
            if (self.currentAttributes[@"BLEquation"]) BLEditEquation(self);
            else if ([self canAdjustPicture:self.selectedImageRect]) [self beginPictureCrop];
            else [self customImageWidth:nil];
        }
        return;
    }
    [super mouseDown:event];
    [self skipMarker];
    [self syncCaret];
}

- (void)relayoutImage {
    [self.layoutManager invalidateLayoutForCharacterRange:self.selectedRange actualCharacterRange:NULL];
    [self.layoutManager ensureLayoutForCharacterRange:self.selectedRange];
    self.needsDisplay = YES;
}

- (void)mouseDragged:(NSEvent *)event {
    if (self.pictureGesture) { [self movePictureGesture:event]; return; }
    if (self.grabRow) { [self dragRow:event]; return; }
    if (self.dragColumn) {
        CGFloat x=[self convertPoint:event.locationInWindow fromView:nil].x;
        self.columnPoints=MAX(18,MIN(self.textContainer.size.width,NSWidth(self.dragFrame)+x-self.dragOrigin.x));
        self.needsDisplay=YES;
        return;
    }
    if (!self.dragCell) { [super mouseDragged:event]; return; }
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    CGFloat dx = (p.x-self.dragOrigin.x) * ((self.dragCorner&1) ? 1 : -1);
    CGFloat dy = (p.y-self.dragOrigin.y) * ((self.dragCorner&2) ? 1 : -1);
    CGFloat ratio = NSHeight(self.dragFrame)/MAX(1,NSWidth(self.dragFrame));
    CGFloat delta = (dx+dy*ratio)/(1+ratio*ratio);
    self.dragCell.preferredWidth = round(MAX(32,MIN(self.textContainer.containerSize.width,NSWidth(self.dragFrame)+delta)));
    [self relayoutImage];
}

- (void)mouseUp:(NSEvent *)event {
    if (self.pictureGesture) { [self movePictureGesture:event]; [self completePictureGesture]; return; }
    if (self.grabRow) { [self placeRow]; return; }
    if (self.dragColumn) { [self finishColumnDrag:event]; return; }
    if (!self.dragCell) { [super mouseUp:event]; return; }
    NSInteger width = self.dragCell.preferredWidth;
    self.dragCell.preferredWidth = self.originalWidth;
    self.dragCell = nil;
    [self relayoutImage];
    if (width != self.originalWidth) [self setImageWidth:width];
    [self refreshPictureBar];
}

- (void)mouseMoved:(NSEvent *)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger grip=[self pictureHandleAt:point];
    if (grip==9) [NSCursor.openHandCursor set];
    else if (grip==1 || grip==3) [NSCursor.resizeLeftRightCursor set];
    else if (grip==0 || grip==2) [NSCursor.resizeUpDownCursor set];
    else if ([self imageCornerAt:point] >= 0 || grip>=0) [NSCursor.crosshairCursor set];
    else if ([self borderAt:point frame:NULL]) [NSCursor.resizeLeftRightCursor set];
    else [super mouseMoved:event];
}

- (BOOL)resignFirstResponder {
    [self cancelPictureGesture];
    self.selectionSteps = nil;
    self.dragColumn=nil; self.grabRow=nil; self.dropRow=nil;
    [self stopCaretMotion];
    return [super resignFirstResponder];
}

// AppKit's RTF writer drops heading levels and converts right indent from
// a relative distance to an absolute coordinate. Keep both in a private
// RTFD member. Older documents contain only the first three values.
static NSString *const headingMetadata = @"breathless-headings.json";

static void restoreHeadings(NSMutableAttributedString *document, NSFileWrapper *metadata) {
    if (!metadata.isRegularFile || !document.length) return;
    id levels = [NSJSONSerialization JSONObjectWithData:metadata.regularFileContents options:0 error:NULL];
    if (![levels isKindOfClass:NSArray.class]) return;
    for (NSArray *item in levels) {
        if (![item isKindOfClass:NSArray.class] || (item.count != 3 && item.count != 4) ||
            ![item[0] isKindOfClass:NSNumber.class] || ![item[1] isKindOfClass:NSNumber.class] ||
            ![item[2] isKindOfClass:NSNumber.class]) continue;
        NSRange range = NSMakeRange([item[0] unsignedIntegerValue], [item[1] unsignedIntegerValue]);
        NSInteger level = [item[2] integerValue];
        BOOL relative = item.count == 4 && [item[3] isKindOfClass:NSNumber.class] &&
            [item[3] doubleValue] < 0 && [item[3] doubleValue] >= -612;
        if (level < (relative ? 0 : 1) || level > 6 || range.location >= document.length || range.length > document.length - range.location) continue;
        [document enumerateAttribute:NSParagraphStyleAttributeName inRange:range options:0
                          usingBlock:^(NSParagraphStyle *style, NSRange part, BOOL *stop) {
            (void)stop;
            NSMutableParagraphStyle *heading = [style mutableCopy] ?: [bodyParagraph() mutableCopy];
            heading.headerLevel = level;
            if (relative) heading.tailIndent = [item[3] doubleValue];
            [document addAttribute:NSParagraphStyleAttributeName value:heading range:part];
        }];
    }
}

// AppKit's RTF percentage conversion can turn a 50% cell into 125% each
// time it is saved and reopened. Keep the precise widths in the native
// archive. Only touch matching blocks on the freshly decoded graph.
// RTF has no continuation cell to describe an entirely covered row.
// AppKit drops that row on import. Rebuild the immutable row coordinates
// only for a native full-width merge and the rows shifted by it.
static NSTextTableBlock *restoreMergedRows(NSMutableAttributedString *text, NSTextTableBlock *cell,
                                           NSUInteger at, NSUInteger level, NSInteger row, NSInteger span) {
    NSRange r=[text rangeOfTextBlock:cell atIndex:at];
    if (r.location!=at || !r.length || NSMaxRange(r)>text.length) return cell;
    NSTextTableBlock *updated=[[NSTextTableBlock alloc] initWithTable:cell.table startingRow:row rowSpan:span
        startingColumn:cell.startingColumn columnSpan:cell.columnSpan];
    for (NSRectEdge edge=NSMinXEdge;edge<=NSMaxYEdge;edge++) {
        for (NSTextBlockLayer layer=NSTextBlockPadding;layer<=NSTextBlockMargin;layer++)
            [updated setWidth:[cell widthForLayer:layer edge:edge] type:[cell widthValueTypeForLayer:layer edge:edge] forLayer:layer edge:edge];
        [updated setBorderColor:[cell borderColorForEdge:edge] forEdge:edge];
    }
    updated.verticalAlignment=cell.verticalAlignment;
    updated.backgroundColor=cell.backgroundColor;
    [text enumerateAttribute:NSParagraphStyleAttributeName inRange:r options:0 usingBlock:^(NSParagraphStyle *p, NSRange part, BOOL *stop){
        (void)stop;
        if (level>=p.textBlocks.count || p.textBlocks[level]!=cell) return;
        NSMutableArray *blocks=p.textBlocks.mutableCopy; blocks[level]=updated;
        NSMutableParagraphStyle *style=p.mutableCopy; style.textBlocks=blocks;
        [text addAttribute:NSParagraphStyleAttributeName value:style range:part];
    }];
    return updated;
}
static void restoreTableWidths(NSMutableAttributedString *text, NSFileWrapper *metadata) {
    if (!metadata.isRegularFile) return;
    NSArray *records = [NSJSONSerialization JSONObjectWithData:metadata.regularFileContents options:0 error:NULL];
    if (![records isKindOfClass:NSArray.class]) return;
    NSMapTable *shifted=[NSMapTable strongToStrongObjectsMapTable];
    for (NSArray *item in records) {
        if (![item isKindOfClass:NSArray.class] || (item.count!=8 && item.count!=9)) continue;
        BOOL valid = YES;
        for (NSNumber *n in item) if (![n isKindOfClass:NSNumber.class] || !isfinite(n.doubleValue)) { valid=NO; break; }
        if (!valid || [item[0] unsignedIntegerValue]>=text.length) continue;
        NSParagraphStyle *p = [text attribute:NSParagraphStyleAttributeName atIndex:[item[0] unsignedIntegerValue] effectiveRange:NULL];
        NSUInteger level = [item[1] unsignedIntegerValue];
        if (level>=p.textBlocks.count) continue;
        NSTextTableBlock *cell = (NSTextTableBlock *)p.textBlocks[level];
        if (![cell isKindOfClass:NSTextTableBlock.class] || [item[3] integerValue]!=cell.startingColumn) continue;
        NSInteger row=[item[2] integerValue], span=cell.rowSpan;
        NSInteger shift=[[shifted objectForKey:cell.table] integerValue];
        if (row!=cell.startingRow && (!shift || row!=cell.startingRow+shift)) continue;
        if (item.count==9 && cell.startingColumn==0 && cell.columnSpan==(NSInteger)cell.table.numberOfColumns &&
            [item[8] integerValue]>span && [item[8] integerValue]<=201) {
            span=[item[8] integerValue];
            [shifted setObject:@(shift+span-cell.rowSpan) forKey:cell.table];
        }
        if (row!=cell.startingRow || span!=cell.rowSpan)
            cell=restoreMergedRows(text,cell,[item[0] unsignedIntegerValue],level,row,span);
        for (NSUInteger i=4; i<8; i+=2) {
            CGFloat width = [item[i] doubleValue];
            NSUInteger type = [item[i+1] unsignedIntegerValue];
            if (width<0 || width>10000 || type>NSTextBlockPercentageValueType) continue;
            NSTextBlock *block = i==4 ? cell.table : cell;
            [block setContentWidth:width type:type];
        }
    }
}

- (BOOL)loadBody:(NSString *)body archive:(NSString *)archive {
    [self cancelIdlePagination];
    [self.gallery close]; self.gallery=nil;
    self.pageCache=nil;
    self.selectionSteps = nil;
    [self clearPasteChoices];
    self.occurrences=nil;
    self.occurrenceTerm=nil;
    self.documentDefaults=nil;
    self.publicationOptions=nil;
    self.spellingLanguage=nil;
    if (self.ignoredSpelling.count) [NSSpellChecker.sharedSpellChecker setIgnoredWords:@[] inSpellDocumentWithTag:self.spellCheckerDocumentTag];
    self.ignoredSpelling=nil;
    [self applyPreferences];
    [self detachPageElements];
    self.running=nil;
    self.sections=nil;
    self.reserved=NSEdgeInsetsMake(0,0,0,0);
    self.storedPaper = nil;
    self.discussionJSON = nil;
    [self resetRevisions];
    self.storedMargins = defaultMargins;
    [self stopCaretMotion];
    self.defaultParagraphStyle = bodyParagraph();
    NSMutableAttributedString *document = nil;
    if (archive.length) {
        NSData *data = [[NSData alloc] initWithBase64EncodedString:archive options:0];
        if (data.length >= 4 && memcmp(data.bytes, "rtfd", 4) == 0) {
            NSFileWrapper *package = [[NSFileWrapper alloc] initWithSerializedRepresentation:data];
            if (package.isDirectory && package.fileWrappers[@"TXT.rtf"].isRegularFile) {
                document = [[[NSAttributedString alloc] initWithRTFDFileWrapper:package documentAttributes:NULL] mutableCopy];
                if (document) self.running=readPageMetadata(package.fileWrappers[pageMetadata],document);
                NSFileWrapper *settings=package.fileWrappers[@"breathless-defaults.json"];
                if (settings.isRegularFile) {
                    id options=[NSJSONSerialization JSONObjectWithData:settings.regularFileContents options:0 error:NULL];
                    if ([options isKindOfClass:NSDictionary.class] && [options[@"font"] isKindOfClass:NSString.class] &&
                        [options[@"size"] isKindOfClass:NSNumber.class] && [options[@"spacing"] isKindOfClass:NSNumber.class] &&
                        [options[@"size"] doubleValue]>=4 && [options[@"size"] doubleValue]<=400 &&
                        [options[@"spacing"] doubleValue]>=0 && [options[@"spacing"] doubleValue]<=5)
                        self.documentDefaults=options;
                }
                NSFileWrapper *publication=package.fileWrappers[@"breathless-publication.json"];
                if (publication.isRegularFile) {
                    id json=[NSJSONSerialization JSONObjectWithData:publication.regularFileContents options:0 error:NULL];
                    if ([json isKindOfClass:NSDictionary.class]) {
                        NSMutableDictionary *options=[NSMutableDictionary dictionary];
                        for (NSString *key in json) if ([json[key] isKindOfClass:NSString.class]) options[key]=json[key];
                        self.publicationOptions=options;
                    }
                }
                NSFileWrapper *spelling=package.fileWrappers[@"breathless-spelling.json"];
                if (spelling.isRegularFile) {
                    id data=[NSJSONSerialization JSONObjectWithData:spelling.regularFileContents options:0 error:NULL];
                    if ([data isKindOfClass:NSDictionary.class]) {
                        if ([data[@"language"] isKindOfClass:NSString.class] && [data[@"language"] length]) self.spellingLanguage=data[@"language"];
                        if ([data[@"ignore"] isKindOfClass:NSArray.class]) {
                            NSMutableArray *words=[NSMutableArray array];
                            for (id word in data[@"ignore"]) if ([word isKindOfClass:NSString.class]) [words addObject:word];
                            self.ignoredSpelling=words;
                            [NSSpellChecker.sharedSpellChecker setIgnoredWords:words inSpellDocumentWithTag:self.spellCheckerDocumentTag];
                        }
                    }
                }
                restoreHeadings(document, package.fileWrappers[headingMetadata]);
                if (document) {
                    BLRestoreComments(document,package);
                    [document enumerateAttributesInRange:NSMakeRange(0,document.length) options:0 usingBlock:^(NSDictionary *attrs,NSRange r,BOOL *stop){
                        (void)stop;
                        NSString *value=attrs[@"BLVariations"];
                        if (value) [document addAttribute:NSFontAttributeName value:variedFont(attrs[NSFontAttributeName] ?: bodyFont(),value) range:r];
                    }];
                }
                if (document) [self restoreRevisions:package.fileWrappers[@"breathless-revision.plist"] document:document];
                NSFileWrapper *discussions = package.fileWrappers[@"breathless-discussions.json"];
                if (document && discussions.isRegularFile)
                    self.discussionJSON = [[NSString alloc] initWithData:discussions.regularFileContents encoding:NSUTF8StringEncoding];
                restoreLists(document,package.fileWrappers[BLListFile]);
                restoreTableWidths(document,package.fileWrappers[tableMetadata]);
                NSFileWrapper *layout = package.fileWrappers[layoutMetadata];
                if (document && layout.isRegularFile) {
                    NSString *name = [[NSString alloc] initWithData:layout.regularFileContents encoding:NSUTF8StringEncoding];
                    if (name && ([BLWritingView.paperNames containsObject:name] || customPaper(name).width)) self.storedPaper = name;
                }
                NSFileWrapper *margins = package.fileWrappers[marginMetadata];
                if (document && margins.isRegularFile) {
                    NSArray *m = [NSJSONSerialization JSONObjectWithData:margins.regularFileContents options:0 error:NULL];
                    if ([m isKindOfClass:NSArray.class] && m.count == 4 &&
                        [m[0] isKindOfClass:NSNumber.class] && [m[1] isKindOfClass:NSNumber.class] &&
                        [m[2] isKindOfClass:NSNumber.class] && [m[3] isKindOfClass:NSNumber.class]) {
                        self.storedMargins = NSEdgeInsetsMake([m[0] doubleValue],[m[1] doubleValue],
                                                             [m[2] doubleValue],[m[3] doubleValue]);
                    }
                }
            }
        }
    }
    BOOL readable = !archive.length || document != nil;
    if (!document) {
        document = [[NSMutableAttributedString alloc] initWithString:body attributes:self.bodyAttributes];
    } else {
        NSRange all = NSMakeRange(0, document.length);
        [document enumerateAttributesInRange:all options:0 usingBlock:^(NSDictionary *attrs, NSRange range, BOOL *stop) {
            (void)stop;
            if (isAutomaticInk(attrs[NSForegroundColorAttributeName])) {
                NSColor *color = automaticInk(attrs[NSBackgroundColorAttributeName]);
                [document addAttribute:NSForegroundColorAttributeName value:color range:range];
                [document removeAttribute:NSUnderlineColorAttributeName range:range];
                [document removeAttribute:NSStrikethroughColorAttributeName range:range];
            }
            prepareAttachment(attrs[NSAttachmentAttributeName]);
        }];
    }
    [self.textStorage setAttributedString:document];
    [self refreshFootnoteNumbers];
    self.selectedRange = NSMakeRange(0, 0);
    if (document.length && ![document attribute:NSAttachmentAttributeName atIndex:0 effectiveRange:NULL]) {
        self.typingAttributes = [document attributesAtIndex:0 effectiveRange:NULL];
    } else {
        self.typingAttributes = self.bodyAttributes;
    }
    [self.entryUndoManager removeAllActions];
    self.lastStep=document.length<=500000 ? document.copy : nil;
    [self fitDocumentToSize:self.viewport];
    [self scrollPoint:NSMakePoint(0, -self.enclosingScrollView.contentView.contentInsets.top)];
    self.needsDisplay = YES;
    [self syncCaret];
    return readable;
}

- (NSMutableAttributedString *)portableDocument {
    NSMutableAttributedString *copy = [self.textStorage mutableCopy];
    NSRange all = NSMakeRange(0, copy.length);
    [[NSAppearance appearanceNamed:NSAppearanceNameAqua] performAsCurrentDrawingAppearance:^{
        [copy enumerateAttribute:NSForegroundColorAttributeName inRange:all options:0
                      usingBlock:^(NSColor *color, NSRange range, BOOL *stop) {
            (void)stop;
            NSColor *rgb = [color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
            if (rgb) [copy addAttribute:NSForegroundColorAttributeName value:rgb range:range];
        }];
    }];
    return copy;
}

- (NSString *)encodedDocument:(NSError **)error {
    NSEdgeInsets m = self.storedMargins.top > 0 ? self.storedMargins : defaultMargins;
    BOOL customMargins = !NSEdgeInsetsEqual(m,defaultMargins);
    if (!self.passages.count && !self.auditOptions.count && !self.textStorage.length && !self.discussionJSON.length && !self.running.count && !self.documentDefaults && !self.publicationOptions.count && !self.spellingLanguage && !self.ignoredSpelling.count && [self.paperName isEqual:@"Letter"] && !customMargins) return @"";
    NSAttributedString *text = [self portableDocument];
    NSRange all = NSMakeRange(0, text.length);
    NSMutableDictionary *attributes = [self.paperAttributes mutableCopy];
    attributes[NSDocumentTypeDocumentAttribute] = NSRTFDTextDocumentType;
    NSFileWrapper *package = [text fileWrapperFromRange:all documentAttributes:attributes error:error];
    if (!package) return nil;
    NSMutableArray *levels = [NSMutableArray array];
    NSMutableArray *widths = [NSMutableArray array];
    NSHashTable *seen = [NSHashTable hashTableWithOptions:NSPointerFunctionsObjectPointerPersonality];
    [text enumerateAttribute:NSParagraphStyleAttributeName inRange:all options:0
                  usingBlock:^(NSParagraphStyle *style, NSRange range, BOOL *stop) {
        (void)stop;
        if (style.tailIndent < 0)
            [levels addObject:@[@(range.location), @(range.length), @(style.headerLevel), @(style.tailIndent)]];
        else if (style.headerLevel) [levels addObject:@[@(range.location), @(range.length), @(style.headerLevel)]];
        for (NSUInteger i=0; i<style.textBlocks.count; i++) {
            NSTextTableBlock *cell = (NSTextTableBlock *)style.textBlocks[i];
            if (![cell isKindOfClass:NSTextTableBlock.class] || [seen containsObject:cell]) continue;
            [seen addObject:cell];
            NSArray *record=@[@(range.location),@(i),@(cell.startingRow),@(cell.startingColumn),
                @(cell.table.contentWidth),@(cell.table.contentWidthValueType),@(cell.contentWidth),@(cell.contentWidthValueType)];
            if (cell.rowSpan>1 && !cell.startingColumn && cell.columnSpan==(NSInteger)cell.table.numberOfColumns)
                record=[record arrayByAddingObject:@(cell.rowSpan)];
            [widths addObject:record];
        }
    }];
    if (widths.count) {
        NSData *data = [NSJSONSerialization dataWithJSONObject:widths options:0 error:error];
        if (!data) return nil;
        [package addRegularFileWithContents:data preferredFilename:tableMetadata];
    }
    if (levels.count) {
        NSData *data = [NSJSONSerialization dataWithJSONObject:levels options:0 error:error];
        if (!data) return nil;
        [package addRegularFileWithContents:data preferredFilename:headingMetadata];
    }
    if (!savePageMetadata(package,self.running,text,error)) return nil;
    if (self.publicationOptions.count) {
        NSData *data=[NSJSONSerialization dataWithJSONObject:self.publicationOptions options:0 error:error];
        if (!data) return nil;
        [package addRegularFileWithContents:data preferredFilename:@"breathless-publication.json"];
    }
    if (self.documentDefaults) {
        NSData *defaults=[NSJSONSerialization dataWithJSONObject:self.documentDefaults options:0 error:error];
        if (!defaults) return nil;
        [package addRegularFileWithContents:defaults preferredFilename:@"breathless-defaults.json"];
    }
    if (self.spellingLanguage || self.ignoredSpelling.count) {
        NSData *spelling=[NSJSONSerialization dataWithJSONObject:@{@"language":self.spellingLanguage ?: @"",@"ignore":self.ignoredSpelling ?: @[]} options:0 error:error];
        if (!spelling) return nil;
        [package addRegularFileWithContents:spelling preferredFilename:@"breathless-spelling.json"];
    }
    if (![self encodeRevisions:package error:error]) return nil;
    BLStoreComments(text,package);
    if (self.discussionJSON.length)
        [package addRegularFileWithContents:[self.discussionJSON dataUsingEncoding:NSUTF8StringEncoding]
                         preferredFilename:@"breathless-discussions.json"];
    storeLists(text,package);
    if (customMargins) {
        NSData *data = [NSJSONSerialization dataWithJSONObject:@[@(m.top),@(m.left),@(m.bottom),@(m.right)] options:0 error:error];
        if (!data) return nil;
        [package addRegularFileWithContents:data preferredFilename:marginMetadata];
    }
    if (![self.paperName isEqual:@"Letter"]) {
        [package addRegularFileWithContents:[self.paperName dataUsingEncoding:NSUTF8StringEncoding]
                        preferredFilename:layoutMetadata];
    }
    return [package.serializedRepresentation base64EncodedStringWithOptions:0];
}

- (NSFileWrapper *)exportDocumentWithTitle:(NSString *)title date:(NSString *)date error:(NSError **)error {
    (void)title; (void)date;
    NSAttributedString *document = [self flowingNotesForText:self.portableDocument];
    NSMutableDictionary *attributes = [self.paperAttributes mutableCopy];
    attributes[NSDocumentTypeDocumentAttribute] = NSRTFDTextDocumentType;
    NSFileWrapper *package=[document fileWrapperFromRange:NSMakeRange(0,document.length) documentAttributes:attributes error:error];
    if (package && self.running.count) {
        if (!savePageMetadata(package,self.running,document,error)) return nil;
        [package addRegularFileWithContents:[self.paperName dataUsingEncoding:NSUTF8StringEncoding] preferredFilename:layoutMetadata];
        NSEdgeInsets m=self.storedMargins.top ? self.storedMargins : defaultMargins;
        NSData *data=[NSJSONSerialization dataWithJSONObject:@[@(m.top),@(m.left),@(m.bottom),@(m.right)] options:0 error:error];
        if (!data) return nil;
        [package addRegularFileWithContents:data preferredFilename:marginMetadata];
    }
    return package;
}

#pragma mark - Text formatting

- (void)transformRange:(NSRange)range name:(NSString *)name
             transform:(void (^)(NSMutableDictionary *))transform {
    if (!self.editable) return;
    [self.window makeFirstResponder:self];
    if (!range.length) {
        NSMutableDictionary *attributes = [self.typingAttributes mutableCopy];
        transform(attributes);
        self.typingAttributes = attributes;
        self.needsDisplay = YES;
    } else {
        [self breakUndoCoalescing];
        if (![self shouldChangeTextInRange:range replacementString:nil]) return;
        [self.textStorage beginEditing];
        [self.textStorage enumerateAttributesInRange:range options:0 usingBlock:^(NSDictionary *attrs, NSRange part, BOOL *stop) {
            (void)stop;
            NSMutableDictionary *updated = [attrs mutableCopy];
            transform(updated);
            // A running field is content, even when a formatting command
            // replaces every style attribute on the selection.
            updated[fieldKey]=attrs[fieldKey];
            [self.textStorage setAttributes:updated range:part];
        }];
        [self.textStorage endEditing];
        [self didChangeText];
        [self.undoManager setActionName:name];
    }
    if (self.formatChanged) self.formatChanged();
}

- (void)changeFontRuns:(NSString *)name using:(NSFont *(^)(NSFont *))change {
    [self transformRange:self.selectedRange name:name transform:^(NSMutableDictionary *attrs) {
        NSFont *font = attrs[NSFontAttributeName] ?: bodyFont();
        NSFont *changed=change(font) ?: font;
        attrs[NSFontAttributeName]=changed;
        if ([name isEqual:@"Font"]) {
            attrs[@"BLRequestedFont"]=changed.fontName;
            attrs[@"BLVariations"]=nil;
        }
    }];
}

- (void)changeFamily:(NSString *)family {
    [self changeFontRuns:@"Font" using:^NSFont *(NSFont *font) {
        NSFontManager *manager = NSFontManager.sharedFontManager;
        NSFontTraitMask traits = [manager traitsOfFont:font] & (NSBoldFontMask | NSItalicFontMask);
        return [manager fontWithFamily:family traits:traits weight:5 size:font.pointSize]
            ?: [manager fontWithFamily:family traits:0 weight:5 size:font.pointSize];
    }];
}

- (void)changePointSize:(CGFloat)size {
    if (!isfinite(size) || size < 1 || size > 512) return;
    [self changeFontRuns:@"Font Size" using:^NSFont *(NSFont *font) {
        return [NSFontManager.sharedFontManager convertFont:font toSize:size];
    }];
}

- (void)toggleTrait:(NSFontTraitMask)trait name:(NSString *)name {
    NSFontManager *manager = NSFontManager.sharedFontManager;
    NSFont *current = self.currentAttributes[NSFontAttributeName] ?: bodyFont();
    BOOL remove = ([manager traitsOfFont:current] & trait) != 0;
    [self changeFontRuns:name using:^NSFont *(NSFont *font) {
        return remove ? [manager convertFont:font toNotHaveTrait:trait] : [manager convertFont:font toHaveTrait:trait];
    }];
}

- (void)toggleBold:(id)sender {
    (void)sender;
    [self toggleTrait:NSBoldFontMask name:@"Bold"];
}

- (void)toggleItalic:(id)sender {
    (void)sender;
    [self toggleTrait:NSItalicFontMask name:@"Italic"];
}

- (void)toggleDecoration:(NSString *)key name:(NSString *)name {
    BOOL remove = [self.currentAttributes[key] integerValue] != 0;
    [self transformRange:self.selectedRange name:name transform:^(NSMutableDictionary *attrs) {
        if (remove) [attrs removeObjectForKey:key];
        else attrs[key] = @(NSUnderlineStyleSingle);
    }];
}

- (void)toggleUnderline:(id)sender {
    (void)sender;
    [self toggleDecoration:NSUnderlineStyleAttributeName name:@"Underline"];
}

- (void)toggleStrike:(id)sender {
    (void)sender;
    [self toggleDecoration:NSStrikethroughStyleAttributeName name:@"Strikethrough"];
}

- (void)clearStyle:(id)sender {
    (void)sender;
    [self transformRange:self.selectedRange name:@"Clear Formatting" transform:^(NSMutableDictionary *attrs) {
        NSParagraphStyle *paragraph = attrs[NSParagraphStyleAttributeName];
        if (attrs[NSAttachmentAttributeName]) return;
        id comment = attrs[NSToolTipAttributeName], bookmark = attrs[@"BLBookmark"];
        [attrs setDictionary:self.bodyAttributes];
        if (comment) attrs[NSToolTipAttributeName] = comment;
        if (bookmark) attrs[@"BLBookmark"] = bookmark;
        if (paragraph) attrs[NSParagraphStyleAttributeName] = paragraph;
    }];
}

- (void)applyColor:(NSColor *)color highlight:(BOOL)highlight {
    [self transformRange:self.selectedRange name:highlight ? @"Highlight" : @"Text Color"
               transform:^(NSMutableDictionary *attrs) {
        if (highlight) {
            if (color) attrs[NSBackgroundColorAttributeName] = color;
            else [attrs removeObjectForKey:NSBackgroundColorAttributeName];
            if (isAutomaticInk(attrs[NSForegroundColorAttributeName])) {
                attrs[NSForegroundColorAttributeName] = automaticInk(color);
            }
        } else {
            attrs[NSForegroundColorAttributeName] = color ?: automaticInk(attrs[NSBackgroundColorAttributeName]);
        }
    }];
}

- (NSRange)paragraphRange {
    return [self.string paragraphRangeForRange:self.selectedRange];
}

- (void)applyStyle:(NSInteger)style {
    NSDictionary *profile=style>=0 && style<=3 ? writingDefaults(@"BLParagraphStyles")[@(style).stringValue] : nil;
    if (profile) { [self applyStyleRecord:profile toRange:self.paragraphRange level:style]; return; }
    [self transformRange:self.paragraphRange name:@"Paragraph Style" transform:^(NSMutableDictionary *attrs) {
        NSMutableParagraphStyle *paragraph = [self.bodyAttributes[NSParagraphStyleAttributeName] mutableCopy];
        NSParagraphStyle *previous = attrs[NSParagraphStyleAttributeName];
        if (previous.textBlocks.count) paragraph.textBlocks = previous.textBlocks;
        NSFont *font = self.bodyAttributes[NSFontAttributeName];
        if (style == 1 || style == 2 || style == 3) {
            CGFloat size = style == 1 ? 21 : style == 2 ? 17 : 14;
            font = [NSFont fontWithName:@"Helvetica Neue" size:size] ?: [NSFont systemFontOfSize:size];
            paragraph.headerLevel = style;
            paragraph.paragraphSpacingBefore = 10;
            paragraph.paragraphSpacing = 8;
        } else if (style == 4) {
            font = [NSFont fontWithName:@"Georgia-Italic" size:12] ?: font;
            paragraph.headIndent = 24;
            paragraph.firstLineHeadIndent = 24;
        }
        attrs[NSFontAttributeName] = font;
        attrs[NSParagraphStyleAttributeName] = paragraph;
    }];
}

- (void)updateParagraph:(NSString *)name change:(void (^)(NSMutableParagraphStyle *))change {
    [self transformRange:self.paragraphRange name:name transform:^(NSMutableDictionary *attrs) {
        NSMutableParagraphStyle *style = [attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [bodyParagraph() mutableCopy];
        change(style);
        attrs[NSParagraphStyleAttributeName] = style;
    }];
}

- (void)setParagraphAlignment:(NSTextAlignment)alignment {
    [self updateParagraph:@"Alignment" change:^(NSMutableParagraphStyle *style) { style.alignment = alignment; }];
}

- (void)adjustIndent:(CGFloat)delta {
    if ([self changeListDepth:delta > 0 ? 1 : -1]) return;
    [self updateParagraph:@"Indent" change:^(NSMutableParagraphStyle *style) {
        style.headIndent = MAX(0, MIN(144, style.headIndent + delta));
        style.firstLineHeadIndent = MAX(0, MIN(144, style.firstLineHeadIndent + delta));
    }];
}

- (void)setLineSpacingFactor:(CGFloat)factor {
    [self updateParagraph:@"Line Spacing" change:^(NSMutableParagraphStyle *style) {
        style.lineSpacing = 0;
        style.lineHeightMultiple = factor;
    }];
}

- (BOOL)replaceRange:(NSRange)range with:(NSAttributedString *)replacement name:(NSString *)name {
    if (!self.editable || NSMaxRange(range) > self.string.length) return NO;
    [self.window makeFirstResponder:self];
    [self breakUndoCoalescing];
    if (![self shouldChangeTextInRange:range replacementString:replacement.string]) return NO;
    [self.textStorage replaceCharactersInRange:range withAttributedString:replacement];
    self.selectedRange = NSMakeRange(range.location + replacement.length, 0);
    [self didChangeText];
    [self.undoManager setActionName:name];
    [self scrollRangeToVisible:self.selectedRange];
    return YES;
}

#pragma mark - Lists

- (NSDictionary *)listAtCaret {
    if (self.selectedRange.location > self.string.length) return nil;
    NSRange p = [self.string paragraphRangeForRange:NSMakeRange(self.selectedRange.location,0)];
    return listMetadata(self.textStorage,p.location);
}
- (NSString *)listStyle { return self.listAtCaret[@"style"]; }
- (BOOL)inBulletedList { return bullet(self.listStyle) && !isBox(self.listStyle); }
- (BOOL)inNumberedList { return ordered(self.listStyle); }

- (NSString *)textWithoutListMarkersInRange:(NSRange)range {
    if (NSMaxRange(range)>self.string.length || !range.length) return @"";
    NSMutableString *text = [NSMutableString string];
    NSUInteger pos = [self.string paragraphRangeForRange:NSMakeRange(range.location,0)].location;
    while (pos < NSMaxRange(range)) {
        NSRange paragraph = [self.string paragraphRangeForRange:NSMakeRange(pos,0)];
        NSUInteger markerLength = [listMetadata(self.textStorage,pos)[@"marker"] length];
        NSRange body = NSMakeRange(pos+markerLength,paragraph.length-markerLength);
        NSRange part = NSIntersectionRange(range,body);
        if (part.length) [text appendString:[self.string substringWithRange:part]];
        pos = NSMaxRange(paragraph);
    }
    return text;
}

- (void)applyListStyle:(NSString *)style {
    if (!self.editable) return;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    NSUInteger first = block.first, last = block.last;
    BLListLine *selected = block.rows[first];
    // A style choice at the caret formats the current run of siblings.
    // An explicit range, a toggle off, or a kind change only affects the selection.
    if (!self.selectedRange.length && selected.style && style && !isBox(style) &&
        !isBox(selected.style) && ordered(style)==ordered(selected.style)) {
        while (first>0 && block.rows[first-1].depth>=selected.depth &&
               (block.rows[first-1].depth>selected.depth || [block.rows[first-1].style isEqual:selected.style])) first--;
        while (last+1<block.rows.count && block.rows[last+1].depth>=selected.depth &&
               (block.rows[last+1].depth>selected.depth || [block.rows[last+1].style isEqual:selected.style])) last++;
    }
    for (NSUInteger i=first;i<=last;i++) {
        BLListLine *line = block.rows[i];
        if ((i<block.first || i>block.last) && line.depth != selected.depth) continue;
        if (ordered(line.style) != ordered(style)) line.start = line.legacy = 0;
        line.style = style;
    }
    [block commit:!style ? @"Remove List" : ordered(style) ? @"Numbered List" : isBox(style) ? @"Checklist" : @"Bulleted List"];
}

- (void)toggleList:(BOOL)numbered {
    BOOL remove = numbered ? self.inNumberedList : self.inBulletedList;
    [self applyListStyle:remove ? nil : numbered ? @"decimal" : @"disc"];
}

- (void)toggleChecklist:(BOOL)mark {
    if (!mark) { [self applyListStyle:isBox(self.listStyle) ? nil : @"box"]; return; }
    if (!self.editable || !isBox(self.listStyle)) return;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    BOOL done = [self.listStyle isEqual:@"done"];
    for (NSUInteger i=block.first;i<=block.last;i++)
        if (isBox(block.rows[i].style)) block.rows[i].style = done ? @"box" : @"done";
    [block commit:done ? @"Uncheck Item" : @"Check Item"];
}

- (void)numberListFrom:(NSUInteger)start {
    if (!self.editable || !self.inNumberedList || start>99999999) return;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    BLListLine *line = block.rows[block.first];
    line.start = start;
    line.legacy = 0;
    // Continue across intervening ordinary paragraphs as well as a restart
    // inside a list. Adjacent siblings remain linked by their level counter.
    if (!start && !block.first) {
        NSUInteger at = block.region.location;
        while (at) {
            at = [self.string paragraphRangeForRange:NSMakeRange(at-1,0)].location;
            NSDictionary *previous = listMetadata(self.textStorage,at);
            if ([previous[@"depth"] integerValue] == line.depth && ordered(previous[@"style"])) {
                line.start = 1+[(previous[@"ordinal"] ?: previous[@"legacy"]) unsignedIntegerValue];
                break;
            }
        }
    }
    [block commit:start ? @"Restart Numbering" : @"Continue Numbering"];
}

- (BOOL)startListAtSpace {
    NSRange selection = self.selectedRange;
    if (selection.length) return NO;
    NSRange paragraph = self.paragraphRange;
    NSUInteger length = selection.location-paragraph.location;
    if (!length || length>28 || listMetadata(self.textStorage,paragraph.location)) return NO;
    NSString *before = [self.string substringWithRange:NSMakeRange(paragraph.location,length)];
    NSUInteger trim = 0, spaces = 0;
    while (trim < length) {
        unichar ch = [before characterAtIndex:trim];
        if (ch != '\t' && ch != ' ') break;
        spaces += ch=='\t' ? 2 : 1;
        trim++;
    }
    NSString *token = [before substringFromIndex:trim];
    NSString *style = @{@"*":@"disc",@"+":@"disc",@"•":@"disc",@"-":@"disc",@"–":@"dash",
                        @"[]":@"box",@"[ ]":@"box",@"[x]":@"done",@"[X]":@"done",
                        @"a.":@"alpha",@"A.":@"Alpha",@"i.":@"roman",@"I.":@"Roman"}[token];
    NSUInteger number = 0;
    if (!style && token.length>=2 && token.length<=5 && ([token hasSuffix:@"."] || [token hasSuffix:@")"])) {
        number = token.integerValue;
        if (number && [[NSString stringWithFormat:@"%lu",(unsigned long)number]
            isEqual:[token substringToIndex:token.length-1]]) style = [token hasSuffix:@"."] ? @"decimal" : @"decimalParen";
    }
    if (!style) return NO;
    // Store the literal token, including its trigger space, before applying
    // the marker. A single Undo now returns the exact characters typed.
    [super insertText:@" " replacementRange:selection];
    if (self.selectedRange.location!=selection.location+1) return YES;
    [self separateConversion];
    selection=self.selectedRange;
    length++;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:selection];
    BLListLine *line = block.rows[block.first];
    line.style = style;
    line.depth = MIN(BLLevels-1,spaces/2);
    line.start = number > 1 ? number : 0;
    line.legacy=0;
    // Legacy numeric and bullet markers may already have been consumed.
    length=MIN(line.body.length,length-MIN(length,line.prefixLength));
    line.body = [line.body attributedSubstringFromRange:NSMakeRange(length,line.body.length-length)];
    block.anchor = block.extent = 0;
    [block commit:@"Start List"];
    return YES;
}

- (BOOL)changeListDepth:(NSInteger)change {
    if (!self.editable || !self.listStyle) return NO;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    NSUInteger last = block.last;
    // A parent carries its unselected descendants when promoted or demoted.
    while (last+1 < block.rows.count && block.rows[last+1].style &&
           block.rows[last+1].depth > block.rows[block.last].depth) last++;
    if (change>0) for (NSUInteger i=block.first;i<=last;i++) if (block.rows[i].depth == BLLevels-1) return YES;
    for (NSUInteger i=block.first;i<=last;i++) {
        BLListLine *line = block.rows[i];
        if (!line.style) continue;
        if (line.depth == 0 && change<0) { line.style = nil; continue; }
        line.depth += change;
        line.start = line.legacy = 0;
        NSString *style = levelStyle(line.style,line.depth);
        // Return to the parent's numbering scheme, or match an existing
        // sibling when nesting under a custom bullet or numbering scheme.
        for (NSInteger j=(NSInteger)i-1;j>=0;j--) {
            BLListLine *previous = block.rows[j];
            if (!previous.style || previous.depth < line.depth) break;
            if (previous.depth > line.depth) continue;
            if (!isBox(line.style) && !isBox(previous.style)) style = previous.style;
            break;
        }
        line.style = style;
    }
    [block commit:change>0 ? @"Indent List" : @"Outdent List"];
    return YES;
}

- (NSTextTableBlock *)tableCellAt:(NSUInteger)index {
    if (index >= self.string.length) return nil;
    NSParagraphStyle *p = [self.textStorage attribute:NSParagraphStyleAttributeName atIndex:index effectiveRange:NULL];
    id block = p.textBlocks.lastObject;
    return [block isKindOfClass:NSTextTableBlock.class] ? block : nil;
}

- (BOOL)stepAcrossTable:(BOOL)backwards {
    if (!self.editable || self.hasMarkedText) return NO;
    NSUInteger index = self.selectedRange.location;
    NSTextTableBlock *cell = [self tableCellAt:index];
    if (!cell) return NO;
    NSRange current = [self.textStorage rangeOfTextBlock:cell atIndex:index];
    if (current.location == NSNotFound || !current.length || (backwards && !current.location)) return YES;
    index = backwards ? current.location-1 : NSMaxRange(current);
    NSTextTableBlock *adjacent = [self tableCellAt:index];
    if (adjacent.table != cell.table) {
        if (!backwards && self.appendTableRow) self.appendTableRow();
        return YES;
    }
    NSRange target = [self.textStorage rangeOfTextBlock:adjacent atIndex:index];
    if (target.location == NSNotFound || !target.length) return YES;
    // Select the cell contents so the next keystroke can replace them.
    // Keep the terminating paragraph break and the block it carries intact.
    if ([self.string characterAtIndex:NSMaxRange(target)-1] == '\n') target.length--;
    self.selectedRange = target;
    if (!target.length) self.typingAttributes = [self.textStorage attributesAtIndex:target.location effectiveRange:NULL];
    [self scrollRangeToVisible:target];
    return YES;
}

- (void)insertTab:(id)sender {
    if (![self stepField:NO] && ![self changeListDepth:1] && ![self stepAcrossTable:NO]) [super insertTab:sender];
}
- (void)insertBacktab:(id)sender {
    if (![self stepField:YES] && ![self changeListDepth:-1] && ![self stepAcrossTable:YES]) [super insertBacktab:sender];
}

- (void)insertNewline:(id)sender {
    if (!self.editable || !self.listStyle || self.hasMarkedText) {
        NSParagraphStyle *style = self.currentAttributes[NSParagraphStyleAttributeName];
        [super insertNewline:sender];
        if (style.headerLevel > 0) [self applyFollowingStyle:style.headerLevel];
        return;
    }
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:self.selectedRange];
    BLListLine *line = block.rows[block.first];
    if (!self.selectedRange.length &&
        ![line.body.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length) {
        [self changeListDepth:-1];
        return;
    }
    BLListLine *last = block.rows[block.last];
    BLListLine *next = [BLListLine new];
    next.style = isBox(line.style) ? @"box" : line.style;
    next.depth = line.depth;
    next.wasList = line.wasList;
    next.attributes = line.attributes;
    next.originalFirst = line.originalFirst;
    next.originalHead = line.originalHead;
    next.ending = last.ending;
    NSUInteger offset = MIN(block.extent,last.body.length);
    next.body = [last.body attributedSubstringFromRange:NSMakeRange(offset,last.body.length-offset)];
    line.body = [line.body attributedSubstringFromRange:NSMakeRange(0,block.anchor)];
    line.ending = [[NSAttributedString alloc] initWithString:@"\n" attributes:line.cleanAttributes];
    [block.rows replaceObjectsInRange:NSMakeRange(block.first+1,block.last-block.first) withObjectsFromArray:@[next]];
    block.first++;
    block.last = block.first;
    block.anchor = block.extent = 0;
    [block commit:@"Continue List"];
}

- (void)insertLineBreak:(id)sender {
    if (self.editable && self.listStyle) [self insertText:@"\u2028" replacementRange:self.selectedRange];
    else [super insertLineBreak:sender];
}

- (BOOL)deleteInList:(BOOL)forward {
    if (!self.editable || self.hasMarkedText) return NO;
    NSRange range = self.selectedRange;
    NSRange paragraph = self.paragraphRange;
    NSUInteger markerLength = [listMetadata(self.textStorage,paragraph.location)[@"marker"] length];
    if (!range.length && markerLength && !forward && range.location <= paragraph.location+markerLength)
        return [self changeListDepth:-1];
    if (!range.length && forward && range.location < self.string.length &&
        [self.string characterAtIndex:range.location]=='\n' && listMetadata(self.textStorage,range.location+1)) {
        range.length = 1+[listMetadata(self.textStorage,range.location+1)[@"marker"] length];
        paragraph = [self.string paragraphRangeForRange:range];
    }
    if (!range.length || (!markerLength && !listMetadata(self.textStorage,
        [self.string paragraphRangeForRange:NSMakeRange(NSMaxRange(range)-1,0)].location))) return NO;
    if (range.location >= paragraph.location+markerLength &&
        [self.string paragraphRangeForRange:NSMakeRange(range.location,0)].length == paragraph.length &&
        NSMaxRange(range) < NSMaxRange(paragraph)) return NO;
    if (range.location == paragraph.location && range.length == self.string.length) return NO;
    BLListBlock *block = [[BLListBlock alloc] initWithView:self selection:range];
    BLListLine *first = block.rows[block.first];
    BLListLine *last = block.rows[block.last];
    if (NSMaxRange(range)==NSMaxRange(paragraph) && last.ending.length && range.location==paragraph.location && block.last+1<block.rows.count) {
        [block.rows removeObjectsInRange:NSMakeRange(block.first,block.last-block.first+1)];
        block.anchor = 0;
    } else {
        NSMutableAttributedString *merged = [[first.body attributedSubstringFromRange:NSMakeRange(0,block.anchor)] mutableCopy];
        NSUInteger offset = MIN(block.extent,last.body.length);
        [merged appendAttributedString:[last.body attributedSubstringFromRange:NSMakeRange(offset,last.body.length-offset)]];
        first.body = merged;
        first.ending = last.ending;
        [block.rows removeObjectsInRange:NSMakeRange(block.first+1,block.last-block.first)];
        if (range.location == paragraph.location) first.style = nil;
    }
    block.last = block.first;
    block.extent = block.anchor;
    [block commit:@"Delete List Text"];
    return YES;
}

- (void)deleteForward:(id)sender {
    if (![self deleteInList:YES]) [super deleteForward:sender];
}
- (void)delete:(id)sender {
    if (![self deleteInList:YES]) [super delete:sender];
}

// Arrow keys cross a marker as one unit. A click at its leading edge places
// the insertion point at the beginning of the item, never inside a number.
- (void)skipMarker {
    if (self.selectedRange.length || self.hasMarkedText) return;
    NSUInteger length = [self.listAtCaret[@"marker"] length];
    if (!length) return;
    NSUInteger body = self.paragraphRange.location+length;
    if (self.selectedRange.location<body) self.selectedRange = NSMakeRange(body,0);
}
- (void)moveLeft:(id)sender {
    NSUInteger length = [self.listAtCaret[@"marker"] length];
    if (!self.selectedRange.length && length && self.selectedRange.location<=self.paragraphRange.location+length) {
        NSUInteger start = self.paragraphRange.location;
        self.selectedRange = NSMakeRange(start ? start-1 : length,0);
        [self scrollRangeToVisible:self.selectedRange];
    } else [super moveLeft:sender];
}
- (void)moveRight:(id)sender { [super moveRight:sender]; [self skipMarker]; }
- (void)moveUp:(id)sender { [super moveUp:sender]; [self skipMarker]; }
- (void)moveDown:(id)sender { [super moveDown:sender]; [self skipMarker]; }
- (void)moveToBeginningOfLine:(id)sender { [super moveToBeginningOfLine:sender]; [self skipMarker]; }
- (void)moveToBeginningOfParagraph:(id)sender { [super moveToBeginningOfParagraph:sender]; [self skipMarker]; }
- (void)moveToLeftEndOfLine:(id)sender { [super moveToLeftEndOfLine:sender]; [self skipMarker]; }

#pragma mark - Links

- (NSRange)linkRange {
    NSRange range = self.selectedRange;
    if (range.length || !self.string.length) return range;
    NSUInteger index = MIN(range.location, self.string.length - 1);
    NSRange linkRange;
    if ([self.textStorage attribute:NSLinkAttributeName atIndex:index effectiveRange:&linkRange]) return linkRange;
    return range;
}

- (void)editLink:(id)sender {
    (void)sender;
    if (!self.editable || self.window.attachedSheet) return;
    NSRange range = self.linkRange;
    id current = range.length ? [self.textStorage attribute:NSLinkAttributeName atIndex:range.location effectiveRange:NULL] : nil;
    BLTextPrompt(self.window, current ? @"Edit Link" : @"Insert Link", @"Enter a web address or mailto link.",
                 [current description] ?: @"", ^(NSString *value) {
        NSString *trimmed = [value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!trimmed.length) {
            [self removeLink:nil];
            return;
        }
        NSURL *link = [NSURL URLWithString:trimmed];
        if (!link.scheme.length) link = [NSURL URLWithString:[@"https://" stringByAppendingString:trimmed]];
        if (!link || ![@[@"http", @"https", @"mailto"] containsObject:link.scheme.lowercaseString]) {
            NSBeep();
            return;
        }
        if (range.length) {
            [self transformRange:range name:@"Link" transform:^(NSMutableDictionary *attrs) {
                attrs[NSLinkAttributeName] = link;
            }];
        } else {
            NSDictionary *typing = self.typingAttributes;
            NSMutableDictionary *attrs = [typing mutableCopy];
            attrs[NSLinkAttributeName] = link;
            NSAttributedString *string = [[NSAttributedString alloc] initWithString:trimmed attributes:attrs];
            [self replaceRange:range with:string name:@"Link"];
            self.typingAttributes = typing;
        }
    });
}

- (void)removeLink:(id)sender {
    (void)sender;
    [self transformRange:self.linkRange name:@"Remove Link" transform:^(NSMutableDictionary *attrs) {
        [attrs removeObjectForKey:NSLinkAttributeName];
    }];
}

#pragma mark - Inline images

- (void)chooseImage:(id)sender {
    (void)sender;
    if (!self.editable || self.window.attachedSheet) return;
    NSOpenPanel *panel = NSOpenPanel.openPanel;
    panel.allowedContentTypes = @[UTTypeImage];
    panel.canChooseDirectories = NO;
    panel.prompt = @"Insert";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK) return;
        if (![self insertImageFile:panel.URL]) {
            BLMessage(self.window,@"Couldn’t insert this image",@"Choose a readable image file.");
        }
    }];
}

- (BOOL)insertImageFile:(NSURL *)url {
    if (!self.editable || !url.isFileURL) return NO;
    NSData *bytes = [NSData dataWithContentsOfURL:url];
    if (!bytes.length) return NO;
    // Keep a compressed photo compressed. Transcoding a camera JPEG to a
    // full-size PNG would make subsequent journal saves much more expensive.
    UTType *type = [UTType typeWithFilenameExtension:url.pathExtension];
    BOOL keep=[type conformsToType:UTTypeJPEG] || [type conformsToType:UTTypePNG];
    NSUInteger at=self.selectedRange.location;
    [self.undoManager beginUndoGrouping];
    BOOL done=keep ? [self insertImageData:bytes extension:type.preferredFilenameExtension] :
        [self insertImage:[[NSImage alloc] initWithData:bytes]];
    if (done) [self transformRange:NSMakeRange(at,1) name:@"Insert Image" transform:^(NSMutableDictionary *attrs){
        attrs[@"BLImageFile"]=url.lastPathComponent;
        if (!keep) attrs[@"BLImageOriginal"]=[bytes base64EncodedStringWithOptions:0];
    }];
    [self.undoManager endUndoGrouping];
    return done;
}

- (BOOL)insertImage:(NSImage *)image {
    NSSize size=image.size;
    if (!self.editable || !image.isValid || !isfinite(size.width) || !isfinite(size.height) || size.width<=0 || size.height<=0) return NO;
    CGImageRef pixels = [image CGImageForProposedRect:NULL context:nil hints:nil];
    if (!pixels) return NO;
    NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithCGImage:pixels];
    // Keep all the backing pixels without letting a Retina representation
    // determine how wide the image is on the printed page.
    bitmap.size=size;
    NSData *data = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [self insertImageData:data extension:@"png" width:MAX(1,lround(MIN(620,size.width))) equation:nil];
}

- (BOOL)insertImageData:(NSData *)data extension:(NSString *)extension {
    return [self insertImageData:data extension:extension width:0 equation:nil];
}

- (BOOL)insertEquation:(NSData *)pdf source:(NSString *)source {
    return [self insertImageData:pdf extension:@"pdf" width:0 equation:source];
}

- (BOOL)insertImageData:(NSData *)data extension:(NSString *)extension width:(NSInteger)width equation:(NSString *)source {
    if (!self.editable || !data.length) return NO;
    NSTextAttachment *attachment = imageAttachment(data, extension, width);
    if (![attachment.attachmentCell isKindOfClass:BLImageCell.class]) return NO;
    NSMutableAttributedString *picture = [[NSAttributedString attributedStringWithAttachment:attachment] mutableCopy];
    NSMutableDictionary *typing = [self.typingAttributes mutableCopy];
    [typing removeObjectForKey:NSAttachmentAttributeName];
    [typing removeObjectForKey:NSLinkAttributeName];
    [typing removeObjectsForKeys:@[@"BLEquation",@"BLImageDescription",@"BLImageDecorative",@"BLImageOriginal",@"BLImageAngle",@"BLImageTurnBase",@"BLImageOriginalWidth",@"BLImageWrap",@"BLWrapBoundary",@"BLImageGap",@"BLPDFSource",@"BLPDFPage",@"BLImageFile",@"BLImageLink",@"BLImageFamily",@"BLDrawing",@"BLDrawingBase"]];
    [picture addAttributes:typing range:NSMakeRange(0, picture.length)];
    if (source) {
        [picture addAttribute:@"BLEquation" value:source range:NSMakeRange(0,picture.length)];
        BLImageCell *cell = (BLImageCell *)attachment.attachmentCell;
        if ([cell isKindOfClass:BLImageCell.class]) {
            NSInteger width = self.currentAttributes[@"BLEquation"] && self.hasSelectedImage ?
                (NSInteger)NSWidth(self.selectedImageRect) : (NSInteger)round(cell.image.size.width*1.4);
            if (width >= 32) {
                NSTextAttachment *scaled = imageAttachment(data,extension,MIN(2000,width));
                [picture addAttribute:NSAttachmentAttributeName value:scaled range:NSMakeRange(0,picture.length)];
            }
        }
    }
    BOOL inserted = [self replaceRange:self.selectedRange with:picture name:source ? @"Equation" : @"Insert Image"];
    self.typingAttributes = typing;
    return inserted;
}

- (BOOL)hasSelectedImage {
    NSRange range = self.selectedRange;
    if (range.length!=1 || range.location>=self.string.length) return NO;
    NSTextAttachment *attachment=[self.textStorage attribute:NSAttachmentAttributeName atIndex:range.location effectiveRange:NULL];
    return [attachment.attachmentCell isKindOfClass:BLImageCell.class];
}

- (void)selectImageAtIndex:(NSUInteger)index {
    if (index < self.string.length && [self.textStorage attribute:NSAttachmentAttributeName atIndex:index effectiveRange:NULL]) {
        self.selectedRange = NSMakeRange(index, 1);
        [self refreshPictureBar];
    }
}

- (void)resizeImage:(NSMenuItem *)sender { [self setImageWidth:sender.tag]; }

- (void)customImageWidth:(id)sender {
    (void)sender;
    if (!self.hasSelectedImage || !self.editable) return;
    BLTextPrompt(self.window, @"Image width", @"Width in points (32–2,000). The aspect ratio is preserved.",
        [NSString stringWithFormat:@"%.0f",NSWidth(self.selectedImageRect)], ^(NSString *value) {
            if (value.integerValue >= 32 && value.integerValue <= 2000) [self setImageWidth:value.integerValue];
            else NSBeep();
        });
}

- (void)setImageWidth:(NSInteger)width {
    if (width != 0 && (width < 32 || width > 2000)) return;
    if (!self.hasSelectedImage || !self.editable) return;
    NSRange range = self.selectedRange;
    NSTextAttachment *original = [self.textStorage attribute:NSAttachmentAttributeName atIndex:range.location effectiveRange:NULL];
    NSFileWrapper *file = original.fileWrapper;
    if (!file.isRegularFile) return;
    NSTextAttachment *attachment = imageAttachment(file.regularFileContents, file.preferredFilename.pathExtension, width);
    [self transformRange:range name:@"Resize Image" transform:^(NSMutableDictionary *attrs) {
        attrs[NSAttachmentAttributeName] = attachment;
    }];
}

- (NSMenu *)imageMenu {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Image Size"];
    NSArray *widths = @[@180, @340, @620, @0];
    NSArray *labels = @[@"Small", @"Medium", @"Large", @"Original (Fit to Page)"];
    NSTextAttachment *attachment = [self.textStorage attribute:NSAttachmentAttributeName atIndex:self.selectedRange.location effectiveRange:NULL];
    BLImageCell *cell = (BLImageCell *)attachment.attachmentCell;
    for (NSUInteger i = 0; i < widths.count; i++) {
        NSMenuItem *item = [menu addItemWithTitle:labels[i] action:@selector(resizeImage:) keyEquivalent:@""];
        item.target = self;
        item.tag = [widths[i] integerValue];
        if ([cell isKindOfClass:BLImageCell.class] && cell.preferredWidth == item.tag) item.state = NSControlStateValueOn;
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Custom Width…" action:@selector(customImageWidth:) keyEquivalent:@""].target = self;
    [self addImageCommands:menu];
    return menu;
}

- (NSArray<NSPasteboardType> *)acceptableDragTypes {
    return [super.acceptableDragTypes arrayByAddingObjectsFromArray:@[NSPasteboardTypeFileURL, NSPasteboardTypePNG]];
}

- (NSURL *)imageFileOnPasteboard:(NSPasteboard *)pasteboard {
    if (![pasteboard.types containsObject:NSPasteboardTypeFileURL]) return nil;
    NSDictionary *options = @{NSPasteboardURLReadingFileURLsOnlyKey:@YES,
        NSPasteboardURLReadingContentsConformToTypesKey:@[UTTypeImage.identifier]};
    return [pasteboard readObjectsForClasses:@[NSURL.class] options:options].firstObject;
}

- (NSDragOperation)dragOperationForDraggingInfo:(id<NSDraggingInfo>)info type:(NSPasteboardType)type {
    NSDragOperation operation = [super dragOperationForDraggingInfo:info type:type];
    if (self.editable && info.draggingSource != self && [self imageFileOnPasteboard:info.draggingPasteboard]) {
        return NSDragOperationCopy;
    }
    if (self.editable && info.draggingSource==self && (NSEvent.modifierFlags & NSEventModifierFlagOption) &&
        (info.draggingSourceOperationMask & NSDragOperationCopy)) return NSDragOperationCopy;
    return operation;
}

- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
    NSDragOperation operation=[super draggingUpdated:info];
    BOOL contrast=[NSUserDefaults.standardUserDefaults boolForKey:@"BLDropContrast"];
    BOOL copy=info.draggingSource==self && (NSEvent.modifierFlags & NSEventModifierFlagOption) && (info.draggingSourceOperationMask & NSDragOperationCopy);
    if (self.editable && operation && (contrast || copy)) {
        NSPoint point=[self convertPoint:info.draggingLocation fromView:nil];
        NSUInteger index=[self characterIndexForInsertionAtPoint:point];
        if (index<=self.string.length) {
            NSRect line=[self firstRectForCharacterRange:NSMakeRange(index,0) actualRange:NULL];
            line=[self convertRect:[self.window convertRectFromScreen:line] fromView:nil];
            if (!self.dropGuide) {
                self.dropGuide=[BLGuideOverlay new]; self.dropGuide.wantsLayer=YES;
                self.dropGuide.layer.backgroundColor=[BLAccent() colorWithAlphaComponent:0.12].CGColor;
                self.dropGuide.layer.cornerRadius=3;
                [self.dropGuide setAccessibilityElement:NO];
                [self addSubview:self.dropGuide];
            }
            self.dropGuide.frame=NSMakeRect(self.textContainerOrigin.x,line.origin.y,self.textContainer.size.width,NSHeight(line));
            if (contrast) {
                self.dropGuide.frame=NSMakeRect(NSMinX(line)-3,NSMinY(line)-3,6,MAX(20,NSHeight(line)+6));
                self.dropGuide.layer.backgroundColor=BLRGB(0x1021C0).CGColor;
                self.dropGuide.layer.borderColor=NSColor.whiteColor.CGColor;
                self.dropGuide.layer.borderWidth=1;
            }
            return copy ? NSDragOperationCopy : operation;
        }
    }
    [self.dropGuide removeFromSuperview]; self.dropGuide=nil;
    return operation;
}
- (void)draggingExited:(id<NSDraggingInfo>)info {
    [self.dropGuide removeFromSuperview]; self.dropGuide=nil;
    [super draggingExited:info];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    [self.dropGuide removeFromSuperview]; self.dropGuide=nil;
    NSURL *file = [self imageFileOnPasteboard:info.draggingPasteboard];
    if (self.editable && file && info.draggingSource != self) {
        NSPoint point = [self convertPoint:info.draggingLocation fromView:nil];
        self.selectedRange = NSMakeRange([self characterIndexForInsertionAtPoint:point], 0);
        BOOL inserted = [self insertImageFile:file];
        [self cleanUpAfterDragOperation];
        return inserted;
    }
    return [super performDragOperation:info];
}

// AppKit inspects attachments while unpacking RTFD. Let it read a tiny
// stand-in only while parsing the RTF, then restore every original wrapper
// before the first text edit. Never publish a substitute to the Undo stack.
- (NSAttributedString *)stagedRichPaste:(NSData *)bytes {
    if (bytes.length<4 || memcmp(bytes.bytes,"rtfd",4)) return nil;
    @try {
        NSFileWrapper *package=[[NSFileWrapper alloc] initWithSerializedRepresentation:bytes];
        if (!package.isDirectory || !package.fileWrappers[@"TXT.rtf"].isRegularFile) return nil;
        NSMutableDictionary *files=package.fileWrappers.mutableCopy,*originals=[NSMutableDictionary dictionary];
        for (NSString *path in package.fileWrappers) {
            NSFileWrapper *file=files[path];
            if (!file.isRegularFile || ![@[@"png",@"tif",@"tiff",@"jpg",@"jpeg",@"heic",@"webp",@"gif",@"bmp"] containsObject:path.pathExtension.lowercaseString]) continue;
            NSFileWrapper *stub=[[NSFileWrapper alloc] initRegularFileWithContents:[[NSData alloc] initWithBase64EncodedString:
                @"iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=" options:0]];
            stub.preferredFilename=path;
            originals[path]=file; files[path]=stub;
        }
        if (!originals.count) return nil;
        NSFileWrapper *small=[[NSFileWrapper alloc] initDirectoryWithFileWrappers:files];
        NSMutableAttributedString *text=[[NSMutableAttributedString alloc] initWithRTFDFileWrapper:small documentAttributes:NULL];
        if (!text) return nil;
        NSMutableSet *restored=[NSMutableSet set];
        [text enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,text.length) options:0
            usingBlock:^(NSTextAttachment *a,NSRange run,BOOL *stop){
            (void)stop; if (!a) return;
            NSString *name=a.fileWrapper.preferredFilename ?: a.fileWrapper.filename;
            if (name && originals[name]) {
                a=[[NSTextAttachment alloc] initWithFileWrapper:originals[name]];
                [text addAttribute:NSAttachmentAttributeName value:a range:run];
                [restored addObject:name];
            }
            prepareAttachment(a);
        }];
        if (restored.count!=originals.count) return nil;
        BLRestoreComments(text,package);
        return text;
    } @catch (NSException *exception) { (void)exception; return nil; }
}
- (BOOL)readSelectionFromPasteboard:(NSPasteboard *)pasteboard type:(NSPasteboardType)type {
    if (!self.editable) return NO;
    if ([self.publicationOptions[@"protected"] boolValue]) {
        NSString *text=[pasteboard stringForType:NSPasteboardTypeString];
        if (![self permitsEdit:self.selectedRange text:text]) return NO;
        [self insertText:text replacementRange:self.selectedRange]; return YES;
    }
    NSURL *file = [self imageFileOnPasteboard:pasteboard];
    if (file) return [self insertImageFile:file];
    if ([type isEqualToString:NSPasteboardTypePNG] || [type isEqualToString:NSPasteboardTypeTIFF]) {
        NSData *bytes=[pasteboard dataForType:type];
        if (bytes.length) return [self insertImageData:bytes extension:[type isEqualToString:NSPasteboardTypePNG] ? @"png" : @"tiff"];
        return [self insertImage:[[NSImage alloc] initWithPasteboard:pasteboard]];
    }
    NSUInteger position=self.selectedRange.location;
    NSUInteger base=self.string.length-self.selectedRange.length;
    NSDictionary *destination=self.currentAttributes;
    BOOL rich=[type isEqualToString:NSPasteboardTypeRTFD];
    NSAttributedString *prepared=rich ? [self stagedRichPaste:[pasteboard dataForType:type]] : nil;
    BOOL changed = prepared ? [self replaceRange:self.selectedRange with:prepared name:@"Paste"] :
        [super readSelectionFromPasteboard:pasteboard type:type];
    if (changed && rich && !prepared) {
        [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, self.string.length)
                                      options:0 usingBlock:^(NSTextAttachment *attachment, NSRange range, BOOL *stop) {
            (void)range; (void)stop;
            prepareAttachment(attachment);
        }];
        [self.layoutManager invalidateLayoutForCharacterRange:NSMakeRange(0, self.string.length) actualCharacterRange:NULL];
    }
    if (changed && ([type isEqual:NSPasteboardTypeRTF] || [type isEqual:NSPasteboardTypeRTFD] || [type isEqual:NSPasteboardTypeHTML]) &&
        self.string.length>base && position<=base)
        [self offerPasteChoices:NSMakeRange(position,self.string.length-base) attributes:destination];
    return changed;
}
#pragma mark - Editing shortcuts

- (void)copyStyle:(id)sender {
    (void)sender;
    NSMutableDictionary *attributes = [self.currentAttributes mutableCopy];
    [attributes removeObjectForKey:NSAttachmentAttributeName];
    [attributes removeObjectForKey:NSLinkAttributeName];
    [attributes removeObjectForKey:NSToolTipAttributeName];
    [attributes removeObjectForKey:@"BLBookmark"];
    [attributes removeObjectForKey:@"BLEquation"];
    [attributes removeObjectForKey:fieldKey];
    NSMutableParagraphStyle *paragraph = [attributes[NSParagraphStyleAttributeName] mutableCopy];
    if (paragraph) { paragraph.textBlocks = @[]; attributes[NSParagraphStyleAttributeName] = paragraph; }
    self.copiedStyle = attributes;
}

- (void)pasteStyle:(id)sender {
    (void)sender;
    if (!self.copiedStyle) { NSBeep(); return; }
    [self transformRange:self.selectedRange name:@"Paste Formatting" transform:^(NSMutableDictionary *attrs) {
        if (attrs[NSAttachmentAttributeName]) return;
        id link = attrs[NSLinkAttributeName];
        id comment = attrs[NSToolTipAttributeName], bookmark = attrs[@"BLBookmark"];
        NSArray *blocks = [attrs[NSParagraphStyleAttributeName] textBlocks];
        [attrs setDictionary:self.copiedStyle];
        if (comment) attrs[NSToolTipAttributeName] = comment;
        if (bookmark) attrs[@"BLBookmark"] = bookmark;
        if (blocks.count) {
            NSMutableParagraphStyle *style = [attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [bodyParagraph() mutableCopy];
            style.textBlocks = blocks;
            attrs[NSParagraphStyleAttributeName] = style;
        }
        if (link) attrs[NSLinkAttributeName] = link;
    }];
}

- (void)applyScript:(NSInteger)script {
    BOOL remove = [self.currentAttributes[NSSuperscriptAttributeName] integerValue] == script;
    [self transformRange:self.selectedRange name:script > 0 ? @"Superscript" : @"Subscript" transform:^(NSMutableDictionary *attrs) {
        if (remove) [attrs removeObjectForKey:NSSuperscriptAttributeName];
        else attrs[NSSuperscriptAttributeName] = @(script);
    }];
}

- (void)changeSizeBy:(CGFloat)step {
    [self changeFontRuns:@"Font Size" using:^NSFont *(NSFont *font) {
        return [NSFontManager.sharedFontManager convertFont:font toSize:MAX(1,MIN(512,font.pointSize+step))];
    }];
}

- (void)changeHangingIndent:(CGFloat)step {
    [self updateParagraph:@"Hanging Indent" change:^(NSMutableParagraphStyle *style) {
        style.headIndent = MAX(style.firstLineHeadIndent,MIN(144,style.headIndent+step));
    }];
}

- (void)alternateUnderline:(NSUnderlineStyle)style {
    BOOL remove = [self.currentAttributes[NSUnderlineStyleAttributeName] integerValue] == style;
    [self transformRange:self.selectedRange name:@"Underline" transform:^(NSMutableDictionary *attrs) {
        if (remove) [attrs removeObjectForKey:NSUnderlineStyleAttributeName];
        else attrs[NSUnderlineStyleAttributeName] = @(style);
    }];
}

- (void)toggleSmallCaps {
    [self changeFontRuns:@"Small Caps" using:^NSFont *(NSFont *font) {
        NSFontDescriptor *desc = font.fontDescriptor;
        NSArray *settings = [desc objectForKey:NSFontFeatureSettingsAttribute] ?: @[];
        NSDictionary *caps = @{NSFontFeatureTypeIdentifierKey:@(kLowerCaseType),
                                NSFontFeatureSelectorIdentifierKey:@(kLowerCaseSmallCapsSelector)};
        NSMutableArray *updated = [settings mutableCopy];
        if ([updated containsObject:caps]) [updated removeObject:caps]; else [updated addObject:caps];
        desc = [desc fontDescriptorByAddingAttributes:@{NSFontFeatureSettingsAttribute:updated}];
        return [NSFont fontWithDescriptor:desc size:font.pointSize];
    }];
}

- (void)showCommandsAtSelection:(NSMenu *)commands {
    NSRect screen = [self firstRectForCharacterRange:self.selectedRange actualRange:NULL];
    NSRect local = [self convertRect:[self.window convertRectFromScreen:screen] fromView:nil];
    [BLGlassMenu show:commands at:NSMakePoint(NSMinX(local),NSMaxY(local)+4) inView:self];
}

- (void)pasteSpecial:(id)sender {
    (void)sender;
    NSMenu *options = [NSMenu new];
    [options addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"].target = self;
    NSMenuItem *plain = [options addItemWithTitle:@"Paste and Match Style" action:@selector(pasteAsPlainText:) keyEquivalent:@"v"];
    plain.target = self;
    plain.keyEquivalentModifierMask = NSEventModifierFlagCommand|NSEventModifierFlagShift;
    [self showCommandsAtSelection:options];
}

// Word's Spike collects several cuts without replacing the system clipboard.
- (void)cutToSpike {
    NSRange range = self.selectedRange;
    if (!range.length) return;
    NSAttributedString *selection = [self.textStorage attributedSubstringFromRange:range];
    if (![self replaceRange:range with:[[NSAttributedString alloc] initWithString:@""] name:@"Cut to Spike"]) return;
    if (!self.spike) self.spike = [[NSMutableAttributedString alloc] init];
    if (self.spike.length && ![self.spike.string hasSuffix:@"\n"]) {
        [self.spike appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:self.bodyAttributes]];
    }
    [self.spike appendAttributedString:selection];
}

- (void)goToLine:(id)sender {
    (void)sender;
    BLTextPromptWithAction(self.window,@"Go to line",@"Enter a line number, counting from the start of the document.",
                           @"1",@"Go",^(NSString *value) {
        NSInteger line = value.integerValue;
        if (line < 1) { NSBeep(); return; }
        NSUInteger start = 0;
        for (NSInteger i = 1; i < line && start < self.string.length; i++) {
            start = NSMaxRange([self.string lineRangeForRange:NSMakeRange(start,0)]);
        }
        [self.window makeFirstResponder:self];
        self.selectedRange = NSMakeRange(start,0);
        [self scrollRangeToVisible:self.selectedRange];
    });
}

- (void)extendSelection:(BOOL)shrink {
    if (!self.selectionSteps) self.selectionSteps = [NSMutableArray array];
    if (shrink) {
        if (self.selectionSteps.count) {
            self.selectedRange = self.selectionSteps.lastObject.rangeValue;
            [self.selectionSteps removeLastObject];
        }
        if (!self.selectionSteps.count) self.selectionSteps = nil;
        return;
    }
    if (self.selectionSteps.count >= 5) return;
    [self.selectionSteps addObject:[NSValue valueWithRange:self.selectedRange]];
    NSRange range = self.selectedRange;
    switch (self.selectionSteps.count) {
        case 1: break; // F8 begins extended selection without moving the caret.
        case 2: [self selectWord:nil]; break;
        case 3: {
            NSRange paragraph = [self.string paragraphRangeForRange:range];
            [self.string enumerateSubstringsInRange:paragraph options:NSStringEnumerationBySentences|NSStringEnumerationSubstringNotRequired
                usingBlock:^(NSString *substring, NSRange sentence, NSRange enclosing, BOOL *stop) {
                (void)substring;
                if (NSLocationInRange(range.location,enclosing)) {
                    self.selectedRange = NSUnionRange(range,sentence);
                    *stop = YES;
                }
            }];
            break;
        }
        case 4: self.selectedRange = [self.string paragraphRangeForRange:range]; break;
        default: [self selectAll:nil]; break;
    }
}

- (BOOL)editingShortcut:(NSEvent *)event {
    if (self.hasMarkedText || self.hiddenOrHasHiddenAncestor) return NO;
    NSEventModifierFlags cmd = NSEventModifierFlagCommand, shift = NSEventModifierFlagShift;
    NSEventModifierFlags option = NSEventModifierFlagOption, ctrl = NSEventModifierFlagControl;
    NSEventModifierFlags flags = event.modifierFlags & (cmd|shift|option|ctrl);
    NSString *key = event.charactersIgnoringModifiers.lowercaseString;
    if (!key.length) return NO;
    unichar ch = [key characterAtIndex:0];
    BOOL extend = (flags & shift) != 0;
    if (!flags && ch==27 && (self.cropAttachment || self.dragCell || self.pictureGesture)) {
        [self cancelPictureGesture];
        if (self.cropAttachment) [self endPictureCrop:NO];
        return YES;
    }
    if (!flags && self.cropAttachment && (ch=='\r' || ch==NSEnterCharacter)) {
        [self endPictureCrop:YES]; return YES;
    }
    if (ch == NSF8FunctionKey && !(flags & ~shift)) { [self extendSelection:extend]; return YES; }
    if (self.occurrences && !flags && ch==27) {
        self.occurrences=nil; self.selectedRange=self.selectedRange; return YES;
    }
    if (self.selectionSteps && !(flags & ~shift)) {
        switch (ch) {
            case NSLeftArrowFunctionKey: [self moveLeftAndModifySelection:nil]; return YES;
            case NSRightArrowFunctionKey: [self moveRightAndModifySelection:nil]; return YES;
            case NSUpArrowFunctionKey: [self moveUpAndModifySelection:nil]; return YES;
            case NSDownArrowFunctionKey: [self moveDownAndModifySelection:nil]; return YES;
            default: self.selectionSteps = nil; if (ch == 27) return YES;
        }
    }
    if (!(flags & ~shift) && (ch == NSHomeFunctionKey || ch == NSEndFunctionKey)) {
        if (ch == NSHomeFunctionKey) {
            if (extend) [self moveToBeginningOfLineAndModifySelection:nil]; else [self moveToBeginningOfLine:nil];
        } else {
            if (extend) [self moveToEndOfLineAndModifySelection:nil]; else [self moveToEndOfLine:nil];
        }
        return YES;
    }
    if (flags == shift && ch == NSF10FunctionKey && self.contextCommands) {
        [self showCommandsAtSelection:self.contextCommands(self.selectedRange.location)];
        return YES;
    }
    if ((!flags && ch == NSF5FunctionKey) || (flags == (cmd|option) && ch == 'g')) {
        [self goToLine:nil]; return YES;
    }
    if (!flags && ch == NSF3FunctionKey) { [self copy:nil]; return YES; }
    if ((flags & ~shift) == cmd) {
        SEL motion = NULL;
        switch (ch) {
            case NSUpArrowFunctionKey: motion = extend ? @selector(moveParagraphBackwardAndModifySelection:) : @selector(moveToBeginningOfParagraph:); break;
            case NSDownArrowFunctionKey: motion = extend ? @selector(moveParagraphForwardAndModifySelection:) : @selector(moveToEndOfParagraph:); break;
            case NSHomeFunctionKey: motion = extend ? @selector(moveToBeginningOfDocumentAndModifySelection:) : @selector(moveToBeginningOfDocument:); break;
            case NSEndFunctionKey: motion = extend ? @selector(moveToEndOfDocumentAndModifySelection:) : @selector(moveToEndOfDocument:); break;
            case NSPageUpFunctionKey: motion = extend ? @selector(pageUpAndModifySelection:) : @selector(pageUp:); break;
            case NSPageDownFunctionKey: motion = extend ? @selector(pageDownAndModifySelection:) : @selector(pageDown:); break;
        }
        if (motion) { [self doCommandBySelector:motion]; return YES; }
    }
    if ((flags == cmd || flags == ctrl) && (ch == 'a' || ch == 'c')) {
        if (ch == 'a') [self selectAll:nil]; else [self copy:nil];
        return YES;
    }
    if (!self.editable) return NO;
    NSInteger movement=[NSUserDefaults.standardUserDefaults integerForKey:@"BLMoveParagraphShortcut"];
    NSEventModifierFlags moveFlags=movement==1 ? (cmd|option) : movement==2 ? (ctrl|shift) : (ctrl|option);
    if (movement!=3 && flags==moveFlags && (ch==NSDownArrowFunctionKey || ch==NSUpArrowFunctionKey)) {
        [self moveParagraphs:ch==NSDownArrowFunctionKey]; return YES;
    }
    if ((flags & ~shift)==(cmd|ctrl) && ch=='d') { [self selectOccurrence:extend]; return YES; }
    if (flags==(cmd|option) && ch=='v' && self.lastRichPaste) {
        [self showCommandsAtSelection:self.pasteChoices]; return YES;
    }
    if ((ch=='\t' || ch==NSBackTabCharacter) && !(flags & ~shift)) {
        BOOL back = (flags & shift) || ch==NSBackTabCharacter;
        return [self changeListDepth:back ? -1 : 1] || [self stepAcrossTable:back];
    }
    if ((ch==']' || ch=='[') && flags==cmd && self.listStyle) return [self changeListDepth:ch==']' ? 1 : -1];
    if (!flags && ch == NSF2FunctionKey) { [self cut:nil]; return YES; }
    if (!flags && ch == NSF4FunctionKey) { [self paste:nil]; return YES; }
    if (flags == option && ch == NSF7FunctionKey) { [self checkSpelling:nil]; return YES; }
    if (flags == (cmd|ctrl) && ch == 'v') { [self pasteSpecial:nil]; return YES; }
    if (flags == cmd && ch == NSF3FunctionKey) { [self cutToSpike]; return YES; }
    if (flags == (cmd|shift) && ch == NSF3FunctionKey) {
        if (self.spike.length && [self replaceRange:self.selectedRange with:self.spike name:@"Paste Spike"]) self.spike = nil;
        return YES;
    }
    if (flags == cmd || flags == ctrl) {
        switch (ch) {
            case 'x': [self cut:nil]; return YES;
            case 'v': [self paste:nil]; return YES;
            case 'z': [self.undoManager undo]; return YES;
            case 'y': [self.undoManager redo]; return YES;
            case 'b': [self toggleBold:nil]; return YES;
            case 'i': [self toggleItalic:nil]; return YES;
            case 'u': [self toggleUnderline:nil]; return YES;
            case 'k': [self editLink:nil]; return YES;
            case 'l': [self setParagraphAlignment:NSTextAlignmentLeft]; return YES;
            case 'r': [self setParagraphAlignment:NSTextAlignmentRight]; return YES;
            case 'e': [self setParagraphAlignment:NSTextAlignmentCenter]; return YES;
            case 'j': [self setParagraphAlignment:NSTextAlignmentJustified]; return YES;
            case ']': [self changeSizeBy:1]; return YES;
            case '[': [self changeSizeBy:-1]; return YES;
            case '1': [self setLineSpacingFactor:1]; return YES;
            case '2': [self setLineSpacingFactor:2]; return YES;
            case '5': [self setLineSpacingFactor:1.5]; return YES;
            case 'd': if (self.showFonts) self.showFonts(); return YES;
            case 't': [self changeHangingIndent:24]; return YES;
            case '\r': [self insertText:@"\f" replacementRange:self.selectedRange]; return YES;
        }
    } else if (flags == (cmd|shift) || flags == (ctrl|shift)) {
        switch (ch) {
            case 'z': [self.undoManager redo]; return YES;
            case 'v': [self pasteAsPlainText:nil]; return YES;
            case 'x': [self toggleStrike:nil]; return YES;
            case 'l': case '*': case '8': [self toggleList:NO]; return YES;
            case '&': case '7': [self toggleList:YES]; return YES;
            case '(': case '9': [self toggleChecklist:NO]; return YES;
            case 'n': [self applyStyle:0]; return YES;
            case 'm': [self adjustIndent:flags == (ctrl|shift) ? 24 : -24]; return YES;
            case 't': [self changeHangingIndent:-24]; return YES;
            case 'a': [self uppercaseWord:nil]; return YES;
            case 'k': [self toggleSmallCaps]; return YES;
            case 'd': [self alternateUnderline:NSUnderlineStyleDouble]; return YES;
            case 'w': [self alternateUnderline:NSUnderlineStyleSingle|NSUnderlineByWord]; return YES;
            case '_': case '-': [self applyScript:-1]; return YES;
            case '+': case '=': [self applyScript:1]; return YES;
            case '>': case '.': [self changeSizeBy:2]; return YES;
            case '<': case ',': [self changeSizeBy:-2]; return YES;
        }
    } else if (flags == (cmd|option)) {
        switch (ch) {
            case 'c': [self copyStyle:nil]; return YES;
            case 'v': [self pasteStyle:nil]; return YES;
            case '1': case '2': case '3': [self applyStyle:ch-'0']; return YES;
            case 'l': [self checkSpelling:nil]; return YES;
            case '-': [self insertText:@"\u00AD" replacementRange:self.selectedRange]; return YES;
        }
    } else if (flags == shift && ch == NSF3FunctionKey) {
        NSString *selected = [self.string substringWithRange:self.selectedRange];
        if ([selected isEqualToString:selected.uppercaseString]) [self lowercaseWord:nil];
        else if ([selected isEqualToString:selected.lowercaseString]) [self capitalizeWord:nil];
        else [self uppercaseWord:nil];
        return YES;
    } else if (flags == (option|shift) && (ch == '-' || ch == '_')) {
        [self insertText:@"\u2011" replacementRange:self.selectedRange]; return YES;
    } else if (flags == option && ch == ' ') {
        [self insertText:@"\u00A0" replacementRange:self.selectedRange]; return YES;
    } else if (flags == shift && ch == '\r') {
        [self insertLineBreak:nil]; return YES;
    } else if (!flags && ch == NSF7FunctionKey) {
        [self checkSpelling:nil]; return YES;
    }
    return NO;
}

- (void)keyDown:(NSEvent *)event {
    if ([self editingShortcut:event]) return;
    if (!self.pictureGesture && !self.cropAttachment && !self.dragCell) [super keyDown:event];
}

@end

#import "rulers.inc"
