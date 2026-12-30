// Describe only controls already on screen. Avoid reading document text or
// editable field values into the accessibility inventory.
static NSString *controlName(NSView *v) {
    NSString *name=v.accessibilityLabel;
    if (!name.length) name=v.toolTip;
    if (!name.length && [v isKindOfClass:NSButton.class]) name=[(NSButton *)v title];
    return name.length ? name : v.accessibilityRoleDescription ?: NSStringFromClass(v.class);
}
static void controlOrder(NSView *v,NSMutableArray *rows) {
    if (v.hidden || v.alphaValue<.01 || NSIsEmptyRect(v.visibleRect)) return;
    if ([v isKindOfClass:NSControl.class] || [v isKindOfClass:NSTextView.class]) {
        if ([v isKindOfClass:NSTextField.class] && ![(NSTextField *)v isEditable]) return;
        NSString *role=v.accessibilityRoleDescription ?: @"Control";
        [rows addObject:@[controlName(v),[NSString stringWithFormat:@"%lu   %@",rows.count+1,role],v]];
        return;
    }
    // Respect container overrides, including AppKit's flattened child lists.
    // Retain unlisted branches so custom views without AX children still appear.
    NSMapTable *rank=[NSMapTable weakToStrongObjectsMapTable];
    NSUInteger order=0;
    for (id element in v.accessibilityChildrenInNavigationOrder) {
        if (![element isKindOfClass:NSView.class]) continue;
        NSView *child=element;
        while (child && child.superview!=v) child=child.superview;
        if (child && ![rank objectForKey:child]) [rank setObject:@(order++) forKey:child];
    }
    NSArray *children=[v.subviews sortedArrayUsingComparator:^NSComparisonResult(NSView *a,NSView *b){
        NSNumber *left=[rank objectForKey:a], *right=[rank objectForKey:b];
        if (left || right) return left && right ? [left compare:right] : left ? NSOrderedAscending : NSOrderedDescending;
        CGFloat y=v.flipped ? NSMinY(a.frame)-NSMinY(b.frame) : NSMaxY(b.frame)-NSMaxY(a.frame);
        if (fabs(y)<1) y=NSMinX(a.frame)-NSMinX(b.frame);
        return y<0 ? NSOrderedAscending : y>0 ? NSOrderedDescending : NSOrderedSame;
    }];
    for (NSView *child in children) controlOrder(child,rows);
}
- (NSArray *)accessibilityInventory {
    NSMutableArray *rows=[NSMutableArray array]; controlOrder(self.windowBar,rows); controlOrder(self.workspace,rows); return rows;
}
static NSString *readPronunciation(NSString *s,NSDictionary *names) {
    if (!names.count) return s;
    NSMutableArray *patterns=[NSMutableArray array];
    for (NSString *key in [names.allKeys sortedArrayUsingComparator:^NSComparisonResult(NSString *a,NSString *b){
        return a.length>b.length ? NSOrderedAscending : a.length<b.length ? NSOrderedDescending : NSOrderedSame;
    }]) if (key.length && [names[key] isKindOfClass:NSString.class]) [patterns addObject:[NSRegularExpression escapedPatternForString:key]];
    if (!patterns.count) return s;
    NSString *expr=[NSString stringWithFormat:@"(?<![\\p{L}\\d])(?:%@)(?![\\p{L}\\d])",[patterns componentsJoinedByString:@"|"]];
    NSRegularExpression *re=[NSRegularExpression regularExpressionWithPattern:expr options:0 error:nil];
    NSMutableString *spoken=s.mutableCopy;
    for (NSTextCheckingResult *match in [re matchesInString:s options:0 range:NSMakeRange(0,s.length)].reverseObjectEnumerator)
        [spoken replaceCharactersInRange:match.range withString:names[[s substringWithRange:match.range]]];
    return spoken;
}
- (void)pronunciation:(NSMenuItem *)item {
    NSDictionary *values=self.libraryPreferences[@"phonetics"];
    NSString *initial=item.representedObject ? [NSString stringWithFormat:@"%@ = %@",item.representedObject,values[item.representedObject]] : @"";
    BLTextPrompt(self.window,@"Pronunciation",@"Enter text = spoken form. Leave the spoken form empty to remove a rule.",initial,^(NSString *raw){
        NSRange eq=[raw rangeOfString:@" = " options:NSBackwardsSearch];
        if (eq.location==NSNotFound) eq=[raw rangeOfString:@"=" options:NSBackwardsSearch];
        if (eq.location==NSNotFound) return;
        NSString *key=[[raw substringToIndex:eq.location] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSString *value=[[raw substringFromIndex:NSMaxRange(eq)] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        if (!key.length || key.length>128 || value.length>512) return;
        NSMutableDictionary *out=values.mutableCopy ?: [NSMutableDictionary dictionary];
        if (value.length) out[key]=value; else [out removeObjectForKey:key];
        self.libraryPreferences[@"phonetics"]=out; [self saveLibraryPreferences];
    });
}
- (void)closeLens {
    [self.lensTimer invalidate]; self.lensTimer=nil;
    [self.readingLens orderOut:nil]; self.readingLens=nil;
}
- (NSString *)sentenceForLens:(NSUInteger)offset {
    NSString *s=self.discussionSource.string;
    if (!s.length || offset>s.length) return nil;
    NSRange p=[s paragraphRangeForRange:NSMakeRange(offset,0)];
    __block NSString *sentence=nil;
    [s enumerateSubstringsInRange:p options:NSStringEnumerationBySentences usingBlock:^(NSString *v,NSRange r,NSRange full,BOOL *stop){
        if (NSLocationInRange(offset,full) || offset==NSMaxRange(r)) { sentence=v; *stop=YES; }
    }];
    return sentence;
}
- (void)showLens:(NSString *)value at:(NSPoint)p {
    [self closeLens];
    if (!value.length || !self.window.keyWindow || self.window.attachedSheet) return;
    NSRect screen=self.window.screen.visibleFrame;
    CGFloat w=MIN(570,NSWidth(screen)-32);
    NSTextField *label=[NSTextField wrappingLabelWithString:value];
    label.font=[NSFont systemFontOfSize:21]; label.textColor=BLPrimary();
    label.preferredMaxLayoutWidth=w-40;
    CGFloat h=MIN(NSHeight(screen)*.50,MAX(54,label.intrinsicContentSize.height+32));
    CGFloat y=p.y-22-h;
    if (y<NSMinY(screen)+8) y=MIN(NSMaxY(screen)-h-8,p.y+25);
    NSRect box=NSMakeRect(MIN(NSMaxX(screen)-w-8,MAX(NSMinX(screen)+8,p.x-w*.5)),y,w,h);
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:box styleMask:NSWindowStyleMaskBorderless|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    panel.floatingPanel=YES; panel.ignoresMouseEvents=YES; panel.hidesOnDeactivate=YES;
    panel.opaque=NO; panel.backgroundColor=NSColor.clearColor; panel.hasShadow=YES;
    panel.contentView.wantsLayer=YES; panel.contentView.layer.cornerRadius=14;
    panel.contentView.layer.backgroundColor=pageColor().CGColor;
    panel.contentView.layer.borderWidth=1; panel.contentView.layer.borderColor=lineColor().CGColor;
    label.frame=NSInsetRect(panel.contentView.bounds,20,12);
    [panel.contentView addSubview:label]; self.readingLens=panel; [panel orderFront:nil];
    BLReveal(panel.contentView,0,3);
}
- (void)configureLens {
    [self closeLens];
    if (self.lensMonitor) { [NSEvent removeMonitor:self.lensMonitor]; self.lensMonitor=nil; }
    if (!self.followLens && ![self.libraryPreferences[@"inspectOnHover"] boolValue]) return;
    __weak BLController *owner=self;
    self.lensMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskMouseMoved|NSEventMaskKeyDown|NSEventMaskLeftMouseDown|NSEventMaskScrollWheel handler:^NSEvent *(NSEvent *ev){
        BLController *c=owner; [c closeLens];
        if (!c || ev.window!=c.window || ev.type!=NSEventTypeMouseMoved || c.window.attachedSheet) return ev;
        NSPoint point=ev.locationInWindow;
        NSTimeInterval delay=[c.libraryPreferences[@"dwell"] doubleValue] ?: .75;
        c.lensTimer=[NSTimer scheduledTimerWithTimeInterval:delay repeats:NO block:^(NSTimer *timer){
            (void)timer; BLController *w=owner; if (!w || !w.window.keyWindow) return;
            NSPoint where=[w.window convertPointToScreen:point];
            if (hypot(where.x-NSEvent.mouseLocation.x,where.y-NSEvent.mouseLocation.y)>4) return;
            NSTextView *source=w.discussionSource;
            NSPoint local=[source convertPoint:point fromView:nil];
            if (w.followLens && w.inEntry && source && NSPointInRect(local,source.visibleRect)) {
                [w showLens:[w sentenceForLens:[source characterIndexForInsertionAtPoint:local]] at:where];
            } else if ([w.libraryPreferences[@"inspectOnHover"] boolValue]) {
                NSView *hit=[w.window.contentView hitTest:point];
                for (;hit && !hit.toolTip.length;hit=hit.superview) {}
                if (hit) [w showLens:hit.toolTip at:where];
            }
        }];
        return ev;
    }];
}
- (NSDictionary *)placesInProof:(NSAttributedString *)body {
    NSMutableDictionary *marks=[@{@"h":[NSMutableArray array],@"n":[NSMutableArray array],@"t":[NSMutableArray array],@"f":[NSMutableArray array]} mutableCopy];
    __block NSInteger lastHeading=-1; __block NSTextTable *lastTable=nil;
    [body enumerateAttributesInRange:NSMakeRange(0,body.length) options:0 usingBlock:^(NSDictionary *a,NSRange r,BOOL *stop){
        (void)stop;
        NSParagraphStyle *style=a[NSParagraphStyleAttributeName]; NSTextBlock *block=style.textBlocks.lastObject;
        NSTextTable *table=[block isKindOfClass:NSTextTableBlock.class] ? [(NSTextTableBlock *)block table] : nil;
        if (table && lastTable!=table) [marks[@"t"] addObject:[NSValue valueWithRange:r]];
        lastTable=table;
        if (style.headerLevel) {
            NSRange para=[body.string paragraphRangeForRange:r];
            if ((NSInteger)para.location!=lastHeading) [marks[@"h"] addObject:[NSValue valueWithRange:para]];
            lastHeading=para.location;
        }
        NSTextAttachment *attachment=a[NSAttachmentAttributeName];
        if (attachment) [marks[[attachment.fileWrapper.preferredFilename.pathExtension isEqual:@"blnote"] ? @"n" : @"f"] addObject:[NSValue valueWithRange:r]];
        for (NSString *key in a) if ([key localizedCaseInsensitiveContainsString:@"footnote"] || [key localizedCaseInsensitiveContainsString:@"endnote"]) {
            [marks[@"n"] addObject:[NSValue valueWithRange:r]]; break;
        }
    }];
    if (self.isTeX) {
        NSDictionary *regex=@{@"h":@"\\\\(?:part|chapter|(?:sub)*section)\\*?\\{",@"f":@"\\\\includegraphics",@"t":@"\\\\begin\\{tabular",@"n":@"\\\\footnote\\{"};
        for (NSString *kind in regex) {
            NSRegularExpression *re=[NSRegularExpression regularExpressionWithPattern:regex[kind] options:0 error:nil];
            for (NSTextCheckingResult *m in [re matchesInString:body.string options:0 range:NSMakeRange(0,body.length)])
                [marks[kind] addObject:[NSValue valueWithRange:m.range]];
        }
    }
    return marks;
}
- (void)endProof {
    if (self.proofPanel) [NSNotificationCenter.defaultCenter removeObserver:self name:NSWindowWillCloseNotification object:self.proofPanel];
    if (self.proofMonitor) [NSEvent removeMonitor:self.proofMonitor]; self.proofMonitor=nil;
    [self.proofPanel orderOut:nil]; self.proofText=nil; self.proofLocations=nil; self.proofPanel=nil;
}
- (void)startProof {
    [self endProof]; NSAttributedString *snapshot=self.discussionSource.textStorage.copy;
    if (!snapshot.length) return;
    self.proofLocations=[self placesInProof:snapshot];
    NSRect bounds=NSInsetRect(self.window.frame,MIN(72,NSWidth(self.window.frame)*.09),MIN(57,NSHeight(self.window.frame)*.09));
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:bounds styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    self.proofPanel=panel; panel.title=@"Proof    ·    H Heading     N Note     T Table     F Figure     Esc Close";
    panel.releasedWhenClosed=NO; panel.hidesOnDeactivate=YES;
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:panel.contentView.bounds]; scroll.hasVerticalScroller=YES;
    NSTextView *view=[[NSTextView alloc] initWithFrame:scroll.contentView.bounds]; self.proofText=view;
    view.textContainerInset=NSMakeSize(40,36); view.autoresizingMask=NSViewWidthSizable;
    view.editable=NO; [view.textStorage setAttributedString:snapshot];
    scroll.documentView=view; panel.contentView=scroll;
    __weak BLController *owner=self;
    self.proofMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown handler:^NSEvent *(NSEvent *e){
        BLController *c=owner; if (!c || e.window!=c.proofPanel || e.modifierFlags&(NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)) return e;
        if (e.keyCode==53) { [c endProof]; return nil; }
        NSArray *marks=c.proofLocations[e.charactersIgnoringModifiers.lowercaseString];
        if (!marks) return e;
        if (!marks.count) { NSBeep(); return nil; }
        NSRange next=[marks[0] rangeValue];
        for (NSValue *r in marks) if (r.rangeValue.location>=NSMaxRange(c.proofText.selectedRange)) { next=r.rangeValue; break; }
        c.proofText.selectedRange=next; [c.proofText scrollRangeToVisible:next]; return nil;
    }];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(proofClosed:) name:NSWindowWillCloseNotification object:panel];
    [panel makeKeyAndOrderFront:nil]; [panel makeFirstResponder:view];
}
- (void)proofClosed:(NSNotification *)note {
    if (note.object==self.proofPanel) [self endProof];
}

- (void)accessAction:(NSMenuItem *)sender {
    NSString *key=sender.representedObject;
    if ([key isEqual:@"inventory"]) {
        NSArray *rows=self.accessibilityInventory;
        BLReviewRows(self.window,@"Control order",@"Visible controls follow the accessibility order where available, then screen position. Choose one to move keyboard focus.",rows,@"Focus",NO,^(NSIndexSet *p){
            NSView *v=rows[p.firstIndex][2];
            if (v.window==self.window) { [self.window makeFirstResponder:v]; NSAccessibilityPostNotification(v,NSAccessibilityFocusedUIElementChangedNotification); }
        });
    } else if ([key isEqual:@"lens"]) { self.followLens=!self.followLens; [self configureLens]; }
    else if ([key isEqual:@"proof"]) [self startProof];
    else if ([key isEqual:@"details"]) {
        if (self.readingLens) { [self closeLens]; return; }
        id v=self.window.firstResponder;
        if (![v isKindOfClass:NSView.class]) return;
        if ([self.formatBar inspectTool:v]) return;
        NSString *value=v==self.discussionSource ? [self sentenceForLens:[self.discussionSource selectedRange].location] : controlName(v);
        NSPoint p=[v convertPoint:NSMakePoint(NSMidX([v visibleRect]),NSMidY([v visibleRect])) toView:nil];
        [self showLens:value at:[self.window convertPointToScreen:p]];
        if (self.readingLens) {
            __weak BLController *owner=self;
            self.lensTimer=[NSTimer scheduledTimerWithTimeInterval:6 repeats:NO block:^(NSTimer *t){
                if (t==owner.lensTimer) [owner closeLens];
            }];
        }
    } else if ([key isEqual:@"dwell"] || [key isEqual:@"chimeVolume"]) {
        self.libraryPreferences[key]=@(sender.tag/100.); [self saveLibraryPreferences];
        if ([key isEqual:@"dwell"]) self.window.popoverDelay=sender.tag/100.;
    } else {
        [self toggleWorkspaceOption:sender];
        if ([key isEqual:@"inspectOnHover"]) [self configureLens];
        if ([key isEqual:@"steadyControls"]) {
            self.window.persistentControls=[self.libraryPreferences[key] boolValue];
            self.peekTools=self.quietWriting && self.window.persistentControls;
            [self updateLayout];
        }
        if ([key isEqual:@"dropContrast"]) [NSUserDefaults.standardUserDefaults setBool:[self.libraryPreferences[key] boolValue] forKey:@"BLDropContrast"];
    }
}
- (NSMenu *)accessMenu {
    NSMenu *m=[NSMenu new];
    for (NSArray *pair in @[@[@"inventory",@"Control names & order…"],@[@"steadyControls",@"Keep controls visible without hover"],@[@"inspectOnHover",@"Show control details on hover"],@[@"details",@"Inspect focused control or sentence"],@[@"lens",@"Reading lens"],@[@"proof",@"Open read-only proof"],@[@"braille",@"Announce table, list & scene changes"],@[@"dropContrast",@"High-contrast text drop marker"],@[@"saveChime",@"Sound after saving"],@[@"failChime",@"Sound on build failure"],@[@"matchChime",@"Sound for search results"]]) {
        NSString *key=pair[0];
        if ([key isEqual:@"saveChime"]) [m addItem:NSMenuItem.separatorItem];
        NSMenuItem *i=[m addItemWithTitle:pair[1] action:@selector(accessAction:) keyEquivalent:[key isEqual:@"details"] ? @"/" : @""];
        i.target=self; i.representedObject=key;
        if (i.keyEquivalent.length) i.keyEquivalentModifierMask=NSEventModifierFlagControl|NSEventModifierFlagOption|NSEventModifierFlagCommand;
        i.state=[key isEqual:@"lens"] ? self.followLens : [self.libraryPreferences[key] boolValue];
    }
    if (self.inEntry && !self.isTeX && !self.isBook) {
        NSMenu *examples=self.formatBar.exampleMenu;
        if (examples.numberOfItems) [m addItemWithTitle:@"Formatting examples" action:nil keyEquivalent:@""].submenu=examples;
    }
    for (NSString *key in @[@"chimeVolume",@"dwell"]) {
        BOOL volume=[key isEqual:@"chimeVolume"];
        NSMenu *submenu=[NSMenu new]; [m addItemWithTitle:volume ? @"Sound volume" : @"Hover delay" action:nil keyEquivalent:@""].submenu=submenu;
        for (NSNumber *number in volume ? @[@0,@10,@28,@50,@75,@100] : @[@25,@50,@75,@100,@150,@250]) {
            NSString *name=volume ? [NSString stringWithFormat:@"%@%%",number] : [NSString stringWithFormat:@"%.2f seconds",number.doubleValue/100];
            NSMenuItem *i=[submenu addItemWithTitle:name action:@selector(accessAction:) keyEquivalent:@""];
            i.target=self; i.representedObject=key; i.tag=number.integerValue;
            double current=self.libraryPreferences[key] ? [self.libraryPreferences[key] doubleValue] : (volume ? .28 : .75);
            i.state=i.tag==lround(current*100);
        }
    }
    NSMenu *rules=[NSMenu new]; [m addItemWithTitle:@"Pronunciations" action:nil keyEquivalent:@""].submenu=rules;
    [rules addItemWithTitle:@"Add pronunciation…" action:@selector(pronunciation:) keyEquivalent:@""].target=self;
    for (NSString *word in self.libraryPreferences[@"phonetics"]) {
        NSMenuItem *i=[rules addItemWithTitle:word action:@selector(pronunciation:) keyEquivalent:@""]; i.representedObject=word; i.target=self;
    }
    return m;
}
- (void)rescaleChrome {
    CGFloat factor=BLInterfaceScale();
    self.titleField.font=[NSFont systemFontOfSize:MIN(18,15*factor) weight:NSFontWeightRegular];
    self.libraryTitle.font=self.titleField.font;
    self.saveLabel.font=[NSFont systemFontOfSize:12*factor];
    self.counter.font=[NSFont systemFontOfSize:12*factor];
    self.saveProjectButton.font=[NSFont systemFontOfSize:12*factor];
    self.showToolbar.font=[NSFont systemFontOfSize:13*factor];
    for (NSButton *button in self.menuButtons) button.font=[NSFont systemFontOfSize:13*factor];
    BLRefreshInterfaceType();
    self.browser.needsLayout=YES;
    self.formatBar.needsLayout=YES;
    for (NSView *button in self.formatBar.subviews) button.needsDisplay=YES;
    [self.writing.enclosingScrollView.horizontalRulerView setNeedsDisplay:YES];
    [self.writing.enclosingScrollView.verticalRulerView setNeedsDisplay:YES];
    self.windowBar.needsDisplay=YES;
}
- (void)setupSessionTools {
    self.window.popoverDelay=[self.libraryPreferences[@"dwell"] doubleValue];
    self.window.persistentControls=[self.libraryPreferences[@"steadyControls"] boolValue];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(recordWritingChange:) name:NSTextDidChangeNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(sessionSelection:) name:NSTextViewDidChangeSelectionNotification object:nil];
    __weak BLController *owner=self;
    self.tex.failureSignal=^{ [owner feedback:@"failChime"]; };
    [self configureLens];
}
- (void)stopSessionTools {
    [self endProof]; [self closeLens]; [self.writingClock invalidate]; [self.hintTimer invalidate];
    if (self.lensMonitor) [NSEvent removeMonitor:self.lensMonitor];
    self.lensMonitor=nil;
}
