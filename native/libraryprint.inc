// Inspect PDF structure separately from rendered appearance. A document
// outline helps navigation but isn't a substitute for tagged headings.
static void BLCollectHeadingTags(CGPDFObjectRef node, NSMutableArray *levels, NSUInteger depth, NSUInteger *budget) {
    if (!node || !*budget || depth>64) return;
    (*budget)--;
    CGPDFArrayRef children=NULL;
    if (CGPDFObjectGetValue(node,kCGPDFObjectTypeArray,&children)) {
        size_t n=CGPDFArrayGetCount(children);
        for (size_t i=0;i<n && *budget;i++) {
            CGPDFObjectRef child=NULL;if (CGPDFArrayGetObject(children,i,&child)) BLCollectHeadingTags(child,levels,depth+1,budget);
        }
        return;
    }
    CGPDFDictionaryRef element=NULL;
    if (!CGPDFObjectGetValue(node,kCGPDFObjectTypeDictionary,&element)) return;
    const char *tag=NULL;
    if (CGPDFDictionaryGetName(element,"S",&tag) && tag && strlen(tag)==2 && tag[0]=='H' && tag[1]>='1' && tag[1]<='6')
        [levels addObject:@(tag[1]-'0')];
    CGPDFObjectRef nested=NULL;
    if (CGPDFDictionaryGetObject(element,"K",&nested)) BLCollectHeadingTags(nested,levels,depth+1,budget);
}
static NSString *BLCheckHeadingOrder(NSArray<NSNumber *> *levels) {
    if (!levels.count) return @"No tagged H1–H6 headings. Include heading tags in the PDF export.";
    NSInteger previous=0;NSUInteger step=0;
    for (NSNumber *level in levels) {
        step++;
        if (level.integerValue>previous+1) return [NSString stringWithFormat:@"Heading %lu skips to H%@. Expected H%ld or higher in the hierarchy.",step,level,previous+1];
        previous=level.integerValue;
    }
    return [NSString stringWithFormat:@"%lu tagged headings in sequence.",levels.count];
}
static NSArray *BLEditionAccessibility(PDFDocument *pdf) {
    CGPDFDocumentRef ref=pdf.documentRef;
    if (!ref || pdf.isLocked) return @[@[@"Unable to inspect PDF",@"Open an unlocked PDF."]];
    CGPDFDictionaryRef catalog=CGPDFDocumentGetCatalog(ref),root=NULL;
    CGPDFStringRef locale=NULL;NSString *language=nil;
    if (catalog && CGPDFDictionaryGetString(catalog,"Lang",&locale)) language=CFBridgingRelease(CGPDFStringCopyTextString(locale));
    NSMutableArray *levels=[NSMutableArray array];NSUInteger budget=500000;
    if (catalog && CGPDFDictionaryGetDictionary(catalog,"StructTreeRoot",&root)) {
        CGPDFObjectRef contents=NULL;
        if (CGPDFDictionaryGetObject(root,"K",&contents)) BLCollectHeadingTags(contents,levels,0,&budget);
    }
    NSString *title=pdf.documentAttributes[PDFDocumentTitleAttribute];
    NSUInteger count=pdf.outlineRoot.numberOfChildren;
    return @[@[@"Heading order",budget ? BLCheckHeadingOrder(levels) : @"The structure is too complex to check completely."],
       @[@"Document language",language.length ? language : @"No language in the PDF catalog. Set the document language."],
       @[@"Title metadata",title.length ? title : @"The PDF title is missing. Add a title to document properties."],
       @[@"Navigation bookmarks",count ? [NSString stringWithFormat:@"%lu top-level bookmarks.",count] : @"No navigation bookmarks. Export section headings as bookmarks."]];
}
static NSDictionary *BLEditionPageInk(PDFPage *page) {
    CGPDFPageRef ref=page.pageRef;if (!ref) return nil;
    CGRect box=CGPDFPageGetBoxRect(ref,kCGPDFMediaBox);
    if (CGRectIsEmpty(box) || !isfinite(box.size.width) || !isfinite(box.size.height)) return nil;
    if (CGPDFPageGetRotationAngle(ref)%180) box.size=CGSizeMake(box.size.height,box.size.width);
    CGFloat scale=240/MAX(box.size.width,box.size.height);
    size_t w=MAX(1,lrint(box.size.width*scale)),h=MAX(1,lrint(box.size.height*scale));
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGContextRef bitmap=CGBitmapContextCreate(NULL,w,h,8,4*w,space,kCGBitmapByteOrder32Big|kCGImageAlphaNoneSkipLast);
    CGColorSpaceRelease(space);if (!bitmap) return nil;
    CGRect bounds=CGRectMake(0,0,w,h);CGContextSetRGBFillColor(bitmap,1,1,1,1);CGContextFillRect(bitmap,bounds);
    CGContextConcatCTM(bitmap,CGPDFPageGetDrawingTransform(ref,kCGPDFMediaBox,bounds,0,true));
    CGContextDrawPDFPage(bitmap,ref);
    const uint8_t *pixels=CGBitmapContextGetData(bitmap);
    NSUInteger color=0;double density=0;
    for (size_t i=0;i<w*h;i++) {
        int r=pixels[4*i],g=pixels[4*i+1],b=pixels[4*i+2];
        density+=1-(.2126*r+.7152*g+.0722*b)/255.;
        if (MAX(MAX(r,g),b)-MIN(MIN(r,g),b)>20) color++;
    }
    CGContextRelease(bitmap);
    return @{@"coverage":@(100*density/(w*h)),@"color":@(color>MAX(2,w*h/5000))};
}
static NSDictionary *BLEditionPrintEstimate(PDFDocument *pdf,NSArray *titles,BOOL duplex) {
    NSMutableDictionary *starts=[NSMutableDictionary dictionary];
    PDFOutline *toc=pdf.outlineRoot;
    for (NSUInteger i=0;i<toc.numberOfChildren;i++) {
        PDFOutline *node=[toc childAtIndex:i];PDFPage *page=node.destination.page;
        if (page && node.label.length) starts[@([pdf indexForPage:page])]=node.label;
    }
    BOOL infer=!starts.count;NSUInteger next=0,colors=0,count=pdf.pageCount;
    NSMutableArray *chapters=[NSMutableArray array];
    double total=0;
    for (NSUInteger i=0;i<count;i++) @autoreleasepool {
        PDFPage *page=[pdf pageAtIndex:i];NSString *heading=starts[@(i)];
        if (infer && next<titles.count) {
            NSString *pageText=page.string ?: @"";
            for (NSUInteger j=next;j<titles.count;j++) {
                NSString *marker=titles[j];
                if (marker.length && [pageText localizedStandardRangeOfString:marker].location!=NSNotFound) { heading=marker;next=j+1;break; }
            }
        }
        if (heading || !chapters.count) [chapters addObject:[@{@"chapter":heading ?: (starts.count ? @"Front matter" : @"Document"),@"pages":@0,@"color":@0,@"ink":@0,@"start":@(i+1)} mutableCopy]];
        NSMutableDictionary *group=chapters.lastObject;NSDictionary *ink=BLEditionPageInk(page);
        if (!ink) return nil;
        colors+=[ink[@"color"] unsignedIntegerValue];total+=[ink[@"coverage"] doubleValue];
        group[@"color"]=@([group[@"color"] integerValue]+[ink[@"color"] integerValue]);
        group[@"pages"]=@([group[@"pages"] integerValue]+1);group[@"ink"]=@([group[@"ink"] doubleValue]+[ink[@"coverage"] doubleValue]);
    }
    return @{@"pages":@(count),@"sheets":@(duplex ? (count+1)/2 : count),@"color":@(colors),@"coverage":@(total/MAX(count,1)),@"chapters":chapters};
}
static double BLEditionSpine(NSInteger pages,double thickness,double allowance) {
    if (pages<=0 || pages>1000000 || !isfinite(thickness) || thickness<=0 || !isfinite(allowance) || allowance<0) return NAN;
    return ((pages+1)/2)*thickness+allowance;
}
static NSString *BLEditionHTML(NSString *s) {
    NSString *safe=[(s ?: @"") stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"];
    safe=[safe stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"];
    safe=[safe stringByReplacingOccurrencesOfString:@">" withString:@"&gt;"];
    return [safe stringByReplacingOccurrencesOfString:@"\"" withString:@"&quot;"];
}
static NSString *BLEditionParagraph(NSAttributedString *paragraph) {
    NSMutableString *result=[NSMutableString string];
    [paragraph enumerateAttributesInRange:NSMakeRange(0,paragraph.length) options:0 usingBlock:^(NSDictionary *attrs,NSRange range,BOOL *stop){
        (void)stop;
        NSTextAttachment *asset=attrs[NSAttachmentAttributeName];
        if (asset) {
            NSData *raw=asset.fileWrapper.isRegularFile ? asset.fileWrapper.regularFileContents : asset.contents;
            NSImage *image=raw ? [[NSImage alloc]initWithData:raw] : nil;
            NSBitmapImageRep *rep=image.TIFFRepresentation ? [NSBitmapImageRep imageRepWithData:image.TIFFRepresentation] : nil;
            NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
            NSString *alt=[attrs[@"BLImageDescription"] isKindOfClass:NSString.class] ? attrs[@"BLImageDescription"] : @"";
            if (png.length) [result appendFormat:@"<img alt=\"%@\" src=\"data:image/png;base64,%@\"/>",BLEditionHTML(alt),[png base64EncodedStringWithOptions:0]];
            else [result appendString:BLEditionHTML(alt)];
            return;
        }
        NSString *text=BLEditionHTML([paragraph.string substringWithRange:range]);
        NSFont *font=attrs[NSFontAttributeName]; NSFontTraitMask traits=font ? [NSFontManager.sharedFontManager traitsOfFont:font] : 0;
        if (traits&NSItalicFontMask) text=[NSString stringWithFormat:@"<em>%@</em>",text];
        if (traits&NSBoldFontMask) text=[NSString stringWithFormat:@"<strong>%@</strong>",text];
        NSString *url=[attrs[NSLinkAttributeName] description];
        if ([url hasPrefix:@"https://"] || [url hasPrefix:@"http://"] || [url hasPrefix:@"#"])
            text=[NSString stringWithFormat:@"<a href=\"%@\">%@</a>",BLEditionHTML(url),text];
        [result appendString:text];
    }];
    return result;
}
static NSData *BLReadingEdition(NSString *title,NSArray *sections) {
    NSMutableString *doc=[NSMutableString stringWithFormat:@"<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"/><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"/>"
        @"<title>%@</title><style>html{color:#23282b;background:#fbfaf7}body{margin:3rem auto;max-width:40rem;padding:0 1.6rem;font:1.18rem/1.6 Georgia,serif}"
        @"h1,h2,h3,h4,h5,h6{font-weight:400;line-height:1.2}nav,footer{font:1rem/1.6 system-ui,sans-serif}a{color:#195a85;text-underline-offset:.23em}"
        @"section{border-top:1px solid #d6d9db;margin-top:3rem;padding:2rem 0;scroll-margin-top:1rem}img{max-width:100%%}p{white-space:pre-wrap}"
        @"@media print{html{background:white;color:black}body{font:11pt/1.4 Georgia,serif;margin:0;max-width:none}section{break-before:page;border:none;padding:0;margin:0}nav,footer{display:none}a{color:inherit;text-decoration:none}p{orphans:3;widows:3}}</style></head><body>"
        @"<header id=\"top\"><h1>%@</h1></header><nav aria-label=\"Contents\">Left and right arrows change sections. Home opens the contents.<ol>",BLEditionHTML(title),BLEditionHTML(title)];
    NSUInteger n=0;for (NSDictionary *section in sections) [doc appendFormat:@"<li><a href=\"#s%lu\">%@</a></li>",++n,BLEditionHTML(section[@"title"])];
    [doc appendString:@"</ol></nav><main>"]; n=0;
    for (NSDictionary *section in sections) {
        n++;[doc appendFormat:@"<section tabindex=\"-1\" id=\"s%lu\"><h2>%@</h2>",n,BLEditionHTML(section[@"title"])];
        NSAttributedString *text=section[@"text"];
        [text.string enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByParagraphs usingBlock:^(NSString *s,NSRange r,NSRange all,BOOL *stop){
            (void)s;(void)all;(void)stop;
            NSInteger heading=r.length ? [[text attribute:NSParagraphStyleAttributeName atIndex:r.location effectiveRange:NULL] headerLevel] : 0;
            NSString *element=heading>0 ? [NSString stringWithFormat:@"h%ld",MIN(6,heading+2)] : @"p";
            [doc appendFormat:@"<%@>%@</%@>",element,BLEditionParagraph([text attributedSubstringFromRange:r]),element];
        }];
        if ([section[@"footnotes"] length]) [doc appendFormat:@"<aside>%@</aside>",BLEditionHTML(section[@"footnotes"])];
        [doc appendString:@"<footer>"];
        if (n>1) [doc appendFormat:@"<a href=\"#s%lu\">Previous</a> · ",n-1];
        [doc appendString:@"<a href=\"#top\">Contents</a>"];
        if (n<sections.count) [doc appendFormat:@" · <a href=\"#s%lu\">Next</a>",n+1];
        [doc appendString:@"</footer></section>"];
    }
    [doc appendString:@"</main><script>\n//<![CDATA[\n"
        @"document.addEventListener('keydown',function(e){if(e.altKey||e.ctrlKey||e.metaKey||e.shiftKey)return;"
        @"var a=Array.from(document.querySelectorAll('section')),i=a.findIndex(function(s){return '#'+s.id===location.hash});"
        @"if(e.key==='Home'){location.hash='top';return;}if(e.key!=='ArrowLeft'&&e.key!=='ArrowRight')return;"
        @"e.preventDefault();i+=e.key==='ArrowLeft'?-1:1;if(i<0){location.hash='top';return;}if(a[i]){location.hash=a[i].id;a[i].focus();}});\n//]]>\n</script></body></html>"];
    return [doc dataUsingEncoding:NSUTF8StringEncoding];
}
