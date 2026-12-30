// A promised file captures the selected version before the user changes
// editors. Finder picks the destination and handles file name collisions.
- (NSDictionary *)dragSnapshot:(BOOL)alternate {
    if (!self.inEntry || !self.archiveReadable || self.trashed) return nil;
    NSData *bytes=nil; NSString *ext=nil; BOOL package=NO;
    if (self.isTeX) {
        if (alternate) { bytes=self.tex.currentExportPDF; ext=@"pdf"; }
        else { bytes=[self.tex.mainSource dataUsingEncoding:NSUTF8StringEncoding]; ext=@"tex"; }
    } else if (self.isBook) {
        NSString *source=self.book.serializedProject;
        bytes=[alternate ? [BLManuscriptEditor textForProject:source] : source dataUsingEncoding:NSUTF8StringEncoding];
        ext=alternate ? @"txt" : @"manuscript";
    } else if (alternate) {
        bytes=[self.writing.string dataUsingEncoding:NSUTF8StringEncoding]; ext=@"txt";
    } else {
        NSFileWrapper *wrapper=[self.writing exportDocumentWithTitle:self.titleField.stringValue date:@"" error:NULL];
        bytes=wrapper.serializedRepresentation; ext=@"rtfd"; package=YES;
    }
    if (!bytes) return nil;
    return @{@"name":[self.exportName stringByAppendingPathExtension:ext],@"data":bytes,@"package":@(package),
        @"type":[UTType typeWithFilenameExtension:ext].identifier ?: UTTypeData.identifier};
}
- (NSImage *)copyDragPreview:(NSDictionary *)primary alternate:(NSDictionary *)alternate {
    NSString *description=self.isTeX ? @"Main source only" : self.isBook ? @"Project with private material" : @"Rich text and attachments";
    NSString *option=alternate ? (self.isTeX ? @"Option for compiled PDF" : @"Option for plain text") : @"Recompile for PDF";
    NSImage *icon=[NSWorkspace.sharedWorkspace iconForContentType:[UTType typeWithIdentifier:primary[@"type"]] ?: UTTypeData];
    return [NSImage imageWithSize:NSMakeSize(355,54) flipped:NO drawingHandler:^BOOL(NSRect r){
        NSBezierPath *bg=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r,.5,.5) xRadius:11 yRadius:11];
        [[NSColor.whiteColor colorWithAlphaComponent:.96] setFill]; [bg fill];
        [lineColor() setStroke]; [bg stroke];
        [icon drawInRect:NSMakeRect(10,10,34,34)];
        NSMutableParagraphStyle *style=[NSMutableParagraphStyle new]; style.lineBreakMode=NSLineBreakByTruncatingMiddle;
        [primary[@"name"] drawInRect:NSMakeRect(50,27,294,18) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13],NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:style}];
        [[NSString stringWithFormat:@"%@  ·  %@",description,option] drawInRect:NSMakeRect(50,8,298,16)
            withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:11],NSForegroundColorAttributeName:muted(),NSParagraphStyleAttributeName:style}];
        return YES;
    }];
}
- (void)dragDocument:(NSPanGestureRecognizer *)gesture {
    if (gesture.state!=NSGestureRecognizerStateBegan || !self.inEntry) return;
    NSDictionary *record=[self dragSnapshot:NO],*alternate=[self dragSnapshot:YES];
    if (!record) { NSBeep(); return; }
    if (!alternate && (NSApp.currentEvent.modifierFlags & NSEventModifierFlagOption)) {
        [self showError:self.isTeX ? @"Compile the latest full project before dragging a PDF." : @"Unable to prepare the plain text copy."]; return;
    }
    // Finder requires a concrete file type with a preferred extension.
    // Freeze both copies now. Choose once, when Finder requests a filename.
    NSString *uti=(NSApp.currentEvent.modifierFlags & NSEventModifierFlagOption) ? alternate[@"type"] : record[@"type"];
    NSFilePromiseProvider *provider=[[NSFilePromiseProvider alloc] initWithFileType:uti ?: record[@"type"] delegate:self];
    // Never substitute a source file when the user requested a PDF.
    provider.userInfo=@{@"primary":record,@"alternate":alternate ?: @{@"name":@"Unavailable.pdf",@"unavailable":@YES}};
    NSDraggingItem *item=[[NSDraggingItem alloc] initWithPasteboardWriter:provider];
    NSImage *preview=[self copyDragPreview:record alternate:alternate];
    [item setDraggingFrame:NSMakeRect(-12,-35,preview.size.width,preview.size.height) contents:preview];
    [self.titleFolder beginDraggingSessionWithItems:@[item] event:NSApp.currentEvent source:self];
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session; return context==NSDraggingContextOutsideApplication ? NSDragOperationCopy : NSDragOperationNone;
}
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)p fileNameForType:(NSString *)type {
    (void)type;
    @synchronized(p) {
        if (p.userInfo[@"primary"]) p.userInfo=p.userInfo[(NSEvent.modifierFlags & NSEventModifierFlagOption) ? @"alternate" : @"primary"];
        return p.userInfo[@"name"];
    }
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)p writePromiseToURL:(NSURL *)url completionHandler:(void (^)(NSError *))complete {
    if (p.userInfo[@"primary"]) [self filePromiseProvider:p fileNameForType:p.fileType];
    NSDictionary *info=p.userInfo;
    NSError *error=nil; NSData *bytes=info[@"data"];
    if ([info[@"unavailable"] boolValue]) {
        complete([NSError errorWithDomain:NSCocoaErrorDomain code:NSFileWriteUnknownError userInfo:@{NSLocalizedDescriptionKey:@"No current PDF is available. Compile the project and try again."}]);
        return;
    }
    if ([info[@"package"] boolValue]) {
        NSFileWrapper *wrapper=[[NSFileWrapper alloc] initWithSerializedRepresentation:bytes];
        if (!wrapper || [NSFileManager.defaultManager fileExistsAtPath:url.path])
            error=[NSError errorWithDomain:NSCocoaErrorDomain code:wrapper ? NSFileWriteFileExistsError : NSFileReadCorruptFileError userInfo:nil];
        else [wrapper writeToURL:url options:NSFileWrapperWritingAtomic originalContentsURL:nil error:&error];
    } else [bytes writeToURL:url options:NSDataWritingWithoutOverwriting error:&error];
    complete(error);
}
