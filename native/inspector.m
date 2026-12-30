#import "inspector.h"
#import "binder.h"
#import "appearance.h"
#import "dialogs.h"
#import "glass.h"
#import <QuartzCore/QuartzCore.h>

static NSImage *symbol(NSString *name, CGFloat size) {
    return [[NSImage imageWithSystemSymbolName:name accessibilityDescription:nil] imageWithSymbolConfiguration:
            [NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightRegular]];
}
static NSTextField *caption(NSString *text) {
    NSTextField *label = [NSTextField labelWithString:text];
    BLUseInterfaceType(label,12);
    label.textColor = muted();
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    return label;
}
static void background(NSView *view, NSColor *color) {
    view.wantsLayer = YES;
    view.layer.backgroundColor = color.CGColor;
}
static NSScrollView *scroller(NSView *content) {
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0,0,240,120)];
    scroll.borderType = NSNoBorder;
    scroll.drawsBackground = NO;
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.scrollerStyle = NSScrollerStyleOverlay;
    scroll.documentView = content;
    return scroll;
}

@interface BLInspectorPage : NSView
@end
@implementation BLInspectorPage
- (BOOL)isFlipped { return YES; }
@end

// Keep each part's scratch notes out of the rich-text editor's undo stack.
@interface BLInspectorText : NSTextView
@property (nonatomic,strong) NSUndoManager *edits;
@end
@implementation BLInspectorText
- (NSUndoManager *)undoManager { return self.edits; }
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) [self rightMouseDown:event];
    else [super mouseDown:event];
}
- (void)rightMouseDown:(NSEvent *)event {
    [self.window makeFirstResponder:self];
    NSMenu *menu = [NSMenu new];
    menu.autoenablesItems = NO;
    BOOL selected = self.selectedRange.length > 0;
    if (self.editable) {
        NSMenuItem *cut = [menu addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
        cut.target = self; cut.enabled = selected;
    }
    NSMenuItem *copy = [menu addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    copy.target = self; copy.enabled = selected;
    if (self.editable) [menu addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"].target = self;
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"].target = self;
    [BLGlassMenu show:menu at:[self convertPoint:event.locationInWindow fromView:nil] inView:self];
}
@end

@interface BLInspector () <NSTextViewDelegate,NSTextFieldDelegate>
@property (nonatomic,strong) BLPart *part;
@property BOOL readOnly, loading, foldedSynopsis, foldedNotes;
@property NSInteger page;
@property (nonatomic,strong) NSArray<BLHoverButton *> *tabs;
@property (nonatomic,strong) NSArray<BLInspectorPage *> *pages;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSScrollView *> *areas;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSTextField *> *fields;
@property (nonatomic,strong) NSTextField *title;
@property (nonatomic,strong) BLHoverButton *synopsis, *notes, *addField, *exclude;
@property (nonatomic,strong) NSScrollView *form, *versions,*annotationList;
@property (nonatomic,copy) NSArray<NSDictionary *> *annotationRows;
@property (nonatomic,strong) BLHoverButton *returnToWriting;
@property (nonatomic,strong) NSArray<NSTextField *> *labels;
@property (nonatomic,strong) NSArray<BLHoverButton *> *choices;
@property (nonatomic,strong) NSButton *save, *compare, *restore;
@property (nonatomic,strong) BLHoverButton *more;
@property (nonatomic,strong) NSTextField *empty;
@property (nonatomic,strong) NSArray<NSDictionary *> *history;
@property (nonatomic,readwrite,strong) NSDictionary *selectedSnapshot;
@end

@implementation BLInspector
- (BOOL)isFlipped { return YES; }
- (BLHoverButton *)button:(NSString *)title icon:(NSString *)name action:(SEL)action parent:(NSView *)parent {
    BLHoverButton *button = [BLHoverButton new];
    BLUseInterfaceType(button,12);
    button.title = title;
    button.image = symbol(name,13);
    button.imagePosition = NSImageOnly;
    button.contentTintColor = muted();
    button.target = self;
    button.action = action;
    button.toolTip = title;
    [button setAccessibilityLabel:title];
    [parent addSubview:button];
    return button;
}

- (void)addText:(NSString *)key label:(NSString *)label color:(NSColor *)color parent:(NSView *)parent {
    BLInspectorText *text = [[BLInspectorText alloc] initWithFrame:NSMakeRect(0,0,240,120)];
    text.identifier = key;
    text.edits = [NSUndoManager new];
    text.allowsUndo = YES;
    text.usesFontPanel = NO;
    text.richText = NO;
    text.textColor = ink();
    text.font = [NSFont systemFontOfSize:13];
    text.backgroundColor = color;
    text.textContainerInset = NSMakeSize(10,11);
    text.verticallyResizable = YES;
    text.horizontallyResizable = NO;
    text.autoresizingMask = NSViewWidthSizable;
    text.minSize = NSZeroSize;
    text.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    text.textContainer.widthTracksTextView = YES;
    text.textContainer.containerSize = NSMakeSize(240,CGFLOAT_MAX);
    text.delegate = self;
    [text setAccessibilityLabel:label];
    NSScrollView *scroll = scroller(text);
    background(scroll,color);
    [parent addSubview:scroll];
    self.areas[key] = scroll;
}

- (void)setupNotes {
    NSView *page = self.pages[0];
    self.synopsis = [self button:@"Synopsis" icon:@"chevron.down" action:@selector(fold:) parent:page];
    self.notes = [self button:@"Notes" icon:@"chevron.down" action:@selector(fold:) parent:page];
    for (BLHoverButton *header in @[self.synopsis,self.notes]) {
        header.imagePosition = NSImageLeft;
        header.alignment = NSTextAlignmentLeft;
        header.contentTintColor = BLRGB(0x525B67);
        header.layer.cornerRadius = 4;
    }
    self.title = caption(@"");
    BLUseInterfaceType(self.title,14);
    self.title.textColor = ink();
    [page addSubview:self.title];
    [self addText:@"synopsis" label:@"Synopsis" color:NSColor.whiteColor parent:page];
    [self addText:@"notes" label:@"Section notes" color:BLRGB(0xFFFBED) parent:page];
}

- (void)setupMetadata {
    BLInspectorPage *form = [BLInspectorPage new];
    self.form = scroller(form);
    [self.pages[1] addSubview:self.form];
    NSMutableArray *labels = [NSMutableArray array];
    NSMutableArray *choices = [NSMutableArray array];
    NSArray *names = @[@"Status",@"Label",@"Keywords",@"Collection",@"Custom metadata"];
    NSArray *keys = @[@"status",@"label",@"keywords",@"collection",@"metadata"];
    NSArray *hints = @[@"No status",@"No label",@"Comma-separated keywords",@"Collection name"];
    for (NSInteger i = 0; i < 5; i++) {
        NSTextField *label = caption(names[i]);
        [labels addObject:label];
        [form addSubview:label];
        if (i == 4) break;
        NSTextField *field = [NSTextField textFieldWithString:@""];
        BLUseInterfaceType(field,13);
        field.placeholderString = hints[i];
        BLStyleInput(field);
        field.identifier = keys[i];
        field.delegate = self;
        self.fields[keys[i]] = field;
        [field setAccessibilityLabel:names[i]];
        [form addSubview:field];
        if (i < 2) {
            BLHoverButton *choice = [self button:[@"Choose " stringByAppendingString:names[i]]
                icon:@"chevron.down" action:@selector(choose:) parent:form];
            choice.identifier = keys[i];
            [choices addObject:choice];
        }
    }
    self.choices = choices;
    self.labels = labels;
    [self addText:@"metadata" label:@"Custom metadata" color:NSColor.whiteColor parent:form];
    self.areas[@"metadata"].layer.borderWidth = 1;
    self.areas[@"metadata"].layer.borderColor = BLRGB(0xAEB9CA).CGColor;
    self.areas[@"metadata"].layer.cornerRadius = 8;
    self.areas[@"metadata"].layer.masksToBounds = YES;
    self.addField = [self button:@"Add metadata field" icon:@"plus" action:@selector(addMetadata:) parent:form];
    self.exclude = [self button:@"Include in compile" icon:@"checkmark.square.fill" action:@selector(toggleIncluded:) parent:form];
    self.exclude.imagePosition = NSImageLeft;
    self.exclude.alignment = NSTextAlignmentLeft;
}

- (void)setupSnapshots {
    NSView *page = self.pages[2];
    self.save = BLActionButton(@"Take snapshot",self,@selector(snapshot:),YES);
    self.compare = BLActionButton(@"Compare",self,@selector(snapshot:),NO);
    self.restore = BLActionButton(@"Restore",self,@selector(snapshot:),NO);
    for (NSButton *button in @[self.save,self.compare,self.restore]) {
        BLUseInterfaceType(button,12);
        [page addSubview:button];
    }
    self.more = [self button:@"Snapshot options" icon:@"ellipsis.circle" action:@selector(snapshotMenu:) parent:page];
    self.versions = scroller([BLInspectorPage new]);
    [page addSubview:self.versions];
    self.empty = caption(@"No snapshots yet");
    self.empty.alignment = NSTextAlignmentCenter;
    [page addSubview:self.empty];
    [self addText:@"preview" label:@"Snapshot preview" color:NSColor.whiteColor parent:page];
}

- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        _fields = [NSMutableDictionary dictionary];
        _areas = [NSMutableDictionary dictionary];
        NSArray *names = @[@"Synopsis and notes",@"Metadata",@"Snapshots",@"Footnotes",@"Scrivener annotations"];
        NSArray *icons = @[@"note.text",@"tag",@"camera",@"text.bubble",@"quote.bubble"];
        NSMutableArray *tabs = [NSMutableArray array], *pages = [NSMutableArray array];
        for (NSInteger i = 0; i < 5; i++) {
            BLHoverButton *tab = [self button:names[i] icon:icons[i] action:@selector(changeTab:) parent:self];
            tab.tag = i;
            [tabs addObject:tab];
            BLInspectorPage *page = [BLInspectorPage new];
            background(page,sidebarColor());
            page.layer.masksToBounds = YES;
            [self addSubview:page];
            [pages addObject:page];
        }
        _tabs = tabs;
        _pages = pages;
        [self setupNotes];
        [self setupMetadata];
        [self setupSnapshots];
        NSTextField *footnotes = caption(@"Footnotes");
        footnotes.frame = NSMakeRect(12,8,180,18);
        [self.pages[3] addSubview:footnotes];
        [self addText:@"footnotes" label:@"Section footnotes" color:NSColor.whiteColor parent:self.pages[3]];
        self.annotationList=scroller([BLInspectorPage new]);
        [self.pages[4] addSubview:self.annotationList];
        self.returnToWriting=[self button:@"Return to Writing Position" icon:@"arrow.uturn.backward" action:@selector(returnFromAnnotation:) parent:self.pages[4]];
        self.returnToWriting.imagePosition=NSImageLeft;
        self.returnToWriting.hidden=YES;
        self.returnToWriting.lineBreakMode=NSLineBreakByTruncatingTail;
        self.tabs[4].hidden=YES;
        [self changeTab:self.tabs.firstObject];
    }
    return self;
}

- (void)drawRect:(NSRect)rect {
    NSRectClip(self.bounds);
    [NSColor.whiteColor setFill]; NSRectFill(rect);
    [lineColor() setFill];
    NSRectFill(NSMakeRect(0,0,1,NSHeight(self.bounds)));
    NSRectFill(NSMakeRect(0,35,NSWidth(self.bounds),1));
}
- (void)changeTab:(NSButton *)button {
    NSInteger last=self.page;
    self.page = button.tag;
    for (BLHoverButton *tab in self.tabs) {
        tab.emphasized = tab == button;
        tab.contentTintColor = tab.emphasized ? BLRGB(0x605098) : muted();
        [tab setAccessibilitySelected:tab.emphasized];
        self.pages[tab.tag].hidden = !tab.emphasized;
    }
    if (last!=self.page) BLReveal(self.pages[self.page],last<self.page ? 6 : -6,0);
    self.needsLayout = YES;
}

- (NSInteger)activePage { return self.page; }
- (void)revealText:(NSString *)key range:(NSRange)range {
    NSTextView *text=(NSTextView *)self.areas[key].documentView;
    if (!text || ![@[@"notes",@"synopsis",@"footnotes"] containsObject:key]) return;
    if ([key isEqual:@"notes"] && self.foldedNotes) [self fold:self.notes];
    if ([key isEqual:@"synopsis"] && self.foldedSynopsis) [self fold:self.synopsis];
    [self showPage:[key isEqual:@"footnotes"] ? 3 : 0];
    self.needsLayout=YES;
    [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:text];
    if (NSMaxRange(range)<=text.string.length) {
        text.selectedRange=range;
        [text scrollRangeToVisible:range];
        if (range.length) [text showFindIndicatorForRange:range];
    }
}
- (void)showPage:(NSInteger)page {
    if (page>=0 && page<(NSInteger)self.tabs.count && !self.tabs[page].hidden) [self changeTab:self.tabs[page]];
}
- (NSView *)focusTarget {
    if (self.page==4) return self.annotationList.documentView.subviews.firstObject.subviews.firstObject;
    if (self.page==0) return self.foldedSynopsis ? self.areas[@"notes"].documentView : self.areas[@"synopsis"].documentView;
    if (self.page==1) return self.fields[@"keywords"] ?: self.fields.allValues.firstObject;
    return self.areas[self.page==2 ? @"preview" : @"footnotes"].documentView;
}
- (void)fold:(NSButton *)button {
    BOOL summary = button == self.synopsis;
    if (summary) self.foldedSynopsis = !self.foldedSynopsis;
    else self.foldedNotes = !self.foldedNotes;
    button.image = symbol((summary ? self.foldedSynopsis : self.foldedNotes) ? @"chevron.right" : @"chevron.down",11);
    self.needsLayout = YES;
}

- (void)layout {
    [super layout];
    if (NSWidth(self.bounds) < 150 || NSHeight(self.bounds) < 60) return;
    CGFloat width = MAX(1,NSWidth(self.bounds)-1), height = MAX(0,NSHeight(self.bounds)-36);
    NSInteger count=self.tabs[4].hidden ? 4 : 5;
    CGFloat spacing = MIN(46,width/count);
    CGFloat first = 1+floor((width-count*spacing)/2);
    for (BLHoverButton *tab in self.tabs) {
        tab.frame = tab.hidden ? NSMakeRect(1,5,32,26) : NSMakeRect(first+tab.tag*spacing+(spacing-32)/2,5,32,26);
        self.pages[tab.tag].frame = NSMakeRect(1,36,width,height);
    }
    CGFloat bar=self.returnToWriting.hidden ? 0 : 34;
    self.returnToWriting.frame=NSMakeRect(6,3,MAX(0,width-12),28);
    self.annotationList.frame=NSMakeRect(0,bar,width,MAX(0,height-bar));
    CGFloat bottom=10;
    for (NSView *card in self.annotationList.documentView.subviews) {
        NSButton *link=(NSButton *)card.subviews[0];
        NSTextField *note=(NSTextField *)card.subviews[1];
        link.frame=NSMakeRect(8,6,width-36,25);
        CGFloat noteHeight=ceil([note.cell cellSizeForBounds:NSMakeRect(0,0,width-46,CGFLOAT_MAX)].height)+3;
        note.frame=NSMakeRect(13,34,width-46,noteHeight);
        card.frame=NSMakeRect(10,bottom,width-20,noteHeight+46); bottom=NSMaxY(card.frame)+9;
    }
    self.annotationList.documentView.frame=NSMakeRect(0,0,width,MAX(height-bar,bottom));
    CGFloat room = MAX(0,height-60);
    CGFloat summary = self.foldedSynopsis ? 0 : self.foldedNotes ? room : MIN(room,MAX(65,floor(room*0.36)));
    self.synopsis.frame = NSMakeRect(6,2,width-12,26);
    self.notes.frame = NSMakeRect(6,32+summary,width-12,26);
    self.title.frame = NSMakeRect(13,34,width-26,18);
    self.title.hidden = summary < 24;
    self.areas[@"synopsis"].frame = NSMakeRect(0,56,width,MAX(0,summary-26));
    self.areas[@"synopsis"].hidden = summary < 26;
    self.areas[@"notes"].frame = NSMakeRect(0,60+summary,width,room-summary);
    self.areas[@"notes"].hidden = self.foldedNotes;
    self.areas[@"footnotes"].frame = NSMakeRect(0,32,width,MAX(0,height-32));

    self.form.frame = self.pages[1].bounds;
    CGFloat length = MAX(height,414);
    self.form.documentView.frame = NSMakeRect(0,0,width,length);
    for (NSInteger i = 0; i < 5; i++) {
        CGFloat top = i*62+12;
        self.labels[i].frame = NSMakeRect(12,top,width-40,17);
        if (i < 4) {
            NSString *key = @[@"status",@"label",@"keywords",@"collection"][i];
            self.fields[key].frame = NSMakeRect(12,top+20,width-24-(i<2 ? 31 : 0),30);
        }
        if (i < 2) self.choices[i].frame = NSMakeRect(width-39,top+20,28,29);
    }
    self.addField.frame = NSMakeRect(width-38,256,26,24);
    self.areas[@"metadata"].frame = NSMakeRect(12,282,width-24,length-334);
    self.exclude.frame = NSMakeRect(10,length-43,width-20,30);

    self.save.frame = NSMakeRect(10,10,width-53,31);
    self.more.frame = NSMakeRect(width-39,10,30,31);
    CGFloat versionHeight = MAX(0,MIN(MAX(68,self.history.count*32.0),floor((height-100)*0.4)));
    self.versions.frame = NSMakeRect(0,52,width,versionHeight);
    self.versions.documentView.frame = NSMakeRect(0,0,width,MAX(versionHeight,self.history.count*32));
    for (BLHoverButton *row in self.versions.documentView.subviews)
        row.frame = NSMakeRect(7,row.tag*32,width-14,30);
    self.empty.frame = NSMakeRect(12,MAX(50,height/2-12),width-24,20);
    self.areas[@"preview"].frame = NSMakeRect(0,58+versionHeight,width,MAX(0,height-versionHeight-109));
    self.compare.frame = NSMakeRect(10,MAX(48,height-41),floor((width-28)/2),31);
    self.restore.frame = NSMakeRect(NSMaxX(self.compare.frame)+8,NSMinY(self.compare.frame),NSWidth(self.compare.frame),31);
}

- (void)store:(id)value key:(NSString *)key {
    if (self.loading || self.readOnly || !self.part || [self.part.data[key] isEqual:value]) return;
    self.part.data[key] = [value copy];
    if (self.changed) self.changed();
}
- (void)textDidChange:(NSNotification *)note {
    BLInspectorText *text = note.object;
    if (text.editable) [self store:text.string key:text.identifier];
}
- (void)controlTextDidChange:(NSNotification *)note {
    NSTextField *field = note.object;
    [self store:field.stringValue key:field.identifier];
}
- (void)updateInclusion {
    BOOL included = ![self.part.data[@"exclude"] boolValue];
    self.exclude.image = symbol(included ? @"checkmark.square.fill" : @"square",14);
    self.exclude.contentTintColor = included ? BLAccent() : muted();
    [self.exclude setAccessibilityValue:@(included)];
}
- (void)toggleIncluded:(id)sender {
    (void)sender;
    [self store:@(![self.part.data[@"exclude"] boolValue]) key:@"exclude"];
    [self updateInclusion];
}
- (void)choose:(NSButton *)sender {
    NSString *key = sender.identifier;
    BOOL status = [key isEqual:@"status"];
    NSArray *values = status ? @[@"No status",@"To do",@"First draft",@"Revised draft",@"Final draft",@"Done"] :
        @[@"No label",@"Idea",@"Notes",@"Chapter",@"Character",@"Location",@"Research"];
    NSArray<NSNumber *> *colors = @[@0xD6B65E,@0xDC9752,@0x6898CF,@0x987ABC,@0x63A48C,@0xD57471];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:status ? @"Status" : @"Label"];
    for (NSString *name in values) {
        NSMenuItem *item = [menu addItemWithTitle:name action:@selector(selectChoice:) keyEquivalent:@""];
        item.representedObject = key;
        item.target = self;
        item.tag = name == values.firstObject ? 0 : 1;
        if (!status && item.tag) {
            NSColor *color = BLRGB(colors[[values indexOfObject:name]-1].unsignedIntValue);
            item.image = [NSImage imageWithSize:NSMakeSize(16,16) flipped:YES drawingHandler:^BOOL(NSRect r) {
                [color setFill];
                [[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r,2,2)] fill];
                return YES;
            }];
        }
        if ([self.fields[key].stringValue isEqual:item.tag ? name : @""]) item.state = NSControlStateValueOn;
    }
    [BLGlassMenu show:menu below:self.fields[key]];
}
- (void)selectChoice:(NSMenuItem *)item {
    NSString *key = item.representedObject;
    NSString *value = item.tag ? item.title : @"";
    self.fields[key].stringValue = value;
    [self store:value key:key];
}
- (void)addMetadata:(id)sender {
    (void)sender;
    BLPart *part = self.part;
    BLTextPromptWithAction(self.window,@"New Metadata Field",@"Field name",@"",@"Add",^(NSString *name) {
        if (self.part != part || self.readOnly) return;
        name = [name stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!name.length) return;
        BLInspectorText *text = self.areas[@"metadata"].documentView;
        [self.window makeFirstResponder:text];
        NSString *prefix = text.string.length && ![text.string hasSuffix:@"\n"] ? @"\n" : @"";
        [text insertText:[NSString stringWithFormat:@"%@%@  ",prefix,name] replacementRange:NSMakeRange(text.string.length,0)];
        [text scrollRangeToVisible:text.selectedRange];
    });
}

- (void)showSnapshot {
    for (BLHoverButton *row in self.versions.documentView.subviews) row.emphasized = self.history[row.tag] == self.selectedSnapshot;
    BOOL has = self.selectedSnapshot != nil;
    self.compare.enabled = has && !self.part.asset;
    self.restore.enabled = self.more.enabled = has && !self.readOnly;
    self.save.enabled = self.part && !self.readOnly && !self.part.asset && !self.part.folder;
    self.empty.hidden = has;
    self.areas[@"preview"].hidden = !has;
    BLInspectorText *text = self.areas[@"preview"].documentView;
    text.string = self.selectedSnapshot[@"body"] ?: @"";
    [text scrollPoint:NSZeroPoint];
}
- (void)selectSnapshot:(NSButton *)row {
    if ((NSUInteger)row.tag >= self.history.count) return;
    self.selectedSnapshot = self.history[row.tag];
    [self showSnapshot];
}
- (void)refreshSnapshots {
    NSArray *history = self.part.data[@"snapshots"] ?: @[];
    if (![history isEqual:self.history]) {
        self.history = [history copy];
        self.selectedSnapshot = history.firstObject;
        for (NSView *row in [self.versions.documentView.subviews copy]) [row removeFromSuperview];
        for (NSUInteger i=0; i<history.count; i++) {
            BLHoverButton *row = [self button:history[i][@"title"] icon:@"clock" action:@selector(selectSnapshot:)
                parent:self.versions.documentView];
            row.imagePosition = NSImageLeft;
            row.alignment = NSTextAlignmentLeft;
            row.cell.lineBreakMode = NSLineBreakByTruncatingTail;
            row.tag = i;
        }
        [self.versions.documentView scrollPoint:NSZeroPoint];
    }
    [self showSnapshot];
}

- (void)snapshot:(NSButton *)button {
    if (!self.action || !button.enabled) return;
    self.action(button == self.save ? @"snapshot" : button == self.compare ? @"compare" : @"restore");
    if (button == self.save) [self refreshSnapshots];
    self.needsLayout = YES;
}
- (void)snapshotMenu:(NSButton *)sender {
    NSMenu *menu = [NSMenu new];
    [menu addItemWithTitle:@"Rename snapshot…" action:@selector(renameSnapshot:) keyEquivalent:@""].target = self;
    [menu addItemWithTitle:@"Delete snapshot…" action:@selector(deleteSnapshot:) keyEquivalent:@""].target = self;
    [BLGlassMenu show:menu below:sender];
}
- (void)editSnapshot:(NSDictionary *)old replacement:(NSDictionary *)replacement {
    if (!old || self.readOnly) return;
    NSUInteger i = [self.history indexOfObjectIdenticalTo:old];
    if (i == NSNotFound) return;
    NSMutableArray *snapshots = self.history.mutableCopy;
    if (replacement) snapshots[i] = replacement;
    else [snapshots removeObjectAtIndex:i];
    [self store:snapshots key:@"snapshots"];
    [self refreshSnapshots];
    if (replacement) { self.selectedSnapshot = replacement; [self showSnapshot]; }
    self.needsLayout = YES;
}
- (void)renameSnapshot:(id)sender {
    (void)sender;
    NSDictionary *current = self.selectedSnapshot;
    BLTextPrompt(self.window,@"Rename Snapshot",@"",current[@"title"],^(NSString *name) {
        if (!name.length) return;
        NSMutableDictionary *renamed = current.mutableCopy;
        renamed[@"title"] = name;
        [self editSnapshot:current replacement:renamed];
    });
}
- (void)deleteSnapshot:(id)sender {
    (void)sender;
    NSDictionary *current = self.selectedSnapshot;
    BLConfirmDeletion(self.window,@"Delete Snapshot?",current[@"title"],@"Delete",^{
        [self editSnapshot:current replacement:nil];
    });
}

- (void)returnFromAnnotation:(id)sender {
    (void)sender;
    if (self.action) self.action(@"author:returnAnnotation");
}
- (void)annotationClicked:(NSButton *)button {
    if (self.action) self.action([@"author:annotation:" stringByAppendingString:button.identifier]);
}
- (void)showAnnotations:(NSArray<NSDictionary *> *)annotations {
    if ([annotations isEqual:self.annotationRows]) return;
    self.annotationRows=annotations;
    self.tabs[4].hidden=!annotations.count;
    if (!annotations.count && self.page==4) [self changeTab:self.tabs.firstObject];
    [self.annotationList.documentView setSubviews:@[]];
    for (NSDictionary *item in annotations) {
        BLInspectorPage *card=[BLInspectorPage new];
        background(card,NSColor.whiteColor);
        card.layer.cornerRadius=9; card.layer.borderWidth=1; card.layer.borderColor=lineColor().CGColor;
        BLHoverButton *anchor=[BLHoverButton new];
        anchor.title=item[@"quote"]; anchor.toolTip=anchor.title; anchor.identifier=card.identifier=item[@"id"];
        [anchor setAccessibilityLabel:[@"Show source text for " stringByAppendingString:anchor.title]];
        [anchor setAccessibilityHelp:@"Select the original text and keep your place for a return jump."];
        anchor.alignment=NSTextAlignmentLeft; anchor.lineBreakMode=NSLineBreakByTruncatingTail;
        anchor.contentTintColor=BLAccent(); BLUseInterfaceType(anchor,13);
        anchor.target=self; anchor.action=@selector(annotationClicked:);
        NSTextField *note=[NSTextField wrappingLabelWithString:item[@"text"]];
        BLUseInterfaceType(note,13); note.textColor=ink(); note.selectable=YES;
        [card addSubview:anchor]; [card addSubview:note]; [self.annotationList.documentView addSubview:card];
    }
    self.needsLayout=YES;
}
- (void)revealAnnotation:(NSString *)identifier {
    self.returnToWriting.hidden=!identifier.length;
    if (identifier.length) [self showPage:4];
    self.needsLayout=YES; [self layoutSubtreeIfNeeded];
    for (NSView *card in self.annotationList.documentView.subviews) {
        BOOL active=[card.identifier isEqual:identifier];
        card.layer.borderColor=(active ? BLAccent() : lineColor()).CGColor;
        card.layer.borderWidth=active ? 1.5 : 1;
        [(BLHoverButton *)card.subviews.firstObject setEmphasized:active];
        if (active) { [card scrollRectToVisible:card.bounds]; BLReveal(card,3,0); }
    }
}
- (void)inspect:(BLPart *)part readOnly:(BOOL)readOnly {
    self.loading = YES;
    BOOL switching = part != self.part;
    if (switching && [self.window.firstResponder isKindOfClass:NSView.class] &&
        [(NSView *)self.window.firstResponder isDescendantOf:self]) [self.window makeFirstResponder:nil];
    self.part = part;
    self.readOnly = !part || readOnly;
    self.title.stringValue = part.title ?: @"";
    self.title.toolTip = part.title;
    for (NSString *key in self.areas) {
        BLInspectorText *text = self.areas[key].documentView;
        text.editable = !self.readOnly && ![key isEqual:@"preview"];
        if ([key isEqual:@"preview"]) continue;
        NSString *value = part.data[key] ?: @"";
        if (switching || ![text.string isEqual:value]) {
            text.string = value;
            [text.edits removeAllActions];
            [text scrollPoint:NSZeroPoint];
        }
    }
    for (NSString *key in self.fields) {
        NSTextField *field = self.fields[key];
        NSString *value = part.data[key] ?: @"";
        if (![field.stringValue isEqual:value]) field.stringValue = value;
        field.editable = !self.readOnly;
    }
    for (NSButton *button in self.choices) button.enabled = !self.readOnly;
    self.exclude.enabled = self.addField.enabled = !self.readOnly;
    [self updateInclusion];
    if (switching) self.history = nil;
    [self refreshSnapshots];
    self.loading = NO;
    self.needsLayout = YES;
}
@end
