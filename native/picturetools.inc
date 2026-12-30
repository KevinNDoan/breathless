- (void)showImageExport:(CGFloat)dpi {
    NSTextAttachment *attachment=self.currentAttributes[NSAttachmentAttributeName];
    BLImageCell *cell=(BLImageCell *)attachment.attachmentCell;
    if (![cell isKindOfClass:BLImageCell.class]) return;
    NSImage *image=cell.original ? [[NSImage alloc] initWithData:cell.original] : cell.image;
    if (!image.isValid) { NSBeep(); return; }
    NSSize size=cell.cellSize;
    NSInteger width=MAX(1,round(size.width*dpi/72)),height=MAX(1,round(size.height*dpi/72));
    if (width>18000 || height>18000 || width*height>32000000) {
        BLMessage(self.window,@"Choose a lower resolution",@"This image would exceed 32 megapixels."); return;
    }
    NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:width pixelsHigh:height bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    if (!rep) return;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    NSGraphicsContext.currentContext.imageInterpolation=NSImageInterpolationHigh;
    [image drawInRect:NSMakeRect(0,0,width,height) fromRect:NSZeroRect operation:NSCompositingOperationCopy fraction:1];
    [NSGraphicsContext restoreGraphicsState];
    rep.size=size;
    NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!png.length) { NSBeep(); return; }
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,470,350) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    NSString *bytes=[NSByteCountFormatter stringFromByteCount:png.length countStyle:NSByteCountFormatterCountStyleFile];
    panel.title=[NSString stringWithFormat:@"%ld × %ld pixels · %.0f dpi · %@",width,height,dpi,bytes];
    NSImage *preview=[[NSImage alloc] initWithData:png]; preview.size=NSMakeSize(width,height);
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(12,56,446,282)];
    scroll.hasHorizontalScroller=scroll.hasVerticalScroller=YES;
    NSImageView *picture=[NSImageView imageViewWithImage:preview];
    picture.frame=NSMakeRect(0,0,width,height);
    scroll.documentView=picture; [panel.contentView addSubview:scroll];
    NSButton *close=BLActionButton(@"Cancel",self,@selector(closeImagePreview:),NO);
    close.keyEquivalent=@"\e"; close.frame=NSMakeRect(254,12,92,32);
    [panel.contentView addSubview:close];
    NSButton *save=BLActionButton(@"Export PNG",self,@selector(acceptExportPreview:),YES);
    save.keyEquivalent=@"\r"; save.frame=NSMakeRect(350,12,108,32); [panel.contentView addSubview:save];
    [self.window beginSheet:panel completionHandler:^(NSModalResponse result){
        if (result!=NSModalResponseOK) return;
        NSSavePanel *destination=[NSSavePanel savePanel];
        destination.nameFieldStringValue=@"Illustration.png";
        destination.allowedContentTypes=@[UTTypePNG];
        [destination beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse action){
            if (action==NSModalResponseOK) {
                NSError *error=nil;
                if (![png writeToURL:destination.URL options:NSDataWritingAtomic error:&error])
                    BLMessage(self.window,@"Couldn’t export image",error.localizedDescription);
            }
        }];
    }];
}
- (void)acceptExportPreview:(NSButton *)button { [button.window.sheetParent endSheet:button.window returnCode:NSModalResponseOK]; }

- (void)captionFigure {
    if (!self.hasSelectedImage) return;
    NSRange image=self.selectedRange;
    BLTextPromptWithAction(self.window,@"Figure caption",@"Insert a numbered caption below the image.",@"",@"Insert",^(NSString *label){
        if (!label.length || !NSEqualRanges(image,self.selectedRange)) return;
        NSString *key=NSUUID.UUID.UUIDString;
        __block NSInteger index=1;
        [self.textStorage enumerateAttribute:@"BLFigure" inRange:NSMakeRange(0,image.location) options:0 usingBlock:^(id value,NSRange r,BOOL *stop){
            (void)r; (void)stop; if (value) index++;
        }];
        NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
        NSMutableParagraphStyle *p=[attrs[NSParagraphStyleAttributeName] mutableCopy];
        p.alignment=NSTextAlignmentCenter; p.paragraphSpacingBefore=4;
        attrs[NSParagraphStyleAttributeName]=p;
        attrs[NSFontAttributeName]=[NSFont systemFontOfSize:10];
        NSMutableAttributedString *result=[self.textStorage attributedSubstringFromRange:image].mutableCopy;
        [result addAttribute:@"BLFigure" value:key range:NSMakeRange(0,1)];
        [result addAttribute:@"BLKeepNext" value:@"yes" range:NSMakeRange(0,1)];
        [result appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:self.bodyAttributes]];
        attrs[@"BLFigureReference"]=key;
        [result appendAttributedString:[[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"Figure %ld",index] attributes:attrs]];
        [attrs removeObjectForKey:@"BLFigureReference"];
        BOOL needsBreak=NSMaxRange(image)<self.string.length && [self.string characterAtIndex:NSMaxRange(image)]!='\n';
        NSString *suffix=[NSString stringWithFormat:@"  %@",label];
        [result appendAttributedString:[[NSAttributedString alloc] initWithString:needsBreak ? [suffix stringByAppendingString:@"\n"] : suffix attributes:attrs]];
        [self replaceRange:image with:result name:@"Add Figure Caption"];
        [self refreshFigureReferences];
    });
}
- (NSArray *)figureKeys {
    NSMutableArray *keys=[NSMutableArray array];
    [self.textStorage enumerateAttribute:@"BLFigure" inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(id key,NSRange r,BOOL *stop){
        (void)stop;
        if (key && [self.textStorage attribute:NSAttachmentAttributeName atIndex:r.location effectiveRange:NULL]) [keys addObject:key];
    }];
    return keys;
}
- (void)refreshFigureReferences {
    NSArray *figures=self.figureKeys;
    NSAttributedString *snapshot=self.textStorage.copy;
    NSRange selected=self.selectedRange;
    [self.undoManager beginUndoGrouping];
    [snapshot enumerateAttribute:@"BLFigureReference" inRange:NSMakeRange(0,snapshot.length)
        options:NSAttributedStringEnumerationReverse usingBlock:^(NSString *key,NSRange range,BOOL *stop) {
        (void)stop;
        if (!key.length) return;
        NSUInteger index=[figures indexOfObject:key];
        NSString *number=index==NSNotFound ? @"Figure ?" : [NSString stringWithFormat:@"Figure %lu",index+1];
        NSString *existing=[snapshot.string substringWithRange:range];
        if ([existing isEqual:number] || ![existing hasPrefix:@"Figure "] ||
            [[existing substringFromIndex:7] rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"0123456789?"].invertedSet].length) return;
        NSDictionary *attrs=[snapshot attributesAtIndex:range.location effectiveRange:NULL];
        [self replaceRange:range with:[[NSAttributedString alloc] initWithString:number attributes:attrs] name:@"Number Figures"];
    }];
    [self.undoManager endUndoGrouping];
    if (NSMaxRange(selected)<=self.string.length) self.selectedRange=selected;
}

- (void)wrapPicture:(NSString *)mode gap:(NSInteger)gap {
    if (!self.hasSelectedImage || !self.editable) return;
    NSRange range=self.selectedRange;
    NSMutableAttributedString *picture=[[self.textStorage attributedSubstringFromRange:range] mutableCopy];
    NSRange one=NSMakeRange(0,1);
    NSParagraphStyle *style=self.currentAttributes[NSParagraphStyleAttributeName];
    BOOL floating=![mode isEqual:@"inline"];
    if (floating && style.textBlocks.count) { NSBeep(); return; }
    [picture removeAttribute:@"BLImageWrap" range:one];
    [picture removeAttribute:@"BLImageGap" range:one];
    NSUInteger offset=0;
    if (floating) {
        [picture addAttribute:@"BLImageWrap" value:mode range:one];
        [picture addAttribute:@"BLImageGap" value:@(MAX(0,MIN(36,gap))).stringValue range:one];
        if (range.location && ![NSCharacterSet.newlineCharacterSet characterIsMember:[self.string characterAtIndex:range.location-1]]) {
            NSString *key=NSUUID.UUID.UUIDString;
            [picture addAttribute:@"BLWrapBoundary" value:key range:one];
            NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
            attrs[@"BLWrapBoundary"]=key;
            if (style) attrs[NSParagraphStyleAttributeName]=style;
            [picture insertAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attrs] atIndex:0];
            offset=1;
        }
    } else {
        NSString *key=self.currentAttributes[@"BLWrapBoundary"];
        if (range.location && [self.string characterAtIndex:range.location-1]=='\n' &&
            [key isEqual:[self.textStorage attribute:@"BLWrapBoundary" atIndex:range.location-1 effectiveRange:NULL]]) {
            range.location--; range.length++;
        }
        [picture removeAttribute:@"BLWrapBoundary" range:one];
    }
    if ([self replaceRange:range with:picture name:@"Text Wrapping"]) {
        [self selectImageAtIndex:range.location+offset];
        self.needsDisplay=YES;
    }
}
- (void)updateWrapSlider:(NSSlider *)slider {
    [(NSTextField *)[slider.superview viewWithTag:774] setStringValue:[NSString stringWithFormat:@"%ld pt",slider.integerValue]];
}
- (void)showWrapSpacing {
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,376,110) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.title=@"Space around image";
    NSSlider *slider=[NSSlider sliderWithValue:[self.currentAttributes[@"BLImageGap"] integerValue] minValue:0 maxValue:36 target:self action:@selector(updateWrapSlider:)];
    slider.continuous=YES;
    slider.frame=NSMakeRect(20,66,274,24);
    [slider setAccessibilityLabel:@"Text margin in points"];
    NSTextField *label=[NSTextField labelWithString:@""];
    label.frame=NSMakeRect(300,67,60,20); label.tag=774;
    [panel.contentView addSubview:slider]; [panel.contentView addSubview:label];
    [self updateWrapSlider:slider];
    NSButton *close=BLActionButton(@"Cancel",self,@selector(closeImagePreview:),NO);
    close.keyEquivalent=@"\e"; close.frame=NSMakeRect(160,12,92,32);
    [panel.contentView addSubview:close];
    NSButton *save=BLActionButton(@"Apply",self,@selector(acceptExportPreview:),YES);
    save.keyEquivalent=@"\r"; save.frame=NSMakeRect(260,12,96,32); [panel.contentView addSubview:save];
    NSTextAttachment *selected=self.currentAttributes[NSAttachmentAttributeName];
    [self.window beginSheet:panel completionHandler:^(NSModalResponse result){
        if (result==NSModalResponseOK && self.currentAttributes[NSAttachmentAttributeName]==selected)
            [self wrapPicture:self.currentAttributes[@"BLImageWrap"] ?: @"square" gap:slider.integerValue];
    }];
}

- (void)addImageCommands:(NSMenu *)menu {
    if (!self.editable) return;
    NSDictionary *attrs=self.currentAttributes;
    [menu addItem:NSMenuItem.separatorItem];
    if (attrs[@"BLEquation"]) {
        writingItem(menu,self,@"Equation Baseline…",@"baseline",nil,NO);
        writingItem(menu,self,@"Center on Own Line",@"displayMath",nil,NO);
        return;
    }
    [menu addItemWithTitle:@"Figures" action:nil keyEquivalent:@""].submenu=self.figureTools;
    NSMenu *wrap=writingSubmenu(menu,@"Text Wrapping");
    NSString *mode=attrs[@"BLImageWrap"] ?: @"inline";
    BOOL outsideTable=![(NSParagraphStyle *)attrs[NSParagraphStyleAttributeName] textBlocks].count;
    writingItem(wrap,self,@"Inline",@"pictureFlow",@"inline",[mode isEqual:@"inline"]);
    writingItem(wrap,self,@"Square",@"pictureFlow",@"square",[mode isEqual:@"square"]).enabled=outsideTable;
    writingItem(wrap,self,@"Top and Bottom",@"pictureFlow",@"block",[mode isEqual:@"block"]).enabled=outsideTable;
    [wrap addItem:NSMenuItem.separatorItem];
    writingItem(wrap,self,@"Adjust Margin…",@"pictureGap",nil,NO).enabled=outsideTable && ![mode isEqual:@"inline"];
    writingItem(menu,self,@"Replace Image…",@"pictureReplace",nil,NO);
    if (!attrs[@"BLFigure"]) writingItem(menu,self,@"Add Figure Caption…",@"pictureCaption",nil,NO);
    NSMenu *export=writingSubmenu(menu,@"Export Image");
    for (NSNumber *dpi in @[@72,@144,@300,@600])
        writingItem(export,self,[NSString stringWithFormat:@"%@ dpi…",dpi],@"pictureExport",dpi,NO);
    if (attrs[@"BLPDFSource"]) writingItem(menu,self,@"Change PDF Page…",@"pdfPage",nil,NO);
    else {
        if (!attrs[@"BLDrawing"]) {
            writingItem(menu,self,@"Crop Image",@"pictureCrop",nil,NO).enabled=[self canAdjustPicture:self.selectedImageRect];
            writingItem(menu,self,@"Crop by Percentage…",@"pictureExact",nil,NO);
            writingItem(menu,self,@"Rotate Left",@"pictureTurn",@90,NO);
            writingItem(menu,self,@"Rotate Right",@"pictureTurn",@(-90),NO);
        }
        if (attrs[@"BLImageOriginal"]) {
            writingItem(menu,self,@"Preview Original…",@"picturePreview",nil,NO);
            writingItem(menu,self,@"Reset Crop & Rotation",@"pictureReset",nil,NO);
        }
    }
    [menu addItem:NSMenuItem.separatorItem];
    writingItem(menu,self,@"Alternative Text…",@"pictureAlt",nil,NO);
    writingItem(menu,self,@"Decorative Image",@"pictureDecoration",nil,attrs[@"BLImageDecorative"]!=nil);
    writingItem(menu,self,@"Preview Reading Order…",@"pictureOrder",nil,NO);
}

- (void)setPicture:(NSData *)bytes extension:(NSString *)ext changes:(NSDictionary *)changes title:(NSString *)title {
    NSTextAttachment *original=self.currentAttributes[NSAttachmentAttributeName];
    BLImageCell *cell=(BLImageCell *)original.attachmentCell;
    NSInteger width=[cell isKindOfClass:BLImageCell.class] ? cell.preferredWidth : 0;
    if (!width) width=MAX(32,MIN(2000,round(NSWidth(self.selectedImageRect))));
    [self setPicture:bytes extension:ext changes:changes title:title width:width];
}
- (void)setPicture:(NSData *)bytes extension:(NSString *)ext changes:(NSDictionary *)changes title:(NSString *)title width:(NSInteger)width {
    if (!self.hasSelectedImage || !self.editable || !bytes.length) { NSBeep(); return; }
    NSTextAttachment *picture=imageAttachment(bytes,ext,width);
    if (![picture.attachmentCell isKindOfClass:BLImageCell.class]) { NSBeep(); return; }
    [self transformRange:self.selectedRange name:title transform:^(NSMutableDictionary *attrs){
        [attrs removeObjectsForKeys:@[@"BLImageTurnBase",@"BLImageAngle"]];
        if (changes[@"BLImageOriginal"]==NSNull.null) [attrs removeObjectForKey:@"BLImageOriginalWidth"];
        for (NSString *key in changes) attrs[key]=changes[key]==NSNull.null ? nil : changes[key];
        attrs[NSAttachmentAttributeName]=picture;
    }];
}

- (void)insertPDFPage:(NSInteger)number data:(NSData *)source replace:(BOOL)replace {
    NSPDFImageRep *pdf=source.length ? [NSPDFImageRep imageRepWithData:source] : nil;
    NSData *single=illustrationPage(pdf,number-1);
    if (!single.length || !self.editable) { NSBeep(); return; }
    NSString *encoded=[source base64EncodedStringWithOptions:0];
    NSDictionary *changes=@{@"BLPDFSource":encoded,@"BLPDFPage":@(number).stringValue};
    if (replace) [self setPicture:single extension:@"pdf" changes:changes title:@"Change PDF Page"];
    else {
        NSMutableAttributedString *picture=[[NSAttributedString attributedStringWithAttachment:imageAttachment(single,@"pdf",0)] mutableCopy];
        NSMutableDictionary *attributes=self.typingAttributes.mutableCopy;
        [attributes removeObjectsForKeys:@[NSAttachmentAttributeName,NSLinkAttributeName,@"BLEquation",@"BLImageOriginal",@"BLImageDescription",@"BLImageDecorative"]];
        [attributes addEntriesFromDictionary:changes];
        [picture addAttributes:attributes range:NSMakeRange(0,1)];
        if ([self replaceRange:self.selectedRange with:picture name:@"Insert PDF Page"]) self.typingAttributes=self.bodyAttributes;
    }
}
- (void)choosePDFPage:(BOOL)replace {
    NSData *data=replace ? [[NSData alloc] initWithBase64EncodedString:self.currentAttributes[@"BLPDFSource"] options:0] :
        [NSPasteboard.generalPasteboard dataForType:NSPasteboardTypePDF];
    if (!replace && !data) {
        NSURL *file=[NSPasteboard.generalPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES,
            NSPasteboardURLReadingContentsConformToTypesKey:@[UTTypePDF.identifier]}].firstObject;
        if (file.isFileURL) data=[NSData dataWithContentsOfURL:file];
    }
    NSPDFImageRep *pdf=data.length ? [NSPDFImageRep imageRepWithData:data] : nil;
    if (!pdf.pageCount) { BLMessage(self.window,@"Paste a PDF page",@"Copy a PDF file or PDF page first."); return; }
    if (pdf.pageCount==1) { [self insertPDFPage:1 data:data replace:replace]; return; }
    NSString *hint=[NSString stringWithFormat:@"Choose a page from 1 to %ld. The original PDF stays in this document so you can change pages later.",pdf.pageCount];
    BLTextPromptWithAction(self.window,@"PDF page",hint,replace ? self.currentAttributes[@"BLPDFPage"] : @"1",
        replace ? @"Replace" : @"Insert",^(NSString *page){
            [self insertPDFPage:page.integerValue data:data replace:replace];
        });
}
- (void)editPicture:(NSInteger)degrees crop:(NSString *)edges {
    NSDictionary *attrs=self.currentAttributes;
    NSTextAttachment *original=attrs[NSAttachmentAttributeName];
    NSData *source=original.fileWrapper.regularFileContents;
    if (!self.hasSelectedImage || !source.length || !self.editable || (!degrees && !edges)) return;
    // Render consecutive turns from one unrotated source. Turning back
    // should not compound interpolation or grow transparent corner pixels.
    NSData *base=source;
    if (!edges && attrs[@"BLImageAngle"]) {
        NSString *encoded=attrs[@"BLImageTurnBase"] ?: attrs[@"BLImageOriginal"];
        base=encoded ? [[NSData alloc] initWithBase64EncodedString:encoded options:0] : nil;
        if (!base.length) { NSBeep(); return; }
        degrees=([attrs[@"BLImageAngle"] integerValue]%360+degrees)%360;
    }
    NSData *data=(!degrees && !edges) ? base : changedPicture([[NSImage alloc] initWithData:base],degrees,edges);
    if (!data) {
        BLMessage(self.window,@"Couldn’t edit this picture",edges ?
            @"Enter four percentages that leave at least one pixel in each direction. The picture must be at most 32 megapixels." :
            @"The rotated image exceeds the 32-megapixel editing limit or could not be read.");
        return;
    }
    NSDictionary *before=pixelInfo(source),*after=pixelInfo(data);
    CGFloat oldWidth=printedResolution(before,72),newWidth=printedResolution(after,72);
    if (edges && oldWidth==newWidth && [before[@"PixelHeight"] isEqual:after[@"PixelHeight"]]) return;
    BLImageCell *cell=(BLImageCell *)original.attachmentCell;
    // The layout may have scaled a turned image down to the available
    // line width. Reversing that turn should recover the pre-fit dimensions.
    CGFloat width=!edges && attrs[@"BLImageAngle"] ? cell.cellSize.width : NSWidth(self.selectedImageRect);
    if (oldWidth>0 && newWidth>0) width*=newWidth/oldWidth;
    NSMutableDictionary *changes=[NSMutableDictionary dictionary];
    NSString *saved=attrs[@"BLImageOriginal"] ?: [source base64EncodedStringWithOptions:0];
    changes[@"BLImageOriginal"]=saved;
    changes[@"BLImageOriginalWidth"]=attrs[@"BLImageOriginalWidth"] ?: @(cell.preferredWidth).stringValue;
    if (degrees) {
        changes[@"BLImageAngle"]=@(degrees).stringValue;
        if (attrs[@"BLImageAngle"]) changes[@"BLImageTurnBase"]=attrs[@"BLImageTurnBase"];
        else if (attrs[@"BLImageOriginal"]) changes[@"BLImageTurnBase"]=[source base64EncodedStringWithOptions:0];
    }
    NSString *extension=(data.length>2 && ((const unsigned char *)data.bytes)[0]==0xff) ? @"jpg" : @"png";
    [self setPicture:data extension:extension changes:changes title:edges ? @"Crop Image" : @"Rotate Image"
               width:MAX(1,MIN(2000,round(width)))];
}
- (void)displayEquation {
    NSRange range=self.selectedRange;
    NSMutableAttributedString *display=[[self.textStorage attributedSubstringFromRange:range] mutableCopy];
    NSMutableParagraphStyle *center=[self.currentAttributes[NSParagraphStyleAttributeName] mutableCopy] ?: [bodyParagraph() mutableCopy];
    center.alignment=NSTextAlignmentCenter;
    [display addAttribute:NSParagraphStyleAttributeName value:center range:NSMakeRange(0,1)];
    [display removeAttribute:NSBaselineOffsetAttributeName range:NSMakeRange(0,1)];
    NSCharacterSet *breaks=NSCharacterSet.newlineCharacterSet;
    if (NSMaxRange(range)==self.string.length || ![breaks characterIsMember:[self.string characterAtIndex:NSMaxRange(range)]])
        [display appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:@{NSParagraphStyleAttributeName:center}]];
    BOOL leading=range.location && ![breaks characterIsMember:[self.string characterAtIndex:range.location-1]];
    if (leading) [display insertAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:self.bodyAttributes] atIndex:0];
    if ([self replaceRange:range with:display name:@"Display Equation"]) self.selectedRange=NSMakeRange(range.location+leading,1);
}
- (void)runImageCommand:(NSMenuItem *)item {
    NSString *key=item.identifier;
    if (!self.editable) return;
    if ([key isEqual:@"renumberFigures"]) { [self refreshFigureReferences]; return; }
    if ([key isEqual:@"linkFigure"]) {
        NSMutableDictionary *attrs=self.typingAttributes.mutableCopy;
        [attrs removeObjectForKey:NSAttachmentAttributeName]; attrs[@"BLFigureReference"]=item.representedObject;
        [self replaceRange:self.selectedRange with:[[NSAttributedString alloc] initWithString:item.title attributes:attrs] name:@"Insert Figure Reference"];
        [attrs removeObjectForKey:@"BLFigureReference"]; self.typingAttributes=attrs;
        return;
    }
    if ([key isEqual:@"pdfPaste"]) { [self choosePDFPage:NO]; return; }
    if (!self.hasSelectedImage) return;
    NSDictionary *attr=self.currentAttributes;
    if ([key isEqual:@"pictureFlow"]) [self wrapPicture:item.representedObject gap:attr[@"BLImageGap"] ? [attr[@"BLImageGap"] integerValue] : 8];
    else if ([key isEqual:@"pictureGap"]) [self showWrapSpacing];
    else if ([key isEqual:@"pictureExport"]) [self showImageExport:[item.representedObject doubleValue]];
    else if ([key isEqual:@"pictureCaption"]) [self captionFigure];
    else if ([key isEqual:@"baseline"]) {
        BLTextPromptWithAction(self.window,@"Equation baseline",@"Vertical offset in points, from −72 to 72. Positive values raise the equation.",
            [attr[NSBaselineOffsetAttributeName] stringValue] ?: @"0",@"Apply",^(NSString *text){
            NSScanner *s=[NSScanner scannerWithString:text]; double value;
            if (![s scanDouble:&value] || !s.isAtEnd || !isfinite(value) || fabs(value)>72) { NSBeep(); return; }
            [self transformRange:self.selectedRange name:@"Equation Baseline" transform:^(NSMutableDictionary *a){
                a[NSBaselineOffsetAttributeName]=@(value);
            }];
        });
    } else if ([key isEqual:@"displayMath"]) [self displayEquation];
    else if ([key isEqual:@"pdfPage"]) [self choosePDFPage:YES];
    else if ([key isEqual:@"pictureReplace"]) {
        NSOpenPanel *panel=[NSOpenPanel openPanel];
        panel.allowedContentTypes=@[UTTypeImage];
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse outcome){
            if (outcome!=NSModalResponseOK || !panel.URL.isFileURL) return;
            NSData *bytes=[NSData dataWithContentsOfURL:panel.URL];
            [self setPicture:bytes extension:panel.URL.pathExtension changes:@{@"BLImageOriginal":NSNull.null,@"BLImageFile":panel.URL.lastPathComponent,@"BLImageFamily":NSNull.null,@"BLImageLink":NSNull.null,@"BLDrawing":NSNull.null,@"BLDrawingBase":NSNull.null,
                @"BLPDFSource":NSNull.null,@"BLPDFPage":NSNull.null} title:@"Replace Image"];
        }];
    } else if ([key isEqual:@"pictureAlt"]) {
        BLTextPrompt(self.window,@"Alternative text",@"Describe the essential content of the image.",attr[@"BLImageDescription"] ?: @"",^(NSString *text){
            [self transformRange:self.selectedRange name:@"Alternative Text" transform:^(NSMutableDictionary *a) {
                a[@"BLImageDescription"]=text.length ? text : nil;
                [a removeObjectForKey:@"BLImageDecorative"];
            }];
        });
    } else if ([key isEqual:@"pictureDecoration"]) {
        [self transformRange:self.selectedRange name:@"Decorative Image" transform:^(NSMutableDictionary *a){
            a[@"BLImageDecorative"]=a[@"BLImageDecorative"] ? nil : @"yes";
        }];
    } else if ([key isEqual:@"pictureOrder"]) {
        NSRange range=self.selectedRange;
        NSUInteger from=range.location>80 ? range.location-80 : 0, to=MIN(self.string.length,NSMaxRange(range)+80);
        NSString *before=[self.string substringWithRange:[self.string rangeOfComposedCharacterSequencesForRange:NSMakeRange(from,range.location-from)]];
        NSString *after=[self.string substringWithRange:[self.string rangeOfComposedCharacterSequencesForRange:NSMakeRange(NSMaxRange(range),to-NSMaxRange(range))]];
        NSString *description=attr[@"BLImageDecorative"] ? @"" : attr[@"BLImageDescription"] ?: @"[Unlabeled image]";
        BLMessage(self.window,@"Reading order",[NSString stringWithFormat:@"%@ %@ %@",passage(before),description,passage(after)]);
    } else if ([key isEqual:@"pictureTurn"]) [self editPicture:[item.representedObject integerValue] crop:nil];
    else if ([key isEqual:@"pictureCrop"]) [self beginPictureCrop];
    else if ([key isEqual:@"pictureExact"]) {
        BLTextPromptWithAction(self.window,@"Crop by percentage",@"Enter the percentage to trim from the top, right, bottom and left, in that order. For example, 0, 10, 0, 10 trims both sides.",
            @"0, 0, 0, 0",@"Crop",^(NSString *crop){ [self editPicture:0 crop:crop]; });
    } else if (attr[@"BLImageOriginal"]) {
        NSData *original=[[NSData alloc] initWithBase64EncodedString:attr[@"BLImageOriginal"] options:0];
        NSImage *image=original ? [[NSImage alloc] initWithData:original] : nil;
        if (!image.isValid) { NSBeep(); return; }
        if ([key isEqual:@"pictureReset"]) {
            NSString *extension=([original length] >= 4 && !memcmp(original.bytes,"%PDF",4)) ? @"pdf" : (original.length && ((const unsigned char *)original.bytes)[0]==0xff ? @"jpg" : @"png");
            NSInteger width=attr[@"BLImageOriginalWidth"] ? [attr[@"BLImageOriginalWidth"] integerValue] : round(NSWidth(self.selectedImageRect));
            [self setPicture:original extension:extension changes:@{@"BLImageOriginal":NSNull.null,@"BLDrawing":NSNull.null,
                @"BLDrawingBase":NSNull.null} title:@"Reset Crop & Rotation" width:width];
        } else if ([key isEqual:@"picturePreview"]) {
            NSPanel *panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,560,432) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
            panel.title=@"Original image";
            NSImageView *preview=[NSImageView imageViewWithImage:image];
            preview.frame=NSMakeRect(12,56,536,364);
            preview.imageScaling=NSImageScaleProportionallyDown;
            [panel.contentView addSubview:preview];
            NSButton *close=BLActionButton(@"Done",self,@selector(closeImagePreview:),YES);
            close.keyEquivalent=@"\r";
            close.frame=NSMakeRect(450,10,98,32);
            [panel.contentView addSubview:close];
            [self.window beginSheet:panel completionHandler:nil];
        }
    }
}
- (void)closeImagePreview:(NSButton *)button { [button.window.sheetParent endSheet:button.window returnCode:NSModalResponseCancel]; }
