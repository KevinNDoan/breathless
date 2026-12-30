// Re-open the stored members emitted by epubArchive. Proofing uses exactly
// the bytes to be saved, with no WebView, scripts or external resources.
static NSDictionary *proofMembers(NSData *data) {
    if (data.length<30) return nil;
    const unsigned char *p=data.bytes; NSUInteger offset=0;
    NSMutableDictionary *members=[NSMutableDictionary dictionary];
    while (data.length-offset>=30 && OSReadLittleInt32(p,offset)==0x04034b50) {
        NSUInteger count=OSReadLittleInt32(p,offset+18), n=OSReadLittleInt16(p,offset+26), extra=OSReadLittleInt16(p,offset+28);
        if (OSReadLittleInt16(p,offset+8) || OSReadLittleInt16(p,offset+6) || OSReadLittleInt32(p,offset+22)!=count ||
            n+extra+count>data.length-offset-30) return nil;
        NSString *path=[[NSString alloc] initWithBytes:p+offset+30 length:n encoding:NSUTF8StringEncoding];
        if (!path.length || members[path]) return nil;
        NSUInteger start=offset+30+n+extra;
        if (crc32(0,p+start,(uInt)count)!=OSReadLittleInt32(p,offset+14)) return nil;
        members[path]=[data subdataWithRange:NSMakeRange(start,count)]; offset=start+count;
    }
    if (data.length-offset<22 || OSReadLittleInt32(p,offset)!=0x02014b50 || OSReadLittleInt32(p,data.length-22)!=0x06054b50 ||
        OSReadLittleInt32(p,data.length-6)!=offset || ![members[@"mimetype"] isEqual:utf8(@"application/epub+zip")]) return nil;
    return members;
}
static void proofMarkup(NSXMLNode *node,NSDictionary *files,NSMutableAttributedString *body,NSDictionary *attributes,CGFloat width,NSMutableOrderedSet *warnings) {
    if (node.kind==NSXMLTextKind) {
        NSString *s=node.stringValue ?: @"";
        for (NSString *word in [s componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) {
            if (word.length>5 && [word sizeWithAttributes:attributes].width>width) {
                [warnings addObject:word.length>40 ? [[word substringToIndex:40] stringByAppendingString:@"…"] : word];
            }
        }
        [body appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:attributes]]; return;
    }
    if (node.kind!=NSXMLElementKind) return;
    NSXMLElement *element=(NSXMLElement *)node; NSString *tag=element.localName;
    NSMutableDictionary *style=attributes.mutableCopy;
    NSFont *font=attributes[NSFontAttributeName]; NSFontManager *fm=NSFontManager.sharedFontManager;
    if ([tag isEqual:@"h1"]) style[NSFontAttributeName]=[fm convertFont:font toSize:font.pointSize*1.6];
    if ([tag isEqual:@"em"]) style[NSFontAttributeName]=[fm convertFont:font toHaveTrait:NSItalicFontMask];
    if ([tag isEqual:@"strong"]) style[NSFontAttributeName]=[fm convertFont:font toHaveTrait:NSBoldFontMask];
    if ([tag isEqual:@"u"]) style[NSUnderlineStyleAttributeName]=@1;
    if ([tag isEqual:@"img"]) {
        NSString *path=[element attributeForName:@"src"].stringValue;
        NSData *data=path ? files[path] : nil;
        NSImage *image=data ? [[NSImage alloc] initWithData:data] : nil;
        if (!image.isValid || image.size.width<1 || image.size.height<1) { [warnings addObject:@"Unreadable image"]; return; }
        if (image.size.width>width) image.size=NSMakeSize(width,width*image.size.height/image.size.width);
        NSTextAttachment *a=[NSTextAttachment new]; a.attachmentCell=[[NSTextAttachmentCell alloc] initImageCell:image];
        [body appendAttributedString:[NSAttributedString attributedStringWithAttachment:a]];
    }
    for (NSXMLNode *child in element.children) proofMarkup(child,files,body,style,width,warnings);
    if ([@[@"h1",@"p",@"br",@"aside"] containsObject:tag])
        [body appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attributes]];
}
static NSAttributedString *ebookProof(NSDictionary *files,CGFloat width,CGFloat size,NSMutableOrderedSet *warnings) {
    if (!files[@"book.opf"] || width<180 || width>2000 || size<6 || size>64) return nil;
    NSXMLDocument *opf=[[NSXMLDocument alloc] initWithData:files[@"book.opf"] options:NSXMLNodeLoadExternalEntitiesNever error:NULL];
    NSMutableDictionary *manifest=[NSMutableDictionary dictionary];
    for (NSXMLElement *item in [opf nodesForXPath:@"//*[local-name()='manifest']/*[local-name()='item']" error:NULL]) {
        NSString *key=[item attributeForName:@"id"].stringValue,*path=[item attributeForName:@"href"].stringValue;
        if (key.length && path.length) manifest[key]=path;
    }
    NSMutableAttributedString *text=[NSMutableAttributedString new];
    for (NSXMLElement *item in [opf nodesForXPath:@"//*[local-name()='spine']/*[local-name()='itemref']" error:NULL]) {
        NSString *path=manifest[[item attributeForName:@"idref"].stringValue ?: @""];
        if (!path || !files[path]) return nil;
        NSXMLDocument *chapter=[[NSXMLDocument alloc] initWithData:files[path] options:NSXMLNodeLoadExternalEntitiesNever error:NULL];
        NSXMLElement *article=(id)[chapter nodesForXPath:@"//*[local-name()='body']" error:NULL].firstObject;
        if (!article) return nil;
        NSMutableParagraphStyle *p=[NSMutableParagraphStyle new]; p.paragraphSpacing=size*.55; p.lineHeightMultiple=1.18;
        NSFont *font=[NSFont fontWithName:@"Georgia" size:size] ?: bookFont(size);
        NSDictionary *style=@{NSFontAttributeName:font,NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:p};
        proofMarkup(article,files,text,style,width-32,warnings);
        [text appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n\n" attributes:style]];
    }
    return text.length ? text : nil;
}
@interface BLEpubReader : NSPanel
@property (strong) NSDictionary *members;
@property (strong) NSScrollView *scroll;
@property (strong) NSTextView *viewer;
@property (strong) NSTextField *summary;
@property NSInteger widthIndex,pointSize;
@end
@implementation BLEpubReader
- (void)render {
    CGFloat width=[@[@320,@480,@768][self.widthIndex] doubleValue];
    NSMutableOrderedSet *warnings=[NSMutableOrderedSet orderedSet];
    NSAttributedString *body=ebookProof(self.members,width,self.pointSize,warnings);
    if (!body) { self.summary.stringValue=@"The EPUB could not be reopened."; return; }
    NSPoint origin=self.scroll.contentView.bounds.origin;
    CGFloat fraction=origin.y/MAX(1,NSHeight(self.viewer.frame));
    self.viewer.maxSize=NSMakeSize(width,CGFLOAT_MAX);
    [self.viewer setFrameSize:NSMakeSize(width,NSHeight(self.scroll.bounds))];
    self.viewer.textContainer.containerSize=NSMakeSize(width-32,CGFLOAT_MAX);
    [self.viewer.textStorage setAttributedString:body];
    [self.viewer.layoutManager ensureLayoutForTextContainer:self.viewer.textContainer];
    CGFloat height=NSHeight([self.viewer.layoutManager usedRectForTextContainer:self.viewer.textContainer])+32;
    [self.viewer setFrameSize:NSMakeSize(width,MAX(height,NSHeight(self.scroll.bounds)))];
    NSRect frame=self.scroll.frame;
    frame.size.width=MIN(width,NSWidth(self.contentView.bounds)-32);
    frame.origin.x=(NSWidth(self.contentView.bounds)-frame.size.width)/2; self.scroll.frame=frame;
    [self.viewer scrollPoint:NSMakePoint(0,MAX(0,fraction*height))];
    NSString *status=warnings.count ? [NSString stringWithFormat:@"%lu possible overflows   ·   %@",warnings.count,warnings[0]] : @"No overwide words detected";
    self.summary.stringValue=[NSString stringWithFormat:@"%.0f pt width    ·    %ld pt text    ·    %@",width,self.pointSize,status];
    self.summary.toolTip=[warnings.array componentsJoinedByString:@"\n"];
}
- (void)pressed:(NSButton *)button {
    if (button.tag>=5) { [self.sheetParent endSheet:self returnCode:button.tag==5 ? NSModalResponseOK : NSModalResponseCancel]; return; }
    if (button.tag<3) self.widthIndex=button.tag;
    else self.pointSize=MAX(10,MIN(32,self.pointSize+(button.tag==3 ? -2 : 2)));
    [self render];
}
- (instancetype)initFor:(BLPublication *)book window:(NSWindow *)window {
    CGFloat w=MIN(846,NSWidth(window.contentView.bounds)-24),h=MIN(690,NSHeight(window.contentView.bounds)-34);
    if (!(self=[super initWithContentRect:NSMakeRect(0,0,w,h) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO])) return nil;
    self.title=@"EPUB proof"; self.members=proofMembers(book.finishedData); self.widthIndex=1; self.pointSize=16;
    if (!self.members) return nil;
    self.scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(16,55,w-32,h-109)];
    self.scroll.hasVerticalScroller=YES; self.scroll.hasHorizontalScroller=YES; self.scroll.autohidesScrollers=YES; self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    self.viewer=[[NSTextView alloc] initWithFrame:self.scroll.bounds];
    self.viewer.editable=NO; self.viewer.selectable=YES;
    self.viewer.textContainerInset=NSMakeSize(16,16); self.viewer.textContainer.lineFragmentPadding=0;
    self.viewer.textContainer.widthTracksTextView=NO; self.viewer.verticallyResizable=YES; self.viewer.horizontallyResizable=NO;
    self.viewer.autoresizingMask=NSViewNotSizable; self.scroll.documentView=self.viewer; [self.contentView addSubview:self.scroll];
    self.summary=[NSTextField labelWithString:@""]; self.summary.frame=NSMakeRect(16,16,w-208,22); self.summary.lineBreakMode=NSLineBreakByTruncatingTail;
    [self.contentView addSubview:self.summary];
    NSArray *names=@[@"Phone",@"Compact",@"Tablet",@"A−",@"A+",@"Save…",@"Cancel"];
    CGFloat step=MIN(93,(w-30)/5);
    for (NSInteger i=0;i<7;i++) {
        NSButton *btn=BLActionButton(names[i],self,@selector(pressed:),i==5); btn.tag=i;
        btn.frame=i<5 ? NSMakeRect(15+i*step,h-43,step-5,30) : NSMakeRect(w-100-(i-5)*90,12,84,32);
        if (i==6) btn.keyEquivalent=@"\e";
        [self.contentView addSubview:btn];
    }
    [self render]; return self.viewer.string.length ? self : nil;
}
@end
