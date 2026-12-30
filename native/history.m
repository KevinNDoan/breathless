#import "history.h"
#import "appearance.h"
#import "editor.h"
#import "glass.h"
#import "dialogs.h"

@interface BLHistory () <NSTableViewDelegate,NSTableViewDataSource,NSSearchFieldDelegate>
@property (nonatomic,strong) NSArray *matches;
@property (nonatomic,strong) BLPanelSearchField *query;
@property (nonatomic,strong) NSButton *actions;
@property (nonatomic,strong) NSScrollView *comparison;
@property (nonatomic,strong) NSTextField *baseline,*viewing;
@property (nonatomic,copy) NSString *deferredBody,*deferredArchive,*sourceProject;
@property (nonatomic, strong) NSMutableArray<NSDictionary *> *versions;
@property (nonatomic, strong) NSTextField *heading, *title, *detail, *message;
@property (nonatomic, strong) NSScrollView *listScroll, *documentScroll;
@property (nonatomic, strong) NSTableView *table;
@property (nonatomic, strong) NSButton *cancelButton, *restoreButton;
@property (nonatomic, strong) BLWritingView *document;
@property (nonatomic, strong) NSDateFormatter *dateFormatter;
@end

@interface BLRevisionRow : NSTableRowView
@end
@implementation BLRevisionRow
- (NSBackgroundStyle)interiorBackgroundStyle { return NSBackgroundStyleNormal; }
- (void)drawSelectionInRect:(NSRect)dirty {
    (void)dirty;
    [BLSelection() setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,5,2) xRadius:8 yRadius:8] fill];
}
@end

@implementation BLHistory
- (BOOL)isFlipped { return YES; }

static NSTextField *field(NSString *title, CGFloat size, BOOL prominent) {
    NSTextField *label = [NSTextField labelWithString:title];
    BLUseInterfaceType(label,size);
    label.textColor = prominent ? ink() : muted();
    label.lineBreakMode = NSLineBreakByTruncatingTail;
    return label;
}

- (instancetype)init {
    self = [super initWithFrame:NSMakeRect(0,0,840,550)];
    if (!self) return nil;
    self.versions = [NSMutableArray array];
    self.milestones=[NSMutableDictionary dictionary];
    self.dateFormatter = [NSDateFormatter new];
    self.dateFormatter.dateStyle = NSDateFormatterMediumStyle;
    self.dateFormatter.timeStyle = NSDateFormatterMediumStyle;
    self.heading = field(@"Version history",22,YES);
    self.title = field(@"",21,YES);
    self.detail = field(@"",12,NO);
    self.message = field(@"Restoring keeps your current draft in history.",12,NO);
    self.actions=BLActionButton(@"Options",self,@selector(options:),NO);
    self.query=[BLPanelSearchField new]; BLStyleInput(self.query);
    self.query.delegate=self;
    BLUseInterfaceType(self.query,13);
    self.query.placeholderString=@"Find in versions";
    self.query.sendsSearchStringImmediately=YES;
    self.baseline=field(@"",12,NO); self.viewing=field(@"",12,NO);
    self.comparison=[NSScrollView new]; self.comparison.hasVerticalScroller=YES;
    self.comparison.autohidesScrollers=YES;
    self.comparison.documentView=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,350,250)];
    BLWritingView *copy=(BLWritingView *)self.comparison.documentView;
    copy.richText=YES; copy.editable=NO; copy.selectable=YES;
    copy.autoresizingMask=NSViewWidthSizable; copy.textContainer.widthTracksTextView=YES;
    copy.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX); copy.verticallyResizable=YES;
    self.comparison.hidden=self.baseline.hidden=self.viewing.hidden=YES;
    for (NSView *v in @[self.actions,self.query,self.baseline,self.viewing,self.comparison]) [self addSubview:v];
    self.cancelButton = BLActionButton(@"Close",self,@selector(cancel:),NO);
    self.cancelButton.keyEquivalent = @"\e";
    self.restoreButton = BLActionButton(@"Restore version",self,@selector(restoreSelected:),YES);
    self.restoreButton.enabled = NO;
    self.table = [NSTableView new];
    self.table.headerView = nil;
    self.table.rowHeight = 52;
    self.table.style = NSTableViewStylePlain;
    self.table.focusRingType = NSFocusRingTypeNone;
    self.table.backgroundColor = sidebarColor();
    self.table.intercellSpacing = NSZeroSize;
    self.table.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    self.table.autoresizingMask = NSViewWidthSizable;
    [self.table addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"version"]];
    self.table.delegate = self;
    self.table.dataSource = self;
    [self.table setAccessibilityLabel:@"Previous versions"];
    self.listScroll = [NSScrollView new];
    self.listScroll.documentView = self.table;
    self.documentScroll = [NSScrollView new];
    for (NSScrollView *s in @[self.listScroll,self.documentScroll]) {
        s.hasVerticalScroller = YES;
        s.autohidesScrollers = YES;
        s.drawsBackground = NO;
    }
    self.document = [[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,480,300)];
    self.document.richText = YES;
    self.document.editable = NO;
    self.document.selectable = YES;
    self.document.drawsBackground = NO;
    self.document.verticallyResizable = YES;
    self.document.horizontallyResizable = NO;
    self.document.textContainer.widthTracksTextView = YES;
    self.document.autoresizingMask = NSViewWidthSizable;
    self.document.maxSize = NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    self.document.minSize = NSZeroSize;
    self.document.textContainerInset = NSMakeSize(0,8);
    (void)self.document.layoutManager;
    self.documentScroll.documentView = self.document;
    for (NSView *v in @[self.heading,self.title,self.detail,self.message,self.listScroll,self.documentScroll,
                       self.cancelButton,self.restoreButton]) [self addSubview:v];
    return self;
}

- (void)layout {
    [super layout];
    CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    BOOL compact = w < 630;
    CGFloat left = compact ? 18 : 259;
    CGFloat top = compact ? 124 : 72;
    self.heading.frame = NSMakeRect(17,11,w-206,35);
    self.heading.font=[NSFont systemFontOfSize:(w<490 ? 15 : 22)*BLInterfaceScale()];
    self.query.frame=NSMakeRect(w-181,13,164,30);
    self.query.hidden=!self.versions.count;
    self.listScroll.frame = compact ? NSMakeRect(12,55,w-24,56) : NSMakeRect(0,56,236,h-110);
    self.table.tableColumns.firstObject.width = self.listScroll.contentSize.width;
    self.title.frame = NSMakeRect(left,top,w-left-18,32);
    self.detail.frame = NSMakeRect(left,top+32,w-left-18,20);
    self.documentScroll.frame = NSMakeRect(left-4,top,w-left-14,MAX(36,h-top-60));
    if (!self.comparison.hidden) {
        CGFloat available=NSWidth(self.documentScroll.frame),height=NSHeight(self.documentScroll.frame);
        BOOL stack=available<410;
        CGFloat column=stack ? available : floor((available-21)/2);
        CGFloat slot=stack ? (height-5)/2 : height;
        self.baseline.frame=NSMakeRect(left,top,column,19);
        self.comparison.frame=NSMakeRect(left,top+24,column,MAX(10,slot-24));
        CGFloat x=stack ? left : left+column+17, y=stack ? top+slot+5:top;
        self.viewing.frame=NSMakeRect(x,y,column,19);
        self.documentScroll.frame=NSMakeRect(x,y+24,column,MAX(10,slot-24));
    }
    self.actions.frame=NSMakeRect(w-330,h-43,77,32);
    self.actions.hidden=!self.versions.count;
    self.cancelButton.frame = NSMakeRect(w-243,h-43,87,32);
    self.restoreButton.frame = NSMakeRect(w-153,h-43,140,32);
    self.message.frame = NSMakeRect(16,h-36,w-352,20);
    self.message.hidden = w < 630;
}

- (void)drawRect:(NSRect)dirty {
    [pageColor() setFill]; NSRectFill(NSIntersectionRect(self.bounds, dirty));
    [lineColor() setFill];
    NSRectFill(NSMakeRect(0,55,NSWidth(self.bounds),1));
    NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-55,NSWidth(self.bounds),1));
}

- (void)addVersion:(uint64_t)index captured:(uint64_t)captured title:(NSString *)title {
    NSString *date = [self.dateFormatter stringFromDate:[NSDate dateWithTimeIntervalSince1970:captured]];
    [self.versions addObject:@{@"index":@(index),@"date":date,@"title":title.length ? title : @"Untitled document"}];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.matches.count; }

- (NSTableRowView *)tableView:(NSTableView *)table rowViewForRow:(NSInteger)row {
    (void)table; (void)row;
    return [BLRevisionRow new];
}

- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table;
    NSDictionary *version = self.matches[row];
    NSTableCellView *cell = [[NSTableCellView alloc] initWithFrame:NSMakeRect(0,0,column.width,52)];
    NSTextField *date = field(version[@"date"],12,YES);
    NSString *pin=self.milestones[version[@"index"]];
    NSTextField *title = field(pin.length ? [@"◆  " stringByAppendingString:pin] : version[@"title"],12,pin.length>0);
    date.frame = NSMakeRect(12,27,column.width-22,20);
    title.frame = NSMakeRect(12,5,column.width-22,20);
    date.autoresizingMask = title.autoresizingMask = NSViewWidthSizable;
    [cell addSubview:date];
    [cell addSubview:title];
    return cell;
}

- (void)tableViewSelectionDidChange:(NSNotification *)note {
    (void)note;
    self.restoreButton.enabled = NO;
    NSInteger row = self.table.selectedRow;
    self.actions.enabled=row>=0;
    if (row >= 0 && self.preview) {
        self.viewing.stringValue=self.matches[row][@"date"];
        self.preview([self.matches[row][@"index"] unsignedLongLongValue]);
    }
}

- (void)displayTitle:(NSString *)title date:(NSString *)date tags:(NSString *)tags body:(NSString *)body archive:(NSString *)archive {
    (void)title; (void)date; (void)tags;
    self.title.hidden = YES;
    [self discardDeferredPreview];
    BOOL project=self.latexHistory || self.manuscriptHistory;
    self.sourceProject=project ? archive : nil;
    if (project) archive=@"";
    if (archive.length>1000000 || body.length>120000) {
        self.deferredBody=body ?: @"";
        self.deferredArchive=archive;
        self.restoreButton.title=@"Load full preview";
        [self.restoreButton setAccessibilityLabel:self.restoreButton.title];
        self.restoreButton.enabled=YES;
        self.message.stringValue=@"Excerpt only. Load the full preview to restore or compare.";
        NSRange excerpt=[body rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,MIN(body.length,1500))];
        NSString *summary=body.length ? [body substringWithRange:excerpt] : @"This version contains rich content.";
        if (NSMaxRange(excerpt)<body.length) summary=[summary stringByAppendingString:@"…"];
        [self.document loadBody:summary archive:@""];
        self.documentScroll.hidden=NO; self.detail.hidden=YES;
        [self.document scrollPoint:NSZeroPoint];
        return;
    }
    [self loadPreview:body archive:archive];
}
- (void)discardDeferredPreview {
    self.deferredBody=nil; self.deferredArchive=nil; self.sourceProject=nil;
    self.restoreButton.title=@"Restore version";
    [self.restoreButton setAccessibilityLabel:self.restoreButton.title];
    self.message.stringValue=@"Restoring keeps your current draft in history.";
}
- (void)loadPreview:(NSString *)body archive:(NSString *)archive {
    self.restoreButton.enabled = [self.document loadBody:body archive:archive];
    self.detail.hidden = self.restoreButton.enabled;
    self.documentScroll.hidden = !self.restoreButton.enabled;
    self.detail.stringValue = @"This version’s formatting couldn’t be read.";
    [self.document scrollPoint:NSZeroPoint];
    BLReveal(self.documentScroll,0,4);
}

- (void)presentFrom:(NSWindow *)parent {
    NSSize available = parent.contentView.bounds.size;
    NSRect frame = NSMakeRect(0,0,MIN(880,available.width-12),MIN(590,MAX(320,available.height-20)));
    NSPanel *sheet = [[NSPanel alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskTitled
        backing:NSBackingStoreBuffered defer:NO];
    sheet.titleVisibility = NSWindowTitleHidden;
    sheet.titlebarAppearsTransparent = YES;
    sheet.backgroundColor = pageColor();
    sheet.contentView = self;
    self.matches=self.versions.copy;
    [parent beginSheet:sheet completionHandler:nil];
    [self.table reloadData];
    if (self.versions.count) {
        [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    } else {
        self.documentScroll.hidden = YES;
        self.title.stringValue = @"No earlier versions";
        self.detail.stringValue = @"Previous drafts appear here as you edit.";
    }
}

- (void)cancel:(id)sender {
    (void)sender;
    [self discardDeferredPreview];
    [self.window.sheetParent endSheet:self.window];
}

- (void)restoreSelected:(id)sender {
    (void)sender;
    NSInteger row = self.table.selectedRow;
    if (row < 0 || !self.restoreButton.enabled) return;
    if (self.deferredBody) {
        NSString *body=self.deferredBody,*archive=self.deferredArchive;
        NSString *project=self.sourceProject;
        [self discardDeferredPreview]; self.sourceProject=project;
        [self loadPreview:body archive:archive]; return;
    }
    // The same control loads a deferred preview. A double-click on Load
    // must never turn its second mouse-up into an unintended restore.
    NSEvent *event=self.window.currentEvent;
    if (event.type==NSEventTypeLeftMouseUp && event.clickCount>1) return;
    uint64_t index = [self.matches[row][@"index"] unsignedLongLongValue];
    [self cancel:nil];
    if (self.restore) self.restore(index);
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object!=self.query) return;
    [self discardDeferredPreview];
    NSSet *hits=self.query.stringValue.length && self.search ? [NSSet setWithArray:self.search(self.query.stringValue) ?: @[]] : nil;
    self.matches=hits ? [self.versions filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *version, NSDictionary *bindings){
        (void)bindings; return [hits containsObject:version[@"index"]];
    }]] : self.versions;
    [self.table reloadData];
    self.actions.enabled=self.matches.count>0;
    if (!self.matches.count) {
        self.title.stringValue=@"No matching versions"; self.title.hidden=NO; self.detail.hidden=YES;
        self.documentScroll.hidden=YES; self.restoreButton.enabled=NO;
        self.comparison.hidden=self.baseline.hidden=self.viewing.hidden=YES; self.needsLayout=YES;
    } else {
        [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [self tableViewSelectionDidChange:[NSNotification notificationWithName:NSTableViewSelectionDidChangeNotification object:self.table]];
    }
}
- (void)options:(NSButton *)sender {
    NSInteger row=self.table.selectedRow;
    if ((NSUInteger)row>=self.matches.count) return;
    NSNumber *key=self.matches[row][@"index"];
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    NSArray *titles=@[self.comparison.hidden ? @"Compare with another version" : @"End comparison",
                      @"Open as a separate file",self.milestones[key] ? @"Rename milestone…" : @"Pin as milestone…",
                      @"Insert selected text in draft"];
    for (NSUInteger i=0;i<titles.count;i++){
        NSMenuItem *item=[menu addItemWithTitle:titles[i] action:@selector(performOption:) keyEquivalent:@""];
        item.target=self; item.tag=i;
        item.enabled=i==0 ? !self.comparison.hidden || (self.restoreButton.enabled && !self.deferredBody && self.versions.count>1) :
            i==3 ? !self.deferredBody && self.restoreButton.enabled && self.document.selectedRange.length>0 && self.insertSelection!=nil : YES;
    }
    if (self.restoreSource && self.sourceProject.length) {
        NSMenuItem *restore=[menu addItemWithTitle:(self.manuscriptHistory ? @"Recover one scene…" : @"Restore one source file…") action:@selector(performOption:) keyEquivalent:@""];
        restore.target=self; restore.tag=4;
    }
    [BLGlassMenu show:menu below:sender];
}
- (void)performOption:(NSMenuItem *)sender {
    NSInteger row=self.table.selectedRow;
    if ((NSUInteger)row>=self.matches.count) return;
    NSNumber *key=self.matches[row][@"index"];
    if (sender.tag==0) {
        BOOL start=self.comparison.hidden;
        self.comparison.hidden=self.baseline.hidden=self.viewing.hidden=!start;
        if (start) {
            self.baseline.stringValue=self.matches[row][@"date"];
            BLWritingView *left=(BLWritingView *)self.comparison.documentView;
            [left.textStorage setAttributedString:self.document.textStorage];
            [left scrollPoint:NSZeroPoint];
            if (self.matches.count>1)
                [self.table selectRowIndexes:[NSIndexSet indexSetWithIndex:row ? row-1 : 1] byExtendingSelection:NO];
        }
        self.needsLayout=YES;
    } else if (sender.tag==1 && self.makeCopy) {
        [self cancel:nil]; self.makeCopy(key.unsignedLongLongValue);
    } else if (sender.tag==2 && self.nameSnapshot) {
        BLTextPrompt(self.window,@"Name this milestone",@"Named versions stay in history. Clear the name to unpin.",self.milestones[key] ?: @"",^(NSString *value){
            NSString *name=[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (!self.nameSnapshot(key.unsignedLongLongValue,name)) return;
            if (name.length) self.milestones[key]=name; else [self.milestones removeObjectForKey:key];
            [self.table reloadData];
        });
    } else if (sender.tag==3 && self.insertSelection && self.document.selectedRange.length) {
        NSAttributedString *text=[self.document.textStorage attributedSubstringFromRange:self.document.selectedRange];
        [self cancel:nil]; self.insertSelection(text);
    } else if (sender.tag==4 && self.restoreSource && self.sourceProject.length) {
        self.restoreSource(self.sourceProject,self.window,^{ [self cancel:nil]; });
    }
}
@end
#import "picker.inc"
#import "librarygallery.inc"
