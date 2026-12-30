// Shared Finder-style window strip. The NSWindow title remains the source
// used by Mission Control and accessibility even though we draw its label.
static const CGFloat menuOverflowWidth = 30;
static const CGFloat titleIconWidth = 24;
static const CGFloat menuTitleGap = 7;

static void placeTrailingControl(NSView *view, CGFloat *edge, CGFloat limit, CGFloat y,
                                 CGFloat width, CGFloat height, BOOL show) {
    view.hidden = !show || *edge-width<limit;
    if (view.hidden) return;
    view.frame = NSMakeRect(*edge-width,y-height/2,width,height);
    *edge -= width+3;
}

- (void)buildWindowBar {
    self.priorLocations=[NSMutableArray array];
    self.nextLocations=[NSMutableArray array];
    self.backButton=[self iconButton:@"arrow.left" title:@"Back" action:@selector(travel:)];
    self.forwardButton=[self iconButton:@"arrow.right" title:@"Forward" action:@selector(travel:)];
    self.visitNames=[NSMutableDictionary dictionary];
    for (NSButton *b in @[self.backButton,self.forwardButton])
        [b addGestureRecognizer:[[NSPressGestureRecognizer alloc] initWithTarget:self action:@selector(showHistoryList:)]];
    self.sidebarButton=[self iconButton:@"sidebar.left" title:@"Toggle sidebar" action:@selector(toggleNavigation:)];
    self.headerDivider=fillView(lineColor());
    self.titleField=[BLDocumentTitle new];
    self.titleField.delegate=self;
    self.titleField.editable=self.titleField.selectable=NO;
    self.titleField.drawsBackground=self.titleField.bordered=NO;
    self.titleField.usesSingleLineMode=YES;
    self.titleField.lineBreakMode=NSLineBreakByTruncatingTail;
    self.titleField.font=[NSFont systemFontOfSize:15];
    self.titleField.alignment=NSTextAlignmentCenter;
    self.titleField.wantsLayer=YES;
    self.titleField.layer.cornerRadius=7;
    self.titleField.layer.backgroundColor=NSColor.clearColor.CGColor;
    self.titleField.focusRingType=NSFocusRingTypeNone;
    self.titleField.textColor=ink();
    self.titleField.placeholderString=@"Untitled document";
    [self.titleField setAccessibilityLabel:@"Document name"];
    self.titleFolder=[self iconButton:@"folder" title:@"Browse files" action:@selector(browseLibrary:)];
    [self.titleFolder addGestureRecognizer:[[NSPanGestureRecognizer alloc] initWithTarget:self action:@selector(dragDocument:)]];
    self.titleDisclosure=[self iconButton:@"chevron.down" title:@"Document options" action:@selector(titleOptions:)];
    self.titleDisclosure.image=[self.titleDisclosure.image imageWithSymbolConfiguration:
        [NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightRegular]];
    self.exportButton=[self iconButton:@"square.and.arrow.up" title:@"Export" action:@selector(exportOptions:)];
    self.viewButton=[self iconButton:@"slider.horizontal.3" title:@"View options" action:@selector(viewOptions:)];
    self.discussionButton=(BLHoverButton *)[self iconButton:@"bubble.left" title:@"Comments" action:@selector(toggleDiscussion:)];
    self.librarySearchButton=[self iconButton:@"magnifyingglass" title:@"Search files (⌘F)" action:@selector(findEntry:)];
    self.libraryTitle=[[BLHoverButton alloc] initWithFrame:NSZeroRect];
    self.libraryTitle.title=@"breathless";
    self.libraryTitle.toolTip=@"Browse files";
    self.libraryTitle.font=self.titleField.font;
    self.libraryTitle.target=self;
    self.libraryTitle.action=@selector(browseLibrary:);

    self.showToolbar=[self iconButton:@"chevron.down" title:@"Show Toolbar (⌥⌘R)" action:@selector(toggleRibbon:)];
    self.historyButton=[self iconButton:@"clock.arrow.circlepath" title:@"Version history" action:@selector(showHistory:)];
    self.favoriteButton=[self iconButton:@"star" title:@"Add to Favorites" action:@selector(toggleFavorite:)];
    self.restoreButton=BLActionButton(@"Restore",self,@selector(restoreEntry:),YES);
    self.saveLabel=label(@"",[NSFont systemFontOfSize:12],muted());
    self.saveIcon=[NSImageView new];
    self.saveProjectButton=[BLHoverButton new];
    self.saveProjectButton.title=@"Save to .scriv";
    self.saveProjectButton.contentTintColor=BLAccent();
    self.saveProjectButton.toolTip=@"Update the linked Scrivener project (⌘S)";
    self.saveProjectButton.target=self;
    self.saveProjectButton.action=@selector(saveScrivener:);

    NSMutableArray<NSButton *> *menus=[NSMutableArray array];
    for (NSString *name in @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Tools",@"Help"]) {
        BLHoverButton *button=[BLHoverButton new];
        button.title=name;
        button.target=self;
        button.action=@selector(openMenu:);
        button.tag=menus.count;
        button.font=[NSFont systemFontOfSize:13];
        button.contentTintColor=ink();
        [menus addObject:button];
        [self.windowBar addSubview:button];
    }
    self.menuButtons=menus;
    self.extraMenus=[self iconButton:@"chevron.right.2" title:@"More menus" action:@selector(openMenu:)];
    ((BLHoverButton *)self.extraMenus).overflowHint=YES;
    self.extraMenus.tag=-1;

    for (NSButton *control in @[self.exportButton,self.viewButton,self.discussionButton,self.librarySearchButton,
        self.titleFolder,self.libraryTitle]) control.contentTintColor=BLRGB(0x303842);
    for (NSView *control in @[self.backButton,self.forwardButton,self.sidebarButton,self.headerDivider,
        self.titleFolder,self.titleField,self.libraryTitle,self.titleDisclosure,self.exportButton,self.viewButton,
        self.discussionButton,self.librarySearchButton,self.extraMenus,self.showToolbar,self.saveIcon,self.saveLabel,
        self.saveProjectButton,self.restoreButton,self.favoriteButton,self.historyButton])
        [self.windowBar addSubview:control];
    __weak BLController *weakSelf=self;
    self.windowBar.arrange=^{ [weakSelf updateWindowBar]; };
}

- (void)updateWindowBar {
    BLWindowStrip *bar=self.windowBar;
    if (!self.titleFolder) return;
    // The strip belongs to the content view in every editor.
    BOOL full=(self.window.styleMask & NSWindowStyleMaskFullScreen)!=0;
    CGFloat inset=NSHeight(self.window.contentView.bounds)-NSMaxY(self.window.contentLayoutRect);
    BOOL focus=self.inEntry && ((self.isBook && self.composing) || (self.quietWriting && !self.peekTools));
    CGFloat height=focus && full ? 0 : full ? 40 : MAX(40,MIN(64,inset));
    if (fabs(self.barHeight.constant-height)>.1) self.barHeight.constant=height;
    bar.hidden=height==0;
    CGFloat w=NSWidth(bar.bounds), y=round(height/2);
    if (w<=0 || bar.hidden) return;
    NSButton *zoom=[self.window standardWindowButton:NSWindowZoomButton];
    NSRect light=[zoom convertRect:zoom.bounds toView:bar];
    CGFloat x=full ? 11 : MAX(85,NSMaxX(light)+10);
    self.backButton.frame=NSMakeRect(x,y-15,31,30);
    x+=33;
    self.forwardButton.hidden=w<458;
    if (!self.forwardButton.hidden) { self.forwardButton.frame=NSMakeRect(x,y-15,31,30); x+=33; }
    self.sidebarButton.hidden=w<510;
    if (!self.sidebarButton.hidden) { self.sidebarButton.frame=NSMakeRect(x,y-15,31,30); x+=34; }
    NSString *nav=!self.inEntry ? @"Toggle library sidebar" : self.isTeX ? @"Files and outline" :
        self.isBook ? @"Toggle binder" : @"Document outline and bookmarks";
    BOOL open=!self.inEntry ? !self.browser.sidebarCollapsed : self.isBook ? self.book.navigationPaneVisible :
        self.isTeX ? self.tex.navigationPaneVisible : !self.outline.hidden;
    if (!self.lastSidebarState || self.lastSidebarState.boolValue!=open) {
        self.sidebarButton.image=[[NSImage imageWithSystemSymbolName:open ? @"sidebar.left" : @"sidebar.leading" accessibilityDescription:nav]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightRegular]];
        if (self.lastSidebarState && BLMotionEnabled()) {
            self.sidebarButton.wantsLayer=YES;
            CABasicAnimation *change=[CABasicAnimation animationWithKeyPath:@"transform.scale.x"];
            change.fromValue=@.62; change.toValue=@1; change.duration=.16;
            [self.sidebarButton.layer addAnimation:change forKey:@"sidebar"];
        }
        self.lastSidebarState=@(open);
    }
    self.sidebarButton.toolTip=nav;
    [self.sidebarButton setAccessibilityLabel:nav];
    BOOL editing=self.inEntry;
    BOOL showMenus=editing && !focus;
    self.headerDivider.hidden=w<580;
    if (!self.headerDivider.hidden) {
        // Keep the gap after navigation small enough for a full set of menus.
        CGFloat divider=editing ? x+4 : MAX(207,x+12);
        self.headerDivider.frame=NSMakeRect(divider,y-9,1,18);
        x=NSMaxX(self.headerDivider.frame)+7;
    }
    self.titleField.hidden=!editing;
    self.libraryTitle.hidden=editing;

    // Reserve room for at least the overflow button, even with a long name.
    CGFloat leadingRoom=x+(showMenus ? menuOverflowWidth+menuTitleGap : 0);
    CGFloat available=w-2*MAX(120,leadingRoom);
    self.titleFolder.toolTip=!editing ? @"Browse files" : self.isTeX ? @"Drag the main TeX file to Finder. Hold Option at drop for the compiled PDF." :
        self.isBook ? @"Drag a manuscript copy to Finder. Hold Option at drop for plain text." : @"Drag a rich-text copy to Finder. Hold Option at drop for plain text.";
    self.titleFolder.hidden=available<110;
    CGFloat titleSpace=available-(self.titleFolder.hidden ? 0 : 2*titleIconWidth);
    if (!editing && self.titleFolder.hidden) titleSpace-=2*titleIconWidth;
    NSString *title=editing ? self.displayName : self.libraryTitle.title;
    CGFloat naturalWidth=ceil([title sizeWithAttributes:@{NSFontAttributeName:self.titleField.font}].width)+12;
    CGFloat preferredWidth=self.titleField.editable ? 352 : MAX(46,MIN(352,naturalWidth));
    CGFloat width=MIN(MAX(1,titleSpace),preferredWidth);
    NSRect name=NSMakeRect((w-width)/2,y-13,width,26);
    self.titleField.frame=self.libraryTitle.frame=name;
    self.titleField.toolTip=naturalWidth>width ? title : self.titleField.canRename ? @"Click to rename" : title;
    self.titleFolder.frame=NSMakeRect(NSMinX(name)-titleIconWidth,y-14,titleIconWidth,28);
    self.titleDisclosure.frame=NSMakeRect(NSMaxX(name),y-14,titleIconWidth,28);
    NSString *options=editing ? @"Document options" : @"Library locations";
    self.titleDisclosure.toolTip=options;
    [self.titleDisclosure setAccessibilityLabel:options];

    CGFloat menuEnd=NSMinX(self.titleFolder.hidden ? name : self.titleFolder.frame)-menuTitleGap;
    [self layoutEditorMenusFrom:x to:menuEnd centerY:y visible:showMenus];
    [self layoutTrailingActionsFrom:NSMaxX(self.titleDisclosure.frame)+menuTitleGap to:w-12 centerY:y
                       showEditorActions:showMenus];
}

- (void)layoutEditorMenusFrom:(CGFloat)x to:(CGFloat)end centerY:(CGFloat)y visible:(BOOL)visible {
    NSArray<NSString *> *names=self.isBook ? @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Project",@"Help"] :
        self.isTeX ? @[@"File",@"Edit",@"Project",@"Compiler"] : @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Tools",@"Help"];
    BOOL overflow=NO;
    for (NSButton *button in self.menuButtons) {
        if (!visible || (NSUInteger)button.tag>=names.count) { button.hidden=YES; continue; }
        NSString *title=names[button.tag];
        if (![button.title isEqual:title]) button.title=title;
        CGFloat width=MAX(30,ceil([title sizeWithAttributes:@{NSFontAttributeName:button.font}].width)+12);
        BOOL hasNext=(NSUInteger)button.tag+1<names.count;
        if (overflow || x+width>end-(hasNext ? menuOverflowWidth : 0)) {
            overflow=YES;
            button.hidden=YES;
            continue;
        }
        button.frame=NSMakeRect(x,y-14,width,28);
        button.hidden=NO;
        x+=width;
    }
    self.extraMenus.hidden=!overflow;
    if (overflow) self.extraMenus.frame=NSMakeRect(x,y-14,menuOverflowWidth,28);
}

- (void)layoutTrailingActionsFrom:(CGFloat)start to:(CGFloat)edge centerY:(CGFloat)y showEditorActions:(BOOL)show {
    BOOL editing=self.inEntry;
    BOOL linked=show && self.isBook && self.scrivLink && self.archiveReadable && !self.trashed;
    self.viewButton.toolTip=editing ? @"View options" : @"Filter by date";
    [self.viewButton setAccessibilityLabel:self.viewButton.toolTip];
    placeTrailingControl(self.librarySearchButton,&edge,start,y,31,30,!editing);
    placeTrailingControl(self.discussionButton,&edge,start,y,31,30,editing);
    BOOL revealToolbar=show && self.kind==BLDocument && self.formatBar.collapsed;
    CGFloat toolbarWidth=ceil(116*BLInterfaceScale());
    BOOL labelToolbar=revealToolbar && edge-start>=toolbarWidth+155;
    self.showToolbar.title=labelToolbar ? @"Show Toolbar" : @"";
    self.showToolbar.imagePosition=labelToolbar ? NSImageLeft : NSImageOnly;
    placeTrailingControl(self.showToolbar,&edge,start,y,labelToolbar ? toolbarWidth : 31,30,revealToolbar);

    // Keep room for the save indicator when secondary actions overflow.
    CGFloat statusEdge=start+(show ? 20 : 0);
    placeTrailingControl(self.restoreButton,&edge,statusEdge,y,76,28,show && self.trashed);
    placeTrailingControl(self.viewButton,&edge,statusEdge,y,31,30,YES);
    placeTrailingControl(self.exportButton,&edge,statusEdge,y,31,30,!editing || !self.trashed);
    placeTrailingControl(self.historyButton,&edge,statusEdge,y,31,30,show && !self.trashed);
    placeTrailingControl(self.favoriteButton,&edge,statusEdge,y,31,30,show && !self.trashed);
    placeTrailingControl(self.saveProjectButton,&edge,statusEdge,y,ceil(104*BLInterfaceScale()),28,linked);
    placeTrailingControl(self.saveLabel,&edge,statusEdge,y,ceil(98*BLInterfaceScale()),20,show && !linked);
    placeTrailingControl(self.saveIcon,&edge,start,y,16,16,show);
}

// Library locations carry a section and folder. Editors add their file ID.
- (void)recordLocation {
    if (self.navigating) return;
    NSString *folder=self.browser.folderPath ?: @"";
    NSArray *location=@[@(self.section),@(self.inEntry ? self.editingID : 0),folder];
    self.visitNames[location]=self.inEntry ? self.displayName : folder.length ? folder.lastPathComponent : @"Library";
    if (![location isEqual:self.currentLocation]) {
        if (self.currentLocation) [self.priorLocations addObject:self.currentLocation];
        if (self.priorLocations.count>80) [self.priorLocations removeObjectAtIndex:0];
        self.currentLocation=location;
        [self.nextLocations removeAllObjects];
    }
    self.backButton.enabled=self.priorLocations.count>0;
    self.forwardButton.enabled=self.nextLocations.count>0;
}
- (void)travel:(NSButton *)sender {
    BOOL back=sender==self.backButton;
    NSMutableArray *from=back ? self.priorLocations : self.nextLocations;
    NSMutableArray *to=back ? self.nextLocations : self.priorLocations;
    if (!from.count || self.navigating || self.window.attachedSheet) return;
    self.navigating=YES;
    BOOL moved=NO;
    if ([self leaveEntry]) while (from.count) {
        NSArray *next=from.lastObject;
        BLSection section=[next[0] unsignedIntValue];
        uint64_t file=[next[1] unsignedLongLongValue];
        NSString *folder=next[2];
        if (folder.length && ![self.libraryFolders containsObject:folder]) {
            if (!file) { [from removeLastObject]; continue; }
            folder=@"";
        }
        if (![self.browser.folderPath ?: @"" isEqual:folder]) [self applyLibraryView:@{@"section":@(section),@"folder":folder}];
        else if (self.section!=section && ![self send:BLSetSection entry:section value:nil]) break;
        [from removeLastObject];
        if (file) {
            if (![self send:BLSelect entry:file value:nil]) continue; // moved or deleted
            [self setWritingScreen:YES];
        }
        [to addObject:self.currentLocation];
        self.currentLocation=@[@(section),@(file),folder];
        moved=YES;
        break;
    }
    self.navigating=NO;
    if (!moved && !self.inEntry) self.currentLocation=@[@(self.section),@0,self.browser.folderPath ?: @""];
    [self recordLocation];
}
- (void)browseLibrary:(NSButton *)sender {
    NSMenu *menu=[[NSMenu alloc] initWithTitle:@"Library"];
    NSArray *names=@[@"All files",@"Favorites",@"Trash",@"Documents",@"LaTeX",@"Manuscripts"];
    NSArray *symbols=@[@"folder",@"star",@"trash",@"doc.text",@"function",@"book.closed"];
    for (NSNumber *value in @[@(BLJournalSection),@(BLFavoritesSection),@(BLDocumentsSection),@(BLLatexSection),
                              @(BLManuscriptsSection),@(BLTrashSection)]) {
        NSUInteger section=value.unsignedIntegerValue;
        NSMenuItem *item=[menu addItemWithTitle:names[section] action:@selector(showSection:) keyEquivalent:@""];
        item.target=self;
        item.tag=section;
        item.image=[NSImage imageWithSystemSymbolName:symbols[section] accessibilityDescription:nil];
        item.state=self.section==section;
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"New" action:nil keyEquivalent:@""].submenu=self.creationMenu;
    [menu addItemWithTitle:@"Import…" action:@selector(importFiles:) keyEquivalent:@""].target=self;
    [BLGlassMenu show:menu below:sender];
}
- (void)titleOptions:(NSButton *)sender {
    if (!self.inEntry) { [self browseLibrary:sender]; return; }
    NSMenu *menu=[NSMenu new];
    [self populateEntryMenu:menu];
    [menu insertItem:NSMenuItem.separatorItem atIndex:0];
    NSMenuItem *copy=[menu insertItemWithTitle:@"Copy Name" action:@selector(copyName:) keyEquivalent:@"" atIndex:0];
    copy.target=self.titleField;
    copy.image=[NSImage imageWithSystemSymbolName:@"doc.on.doc" accessibilityDescription:nil];
    NSMenuItem *back=[menu insertItemWithTitle:@"Back to Files" action:@selector(backToEntries:) keyEquivalent:@"o" atIndex:0];
    back.target=self;
    back.image=[NSImage imageWithSystemSymbolName:@"folder" accessibilityDescription:nil];
    [BLGlassMenu show:menu below:sender];
}
- (BOOL)canShowOutline {
    // Small windows present a glass jump menu instead of squeezing the page.
    CGFloat available=NSWidth(self.formatBar.frame);
    if (!self.discussionPanel.hidden) available=MIN(available,NSMinX(self.discussionPanel.frame));
    return available>=600;
}
- (void)toggleNavigation:(id)sender {
    if (!self.inEntry) {
        if (NSWidth(self.browser.bounds)<770 || NSHeight(self.browser.bounds)<398) [self browseLibrary:sender];
        else self.browser.sidebarCollapsed=!self.browser.sidebarCollapsed;
        return;
    }
    if (self.kind==BLDocument && self.canShowOutline) {
        self.outlineVisible=self.outline.hidden;
        [self updateLayout];
        if (!self.outline.hidden) BLReveal(self.outline,-10,0);
        return;
    }
    NSMenu *view=[self commandsForName:@"View"];
    if (self.isTeX || self.isBook) {
        NSInteger index=[view indexOfItemWithTitle:self.isTeX ? @"Files and outline" : @"Show Binder"];
        if (index>=0) [view performActionForItemAtIndex:index];
        return;
    }
    NSMenu *navigation=[NSMenu new];
    for (NSMenuItem *item in view.itemArray) {
        if ([@[@"outline",@"bookmarks"] containsObject:item.identifier]) {
            [view removeItem:item];
            [navigation addItem:item];
        }
    }
    [navigation addItem:NSMenuItem.separatorItem];
    [navigation addItemWithTitle:@"Find in Document…" action:@selector(find:) keyEquivalent:@"f"].target=self;
    [BLGlassMenu show:navigation below:self.sidebarButton.hidden ? self.viewButton : self.sidebarButton];
}
- (void)viewOptions:(NSButton *)sender {
    if (!self.inEntry) { [self showFilters:sender]; return; }
    [BLGlassMenu show:[self commandsForName:@"View"] below:sender];
}
- (void)exportOptions:(NSButton *)sender {
    NSMenu *menu=[[NSMenu alloc] initWithTitle:@"Export"];
    if (!self.inEntry) {
        [menu addItemWithTitle:@"Export All Files as Markdown…" action:@selector(exportJournal:) keyEquivalent:@""].target=self;
    } else if (self.isTeX) {
        [menu addItemWithTitle:@"Export PDF…" action:@selector(savePDF:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Export Project Folder…" action:@selector(saveSource:) keyEquivalent:@""].target=self;
        [menu addItemWithTitle:@"Export ZIP…" action:@selector(exportZIP:) keyEquivalent:@""].target=self.tex;
    } else if (self.isBook) {
        [menu addItemWithTitle:@"Compile" action:nil keyEquivalent:@""].submenu=self.book.compileMenu;
        [self addScrivenerCommands:menu];
        [menu addItemWithTitle:@"Back Up Manuscript…" action:@selector(backup:) keyEquivalent:@""].target=self.book;
    } else menu=[self.fileMenu itemWithTitle:@"Export"].submenu;
    [BLGlassMenu show:menu below:sender];
}
