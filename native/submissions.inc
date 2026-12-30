static NSArray *submissionIssues(NSArray *sections,NSDictionary *settings,NSArray *names,NSUInteger *wordCount) {
    NSMutableArray *issues=[NSMutableArray array]; NSMutableSet *front=[NSMutableSet set];
    NSUInteger n=0;
    for (NSDictionary *s in sections) {
        NSString *text=[s[@"text"] string];
        if ([s[@"front"] boolValue]) {
            if (trim(text).length) [front addObject:[trim(s[@"title"]) lowercaseString]];
        } else n+=BLTextCount(text,0);
    }
    if (wordCount) *wordCount=n;
    NSInteger max=0;
    if ([settings[@"limit"] length] && !plannerInteger(settings[@"limit"],1,NSIntegerMax,&max))
        [issues addObject:@"Enter a positive whole number for the word limit."];
    if (max && n>(NSUInteger)max) [issues addObject:[NSString stringWithFormat:@"%lu words over the limit",n-max]];
    for (NSString *required in storyList(settings[@"front"],@","))
        if (![front containsObject:required.lowercaseString]) [issues addObject:[@"Missing front matter    " stringByAppendingString:required]];
    NSArray *allowed=storyList([[settings[@"allowed"] lowercaseString] stringByReplacingOccurrencesOfString:@"." withString:@""],@",");
    NSMutableSet *used=[NSMutableSet set];
    for (NSString *name in names) {
        if (!name.length || ![name isEqual:name.lastPathComponent] || [name hasPrefix:@"."] || [name containsString:@":"] || [name containsString:@"\\"])
            [issues addObject:[@"Invalid filename    " stringByAppendingString:name]];
        NSString *normalized=name.precomposedStringWithCanonicalMapping.lowercaseString;
        if ([used containsObject:normalized]) [issues addObject:[@"Repeated filename    " stringByAppendingString:name]];
        [used addObject:normalized];
        if (allowed.count && ![allowed containsObject:name.pathExtension.lowercaseString])
            [issues addObject:[@"File type not accepted    " stringByAppendingString:name]];
    }
    return issues;
}
- (void)prepareSubmission:(NSDictionary *)v sections:(NSArray *)sections support:(NSArray<NSURL *> *)urls {
    NSString *format=[v[@"format"] lowercaseString];
    NSArray *formats=@[@"pdf",@"docx",@"rtf",@"txt",@"odt"];
    NSString *title=v[@"title"],*letter=v[@"letter"];
    if (![formats containsObject:format] || !title.length || !letter.length) {
        BLMessage(self.window,@"Check the submission",@"Provide a title, a cover letter and one of the listed formats."); return;
    }
    NSString *paper=[title stringByAppendingPathExtension:format],*cover=[@"Cover Letter" stringByAppendingPathExtension:format];
    NSMutableArray *names=[NSMutableArray arrayWithObjects:paper,cover,nil]; [names addObjectsFromArray:[urls valueForKey:@"lastPathComponent"]];
    NSUInteger count=0;
    NSArray *issues=submissionIssues(sections,v,names,&count);
    NSMutableAttributedString *report=[NSMutableAttributedString new];
    BLReportLine(report,title,[NSString stringWithFormat:@"%lu words, excluding front matter",count],nil);
    for (NSString *issue in issues) BLReportLine(report,issue,nil,nil);
    for (NSString *name in names) BLReportLine(report,name,[name isEqual:paper] ? @"Compiled manuscript without private section notes." :
        [name isEqual:cover] ? letter : @"Original file, including its metadata and any hidden content.",nil);
    BLProjectReport(self.window,@"Check submission",issues.count ? @"Address these issues before creating the package." : @"The package meets the rules you supplied.",@[report],
        issues.count ? @"Edit Rules…" : @"Create Folder…",nil,^(id key) {
        if (![key isEqual:@"accept"]) return;
        if (issues.count) { [self submissionForm:v]; return; }
        [self reviewBookConversion:format sections:sections proceed:^{
            NSData *draft=BLSubmissionData(sections,title,format,nil);
            NSAttributedString *intro=[[NSAttributedString alloc] initWithString:[letter stringByReplacingOccurrencesOfString:@"|" withString:@"\n\n"] attributes:@{NSFontAttributeName:bookFont()}];
            NSData *message=BLSubmissionData(@[@{@"text":intro}],@"Cover Letter",format,nil);
            if (!draft.length || !message.length) { BLMessage(self.window,@"Couldn’t compile submission",@"Check the manuscript and letter and try again."); return; }
            NSMutableDictionary *files=[@{paper:draft,cover:message} mutableCopy];
            for (NSURL *url in urls) {
                NSNumber *regular=nil,*size=nil;
                [url getResourceValue:&regular forKey:NSURLIsRegularFileKey error:NULL];
                [url getResourceValue:&size forKey:NSURLFileSizeKey error:NULL];
                NSData *data=regular.boolValue && size.unsignedLongLongValue<256ULL*1024*1024 ? [NSData dataWithContentsOfURL:url options:0 error:NULL] : nil;
                if (!data) { BLMessage(self.window,@"Couldn’t read supporting file",url.lastPathComponent); return; }
                files[url.lastPathComponent]=data;
            }
            [self exportBookFolder:files title:[title stringByAppendingString:@" submission"]];
        }];
    });
}
- (void)submissionForm:(NSDictionary *)prior {
    NSArray *sections=self.sections; if (!sections.count) return;
    NSString *title=self.projectTitle ?: self.window.title ?: @"Manuscript";
    NSArray *fields=storyFields(prior ?: @{@"title":title,@"format":@"pdf"},@[
        @[@"title",@"Manuscript filename without extension"],@[@"format",@"Manuscript and letter format",@"pdf, docx, rtf, txt or odt"],
        @[@"letter",@"Cover letter, separate paragraphs with |"],@[@"limit",@"Maximum manuscript words, optional"],
        @[@"front",@"Required front matter titles, separated by commas"],@[@"allowed",@"Allowed extensions, separated by commas"],
        @[@"support",@"Choose separately named supporting files",@YES]]);
    BLProjectForm(self.window,@"Submission package",fields,@"Review",^(NSDictionary *v){
        if (![v[@"support"] boolValue]) { [self prepareSubmission:v sections:sections support:@[]]; return; }
        NSOpenPanel *panel=NSOpenPanel.openPanel; panel.allowsMultipleSelection=YES;
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
            if (answer==NSModalResponseOK) [self prepareSubmission:v sections:sections support:panel.URLs];
        }];
    });
}
- (void)readingEdition {
    NSArray *sections=self.sections; if (!sections.count) return;
    BLProjectForm(self.window,@"Reading edition",@[@[@"title",@"Title",self.projectTitle ?: self.window.title ?: @"Manuscript"],
        @[@"author",@"Author",@""],@[@"line",@"Subtitle or reader’s note",@"Reader copy"]],@"Continue",^(NSDictionary *v) {
        if (![v[@"title"] length]) return;
        [self reviewBookConversion:@"pdf" sections:sections proceed:^{
            NSData *data=BLSubmissionData(sections,v[@"title"],@"pdf",@[v[@"title"],v[@"author"],v[@"line"]]);
            [self saveBookData:data name:[v[@"title"] stringByAppendingString:@" · Reader.pdf"] type:UTTypePDF];
        }];
    });
}

