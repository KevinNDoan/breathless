// A temporary rich-text view edits one running template in place. All its
// writes go through the document's normal undo and autosave notifications.
@interface BLWritingView (RunningPageMethods)
- (void)commitRunningText;
- (void)layoutPageElements;
- (void)detachPageElements;
- (void)measurePageElements;
- (BOOL)handlePageClick:(NSPoint)p count:(NSInteger)count;
- (void)pageCommand:(NSMenuItem *)item;
- (void)showPageOptions:(NSButton *)button;
@end

@interface BLRunningEditor : BLWritingView
@property (nonatomic,weak) BLWritingView *host;
@end
@implementation BLRunningEditor
- (BOOL)supportsPageElements { return NO; }
- (NSSize)paperSize { return NSZeroSize; }
- (void)didChangeText {
    [super didChangeText];
    if (!self.hasMarkedText) [self.host commitRunningText];
}
- (void)cancelOperation:(id)sender { (void)sender; [self.host endPageElementEditing]; }
- (BOOL)editingShortcut:(NSEvent *)event {
    if (event.keyCode==53 && !self.hasMarkedText) { [self.host endPageElementEditing]; return YES; }
    return [super editingShortcut:event];
}
- (void)setTypingAttributes:(NSDictionary *)attrs {
    if (attrs[fieldKey]) {
        NSMutableDictionary *typing=attrs.mutableCopy;
        [typing removeObjectForKey:fieldKey];
        attrs=typing;
    }
    [super setTypingAttributes:attrs];
}
- (void)insertText:(id)text replacementRange:(NSRange)range {
    if ([text isKindOfClass:NSString.class] && [text containsString:@"\f"]) text=[text stringByReplacingOccurrencesOfString:@"\f" withString:@"\n"];
    if ([text isKindOfClass:NSString.class] && self.typingAttributes[fieldKey]) self.typingAttributes=self.typingAttributes;
    [super insertText:text replacementRange:range];
}
- (NSRange)selectionRangeForProposedRange:(NSRange)range granularity:(NSSelectionGranularity)granularity {
    if (range.location<self.string.length) {
        NSRange field;
        if ([self.textStorage attribute:fieldKey atIndex:range.location effectiveRange:&field] &&
            (granularity==NSSelectByWord || (!range.length && range.location>field.location))) return field;
    }
    return [super selectionRangeForProposedRange:range granularity:granularity];
}
- (void)deleteField:(NSRange)range {
    [self replaceRange:range with:[[NSAttributedString alloc] initWithString:@""] name:@"Delete Page Field"];
}
- (void)deleteBackward:(id)sender {
    NSRange range, r=self.selectedRange;
    if (!r.length && r.location && [self.textStorage attribute:fieldKey atIndex:r.location-1 effectiveRange:&range])
        [self deleteField:range];
    else [super deleteBackward:sender];
}
- (void)deleteForward:(id)sender {
    NSRange range, r=self.selectedRange;
    if (!r.length && r.location<self.string.length && [self.textStorage attribute:fieldKey atIndex:r.location effectiveRange:&range])
        [self deleteField:range];
    else [super deleteForward:sender];
}
@end

@interface BLPageStrip : NSView
@property (nonatomic,strong) NSTextField *caption;
@property (nonatomic,strong) NSButton *first,*options,*done,*link,*number;
@end
@implementation BLPageStrip
- (BOOL)isFlipped { return YES; }
- (NSButton *)button:(NSString *)title host:(BLWritingView *)host action:(SEL)action {
    BLHoverButton *b=[BLHoverButton new];
    b.title=title;
    b.bordered=NO;
    b.font=[NSFont systemFontOfSize:9.5];
    b.contentTintColor=BLAccent();
    b.action=action; b.target=host;
    [b setAccessibilityLabel:title];
    [self addSubview:b];
    return b;
}
- (instancetype)initWithEditor:(BLWritingView *)host {
    if ((self=[super initWithFrame:NSZeroRect])) {
        self.wantsLayer=YES;
        self.layer.backgroundColor=BLRGB(0xEFF5FF).CGColor;
        self.caption=[NSTextField labelWithString:@""];
        self.caption.font=[NSFont systemFontOfSize:9.5];
        self.caption.textColor=BLRGB(0x24518F);
        self.caption.lineBreakMode=NSLineBreakByTruncatingTail;
        [self addSubview:self.caption];
        self.first=[self button:@"Different first page" host:host action:@selector(pageCommand:)];
        self.first.identifier=@"first";
        self.link=[self button:@"Link to previous" host:host action:@selector(pageCommand:)];
        self.link.identifier=@"link";
        self.number=[self button:@"Page number" host:host action:@selector(pageCommand:)];
        self.number.identifier=@"page";
        self.number.toolTip=@"Insert the current page number";
        self.options=[self button:@"Options" host:host action:@selector(showPageOptions:)];
        self.options.image=[NSImage imageWithSystemSymbolName:@"chevron.down" accessibilityDescription:nil];
        self.options.imagePosition=NSImageRight;
        self.done=[self button:@"Done" host:host action:@selector(endPageElementEditing)];
        for (NSButton *b in @[self.first,self.link,self.options]) {
            b.imagePosition=b==self.options ? NSImageRight : NSImageLeft;
            b.imageScaling=NSImageScaleProportionallyDown;
        }
    }
    return self;
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds);
    self.done.frame=NSMakeRect(w-46,0,42,h);
    self.options.frame=NSMakeRect(w-111,0,63,h);
    self.first.frame=NSMakeRect(w-233,0,117,h);
    self.link.frame=NSMakeRect(w-342,0,105,h);
    CGFloat available=w-(self.link.hidden ? 248 : 355);
    self.number.hidden=available<158;
    self.number.frame=NSMakeRect(available-70,0,77,h);
    self.caption.frame=NSMakeRect(11,floor((h-13)/2),MAX(0,available-(self.number.hidden ? 0 : 82)),14);
}
@end

#import "pageoptions.inc"

@implementation BLWritingView (RunningPages)

- (BOOL)supportsPageElements { return YES; }
- (NSUInteger)runningPageCount {
    return [self.textContainer isKindOfClass:BLPageContainer.class] ? [(BLPageContainer *)self.textContainer pageCount] : 0;
}
- (NSUInteger)targetPage {
    if (self.editingSheet) return self.editingSheet;
    CGFloat stride=self.paperSize.height+pageGap;
    NSRect line=self.layoutManager.extraLineFragmentRect;
    if (self.selectedRange.location<self.string.length || NSIsEmptyRect(line)) {
        if (!self.string.length) return 1;
        NSUInteger glyph=[self.layoutManager glyphIndexForCharacterAtIndex:MIN(self.selectedRange.location,self.string.length-1)];
        line=[self.layoutManager lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
    }
    return MAX(1,MIN(self.runningPageCount,(NSUInteger)(1+floor(NSMinY(line)/stride))));
}
- (NSArray *)currentSections {
    return self.sections ?: @[@{@"id":rootSection,@"page":@1}];
}
// Use the source template, not a physical page number. Comments follow
// linked sections, page layout changes and the first/even-page variants.
- (NSString *)pageDiscussionScope {
    if (!self.pageElementEditor || !self.editingSheet) return nil;
    NSArray *sections=self.currentSections;
    BOOL footer=self.editingFooter;
    NSString *owner=sourceSection(self.running,sections,sectionAt(sections,self.editingSheet),footer);
    NSString *slot=pageSlot(self.running,sections,self.editingSheet,footer);
    return [NSString stringWithFormat:@"%@:%@:%@",footer ? @"footer" : @"header",owner,slot];
}
- (BOOL)openPageDiscussionScope:(NSString *)scope {
    if (!self.supportsPageElements || !self.paperSize.width || !self.editable) return NO;
    NSArray *parts=[scope componentsSeparatedByString:@":"];
    BOOL footer=[parts.firstObject isEqual:@"footer"];
    if (parts.count!=3 || (!footer && ![parts.firstObject isEqual:@"header"])) return NO;
    if ([scope isEqual:self.pageDiscussionScope]) {
        [self.window makeFirstResponder:self.pageElementEditor];
        return YES;
    }
    NSArray *sections=self.currentSections;
    NSUInteger count=self.runningPageCount;
    for (NSUInteger i=0;i<sections.count;i++) {
        if (![parts[1] isEqual:sourceSection(self.running,sections,i,footer)]) continue;
        NSUInteger first=[sections[i][@"page"] unsignedIntegerValue];
        NSUInteger end=i+1<sections.count ? [sections[i+1][@"page"] unsignedIntegerValue] : count+1;
        // First page plus the next two pages cover all possible variants.
        for (NSUInteger page=first;page<MIN(first+3,end) && page<=count;page++) {
            if (![parts[2] isEqual:pageSlot(self.running,sections,page,footer)]) continue;
            [self editPageElement:footer page:page];
            return [scope isEqual:self.pageDiscussionScope];
        }
    }
    return NO;
}
- (void)measurePageElements {
    NSSize sheet=self.paperSize;
    NSEdgeInsets raw=constrainedMargins(self.storedMargins.top ? self.storedMargins : defaultMargins,sheet);
    CGFloat width=sheet.width-raw.left-raw.right;
    CGFloat top=0,bottom=0;
    for (NSDictionary *section in self.running.allValues) {
        for (NSString *name in pageSlots()) {
            NSAttributedString *text=section[name];
            if (!text.length) continue;
            BOOL footer=[name hasPrefix:@"footer"];
            CGFloat h=runningHeight(text,width)+pageDistance(section[footer ? @"bottom" : @"top"] ? section : self.running[rootSection],footer)+5;
            if (footer) bottom=MAX(bottom,h);
            else top=MAX(top,h);
        }
    }
    CGFloat limit=MAX(0,(sheet.height-minimumColumn)/2);
    self.reserved=NSEdgeInsetsMake(MIN(top,limit),0,MIN(bottom,limit),0);
}
- (void)installRunning:(NSDictionary *)settings name:(NSString *)name {
    NSDictionary *previous=self.running ?: @{};
    if ([settings isEqual:previous]) return;
    [self breakUndoCoalescing];
    [[self.undoManager prepareWithInvocationTarget:self] installRunning:previous name:name];
    [self.undoManager setActionName:name];
    self.running=settings.copy;
    if (self.pageElementEditor && !self.syncingPageText) [self reloadRunningEditor];
    [self didChangeText];
    self.needsDisplay=YES;
    if (self.formatChanged) self.formatChanged();
}
- (void)setSection:(NSDictionary *)section forID:(NSString *)key name:(NSString *)name {
    NSMutableDictionary *new=[self.running mutableCopy] ?: [NSMutableDictionary dictionary];
    new[key]=section.copy;
    [self installRunning:new name:name];
}
- (void)commitRunningText {
    if (!self.pageElementEditor || self.syncingPageText || !self.editingSheet) return;
    NSArray *sections=self.currentSections;
    NSUInteger i=sectionAt(sections,self.editingSheet);
    NSString *source=sourceSection(self.running,sections,i,self.editingFooter);
    NSString *slot=pageSlot(self.running,sections,self.editingSheet,self.editingFooter);
    NSMutableDictionary *section=[self.running[source] mutableCopy] ?: [NSMutableDictionary dictionary];
    if (self.pageElementEditor.string.length) section[slot]=[self.pageElementEditor.textStorage copy];
    else [section removeObjectForKey:slot];
    self.syncingPageText=YES;
    [self setSection:section forID:source name:self.editingFooter ? @"Edit Footer" : @"Edit Header"];
    self.syncingPageText=NO;
}
- (void)reloadRunningEditor {
    if (!self.pageElementEditor) return;
    self.syncingPageText=YES;
    BLWritingView *editor=self.pageElementEditor;
    NSAttributedString *text=runningText(self.running,self.currentSections,self.editingSheet,self.runningPageCount,self.editingFooter,YES);
    [editor.textStorage setAttributedString:text ?: [[NSAttributedString alloc] initWithString:@""]];
    editor.selectedRange=NSMakeRange(editor.string.length,0);
    if (text.length) editor.typingAttributes=[text attributesAtIndex:text.length-1 effectiveRange:NULL];
    else {
        NSMutableDictionary *attrs=self.bodyAttributes.mutableCopy;
        NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
        CGFloat w=self.textContainer.size.width;
        style.tabStops=@[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentCenter location:w/2 options:@{}],
                         [[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentRight location:w-1 options:@{}]];
        attrs[NSParagraphStyleAttributeName]=style;
        editor.typingAttributes=attrs;
    }
    self.syncingPageText=NO;
    [self layoutPageElements];
    if (self.formatChanged) self.formatChanged();
}
- (void)layoutPageElements {
    if (!self.pageElementEditor || !self.editingSheet) return;
    BOOL footer=self.editingFooter;
    NSSize size=self.paperSize;
    NSRect page=NSMakeRect((NSWidth(self.bounds)-size.width)/2,pageGap+(self.editingSheet-1)*(size.height+pageGap),size.width,size.height);
    NSEdgeInsets margins=self.paperMargins;
    CGFloat w=size.width-margins.left-margins.right;
    BLWritingView *editor=self.pageElementEditor;
    NSRect frame=runningRect(self.running,self.currentSections,self.editingSheet,footer,page,margins,
        editor.string.length ? runningHeight(editor.textStorage,w) : 18);
    editor.frame=frame;
    editor.textContainer.size=NSMakeSize(NSWidth(frame),CGFLOAT_MAX);
    BLPageStrip *bar=(BLPageStrip *)self.pageStrip;
    NSUInteger i=sectionAt(self.currentSections,self.editingSheet);
    NSDictionary *section=self.running[self.currentSections[i][@"id"]];
    BOOL different=[pageOption(self.running,self.currentSections,i,@"first") boolValue];
    BOOL linked=![section[footer ? @"ownFooter" : @"ownHeader"] boolValue];
    BOOL split=[pageOption(self.running,self.currentSections,i,@"even") boolValue];
    NSString *title=footer ? @"Footer" : @"Header";
    if (different && self.editingSheet==[self.currentSections[i][@"page"] unsignedIntegerValue])
        title=footer ? @"First page footer" : @"First page header";
    else if (split) title=[NSString stringWithFormat:@"%@ page %@",self.editingSheet%2 ? @"Odd" : @"Even",title.lowercaseString];
    if (self.currentSections.count>1) title=[title stringByAppendingFormat:@"  ·  Section %lu",i+1];
    bar.caption.stringValue=title;
    bar.link.hidden=!i;
    for (NSButton *b in @[bar.link,bar.first]) {
        BOOL checked=b==bar.link ? linked : different;
        b.image=[[NSImage imageWithSystemSymbolName:checked ? @"checkmark.square.fill" : @"square" accessibilityDescription:nil]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightRegular]];
        b.state=checked;
        [b setAccessibilityValue:@(checked)];
    }
    BOOL outside=footer ? NSMaxY(page)-NSMaxY(frame)<21 : NSMinY(frame)-NSMinY(page)<21;
    CGFloat height=outside ? 16 : 19;
    CGFloat y=footer ? NSMaxY(page)-(outside ? 0 : height) : NSMinY(page)-(outside ? height : 0);
    bar.frame=NSMakeRect(NSMinX(page)+.5,y,size.width-1,height);
    bar.needsLayout=YES;
    [editor syncCaret];
}
- (void)editPageElement:(BOOL)footer page:(NSUInteger)page {
    if (!self.supportsPageElements || !self.editable || !self.paperSize.width || !self.runningPageCount) return;
    if (!page) page=self.targetPage;
    page=MIN(page,self.runningPageCount);
    if (self.editingSheet==page && self.editingFooter==footer) {
        [self.window makeFirstResponder:self.pageElementEditor]; return;
    }
    [self detachPageElements];
    [self breakUndoCoalescing];
    self.editingSheet=page;
    self.editingFooter=footer;
    BLRunningEditor *editor=[[BLRunningEditor alloc] initWithFrame:NSMakeRect(0,0,MAX(1,self.textContainer.size.width),24)];
    (void)editor.layoutManager;
    editor.host=self;
    editor.entryUndoManager=self.entryUndoManager;
    editor.richText=YES; editor.importsGraphics=YES;
    editor.editable=YES; editor.selectable=YES;
    editor.drawsBackground=NO;
    editor.allowsUndo=NO;
    editor.verticallyResizable=NO; editor.horizontallyResizable=NO;
    editor.minSize=NSZeroSize; editor.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    editor.textContainerInset=NSZeroSize;
    editor.textContainer.lineFragmentPadding=0;
    editor.formatChanged=self.formatChanged;
    editor.contextCommands=self.contextCommands;
    editor.showFonts=self.showFonts;
    editor.appendTableRow=self.appendTableRow;
    [editor setAccessibilityLabel:footer ? @"Footer" : @"Header"];
    self.pageElementEditor=editor;
    self.pageStrip=[[BLPageStrip alloc] initWithEditor:self];
    [self addSubview:editor];
    [self addSubview:self.pageStrip];
    [self reloadRunningEditor];
    [self.window makeFirstResponder:editor];
    [self scrollRectToVisible:NSUnionRect(self.pageStrip.frame,editor.frame)];
    [editor syncCaret];
    self.needsDisplay=YES;
    BLReveal(self.pageStrip,0,footer ? 2 : -2);
}
- (void)detachPageElements {
    if (!self.pageElementEditor) return;
    BLRunningEditor *view=(BLRunningEditor *)self.pageElementEditor;
    if (view.window.firstResponder==view) [self.window makeFirstResponder:self];
    view.host=nil;
    [view removeFromSuperview];
    [self.pageStrip removeFromSuperview];
    self.pageStrip=nil;
    self.pageElementEditor=nil;
    self.editingSheet=0;
    self.needsDisplay=YES;
    if (self.formatChanged) self.formatChanged();
}
- (void)endPageElementEditing {
    [self detachPageElements];
    [self.window makeFirstResponder:self];
    [self syncCaret];
}
- (BOOL)handlePageClick:(NSPoint)p count:(NSInteger)count {
    if (!self.supportsPageElements || !self.editable || !self.paperSize.width || !self.runningPageCount) return NO;
    CGFloat y=p.y-pageGap, stride=self.paperSize.height+pageGap;
    NSUInteger page=1+MAX(0,floor(y/stride));
    if (y>=0 && page<=self.runningPageCount && fabs(p.x-NSMidX(self.bounds))<=self.paperSize.width/2) {
        CGFloat offset=fmod(y,stride);
        BOOL footer=offset>=self.paperSize.height-self.paperMargins.bottom && offset<=self.paperSize.height;
        if ((count>1 || self.pageElementEditor) && (offset<self.paperMargins.top || footer)) {
            [self editPageElement:footer page:page];
            NSPoint local=[self.pageElementEditor convertPoint:p fromView:self];
            NSUInteger index=[self.pageElementEditor characterIndexForInsertionAtPoint:local];
            self.pageElementEditor.selectedRange=NSMakeRange(MIN(index,self.pageElementEditor.string.length),0);
            return YES;
        }
    }
    [self detachPageElements];
    return NO;
}


static NSMenuItem *pageItem(NSMenu *menu,BLWritingView *host,NSString *title,NSString *key,NSString *icon) {
    NSMenuItem *item=[menu addItemWithTitle:title action:@selector(pageCommand:) keyEquivalent:@""];
    item.identifier=key; item.target=host;
    if (icon) item.image=[NSImage imageWithSystemSymbolName:icon accessibilityDescription:title];
    item.enabled=host.editable && host.paperSize.width>0;
    return item;
}
- (NSMenu *)pageNumberMenu {
    NSMenu *m=[[NSMenu alloc] initWithTitle:@"Page Numbers"];
    m.autoenablesItems=NO;
    if (self.pageElementEditor) {
        pageItem(m,self,@"Page Number at Cursor",@"page",@"number");
        [m addItem:NSMenuItem.separatorItem];
    }
    for (NSString *zone in @[@"header",@"footer"]) {
        for (NSString *align in @[@"left",@"center",@"right"]) {
            NSString *title=[NSString stringWithFormat:@"%@ %@",[zone isEqual:@"header"] ? @"Top" : @"Bottom",align];
            pageItem(m,self,title,[zone stringByAppendingFormat:@".%@",align],[@"text.align" stringByAppendingString:align]);
        }
        [m addItem:NSMenuItem.separatorItem];
    }
    pageItem(m,self,@"Page X of Y",@"of",@"number.square");
    pageItem(m,self,@"Total Number of Pages",@"count",@"doc.on.doc");
    [m addItem:NSMenuItem.separatorItem];
    NSArray *list=self.currentSections;
    NSUInteger index=sectionAt(list,self.targetPage);
    NSMenu *format=[[NSMenu alloc] initWithTitle:@"Number Format"];
    format.autoenablesItems=NO;
    NSString *current=pageOption(self.running,list,index,@"style") ?: @"decimal";
    for (NSArray *pair in @[@[@"1, 2, 3…",@"decimal"],@[@"i, ii, iii…",@"roman"],@[@"I, II, III…",@"Roman"],@[@"A, B, C…",@"letters"]]) {
        NSMenuItem *opt=pageItem(format,self,pair[0],@"style",nil);
        opt.representedObject=pair[1];
        opt.state=[pair[1] isEqual:current];
    }
    [m addItemWithTitle:format.title action:nil keyEquivalent:@""].submenu=format;
    pageItem(m,self,@"More Options…",@"numberOptions",@"slider.horizontal.3");
    pageItem(m,self,@"Start Numbering at…",@"start",@"list.number");
    pageItem(m,self,@"Show Numbers from Page…",@"skip",@"doc.text");
    if (index) pageItem(m,self,@"Continue from Previous Section",@"continue",@"arrow.right");
    [m addItem:NSMenuItem.separatorItem];
    pageItem(m,self,@"Remove Page Numbers",@"removeNumbers",@"minus.circle");
    return m;
}
- (NSMenu *)pageElementsMenu {
    NSMenu *m=[[NSMenu alloc] initWithTitle:@"Page Elements"];
    m.autoenablesItems=NO;
    NSArray *list=self.currentSections;
    NSUInteger index=sectionAt(list,self.targetPage);
    pageItem(m,self,@"Header",@"editHeader",@"rectangle.topthird.inset.filled");
    pageItem(m,self,@"Footer",@"editFooter",@"rectangle.bottomthird.inset.filled");
    pageItem(m,self,@"Running Chapter",@"chapter",@"text.book.closed");
    [m addItemWithTitle:@"Page Numbers" action:nil keyEquivalent:@""].submenu=self.pageNumberMenu;
    [m addItem:NSMenuItem.separatorItem];
    pageItem(m,self,@"Different First Page",@"first",nil).state=[pageOption(self.running,list,index,@"first") boolValue];
    pageItem(m,self,@"Different Odd and Even Pages",@"even",nil).state=[pageOption(self.running,list,index,@"even") boolValue];
    if (index && self.pageElementEditor) {
        NSDictionary *section=self.running[list[index][@"id"]];
        pageItem(m,self,@"Link to Previous",@"link",nil).state=![section[self.editingFooter ? @"ownFooter":@"ownHeader"] boolValue];
    }
    pageItem(m,self,@"Header Margin…",@"top",@"arrow.up.to.line");
    pageItem(m,self,@"Footer Margin…",@"bottom",@"arrow.down.to.line");
    [m addItem:NSMenuItem.separatorItem];
    if (self.pageElementEditor) {
        pageItem(m,self,self.editingFooter ? @"Remove Footer" : @"Remove Header",@"remove",@"trash");
        pageItem(m,self,@"Done",@"done",@"checkmark");
    } else {
        pageItem(m,self,@"Section Break (Next Page)",@"break",@"doc.badge.plus");
        if (index) pageItem(m,self,@"Remove Section Break",@"join",@"doc.badge.minus");
        pageItem(m,self,@"Remove Header",@"removeHeader",@"trash");
        pageItem(m,self,@"Remove Footer",@"removeFooter",@"trash");
    }
    return m;
}
- (void)showPageOptions:(NSButton *)button {
    [BLGlassMenu show:self.pageElementsMenu below:button];
}
- (void)pageCommand:(NSMenuItem *)item {
    if (!self.supportsPageElements || !self.editable || !self.paperSize.width) return;
    NSString *key=item.identifier;
    NSArray *list=self.currentSections;
    NSUInteger page=self.targetPage, index=sectionAt(list,page);
    NSString *sid=list[index][@"id"];
    NSMutableDictionary *section=[self.running[sid] mutableCopy] ?: [NSMutableDictionary dictionary];
    BOOL footer=self.editingFooter;
    if ([key isEqual:@"editHeader"] || [key isEqual:@"editFooter"]) {
        [self editPageElement:[key isEqual:@"editFooter"] page:page]; return;
    }
    if ([key isEqual:@"done"]) { [self endPageElementEditing]; return; }
    if ([key isEqual:@"numberOptions"]) {
        if (!self.window || self.window.attachedSheet) return;
        BLNumberOptions *panel=[BLNumberOptions new];
        panel.apply=^(BOOL whole,BOOL bottom,NSTextAlignment alignment,NSString *style,BOOL showFirst,NSUInteger start){
            NSUInteger initial=whole ? 0 : index;
            NSMutableDictionary *updated=self.running.mutableCopy ?: [NSMutableDictionary dictionary];
            for (NSUInteger i=initial;i<list.count;i++) {
                NSString *target=list[i][@"id"];
                NSMutableDictionary *changes=[updated[target] mutableCopy] ?: [NSMutableDictionary dictionary];
                [changes removeObjectsForKeys:@[@"start",@"skip"]];
                changes[@"style"]=style;
                if (i==initial) {
                    if (start) changes[@"start"]=@(start);
                    changes[@"skip"]=@(!showFirst);
                }
                for (NSUInteger side=0;side<2;side++) {
                    NSString *own=side ? @"ownFooter" : @"ownHeader";
                    if (i>initial && ![changes[own] boolValue]) continue;
                    NSString *owner=sourceSection(self.running,list,i,side);
                    if (i && i==initial) changes[own]=@YES;
                    for (NSString *slot in pageSlots()) {
                        if (![slot hasPrefix:side ? @"footer" : @"header"]) continue;
                        NSAttributedString *before=self.running[owner][slot];
                        NSAttributedString *text=removeRunningNumbers(before);
                        if (side==bottom) text=numberedLine(text,alignment,self.bodyAttributes);
                        if (text.length) changes[slot]=text;
                        else [changes removeObjectForKey:slot];
                    }
                }
                updated[target]=changes.copy;
            }
            [self detachPageElements];
            [self installRunning:updated name:@"Page Numbers"];
            NSUInteger dest=MAX(page,[list[initial][@"page"] unsignedIntegerValue]+(showFirst ? 0 : 1));
            [self editPageElement:bottom page:MIN(self.runningPageCount,dest)];
        };
        [panel present:self.window section:index footer:self.pageElementEditor ? footer : YES options:section];
        return;
    }
    if ([key isEqual:@"break"]) {
        [self endPageElementEditing];
        NSMutableDictionary *attrs=self.typingAttributes.mutableCopy;
        attrs[sectionKey]=NSUUID.UUID.UUIDString;
        NSAttributedString *mark=[[NSAttributedString alloc] initWithString:@"\f" attributes:attrs];
        if (!self.running.count) self.running=@{rootSection:@{}};
        [self replaceRange:self.selectedRange with:mark name:@"Section Break"];
        NSMutableDictionary *ordinary=self.typingAttributes.mutableCopy;
        [ordinary removeObjectForKey:sectionKey]; self.typingAttributes=ordinary;
        return;
    }
    if ([key isEqual:@"join"] && index) {
        [self.textStorage enumerateAttribute:sectionKey inRange:NSMakeRange(0,self.string.length) options:0
            usingBlock:^(id value,NSRange r,BOOL *stop) {
                if (![value isEqual:sid]) return;
                *stop=YES;
                [self replaceRange:NSMakeRange(r.location,1) with:[[NSAttributedString alloc] initWithString:@""] name:@"Remove Section Break"];
            }];
        return;
    }
    if ([key isEqual:@"first"] || [key isEqual:@"even"]) {
        section[key]=@(![pageOption(self.running,list,index,key) boolValue]);
    } else if ([key isEqual:@"link"] && index) {
        NSString *option=footer ? @"ownFooter" : @"ownHeader";
        BOOL wasLinked=![section[option] boolValue];
        if (wasLinked) {
            NSString *source=sourceSection(self.running,list,index,footer);
            for (NSString *slot in pageSlots()) if ([slot hasPrefix:footer ? @"footer" : @"header"]) {
                if (self.running[source][slot]) section[slot]=self.running[source][slot];
                else [section removeObjectForKey:slot];
            }
        }
        section[option]=@(wasLinked);
    } else if ([key isEqual:@"style"]) section[key]=item.representedObject;
    else if ([key isEqual:@"continue"]) {
        [section removeObjectForKey:@"start"]; [section removeObjectForKey:@"skip"];
    } else if ([@[@"start",@"skip",@"top",@"bottom"] containsObject:key]) {
        BOOL inches=[key isEqual:@"top"] || [key isEqual:@"bottom"],skip=[key isEqual:@"skip"];
        CGFloat current=inches ? [pageOption(self.running,list,index,key) doubleValue]/72.0 :
            skip ? [section[@"skip"] integerValue]+1 : [section[@"start"] integerValue] ?: 1;
        if (inches && !pageOption(self.running,list,index,key)) current=1.0/3;
        NSString *hint=inches ? @"Distance from the paper edge in inches, from 0 to 3." :
            skip ? @"Enter the first page that displays a number, counting from 1. Hidden pages still count." :
            @"Enter the number for the first page, from 1 to 999999.";
        if (index) hint=[NSString stringWithFormat:@"Section %lu. %@",index+1,hint];
        BLTextPromptWithAction(self.window,[item.title stringByReplacingOccurrencesOfString:@"…" withString:@""],hint,
            [NSString stringWithFormat:@"%.4g",current],@"Apply",^(NSString *value){
                NSScanner *scan=[NSScanner scannerWithString:value]; double n;
                if (![scan scanDouble:&n] || !scan.isAtEnd || !isfinite(n) || n<(inches ? 0 : 1) ||
                    n>(inches ? 3 : 999999) || (!inches && n!=floor(n))) {
                    BLMessage(self.window,@"Check the value",hint); return;
                }
                if (skip && !section[@"start"]) section[@"start"]=@(index ? [list[index][@"page"] integerValue] : 1);
                section[key]=@(inches ? n*72 : skip ? n-1 : n);
                [self setSection:section forID:sid name:item.title];
            });
        return;
    } else if ([key hasPrefix:@"remove"]) {
        BOOL numbers=[key isEqual:@"removeNumbers"];
        if (![key isEqual:@"remove"]) footer=[key isEqual:@"removeFooter"];
        NSMutableDictionary *next=[self.running mutableCopy];
        for (NSString *sectionID in self.running) {
            if (!numbers && ![sectionID isEqual:sourceSection(self.running,list,index,footer)]) continue;
            NSMutableDictionary *changes=[self.running[sectionID] mutableCopy];
            for (NSString *slot in pageSlots()) {
                if (!numbers) {
                    if ([slot hasPrefix:footer ? @"footer" : @"header"]) [changes removeObjectForKey:slot];
                } else {
                    NSAttributedString *text=changes[slot];
                    if (!text.length) continue;
                    NSAttributedString *new=removeRunningNumbers(text);
                    if (new.length) changes[slot]=new; else [changes removeObjectForKey:slot];
                }
            }
            next[sectionID]=changes.copy;
        }
        [self installRunning:next ?: @{} name:item.title];
        if (!numbers) [self endPageElementEditing];
        return;
    } else if ([key isEqual:@"count"] && !self.pageElementEditor) {
        NSFileWrapper *file=[[NSFileWrapper alloc] initRegularFileWithContents:
            [@([self.currentAttributes[NSFontAttributeName] pointSize] ?: 11).stringValue dataUsingEncoding:NSUTF8StringEncoding]];
        file.preferredFilename=[NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"blpagecount"];
        NSTextAttachment *attachment=[[NSTextAttachment alloc] initWithFileWrapper:file];
        prepareAttachment(attachment);
        [self replaceRange:self.selectedRange with:[NSAttributedString attributedStringWithAttachment:attachment] name:@"Page Count"];
        return;
    } else {
        BOOL place=[key containsString:@"."];
        if (place) footer=[key hasPrefix:@"footer"];
        else if (!self.pageElementEditor) footer=![key isEqual:@"chapter"];
        [self editPageElement:footer page:page];
        BLWritingView *editor=self.pageElementEditor;
        if (!editor) return;
        NSString *number=pageNumber(self.running,list,page);
        if (!number.length && ![key isEqual:@"count"] && ![key isEqual:@"chapter"]) {
            BLMessage(self.window,@"Numbering starts later",@"Choose Show Numbers from Page to include this page."); return;
        }
        NSString *kind=place ? @"page" : key;
        NSString *value=[kind isEqual:@"count"] ? @(self.runningPageCount).stringValue :
            [kind isEqual:@"of"] ? [NSString stringWithFormat:@"Page %@ of %lu",number,self.runningPageCount] : number;
        if ([kind isEqual:@"chapter"]) {
            value=currentChapter(headingPages(self.layoutManager,self.paperSize.height+pageGap),page);
            if (!value.length) value=@"\u200B";
        }
        NSMutableDictionary *attrs=editor.typingAttributes.mutableCopy;
        if (place) {
            NSMutableParagraphStyle *paragraph=[attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [NSMutableParagraphStyle new];
            paragraph.alignment=[key hasSuffix:@"center"] ? NSTextAlignmentCenter : [key hasSuffix:@"right"] ? NSTextAlignmentRight : NSTextAlignmentLeft;
            attrs[NSParagraphStyleAttributeName]=paragraph;
        }
        NSAttributedString *field=fieldText(value,kind,attrs);
        // An explicit numbering action can repair a standalone total or
        // a literal digit left behind by older Clear Formatting commands.
        // Never reinterpret a date, prose or intentionally mixed fields.
        BOOL numbering=[kind isEqual:@"page"] || [kind isEqual:@"of"];
        NSRange content=runningContent(editor.textStorage);
        NSString *digits=[editor.string substringWithRange:content];
        NSUInteger literal=digits.integerValue;
        BOOL bare=literal && literal<=self.runningPageCount && [digits isEqual:@(literal).stringValue];
        if (numbering && (onlyTotal(editor.textStorage) || bare)) {
            // Keep the alignment tabs, face and size of an existing field
            // unless the user chose a new placement explicitly.
            if (!place) field=fieldText(value,kind,[editor.textStorage attributesAtIndex:content.location effectiveRange:NULL]);
            [editor replaceRange:place ? NSMakeRange(0,editor.string.length) : content with:field name:@"Page Numbers"];
        } else if (place && editor.string.length) {
            NSMutableAttributedString *updated=editor.textStorage.mutableCopy;
            __block BOOL found=NO;
            [editor.textStorage enumerateAttribute:fieldKey inRange:NSMakeRange(0,editor.string.length) options:NSAttributedStringEnumerationReverse
                usingBlock:^(NSString *name,NSRange r,BOOL *stop){
                    if ([name hasPrefix:@"page."] || [name hasPrefix:@"of."]) {
                        *stop=YES; found=YES;
                        [updated replaceCharactersInRange:r withAttributedString:field];
                        [updated addAttribute:NSParagraphStyleAttributeName value:attrs[NSParagraphStyleAttributeName]
                            range:[updated.string paragraphRangeForRange:NSMakeRange(r.location,0)]];
                    }
                }];
            if (!found) {
                [updated appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attrs]];
                [updated appendAttributedString:field];
            }
            [editor replaceRange:NSMakeRange(0,editor.string.length) with:updated name:@"Page Numbers"];
        } else [editor replaceRange:editor.selectedRange with:field name:@"Insert Page Field"];
        return;
    }
    [self setSection:section forID:sid name:item.title];
}
@end
