#import <ImageIO/ImageIO.h>
#import "editor.h"

static NSString *imagePrivacy(NSData *data) {
    if (!data.length) return @"Review the original image for personal metadata.";
    CGImageSourceRef src=CGImageSourceCreateWithData((__bridge CFDataRef)data,NULL);
    if (!src) return @"Couldn’t inspect this image’s metadata.";
    NSDictionary *properties=CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(src,0,NULL));
    CFRelease(src);
    NSMutableArray *tags=[NSMutableArray array];
    for (NSString *key in @[@"{GPS}",@"{Exif}",@"{IPTC}",@"{TIFF}",@"{MakerApple}",@"{XMP}"])
        if (properties[key]) [tags addObject:[key substringWithRange:NSMakeRange(1,key.length-2)]];
    return tags.count ? [NSString stringWithFormat:@"Original metadata found (%@). Review before distributing.",[tags componentsJoinedByString:@", "]] :
        @"No GPS, EXIF, IPTC, TIFF, Apple or XMP block detected by ImageIO.";
}
static void addFinding(NSMutableArray *findings,NSString *heading,NSString *detail,NSString *scope,NSRange range) {
    [findings addObject:@{@"heading":heading,@"detail":detail,@"scope":scope ?: @"",@"range":[NSValue valueWithRange:range]}];
}
static void inspectText(NSMutableArray *findings,NSDictionary *section,NSString *format) {
    NSAttributedString *text=section[@"text"];
    NSString *uid=section[@"uid"] ?: @"body";
    NSString *label=section[@"title"] ?: @"Document";
    for (NSArray *issue in BLInvalidDataCells(text))
        addFinding(findings,issue[0],issue[1],uid,[issue[2] rangeValue]);
    BOOL flat=[@[@"md",@"txt",@"fdx",@"tex",@"script-pdf"] containsObject:format];
    __block NSTextTable *lastTable=nil;
    [text enumerateAttributesInRange:NSMakeRange(0,text.length) options:0 usingBlock:^(NSDictionary *attrs,NSRange range,BOOL *stop) {
        (void)stop;
        NSString *location=[NSString stringWithFormat:@"%@   ·   Character %lu",label,range.location+1];
        NSTextAttachment *attachment=attrs[NSAttachmentAttributeName];
        if (attachment && [attachment.fileWrapper.preferredFilename.pathExtension isEqual:@"blnote"]) {
            addFinding(findings,[@"Footnote   ·   " stringByAppendingString:location],
                @"Printed pages follow note placement settings. Check converted notes in the exported file.",uid,range);
        } else if (attachment) {
            NSFileWrapper *file=attachment.fileWrapper;
            NSString *meta=imagePrivacy(file.isRegularFile ? file.regularFileContents : nil);
            NSString *note=flat ? @"Image layout won’t survive text conversion." : @"Verify cropping and resolution in the final output.";
            addFinding(findings,[@"Image or attachment   ·   " stringByAppendingString:location],[NSString stringWithFormat:@"%@ %@",note,meta],uid,range);
        }
        NSParagraphStyle *style=attrs[NSParagraphStyleAttributeName];
        NSTextTableBlock *cell=(NSTextTableBlock *)style.textBlocks.firstObject;
        NSTextTable *table=[cell isKindOfClass:NSTextTableBlock.class] ? cell.table : nil;
        if (table && table!=lastTable) addFinding(findings,[@"Table   ·   " stringByAppendingString:location],flat ?
            @"Cell geometry, borders and spanning cells may flatten to text." : @"Verify table widths and page breaks in the destination.",uid,range);
        lastTable=table;
        NSString *url=[attrs[NSLinkAttributeName] description];
        if (url.length && ([url hasPrefix:@"file:"] || [url hasPrefix:@"breathless-"] || [url hasPrefix:@"scrivcmt:"] || [url hasPrefix:@"#"]))
            addFinding(findings,[@"Local link or annotation   ·   " stringByAppendingString:location],@"The target may reveal a local path or be unavailable outside this project.",uid,range);
        NSColor *color=attrs[NSForegroundColorAttributeName];
        if (color && (color.alphaComponent<.1 || [color isEqual:attrs[NSBackgroundColorAttributeName]]))
            addFinding(findings,[@"Concealed text   ·   " stringByAppendingString:location],@"Invisible text can remain selectable or become visible during conversion.",uid,range);
        for (NSString *key in attrs) {
            NSString *s=key.lowercaseString;
            if ([s containsString:@"revision"] || [s containsString:@"author"] || [s containsString:@"comment"] ||
                [s containsString:@"hidden"] || [s containsString:@"bookmark"] || [s containsString:@"field"])
                addFinding(findings,[@"Field or review data   ·   " stringByAppendingString:location],key,uid,range);
        }
    }];
    if ([section[@"notes"] length]) addFinding(findings,[@"Private notes   ·   " stringByAppendingString:label],
        @"Private section notes are included in this export.",uid,NSMakeRange(0,0));
}
static NSArray *exportFindings(NSArray *sections,NSString *format,NSString *discussion,NSString *texJSON,NSData *pdf) {
    NSMutableArray *findings=[NSMutableArray array];
    for (NSDictionary *section in sections) inspectText(findings,section,format);
    if (discussion.length) {
        id object=[NSJSONSerialization JSONObjectWithData:[discussion dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        if ([object isKindOfClass:NSDictionary.class] && (object[@"reviewRound"] || object[@"draft"]))
            addFinding(findings,@"Private review material",@"This project contains review snapshots, approvals or an unfinished comment. Keep native archives private.",nil,NSMakeRange(0,0));
        if ([object isKindOfClass:NSDictionary.class] && [object[@"threads"] isKindOfClass:NSArray.class])
            for (id t in object[@"threads"]) {
                if (![t isKindOfClass:NSDictionary.class] || ![t[@"scope"] isKindOfClass:NSString.class] ||
                    ![t[@"start"] isKindOfClass:NSNumber.class] || ![t[@"length"] isKindOfClass:NSNumber.class]) continue;
                NSString *heading=[NSString stringWithFormat:@"%@ comment   ·   %@",[t[@"resolved"] boolValue] ? @"Resolved" : @"Open",t[@"scope"]];
                addFinding(findings,heading,[format isEqual:@"rtfd"] ? @"Review the rich text package for embedded discussion data." :
                    @"Local review discussions do not appear in the printed text. Check the publication format before sharing.",
                    [t[@"lost"] boolValue] ? nil : t[@"scope"],NSMakeRange([t[@"start"] unsignedIntegerValue],[t[@"length"] unsignedIntegerValue]));
            }
    }
    if (texJSON.length) {
        id object=[NSJSONSerialization JSONObjectWithData:[texJSON dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        NSDictionary *files=[object isKindOfClass:NSDictionary.class] ? object[@"files"] : nil;
        if (![files isKindOfClass:NSDictionary.class]) return findings;
        NSRegularExpression *features=[NSRegularExpression regularExpressionWithPattern:
            @"(?m)\\\\(author|pdfauthor|thanks|includepdf|includegraphics|marginpar|todo|added|deleted|replaced|iffalse|begin\\{comment\\}|hypersetup)\\b|(?<!\\\\)%[^\\n\\r]*"
            options:NSRegularExpressionCaseInsensitive error:NULL];
        for (NSString *path in [files.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            if (![files[path] isKindOfClass:NSString.class]) continue;
            NSData *bytes=[[NSData alloc] initWithBase64EncodedString:files[path] options:0];
            if ([@[@"png",@"jpg",@"jpeg",@"tif",@"tiff",@"heic"] containsObject:path.pathExtension.lowercaseString]) {
                addFinding(findings,[@"Source image   ·   " stringByAppendingString:path],imagePrivacy(bytes),path,NSMakeRange(0,0));
                continue;
            }
            if (![@[@"tex",@"ltx",@"sty",@"bib",@"cls",@"tikz"] containsObject:path.pathExtension.lowercaseString]) continue;
            NSString *source=[[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding] ?: [[NSString alloc] initWithData:bytes encoding:NSISOLatin1StringEncoding];
            if (!source) continue;
            __block NSUInteger line=1, cursor=0;
            [features enumerateMatchesInString:source options:0 range:NSMakeRange(0,source.length) usingBlock:^(NSTextCheckingResult *result,NSMatchingFlags flags,BOOL *stop){
                (void)flags; (void)stop;
                if (!result) return;
                BOOL comment=[source characterAtIndex:result.range.location]=='%';
                NSString *key=comment ? @"%" : [[source substringWithRange:result.range] lowercaseString];
                BOOL author=[@[@"\\author",@"\\pdfauthor",@"\\thanks"] containsObject:key];
                BOOL graphic=[@[@"\\includepdf",@"\\includegraphics"] containsObject:key];
                NSString *kind=comment ? @"Source comment" : author ? @"Author details" : graphic ? @"Included file" :
                    [key isEqual:@"\\hypersetup"] ? @"PDF settings" : @"Review markup";
                while (cursor<result.range.location) {
                    unichar ch=[source characterAtIndex:cursor++];
                    if (ch=='\n' || (ch=='\r' && (cursor==source.length || [source characterAtIndex:cursor]!='\n'))) line++;
                }
                NSRange lineRange=[source lineRangeForRange:NSMakeRange(result.range.location,0)];
                NSUInteger end=MIN(NSMaxRange(lineRange),result.range.location+105);
                NSString *snippet=[[source substringWithRange:[source rangeOfComposedCharacterSequencesForRange:
                    NSMakeRange(result.range.location,end-result.range.location)]] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (end<NSMaxRange(lineRange)) snippet=[snippet stringByAppendingString:@"…"];
                if (comment && snippet.length<=1) return;
                NSString *why=comment ? @"Anyone with the source can read this comment. Share the PDF to leave it out." :
                    author ? @"Remove the name here if you need an anonymous copy." :
                    graphic ? @"Check the included file for annotations and personal information." :
                    @"Check whether this command adds visible changes or metadata to the PDF.";
                addFinding(findings,[NSString stringWithFormat:@"%@   ·   %@, line %lu",kind,path,line],
                    [NSString stringWithFormat:@"%@\n%@",snippet,why],path,result.range);
            }];
        }
    }
    if (pdf.length) {
        PDFDocument *doc=[[PDFDocument alloc] initWithData:pdf];
        NSString *author=doc.documentAttributes[PDFDocumentAuthorAttribute];
        if (author.length) addFinding(findings,@"PDF author metadata",author,nil,NSMakeRange(0,0));
        for (NSString *attr in @[PDFDocumentCreatorAttribute,PDFDocumentKeywordsAttribute,PDFDocumentModificationDateAttribute,PDFDocumentSubjectAttribute]) {
            id value=doc.documentAttributes[attr];
            if (value) addFinding(findings,[@"PDF metadata · " stringByAppendingString:attr],[value description],nil,NSMakeRange(0,0));
        }
        for (NSUInteger i=0;i<doc.pageCount;i++) for (PDFAnnotation *annotation in [doc pageAtIndex:i].annotations) {
            if (annotation.userName.length || (annotation.contents.length && ![annotation.type isEqual:@"Link"])) {
                addFinding(findings,[NSString stringWithFormat:@"PDF annotation · Page %lu",i+1],
                    annotation.userName.length ? [@"Reviewer · " stringByAppendingString:annotation.userName] : @"Annotation text may remain visible.",nil,NSMakeRange(0,0));
            }
        }
    }
    return findings;
}
void BLReviewExport(NSWindow *window,NSString *format,NSArray<NSDictionary *> *sections,NSString *discussion,
    NSString *texJSON,NSData *compiledPDF,BLExportJump jump,void (^proceed)(void)) {
    NSArray *findings=exportFindings(sections,format,discussion,texJSON,compiledPDF);
    NSMutableAttributedString *report=[NSMutableAttributedString new];
    NSString *summary=@{
        @"script-pdf":@"The PDF contains only the production pages shown. Script layout replaces fonts, links, tables and images. Warnings cover the source manuscript.",
        @"rtf":@"Rich text and paragraph styles are converted. Check tables and links. Standalone RTF can omit embedded images and project metadata.",
        @"odt":@"Text and styles are converted to OpenDocument. Verify tables, images and page breaks in the target editor.",
        @"fdx":@"Final Draft receives screenplay text and element types. Embedded objects, binder metadata and original styling are excluded.",
        @"tex":@"The source uses escaped text and generated section commands. Rich styles, image layout and table structure are lost.",
        @"docx":@"Text, fonts and paragraphs are converted to Word. Check images, tables and page layout. Local history is excluded.",
        @"pdf":@"PDF fixes the page layout. It can retain searchable text, links and author information.",
        @"tex-main":@"A Finder copy contains only the main TeX source in UTF-8. Project-wide warnings also cover dependencies that must be exported separately.",
        @"manuscript":@"The native manuscript includes the binder, research, drafts, notes, comments and snapshots. Use a compiled edition for a reading copy.",
        @"tex-asset":@"This writes the chosen file byte for byte, including its original metadata. Other project files in this report are excluded.",
        @"tex-project":@"Source exports contain all project files, including original graphics, comments and unused material.",
        @"txt":@"Only plain text is exported. Typography, layout, links and embedded images are not preserved.",
        @"md":@"Markdown can preserve basic headings, lists and emphasis. Page geometry and exact typography are lost.",
        @"rtfd":@"The package can include original attachments and document-specific settings. Check private annotations before sharing.",
        @"epub":@"EPUB reflows text and images. Fixed pagination and custom table layouts may change.",
        @"print":@"Printed output uses the current page layout. Inspect every page in the final proof.",
        @"booklet":@"Pages are imposed in printer order. Blank pages complete the final group of four.",
        @"all":@"Review author details, annotations and attachments. Plain text flattens styling. PDF fixes the layout. Editable formats may retain original metadata."
    }[format];
    if (!summary) summary=@"Text is converted to the chosen format. Review images, field values and layout in the final proof.";
    if (!findings.count) BLReportLine(report,@"No issues found",@"These checks cover common annotations and metadata. Review the final copy before sharing.",nil);
    NSUInteger i=0;
    for (NSDictionary *item in findings) {
        NSString *key=jump && [item[@"scope"] length] ? [NSString stringWithFormat:@"item-%lu",i] : nil;
        BLReportLine(report,item[@"heading"],item[@"detail"],key); i++;
    }
    NSString *type=[format isEqual:@"tex-project"] ? @"Project source" : [format isEqual:@"pdf"] ? @"PDF" : @"Export";
    NSString *title=findings.count ? [NSString stringWithFormat:@"%@ · %lu item%@ to review",type,findings.count,findings.count==1 ? @"" : @"s"] : [type stringByAppendingString:@" review"];
    BLProjectReport(window,proceed ? @"Review before exporting" : title,summary,@[report],
        proceed ? @"Continue to Export" : nil,nil,^(id action) {
        if ([action isEqual:@"accept"] && proceed) proceed();
        if ([action hasPrefix:@"item-"] && jump) {
            NSUInteger idx=[[action substringFromIndex:5] integerValue];
            if (idx<findings.count) jump(findings[idx][@"scope"],[findings[idx][@"range"] rangeValue]);
        }
    });
}

static NSArray<NSArray<NSNumber *> *> *bookletOrder(NSUInteger pages) {
    NSMutableArray *rows=[NSMutableArray array];
    NSUInteger total=((pages+3)/4)*4;
    for (NSUInteger side=0;side<total/2;side++){
        NSUInteger a=side%2 ? side+1 : total-side;
        NSUInteger b=side%2 ? total-side : side+1;
        [rows addObject:@[@(a<=pages ? a : 0),@(b<=pages ? b : 0)]];
    }
    return rows;
}
static NSData *imposeBooklet(NSData *data) {
    if (!data.length) return nil;
    CGDataProviderRef provider=CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    CGPDFDocumentRef input=CGPDFDocumentCreateWithProvider(provider);
    CGDataProviderRelease(provider);
    if (!input) return nil;
    NSUInteger count=CGPDFDocumentGetNumberOfPages(input);
    CGPDFPageRef first=count ? CGPDFDocumentGetPage(input,1) : NULL;
    if (!first) { CGPDFDocumentRelease(input); return nil; }
    CGRect page=CGPDFPageGetBoxRect(first,kCGPDFCropBox);
    CGFloat w=CGRectGetWidth(page),h=CGRectGetHeight(page);
    CGRect sheet=CGRectMake(0,0,2*w,h);
    NSMutableData *result=[NSMutableData data];
    CGDataConsumerRef target=CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)result);
    CGContextRef ctx=CGPDFContextCreate(target,&sheet,NULL);
    CGDataConsumerRelease(target);
    if (!ctx) { CGPDFDocumentRelease(input); return nil; }
    for (NSArray *pair in bookletOrder(count)) {
        CGPDFContextBeginPage(ctx,NULL);
        for (NSUInteger side=0;side<2;side++) {
            if (![pair[side] integerValue]) continue;
            CGPDFPageRef src=CGPDFDocumentGetPage(input,[pair[side] integerValue]);
            CGRect box=CGRectMake(w*side,0,w,h);
            CGContextSaveGState(ctx); CGContextClipToRect(ctx,box);
            CGContextConcatCTM(ctx,CGPDFPageGetDrawingTransform(src,kCGPDFCropBox,box,0,YES));
            CGContextDrawPDFPage(ctx,src); CGContextRestoreGState(ctx);
        }
        CGPDFContextEndPage(ctx);
    }
    CGPDFContextClose(ctx); CGContextRelease(ctx); CGPDFDocumentRelease(input);
    return result;
}
void BLPrintBooklet(NSWindow *window,NSString *title,NSData *pdf) {
    PDFDocument *source=pdf.length ? [[PDFDocument alloc] initWithData:pdf] : nil;
    if (!source.pageCount) { BLMessage(window,@"No printable pages",@"Open a document or compile a PDF before creating a booklet."); return; }
    NSMutableAttributedString *preview=[NSMutableAttributedString new];
    BLReportLine(preview,@"Fold and staple in the center",@"Use landscape paper, fit to printable area and two-sided printing. Flip on the short edge. Do not enable your printer’s own booklet mode.",nil);
    NSUInteger n=0;
    for (NSArray *order in bookletOrder(source.pageCount)) {
        NSString *heading=[NSString stringWithFormat:@"Sheet %lu  ·  %@",n/2+1,n%2 ? @"Back" : @"Front"];
        BLReportLine(preview,heading,[NSString stringWithFormat:@"Left   %@        Right   %@",[order[0] integerValue] ? order[0] : @"Blank",
            [order[1] integerValue] ? order[1] : @"Blank"],nil); n++;
    }
    BLProjectReport(window,@"Print booklet",@"Preview the imposed order, including any added blank pages.",@[preview],@"Print…",@"Save PDF…",^(id choice) {
        NSData *data=imposeBooklet(pdf);
        if (!data.length) { BLMessage(window,@"Couldn’t impose pages",@"The original document is unchanged."); return; }
        BLPublication *book=[BLPublication new]; book.title=[title stringByAppendingString:@" booklet"];
        book.finishedData=data; book.format=[choice isEqual:@"accept"] ? @"print" : @"pdf";
        BLPublishCommands *commands=[BLPublishCommands new]; commands.window=window;
        [commands save:book];
    });
}

void BLPublishBooklet(NSWindow *window,NSString *title,NSArray<NSDictionary *> *sections) {
    if (!sections.count) { BLMessage(window,@"No sections to print",@"Include one or more manuscript sections in Compile."); return; }
    BLPublication *book=[BLPublication new]; book.format=@"pdf"; book.title=title; book.headings=YES; book.sections=sections;
    BLConfirmSourceExport(window,sections,^{ BLPrintBooklet(window,title,[book dataWithError:NULL]); });
}
