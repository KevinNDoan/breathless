// Keep the numbered layout options together for keyboard and narrow-window use.
// The quick placements in the menu remain available for a one-step change.
@interface BLNumberOptions : NSView
@property (nonatomic,strong) NSButton *scope,*location,*alignment,*kind,*first,*continuation;
@property (nonatomic,strong) NSTextField *start,*hint;
@property (nonatomic,copy) void (^apply)(BOOL whole,BOOL footer,NSTextAlignment alignment,NSString *style,BOOL first,NSUInteger start);
@end
@implementation BLNumberOptions
- (BOOL)isFlipped { return YES; }
- (NSTextField *)label:(NSString *)title frame:(NSRect)r {
    NSTextField *v=[NSTextField labelWithString:title];
    v.font=[NSFont systemFontOfSize:13*BLInterfaceScale()];
    v.frame=r;
    v.textColor=ink();
    [self addSubview:v];
    return v;
}
- (NSButton *)pick:(NSString *)label choices:(NSArray *)choices index:(NSUInteger)index y:(CGFloat)y {
    [self label:label frame:NSMakeRect(22,y+6,94,20)];
    NSButton *button=BLActionButton(choices[index],self,@selector(choices:),NO);
    button.tag=index;
    button.frame=NSMakeRect(116,y,NSWidth(self.bounds)-138,29);
    button.font=[NSFont systemFontOfSize:13*BLInterfaceScale()];
    button.image=[NSImage imageWithSystemSymbolName:@"chevron.down" accessibilityDescription:nil];
    button.imagePosition=NSImageRight;
    button.cell.representedObject=choices;
    [button setAccessibilityLabel:label];
    [self addSubview:button];
    return button;
}
- (void)choices:(NSButton *)sender {
    NSMenu *menu=[NSMenu new]; menu.autoenablesItems=NO;
    for (NSString *value in sender.cell.representedObject) {
        NSMenuItem *item=[menu addItemWithTitle:value action:@selector(choose:) keyEquivalent:@""];
        item.representedObject=sender;
        item.tag=menu.numberOfItems-1;
        item.state=sender.tag==item.tag;
        item.target=self;
    }
    [BLGlassMenu show:menu below:sender];
}
- (void)choose:(NSMenuItem *)sender {
    NSButton *button=sender.representedObject;
    button.title=sender.title; button.tag=sender.tag;
    [self configureStart:nil];
}
- (NSButton *)check:(NSString *)title y:(CGFloat)y checked:(BOOL)checked {
    NSButton *b=[NSButton checkboxWithTitle:title target:self action:@selector(configureStart:)];
    b.state=checked;
    b.frame=NSMakeRect(22,y,NSWidth(self.bounds)-44,24);
    b.font=[NSFont systemFontOfSize:13*BLInterfaceScale()];
    [self addSubview:b];
    return b;
}
- (void)configureStart:(id)sender {
    (void)sender;
    self.continuation.enabled=self.scope.tag==1;
    self.start.enabled=!self.continuation.enabled || self.continuation.state!=NSControlStateValueOn;
}
- (void)present:(NSWindow *)window section:(NSUInteger)section footer:(BOOL)footer options:(NSDictionary *)settings {
    CGFloat w=MAX(290,MIN(388,NSWidth(window.contentView.bounds)-16));
    BOOL multiple=section>0;
    CGFloat h=multiple ? 378 : 316;
    self.frame=NSMakeRect(0,0,w,h);
    [self label:@"Page numbers" frame:NSMakeRect(22,2,w-44,28)].font=[NSFont systemFontOfSize:19*BLInterfaceScale()];
    CGFloat y=39;
    if (multiple) {
        self.scope=[self pick:@"Apply to" choices:@[@"Whole document",[NSString stringWithFormat:@"Section %lu onward",section+1]]
            index:1 y:y]; y+=37;
    }
    self.location=[self pick:@"Position" choices:@[@"Header",@"Footer"] index:footer y:y]; y+=37;
    self.alignment=[self pick:@"Alignment" choices:@[@"Left",@"Center",@"Right"] index:2 y:y]; y+=37;
    NSUInteger style=[@[@"decimal",@"roman",@"Roman",@"letters"] indexOfObject:settings[@"style"]];
    self.kind=[self pick:@"Format" choices:@[@"1, 2, 3…",@"i, ii, iii…",@"I, II, III…",@"A, B, C…"] index:style==NSNotFound ? 0 : style y:y]; y+=37;
    self.first=[self check:@"Show on first page" y:y checked:![settings[@"skip"] boolValue]]; y+=25;
    if (multiple) { self.continuation=[self check:@"Continue from previous section" y:y checked:!settings[@"start"]]; y+=25; }
    [self label:@"Start at" frame:NSMakeRect(22,y+7,90,20)];
    self.start=[NSTextField textFieldWithString:[settings[@"start"] stringValue] ?: @"1"];
    BLStyleInput(self.start);
    self.start.frame=NSMakeRect(116,y,88,30);
    self.start.font=[NSFont systemFontOfSize:13*BLInterfaceScale()];
    [self.start setAccessibilityLabel:@"Start page numbering at"];
    [self addSubview:self.start];
    [self configureStart:nil];
    self.hint=[self label:@"" frame:NSMakeRect(22,y+34,w-44,19)];
    self.hint.textColor=BLRGB(0xAA403F); self.hint.font=[NSFont systemFontOfSize:12*BLInterfaceScale()];
    NSButton *apply=BLActionButton(@"Apply",self,@selector(save:),YES);
    apply.keyEquivalent=@"\r"; apply.frame=NSMakeRect(w-108,h-51,86,32);
    [self addSubview:apply];
    NSButton *cancel=BLActionButton(@"Cancel",self,@selector(cancel:),NO);
    cancel.keyEquivalent=@"\e"; cancel.frame=NSMakeRect(w-202,h-51,86,32);
    [self addSubview:cancel];
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:self.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.titlebarAppearsTransparent=YES;
    panel.titleVisibility=NSWindowTitleHidden;
    panel.title=@"Page numbers";
    panel.backgroundColor=BLRGB(0xFBFCFE);
    panel.contentView=self;
    [window beginSheet:panel completionHandler:nil];
}
- (void)cancel:(id)sender {
    (void)sender;
    [self.window.sheetParent endSheet:self.window];
}
- (void)save:(id)sender {
    NSScanner *scan=[NSScanner scannerWithString:self.start.stringValue];
    NSInteger n=0;
    if (self.start.enabled && (![scan scanInteger:&n] || !scan.isAtEnd || n<1 || n>999999)) {
        self.hint.stringValue=@"Enter a whole number from 1 to 999999.";
        [self.start selectText:nil];
        return;
    }
    NSTextAlignment alignment=self.alignment.tag==2 ? NSTextAlignmentRight : self.alignment.tag==1 ? NSTextAlignmentCenter : NSTextAlignmentLeft;
    self.apply(!self.scope.tag,self.location.tag==1,alignment,@[@"decimal",@"roman",@"Roman",@"letters"][self.kind.tag],
        self.first.state==NSControlStateValueOn,n);
    [self cancel:sender];
}
@end

static NSAttributedString *removeRunningNumbers(NSAttributedString *text) {
    NSMutableAttributedString *new=text.mutableCopy;
    [text enumerateAttribute:fieldKey inRange:NSMakeRange(0,text.length) options:NSAttributedStringEnumerationReverse
        usingBlock:^(NSString *field,NSRange r,BOOL *stop) {
            (void)stop;
            if (!field.length || [field hasPrefix:@"count."] || [field hasPrefix:@"chapter."]) return;
            if (r.location && ([text.string characterAtIndex:r.location-1]=='\t' ||
                (NSMaxRange(r)==text.length && [text.string characterAtIndex:r.location-1]=='\n'))) { r.location--; r.length++; }
            [new deleteCharactersInRange:r];
        }];
    return new.copy;
}
// A total by itself is easy to mistake for a page number. An explicit
// placement command can correct it without creating two numbers. Preserve
// a total embedded in prose (for example, a custom "X / Y" footer).
static NSRange runningContent(NSAttributedString *text) {
    NSString *trimmed=[text.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    return trimmed.length ? [text.string rangeOfString:trimmed] : NSMakeRange(0,0);
}
static BOOL onlyTotal(NSAttributedString *text) {
    NSRange content=runningContent(text);
    if (!content.length) return NO;
    NSRange run;
    NSString *kind=[text attribute:fieldKey atIndex:content.location effectiveRange:&run];
    return [kind hasPrefix:@"count."] && NSEqualRanges(run,content);
}
static NSAttributedString *numberedLine(NSAttributedString *text, NSTextAlignment alignment,NSDictionary *body) {
    if (onlyTotal(text)) text=nil;
    NSMutableAttributedString *result=text.mutableCopy ?: [[NSMutableAttributedString alloc] initWithString:@""];
    NSMutableDictionary *attrs=body.mutableCopy;
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new]; style.alignment=alignment;
    attrs[NSParagraphStyleAttributeName]=style;
    if (result.length) [result appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attrs]];
    [result appendAttributedString:fieldText(@"1",@"page",attrs)];
    return result.copy;
}
