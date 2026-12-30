- (NSMenu *)editionsMenu {
    NSMenu *menu=[NSMenu new];menu.autoenablesItems=NO;
    for (NSArray *row in @[@[@"html",@"Export HTML reading edition…"],@[@"bundle",@"Export numbered edition…"],
        @[@"check",@"Check final copy…"],@[@"register",@"Keep a release copy…"],@[@"releases",@"Release history…"],
        @[],@[@"accessibility",@"Check PDF accessibility…"],@[@"print",@"Estimate print usage…"],@[@"spine",@"Calculate cover spine…"]]) {
        if (!row.count) { [menu addItem:NSMenuItem.separatorItem];continue; }
        NSMenuItem *item=[menu addItemWithTitle:row[1] action:@selector(editionAction:) keyEquivalent:@""];
        item.target=self; item.identifier=row[0];
        item.enabled=(self.inEntry && !self.trashed) || [@[@"releases",@"accessibility",@"print",@"spine"] containsObject:row[0]];
    }
    return menu;
}
- (void)editionAction:(NSMenuItem *)item {
    NSString *op=item.identifier;
    if ([op isEqual:@"releases"]) { [self showReleases];return; }
    if ([op isEqual:@"spine"]) { [self calculateSpine];return; }
    if ([op isEqual:@"accessibility"] || [op isEqual:@"print"]) { [self inspectEditionPDF:op];return; }
    if (!self.inEntry || self.trashed || ![self send:BLSave entry:0 value:nil]) return;
    if ([op isEqual:@"register"]) { [self registerEdition];return; }
    NSArray *parts=self.editionSections;
    if (!parts.count) {
        [self showError:self.isTeX ? @"Compile the current project before creating a reading edition." : @"There are no included sections to export."];return;
    }
    if ([op isEqual:@"check"]) { [self chooseFinalCopy:parts];return; }
    BLConfirmSourceExport(self.window,parts,^{
        if ([op isEqual:@"html"]) [self exportHTML:parts];
        else [self exportEditionSet:parts];
    });
}
- (NSArray *)editionSections {
    if (self.isBook) return self.book.sections;
    NSMutableArray *parts=[NSMutableArray array];
    if (self.isTeX) {
        if (!self.tex.currentPrintPDF) return @[];
        PDFDocument *pdf=[[PDFDocument alloc]initWithData:self.tex.renderedPDF];
        for (NSUInteger i=0;i<pdf.pageCount;i++) {
            NSString *body=[pdf pageAtIndex:i].string;
            if (!body.length) continue;
            [parts addObject:@{@"title":[NSString stringWithFormat:@"Page %lu",i+1],@"level":@1,@"text":[[NSAttributedString alloc]initWithString:body]}];
        }
        return parts;
    }
    NSAttributedString *text=self.writing.textStorage.copy;
    __block NSString *title=self.exportName;
    __block NSUInteger start=0;
    void (^add)(NSUInteger)=^(NSUInteger end){
        if (end<=start) return;
        NSAttributedString *body=[text attributedSubstringFromRange:NSMakeRange(start,end-start)];
        [parts addObject:@{@"title":title,@"level":@1,@"text":body}];
    };
    [text.string enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByParagraphs usingBlock:^(NSString *s,NSRange r,NSRange full,BOOL *stop) {
        (void)stop;
        if (!r.length || [[text attribute:NSParagraphStyleAttributeName atIndex:r.location effectiveRange:NULL] headerLevel]!=1) return;
        add(r.location);title=s;start=NSMaxRange(full);
    }];
    add(text.length);
    if (!parts.count && text.length) [parts addObject:@{@"title":self.exportName,@"level":@1,@"text":text}];
    return parts;
}
- (NSData *)editionPDF:(NSArray *)parts {
    if (self.isTeX) return self.tex.currentPrintPDF ? self.tex.renderedPDF : nil;
    if (self.isBook) return BLSubmissionData(parts,self.exportName,@"pdf",nil);
    return self.writing.sectionPDF;
}
- (void)inspectEditionPDF:(NSString *)op {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.allowedContentTypes=@[UTTypePDF];panel.message=@"Select a finished PDF to inspect.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSData *data=[NSData dataWithContentsOfURL:panel.URL];
        PDFDocument *pdf=data ? [[PDFDocument alloc]initWithData:data] : nil;
        if (!pdf.pageCount || pdf.isLocked) { [self showError:@"Choose an unlocked PDF with at least one page."];return; }
        if ([op isEqual:@"accessibility"]) {
            BLReviewRows(self.window,@"PDF accessibility",@"Automated structural checks. Reading order, contrast and alternative text still need review.",BLEditionAccessibility(pdf),nil,NO,nil);return;
        }
        NSArray *titles=self.inEntry ? [self.editionSections valueForKey:@"title"] : @[];
        BLChoice(self.window,@"Estimate print usage",@"Use double-sided printing? Coverage is estimated from rasterized pages, including images.",@"Double-sided",@"Single-sided",^(BOOL duplex){
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
                NSDictionary *stats=BLEditionPrintEstimate([[PDFDocument alloc]initWithData:data],titles,duplex);
                dispatch_async(dispatch_get_main_queue(),^{
                    if (!stats) { [self showError:@"Could not render all pages."];return; }
                    NSMutableArray *rows=[NSMutableArray array];
                    for (NSDictionary *chapter in stats[@"chapters"]) {
                        NSUInteger pages=[chapter[@"pages"] unsignedIntegerValue],first=[chapter[@"start"] unsignedIntegerValue];
                        NSUInteger sheets=duplex ? (first+pages-2)/2-(first-1)/2+1 : pages;
                        [rows addObject:@[chapter[@"chapter"],[NSString stringWithFormat:@"p. %lu–%lu   ·   %@ color pages   ·   %lu sheets touched   ·   %.1f%% ink coverage",first,first+pages-1,chapter[@"color"],sheets,[chapter[@"ink"] doubleValue]/MAX(1,pages)]]];
                    }
                    NSString *summary=[NSString stringWithFormat:@"%@ pages  ·  %@ sheets  ·  %@ color pages  ·  %.1f%% estimated coverage",stats[@"pages"],stats[@"sheets"],stats[@"color"],[stats[@"coverage"] doubleValue]];
                    BLReviewRows(self.window,@"Print estimate",summary,rows,nil,NO,nil);
                });
            });
        });
    }];
}
- (void)calculateSpine {
    NSData *data=self.inEntry && !self.trashed ? [self editionPDF:self.editionSections] : nil;
    NSUInteger pages=data ? [[PDFDocument alloc]initWithData:data].pageCount : 0;
    BLProjectForm(self.window,@"Cover spine",@[@[@"pages",@"Final page count",pages ? @(pages).stringValue : @""],
        @[@"thickness",@"Paper thickness per sheet (mm)",@"0.10"],@[@"allowance",@"Total binding and printer allowance (mm)",@"0"]],
        @"Calculate",^(NSDictionary *values){
        NSInteger count=[values[@"pages"] integerValue];double width=BLEditionSpine(count,[values[@"thickness"] doubleValue],[values[@"allowance"] doubleValue]);
        if (!isfinite(width) || [values[@"pages"] doubleValue]!=count) { [self showError:@"Use a whole number of pages, positive sheet thickness and a nonnegative allowance."];return; }
        BLMessage(self.window,[NSString stringWithFormat:@"Spine width    %.2f mm    ·    %.3f in",width,width/25.4],
            [NSString stringWithFormat:@"%ld sheets × %@ mm + %@ mm. Confirm your printer’s stock and binding specifications before production.",(count+1)/2,values[@"thickness"],values[@"allowance"]]);
    });
}
- (NSString *)normalizedEditionText:(NSString *)s {
    NSString *clean=[(s ?: @"") stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@" "];
    NSRegularExpression *space=[NSRegularExpression regularExpressionWithPattern:@"\\s+" options:0 error:NULL];
    clean=[space stringByReplacingMatchesInString:clean options:0 range:NSMakeRange(0,clean.length) withTemplate:@" "];
    return [[clean precomposedStringWithCanonicalMapping] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
- (NSString *)readEditionText:(NSURL *)url {
    NSString *ext=url.pathExtension.lowercaseString;
    if ([ext isEqual:@"rtfd"]) return [[NSAttributedString alloc]initWithURL:url options:@{NSDocumentTypeDocumentOption:NSRTFDTextDocumentType} documentAttributes:NULL error:NULL].string;
    NSData *data=[NSData dataWithContentsOfURL:url];
    if (!data) return nil;
    if ([ext isEqual:@"pdf"]) {
        PDFDocument *pdf=[[PDFDocument alloc]initWithData:data];
        if (!pdf.pageCount || pdf.isLocked) return nil;
        return pdf.string;
    }
    if ([ext isEqual:@"html"] || [ext isEqual:@"epub"]) {
        NSDictionary *files=[ext isEqual:@"epub"] ? BLUnpackEditionZIP(data) : @{@"entry.html":data};
        NSMutableArray *text=[NSMutableArray array];
        for (NSString *name in [files.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
            if (![name isEqual:@"entry.html"] && !([name hasSuffix:@".xhtml"] && [name.lastPathComponent hasPrefix:@"part"])) continue;
            NSXMLDocument *xml=[[NSXMLDocument alloc]initWithData:files[name] options:NSXMLNodeLoadExternalEntitiesNever error:NULL];
            if (!xml) return nil;
            for (NSXMLNode *node in [xml nodesForXPath:@"//*[local-name()='main' or local-name()='body']//*[local-name()='p' or local-name()='aside' or local-name()='h1' or local-name()='h2' or local-name()='h3' or local-name()='h4' or local-name()='h5' or local-name()='h6'][not(ancestor::*[local-name()='header' or local-name()='aside'])]" error:NULL])
                if (node.stringValue.length) [text addObject:node.stringValue];
        }
        return text.count ? [text componentsJoinedByString:@"\n"] : nil;
    }
    NSString *type=@{@"rtf":NSRTFTextDocumentType,@"docx":NSOfficeOpenXMLTextDocumentType,@"odt":NSOpenDocumentTextDocumentType}[ext];
    if (type) return [[NSAttributedString alloc]initWithData:data options:@{NSDocumentTypeDocumentOption:type} documentAttributes:NULL error:NULL].string;
    NSString *source=[[NSString alloc]initWithData:data encoding:NSUTF8StringEncoding];
    if ([ext isEqual:@"md"] && source) return BLReadMarkdown(source).string;
    return source;
}
- (NSString *)editionText:(NSArray *)parts includeHeadings:(BOOL)headings {
    NSMutableArray *strings=[NSMutableArray array];
    for (NSDictionary *part in parts) {
        if (headings && [part[@"title"] length]) [strings addObject:part[@"title"]];
        if ([part[@"text"] length]) [strings addObject:[part[@"text"] string]];
        if ([part[@"footnotes"] length]) [strings addObject:part[@"footnotes"]];
    }
    return [strings componentsJoinedByString:@"\n"];
}
- (NSDictionary *)checkEditionURL:(NSURL *)url expected:(NSString *)expected {
    NSString *actual=[self readEditionText:url];if (!actual) return nil;
    NSString *wanted=[self normalizedEditionText:expected], *seen=[self normalizedEditionText:actual];
    if ([wanted isEqual:seen]) return @{@"same":@YES,@"size":@(wanted.length)};
    NSUInteger i=0;while (i<MIN(wanted.length,seen.length) && [wanted characterAtIndex:i]==[seen characterAtIndex:i]) i++;
    NSString *(^context)(NSString *)=^NSString *(NSString *s){
        if (i>=s.length) return @"End of text";
        NSRange range=NSMakeRange(i,MIN(220,s.length-i));return [s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:range]];
    };
    return @{@"same":@NO,@"offset":@(i+1),@"wanted":context(wanted),@"seen":context(seen)};
}
- (void)chooseFinalCopy:(NSArray *)parts {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.message=@"Choose the exported PDF, RTF, RTFD, DOCX, ODT, text, Markdown, or breathless HTML / EPUB.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSString *ext=panel.URL.pathExtension.lowercaseString;
        BOOL structured=[@[@"epub",@"html"] containsObject:ext];
        NSString *expected=self.kind==BLDocument && !structured ? self.writing.string : [self editionText:parts includeHeadings:structured || self.isBook];
        NSDictionary *check=[self checkEditionURL:panel.URL expected:expected];
        if (!check) { [self showError:@"No readable text was available for this file."];return; }
        if ([check[@"same"] boolValue]) BLMessage(self.window,@"The text matches",[NSString stringWithFormat:@"The independently opened copy matches %@ characters after whitespace normalization.",check[@"size"]]);
        else BLReviewRows(self.window,@"Review final copy",[NSString stringWithFormat:@"First difference at character %@. Running heads and PDF line wrapping can affect extraction.",check[@"offset"]],@[@[@"Intended",check[@"wanted"]],@[@"Exported",check[@"seen"]]],nil,NO,nil);
    }];
}
- (void)exportHTML:(NSArray *)parts {
    NSSavePanel *panel=NSSavePanel.savePanel;
    panel.nameFieldStringValue=[self.exportName stringByAppendingPathExtension:@"html"];panel.allowedContentTypes=@[UTTypeHTML];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response==NSModalResponseOK) [self writeLibrarySnapshot:BLReadingEdition(self.exportName,parts) toURL:panel.URL package:NO];
    }];
}
- (NSArray *)editionFields {
    return @[@[@"number",@"Release number",@"1.0"],@[@"change",@"Changelog",@""]];
}
- (BOOL)saveReleaseData:(NSData *)data filename:(NSString *)filename metadata:(NSDictionary *)metadata error:(NSError **)error {
    NSString *label=[metadata[@"number"] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!label.length || !data || !filename.length || !self.libraryDirectory.length) return NO;
    NSString *token=NSUUID.UUID.UUIDString;
    NSString *root=[self.libraryDirectory stringByAppendingPathComponent:@"Release copies"];
    NSString *destination=[root stringByAppendingPathComponent:token];
    if (![NSFileManager.defaultManager createDirectoryAtPath:destination withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    NSString *safe=filename.lastPathComponent;
    NSString *path=[destination stringByAppendingPathComponent:safe];
    if (![data writeToFile:path options:NSDataWritingWithoutOverwriting error:error] || ![data isEqual:[NSData dataWithContentsOfFile:path]]) return NO;
    NSMutableArray *releases=[self.libraryPreferences[@"releases"] mutableCopy] ?: [NSMutableArray array];
    [releases insertObject:@{@"number":label,@"change":metadata[@"change"] ?: @"",@"file":safe,@"token":token,@"id":@(self.editingID),
                            @"date":@((uint64_t)NSDate.date.timeIntervalSince1970)} atIndex:0];
    self.libraryPreferences[@"releases"]=releases;[self saveLibraryPreferences];
    return !self.libraryPreferencesError.length;
}
- (void)registerEdition {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.message=@"Choose a finished export to keep a verified, independent local copy. It will remain after the draft is deleted.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSURL *url=panel.URL;
        BLProjectForm(self.window,@"Keep a release",self.editionFields,@"Save release",^(NSDictionary *metadata){
            NSError *error=nil;
            NSData *bytes=[NSData dataWithContentsOfURL:url options:0 error:&error];
            if ([self saveReleaseData:bytes filename:url.lastPathComponent metadata:metadata error:&error]) [self showReleases];
            else [self showError:error.localizedDescription ?: @"Enter a release number and choose a readable file."];
        });
    }];
}
- (void)showReleases {
    NSMutableArray *rows=[NSMutableArray array],*paths=[NSMutableArray array];
    for (NSDictionary *item in self.libraryPreferences[@"releases"]) {
        if (self.inEntry && [item[@"id"] unsignedLongLongValue]!=self.editingID) continue;
        if (![[NSUUID alloc]initWithUUIDString:item[@"token"]] || ![item[@"file"] isEqual:[item[@"file"] lastPathComponent]]) continue;
        NSString *path=[[[self.libraryDirectory stringByAppendingPathComponent:@"Release copies"] stringByAppendingPathComponent:item[@"token"]] stringByAppendingPathComponent:item[@"file"]];
        [rows addObject:@[[NSString stringWithFormat:@"%@     ·     %@",item[@"number"],item[@"file"]],
            [NSString stringWithFormat:@"%@     %@",BLShortDate(item[@"date"]),item[@"change"]]]];
        [paths addObject:path];
    }
    if (!rows.count) { BLMessage(self.window,@"No release copies",@"Use Keep a release copy to register a finished export.");return; }
    BLReviewRows(self.window,@"Release history",@"These local copies are independent of your current draft.",rows,@"Reveal copy",NO,^(NSIndexSet *chosen){
        if (chosen.firstIndex>=paths.count) return;
        NSString *path=paths[chosen.firstIndex];
        if (![NSFileManager.defaultManager fileExistsAtPath:path]) { [self showError:@"The stored release has moved or was removed."];return; }
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
    });
}
- (BOOL)writeEditionFiles:(NSDictionary *)files destination:(NSURL *)destination error:(NSError **)error {
    if (!destination.isFileURL || !files.count) return NO;
    NSFileManager *manager=NSFileManager.defaultManager;
    NSURL *stage=[destination.URLByDeletingLastPathComponent URLByAppendingPathComponent:[@".breathless-" stringByAppendingString:NSUUID.UUID.UUIDString] isDirectory:YES];
    if (![manager createDirectoryAtURL:stage withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    BOOL published=NO;
    @try {
        for (NSString *path in files) {
            if (path.isAbsolutePath || [path.pathComponents containsObject:@".."]) return NO;
            NSURL *file=[stage URLByAppendingPathComponent:path];
            if (![manager createDirectoryAtURL:file.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:error]) return NO;
            NSData *data=files[path];
            if (!data.length || ![data writeToURL:file options:NSDataWritingWithoutOverwriting error:error] || ![data isEqual:[NSData dataWithContentsOfURL:file]]) return NO;
        }
        published=[manager moveItemAtURL:stage toURL:destination error:error];return published;
    } @finally {
        if (!published) [manager removeItemAtURL:stage error:NULL];
    }
}
- (NSDictionary *)editionFiles:(NSArray *)parts number:(NSString *)number change:(NSString *)change pdf:(NSData *)pdf {
    if (!number.length || number.length>48 || [number rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"/:\n\r"]].location!=NSNotFound) return nil;
    NSString *name=[NSString stringWithFormat:@"%@ — %@",self.exportName,number];
    NSData *epub=BLSubmissionData(parts,name,@"epub",nil);
    NSData *html=BLReadingEdition(name,parts);
    NSString *log=[NSString stringWithFormat:@"%@\n%@\n",name,change ?: @""];
    if (!pdf.length || !epub.length || !html.length) return nil;
    return @{[NSString stringWithFormat:@"Print/%@.pdf",name]:pdf,[NSString stringWithFormat:@"Ebook/%@.epub",name]:epub,
             [NSString stringWithFormat:@"Proof/%@.html",name]:html,@"Release.txt":[log dataUsingEncoding:NSUTF8StringEncoding]};
}
- (void)exportEditionSet:(NSArray *)parts {
    BLProjectForm(self.window,@"Numbered edition",self.editionFields,@"Choose folder",^(NSDictionary *values){
        NSString *number=values[@"number"];NSDictionary *files=[self editionFiles:parts number:number change:values[@"change"] pdf:[self editionPDF:parts]];
        if (!files) { [self showError:@"Enter a short release number without slashes. Check that the PDF and e-book have printable text."];return; }
        NSOpenPanel *picker=NSOpenPanel.openPanel;picker.canChooseDirectories=YES;picker.canChooseFiles=NO;picker.canCreateDirectories=YES;
        picker.message=@"The new edition folder will contain Print, Ebook, Proof and the release notes.";
        [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
            if (answer!=NSModalResponseOK) return;
            NSURL *destination=[picker.URL URLByAppendingPathComponent:[NSString stringWithFormat:@"%@ — %@",self.exportName,number] isDirectory:YES];
            NSError *error=nil;
            if (![self writeEditionFiles:files destination:destination error:&error]) { [self showError:error.localizedDescription ?: @"Could not verify every file. Choose a new edition number."];return; }
            [self recordLibraryExport:destination key:self.editingID];
            BLExportReceipt(self.window,destination,nil);
        }];
    });
}
