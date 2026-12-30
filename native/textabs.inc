- (void)makeSourceTabs {
    NSScrollView *scroll=[NSScrollView new];
    scroll.hasHorizontalScroller=YES;
    scroll.scrollerStyle=NSScrollerStyleOverlay;
    scroll.autohidesScrollers=YES;
    scroll.horizontalScrollElasticity=NSScrollElasticityNone;
    scroll.drawsBackground=YES;
    scroll.backgroundColor=BLRGB(0xF1F5F4);
    scroll.documentView=[[NSView alloc] initWithFrame:NSMakeRect(0,0,1,32)];
    [scroll setAccessibilityLabel:@"Open source files"];
    scroll.hidden=YES;
    self.tabScroll=scroll;
    [self addSubview:scroll];
}

- (BLTeXTabButton *)fileTabButton:(NSString *)path close:(BOOL)close {
    BLTeXTabButton *button=[BLTeXTabButton new];
    button.path=path;
    button.project=self;
    button.target=self;
    button.action=close ? @selector(closeTabButton:) : @selector(openTabButton:);
    button.bordered=NO;
    BLUseInterfaceType(button,12);
    button.title=close ? @"" : path.lastPathComponent;
    button.alignment=NSTextAlignmentLeft;
    button.cell.lineBreakMode=NSLineBreakByTruncatingMiddle;
    if (close) {
        button.image=[icon(@"xmark") imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightRegular]];
        button.imagePosition=NSImageOnly;
    }
    button.toolTip=close ? [@"Close " stringByAppendingString:path] : path;
    [button setAccessibilityLabel:button.toolTip];
    return button;
}

- (void)refreshSourceTabs {
    NSMutableDictionary<NSString *,BLTeXTab *> *views=[NSMutableDictionary dictionary];
    NSCountedSet *names=[[NSCountedSet alloc] initWithArray:[self.openTabs valueForKey:@"lastPathComponent"] ?: @[]];
    for (NSString *path in self.openTabs) {
        BLTeXTab *tab=(BLTeXTab *)self.tabViews[path];
        if (!tab) {
            tab=[BLTeXTab new];
            tab.wantsLayer=YES;
            tab.layer.cornerRadius=6;
            tab.layer.cornerCurve=kCACornerCurveContinuous;
            tab.nameButton=[self fileTabButton:path close:NO];
            tab.closeButton=[self fileTabButton:path close:YES];
            [tab addSubview:tab.nameButton];
            [tab addSubview:tab.closeButton];
            [self.tabScroll.documentView addSubview:tab];
        }
        BOOL active=[path isEqual:self.active];
        tab.nameButton.title=[names countForObject:path.lastPathComponent]>1 ? path : path.lastPathComponent;
        tab.layer.backgroundColor=(active ? BLRGB(0xDDEEE7) : NSColor.clearColor).CGColor;
        tab.nameButton.contentTintColor=active ? BLRGB(0x165A42) : slate();
        tab.closeButton.contentTintColor=active ? BLRGB(0x165A42) : muted();
        tab.closeButton.hidden=![self canCloseTab:path];
        [tab.nameButton setAccessibilityValue:active ? @"Current file" : @""];
        views[path]=tab;
    }
    for (NSString *path in self.tabViews) if (!views[path]) [self.tabViews[path] removeFromSuperview];
    self.tabViews=views;
    self.revealActiveTab=YES;
    self.needsLayout=YES;
}

- (void)layoutSourceTabs {
    CGFloat x=5, width=NSWidth(self.tabScroll.contentView.bounds);
    for (NSString *path in self.openTabs) {
        BLTeXTab *tab=(BLTeXTab *)self.tabViews[path];
        if (!tab) continue;
        CGFloat close=tab.closeButton.hidden ? 0 : 25;
        CGFloat labelWidth=ceil([tab.nameButton.title sizeWithAttributes:@{NSFontAttributeName:tab.nameButton.font}].width);
        CGFloat size=MIN(MAX(65,width-10),MIN(209,MAX(77,labelWidth+24+close)));
        tab.frame=NSMakeRect(x,4,size,26);
        tab.nameButton.frame=NSMakeRect(4,0,size-close-6,26);
        tab.closeButton.frame=NSMakeRect(size-25,2,23,22);
        x+=size+3;
    }
    self.tabScroll.documentView.frame=NSMakeRect(0,0,MAX(width,x+3),34);
    if (self.revealActiveTab && self.active && self.tabViews[self.active]) {
        [self.tabScroll.documentView scrollRectToVisible:self.tabViews[self.active].frame];
        self.revealActiveTab=NO;
    }
}

- (void)restoreOpenTabs:(NSArray *)paths {
    if (![paths isKindOfClass:NSArray.class]) return;
    NSMutableOrderedSet<NSString *> *tabs=[NSMutableOrderedSet orderedSet];
    for (id path in paths) if ([path isKindOfClass:NSString.class] && self.files[path]) [tabs addObject:path];
    if (self.active) [tabs addObject:self.active];
    self.openTabs=[tabs.array mutableCopy];
    [self refreshSourceTabs];
}

- (BOOL)canCloseTab:(NSString *)path {
    return path && [self.openTabs containsObject:path] && (self.openTabs.count>1 || ![path isEqual:self.root]);
}
- (void)activateFileTab:(NSString *)path {
    if (!self.files[path]) return;
    [self openPath:path];
    [self focusSource];
}
- (void)openTabButton:(BLTeXTabButton *)sender { [self activateFileTab:sender.path]; }
- (void)closeTab:(NSString *)path {
    if (![self canCloseTab:path]) return;
    NSUInteger index=[self.openTabs indexOfObject:path];
    [self.openTabs removeObjectAtIndex:index];
    if ([path isEqual:self.active]) {
        NSString *next=self.openTabs.count ? self.openTabs[MIN(index,self.openTabs.count-1)] : self.root;
        [self activateFileTab:next];
    } else [self refreshSourceTabs];
}
- (void)closeTabButton:(BLTeXTabButton *)sender { [self closeTab:sender.path]; }
- (void)closeFileTab:(NSMenuItem *)sender { [self closeTab:sender.representedObject]; }
- (void)closeActiveFileTab:(id)sender { (void)sender; [self closeTab:self.active]; }
- (void)cycleFileTab:(BOOL)previous {
    NSInteger count=self.openTabs.count;
    if (count<2) return;
    NSUInteger before=[self.openTabs indexOfObject:self.active];
    NSInteger index=before==NSNotFound ? (previous ? 0 : -1) : (NSInteger)before;
    [self activateFileTab:self.openTabs[(index+count+(previous ? -1 : 1))%count]];
}
- (void)stepTab:(NSMenuItem *)sender { [self cycleFileTab:sender.tag!=0]; }

- (NSMenu *)sourceTabsMenu {
    NSMenu *menu=actions(@"Open tabs");
    for (NSString *path in self.openTabs) {
        NSMenuItem *open=item(menu,path,@"doc.text",self,@selector(openFile:));
        open.representedObject=path;
        open.state=[path isEqual:self.active] ? NSControlStateValueOn : NSControlStateValueOff;
    }
    [menu addItem:NSMenuItem.separatorItem];
    for (NSUInteger n=0;n<2;n++) {
        NSMenuItem *step=item(menu,n ? @"Previous tab" : @"Next tab",nil,self,@selector(stepTab:));
        step.tag=n;
        step.keyEquivalent=@"\t";
        step.keyEquivalentModifierMask=NSEventModifierFlagControl|(n ? NSEventModifierFlagShift : 0);
    }
    NSMenuItem *close=item(menu,@"Close current tab",@"xmark",self,@selector(closeActiveFileTab:));
    close.keyEquivalent=@"w";
    close.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption;
    return menu;
}
