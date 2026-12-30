#import "publish.h"
#import "binder.h"
#import "appearance.h"
#import "dialogs.h"
#import "manuscriptwriter.h"
#import "glass.h"
#import <PDFKit/PDFKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <zlib.h>

typedef NSArray<NSDictionary *> BLSections;

@interface BLPublication : NSObject
@property (copy) NSString *title;
@property (copy) NSString *format;
@property (copy) BLSections *sections;
@property BOOL headings, notes, submission, a4;
@property (copy) NSString *author, *publisher, *language, *identifier, *pattern;
@property (copy) NSData *cover, *finishedData;
@property (copy) NSArray *navigation;
- (NSData *)dataWithError:(NSError **)error;
@end

static NSString *nonempty(NSString *s) {
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length ? s : nil;
}

static NSString *plain(NSAttributedString *text) {
    return [text.string stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@"[Image]"] ?: @"";
}

static NSString *xml(NSString *s) {
    static NSCharacterSet *illegal;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSMutableCharacterSet *c = [NSMutableCharacterSet characterSetWithRange:NSMakeRange(0,32)];
        [c removeCharactersInString:@"\t\r\n"];
        [c addCharactersInString:@"\uFFFE\uFFFF"];
        illegal = c.copy;
    });
    NSString *clean = [[s componentsSeparatedByCharactersInSet:illegal] componentsJoinedByString:@""];
    return [[[clean stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"]
                      stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"]
                      stringByReplacingOccurrencesOfString:@">" withString:@"&gt;"];
}

static NSString *tex(NSString *s) {
    NSDictionary *escape = @{@"\\":@"\\textbackslash{}",@"{":@"\\{",@"}":@"\\}",@"~":@"\\textasciitilde{}",
        @"#":@"\\#",@"$":@"\\$",@"%":@"\\%",@"&":@"\\&",@"_":@"\\_",@"^":@"\\textasciicircum{}"};
    NSMutableString *output = [NSMutableString string];
    [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationByComposedCharacterSequences
                      usingBlock:^(NSString *c, NSRange r, NSRange enclosing, BOOL *stop) {
        (void)r; (void)enclosing; (void)stop;
        [output appendString:escape[c] ?: c];
    }];
    return output;
}

static NSString *markdown(NSString *s) {
    NSMutableString *out = s.mutableCopy;
    // Escape punctuation that could turn prose into unintended inline markup.
    for (NSString *c in @[@"\\",@"*",@"_",@"[",@"]",@"\x60",@"<",@">",@"#",@"~",@"|"])
        [out replaceOccurrencesOfString:c withString:[@"\\" stringByAppendingString:c] options:0 range:NSMakeRange(0,out.length)];
    return out;
}

static NSFont *bookFont(CGFloat size) {
    return [NSFont fontWithName:@"Times New Roman" size:size] ?: [NSFont systemFontOfSize:size];
}

// Make a separate layout for export. A submission preset never mutates the
// editor, the binder or the rich text stored in the project.
static NSAttributedString *styledText(NSAttributedString *text, BOOL submission) {
    if (!submission || !text.length) return text;
    NSMutableAttributedString *copy = text.mutableCopy;
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.lineHeightMultiple = 2;
    style.firstLineHeadIndent = 36;
    [copy addAttributes:@{NSParagraphStyleAttributeName:style,NSForegroundColorAttributeName:NSColor.blackColor}
                  range:NSMakeRange(0,copy.length)];
    [copy removeAttribute:NSBackgroundColorAttributeName range:NSMakeRange(0,copy.length)];
    NSFontManager *fm = NSFontManager.sharedFontManager;
    [text enumerateAttribute:NSFontAttributeName inRange:NSMakeRange(0,text.length) options:0
                  usingBlock:^(NSFont *font, NSRange range, BOOL *stop) {
        (void)stop;
        NSFontTraitMask traits = font ? [fm traitsOfFont:font] & (NSBoldFontMask|NSItalicFontMask) : 0;
        NSFont *body = bookFont(12);
        [copy addAttribute:NSFontAttributeName value:traits ? [fm convertFont:body toHaveTrait:traits] : body range:range];
    }];
    return copy;
}

static NSAttributedString *paragraph(NSString *text, NSInteger level, BOOL submission) {
    NSMutableParagraphStyle *style = [NSMutableParagraphStyle new];
    style.paragraphSpacingBefore = level ? 14 : 6;
    style.paragraphSpacing = level ? 9 : 4;
    if (level) style.headerLevel = MIN(level,6);
    if (submission && level) style.alignment = NSTextAlignmentCenter;
    CGFloat size = !level ? 10 : submission ? 12 : level == 1 ? 20 : 15;
    return [[NSAttributedString alloc] initWithString:text attributes:@{NSFontAttributeName:bookFont(size),
        NSParagraphStyleAttributeName:style,NSForegroundColorAttributeName:NSColor.blackColor}];
}

static NSImage *embeddedImage(NSTextAttachment *attachment) {
    NSImage *image = attachment.image;
    if (!image && [attachment.attachmentCell isKindOfClass:NSCell.class])
        image = [(NSCell *)attachment.attachmentCell image];
    if (!image && attachment.fileWrapper.isRegularFile)
        image = [[NSImage alloc] initWithData:attachment.fileWrapper.regularFileContents];
    return image.isValid ? image : nil;
}

// Build the outline after pagination so its destinations always reflect
// the chosen export preset, rather than the live editor's dimensions.
static void bookmarkHeadings(CGContextRef context, NSAttributedString *text, NSLayoutManager *layout,NSUInteger offset) {
    NSString *children = (__bridge NSString *)kCGPDFOutlineChildren;
    NSString *title = (__bridge NSString *)kCGPDFOutlineTitle;
    NSString *destination = (__bridge NSString *)kCGPDFOutlineDestination;
    NSMutableDictionary *root = [NSMutableDictionary dictionary];
    NSMutableArray *parents = [NSMutableArray arrayWithObject:root];
    NSMutableArray<NSNumber *> *levels = [NSMutableArray arrayWithObject:@0];
    [text enumerateAttribute:NSParagraphStyleAttributeName inRange:NSMakeRange(0,text.length) options:0
                  usingBlock:^(NSParagraphStyle *p, NSRange range, BOOL *stop) {
        (void)stop;
        if (p.headerLevel <= 0) return;
        NSString *name = [[text.string substringWithRange:range] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!name.length) return;
        NSUInteger glyph = [layout glyphIndexForCharacterAtIndex:range.location];
        NSTextContainer *container = [layout textContainerForGlyphAtIndex:glyph effectiveRange:NULL];
        NSUInteger page = [layout.textContainers indexOfObjectIdenticalTo:container];
        if (page == NSNotFound) return;
        while (levels.lastObject.integerValue >= p.headerLevel) {
            [parents removeLastObject]; [levels removeLastObject];
        }
        NSMutableDictionary *node = [@{title:name,destination:@(page+1+offset)} mutableCopy];
        NSMutableDictionary *parent = parents.lastObject;
        if (!parent[children]) parent[children] = [NSMutableArray array];
        [parent[children] addObject:node];
        [parents addObject:node]; [levels addObject:@(p.headerLevel)];
    }];
    if (root.count) CGPDFContextSetOutline(context,(__bridge CFDictionaryRef)root);
}

// Each text container is one printable area. TextKit moves an entire line to
// the next page instead of drawing one large view and slicing through glyphs.
static NSData *bookPDF(NSAttributedString *text, NSString *title, BOOL a4,NSArray *credits) {
    CGFloat width=a4 ? 595 : 612, height=a4 ? 842 : 792;
    NSTextStorage *storage = [[NSTextStorage alloc] initWithAttributedString:text];
    [text enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,text.length) options:0
                  usingBlock:^(NSTextAttachment *attachment, NSRange range, BOOL *stop) {
        (void)stop;
        if (!attachment) return;
        NSImage *image = [embeddedImage(attachment) copy];
        if (!image) return;
        NSSize size = attachment.attachmentCell.cellSize;
        if (size.width <= 0 || size.height <= 0) size = image.size;
        CGFloat scale = MIN(1,MIN((width-144)/MAX(1,size.width),(height-172)/MAX(1,size.height)));
        image.size = NSMakeSize(size.width*scale,size.height*scale);
        NSTextAttachment *fitted = [NSTextAttachment new];
        fitted.attachmentCell = [[NSTextAttachmentCell alloc] initImageCell:image];
        [storage addAttribute:NSAttachmentAttributeName value:fitted range:range];
    }];
    NSLayoutManager *layout = [NSLayoutManager new];
    [storage addLayoutManager:layout];
    NSMutableData *data = [NSMutableData data];
    CGDataConsumerRef consumer = CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data);
    if (!consumer) return nil;
    CGRect page = CGRectMake(0,0,width,height);
    CGContextRef context = CGPDFContextCreate(consumer,&page,(__bridge CFDictionaryRef)@{(__bridge NSString *)kCGPDFContextTitle:title});
    CGDataConsumerRelease(consumer);
    if (!context) return nil;
    if (credits.count) {
        CGPDFContextBeginPage(context,NULL);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
        NSMutableParagraphStyle *style=[NSMutableParagraphStyle new]; style.alignment=NSTextAlignmentCenter;
        CGFloat y=height*.7;
        for (NSUInteger i=0;i<credits.count;i++) {
            NSDictionary *attrs=@{NSFontAttributeName:bookFont(i ? 14 : 26),NSParagraphStyleAttributeName:style,NSForegroundColorAttributeName:NSColor.blackColor};
            NSSize space=NSMakeSize(width-144,height);
            CGFloat h=ceil([credits[i] boundingRectWithSize:space options:NSStringDrawingUsesLineFragmentOrigin attributes:attrs].size.height)+8;
            y-=h; [credits[i] drawInRect:NSMakeRect(72,y,width-144,h) withAttributes:attrs]; y-=16;
        }
        [NSGraphicsContext restoreGraphicsState]; CGPDFContextEndPage(context);
    }
    NSUInteger count = 0;
    BOOL valid = YES;
    do {
        @autoreleasepool {
            NSTextContainer *container = [[NSTextContainer alloc] initWithSize:NSMakeSize(width-144,height-144)];
            container.lineFragmentPadding = 0;
            [layout addTextContainer:container];
            [layout ensureLayoutForTextContainer:container];
            NSRange glyphs = [layout glyphRangeForTextContainer:container];
            if (NSMaxRange(glyphs) <= count && count < layout.numberOfGlyphs) { valid = NO; break; }
            count = NSMaxRange(glyphs);
            CGPDFContextBeginPage(context,NULL);
            CGContextTranslateCTM(context,72,height-72);
            CGContextScaleCTM(context,1,-1);
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:YES];
            [layout drawBackgroundForGlyphRange:glyphs atPoint:NSZeroPoint];
            [layout drawGlyphsForGlyphRange:glyphs atPoint:NSZeroPoint];
            NSString *pageNumber = [NSString stringWithFormat:@"%lu",(unsigned long)layout.textContainers.count];
            [pageNumber drawAtPoint:NSMakePoint((width-156)/2,height-120) withAttributes:@{NSFontAttributeName:bookFont(10),NSForegroundColorAttributeName:muted()}];
            [NSGraphicsContext restoreGraphicsState];
            CGPDFContextEndPage(context);
        }
    } while (count < layout.numberOfGlyphs);
    if (valid) bookmarkHeadings(context,text,layout,credits.count ? 1 : 0);
    CGPDFContextClose(context);
    CGContextRelease(context);
    return valid ? data : nil;
}

// EPUB requires "mimetype" to be the first entry, with no extra fields,
// BOM, data descriptor or compression. Store the complete book in memory
// for a single atomic write after the save panel is confirmed.
static void word16(NSMutableData *d, uint16_t n) {
    n = CFSwapInt16HostToLittle(n);
    [d appendBytes:&n length:sizeof n];
}
static void word32(NSMutableData *d, uint32_t n) {
    n = CFSwapInt32HostToLittle(n);
    [d appendBytes:&n length:sizeof n];
}
static NSData *epubArchive(NSDictionary<NSString *,NSData *> *resources) {
    if (resources.count >= UINT16_MAX) return nil;
    NSMutableData *zip = [NSMutableData data], *index = [NSMutableData data];
    NSMutableArray *paths = [resources.allKeys mutableCopy];
    [paths removeObject:@"mimetype"];
    [paths sortUsingSelector:@selector(compare:)];
    [paths insertObject:@"mimetype" atIndex:0];
    for (NSString *path in paths) {
        NSData *name = [path dataUsingEncoding:NSUTF8StringEncoding];
        NSData *file = resources[path];
        if (!file || name.length > UINT16_MAX || file.length >= UINT32_MAX || zip.length >= UINT32_MAX) return nil;
        uint32_t offset = (uint32_t)zip.length, size = (uint32_t)file.length;
        uint32_t crc = (uint32_t)crc32(0,file.bytes,size);
        word32(zip,0x04034b50);
        word32(index,0x02014b50); word16(index,20);
        for (NSMutableData *entry in @[zip,index]) {
            word16(entry,20); word16(entry,0); word16(entry,0); // version, flags, stored
            word16(entry,0); word16(entry,33); // 1980-01-01
            word32(entry,crc); word32(entry,size); word32(entry,size);
            word16(entry,(uint16_t)name.length); word16(entry,0);
        }
        word16(index,0); word16(index,0); word16(index,0); word32(index,0); word32(index,offset);
        [index appendData:name]; [zip appendData:name]; [zip appendData:file];
    }
    if (zip.length+index.length >= UINT32_MAX) return nil;
    uint32_t start = (uint32_t)zip.length;
    [zip appendData:index];
    word32(zip,0x06054b50); word16(zip,0); word16(zip,0);
    word16(zip,(uint16_t)paths.count); word16(zip,(uint16_t)paths.count);
    word32(zip,(uint32_t)index.length); word32(zip,start); word16(zip,0);
    return zip;
}


// Preserve the basic inline styling common to Markdown, LaTeX and EPUB.
// Only the ebook embeds raster images. Other text formats use a marker.
static NSString *inlineText(NSAttributedString *source, NSString *format, NSMutableDictionary *images) {
    BOOL html = [format isEqual:@"epub"], latex = [format isEqual:@"tex"];
    NSMutableString *output = [NSMutableString string];
    [source enumerateAttributesInRange:NSMakeRange(0,source.length) options:0
                            usingBlock:^(NSDictionary *attrs, NSRange r, BOOL *stop) {
        (void)stop;
        NSString *s = [source.string substringWithRange:r];
        NSTextAttachment *attachment = attrs[NSAttachmentAttributeName];
        if (attachment && html) {
            NSData *pixels = embeddedImage(attachment).TIFFRepresentation;
            NSBitmapImageRep *bitmap = pixels ? [NSBitmapImageRep imageRepWithData:pixels] : nil;
            NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            if (png) {
                NSString *name = [NSString stringWithFormat:@"image%lu.png",(unsigned long)images.count+1];
                images[name] = png;
                [output appendFormat:@"<img src=\"%@\" alt=\"Illustration\"/>",name];
                return;
            }
        }
        if (attachment) s = @"[Image]";
        NSString *run = html ? xml(s) : latex ? tex(s) : markdown(s);
        NSFont *font = attrs[NSFontAttributeName];
        NSFontTraitMask traits = font ? [NSFontManager.sharedFontManager traitsOfFont:font] : 0;
        if (traits & NSItalicFontMask) run = [NSString stringWithFormat:html ? @"<em>%@</em>" : latex ? @"\\emph{%@}" : @"*%@*",run];
        if (traits & NSBoldFontMask) run = [NSString stringWithFormat:html ? @"<strong>%@</strong>" : latex ? @"\\textbf{%@}" : @"**%@**",run];
        if ([attrs[NSUnderlineStyleAttributeName] integerValue] && (html || latex))
            run = [NSString stringWithFormat:html ? @"<u>%@</u>" : @"\\underline{%@}",run];
        [output appendString:run];
    }];
    return output;
}

static NSData *utf8(NSString *s) { return [s dataUsingEncoding:NSUTF8StringEncoding]; }

static NSString *xhtml(NSString *title, NSString *body, BOOL submission, NSString *language) {
    return [NSString stringWithFormat:@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        @"<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\" xml:lang=\"%@\">"
        @"<head><title>%@</title><style>body {font-family:serif;line-height:%@} img {max-width:100%%;height:auto}"
        @"h1,h2,h3,h4,h5,h6 {font-weight:normal} aside {font-size:0.9em}</style></head><body>%@</body></html>",
        xml(language),xml(title),submission ? @"2" : @"1.4",body];
}

static NSString *scriptElement(NSString *line, BOOL inDialogue, BOOL followedByText) {
    NSString *upper = line.uppercaseString;
    for (NSString *prefix in @[@"INT.",@"EXT.",@"INT./EXT.",@"EXT./INT.",@"I/E."])
        if ([upper hasPrefix:prefix]) return @"Scene Heading";
    if ([upper hasSuffix:@" TO:"] || [upper isEqual:@"FADE OUT."] || [upper isEqual:@"FADE IN:"]) return @"Transition";
    if (inDialogue) return [line hasPrefix:@"("] ? @"Parenthetical" : @"Dialogue";
    if (followedByText && [line isEqual:upper] && ![line.lowercaseString isEqual:upper] && line.length <= 48)
        return @"Character";
    return @"Action";
}

@implementation BLPublication

- (NSAttributedString *)document {
    NSMutableAttributedString *result = [NSMutableAttributedString new];
    for (NSDictionary *part in self.sections) {
        NSString *title = nonempty(part[@"title"]);
        NSAttributedString *text = part[@"text"];
        NSMutableAttributedString *section = [NSMutableAttributedString new];
        if (self.headings && title)
            [section appendAttributedString:paragraph([title stringByAppendingString:@"\n"],MAX(1,[part[@"level"] integerValue]),self.submission)];
        if (text.length) [section appendAttributedString:styledText(text,self.submission)];
        for (NSString *key in self.notes ? @[@"footnotes",@"notes"] : @[@"footnotes"]) {
            if (!nonempty(part[key])) continue;
            NSString *label = [key isEqual:@"notes"] ? @"Notes" : @"Footnotes";
            [section appendAttributedString:paragraph([NSString stringWithFormat:@"\n%@\n%@",label,part[key]],0,NO)];
        }
        if (!section.length) continue;
        if (result.length) [result appendAttributedString:paragraph([result.string hasSuffix:@"\n"] ? @"\n" : @"\n\n",0,NO)];
        [result appendAttributedString:section];
    }
    return result;
}

- (NSData *)plainData {
    BOOL latex = [self.format isEqual:@"tex"], md = [self.format isEqual:@"md"];
    NSMutableArray *blocks = [NSMutableArray array];
    if (latex) [blocks addObject:[NSString stringWithFormat:@"%% !TeX program = xelatex\n\\documentclass[12pt]{article}\n"
        @"\\usepackage[margin=1in]{geometry}\n%@\\begin{document}", self.submission ? @"\\linespread{1.66}\n" : @""]];
    NSUInteger index = 0;
    for (NSDictionary *part in self.sections) {
        index++;
        NSInteger level = MIN(6,MAX(1,[part[@"level"] integerValue]));
        NSString *title = nonempty(part[@"title"]);
        if (title && self.headings) {
            if (latex) {
                NSString *name = @[@"section",@"subsection",@"subsubsection",@"paragraph",@"subparagraph"][(NSUInteger)MIN(level,5)-1];
                [blocks addObject:[NSString stringWithFormat:@"\\%@*{%@}",name,tex(title)]];
            } else if (md) [blocks addObject:[NSString stringWithFormat:@"%@ %@",
                [@"" stringByPaddingToLength:level withString:@"#" startingAtIndex:0],markdown(title)]];
            else [blocks addObject:title];
        }
        NSAttributedString *text = part[@"text"];
        NSString *body = (latex || md) ? inlineText(text,self.format,nil) : plain(text);
        if (latex) body = [[body componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@"\n\n"];
        NSString *footnote = nonempty(part[@"footnotes"]);
        if (footnote && latex) body = [body stringByAppendingFormat:@"\\footnote{%@}",tex(footnote)];
        if (footnote && md) body = [body stringByAppendingFormat:@"[^%lu]",(unsigned long)index];
        if (body.length) [blocks addObject:body];
        if (footnote && !latex) {
            if (md) [blocks addObject:[NSString stringWithFormat:@"[^%lu]: %@",(unsigned long)index,
                [markdown(footnote) stringByReplacingOccurrencesOfString:@"\n" withString:@"\n    "]]];
            else [blocks addObject:[@"Footnotes\n" stringByAppendingString:footnote]];
        }
        NSString *notes = self.notes ? nonempty(part[@"notes"]) : nil;
        if (notes) [blocks addObject:latex ? [NSString stringWithFormat:@"\\paragraph*{Notes} %@",tex(notes)] :
            md ? [@"### Notes\n\n" stringByAppendingString:markdown(notes)] : [@"Notes\n" stringByAppendingString:notes]];
    }
    if (latex) [blocks addObject:@"\\end{document}"];
    return utf8([blocks componentsJoinedByString:@"\n\n"]);
}

- (NSData *)script {
    NSMutableString *out = [NSMutableString stringWithString:@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        @"<FinalDraft DocumentType=\"Script\" Template=\"No\" Version=\"1\"><Content>\n"];
    for (NSDictionary *part in self.sections) {
        NSString *title = self.headings ? nonempty(part[@"title"]) : nil;
        NSMutableArray *notes = [NSMutableArray array];
        if (nonempty(part[@"footnotes"])) [notes addObject:part[@"footnotes"]];
        if (self.notes && nonempty(part[@"notes"])) [notes addObject:part[@"notes"]];
        NSMutableString *annotation = [NSMutableString string];
        for (NSString *note in notes) {
            [annotation appendFormat:@"<ScriptNote Range=\"0,1\" Type=\"General\"><Paragraph Type=\"General\">"
                @"<Text>%@</Text></Paragraph></ScriptNote>",xml(note)];
        }
        NSString *source = [plain(part[@"text"]) stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"];
        NSArray *lines = [source componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet];
        BOOL dialogue = NO;
        if (title) {
            [out appendFormat:@"<Paragraph Type=\"Scene Heading\"><Text>%@</Text>%@</Paragraph>\n",xml(title),annotation];
            [annotation setString:@""];
        }
        for (NSUInteger i = 0; i < lines.count; i++) {
            NSString *line = [lines[i] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            if (!line.length) { dialogue = NO; continue; }
            BOOL more = i+1 < lines.count && nonempty(lines[i+1]);
            NSString *type = scriptElement(line,dialogue,more);
            dialogue = [@[@"Character",@"Parenthetical",@"Dialogue"] containsObject:type];
            [out appendFormat:@"<Paragraph Type=\"%@\"><Text>%@</Text>%@</Paragraph>\n",type,xml(line),annotation];
            [annotation setString:@""];
        }
        if (annotation.length) [out appendFormat:@"<Paragraph Type=\"General\"><Text/>%@</Paragraph>",annotation];
    }
    [out appendString:@"</Content></FinalDraft>"];
    return utf8(out);
}

- (NSData *)ebook {
    NSMutableDictionary *files = [NSMutableDictionary dictionary], *images = [NSMutableDictionary dictionary];
    files[@"mimetype"] = utf8(@"application/epub+zip");
    files[@"META-INF/container.xml"] = utf8(@"<?xml version=\"1.0\"?>"
        @"<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles>"
        @"<rootfile full-path=\"book.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>");
    NSMutableString *toc = [NSMutableString stringWithFormat:@"<nav epub:type=\"toc\"><h1>%@</h1><ol>",xml(self.title)];
    NSMutableString *manifest = [NSMutableString stringWithString:
        @"<item id=\"toc\" href=\"navigation.xhtml\" properties=\"nav\" media-type=\"application/xhtml+xml\"/>"];
    NSMutableString *spine = [NSMutableString string];
    NSUInteger index=0,depth=0;
    NSString *language=nonempty(self.language) ?: @"en";
    NSMutableArray *navigation=[NSMutableArray array];
    if (self.cover.length) {
        files[@"cover.png"]=self.cover;
        files[@"cover.xhtml"]=utf8(xhtml(@"Cover",@"<img alt=\"Cover\" src=\"cover.png\"/>",NO,language));
        [manifest appendString:@"<item id=\"art\" href=\"cover.png\" media-type=\"image/png\" properties=\"cover-image\"/>"
            @"<item id=\"cover\" href=\"cover.xhtml\" media-type=\"application/xhtml+xml\"/>"];
        [spine appendString:@"<itemref idref=\"cover\"/>"];
    }
    for (NSDictionary *part in self.sections) {
        NSString *name = nonempty(part[@"title"]);
        NSMutableString *chapter = [NSMutableString string];
        if (self.headings && name) [chapter appendFormat:@"<h1>%@</h1>",xml(name)];
        NSAttributedString *text = part[@"text"];
        [text.string enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByParagraphs
                                    usingBlock:^(NSString *s, NSRange r, NSRange all, BOOL *stop) {
            (void)s; (void)all; (void)stop;
            if (!r.length) [chapter appendString:@"<p><br/></p>"];
            else [chapter appendFormat:@"<p>%@</p>",inlineText([text attributedSubstringFromRange:r],@"epub",images)];
        }];
        if (nonempty(part[@"footnotes"]))
            [chapter appendFormat:@"<p><a epub:type=\"noteref\" href=\"#note\">Footnotes</a></p>"
                @"<aside epub:type=\"footnote\" id=\"note\"><p>%@</p></aside>",xml(part[@"footnotes"])];
        if (self.notes && nonempty(part[@"notes"])) [chapter appendFormat:@"<aside><h2>Notes</h2><p>%@</p></aside>",xml(part[@"notes"])];
        if (!chapter.length) continue;
        index++;
        NSString *label = self.headings && name ? name : [NSString stringWithFormat:@"Section %lu",(unsigned long)index];
        NSString *key = [NSString stringWithFormat:@"part%lu",(unsigned long)index];
        NSString *path = [key stringByAppendingString:@".xhtml"];
        files[path] = utf8(xhtml(label,chapter,self.submission,language));
        NSUInteger level=MIN(depth+1,(NSUInteger)MAX(1,[part[@"level"] integerValue]));
        if (depth && level>depth) [toc appendString:@"<ol>"];
        else if (depth) {
            [toc appendString:@"</li>"];
            while (depth>level) { [toc appendString:@"</ol></li>"]; depth--; }
        }
        depth=level;
        [toc appendFormat:@"<li><a href=\"%@\">%@</a>",path,xml(label)];
        [navigation addObject:@{@"path":path,@"title":label,@"level":@(level)}];
        [manifest appendFormat:@"<item id=\"%@\" href=\"%@\" media-type=\"application/xhtml+xml\"/>",key,path];
        [spine appendFormat:@"<itemref idref=\"%@\"/>",key];
    }
    if (!index) return nil;
    for (NSString *path in images) {
        files[path] = images[path];
        [manifest appendFormat:@"<item id=\"%@\" href=\"%@\" media-type=\"image/png\"/>",path.stringByDeletingPathExtension,path];
    }
    [toc appendString:@"</li>"];
    while (depth>1) { [toc appendString:@"</ol></li>"]; depth--; }
    [toc appendString:@"</ol></nav>"];
    files[@"navigation.xhtml"] = utf8(xhtml(self.title,toc,self.submission,language));
    NSString *identifier=nonempty(self.identifier) ?: [@"urn:uuid:" stringByAppendingString:NSUUID.UUID.UUIDString];
    NSMutableString *credits=[NSMutableString string];
    if (self.author.length) [credits appendFormat:@"<dc:creator>%@</dc:creator>",xml(self.author)];
    if (self.publisher.length) [credits appendFormat:@"<dc:publisher>%@</dc:publisher>",xml(self.publisher)];
    NSISO8601DateFormatter *stamp = [NSISO8601DateFormatter new];
    NSString *opf = [NSString stringWithFormat:@"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        @"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"uid\">"
        @"<metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"uid\">%@</dc:identifier>"
        @"<dc:title>%@</dc:title><dc:language>%@</dc:language>%@<meta property=\"dcterms:modified\">%@</meta></metadata>"
        @"<manifest>%@</manifest><spine>%@</spine></package>", xml(identifier),xml(self.title),xml(language),credits,
        [stamp stringFromDate:NSDate.date],manifest,spine];
    files[@"book.opf"] = utf8(opf);
    NSXMLDocument *nav=[[NSXMLDocument alloc] initWithData:files[@"navigation.xhtml"] options:NSXMLNodeLoadExternalEntitiesNever error:NULL];
    NSArray *links=[nav nodesForXPath:@"//*[local-name()='nav']//*[local-name()='a']/@href" error:NULL];
    if (links.count!=navigation.count) return nil;
    for (NSUInteger i=0;i<links.count;i++) {
        NSString *path=[links[i] stringValue];
        if (![path isEqual:navigation[i][@"path"]] || !files[path] ||
            ![[NSXMLDocument alloc] initWithData:files[path] options:NSXMLNodeLoadExternalEntitiesNever error:NULL]) return nil;
    }
    self.navigation=navigation;
    return epubArchive(files);
}

- (NSData *)dataWithError:(NSError **)error {
    if ([self.format isEqual:@"epub"]) return [self ebook];
    if ([self.format isEqual:@"fdx"]) return [self script];
    if ([@[@"txt",@"md",@"tex"] containsObject:self.format]) return [self plainData];
    NSAttributedString *result = [self document];
    if (!result.length) return nil;
    if ([@[@"pdf",@"print"] containsObject:self.format]) return bookPDF(result,self.title,self.a4,nil);
    NSString *type = @{@"docx":NSOfficeOpenXMLTextDocumentType,@"rtf":NSRTFTextDocumentType,@"odt":NSOpenDocumentTextDocumentType}[self.format];
    if (!type) return nil;
    return [result dataFromRange:NSMakeRange(0,result.length) documentAttributes:@{
        NSDocumentTypeDocumentAttribute:type,NSTitleDocumentAttribute:self.title,
        NSPaperSizeDocumentAttribute:[NSValue valueWithSize:self.a4 ? NSMakeSize(595,842) : NSMakeSize(612,792)],
        NSLeftMarginDocumentAttribute:@72,NSRightMarginDocumentAttribute:@72,
        NSTopMarginDocumentAttribute:@72,NSBottomMarginDocumentAttribute:@72} error:error];
}
@end

@interface BLPublishSheet : NSPanel
@property (strong) NSButton *headings, *notes, *submission;
@end

@implementation BLPublishSheet
- (void)finish:(NSButton *)sender {
    [self.sheetParent endSheet:self returnCode:sender.tag];
}
- (void)cancelOperation:(id)sender {
    (void)sender;
    [self.sheetParent endSheet:self returnCode:NSModalResponseCancel];
}
- (NSButton *)option:(NSString *)text y:(CGFloat)y checked:(BOOL)checked {
    NSButton *button = [NSButton checkboxWithTitle:text target:nil action:NULL];
    button.font = [NSFont systemFontOfSize:13];
    button.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
    button.frame = NSMakeRect(22,y,NSWidth(self.contentView.bounds)-44,23);
    [self.contentView addSubview:button];
    return button;
}
- (instancetype)initFor:(BLPublication *)book formatLabel:(NSString *)formatLabel width:(CGFloat)width {
    BOOL print = [book.format isEqual:@"print"];
    BOOL styled = [@[@"docx",@"odt",@"rtf",@"pdf",@"print",@"tex",@"epub"] containsObject:book.format];
    CGFloat height = styled ? 274 : 246;
    self = [super initWithContentRect:NSMakeRect(0,0,width,height) styleMask:NSWindowStyleMaskTitled
        backing:NSBackingStoreBuffered defer:NO];
    if (!self) return nil;
    self.titlebarAppearsTransparent = YES;
    self.titleVisibility = NSWindowTitleHidden;
    self.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    self.title = print ? @"Print manuscript" : [@"Compile to " stringByAppendingString:formatLabel];
    self.backgroundColor = BLRGB(0xFBFCFE);
    NSImage *symbol = [NSImage imageWithSystemSymbolName:print ? @"printer" : @"book.closed" accessibilityDescription:nil];
    NSImageView *mark = [NSImageView imageViewWithImage:[symbol imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:17 weight:NSFontWeightRegular]]];
    mark.frame = NSMakeRect(24,height-54,36,36);
    mark.contentTintColor = BLAccent();
    mark.wantsLayer = YES;
    mark.layer.backgroundColor = BLSelection().CGColor;
    mark.layer.cornerRadius = 9;
    [self.contentView addSubview:mark];
    NSTextField *heading = [NSTextField labelWithString:self.title];
    heading.font = [NSFont systemFontOfSize:17];
    heading.textColor = ink();
    heading.frame = NSMakeRect(70,height-40,width-94,23);
    heading.lineBreakMode = NSLineBreakByTruncatingTail;
    [self.contentView addSubview:heading];
    NSString *summary = [NSString stringWithFormat:@"%lu %@  ·  %@",(unsigned long)book.sections.count,
        book.sections.count == 1 ? @"section" : @"sections",book.title];
    NSTextField *detail = [NSTextField labelWithString:summary];
    detail.font = [NSFont systemFontOfSize:12];
    detail.textColor = muted();
    detail.frame = NSMakeRect(70,height-59,width-94,18);
    detail.lineBreakMode = NSLineBreakByTruncatingTail;
    detail.toolTip = summary;
    [self.contentView addSubview:detail];
    self.headings = [self option:@"Include section titles" y:height-100 checked:YES];
    self.notes = [self option:@"Include private section notes" y:height-128 checked:NO];
    if (styled) {
        BOOL fixed = [book.format isEqual:@"tex"] || [book.format isEqual:@"epub"];
        self.submission = [self option:fixed ? @"Use double spacing" : @"Submission format · 12 pt, double spaced"
                                  y:height-156 checked:NO];
    }
    NSString *description = [book.format isEqual:@"fdx"] ?
        @"Footnotes become script notes. Scene headings and dialogue are inferred from the text." :
        @"Sections follow binder order. Footnotes are included. Your draft stays unchanged.";
    NSTextField *help = [NSTextField wrappingLabelWithString:description];
    help.textColor = muted();
    help.font = [NSFont systemFontOfSize:12];
    help.frame = NSMakeRect(22,65,width-44,44);
    [self.contentView addSubview:help];
    NSButton *go = BLActionButton(print ? @"Print…" : @"Next…",self,@selector(finish:),YES);
    NSButton *cancel = BLActionButton(@"Cancel",self,@selector(finish:),NO);
    go.tag = NSModalResponseOK; go.keyEquivalent = @"\r";
    cancel.tag = NSModalResponseCancel; cancel.keyEquivalent = @"\e";
    go.frame = NSMakeRect(width-116,19,92,34);
    cancel.frame = NSMakeRect(width-218,19,92,34);
    [self.contentView addSubview:go]; [self.contentView addSubview:cancel];
    NSButton *options=BLActionButton(@"Options…",self,@selector(finish:),NO);
    options.tag=NSModalResponseContinue;
    options.frame=NSMakeRect(15,19,MIN(100,MAX(40,width-241)),34);
    [self.contentView addSubview:options];
    return self;
}
@end

@interface BLPublishCommands : NSObject
@property (weak) NSWindow *window;
@property (copy) NSString *title;
@property (copy) BLManuscriptSections sections;
@property (copy) NSDictionary *preset;
@property (copy) BLExportJump jump;
@property (copy) NSString *discussion;
- (void)save:(BLPublication *)book;
- (void)proof:(BLPublication *)book;
- (void)cover:(BLPublication *)book;
@end

NSData *BLSubmissionData(NSArray *sections,NSString *title,NSString *format,NSArray *credits) {
    BLPublication *book=[BLPublication new]; book.sections=sections; book.title=title; book.headings=YES; book.format=format;
    if (credits.count) return bookPDF(book.document,title,NO,credits);
    return [book dataWithError:NULL];
}
void BLConfirmSourceExport(NSWindow *window,NSArray<NSDictionary *> *sections,dispatch_block_t proceed) {
    NSMutableOrderedSet *sources=[NSMutableOrderedSet orderedSet];
    for (NSDictionary *item in sections) if ([item[@"restricted"] isKindOfClass:NSArray.class]) [sources addObjectsFromArray:item[@"restricted"]];
    if (!sources.count) { proceed(); return; }
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    for (NSString *name in sources) BLReportLine(out,name,@"This source is marked confidential.",nil);
    BLProjectReport(window,@"Include confidential material?",@"Continuing includes quotations and references from these sources.",@[out],@"Include Material",nil,^(id action){
        if ([action isEqual:@"accept"]) proceed();
    });
}

#import <libkern/OSByteOrder.h>
#import "epubproof.inc"
#import "publicationproof.inc"
#import "exportproof.inc"
@implementation BLPublishCommands
#import "publicationoptions.inc"
- (void)save:(BLPublication *)book {
    NSWindow *window = self.window;
    if (!window) return;
    if ([book.format isEqual:@"print"]) {
        NSData *data = book.finishedData;
        PDFDocument *doc = data.length ? [[PDFDocument alloc] initWithData:data] : nil;
        NSPrintOperation *operation = [doc printOperationForPrintInfo:[NSPrintInfo.sharedPrintInfo copy]
            scalingMode:kPDFPrintPageScaleDownToFit autoRotate:YES];
        if (!operation) { BLMessage(window,@"Couldn’t print",@"Check that the selected sections contain printable text."); return; }
        operation.jobTitle = book.title;
        [operation runOperationModalForWindow:window delegate:nil didRunSelector:NULL contextInfo:NULL];
        return;
    }
    NSSavePanel *panel = NSSavePanel.savePanel;
    UTType *type = [UTType typeWithFilenameExtension:book.format];
    if (type) panel.allowedContentTypes = @[type];
    NSString *filename = [[outputName(book) componentsSeparatedByCharactersInSet:
        [NSCharacterSet characterSetWithCharactersInString:@"/:\n\r"]] componentsJoinedByString:@"-"];
    panel.nameFieldStringValue = [filename stringByAppendingPathExtension:book.format];
    panel.prompt = @"Compile";
    [panel beginSheetModalForWindow:window completionHandler:^(NSModalResponse result) {
        if (result != NSModalResponseOK) return;
        BLWriteBookData(window,book.finishedData,panel.URL);
    }];
}
- (void)choose:(NSMenuItem *)item {
    NSWindow *window = self.window;
    if (!window || window.attachedSheet) return;
    [BLGlassMenu close];
    BLPublication *book = [BLPublication new];
    book.format = item.identifier;
    book.title = nonempty(self.title) ?: @"Manuscript";
    book.sections = self.sections();
    if (!book.sections.count) {
        BLMessage(window,@"No sections to compile",@"Add a section to the manuscript and include it in Compile.");
        return;
    }
    BLPublishSheet *sheet = [[BLPublishSheet alloc] initFor:book
        formatLabel:[item.title stringByReplacingOccurrencesOfString:@"…" withString:@""]
        width:MIN(456,NSWidth(window.contentView.bounds)-16)];
    if (self.preset) {
        [self applyOptions:self.preset to:book];
        sheet.submission.state=[self.preset[@"submission"] boolValue];
        sheet.headings.state=[self.preset[@"headings"] boolValue];
    }
    [window beginSheet:sheet completionHandler:^(NSModalResponse response) {
        if (response != NSModalResponseOK && response!=NSModalResponseContinue) return;
        book.headings = sheet.headings.state == NSControlStateValueOn;
        book.notes = sheet.notes.state == NSControlStateValueOn;
        book.submission = sheet.submission.state == NSControlStateValueOn;
        if (response==NSModalResponseContinue || [book.format isEqual:@"epub"]) [self configure:book];
        else [self proof:book];
    }];
}
@end

NSMenu *BLPublishMenu(NSWindow *window, NSString *title, BLManuscriptSections sections) {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Compile"];
    menu.autoenablesItems = NO;
    BLPublishCommands *commands = [BLPublishCommands new];
    commands.window = window;
    commands.title = title;
    commands.sections = sections;
    for (NSArray *row in @[
        @[@"docx",@"Microsoft Word…",@"doc.richtext"], @[@"pdf",@"PDF…",@"doc.text"],
        @[@"epub",@"EPUB…",@"book.closed"], @[@"fdx",@"Final Draft…",@"film"],
        @[], @[@"rtf",@"Rich Text…",@"textformat"], @[@"odt",@"OpenDocument…",@"doc"],
        @[@"txt",@"Plain Text…",@"text.alignleft"], @[@"md",@"Markdown…",@"number"],
        @[@"tex",@"LaTeX…",@"function"], @[], @[@"print",@"Print…",@"printer"]
    ]) {
        if (!row.count) { [menu addItem:NSMenuItem.separatorItem]; continue; }
        BOOL print = [row[0] isEqual:@"print"];
        NSMenuItem *item = [menu addItemWithTitle:row[1] action:@selector(choose:) keyEquivalent:print ? @"p" : @""];
        item.identifier = row[0];
        item.target = commands;
        // AppKit menu targets are weak, and a parent may transplant the items
        // between menus when switching editors.
        item.representedObject = commands;
        item.image = [NSImage imageWithSystemSymbolName:row[2] accessibilityDescription:nil];
    }
    return menu;
}


NSMenu *BLPublishPresets(NSWindow *window,NSString *title,BLManuscriptSections sections) {
    NSDictionary *settings=[NSUserDefaults.standardUserDefaults dictionaryForKey:presetDefaultsKey];
    NSMenu *presets=[[NSMenu alloc] initWithTitle:@"Saved presets"], *remove=[[NSMenu alloc] initWithTitle:@"Remove preset"];
    for (NSString *name in [settings.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
        NSDictionary *entry=settings[name];
        if (![entry isKindOfClass:NSDictionary.class] || ![@[@"pdf",@"print",@"txt",@"md",@"odt",@"rtf",@"docx",@"epub",@"tex",@"fdx"] containsObject:entry[@"format"]]) continue;
        BLPublishCommands *command=[BLPublishCommands new];
        command.window=window; command.title=title; command.sections=sections; command.preset=entry;
        NSMenuItem *pick=[presets addItemWithTitle:[NSString stringWithFormat:@"%@  ·  %@",name,[entry[@"format"] uppercaseString]]
            action:@selector(choose:) keyEquivalent:@""];
        pick.identifier=entry[@"format"]; pick.target=pick.representedObject=command;
        NSMenuItem *forget=[remove addItemWithTitle:name action:@selector(forgetPreset:) keyEquivalent:@""];
        forget.target=forget.representedObject=command;
    }
    if (remove.numberOfItems) {
        [presets addItem:NSMenuItem.separatorItem];
        [presets addItemWithTitle:@"Remove Preset" action:NULL keyEquivalent:@""].submenu=remove;
    }
    return presets;
}

void BLBindPublicationMenu(NSMenu *menu,NSString *discussion,BLExportJump jump) {
    for (NSMenuItem *item in menu.itemArray) {
        if (item.submenu) BLBindPublicationMenu(item.submenu,discussion,jump);
        if (![item.target isKindOfClass:BLPublishCommands.class]) continue;
        BLPublishCommands *commands=item.target;
        commands.jump=jump; commands.discussion=discussion;
    }
}
