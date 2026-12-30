// Preview windows are owned by this project, never by a shared singleton.
- (void)resetSplit:(id)sender { (void)sender; self.split=.52; self.requestedSideWidth=0; self.needsLayout=YES; }
- (BOOL)navigationPaneVisible { return self.sideWidth>0; }
- (NSDictionary *)workspaceState {
    BLPreviewAnchor a=self.savedViewport && !self.pdf.document ? self.restoredAnchor : previewAnchor(self.pdf);
    NSMutableDictionary *positions=[NSMutableDictionary dictionary];
    for (NSString *path in self.selections) if (self.files[path] && ![path isEqual:self.active]) {
        positions[path]=@[NSStringFromRange(self.selections[path].rangeValue),self.sourceOffsets[path] ?: NSStringFromPoint(NSZeroPoint)];
    }
    return @{@"positions":positions,@"tabs":self.openTabs.copy ?: @[],@"folded":self.folded.allObjects,@"times":self.settingsData[@"times"] ?: @[],@"file":self.active ?: @"", @"range":NSStringFromRange(self.source.selectedRange),
        @"source":NSStringFromPoint(self.sourceScroll.contentView.bounds.origin),@"layout":@(self.layoutMode),
        @"side":@(self.sidePreference),@"width":@(self.requestedSideWidth),@"split":@(self.split),@"page":@(a.page),@"fit":@(a.fit),
        @"center":NSStringFromPoint(a.fraction),@"zoom":@(a.zoom),@"auto":@(self.automatic),@"preferPDF":@(self.preferPDF)};
}
- (BLPreviewAnchor)restoredAnchor {
    NSDictionary *s=self.savedViewport;
    return (BLPreviewAnchor){.page=[s[@"page"] unsignedIntegerValue],.fit=[s[@"fit"] boolValue],
        .zoom=[s[@"zoom"] doubleValue],.fraction=NSPointFromString(s[@"center"] ?: @"")};
}
- (void)restoreWorkspace:(NSDictionary *)s {
    if (!s.count) return;
    if (!self.buildStats && [s[@"times"] isKindOfClass:NSArray.class] && [s[@"times"] count]) {
        NSArray *history=validatedTimings(s[@"times"]);
        if (history.count) self.settingsData[@"times"]=history;
    }
    if ([s[@"file"] isKindOfClass:NSString.class] && self.files[s[@"file"]] && ![s[@"file"] isEqual:self.active]) [self openPath:s[@"file"]];
    [self restoreOpenTabs:s[@"tabs"]];
    if ([s[@"positions"] isKindOfClass:NSDictionary.class]) for (NSString *path in s[@"positions"]) {
        NSArray *place=s[@"positions"][path];
        if (!self.files[path] || ![place isKindOfClass:NSArray.class] || place.count!=2 ||
            ![place[0] isKindOfClass:NSString.class] || ![place[1] isKindOfClass:NSString.class]) continue;
        self.selections[path]=[NSValue valueWithRange:NSRangeFromString(place[0])];
        self.sourceOffsets[path]=place[1];
    }
    if ([s[@"folded"] isKindOfClass:NSArray.class]) {
        [self.folded removeAllObjects];
        for (id name in s[@"folded"]) if ([name isKindOfClass:NSString.class]) [self.folded addObject:name];
        [self refreshTree];
    }
    self.layoutMode=MAX(0,MIN(2,[s[@"layout"] integerValue])); self.sidePreference=[s[@"side"] integerValue];
    self.requestedSideWidth=MAX(0,MIN(650,[s[@"width"] doubleValue]));
    self.split=MAX(.15,MIN(.85,[s[@"split"] doubleValue]));
    self.preferPDF=[s[@"preferPDF"] boolValue]; self.automatic=[s[@"auto"] boolValue] && !self.readOnly;
    [self updateControls]; [self layoutSubtreeIfNeeded];
    if (s[@"range"]) {
        NSRange range=NSRangeFromString(s[@"range"]);
        if (range.location<=self.source.string.length && range.length<=self.source.string.length-range.location)
            self.source.selectedRange=range;
    }
    if ([s[@"source"] isKindOfClass:NSString.class]) {
        [self.source.layoutManager ensureLayoutForTextContainer:self.source.textContainer];
        scrollPane(self.sourceScroll,NSPointFromString(s[@"source"]));
    }
    if (s[@"page"]) {
        self.savedViewport=s;
        if (self.pdf.document) { restorePreview(self.pdf,self.restoredAnchor); self.savedViewport=nil; }
    }
}
- (void)toggleFocusLayout:(BOOL)focus {
    if (focus) {
        self.focusState=self.workspaceState; self.layoutMode=1; self.sidePreference=-1;
        [self focusSource];
    } else if (self.focusState) {
        self.sidePreference=[self.focusState[@"side"] integerValue];
        self.layoutMode=[self.focusState[@"layout"] integerValue];
        self.focusState=nil; self.needsLayout=YES;
    }
}
- (void)cyclePane:(BOOL)reverse {
    NSMutableArray *views=[NSMutableArray array];
    for (NSView *v in @[self.tree,self.outline,self.source,self.pdf,self.log]) if (!v.hiddenOrHasHiddenAncestor) [views addObject:v];
    if (!views.count) return;
    NSInteger i=[views indexOfObject:self.window.firstResponder];
    if (i==NSNotFound && self.pdfHasFocus) i=[views indexOfObject:self.pdf];
    if (i==NSNotFound) i=reverse ? 0 : -1;
    NSInteger count=(NSInteger)views.count;
    [self.window makeFirstResponder:views[(i+count+(reverse ? -1 : 1))%count]];
}
- (NSMenu *)previewMenu {
    NSMenu *m=actions(@"Preview tools");
    for (NSString *title in @[@"Fit width",@"Fit page",@"Actual size",@"Exact zoom…",@"Page thumbnails",@"Open separate preview",@"Compare last two builds"]) {
        NSMenuItem *action=item(m,title,nil,self,@selector(previewAction:));
        action.tag=m.numberOfItems-1;
        action.enabled=self.renderedPDF!=nil && (action.tag!=6 || self.priorPDF);
        if (action.tag==4) action.state=self.thumbs!=nil;
    }
    return m;
}
- (NSImage *)reviewImageForPage:(NSUInteger)page {
    if (!page || page>self.pdf.document.pageCount) return nil;
    PDFPage *target=[self.pdf.document pageAtIndex:page-1];
    [self showPDF]; [self.pdf goToPage:target];
    return [target thumbnailOfSize:NSMakeSize(1400,1700) forBox:kPDFDisplayBoxCropBox];
}
- (NSImage *)libraryThumbnail {
    return self.pdf.document.pageCount ? [[self.pdf.document pageAtIndex:0] thumbnailOfSize:NSMakeSize(300,390) forBox:kPDFDisplayBoxCropBox] : nil;
}
- (void)closePreviews {
    [self.isolation cancel]; self.isolation=nil;
    [self.gridPreview close]; self.gridPreview=nil; self.gridText=nil;
    if (self.previewObserver) [NSNotificationCenter.defaultCenter removeObserver:self.previewObserver];
    self.previewObserver=nil; self.oldOutput=nil; self.external=nil;
    [self.detached close]; [self.comparison close]; self.detached=self.comparison=nil;
    self.thumbs.PDFView=nil; [self.thumbs removeFromSuperview]; self.thumbs=nil;
}
- (void)synchronizePreviews {
    if (self.external && self.detached.visible) {
        BLPreviewAnchor a=previewAnchor(self.external);
        self.external.document=self.pdf.document;
        restorePreview(self.external,a);
    }
    if (self.oldOutput && self.comparison.visible && self.priorPDF) {
        self.oldOutput.document=[[PDFDocument alloc] initWithData:self.priorPDF];
        [self alignComparison];
    }
}
- (void)alignComparison {
    if (!self.comparison.visible) return;
    BLPreviewAnchor a=previewAnchor(self.pdf);
    a.fit=self.oldOutput.autoScales; a.zoom=self.oldOutput.scaleFactor;
    restorePreview(self.oldOutput,a);
}
- (NSWindow *)windowForPreview:(NSString *)title view:(PDFView *)pdf {
    NSWindow *w=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,660,750)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed=NO; w.title=title; w.contentView=pdf;
    pdf.displayMode=kPDFDisplaySinglePageContinuous; pdf.autoScales=YES;
    [w center]; [w makeKeyAndOrderFront:nil]; return w;
}
- (void)previewAction:(NSMenuItem *)item {
    if (!self.renderedPDF) return;
    [self showPDF];
    PDFPage *page=[self.pdf.document pageAtIndex:previewPage(self.pdf)];
    NSRect box=[page boundsForBox:self.pdf.displayBox];
    CGFloat sx=(NSWidth(self.pdf.bounds)-24)/MAX(1,NSWidth(box));
    CGFloat sy=(NSHeight(self.pdf.bounds)-24)/MAX(1,NSHeight(box));
    if (item.tag<3) {
        setPreviewScale(self.pdf,item.tag==2 ? 1 : item.tag ? MIN(sx,sy) : sx);
        return;
    }
    if (item.tag==3) {
        BLTextPromptWithAction(self.window,@"PDF zoom",@"Enter a percentage from 10% to 1000%.",previewPercentage(self.pdf),@"Apply",^(NSString *s){
            CGFloat scale;
            if (parsePreviewScale(s,&scale)) setPreviewScale(self.pdf,scale);
            else [self showError:@"Enter a zoom percentage from 10% to 1000%."];
        });
    } else if (item.tag==4) {
        if (self.thumbs) { self.thumbs.PDFView=nil; [self.thumbs removeFromSuperview]; self.thumbs=nil; }
        else {
            self.thumbs=[[BLTeXPageStrip alloc] initWithFrame:NSMakeRect(0,0,105,400)];
            self.thumbs.PDFView=self.pdf;
            [self addSubview:self.thumbs];
        }
        self.needsLayout=YES;
    } else if (item.tag==5) {
        if (!self.detached) {
            BLTeXPDF *p=[BLTeXPDF new]; p.project=self;
            self.external=p;
            self.detached=[self windowForPreview:self.root view:p];
        }
        [self.detached makeKeyAndOrderFront:nil];
        self.external.document=self.pdf.document;
        restorePreview(self.external,previewAnchor(self.pdf));
    } else if (self.priorPDF) {
        if (!self.comparison) {
            BLTeXPDF *p=[BLTeXPDF new];
            self.oldOutput=p;
            self.comparison=[self windowForPreview:@"Previous build" view:p];
            __weak BLTeXEditor *owner=self;
            NSClipView *clip=self.pdf.documentView.enclosingScrollView.contentView;
            clip.postsBoundsChangedNotifications=YES;
            self.previewObserver=[NSNotificationCenter.defaultCenter addObserverForName:NSViewBoundsDidChangeNotification object:clip
                queue:nil usingBlock:^(NSNotification *note){ (void)note; [owner alignComparison]; }];
        }
        [self.comparison makeKeyAndOrderFront:nil];
        [self synchronizePreviews];
        NSScreen *screen=self.window.screen;
        if (screen && NSWidth(screen.visibleFrame)>1000) {
            NSRect r=screen.visibleFrame; r.size.width=floor(r.size.width/2);
            [self.comparison setFrame:r display:YES]; [self.window setFrame:NSOffsetRect(r,r.size.width,0) display:YES];
        }
    }
}
- (NSTimeInterval)buildDelay { return [self.settingsData[@"delay"] doubleValue] ?: 1.5; }
- (void)addBuildOptions:(NSMenu *)menu {
    NSMenu *delay=childMenu(menu,@"Auto compile delay",@"timer");
    for (NSNumber *seconds in @[@0.5,@1.5,@3,@5,@10,@30]) {
        NSMenuItem *row=item(delay,[NSString stringWithFormat:@"%@ s",seconds],nil,self,@selector(changeDelay:));
        row.representedObject=seconds; row.state=seconds.doubleValue==self.buildDelay;
    }
    item(menu,self.pausedAuto ? @"Resume auto compile" : @"Pause auto compile",@"pause.circle",self,@selector(pauseBuilds:)).enabled=self.automatic;
    NSMenu *profiles=childMenu(menu,@"Build profiles",@"list.bullet.rectangle");
    item(profiles,@"Save current settings…",@"plus",self,@selector(saveProfile:)).enabled=!self.readOnly;
    for (NSString *key in sortedPaths(self.profileList)) {
        NSMenuItem *opt=item(profiles,key,nil,self,@selector(loadProfile:));
        opt.enabled=!self.readOnly && self.files[self.profileList[key][@"main"]]!=nil;
    }
    NSMenu *chapters=childMenu(menu,@"Compile one chapter",@"doc.plaintext");
    NSString *root=decodeText(self.files[self.root]) ?: @"";
    for (NSTextCheckingResult *match in [pattern(@"\\\\include\\s*\\{([^{}]+)\\}") matchesInString:root options:0 range:NSMakeRange(0,root.length)]) {
        if (!commentedAt(root,match.range.location)) item(chapters,[root substringWithRange:[match rangeAtIndex:1]],nil,self,@selector(buildOne:)).enabled=!self.readOnly;
    }
    if (!chapters.numberOfItems) item(chapters,@"No included chapters",nil,nil,NULL).enabled=NO;
    item(menu,@"Show overfull lines in PDF",@"rectangle.dashed",self,@selector(toggleBoxes:)).state=self.showBoxes;
    item(menu,@"Diagnostics & reproducibility",nil,nil,NULL).submenu=self.diagnosticMenu;
    item(menu,@"Build summary",@"clock",self,@selector(summary:)).enabled=self.buildStats.length>0;
    item(menu,@"Warnings and missing packages…",@"exclamationmark.triangle",self,@selector(warningList:)).enabled=self.buildWarnings.count>0;
}
- (void)pauseBuilds:(id)sender {
    (void)sender; self.pausedAuto=!self.pausedAuto;
    if (self.pausedAuto) [self.pendingCompile invalidate]; else if (self.automatic) [self scheduleCompilation];
}
- (void)changeDelay:(NSMenuItem *)item {
    if (self.readOnly) return;
    self.settingsData[@"delay"]=item.representedObject; if (self.changed) self.changed();
    if (self.automatic) [self scheduleCompilation];
}
- (void)saveProfile:(id)sender {
    (void)sender;
    BLTextPrompt(self.window,@"Build profile",@"Save this main file and engine together.",self.root.stringByDeletingPathExtension,^(NSString *value){
        if (!value.length || self.readOnly) return;
        self.profileList[value]=@{@"main":self.root,@"engine":self.engine}; self.settingsData[@"profiles"]=self.profileList;
        if (self.changed) self.changed();
    });
}
- (void)loadProfile:(NSMenuItem *)item {
    NSDictionary *p=self.profileList[item.title];
    if (!p || !self.files[p[@"main"]] || self.readOnly) return;
    self.root=p[@"main"]; self.engine=p[@"engine"]; [self refreshTree]; [self projectChanged];
}
- (void)buildOne:(NSMenuItem *)sender {
    if (self.busy) [self stop];
    self.partial=sender.title; [self compile:nil];
}
- (NSDictionary *)inputsForChapter:(NSString *)chapter {
    NSMutableDictionary *files=self.files.mutableCopy;
    if (!chapter.length) return files;
    NSStringEncoding encoding=0; NSData *prefix=nil;
    NSString *input=decodeSource(files[self.root],&encoding,&prefix);
    NSString *directive=[NSString stringWithFormat:@"\\includeonly{%@}",chapter];
    NSRegularExpression *already=pattern(@"\\\\includeonly\\s*\\{[^{}]*\\}");
    NSTextCheckingResult *old=[already firstMatchInString:input options:0 range:NSMakeRange(0,input.length)];
    if (old) input=[input stringByReplacingCharactersInRange:old.range withString:directive];
    else {
        NSRange mark=[input rangeOfString:@"\\begin{document}"];
        if (mark.location==NSNotFound) return files;
        input=[input stringByReplacingCharactersInRange:NSMakeRange(mark.location,0) withString:directive];
    }
    NSMutableData *data=prefix.mutableCopy ?: [NSMutableData data];
    NSData *encoded=[input dataUsingEncoding:encoding];
    if (encoded.length) { [data appendData:encoded]; files[self.root]=data; }
    return files;
}
- (void)captureBuild:(NSString *)log pdf:(NSData *)pdf start:(NSTimeInterval)time partial:(NSString *)chapter {
    NSTextCheckingResult *program=[pattern(@"^This is (pdfTeX|XeTeX|LuaHBTeX|LuaTeX)") firstMatchInString:log options:0 range:NSMakeRange(0,log.length)];
    NSString *engine=program ? [log substringWithRange:[program rangeAtIndex:1]] : self.engine;
    NSString *bib=[log localizedCaseInsensitiveContainsString:@"biber "] ? @"Biber" : [log localizedCaseInsensitiveContainsString:@"bibtex "] ? @"BibTeX" : @"None";
    NSUInteger passes=[pattern(@"^This is (?:pdfTeX|XeTeX|LuaHBTeX|LuaTeX)") numberOfMatchesInString:log options:0 range:NSMakeRange(0,log.length)];
    self.buildStats=[NSString stringWithFormat:@"%@%@\n%@  ·  %.2f s  ·  %lu pass%@\nBibliography  ·  %@\nPDF  ·  %@",
        self.root,chapter ? [@"  /  " stringByAppendingString:chapter] : @"",engine,NSProcessInfo.processInfo.systemUptime-time,passes,passes==1 ? @"" : @"es",bib,
        pdf ? [NSByteCountFormatter stringFromByteCount:pdf.length countStyle:NSByteCountFormatterCountStyleFile] : @"No output"];
    NSMutableDictionary *groups=[NSMutableDictionary dictionary];
    NSString *current=self.root;
    NSRegularExpression *path=pattern(@"\\((?:\\./)?([^()]+?\\.tex)(?: |$)");
    NSRegularExpression *lines=pattern(@"(?:on input line |at lines? |\\.tex:)([0-9]+)");
    for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
        NSRange all=NSMakeRange(0,line.length);
        NSTextCheckingResult *src=[path firstMatchInString:line options:0 range:all];
        if (src && self.files[[line substringWithRange:[src rangeAtIndex:1]]]) current=[line substringWithRange:[src rangeAtIndex:1]];
        if (![line containsString:@"Warning:"] && ![line containsString:@"Overfull"] && ![line containsString:@"Underfull"] &&
            !([line containsString:@".sty"] && [line containsString:@"not found"])) continue;
        NSTextCheckingResult *where=[lines firstMatchInString:line options:0 range:all];
        NSNumber *number=where ? @([[line substringWithRange:[where rangeAtIndex:1]] integerValue]) : @0;
        NSString *kind=[line containsString:@"Overfull"] ? @"Overfull box" : [line containsString:@"Underfull"] ? @"Underfull box" : @"Warning";
        NSString *detail=line;
        NSTextCheckingResult *pkg=[pattern(@"([a-zA-Z0-9_.-]+\\.sty).*not found") firstMatchInString:line options:0 range:all];
        if (pkg) {
            NSString *file=[line substringWithRange:[pkg rangeAtIndex:1]];
            kind=@"Missing package";
            NSString *ls=[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"texlive/texmf-dist/ls-R"];
            NSString *inventory=[NSString stringWithContentsOfFile:ls encoding:NSUTF8StringEncoding error:NULL];
            NSString *result=!inventory ? @"Runtime index unavailable" :
                [inventory containsString:[NSString stringWithFormat:@"\n%@\n",file]] ? @"In bundled runtime. Check the import path." : @"Absent from this project and bundled runtime";
            detail=[NSString stringWithFormat:@"%@ · %@",file,result];
            for (NSString *path in self.files) if ([path.lastPathComponent isEqual:file]) { detail=[@"Check the import path for " stringByAppendingString:path]; break; }
        }
        NSString *key=[NSString stringWithFormat:@"%@ • %@ • %@",current,kind,line];
        NSMutableDictionary *row=groups[key];
        if (!row) groups[key]=row=[@{@"path":current,@"detail":detail,@"line":number,@"kind":kind,@"count":@0} mutableCopy];
        row[@"count"]=@([row[@"count"] integerValue]+1);
    }
    self.buildWarnings=[groups objectsForKeys:[groups.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)] notFoundMarker:@{}];
}
- (void)summary:(id)sender { (void)sender; BLMessage(self.window,@"Build summary",self.buildStats); }
- (void)warningList:(id)sender {
    (void)sender;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *issue in self.buildWarnings) [rows addObject:@[[NSString stringWithFormat:@"%@  ·  %@  ·  Line %@  ×%@",issue[@"path"],issue[@"kind"],issue[@"line"],issue[@"count"]],issue[@"detail"]]];
    NSArray *warnings=self.buildWarnings;
    BLReviewRows(self.window,@"Build warnings",@"Repeated messages are grouped by source and type.",rows,@"Show source",NO,^(NSIndexSet *picked){
        NSDictionary *info=warnings[picked.firstIndex];
        [self openPath:info[@"path"]]; [self jumpToLine:MAX(1,[info[@"line"] integerValue])];
        if ([info[@"kind"] isEqual:@"Overfull box"] && self.map) [self syncCursor:nil];
    });
}

- (void)sizePanes:(id)sender {
    (void)sender;
    NSString *current=[NSString stringWithFormat:@"%ld, %.0f",(long)(self.requestedSideWidth ?: self.sideWidth ?: 220),self.split*100];
    BLTextPromptWithAction(self.window,@"Pane sizes",@"Files width in points, then source width as a percentage of the remaining space.",current,@"Apply",^(NSString *s){
        NSArray *parts=[s componentsSeparatedByString:@","];
        if (parts.count!=2 || [parts[0] doubleValue]<120 || [parts[0] doubleValue]>650 || [parts[1] doubleValue]<15 || [parts[1] doubleValue]>85) {
            [self showError:@"Use 120–650 points and 15–85%. For example, 220, 55."]; return;
        }
        self.requestedSideWidth=[parts[0] doubleValue]; self.sidePreference=1; self.split=[parts[1] doubleValue]/100; self.needsLayout=YES;
    });
}
- (void)clearBoxMarks {
    self.overlaySerial++;
    for (PDFAnnotation *mark in self.warningMarks) [mark.page removeAnnotation:mark];
    self.warningMarks=[NSMutableArray array];
}
- (void)toggleBoxes:(id)sender {
    (void)sender; self.showBoxes=!self.showBoxes; [self clearBoxMarks]; [self drawBoxMarks];
}
- (void)drawBoxMarks {
    if (!self.showBoxes || !self.map || !self.pdf.document || self.revision!=self.renderedRevision) return;
    [self markNextBox:0 ticket:self.overlaySerial];
}
- (void)markNextBox:(NSUInteger)i ticket:(NSUInteger)serial {
    while (i<self.buildWarnings.count && (![self.buildWarnings[i][@"kind"] isEqual:@"Overfull box"] || ![self.buildWarnings[i][@"line"] integerValue])) i++;
    if (i>=self.buildWarnings.count || serial!=self.overlaySerial || !self.showBoxes) return;
    NSDictionary *warning=self.buildWarnings[i]; __weak BLTeXEditor *weak=self;
    [self.map locateFile:warning[@"path"] line:[warning[@"line"] unsignedIntegerValue] column:1 completion:^(NSArray<NSDictionary *> *boxes) {
        BLTeXEditor *editor=weak;
        if (!editor || serial!=editor.overlaySerial || !editor.showBoxes) return;
        NSDictionary *b=boxes.firstObject; NSUInteger page=[b[@"page"] unsignedIntegerValue];
        if (page && page<=editor.pdf.document.pageCount) {
            PDFPage *target=[editor.pdf.document pageAtIndex:page-1];
            NSRect media=[target boundsForBox:kPDFDisplayBoxMediaBox], rect=[b[@"rect"] rectValue];
            rect=NSMakeRect(NSMinX(media)+NSMinX(rect),NSMaxY(media)-NSMaxY(rect),NSWidth(rect),NSHeight(rect));
            PDFAnnotation *mark=[[PDFAnnotation alloc] initWithBounds:NSInsetRect(rect,-2,-1) forType:PDFAnnotationSubtypeSquare withProperties:nil];
            mark.color=[BLRGB(0xCE4B26) colorWithAlphaComponent:.85]; mark.shouldPrint=NO;
            mark.contents=warning[@"detail"]; [target addAnnotation:mark]; [editor.warningMarks addObject:mark];
        }
        dispatch_async(dispatch_get_main_queue(),^{ [weak markNextBox:i+1 ticket:serial]; });
    }];
}

- (NSArray<NSDictionary *> *)reviewDiagnostics {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSArray *group in @[self.issues ?: @[],self.buildWarnings ?: @[]]) {
        for (NSDictionary *d in group) {
            NSString *name=d[@"file"] ?: d[@"path"];
            NSString *location=[d[@"line"] integerValue] ? [NSString stringWithFormat:@"%@, line %@",name,d[@"line"]] : (name.length ? name : @"Build log");
            NSString *heading=[NSString stringWithFormat:@"%@, %@",d[@"kind"] ?: @"Error",location];
            [rows addObject:@{@"heading":heading,@"text":d[@"message"] ?: d[@"detail"] ?: @"",@"diagnostic":d}];
        }
    }
    return rows;
}
- (void)openReviewDiagnostic:(NSDictionary *)row {
    NSDictionary *d=row[@"diagnostic"];
    // A compile can finish while the outline is open. Never use a stale index.
    NSUInteger index=[self.issues indexOfObject:d];
    BOOL error=self.issues && index!=NSNotFound;
    if (!error && ![self.buildWarnings containsObject:d]) {
        BLMessage(self.window,@"Build results changed",@"Reopen the review outline for the latest diagnostics.");
        return;
    }
    if (error) { self.currentIssue=index; [self displayIssue:index]; }
    NSString *path=d[@"file"] ?: d[@"path"];
    if (self.files[path] && [d[@"line"] integerValue]>0) {
        [self revealIssue:@{@"file":path,@"line":d[@"line"]}];
    } else {
        if (!self.showLogs) [self toggleLog:nil];
        [self.window makeFirstResponder:self.log];
        if (error && d[@"range"]) {
            NSRange r=[d[@"range"] rangeValue];
            if (r.location!=NSNotFound && NSMaxRange(r)<=self.log.string.length) self.log.selectedRange=r;
        }
    }
}

// History recovery deliberately uses the normal source editor for replacements
// so one Undo returns the previous contents and unrelated files keep their undo.
- (NSArray *)recoverableSources:(NSString *)archive {
    NSDictionary *files=parseProject(archive)[@"files"];
    NSMutableArray *choices=[NSMutableArray array];
    for (NSString *path in sortedPaths(files)) {
        NSString *base=files[path];
        if (![BLTeXCompiler isValidProjectPath:path] || !isSource(path) || ![base isKindOfClass:NSString.class] ||
            (!self.files[path] && !pathAvailable(self.files,path))) continue;
        NSData *bytes=[[NSData alloc] initWithBase64EncodedString:base options:0];
        if (!bytes || bytes.length>maxProjectBytes || [bytes isEqual:self.files[path]]) continue;
        NSString *text=decodeText(bytes);
        if (!text) continue;
        NSString *state=self.files[path] ? @"Replace" : @"Recover deleted file";
        NSRange prefix=[text rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,MIN(90,text.length))];
        NSString *excerpt=[[text substringWithRange:prefix] stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
        [choices addObject:@[path,[NSString stringWithFormat:@"%@  ·  %@",state,excerpt],bytes]];
    }
    return choices;
}
- (BOOL)recoverSource:(NSString *)path bytes:(NSData *)bytes {
    if (self.brokenProject || self.readOnly || !self.loaded || !bytes || !isSource(path) ||
        ![BLTeXCompiler isValidProjectPath:path]) return NO;
    NSUInteger total=bytes.length;
    for (NSString *name in self.files) if (![name isEqual:path]) total+=[self.files[name] length];
    if (total>maxProjectBytes) return NO;
    NSString *text=decodeText(bytes);
    if (!text) return NO;
    if (!self.files[path]) {
        if (!pathAvailable(self.files,path) || self.files.count>=maxFiles) return NO;
        self.files[path]=bytes;
        [self.fileUndo removeObjectForKey:path];
        [self openPath:path]; [self projectChanged];
    } else {
        // A changed encoding or BOM cannot be undone by a text-only edit.
        // Validate the complete would-be output before touching the draft.
        NSStringEncoding enc=0; NSData *prefix=nil;
        decodeSource(self.files[path],&enc,&prefix);
        NSData *data=[text dataUsingEncoding:enc];
        if (!data) return NO;
        NSMutableData *out=prefix.mutableCopy ?: [NSMutableData data]; [out appendData:data];
        if (![out isEqual:bytes]) return NO;
        [self openPath:path]; [self expandEverything];
        [self.source breakUndoCoalescing];
        [self.source insertText:text replacementRange:NSMakeRange(0,self.source.string.length)];
        [self.source breakUndoCoalescing];
        if (![self.files[path] isEqual:bytes]) return NO;
        [self.sourceUndo setActionName:@"Restore source file"];
    }
    [self focusSource]; return YES;
}
- (void)chooseSourceFromHistory:(NSString *)archive panel:(NSWindow *)panel done:(dispatch_block_t)done {
    if (self.brokenProject || self.readOnly) return;
    NSArray *choices=[self recoverableSources:archive];
    if (!choices.count) { BLMessage(panel,@"No changed source files",@"This version has no changed or deleted source files that can be restored separately."); return; }
    NSUInteger revision=self.revision;
    BLReviewRows(panel,@"Restore one source file",@"Only the selected file changes. An existing file can be restored to its current text with Undo.",choices,@"Restore",NO,^(NSIndexSet *picked){
        if (picked.firstIndex>=choices.count) return;
        NSArray *choice=choices[picked.firstIndex];
        if (self.revision!=revision || ![self recoverSource:choice[0] bytes:choice[2]]) {
            BLMessage(panel,@"Couldn’t restore this source",@"The draft changed, its encoding differs, or the file exceeds project limits. Open the version as a separate file to inspect it."); return;
        }
        done();
    });
}
