- (NSArray *)placedFigures {
    [self finishIdlePagination];
    NSMutableArray *out=[NSMutableArray array];
    NSArray *sheets=self.usesSectionLayout ? [self compose:self.textStorage size:[self.paperAttributes[NSPaperSizeDocumentAttribute] sizeValue] margins:self.paperMargins sections:[NSMutableArray array]] : nil;
    [self.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0,self.string.length) options:0 usingBlock:^(NSTextAttachment *a,NSRange run,BOOL *stop){
        (void)stop;
        if (![a.attachmentCell isKindOfClass:BLImageCell.class] || !a.fileWrapper.isRegularFile) return;
        for (NSUInteger i=run.location;i<NSMaxRange(run);i++) {
            NSDictionary *attrs=[self.textStorage attributesAtIndex:i effectiveRange:NULL];
            if (attrs[@"BLEquation"]) continue;
            NSData *source=sourceOfPicture(attrs),*render=a.fileWrapper.regularFileContents;
            if (!source.length || !render.length) continue;
            NSRange glyphs=[self.layoutManager glyphRangeForCharacterRange:NSMakeRange(i,1) actualCharacterRange:NULL];
            NSRect bounds=[self.layoutManager boundingRectForGlyphRange:glyphs inTextContainer:self.textContainer];
            NSSize size=[a.attachmentCell cellSize];
            if (NSWidth(bounds)>1 && NSWidth(bounds)<size.width) { size.height*=NSWidth(bounds)/MAX(1,size.width); size.width=NSWidth(bounds); }
            NSDictionary *meta=pixelInfo(render);
            NSInteger page=sheets.count ? [self printedPage:i inSheets:sheets] :
                self.paperSize.height ? (NSInteger)floor(NSMinY(bounds)/(self.paperSize.height+pageGap))+1 : 1;
            NSString *name=[attrs[@"BLImageFile"] lastPathComponent] ?: a.fileWrapper.preferredFilename ?: @"Image";
            CGFloat dpi=printedResolution(meta,size.width);
            NSInteger target=self.publicationOptions[@"resolution"] ? [self.publicationOptions[@"resolution"] integerValue] : 150;
            NSString *resolution=dpi>0 ? [NSString stringWithFormat:@"%.0f ppi",dpi] : @"Vector or unknown";
            NSString *label=[NSString stringWithFormat:@"Page %ld   ·   %.0f × %.0f pt   ·   %@",page,size.width,size.height,resolution];
            NSString *profile=meta[@"ProfileName"] ?: meta[@"ColorModel"] ?: @"No embedded color profile";
            [out addObject:@{@"name":name,@"dimensions":label,@"width":@(size.width),@"height":@(size.height),
                             @"index":@(i),@"page":@(page),@"resolution":@(dpi),@"low":@(dpi>0 && dpi<target),@"profile":profile,
                             @"source":source,@"render":render,@"link":attrs[@"BLImageLink"] ?: @""}];
        }
    }];
    return out;
}
- (NSArray *)imageGroups {
    NSMutableDictionary<NSData *,NSMutableArray *> *groups=[NSMutableDictionary dictionary];
    for (NSDictionary *record in self.placedFigures) {
        NSData *bytes=record[@"source"];
        if (!groups[bytes]) groups[bytes]=[NSMutableArray array];
        [groups[bytes] addObject:record];
    }
    NSMutableArray *duplicates=[NSMutableArray array];
    for (NSArray *group in groups.allValues) if (group.count>1) [duplicates addObject:group];
    return duplicates;
}
- (void)consolidateFigures:(NSArray *)groups {
    [self.undoManager beginUndoGrouping];
    for (NSArray *group in groups) {
        NSString *master=NSUUID.UUID.UUIDString;
        NSMutableDictionary<NSNumber *,NSTextAttachment *> *copies=[NSMutableDictionary dictionary];
        for (NSDictionary *record in group) {
            NSUInteger i=[record[@"index"] unsignedIntegerValue];
            if (i>=self.string.length || ![sourceOfPicture([self.textStorage attributesAtIndex:i effectiveRange:NULL]) isEqual:record[@"source"]]) continue;
            [self transformRange:NSMakeRange(i,1) name:@"Consolidate Picture Sources" transform:^(NSMutableDictionary *attrs){
                attrs[@"BLImageFamily"]=master;
                NSTextAttachment *a=attrs[NSAttachmentAttributeName];
                if (![a.fileWrapper.regularFileContents isEqual:record[@"source"]]) return;
                NSNumber *width=@([(BLImageCell *)a.attachmentCell preferredWidth]);
                if (!copies[width]) copies[width]=a;
                attrs[NSAttachmentAttributeName]=copies[width];
            }];
        }
    }
    [self.undoManager endUndoGrouping];
}
- (BOOL)saveOriginals:(NSArray *)figures folder:(NSURL *)folder error:(NSError **)error {
    if (!folder.isFileURL || !figures.count) return NO;
    NSFileManager *fm=NSFileManager.defaultManager;
    if (![fm createDirectoryAtURL:folder withIntermediateDirectories:NO attributes:nil error:error]) return NO;
    NSMutableArray *manifest=[NSMutableArray array];
    for (NSDictionary *f in figures) {
        NSString *filename=[f[@"name"] lastPathComponent];
        if (!filename.length || [filename isEqual:@"."] || [filename isEqual:@".."]) filename=@"Image";
        NSString *name=[NSString stringWithFormat:@"%04lu-%@",manifest.count+1,filename];
        NSURL *url=[folder URLByAppendingPathComponent:name isDirectory:NO];
        if (![f[@"source"] writeToURL:url options:NSDataWritingWithoutOverwriting error:error]) return NO;
        NSMutableDictionary *row=f.mutableCopy;
        [row removeObjectsForKeys:@[@"source",@"render",@"link"]];
        row[@"file"]=name; [manifest addObject:row];
    }
    NSData *data=[NSJSONSerialization dataWithJSONObject:manifest options:NSJSONWritingPrettyPrinted error:error];
    return [data writeToURL:[folder URLByAppendingPathComponent:@"manifest.json"] options:NSDataWritingWithoutOverwriting error:error];
}
- (BOOL)linkFile:(NSURL *)url update:(BOOL)update {
    if (!url.isFileURL || !self.editable) return NO;
    NSData *bytes=[NSData dataWithContentsOfURL:url];
    if (!bytes.length || ![[[NSImage alloc] initWithData:bytes] isValid]) return NO;
    NSString *extension=url.pathExtension.lowercaseString;
    if (![@[@"png",@"jpeg",@"jpg",@"tif",@"tiff",@"heic",@"gif",@"webp",@"bmp"] containsObject:extension]) return NO;
    NSDictionary *changes=@{@"BLImageLink":url.path,@"BLImageFile":url.lastPathComponent,@"BLImageOriginal":NSNull.null,@"BLImageFamily":NSNull.null};
    if (update && self.hasSelectedImage) [self setPicture:bytes extension:extension changes:changes title:@"Refresh Linked Picture"];
    else {
        NSUInteger at=self.selectedRange.location;
        if (![self insertImageData:bytes extension:extension]) return NO;
        [self transformRange:NSMakeRange(at,1) name:@"Link Original" transform:^(NSMutableDictionary *a){ a[@"BLImageLink"]=url.path; a[@"BLImageFile"]=url.lastPathComponent; }];
    }
    return YES;
}
- (void)updateLinkedImage:(BOOL)restore {
    NSOpenPanel *picker=[NSOpenPanel openPanel]; picker.canChooseDirectories=NO; picker.allowedContentTypes=@[UTTypeImage];
    picker.prompt=restore ? @"Relink" : @"Insert";
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
        if (result==NSModalResponseOK && ![self linkFile:picker.URL update:restore])
            BLMessage(self.window,@"Unreadable image",@"Choose a PNG, JPEG, TIFF, HEIC, WEBP, GIF or BMP file.");
    }];
}
- (void)reviewLinks {
    NSArray *links=[self.placedFigures filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *record, NSDictionary *bindings){ (void)bindings; return [record[@"link"] length]>0; }]];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *link in links) [rows addObject:@[link[@"name"],link[@"link"]]];
    BLReviewRows(self.window,@"Linked originals",@"Select a local image to refresh or embed the stored copy.",rows,@"Review",NO,^(NSIndexSet *set){
        if (set.firstIndex>=links.count) return;
        NSDictionary *image=links[set.firstIndex];
        [self selectImageAtIndex:[image[@"index"] unsignedIntegerValue]];
        NSString *path=image[@"link"];
        BOOL exists=[NSFileManager.defaultManager fileExistsAtPath:path];
        BLChoice(self.window,exists ? @"Refresh from disk?" : @"Original moved",path,exists ? @"Refresh" : @"Relink…",@"Embed Copy",^(BOOL refresh){
            if (!refresh) [self transformRange:self.selectedRange name:@"Embed Picture" transform:^(NSMutableDictionary *a){ a[@"BLImageLink"]=nil; }];
            else if (!exists) [self updateLinkedImage:YES];
            else if (![self linkFile:[NSURL fileURLWithPath:path] update:YES]) BLMessage(self.window,@"Could not refresh",@"The embedded copy has been kept.");
        });
    });
}
- (NSMenu *)figureTools {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    NSArray *labels=@[@"Image Contact Sheet…",@"Consolidate Originals…",@"Insert Linked Picture…",@"Review Linked Pictures…",@"Extract Embedded Originals…",@"Resolution Warning…"];
    for (NSUInteger i=0;i<labels.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:labels[i] action:@selector(figureAction:) keyEquivalent:@""];
        item.tag=i; item.target=self;
        item.enabled=i==2 || i==5 || [self.string containsString:@"\ufffc"];
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSArray *studio=@[@"Clean Up Scan…",@"Vector Diagram…",@"Callouts & Legend…",@"Grayscale & Color Warnings…",@"Calibrated Scale Bar…",@"Preview Paper Colors…"];
    for (NSUInteger i=0;i<studio.count;i++) {
        NSMenuItem *item=[menu addItemWithTitle:studio[i] action:@selector(studioAction:) keyEquivalent:@""];
        item.tag=i+6; item.target=self;
        item.enabled=i==1 || (self.hasSelectedImage && !self.currentAttributes[@"BLEquation"]);
    }
    return menu;
}
- (void)figureAction:(NSMenuItem *)sender {
    if (sender.tag==0) {
        NSArray *all=self.placedFigures;
        if (!all.count) { BLMessage(self.window,@"Contact sheet",@"There are no pictures in this document."); return; }
        [[BLPictureIndex new] present:self.window figures:all select:^(NSUInteger i){ [self selectImageAtIndex:i]; [self scrollRangeToVisible:self.selectedRange]; }];
    } else if (sender.tag==1) {
        NSArray *groups=self.imageGroups; NSMutableArray *rows=[NSMutableArray array];
        for (NSArray *g in groups) [rows addObject:@[g.firstObject[@"name"],[NSString stringWithFormat:@"%lu placements with identical source bytes",g.count]]];
        BLReviewRows(self.window,@"Consolidate identical sources",@"Each placement keeps its own crop, size and caption.",rows,@"Consolidate",YES,^(NSIndexSet *indices){
            [self consolidateFigures:[groups objectsAtIndexes:indices]];
        });
    } else if (sender.tag==2) [self updateLinkedImage:NO];
    else if (sender.tag==3) [self reviewLinks];
    else if (sender.tag==4) {
        NSOpenPanel *panel=[NSOpenPanel openPanel]; panel.canChooseDirectories=YES; panel.canChooseFiles=NO; panel.prompt=@"Extract";
        panel.message=@"A new Originals folder is created here with a JSON manifest.";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result){
            if (result!=NSModalResponseOK) return;
            NSError *error=nil;
            if (![self saveOriginals:self.placedFigures folder:[panel.URL URLByAppendingPathComponent:@"Originals" isDirectory:YES] error:&error])
                BLMessage(self.window,@"Could not extract originals",error.localizedDescription ?: @"Check the destination.");
        }];
    } else if (sender.tag==5) BLTextPrompt(self.window,@"Printed resolution",@"Warn below this many pixels per inch. Set 0 to disable.",self.publicationOptions[@"resolution"] ?: @"150",^(NSString *s){
        if (s.integerValue>=0 && s.integerValue<=4800) [self setPublicationValue:@(s.integerValue).stringValue key:@"resolution"];
    });
}
- (void)drawResolutionWarning:(NSRect)frame {
    NSInteger threshold=self.publicationOptions[@"resolution"] ? [self.publicationOptions[@"resolution"] integerValue] : 150;
    if (threshold<=0 || NSWidth(frame)<45) return;
    NSTextAttachment *a=self.currentAttributes[NSAttachmentAttributeName];
    if (!a.fileWrapper.isRegularFile) return;
    CGFloat dpi=printedResolution(pixelInfo(a.fileWrapper.regularFileContents),NSWidth(frame));
    if (dpi<=0 || dpi>=threshold) return;
    NSString *s=[NSString stringWithFormat:@"%.0f ppi",dpi];
    NSDictionary *attr=@{NSFontAttributeName:[NSFont systemFontOfSize:10],NSForegroundColorAttributeName:NSColor.whiteColor};
    NSSize size=[s sizeWithAttributes:attr];
    NSRect rect=NSMakeRect(NSMinX(frame)+8,NSMaxY(frame)-size.height-10,size.width+10,size.height+4);
    [BLRGB(0xA2452E) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:4 yRadius:4] fill];
    [s drawAtPoint:NSMakePoint(NSMinX(rect)+5,NSMinY(rect)+2) withAttributes:attr];
}

- (NSData *)filteredImage:(NSData *)src angle:(double)angle white:(double)white gray:(BOOL)gray warnings:(NSMutableArray *)warnings {
    return proofPixels(src,angle,white,gray,warnings);
}
- (void)compareFigure:(NSInteger)kind angle:(double)angle white:(double)white {
    if (!self.hasSelectedImage) return;
    NSTextAttachment *picture=self.currentAttributes[NSAttachmentAttributeName];
    NSData *bytes=picture.fileWrapper.regularFileContents;
    NSImage *src=[[NSImage alloc] initWithData:bytes];
    if (!src.isValid) return;
    BLPictureComparison *preview=[BLPictureComparison new];
    if (kind==11) {
        preview.sources=@[src]; preview.labels=@[@"White",@"Cream",@"Dark"];
        preview.papers=@[NSColor.whiteColor,BLRGB(0xF2E6D2),BLRGB(0x273044)];
        [preview show:self.window detail:@"Only the preview background changes." confirm:nil];
        return;
    }
    NSMutableArray *warnings=[NSMutableArray array];
    NSData *data=[self filteredImage:bytes angle:angle white:white gray:kind==9 warnings:warnings];
    if (!data.length) { BLMessage(self.window,@"Cannot process picture",@"Use an image under 32 megapixels and an angle between −15° and 15°."); return; }
    NSImage *filtered=[[NSImage alloc] initWithData:data];
    preview.sources=@[src,filtered]; preview.labels=@[@"Original",kind==9 ? @"Grayscale proof" : @"Cleaned scan"];
    preview.papers=@[NSColor.whiteColor,NSColor.whiteColor];
    if (kind==9) {
        NSString *hint=warnings.count ? [@"Similar gray values for " stringByAppendingString:[warnings componentsJoinedByString:@", "]] : @"No major color groups with similar gray values detected.";
        [preview show:self.window detail:hint confirm:nil];
    } else {
        [preview show:self.window detail:@"The unmodified source is kept with this picture." confirm:^{
            if (picture!=self.currentAttributes[NSAttachmentAttributeName]) return;
            NSString *saved=self.currentAttributes[@"BLImageOriginal"] ?: [bytes base64EncodedStringWithOptions:0];
            [self setPicture:data extension:@"png" changes:@{@"BLImageOriginal":saved,@"BLDrawing":NSNull.null,@"BLDrawingBase":NSNull.null} title:@"Clean Scan"];
        }];
    }
}
- (BLArtboard *)artboard:(NSString *)kind calibration:(CGFloat)calibration length:(CGFloat)length unit:(NSString *)unit {
    CGFloat w=self.window ? MAX(295,MIN(640,NSWidth(self.window.contentView.bounds)-52)) : 600;
    CGFloat h=self.window ? MAX(234,MIN(420,NSHeight(self.window.contentView.bounds)-147)) : 380;
    BLArtboard *board=[[BLArtboard alloc] initWithFrame:NSMakeRect(0,0,w,h)];
    board.kind=kind; board.calibration=calibration; board.length=length; board.units=unit;
    NSString *state=self.hasSelectedImage ? self.currentAttributes[@"BLDrawing"] : nil;
    [board loadPayload:state];
    if (![kind isEqual:@"diagram"]) {
        if (!self.hasSelectedImage) return nil;
        NSTextAttachment *photo=self.currentAttributes[NSAttachmentAttributeName];
        NSString *base=self.currentAttributes[@"BLDrawingBase"];
        NSData *data=base ? [[NSData alloc] initWithBase64EncodedString:base options:0] : photo.fileWrapper.regularFileContents;
        board.backdrop=data ? [[NSImage alloc] initWithData:data] : nil;
        if (!board.backdrop.isValid) return nil;
    }
    return board;
}
- (void)saveDrawing:(NSData *)pdf state:(NSString *)state replace:(BOOL)replace {
    if (!pdf.length || !state.length) return;
    if (replace && self.hasSelectedImage) {
        NSTextAttachment *photo=self.currentAttributes[NSAttachmentAttributeName];
        NSString *base=self.currentAttributes[@"BLDrawingBase"] ?: [photo.fileWrapper.regularFileContents base64EncodedStringWithOptions:0];
        NSString *master=self.currentAttributes[@"BLImageOriginal"] ?: base;
        [self setPicture:pdf extension:@"pdf" changes:@{@"BLDrawingBase":base,@"BLDrawing":state,@"BLImageOriginal":master} title:@"Edit Figure"];
    } else {
        NSTextAttachment *picture=imageAttachment(pdf,@"pdf",400);
        if (!picture) return;
        NSMutableAttributedString *s=[[NSAttributedString attributedStringWithAttachment:picture] mutableCopy];
        [s addAttribute:@"BLDrawing" value:state range:NSMakeRange(0,1)];
        if ([self replaceRange:NSMakeRange(self.selectedRange.location,0) with:s name:@"Insert Diagram"]) self.typingAttributes=self.bodyAttributes;
    }
}
- (void)editArtboard:(NSString *)kind calibration:(CGFloat)calibration length:(CGFloat)length unit:(NSString *)unit {
    BLArtboard *board=[self artboard:kind calibration:calibration length:length unit:unit];
    if (!board) { NSBeep(); return; }
    BOOL replace=![kind isEqual:@"diagram"] || (self.hasSelectedImage && self.currentAttributes[@"BLDrawing"]);
    [board present:self.window apply:^(NSData *pdf,NSString *state){ [self saveDrawing:pdf state:state replace:replace]; }];
}
- (void)studioAction:(NSMenuItem *)sender {
    NSInteger tag=sender.tag;
    if (tag==6) {
        BLTextPromptWithAction(self.window,@"Clean up scan",@"Deskew angle (−15 to 15°), white point (50–100%). Lower white points remove more shading.",@"0,90",@"Compare",^(NSString *s){
            NSArray *a=paperParameters(s,2);
            if (a) [self compareFigure:tag angle:[a[0] doubleValue] white:[a[1] doubleValue]/100];
        });
    } else if (tag==7) [self editArtboard:@"diagram" calibration:0 length:0 unit:nil];
    else if (tag==8) [self editArtboard:@"notes" calibration:0 length:0 unit:nil];
    else if (tag==10) {
        BLTextPromptWithAction(self.window,@"Calibrate scale",@"Enter the real-world distance across the entire image, desired bar length, and unit.",@"100,20,km",@"Position",^(NSString *s){
            NSArray *a=[s componentsSeparatedByString:@","];
            if (a.count!=3) return;
            double span=[a[0] doubleValue],length=[a[1] doubleValue];
            if (isfinite(span) && isfinite(length) && span>0 && length>0 && length<=span && [a[2] length])
                [self editArtboard:@"scale" calibration:span length:length unit:a[2]];
        });
    } else [self compareFigure:tag angle:0 white:1];
}
