- (BOOL)sourceChecksEnabled {
    return isMain(self.active) && ![self.settingsData[@"unchecked"] containsObject:self.active];
}

- (void)showSyntaxOutline {
    if (self.liveSearch) return;
    NSArray *headings=self.syntax.outline ?: @[];
    if (![self.outlineRows isEqualToArray:headings]) {
        self.outlineRows=headings;
        [self.outline reloadData];
    }
    self.outlineTitle.stringValue=@"File outline";
    self.emptyOutline.stringValue=@"No sections in this file";
    self.needsLayout=YES;
}

- (void)installSyntax:(BLTeXSyntax *)syntax {
    self.syntax=syntax;
    NSArray *palette=@[BLRGB(0x2457AA),BLRGB(0x176949),BLRGB(0x704195),BLRGB(0x116F74),
        BLRGB(0x943C59),BLRGB(0x5E6877),BLRGB(0x546B61),BLRGB(0x79512B)];
    NSLayoutManager *layout=self.source.layoutManager;
    [layout removeTemporaryAttribute:NSForegroundColorAttributeName forCharacterRange:NSMakeRange(0,self.source.string.length)];
    for (NSUInteger i=0;i<syntax.colors.count;i++) {
        [syntax.colors[i] enumerateRangesUsingBlock:^(NSRange range,BOOL *stop) {
            (void)stop;
            [layout addTemporaryAttribute:NSForegroundColorAttributeName value:palette[i] forCharacterRange:range];
        }];
    }
    [self refreshSourceIssues];
    [self showSyntaxOutline];
}

- (void)refreshSyntax {
    NSString *path=self.active ?: @"";
    NSString *text=self.source.string.copy;
    if ([self.syntaxPath isEqual:path] && [self.syntaxText isEqual:text]) {
        [self refreshSourceIssues];
        return;
    }
    self.syntaxPath=path;
    self.syntaxText=text;
    NSUInteger ticket=++self.syntaxTicket;
    [self.syntaxQueue cancelAllOperations];
    NSString *suffix=path.pathExtension.lowercaseString;
    BOOL bib=[suffix isEqual:@"bib"], tex=texAssistsPath(path) || [@[@"bbx",@"cbx",@"lbx",@"bbl",@"fd"] containsObject:suffix];
    if (!bib && !tex) { [self installSyntax:nil];return; }
    BOOL check=self.sourceChecksEnabled;
    BLTeXSyntax *(^analyze)(void)=^{ return bib ? texBibliographySyntax(text) : texSourceSyntax(text,check); };
    if (text.length<48000) { [self installSyntax:analyze()];return; }
    self.syntax=nil;
    [self refreshSourceIssues];
    if (!self.syntaxQueue) {
        self.syntaxQueue=[NSOperationQueue new];
        self.syntaxQueue.maxConcurrentOperationCount=1;
        self.syntaxQueue.qualityOfService=NSQualityOfServiceUserInitiated;
    }
    __weak BLTeXEditor *weak=self;
    [self.syntaxQueue addOperationWithBlock:^{
        @autoreleasepool {
            BLTeXSyntax *result=analyze();
            dispatch_async(dispatch_get_main_queue(),^{
                BLTeXEditor *owner=weak;
                if (owner.syntaxTicket==ticket && [owner.active isEqual:path] && [owner.source.string isEqual:text])
                    [owner installSyntax:result];
            });
        }
    }];
}

- (void)refreshSourceIssues {
    NSString *text=self.source.string;
    NSMutableArray *entries=[NSMutableArray array];
    if ([self.syntaxPath isEqual:self.active] && [self.syntaxText isEqual:text]) {
        for (NSDictionary *problem in self.syntax.issues) {
            NSMutableDictionary *row=problem.mutableCopy;
            NSRange range=[row[@"range"] rangeValue];
            row[@"line"]=@(lineNumber(text,range.location));
            row[@"source"]=@"Live check";
            row[@"error"]=@NO;
            [entries addObject:row];
        }
    }
    if (self.active.length && (self.issues.count || self.warningRevision==self.revision)) {
        NSMutableDictionary *byLine=[NSMutableDictionary dictionary];
        for (NSDictionary *row in self.issues) if ([row[@"file"] isEqual:self.active] && [row[@"line"] unsignedIntegerValue]) {
            NSNumber *line=row[@"line"];
            if (!byLine[line]) byLine[line]=[NSMutableArray array];
            [byLine[line] addObject:@{@"line":line,@"message":row[@"message"],@"source":@"Compile error",@"error":@YES}];
        }
        if (self.warningRevision && self.warningRevision==self.revision) for (NSDictionary *row in self.buildWarnings) {
            NSNumber *line=row[@"line"];
            if (![row[@"path"] isEqual:self.active] || !line.unsignedIntegerValue || [row[@"kind"] hasSuffix:@"box"]) continue;
            if (!byLine[line]) byLine[line]=[NSMutableArray array];
            [byLine[line] addObject:@{@"line":line,@"message":row[@"detail"],@"source":@"Compile warning",@"error":@NO}];
        }
        NSUInteger number=1;
        for (NSUInteger start=0;byLine.count && start<text.length;number++) {
            NSRange line=[text lineRangeForRange:NSMakeRange(start,0)];
            for (NSDictionary *found in byLine[@(number)]) {
                NSMutableDictionary *row=found.mutableCopy;
                row[@"range"]=[NSValue valueWithRange:line];
                [entries addObject:row];
            }
            [byLine removeObjectForKey:@(number)];
            start=NSMaxRange(line);
        }
    }
    [entries sortUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
        NSComparisonResult result=[a[@"line"] compare:b[@"line"]];
        return result==NSOrderedSame ? [b[@"error"] compare:a[@"error"]] : result;
    }];
    NSMutableDictionary *lines=[NSMutableDictionary dictionary];
    BOOL hasError=NO;
    for (NSDictionary *row in entries) {
        NSUInteger at=[row[@"range"] rangeValue].location;
        if (at>=text.length) continue;
        NSNumber *key=@([text lineRangeForRange:NSMakeRange(at,0)].location);
        if (!lines[key]) lines[key]=[NSMutableArray array];
        [lines[key] addObject:row];
        hasError|=[row[@"error"] boolValue];
    }
    self.sourceIssues=entries;
    self.gutterIssues=lines;
    self.sourceIssueButton.image=icon(hasError ? @"exclamationmark.circle.fill" : @"exclamationmark.triangle");
    self.sourceIssueButton.contentTintColor=BLRGB(hasError ? 0xB63731 : 0x97630E);
    NSString *label=[NSString stringWithFormat:@"%lu %@ in %@",entries.count,entries.count==1 ? @"issue" : @"issues",self.active.lastPathComponent ?: @"source"];
    self.sourceIssueButton.toolTip=label;
    [self.sourceIssueButton setAccessibilityLabel:label];
    self.source.needsDisplay=YES;
    self.needsLayout=YES;
}

- (NSMenu *)sourceIssuesMenu:(NSArray<NSDictionary *> *)rows {
    NSMenu *menu=actions(@"Source diagnostics");
    for (NSDictionary *row in rows) {
        NSString *title=[NSString stringWithFormat:@"Line %@ · %@",row[@"line"],row[@"message"]];
        NSMenuItem *command=item(menu,title,[row[@"error"] boolValue] ? @"exclamationmark.circle" : @"exclamationmark.triangle",self,@selector(jumpToSourceIssue:));
        command.toolTip=[NSString stringWithFormat:@"%@ · %@",row[@"source"],row[@"message"]];
        command.representedObject=row;
    }
    return menu;
}
- (void)showSourceIssues:(NSView *)sender {
    if (!self.sourceIssues.count) return;
    NSView *anchor=[sender isKindOfClass:NSView.class] ? sender : self.sidebar;
    [BLGlassMenu show:[self sourceIssuesMenu:self.sourceIssues] below:anchor];
}
- (BOOL)showIssuesAtLineStart:(NSUInteger)start point:(NSPoint)point {
    NSArray *rows=self.gutterIssues[@(start)];
    if (!rows.count) return NO;
    [BLGlassMenu show:[self sourceIssuesMenu:rows] at:point inView:self.source];
    return YES;
}
- (void)jumpToSourceIssue:(NSMenuItem *)sender {
    NSDictionary *row=sender.representedObject;
    if (![self.sourceIssues containsObject:row]) return;
    NSRange range=[row[@"range"] rangeValue];
    if (NSMaxRange(range)>self.source.string.length) return;
    [self expandEverything]; [self focusSource];
    self.source.selectedRange=range;
    [self.source scrollRangeToVisible:range];
}
- (void)addSourceCheckItems:(NSMenu *)menu {
    if (self.sourceIssues.count) item(menu,@"Source diagnostics…",@"exclamationmark.triangle",self,@selector(showSourceIssues:));
    if (isMain(self.active)) {
        NSMenuItem *toggle=item(menu,@"Check This File While Typing",@"checkmark.circle",self,@selector(toggleSourceChecks:));
        toggle.state=self.sourceChecksEnabled;
        toggle.enabled=!self.readOnly && !self.brokenProject;
    }
}
- (void)toggleSourceChecks:(id)sender {
    (void)sender;
    if (!isMain(self.active) || self.readOnly || self.brokenProject) return;
    NSMutableArray *files=[self.settingsData[@"unchecked"] mutableCopy] ?: [NSMutableArray array];
    if ([files containsObject:self.active]) [files removeObject:self.active];
    else [files addObject:self.active];
    self.settingsData[@"unchecked"]=files;
    self.syntaxPath=nil;
    [self refreshSyntax];
    if (self.changed) self.changed();
}
