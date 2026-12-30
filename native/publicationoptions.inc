- (void)applyOptions:(NSDictionary *)settings to:(BLPublication *)book {
    book.a4=[settings[@"a4"] boolValue]; book.pattern=settings[@"pattern"];
    book.author=settings[@"author"]; book.publisher=settings[@"publisher"];
    book.identifier=settings[@"identifier"]; book.language=settings[@"language"];
}
- (void)proof:(BLPublication *)book {
    NSMutableArray *sections=[NSMutableArray array];
    for (NSDictionary *section in book.sections) {
        NSMutableDictionary *item=section.mutableCopy;
        if (!book.notes) [item removeObjectForKey:@"notes"];
        [sections addObject:item];
    }
    BLConfirmSourceExport(self.window,sections,^{
        BLReviewExport(self.window,book.format,sections,self.discussion,nil,nil,self.jump,^{ [self renderProof:book]; });
    });
}
- (void)renderProof:(BLPublication *)book {
    NSError *error=nil;
    book.finishedData=[book dataWithError:&error];
    if (!book.finishedData.length) {
        BLMessage(self.window,@"No proof available",error.localizedDescription ?: @"Check for empty sections, invalid navigation or images that don’t fit the page."); return;
    }
    if ([@[@"pdf",@"print"] containsObject:book.format]) {
        BLPublicationProof *proof=[[BLPublicationProof alloc] initForBook:book in:self.window];
        [self.window beginSheet:proof completionHandler:^(NSModalResponse response) {
            if (response==NSModalResponseOK) [self save:book];
        }]; return;
    }
    NSAttributedString *proof=nil;
    NSString *subtitle=@"Review the compiled file before saving.";
    if ([book.format isEqual:@"epub"]) {
        BLEpubReader *reader=[[BLEpubReader alloc] initFor:book window:self.window];
        if (!reader) { BLMessage(self.window,@"Couldn’t open EPUB",@"The compiled archive could not be verified."); return; }
        [self.window beginSheet:reader completionHandler:^(NSModalResponse answer){ if (answer==NSModalResponseOK) [self save:book]; }];
        return;
    } else if ([@[@"docx",@"odt",@"rtf"] containsObject:book.format]) {
        NSString *type=@{@"docx":NSOfficeOpenXMLTextDocumentType,@"rtf":NSRTFTextDocumentType,@"odt":NSOpenDocumentTextDocumentType}[book.format];
        proof=[[NSAttributedString alloc] initWithData:book.finishedData options:@{NSDocumentTypeDocumentOption:type} documentAttributes:NULL error:NULL];
        subtitle=@"Compiled content. Individual applications may paginate it differently.";
    } else {
        NSString *s=[[NSString alloc] initWithData:book.finishedData encoding:NSUTF8StringEncoding];
        if (s) proof=[[NSAttributedString alloc] initWithString:s attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular]}];
    }
    if (!proof) { BLMessage(self.window,@"Couldn’t reopen this proof",@"Check the selected format or try a different one."); return; }
    BLProjectReport(self.window,[book.format isEqual:@"epub"] ? @"EPUB navigation" : @"Final proof",subtitle,@[proof],@"Save…",nil,^(id key){
        if ([key isEqual:@"accept"]) [self save:book];
    });
}
- (void)cover:(BLPublication *)book {
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.title=@"Choose an EPUB cover"; panel.allowedContentTypes=@[UTTypePNG,UTTypeJPEG];
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK) return;
        NSBitmapImageRep *rep=[NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfURL:panel.URL]];
        book.cover=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        if (!book.cover.length) { BLMessage(self.window,@"Unreadable cover",@"Choose a PNG or JPEG image."); return; }
        [self proof:book];
    }];
}
- (void)configure:(BLPublication *)book {
    BOOL epub=[book.format isEqual:@"epub"];
    NSMutableArray *fields=[NSMutableArray arrayWithArray:@[
        @[@"pattern",@"Filename · {title}, {date}, {format}",book.pattern ?: @"{title}"],
        @[@"preset",@"Save as a reusable preset",@"",@"Optional preset name"],
        @[@"select",@"Choose individual sections for this export",@NO]]];
    if ([@[@"pdf",@"print",@"docx",@"odt",@"rtf"] containsObject:book.format])
        [fields addObject:@[@"a4",@"Use A4 paper instead of US Letter",@(book.a4)]];
    if (epub) [fields addObjectsFromArray:@[
        @[@"author",@"Author",book.author ?: @""],@[@"publisher",@"Publisher",book.publisher ?: @""],
        @[@"language",@"Language tag",book.language ?: @"en",@"en, fr, pt-BR"],
        @[@"identifier",@"Book identifier",book.identifier ?: @"",@"Generated automatically if blank"],
        @[@"cover",@"Choose a cover image",@NO]]];
    BLProjectForm(self.window,epub ? @"EPUB details" : @"Compile options",fields,@"Continue",^(NSDictionary *values) {
        [self applyOptions:values to:book];
        if (epub && book.language.length && [book.language rangeOfString:@"^[a-zA-Z]{2,8}(-[a-zA-Z0-9]{1,8})*$" options:NSRegularExpressionSearch].location==NSNotFound) {
            BLMessage(self.window,@"Check the language tag",@"Use a language such as en, es or pt-BR."); return;
        }
        NSString *name=values[@"preset"];
        if (name.length) {
            NSMutableDictionary *settings=values.mutableCopy;
            [settings removeObjectsForKeys:@[@"preset",@"cover",@"select",@"identifier"]];
            settings[@"format"]=book.format; settings[@"headings"]=@(book.headings); settings[@"submission"]=@(book.submission);
            NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
            NSMutableDictionary *saved=[[defaults dictionaryForKey:presetDefaultsKey] mutableCopy] ?: [NSMutableDictionary dictionary];
            if (saved[name]) { BLMessage(self.window,@"Preset name in use",@"Choose a different name or remove the old preset first."); return; }
            saved[name]=settings; [defaults setObject:saved forKey:presetDefaultsKey];
        }
        void (^proceed)(void)=^{ if ([values[@"cover"] boolValue]) [self cover:book]; else [self proof:book]; };
        if ([values[@"select"] boolValue]) {
            NSMutableArray *rows=[NSMutableArray array];
            for (NSDictionary *s in book.sections) [rows addObject:@[s[@"title"] ?: @"Untitled",[s[@"folder"] boolValue] ? @"Folder title and text" : @"Scene"]];
            BLReviewRows(self.window,@"Choose sections",@"Only checked sections will appear in this export.",rows,@"Continue",YES,^(NSIndexSet *picked){
                if (!picked.count) return;
                book.sections=[book.sections objectsAtIndexes:picked]; proceed();
            });
        } else proceed();
    });
}
- (void)forgetPreset:(NSMenuItem *)item {
    NSString *name=item.title;
    BLConfirmDeletion(self.window,@"Remove export preset?",name,@"Remove",^{
        NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
        NSMutableDictionary *saved=[[defaults dictionaryForKey:presetDefaultsKey] mutableCopy];
        [saved removeObjectForKey:name]; [defaults setObject:saved forKey:presetDefaultsKey];
    });
}
