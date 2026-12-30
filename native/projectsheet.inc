#import "appearance.h"
#import "glass.h"

void BLReportLine(NSMutableAttributedString *report, NSString *title, NSString *detail, id key) {
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.paragraphSpacingBefore=6; style.paragraphSpacing=3;
    NSMutableParagraphStyle *caption=[NSMutableParagraphStyle new]; caption.lineSpacing=2; caption.paragraphSpacing=6;
    NSMutableDictionary *attrs=[@{NSFontAttributeName:[NSFont systemFontOfSize:14*BLInterfaceScale()],
        NSForegroundColorAttributeName:ink(),NSParagraphStyleAttributeName:style} mutableCopy];
    if (key) attrs[NSLinkAttributeName]=key;
    [report appendAttributedString:[[NSAttributedString alloc] initWithString:[title stringByAppendingString:@"\n"] attributes:attrs]];
    if (detail.length) [report appendAttributedString:[[NSAttributedString alloc] initWithString:[detail stringByAppendingString:@"\n"]
        attributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12*BLInterfaceScale()],NSForegroundColorAttributeName:BLRGB(0x505B6C),NSParagraphStyleAttributeName:caption}]];
}

@interface BLProjectReportText : NSTextView <BLPlainTextMenu>
@end
@implementation BLProjectReportText
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event; return nil; }
@end

@interface BLProjectSheet : NSPanel <NSTextViewDelegate>
@property (strong) NSMutableDictionary *fields;
@property (strong) id result;
@property (strong) NSMutableArray *panes;
@property (copy) void (^choice)(id);
@end
@implementation BLProjectSheet
- (void)finish:(NSButton *)b {
    self.result=b.identifier;
    [self.sheetParent endSheet:self returnCode:NSModalResponseOK];
}
- (BOOL)textView:(NSTextView *)view clickedOnLink:(id)link atIndex:(NSUInteger)i {
    (void)view; (void)i;
    if ([link isKindOfClass:NSURL.class]) return YES;
    self.result=link;
    [self.sheetParent endSheet:self returnCode:NSModalResponseOK];
    return YES;
}
- (void)cancelOperation:(id)sender {
    (void)sender;
    [self.sheetParent endSheet:self returnCode:NSModalResponseCancel];
}
- (void)present:(NSWindow *)window {
    [window beginSheet:self completionHandler:^(NSModalResponse response){
        void (^choice)(id)=self.choice;
        id result=self.result;
        self.choice=nil;
        if (response==NSModalResponseOK && choice) {
            if (window.attachedSheet==self) dispatch_async(dispatch_get_main_queue(),^{ choice(result); });
            else choice(result);
        }
    }];
}
- (void)toggle:(BLHoverButton *)button {
    button.state=!button.state;
    button.image=[NSImage imageWithSystemSymbolName:button.state ? @"checkmark.square.fill" : @"square" accessibilityDescription:nil];
}
- (void)addButtons:(NSString *)primary other:(NSString *)secondary {
    CGFloat x=NSWidth(self.contentView.bounds)-18, y=13;
    NSArray *titles=primary ? (secondary ? @[primary,secondary,@"Cancel"] : @[primary,@"Cancel"]) : @[@"Done"];
    for (NSUInteger i=0;i<titles.count;i++) {
        NSString *title=titles[i]; BOOL cancel=[title isEqual:@"Cancel"];
        NSButton *button=BLActionButton(title,self,cancel ? @selector(cancelOperation:) : @selector(finish:),!i);
        button.identifier=i ? @"alternate" : @"accept";
        CGFloat width=MIN(NSWidth(self.contentView.bounds)-36,
                          MAX(78,ceil([title sizeWithAttributes:@{NSFontAttributeName:button.font}].width)+28));
        if (x-width<18) { x=NSWidth(self.contentView.bounds)-18; y+=40; }
        button.frame=NSMakeRect(x-width,y,width,32);
        if (cancel || !i) button.keyEquivalent=cancel ? @"\e" : @"\r";
        x-=width+8; [self.contentView addSubview:button];
    }
}
@end

static NSTextField *projectLabel(NSView *view,NSString *title,CGFloat size,NSRect frame) {
    NSTextField *v=[NSTextField wrappingLabelWithString:title ?: @""];
    v.font=[NSFont systemFontOfSize:size*BLInterfaceScale()]; v.textColor=size<13 ? muted() : ink();
    v.frame=frame; v.toolTip=title; v.preferredMaxLayoutWidth=NSWidth(frame);
    [view addSubview:v]; return v;
}
static CGFloat projectHeight(NSString *s, CGFloat size, CGFloat width) {
    if (!s.length) return 0;
    NSTextField *label=[NSTextField wrappingLabelWithString:s];
    label.font=[NSFont systemFontOfSize:size*BLInterfaceScale()];
    label.preferredMaxLayoutWidth=MAX(1,width);
    return ceil(label.intrinsicContentSize.height)+2;
}
static CGFloat projectFooter(CGFloat w, NSString *primary, NSString *secondary) {
    NSArray *titles=primary ? (secondary ? @[primary,secondary,@"Cancel"] : @[primary,@"Cancel"]) : @[@"Done"];
    CGFloat room=w-36, height=58;
    for (NSString *title in titles) {
        CGFloat width=MIN(w-36,MAX(78,ceil([title sizeWithAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13*BLInterfaceScale()]}].width)+28));
        if (room<width) { room=w-36; height+=40; }
        room-=width+8;
    }
    return height;
}
static CGFloat projectWidth(NSWindow *parent,CGFloat width) {
    return MAX(280,MIN(width*MAX(1,BLInterfaceScale()),NSWidth(parent.contentView.bounds)-20));
}
static BLProjectSheet *projectSheet(NSWindow *parent,NSString *title,CGFloat width,CGFloat height) {
    CGFloat w=projectWidth(parent,width);
    CGFloat h=MAX(164,MIN(height,NSHeight(parent.contentView.bounds)-48));
    BLProjectSheet *sheet=[[BLProjectSheet alloc] initWithContentRect:NSMakeRect(0,0,w,h)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.titlebarAppearsTransparent=YES; sheet.titleVisibility=NSWindowTitleHidden;
    sheet.backgroundColor=BLRGB(0xF8FAFC); sheet.title=title;
    CGFloat th=MIN(54,projectHeight(title,18,w-40));
    projectLabel(sheet.contentView,title,18,NSMakeRect(20,h-th-6,w-40,th));
    return sheet;
}

void BLProjectReport(NSWindow *window, NSString *title, NSString *subtitle, NSArray<NSAttributedString *> *columns,
                     NSString *primary, NSString *secondary, void (^choice)(id)) {
    if (!window || window.attachedSheet || !columns.count) return;
    CGFloat target=columns.count>1 ? 936 : 580;
    CGFloat w=projectWidth(window,target), footer=projectFooter(w,primary,secondary);
    CGFloat th=MIN(54,projectHeight(title,18,w-40)), sh=projectHeight(subtitle,13,w-40);
    CGFloat header=th+(sh ? sh+6 : 0)+24;
    BOOL stack=w<530 && columns.count>1;
    CGFloat width=stack ? w-32 : (w-24)/columns.count-8;
    CGFloat ideal=74;
    for (NSAttributedString *text in columns) {
        // Measure only as far as needed to decide whether scrolling is necessary.
        NSRect r=[text boundingRectWithSize:NSMakeSize(MAX(1,width-51),650)
            options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading];
        ideal=MAX(ideal,ceil(NSHeight(r))+37);
    }
    CGFloat desired=header+footer+(stack ? (ideal+8)*columns.count-8 : ideal);
    BLProjectSheet *panel=projectSheet(window,title,target,MIN(710,desired));
    CGFloat h=NSHeight(panel.contentView.bounds);
    if (sh) projectLabel(panel.contentView,subtitle,13,NSMakeRect(20,h-th-sh-12,w-40,sh)).textColor=BLRGB(0x505B6C);
    CGFloat height=MAX(30,stack ? (h-header-footer+8)/columns.count-8 : h-header-footer);
    NSInteger i=0;
    for (NSAttributedString *text in columns) {
        NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(16+(stack ? 0 : (width+8)*i),
            footer+(stack ? (height+8)*(columns.count-1-i) : 0),width,height)];
        scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES; scroll.scrollerStyle=NSScrollerStyleOverlay;
        scroll.wantsLayer=YES; scroll.layer.cornerRadius=10; scroll.layer.borderWidth=1; scroll.layer.borderColor=lineColor().CGColor;
        BLProjectReportText *view=[[BLProjectReportText alloc] initWithFrame:NSMakeRect(0,0,width,height)];
        view.minSize=NSMakeSize(0,height); view.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
        view.verticallyResizable=YES; view.horizontallyResizable=NO;
        view.textContainerInset=NSMakeSize(12,10); view.backgroundColor=NSColor.whiteColor;
        view.textContainer.widthTracksTextView=YES;
        view.autoresizingMask=NSViewWidthSizable; view.editable=NO; view.selectable=YES;
        BOOL reading=text.length && [text attribute:@"BLReadingProof" atIndex:0 effectiveRange:NULL]!=nil;
        view.linkTextAttributes=reading ? @{} : @{NSForegroundColorAttributeName:BLAccent()};
        view.delegate=panel;
        [view.textStorage setAttributedString:text];
        [view setAccessibilityLabel:title];
        scroll.documentView=view;
        [panel.contentView addSubview:scroll]; i++;
        [text enumerateAttribute:@"BLReportFocus" inRange:NSMakeRange(0,text.length) options:0
            usingBlock:^(id value, NSRange range, BOOL *stop) {
            if (!value) return;
            *stop=YES;
            dispatch_async(dispatch_get_main_queue(),^{
                if (![value isEqual:@"scroll"]) [view setSelectedRange:range];
                [view scrollRangeToVisible:range];
            });
        }];
    }
    [panel addButtons:primary other:secondary]; panel.choice=choice;
    [panel present:window];
}

void BLProjectForm(NSWindow *window, NSString *title, NSArray<NSArray *> *rows,
                   NSString *action, void (^accept)(NSDictionary *)) {
    if (!window || window.attachedSheet) return;
    CGFloat length=0,w=projectWidth(window,454);
    CGFloat header=MIN(54,projectHeight(title,18,w-40))+24,footer=projectFooter(w,action,nil);
    for (NSArray *row in rows) length+=[row[2] isKindOfClass:NSNumber.class] ?
        MAX(32,projectHeight(row[1],13,w-74)+10) : projectHeight(row[1],13,w-50)+46;
    BLProjectSheet *panel=projectSheet(window,title,454,length+header+footer+4);
    CGFloat h=NSHeight(panel.contentView.bounds);
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(0,footer,w,MAX(35,h-header-footer))];
    scroll.drawsBackground=NO; scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES; scroll.scrollerStyle=NSScrollerStyleOverlay;
    NSView *form=[[NSView alloc] initWithFrame:NSMakeRect(0,0,w,MAX(length,NSHeight(scroll.bounds)))];
    panel.fields=[NSMutableDictionary dictionary];
    CGFloat y=NSHeight(form.bounds)-1;
    for (NSArray *row in rows) {
        NSString *key=row[0], *name=row[1];
        if ([row[2] isKindOfClass:NSNumber.class]) {
            BLHoverButton *b=[BLHoverButton new]; b.target=panel; b.action=@selector(toggle:);
            BLUseInterfaceType(b,13);b.toolTip=name;b.cell.wraps=YES; b.lineBreakMode=NSLineBreakByWordWrapping;
            b.title=name; b.state=![row[2] boolValue]; [panel toggle:b];
            b.imagePosition=NSImageLeft; b.alignment=NSTextAlignmentLeft;
            CGFloat rh=MAX(32,projectHeight(name,13,w-74)+10);
            b.frame=NSMakeRect(15,y-rh+4,w-38,rh-4);
            [form addSubview:b]; panel.fields[key]=b; y-=rh;
            continue;
        }
        CGFloat rh=projectHeight(name,13,w-50);
        projectLabel(form,name,13,NSMakeRect(20,y-rh,w-50,rh));
        NSTextField *f=[NSTextField textFieldWithString:row[2]];
        BLUseInterfaceType(f,13); f.placeholderString=row.count>3 ? row[3] : @"";
        BLStyleInput(f); [f setAccessibilityLabel:name];
        f.frame=NSMakeRect(20,y-rh-35,w-42,32); [form addSubview:f];
        panel.fields[key]=f;
        if (!panel.initialFirstResponder) panel.initialFirstResponder=f;
        y-=rh+46;
    }
    scroll.documentView=form; [panel.contentView addSubview:scroll]; [form scrollPoint:NSMakePoint(0,MAX(0,length-NSHeight(scroll.bounds)))];
    [panel addButtons:action other:nil];
    NSDictionary *fields=panel.fields;
    panel.choice=^(id answer) {
        if (![answer isEqual:@"accept"]) return;
        NSMutableDictionary *values=[NSMutableDictionary dictionary];
        for (NSString *key in fields) {
            id field=fields[key];
            values[key]=[field isKindOfClass:NSButton.class] ? @([(NSButton *)field state]==NSControlStateValueOn)
                : [[field stringValue] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        }
        accept(values);
    };
    [panel present:window];
}
