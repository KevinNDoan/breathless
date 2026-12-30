static NSView *settingsCard(NSView *parent,NSRect frame) {
    NSView *card=[[NSView alloc] initWithFrame:frame];
    card.wantsLayer=YES;
    card.layer.backgroundColor=pageColor().CGColor;
    card.layer.borderColor=lineColor().CGColor;
    card.layer.borderWidth=1;
    card.layer.cornerRadius=12;
    card.layer.cornerCurve=kCACornerCurveContinuous;
    [parent addSubview:card];
    return card;
}

static NSTextField *settingsLabel(NSView *parent,NSString *title,NSRect frame,CGFloat size,NSColor *color) {
    NSTextField *field=label(title,[NSFont systemFontOfSize:size],color);
    BLUseInterfaceType(field,size);
    field.frame=frame;
    [parent addSubview:field];
    return field;
}

static NSString *settingsBytes(NSDictionary *report,NSArray<NSString *> *keys) {
    if (!report) return @"Unavailable";
    unsigned long long total=0;
    for (NSString *key in keys) total+=[report[key] unsignedLongLongValue];
    return [NSByteCountFormatter stringFromByteCount:total countStyle:NSByteCountFormatterCountStyleFile];
}

- (void)settingsSetResume:(NSSwitch *)sender {
    self.libraryPreferences[@"resume"]=@(sender.state==NSControlStateValueOn);
    [self saveLibraryPreferences];
}

- (void)settingsChooseInterfaceSize:(NSButton *)sender {
    [BLGlassMenu show:self.interfaceSizeMenu below:sender];
}

- (void)revealLibraryInFinder:(id)sender {
    (void)sender;
    NSString *path=[self libraryQuery:@{@"action":@"storage"}][@"path"];
    if (!path.length) return;
    if (![NSFileManager.defaultManager fileExistsAtPath:path]) path=path.stringByDeletingLastPathComponent;
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:path]]];
}

- (void)showSettings:(id)sender {
    (void)sender;
    if (self.window.attachedSheet) return;
    [BLGlassMenu close];
    NSDictionary *storage=[self libraryQuery:@{@"action":@"storage"}];
    if (!self.settingsPanel) {
        self.settingsPanel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,500,354)
            styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
        self.settingsPanel.title=@"Settings";
        self.settingsPanel.releasedWhenClosed=NO;
        self.settingsPanel.hidesOnDeactivate=NO;
        self.settingsPanel.collectionBehavior=NSWindowCollectionBehaviorFullScreenAuxiliary;
        self.settingsPanel.appearance=[NSAppearance appearanceNamed:NSAppearanceNameAqua];
        self.settingsPanel.backgroundColor=sidebarColor();
        NSRect base=self.window.frame, panel=self.settingsPanel.frame;
        [self.settingsPanel setFrameOrigin:NSMakePoint(NSMidX(base)-NSWidth(panel)/2,NSMidY(base)-NSHeight(panel)/2)];
    }
    NSView *content=[[NSView alloc] initWithFrame:NSMakeRect(0,0,500,354)];
    settingsLabel(content,@"General",NSMakeRect(23,309,450,24),17,ink());
    NSView *general=settingsCard(content,NSMakeRect(22,195,456,103));
    settingsLabel(general,@"Reopen last workspace on launch",NSMakeRect(16,65,352,23),13,ink());
    NSSwitch *resume=[NSSwitch new];
    resume.frame=NSMakeRect(390,64,49,24);
    resume.state=[self.libraryPreferences[@"resume"] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
    resume.enabled=self.libraryPreferences!=nil;
    resume.target=self;
    resume.action=@selector(settingsSetResume:);
    [resume setAccessibilityLabel:@"Reopen last workspace on launch"];
    [general addSubview:resume];
    NSBox *separator=[NSBox new];
    separator.boxType=NSBoxSeparator;
    separator.frame=NSMakeRect(15,51,425,1);
    [general addSubview:separator];
    settingsLabel(general,@"Interface text size",NSMakeRect(16,16,270,22),13,ink());
    NSButton *size=BLActionButton([NSString stringWithFormat:@"%.0f%%  ▾",BLInterfaceScale()*100],self,@selector(settingsChooseInterfaceSize:),NO);
    size.frame=NSMakeRect(350,11,90,31);
    [size setAccessibilityLabel:@"Interface text size"];
    [size setAccessibilityValue:[NSString stringWithFormat:@"%.0f percent",BLInterfaceScale()*100]];
    [general addSubview:size];
    self.settingsInterfaceSize=size;

    settingsLabel(content,@"Library storage",NSMakeRect(23,153,272,24),17,ink());
    NSView *library=settingsCard(content,NSMakeRect(22,21,456,121));
    NSTextField *total=settingsLabel(library,settingsBytes(storage,@[@"disk"]),NSMakeRect(16,73,244,36),24,ink());
    [total setAccessibilityLabel:@"Library size on disk"];
    NSString *detail=storage ? [NSString localizedStringWithFormat:@"%@ %@, including Trash and version history",
        storage[@"files"], [storage[@"files"] unsignedIntegerValue]==1 ? @"file" : @"files"] : @"Library size could not be read.";
    settingsLabel(library,detail,NSMakeRect(16,50,428,21),12,muted());
    if (storage) {
        settingsLabel(library,[NSString stringWithFormat:@"Current files %@  ·  Versions %@",
            settingsBytes(storage,@[@"body",@"archives"]),settingsBytes(storage,@[@"history"])],NSMakeRect(16,19,425,21),12,muted());
    }
    NSButton *reveal=BLActionButton(@"Show in Finder",self,@selector(revealLibraryInFinder:),NO);
    reveal.enabled=[storage[@"path"] length]>0;
    reveal.frame=NSMakeRect(304,76,136,30);
    [library addSubview:reveal];
    BOOL opening=!self.settingsPanel.visible;
    self.settingsPanel.contentView=content;
    [self.settingsPanel makeKeyAndOrderFront:nil];
    if (opening) BLReveal(content,0,-4);
}
