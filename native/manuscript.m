#import "manuscript.h"
#import "scrivener.h"
#import <AVFoundation/AVFoundation.h>
#import <PDFKit/PDFKit.h>
#import "appearance.h"
#import "binder.h"
#import "backups.h"
#import "planning.h"
#import "inspector.h"
#import "material.h"
#import "publish.h"
#import "counts.h"
#import "dialogs.h"
#import "manuscriptwriter.h"
#import "editor.h"
#import "glass.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

typedef NS_ENUM(NSInteger, BLBookMode) { BLWriting, BLCorkboard, BLOutliner };
static NSString *const separator = @"\n\u2063⁂\u2063\n";

static NSString *trim(NSString *s) {
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSFont *bookFont(void) {
    return [NSFont fontWithName:@"Palatino" size:13] ?: [NSFont systemFontOfSize:13];
}
static NSString *today(void) {
    NSDateFormatter *formatter = [NSDateFormatter new];
    formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    formatter.dateFormat = @"yyyy-MM-dd";
    return [formatter stringFromDate:NSDate.date];
}

@interface BLSceneText : BLWritingView
@property BOOL composing;
@property (nonatomic,copy) BOOL (^sourceDrop)(NSString *,NSUInteger);
@end
@implementation BLSceneText
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    if ([info.draggingPasteboard availableTypeFromArray:@[@"com.breathless.binder-section"]])
        return self.editable && self.sourceDrop && info.draggingPasteboard.pasteboardItems.count==1 ? NSDragOperationCopy : NSDragOperationNone;
    return [super draggingEntered:info];
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
    if ([info.draggingPasteboard availableTypeFromArray:@[@"com.breathless.binder-section"]]) return [self draggingEntered:info];
    return [super draggingUpdated:info];
}
- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)info {
    if ([info.draggingPasteboard availableTypeFromArray:@[@"com.breathless.binder-section"]]) return self.editable && self.sourceDrop && info.draggingPasteboard.pasteboardItems.count==1;
    return [super prepareForDragOperation:info];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    NSString *uid=[info.draggingPasteboard stringForType:@"com.breathless.binder-section"];
    if (!uid) return [super performDragOperation:info];
    if (info.draggingPasteboard.pasteboardItems.count!=1) return NO;
    NSPoint point=[self convertPoint:info.draggingLocation fromView:nil];
    return self.sourceDrop && self.sourceDrop(uid,[self characterIndexForInsertionAtPoint:point]);
}
- (BOOL)supportsPageElements { return NO; }
- (NSSize)paperSize { return self.composing ? NSZeroSize : super.paperSize; }
- (NSDictionary *)bodyAttributes {
    NSMutableDictionary *a = super.bodyAttributes.mutableCopy;
    a[NSFontAttributeName]=bookFont();
    NSMutableParagraphStyle *p=[a[NSParagraphStyleAttributeName] mutableCopy];
    p.lineHeightMultiple=1.22;
    a[NSParagraphStyleAttributeName]=p;
    return a;
}
@end

static BLSceneText *sceneText(void) {
    BLSceneText *v = [[BLSceneText alloc] initWithFrame:NSMakeRect(0,0,600,500)];
    v.entryUndoManager = [NSUndoManager new];
    v.richText = v.importsGraphics = v.allowsUndo = YES;
    v.drawsBackground = v.usesFontPanel = v.usesAdaptiveColorMappingForDarkAppearance = NO;
    v.verticallyResizable = v.horizontallyResizable = YES;
    v.automaticQuoteSubstitutionEnabled = v.automaticDashSubstitutionEnabled = NO;
    v.minSize=NSZeroSize; v.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX);
    v.autoresizingMask=NSViewNotSizable;
    (void)v.layoutManager;
    v.textContainer.lineFragmentPadding = 0;
    [v setAccessibilityLabel:@"Manuscript text"];
    return v;
}

static const CGFloat defaultBinderWidth=232, defaultInspectorWidth=260, defaultReferenceSplit=.54;
@interface BLGrip : NSView
@property (nonatomic,copy) void (^resetSize)(void);
@property (nonatomic,copy) void (^resize)(CGFloat x);
@end
@implementation BLGrip
- (void)mouseDown:(NSEvent *)event {
    if (event.clickCount==2 && self.resetSize) self.resetSize();
}
- (BOOL)accessibilityPerformPress {
    if (!self.resetSize) return NO;
    self.resetSize();
    return YES;
}
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.resizeLeftRightCursor]; }
- (void)mouseDragged:(NSEvent *)event { self.resize([self.superview convertPoint:event.locationInWindow fromView:nil].x); }
- (void)drawRect:(NSRect)rect {
    (void)rect; [lineColor() setFill]; NSRectFill(NSMakeRect(3,0,1,NSHeight(self.bounds)));
}
@end

@interface BLReference : NSView
@property (nonatomic,strong) NSButton *choose,*close;
@property (nonatomic,strong) NSView *preview;
@property (nonatomic,strong) BLPart *part;
@property (nonatomic,strong) NSDictionary *snapshot;
@end
@implementation BLReference
- (BOOL)isFlipped { return YES; }
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds);
    self.choose.frame=NSMakeRect(6,3,MAX(1,w-42),25);
    self.close.frame=NSMakeRect(w-32,3,26,25);
    self.preview.frame=NSMakeRect(1,32,MAX(1,w-1),MAX(1,h-32));
}
- (void)drawRect:(NSRect)dirty {
    [sidebarColor() setFill]; NSRectFill(NSIntersectionRect(self.bounds,dirty));
    [lineColor() setFill]; NSRectFill(NSMakeRect(0,0,1,NSHeight(self.bounds)));
    NSRectFill(NSMakeRect(0,0,NSWidth(self.bounds),1));
}
@end

#import "stanzaboard.inc"
#import "placesmap.inc"
#import "manuscriptresults.inc"

@interface BLManuscriptEditor () <NSTextViewDelegate,NSTextFieldDelegate>
@property BOOL selectionReadable;
@property BOOL verseOn;
@property (nonatomic,strong) AVSpeechSynthesizer *performers;
@property (nonatomic,copy) NSDictionary *annotationOrigin;
@property NSRange annotationMark;
- (void)visitAnnotation:(NSDictionary *)row;
- (void)endAnnotationJump:(BOOL)restore;
- (NSArray<NSValue *> *)ranges;
@property (nonatomic,readwrite,strong) BLBinder *binder;
@property (nonatomic,strong) BLPart *part, *group;
@property (nonatomic,strong) NSArray<BLPart *> *loaded;
@property (nonatomic,strong) BLPlanner *tree,*cards,*outline;
@property (nonatomic,strong) BLInspector *inspector;
@property (nonatomic,strong) BLSceneText *text, *codec;
@property (nonatomic,strong) BLFormatBar *format;
@property (nonatomic,strong) NSScrollView *scroll;
@property (nonatomic,strong) NSView *asset;
@property (nonatomic,strong) NSTextField *search,*name,*editorStatus;
@property (nonatomic,strong) BLManuscriptResults *projectResults;
@property (nonatomic,strong) BLHoverButton *clearProjectFind;
@property (nonatomic,strong) NSButton *binderScope;
@property (nonatomic,copy) NSString *scopedFolder;
@property BOOL findingProjectMatches;
@property (nonatomic,strong) NSMutableDictionary<NSString *,NSDictionary *> *scenePlaces;
@property (nonatomic,strong) NSMutableDictionary<NSString *,BLHoverButton *> *controls;
@property (nonatomic,strong) NSMutableArray<NSString *> *back,*forward;
@property (nonatomic,strong) NSMutableArray<BLReference *> *references;
@property (nonatomic,strong) BLGrip *leftGrip,*rightGrip,*splitGrip;
@property (nonatomic,strong) NSProgressIndicator *progress;
@property (nonatomic,copy) NSString *recovery, *query, *collection;
@property (nonatomic) BOOL loading,dirty,composition,inspectorOff,treeOff,barOff,manualZoom,showTree,showInspector,composedFull;
@property (nonatomic) BLBookMode mode;
@property (nonatomic) CGFloat left,right,split,top,zoom;
@property (nonatomic) NSInteger sessionWords,sessionCharacters;
@property (nonatomic,copy) NSString *planFilter,*boardFilter;
@property (nonatomic,strong) NSMapTable<BLPart *,NSView *> *previewCache;
@property (nonatomic,strong) NSUndoManager *sequenceUndo;
@property (nonatomic,strong) NSCache<NSString *,NSImage *> *thumbnails;
@property (nonatomic,strong) NSProgress *recognition;
@property (nonatomic,strong) NSMutableArray<BLPart *> *recentPreviews;
- (BLPart *)followingScene;
- (NSArray<NSDictionary *> *)nativeAnnotations;
- (void)chooseStoryDate:(BLPart *)part;
- (BOOL)insertSource:(NSString *)uid at:(NSUInteger)offset;
- (BOOL)canNavigate;
- (BOOL)decodeText:(BLPart *)part into:(BLSceneText *)view;
- (void)snapshot:(BLPart *)part;
- (NSArray<NSDictionary *> *)sections;
- (NSMenu *)menu:(NSString *)title;
- (NSMenuItem *)item:(NSMenu *)menu title:(NSString *)title key:(NSString *)key;

- (void)run:(NSString *)key;
- (void)select:(BLPart *)part mode:(BLBookMode)mode record:(BOOL)record;
- (void)showOverview;
- (void)render;
- (void)refreshStatus;
- (NSArray<BLPart *> *)matchingParts;
- (void)updateTree;
- (void)contextAction:(NSMenuItem *)sender;
- (NSMenu *)partCommands:(BLPart *)part;
- (void)notice;
- (void)addReference:(BLPart *)part snapshot:(NSDictionary *)snapshot;
- (void)inspectPart;
@end

@implementation BLManuscriptEditor
#import "manuscriptnavigation.inc"
#import "authoring.inc"
#import "continuity.inc"
#import "production.inc"
#import "verse.inc"
#import "interviews.inc"
#import "evidence.inc"
#import "submissions.inc"
+ (NSString *)starterProject { return BLBinder.starter.encoded; }
+ (NSString *)textForProject:(NSString *)archive { return [BLBinder decode:archive].searchableText; }
- (BOOL)isFlipped { return YES; }

- (BLHoverButton *)button:(NSString *)key symbol:(NSString *)symbol title:(NSString *)title {
    BLHoverButton *b=[BLHoverButton new];
    b.identifier=key; b.target=self; b.action=@selector(pressed:);
    b.toolTip=title;
    [b setAccessibilityLabel:title];
    b.contentTintColor=BLRGB(0x526176);
    b.image = [[NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil]
        imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightRegular]];
    b.imagePosition=NSImageOnly;
    self.controls[key]=b;
    [self addSubview:b];
    return b;
}
- (void)pressed:(NSButton *)sender { [self run:sender.identifier]; }
- (void)contextAction:(NSMenuItem *)sender { [self run:sender.identifier]; }
- (BLGrip *)grip:(void (^)(CGFloat))resize {
    BLGrip *grip=[BLGrip new]; grip.resize=resize;
    grip.toolTip=@"Drag to resize or double-click to reset.";
    [grip setAccessibilityElement:YES];
    [grip setAccessibilityRole:NSAccessibilitySplitterRole];
    [grip setAccessibilityHelp:grip.toolTip];
    [self addSubview:grip]; return grip;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    self.controls=[NSMutableDictionary dictionary];
    self.back=[NSMutableArray array]; self.forward=[NSMutableArray array];
    self.references=[NSMutableArray array];
    self.left=defaultBinderWidth; self.right=defaultInspectorWidth; self.split=defaultReferenceSplit; self.zoom=1.22;
    self.tree=[[BLPlanner alloc] initWithMode:BLTree];
    self.cards=[[BLPlanner alloc] initWithMode:BLCards];
    self.outline=[[BLPlanner alloc] initWithMode:BLTable];
    self.scroll=[NSScrollView new];
    self.scroll.hasVerticalScroller=self.scroll.hasHorizontalScroller=self.scroll.autohidesScrollers=YES;
    self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    self.scroll.drawsBackground=NO;
    self.scroll.minMagnification=0.42; self.scroll.maxMagnification=3;
    self.text=sceneText();
    self.text.continuousSpellCheckingEnabled=YES;
    self.text.usesFindBar=YES;
    self.text.delegate=self;
    __weak BLManuscriptEditor *writer=self;
    [self.text registerForDraggedTypes:[self.text.registeredDraggedTypes arrayByAddingObject:@"com.breathless.binder-section"]];
    self.text.sourceDrop=^BOOL(NSString *uid, NSUInteger offset) {
        return [writer insertSource:uid at:offset];
    };
    self.scroll.documentView=self.text;
    self.format=[[BLFormatBar alloc] initWithEditor:self.text];
    self.format.zoomPercent=100;
    self.codec=sceneText();
    self.inspector=[BLInspector new];
    self.search=[NSTextField textFieldWithString:@""];
    self.search.placeholderString=@"Find in project";
    BLUseInterfaceType(self.search,12);
    [self.search setAccessibilityLabel:@"Find in project"];
    BLStyleInput(self.search); self.search.delegate=self;
    self.projectResults=[BLManuscriptResults new]; self.projectResults.hidden=YES;
    self.projectResults.jump=^(NSInteger row){ [writer openProjectMatch:row]; };
    self.clearProjectFind=[BLHoverButton new]; self.clearProjectFind.bordered=NO;
    self.clearProjectFind.image=[NSImage imageWithSystemSymbolName:@"xmark.circle" accessibilityDescription:nil];
    self.clearProjectFind.toolTip=@"Clear Project Search";
    [self.clearProjectFind setAccessibilityLabel:self.clearProjectFind.toolTip];
    self.clearProjectFind.target=self; self.clearProjectFind.action=@selector(clearProjectSearch:);
    self.binderScope=BLActionButton(@"Show entire Binder",self,@selector(clearBinderScope:),NO);
    self.name=[NSTextField textFieldWithString:@""];
    self.name.bordered=self.name.bezeled=self.name.drawsBackground=NO;
    self.name.usesSingleLineMode=YES;
    BLUseInterfaceType(self.name,13);
    self.name.lineBreakMode=NSLineBreakByTruncatingTail;
    self.name.delegate=self;
    self.name.textColor=ink();
    [self.name setAccessibilityLabel:@"Section name"];
    self.editorStatus=[NSTextField labelWithString:@""];
    BLUseInterfaceType(self.editorStatus,12);
    self.editorStatus.textColor=muted();
    self.editorStatus.lineBreakMode=NSLineBreakByTruncatingTail;
    self.editorStatus.alignment=NSTextAlignmentCenter;
    self.progress=[NSProgressIndicator new];
    self.progress.indeterminate=NO;
    self.progress.controlSize=NSControlSizeSmall;
    self.progress.style=NSProgressIndicatorStyleBar;
    for (NSView *v in @[self.tree,self.cards,self.outline,self.scroll,self.format,self.inspector,self.search,self.name,self.editorStatus,self.progress])
        [self addSubview:v];
    for (NSArray *button in @[
        @[@"binder",@"sidebar.left",@"Toggle Binder"],@[@"plus",@"plus",@"New section or folder"],
        @[@"remove",@"trash",@"Move section to Trash"],@[@"import",@"paperclip",@"Import writing or research"],
        @[@"collections",@"line.3.horizontal.decrease.circle",@"Collections"],
        @[@"edit",@"doc.plaintext",@"Editor · ⌘1"],@[@"cards",@"square.grid.2x2",@"Corkboard · ⌘2"],
        @[@"outline",@"list.bullet.indent",@"Outliner · ⌘3"],@[@"publish",@"square.and.arrow.up",@"Compile manuscript"],
        @[@"snapshot",@"camera",@"Take snapshot"],@[@"focus",@"arrow.up.left.and.arrow.down.right",@"Composition mode"],
        @[@"inspect",@"sidebar.right",@"Toggle Inspector"],@[@"back",@"chevron.left",@"Previous section"],
        @[@"forward",@"chevron.right",@"Next section"],@[@"split",@"rectangle.split.2x1",@"Open alongside"],
        @[@"options",@"ellipsis.circle",@"Section options"],@[@"targets",@"scope",@"Writing targets and history"],
        @[@"expand",@"chevron.down",@"Show Toolbar"],@[@"appearance",@"circle.lefthalf.filled",@"Composition appearance"]])
        [self button:button[0] symbol:button[1] title:button[2]];
    self.controls[@"plus"].contentTintColor=BLRGB(0x278266);
    self.controls[@"cards"].contentTintColor=BLRGB(0xAC6D36);
    self.controls[@"outline"].contentTintColor=BLAccent();
    __weak BLManuscriptEditor *me=self;
    self.format.fileCommands=^NSMenu *{ return me.fileCommands ? me.fileCommands() : nil; };
    self.format.runAction=^(NSString *action){ [me formatAction:action]; };
    self.leftGrip=[self grip:^(CGFloat x) { me.left=MIN(375,MAX(172,x)); me.needsLayout=YES; }];
    self.rightGrip=[self grip:^(CGFloat x) { me.right=MIN(395,MAX(220,NSWidth(me.bounds)-x)); me.needsLayout=YES; }];
    self.splitGrip=[self grip:^(CGFloat x) {
        CGFloat a=NSMinX(me.scroll.frame),b=NSMaxX(me.references.firstObject.frame);
        if (b>a) me.split=MIN(.73,MAX(.27,(x-a)/(b-a)));
        me.needsLayout=YES;
    }];
    self.leftGrip.resetSize=^{ me.left=defaultBinderWidth; me.needsLayout=YES; };
    self.rightGrip.resetSize=^{ me.right=defaultInspectorWidth; me.needsLayout=YES; };
    self.splitGrip.resetSize=^{ me.split=defaultReferenceSplit; me.needsLayout=YES; };
    [self.leftGrip setAccessibilityLabel:@"Binder width"];
    [self.rightGrip setAccessibilityLabel:@"Inspector width"];
    [self.splitGrip setAccessibilityLabel:@"Reference split"];
    for (BLPlanner *plan in @[self.tree,self.cards,self.outline]) {
        BOOL binder=plan==self.tree;
        plan.activate=^(BLPart *part,BOOL open){
            if (binder || open) {
                BLBookMode mode=part.folder && !open ? (me.mode==BLOutliner ? BLOutliner : BLCorkboard) : BLWriting;
                [me select:part mode:mode record:YES];
            } else {
                me.part=part;
                [me.tree select:part];
                [me inspectPart]; [me refreshStatus];
            }
        };
        plan.commands=^NSMenu *(BLPart *part){ return [me partCommands:part ?: me.part]; };
        plan.moved=^(BLPart *part){
            if (me.mode!=BLWriting && part.parent==me.group) {
                me.part=part; [me showOverview]; [me inspectPart];
            } else [me select:part mode:me.mode record:NO];
            [me updateTree]; [me notice];
        };
    }
    self.inspector.changed=^{
        [me.tree refresh:me.part]; [me.cards refresh:me.part]; [me.outline refresh:me.part]; [me notice];
    };
    self.inspector.action=^(NSString *action){ [me run:action]; };
    for (NSView *v in @[self.tree,self.projectResults,self.search,self.clearProjectFind,self.binderScope,self.inspector,self.leftGrip,self.rightGrip])
        [self addSubview:v positioned:NSWindowAbove relativeTo:nil];
    return self;
}

- (void)drawRect:(NSRect)rect {
    [pageColor() setFill]; NSRectFill(NSIntersectionRect(self.bounds,rect));
    [BLRGB(0xF7F8FA) setFill];
    NSRectFill(NSMakeRect(0,0,NSWidth(self.bounds),self.top));
    NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-31,NSWidth(self.bounds),31));
    [lineColor() setFill];
    NSRectFill(NSMakeRect(0,self.top-1,NSWidth(self.bounds),1));
    NSRectFill(NSMakeRect(0,NSHeight(self.bounds)-31,NSWidth(self.bounds),1));
}
- (void)place:(NSString *)key x:(CGFloat)x y:(CGFloat)y {
    NSButton *button=self.controls[key]; button.hidden=NO;
    button.frame=NSMakeRect(round(x),round(y),29,28);
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds);
    if (w<1 || h<1) return;
    for (NSButton *button in self.controls.allValues) button.hidden=YES;
    BOOL compose=self.composition;
    CGFloat bar=compose ? 0 : 41;
    CGFloat x=9;
    if (!compose) {
        NSArray *left=w>=860 ? @[@"binder",@"plus",@"remove",@"import",@"collections"] :
            w>=540 ? @[@"binder",@"plus",@"import",@"collections"] : @[@"binder",@"plus"];
        for (NSString *key in left) { [self place:key x:x y:6]; x+=33; }
        for (NSInteger i=0;i<3;i++) [self place:@[@"edit",@"cards",@"outline"][i] x:w/2-50+i*35 y:6];
        NSArray *right=w>=735 ? @[@"inspect",@"focus",@"snapshot",@"publish"] : w>=470 ? @[@"inspect",@"focus",@"publish"] : @[@"inspect",@"focus"];
        x=w-39;
        for (NSString *key in right) { [self place:key x:x y:6]; x-=34; }
    }
    BOOL refs=self.references.count>0 && !compose && self.mode==BLWriting && w>=480;
    CGFloat l=0,r=0;
    if (!compose) {
        BOOL showTree=!self.treeOff && (self.showTree || w>=(refs ? 930 : 675));
        BOOL showInspect=!self.inspectorOff && (self.showInspector || w>=(refs ? 1190 : 920));
        CGFloat minContent=refs ? 460 : 300;
        if (showTree) l=MIN(self.left,MAX(170,w-minContent));
        if (showInspect) r=MIN(self.right,MAX(212,w-minContent));
        if (w-l-r<minContent && l && r) {
            if (self.showInspector) l=0; else r=0;
        }
    }
    BOOL overlay=w-l-r<(refs ? 452 : 260);
    CGFloat start=overlay ? 0 : l, end=w-(overlay ? 0 : r);
    CGFloat width=end-start;
    CGFloat sub=compose ? 0 : 33;
    BOOL toolbar=!compose && !self.barOff && self.mode==BLWriting && !self.asset && h>=300;
    self.format.hidden=!toolbar;
    if (self.format.collapsed==toolbar) self.format.collapsed=!toolbar;
    self.format.frame=NSMakeRect(start,bar,width,43);
    self.top=bar+(toolbar ? 43 : 0)+sub;
    CGFloat bottom=h-31;
    CGFloat main=refs ? MAX(214,MIN(width-212,round(width*self.split))) : width;
    self.scroll.frame=NSMakeRect(start,self.top,main,MAX(1,bottom-self.top));
    self.scroll.hidden=self.mode!=BLWriting || self.asset!=nil;
    self.asset.frame=self.scroll.frame;
    if (!self.scroll.hidden) {
        self.text.composing=compose || (!self.manualZoom && main<575);
        CGFloat target = self.manualZoom || !self.text.paperSize.width ? self.zoom :
            MIN(self.zoom,self.scroll.contentView.frame.size.width/(self.text.paperSize.width+32));
        if (fabs(self.scroll.magnification-target)>.001) self.scroll.magnification=MAX(.42,target);
        CGFloat percent=round(self.scroll.magnification/1.22*100);
        if (self.format.zoomPercent!=percent) self.format.zoomPercent=percent;
        [self.text fitDocumentToSize:self.scroll.contentView.bounds.size];
        [self.text syncCaret];
    }
    self.cards.frame=self.outline.frame=self.scroll.frame;
    self.cards.hidden=self.mode!=BLCorkboard; self.outline.hidden=self.mode!=BLOutliner;
    NSInteger n=self.references.count;
    CGFloat rh=MAX(1,bottom-self.top)/MAX(1,n);
    for (NSInteger i=0;i<n;i++) {
        BLReference *ref=self.references[i]; ref.hidden=!refs;
        ref.frame=NSMakeRect(start+main,self.top+round(rh*i),width-main,ceil(rh));
    }
    self.splitGrip.hidden=!refs; self.splitGrip.frame=NSMakeRect(start+main-3,self.top,7,MAX(1,bottom-self.top));
    BOOL matches=self.findingProjectMatches && self.query.length && !self.collection && !self.planFilter;
    self.tree.hidden=!l || matches;
    self.projectResults.hidden=!l || !matches;
    self.search.hidden=!l;
    self.clearProjectFind.hidden=!l || !matches;
    BOOL scoped=self.scopedFolder.length && l && !matches && !self.query.length && !self.planFilter;
    self.binderScope.hidden=!scoped;
    self.binderScope.frame=NSMakeRect(11,bar+39,MAX(24,l-22),26);
    self.inspector.hidden=!r;
    self.tree.frame=NSMakeRect(0,bar+(scoped ? 70 : 39),l,MAX(1,h-bar-(scoped ? 70 : 39)));
    self.projectResults.frame=NSMakeRect(0,bar+39,l,MAX(1,h-bar-39));
    self.search.frame=NSMakeRect(11,bar+5,MAX(12,l-(matches ? 42 : 22)),28);
    self.clearProjectFind.frame=NSMakeRect(l-30,bar+7,24,24);
    self.inspector.frame=NSMakeRect(w-r,bar,r,MAX(1,h-bar));
    self.leftGrip.hidden=!l; self.rightGrip.hidden=!r;
    self.leftGrip.frame=NSMakeRect(l-3,bar,7,MAX(1,h-bar));
    self.rightGrip.frame=NSMakeRect(w-r-3,bar,7,MAX(1,h-bar));
    self.name.hidden=compose;
    if (!compose) {
        CGFloat y=self.top-31;
        [self place:@"back" x:start+3 y:y]; [self place:@"forward" x:start+31 y:y];
        [self place:@"options" x:end-36 y:y];
        if (w>=480) [self place:@"split" x:end-68 y:y];
        if (self.barOff && self.mode==BLWriting) [self place:@"expand" x:end-100 y:y];
        self.name.frame=NSMakeRect(start+66,y+5,MAX(16,width-(self.barOff?174:142)),22);
    }
    [self place:@"targets" x:end-37 y:bottom+1];
    if (compose) {
        [self place:@"focus" x:start+7 y:bottom+1];
        [self place:@"appearance" x:start+41 y:bottom+1];
    }
    self.editorStatus.frame=NSMakeRect(start+(compose?78:8),bottom+7,MAX(1,width-(compose?120:50)),18);
    self.editorStatus.hidden=self.hideProgress;
    self.progress.hidden=self.hideProgress || compose || width<420 || self.progress.maxValue<=0;
    self.progress.frame=NSMakeRect(start+12,bottom+9,MIN(90,width*0.18),12);
    if (!self.progress.hidden) self.editorStatus.frame = NSMakeRect(start+105,bottom+7,width-150,18);
    self.needsDisplay=YES;
}


#pragma mark - Storage and editing

- (BOOL)loadProject:(NSString *)archive body:(NSString *)body {
    self.loading=YES;
    self.dirty=NO;
    self.planFilter=self.boardFilter=nil;
    self.cards.dividers=nil; self.cards.cardDensity=0;
    self.sequenceUndo=[NSUndoManager new];
    self.sequenceUndo.groupsByEvent=NO;
    self.thumbnails=[NSCache new]; self.thumbnails.totalCostLimit=12*1024*1024;
    self.previewCache=[NSMapTable strongToStrongObjectsMapTable];
    self.recentPreviews=[NSMutableArray array];
    [self leave];
    self.binder = [BLBinder decode:archive];
    self.recovery = self.binder ? nil : archive ?: @"";
    if (!self.binder) {
        self.binder=BLBinder.starter;
        [self.binder section:self.binder.options[@"active"]].data[@"body"]=body ?: @"";
    }
    self.query=self.search.stringValue=@"";
    [self.back removeAllObjects]; [self.forward removeAllObjects];
    self.scenePlaces=[NSMutableDictionary dictionary];
    self.sessionWords=self.sessionCharacters=0;
    self.zoom=1.22;
    self.showTree=self.showInspector=self.treeOff=self.inspectorOff=self.barOff=self.manualZoom=NO;
    [self loadStoryOptions];
    self.cards.cardLayout=MIN(2,MAX(0,[self.binder.options[@"layout"] integerValue]));
    self.outline.column=self.binder.options[@"column"] ?: @"status";
    self.part=[self.binder section:self.binder.options[@"active"]] ?: self.binder.draft;
    if (self.part.discarded) self.part=self.binder.draft;
    self.group=self.part.folder ? self.part : self.part.parent;
    self.mode=self.part.folder ? BLCorkboard : BLWriting;
    _readOnly=self.recovery!=nil;
    [self updateTree]; [self render];
    self.loading=NO;
    return !self.recovery;
}
- (void)leave {
    [self configureVerse:NO];
    [self.performers stopSpeakingAtBoundary:AVSpeechBoundaryImmediate]; self.performers=nil;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshNativeAnnotations) object:nil];
    [self endAnnotationJump:NO];
    [self.recognition cancel]; self.recognition=nil;
    [self endComposition];
    for (BLReference *ref in self.references) [ref removeFromSuperview];
    [self.references removeAllObjects];
    [self.asset removeFromSuperview]; self.asset=nil;
    self.collection=nil;
    self.search.stringValue=self.query=@"";
    self.findingProjectMatches=NO;
    self.scopedFolder=nil;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshProjectMatches) object:nil];
    self.showInspector=self.showTree=NO;
    [self updateTree];
}
- (void)focusEditor {
    if (self.part.asset && !self.asset) [self render];
    [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.mode == BLWriting && !self.asset ? (NSView *)self.text : self.tree.outline];
}
- (void)setReadOnly:(BOOL)readOnly {
    _readOnly = readOnly || self.recovery!=nil;
    self.tree.readOnly=self.cards.readOnly=self.outline.readOnly=_readOnly;
    self.text.editable=self.selectionReadable && !_readOnly && !self.part.discarded && !self.asset && self.loaded.count>0;
    [self inspectPart];
    [self.format refresh];
}
- (NSString *)searchableText { return self.binder.searchableText; }
- (NSString *)serializedProject {
    if (self.recovery) return self.recovery;
    if (![self commitText]) return nil;
    return self.binder.encoded;
}
- (void)notice {
    [self scheduleProjectMatches];
    if (!self.loading && !self.readOnly && self.changed) self.changed();
    [self refreshStatus];
}
- (BOOL)decodeText:(BLPart *)part into:(BLSceneText *)view {
    @try { return [view loadBody:part.body archive:part.data[@"rtfd"] ?: @""]; }
    @catch (NSException *error) { (void)error; [view loadBody:part.body archive:@""]; return NO; }
}
- (NSArray<NSValue *> *)ranges {
    if (self.loaded.count==1) return @[[NSValue valueWithRange:NSMakeRange(0,self.text.string.length)]];
    NSMutableArray *ranges=[NSMutableArray array];
    NSString *s=self.text.string;
    NSUInteger start=0;
    while (start<=s.length) {
        NSRange match=[s rangeOfString:separator options:0 range:NSMakeRange(start,s.length-start)];
        [ranges addObject:[NSValue valueWithRange:NSMakeRange(start,(match.location==NSNotFound?s.length:match.location)-start)]];
        if (match.location==NSNotFound) break;
        start=NSMaxRange(match);
    }
    return ranges.count==self.loaded.count ? ranges : nil;
}
- (BOOL)commitText {
    if (!self.dirty) return YES;
    NSArray<NSValue *> *ranges=self.ranges;
    if (!ranges) return NO;
    NSMutableArray *archives=[NSMutableArray array];
    for (NSUInteger i=0;i<ranges.count;i++) {
        BLSceneText *v=self.text;
        if (ranges.count>1) {
            v=self.codec;
            // Keep the original section geometry while replacing its edited content.
            if (![self decodeText:self.loaded[i] into:v]) return NO;
            [v.textStorage setAttributedString:[self.text.textStorage attributedSubstringFromRange:ranges[i].rangeValue]];
        }
        NSString *archive=[v encodedDocument:NULL];
        if (!archive) return NO;
        [archives addObject:archive];
    }
    for (NSUInteger i=0;i<ranges.count;i++) {
        BLPart *p=self.loaded[i];
        p.data[@"rtfd"]=archives[i];
        p.data[@"body"]=[self.text.string substringWithRange:ranges[i].rangeValue];
    }
    self.dirty=NO;
    return YES;
}
- (BOOL)canNavigate {
    if ([self commitText]) return YES;
    BLMessage(self.window,@"Couldn’t save this section",@"Your edits are still open. Undo the last change and try again.");
    return NO;
}
- (BOOL)textView:(NSTextView *)v shouldChangeTextInRange:(NSRange)range replacementString:(NSString *)replacement {
    if (v==self.text && !self.loading && self.annotationOrigin) [self endAnnotationJump:NO];
    if (v!=self.text || self.loading || self.loaded.count<=1) return YES;
    if ([replacement containsString:separator]) return NO;
    for (NSValue *value in self.ranges) {
        NSRange section=value.rangeValue;
        if (range.location>=section.location && NSMaxRange(range)<=NSMaxRange(section)) return YES;
    }
    NSBeep(); return NO;
}
- (void)textDidChange:(NSNotification *)n {
    if (n.object!=self.text || self.loading || self.readOnly) return;
    self.dirty=YES;
    NSArray<NSValue *> *ranges=self.ranges;
    if (!ranges) return;
    NSInteger delta=0, chars=0;
    for (NSUInteger i=0;i<ranges.count;i++) {
        BLPart *part=self.loaded[i];
        NSString *s=[self.text.string substringWithRange:ranges[i].rangeValue];
        if ([part.body isEqual:s]) continue;
        delta+=(NSInteger)BLTextCount(s,0)-(NSInteger)BLTextCount(part.body,0);
        chars+=(NSInteger)BLTextCount(s,1)-(NSInteger)BLTextCount(part.body,1);
        part.data[@"body"]=s;
        if (self.tree.showCounts) [self.tree refresh:part];
    }
    if ([self.binder.options[@"scrivPackage"] length]) {
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(refreshNativeAnnotations) object:nil];
        [self performSelector:@selector(refreshNativeAnnotations) withObject:nil afterDelay:.20];
    }
    self.sessionWords+=delta; self.sessionCharacters+=chars;
    if (delta) {
        NSMutableDictionary *history=[self.binder.options[@"history"] mutableCopy] ?: [NSMutableDictionary dictionary];
        NSString *day=today();
        history[day]=@([history[day] integerValue]+delta);
        self.binder.options[@"history"]=history;
    }
    [self.format refresh]; [self notice]; self.needsLayout=YES;
}
- (void)refreshNativeAnnotations {
    if ([self.binder.options[@"scrivPackage"] length]) [self.inspector showAnnotations:self.nativeAnnotations];
}
- (void)textViewDidChangeSelection:(NSNotification *)n {
    if (!self.loading && n.object==self.text) { if (self.searchContextChanged) self.searchContextChanged(NO); [self.format refresh]; [self.text syncCaret]; [self refreshStatus]; }
}
- (BOOL)textView:(NSTextView *)view clickedOnLink:(id)link atIndex:(NSUInteger)index {
    NSString *annotation=[self scrivAnchor:link];
    if (view==self.text && annotation.length) {
        for (NSDictionary *row in self.nativeAnnotations) {
            if (![row[@"anchor"] isEqual:annotation] || !NSLocationInRange(index,[row[@"range"] rangeValue])) continue;
            [self visitAnnotation:row]; break;
        }
        return YES;
    }
    if (view==self.text && [self followResearchLink:link]) return YES;
    return view==self.text && [self.format followDocumentLink:link];
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (self.loading) return;
    if (note.object==self.name && self.name.editable) {
        self.part.data[@"title"]=self.name.stringValue;
        [self.tree refresh:self.part]; [self notice];
    } else if (note.object==self.search) {
        self.collection=self.planFilter=nil;
        self.query=trim(self.search.stringValue);
        self.findingProjectMatches=self.query.length>0;
        [self updateTree];
    }
}
- (void)controlTextDidEndEditing:(NSNotification *)note {
    if (note.object==self.name && self.name.editable && !self.loading && !trim(self.part.title).length) {
        self.name.stringValue=self.part.data[@"title"]=@"Untitled";
        [self.tree refresh:self.part]; [self notice];
    }
}
- (BOOL)control:(NSControl *)field textView:(NSTextView *)editor doCommandBySelector:(SEL)selector {
    (void)editor;
    if (selector==@selector(cancelOperation:) && field==self.search) {
        [self clearProjectSearch:nil]; return YES;
    }
    if (field==self.search && self.findingProjectMatches && (selector==@selector(moveUp:) || selector==@selector(moveDown:))) {
        NSInteger before=self.projectResults.table.selectedRow;
        [self.projectResults choose:MAX(0,before+(selector==@selector(moveDown:) ? 1 : -1))];
        return YES;
    }
    if (selector==@selector(insertNewline:)) {
        if (field==self.search && self.query.length) {
            if (self.findingProjectMatches) {
                [self openProjectMatch:MAX(0,self.projectResults.table.selectedRow)];
                return YES;
            }
            BLPart *found=[self matchingParts].firstObject;
            if (found) {
                [self select:found mode:BLWriting record:YES];
                NSRange match=[self.text.string localizedStandardRangeOfString:self.query];
                if (match.location!=NSNotFound) { self.text.selectedRange=match; [self.text scrollRangeToVisible:match]; }
            }
        }
        [self focusEditor]; return YES;
    }
    return NO;
}

#pragma mark - Navigation
- (NSArray<BLPart *> *)matchingParts {
    if (self.planFilter) return [self filteredParts:self.binder.draft.subtree by:self.planFilter];
    if (!self.collection.length) return [self.binder matches:self.query];
    NSMutableArray *matches=[NSMutableArray array];
    for (BLPart *p in self.binder.all) {
        if (p.discarded) continue;
        for (NSString *name in [p.data[@"collection"] componentsSeparatedByString:@","]) {
            if ([trim(name) caseInsensitiveCompare:self.collection]==NSOrderedSame) {
                [matches addObject:p]; break;
            }
        }
    }
    return matches;
}
- (void)updateTree {
    if (!self.binder) return;
    BOOL filteredSearch=self.query.length>0 && !self.findingProjectMatches;
    BOOL filter=self.planFilter || filteredSearch;
    BLPart *folder=self.scopedFolder.length ? [self.binder section:self.scopedFolder] : nil;
    if (!folder.folder || folder.discarded) { self.scopedFolder=nil; folder=nil; }
    if (folder) self.binderScope.title=[NSString stringWithFormat:@"‹  %@",folder.title];
    [self.tree show:filter ? self.matchingParts : folder ? @[folder] : self.binder.root.children select:self.part flat:filter];
    [self scheduleProjectMatches];
    self.needsLayout=YES;
}
- (void)select:(BLPart *)part mode:(BLBookMode)mode record:(BOOL)record {
    if (part!=self.part && self.verseOn) [self configureVerse:NO];
    if (!part || ![self canNavigate]) return;
    if (record && part!=self.part && self.part) {
        [self.back addObject:self.part.uid]; [self.forward removeAllObjects];
    }
    [self rememberScenePosition];
    BLBookMode previous=self.mode;
    self.mode=mode;
    self.part=part;
    self.binder.options[@"active"]=part.uid;
    self.group=part.folder ? part : part.parent;
    if (NSWidth(self.bounds)<675 && !self.search.hidden) { self.showTree=NO; self.treeOff=YES; }
    [self.tree select:part];
    [self render];
    NSView *page=mode==BLWriting ? (self.asset ?: self.scroll) : mode==BLCorkboard ? self.cards : self.outline;
    BLReveal(page,previous==mode ? 0 : previous<mode ? 8 : -8,previous==mode ? 4 : 0);
}
- (void)refreshReviewPatterns {
    for (BLPlanner *plan in @[self.tree,self.cards,self.outline]) [plan refreshReviewPatterns];
}
- (void)showOverview {
    if (self.mode==BLWriting) return;
    BLPlanner *plan=self.mode==BLCorkboard ? self.cards : self.outline;
    NSArray *items=self.group.children;
    if (plan==self.cards && self.boardFilter) items=[self filteredParts:items by:self.boardFilter];
    [plan show:items select:self.part flat:NO];
}
- (void)inspectPart {
    BOOL locked=self.readOnly || self.part.discarded;
    [self.inspector inspect:self.part readOnly:locked];
    [self.inspector showAnnotations:self.nativeAnnotations];
    self.controls[@"back"].enabled=self.back.count>0;
    self.controls[@"forward"].enabled=self.forward.count>0;
    self.controls[@"remove"].enabled=!locked && !self.part.role;
    self.controls[@"snapshot"].enabled=!locked && !self.part.asset && !self.part.folder;
    self.controls[@"plus"].enabled=self.controls[@"import"].enabled=!self.readOnly;
    self.name.editable=!locked && !self.part.role && self.mode==BLWriting;
    self.name.stringValue=self.mode==BLWriting ? self.part.title : self.group.title;
    self.name.toolTip=self.name.editable ? @"Rename this section" : self.name.stringValue;
    self.controls[@"edit"].emphasized=self.mode==BLWriting;
    self.controls[@"cards"].emphasized=self.mode==BLCorkboard;
    self.controls[@"outline"].emphasized=self.mode==BLOutliner;
}
- (void)render {
    [self endAnnotationJump:NO];
    BOOL before=self.loading;
    self.loading=YES;
    [self.asset removeFromSuperview]; self.asset=nil;
    self.loaded=@[]; self.selectionReadable=NO;
    self.text.editable=NO;
    if (self.mode!=BLWriting) [self showOverview];
    else if (self.part.asset) {
        self.asset=[self cachedPreview:self.part];
        if (self.asset) [self addSubview:self.asset positioned:NSWindowBelow relativeTo:self.tree];
    } else {
        NSArray *nodes=self.part.folder ? self.part.subtree : @[self.part];
        NSMutableArray *parts=[NSMutableArray array];
        for (BLPart *part in nodes) if (!part.asset && (!part.folder || part.body.length)) [parts addObject:part];
        if (!parts.count) [parts addObject:self.part];
        self.loaded=parts;
        BOOL readable=YES;
        for (BLPart *item in parts) if (item.data[@"scrivOpaque"]) readable=NO;
        if (parts.count==1) readable=[self decodeText:parts.firstObject into:self.text] && readable;
        else {
            [self.text loadBody:@"" archive:@""];
            NSMutableAttributedString *whole=[NSMutableAttributedString new];
            NSMutableParagraphStyle *center=[NSMutableParagraphStyle new]; center.alignment=NSTextAlignmentCenter;
            for (BLPart *p in parts) {
                if (p!=parts.firstObject) [whole appendAttributedString:[[NSAttributedString alloc] initWithString:separator
                    attributes:@{NSParagraphStyleAttributeName:center,NSForegroundColorAttributeName:muted(),NSFontAttributeName:bookFont()}]];
                readable=[self decodeText:p into:self.codec] && readable;
                [whole appendAttributedString:self.codec.textStorage];
            }
            [self.text.textStorage setAttributedString:whole];
        }
        self.selectionReadable=readable;
        self.text.editable=readable && !self.readOnly && !self.part.discarded;
        NSDictionary *place=self.scenePlaces[self.part.uid];
        NSRange saved=place ? NSRangeFromString(place[@"range"]) : NSMakeRange([self.part.data[@"position"] unsignedIntegerValue],0);
        NSUInteger at=MIN(self.text.string.length,saved.location);
        self.text.selectedRange=NSMakeRange(at,MIN(saved.length,self.text.string.length-at));
        [self.text.entryUndoManager removeAllActions];
        [self.format refresh];
        [self.text fitDocumentToSize:self.scroll.contentView.bounds.size];
    }
    [self inspectPart]; [self refreshStatus];
    self.loading=before;
    self.needsLayout=YES;
    [self layoutSubtreeIfNeeded];
    if (self.searchContextChanged) self.searchContextChanged(YES);
    if (self.mode==BLWriting && !self.asset) {
        NSString *origin=self.scenePlaces[self.part.uid][@"origin"];
        if (origin) [self.text scrollPoint:NSPointFromString(origin)];
        else [self.text scrollRangeToVisible:self.text.selectedRange];
        [self.text syncCaret];
    }
}
- (void)refreshStatus {
    if (!self.part) return;
    NSInteger unit=[self.part.data[@"targetUnit"] boolValue];
    NSString *label=unit ? @"characters" : @"words";
    NSUInteger count=0;
    if (self.text.selectedRange.length && self.mode==BLWriting && !self.asset) {
        count=BLTextCount([self.text textWithoutListMarkersInRange:self.text.selectedRange],unit);
        label=[label stringByAppendingString:@" selected"];
    } else {
        for (BLPart *p in self.part.subtree) count+=BLTextCount(p.body,unit);
    }
    NSInteger target=[self.part.data[@"target"] integerValue];
    self.progress.maxValue=MAX(0,target);
    self.progress.doubleValue=count;
    NSString *status=target>0 ? [NSString stringWithFormat:@"%lu of %ld %@",(unsigned long)count,(long)target,label] :
        [NSString stringWithFormat:@"%lu %@",(unsigned long)count,label];
    if (self.part.asset) status=@"Research";
    else if (self.part.data[@"scrivOpaque"]) status=@"Open this research item in Scrivener";
    if (self.mode!=BLWriting) status=[NSString stringWithFormat:@"%lu sections    ·    %@",(unsigned long)self.group.children.count,status];
    else if (self.loaded.count>1) status=[NSString stringWithFormat:@"%lu sections    ·    %@",(unsigned long)self.loaded.count,status];
    if (self.part.discarded || self.readOnly) status=[status stringByAppendingString:@"    ·    Read only"];
    else if ([self.binder.options[@"session"] integerValue]>0) {
        BOOL chars=[self.binder.options[@"sessionUnit"] boolValue];
        status=[status stringByAppendingFormat:@"    ·    Session %ld / %@ %@",(long)(chars ? self.sessionCharacters : self.sessionWords),
            self.binder.options[@"session"],chars?@"characters":@"words"];
    }
    self.editorStatus.stringValue=status;
    self.editorStatus.toolTip=status;
}


#pragma mark - Project commands

- (NSMenuItem *)item:(NSMenu *)menu title:(NSString *)title key:(NSString *)key {
    NSMenuItem *item=[menu addItemWithTitle:title action:@selector(contextAction:) keyEquivalent:@""];
    item.identifier=key; item.target=self;
    return item;
}
- (NSMenu *)menu:(NSString *)title {
    NSMenu *menu=[[NSMenu alloc] initWithTitle:title]; menu.autoenablesItems=NO; return menu;
}
- (NSMenu *)newMenu {
    NSMenu *menu=[self menu:@"Add"];
    [self item:menu title:@"New Scene…" key:@"scene"].image=[NSImage imageWithSystemSymbolName:@"doc.badge.plus" accessibilityDescription:nil];
    [self item:menu title:@"New Folder…" key:@"folder"].image=[NSImage imageWithSystemSymbolName:@"folder.badge.plus" accessibilityDescription:nil];
    [menu addItem:NSMenuItem.separatorItem];
    for (BLPart *p in [self.binder group:@"templates"].children) {
        NSMenuItem *template=[self item:menu title:p.title key:[@"template:" stringByAppendingString:p.uid]];
        template.image=[NSImage imageWithSystemSymbolName:p.icon accessibilityDescription:nil];
    }
    [menu addItem:NSMenuItem.separatorItem];
    [self item:menu title:@"Import Files…" key:@"import"];
    return menu;
}
- (NSMenu *)referenceMenu {
    NSMenu *menu=[self menu:@"Open Alongside"];
    for (BLPart *part in self.binder.all) if (!part.folder && !part.discarded && part!=self.part) {
        NSMenuItem *item=[self item:menu title:[NSString stringWithFormat:@"%@  /  %@",part.parent.title,part.title]
            key:[@"reference:" stringByAppendingString:part.uid]];
        item.image=[NSImage imageWithSystemSymbolName:part.icon accessibilityDescription:nil];
    }
    if (self.references.count) [self item:menu title:@"Close All Splits" key:@"unsplit"];
    if (!self.readOnly) [self item:menu title:@"Import Research…" key:@"research"];
    return menu;
}
- (NSMenu *)partCommands:(BLPart *)p {
    NSMenu *m=[self menu:@"Section"];
    if (!p) return m;
    if (p.discarded) {
        [self item:m title:p.role ? @"Empty Trash…" : @"Restore Section" key:p.role ? @"emptyTrash" : @"recover"].enabled=!self.readOnly;
        return m;
    }
    [self item:m title:p.folder ? @"Edit Together" : @"Open in Editor" key:@"edit"];
    if (p.folder) {
        [self item:m title:@"Show on Corkboard" key:@"cards"];
        [self item:m title:@"Show in Outliner" key:@"outline"];
    }
    [self item:m title:@"Open Alongside" key:@"split"].submenu=[self referenceMenu];
    [self addSceneTools:m section:p];
    if (self.readOnly) return m;
    [m addItem:NSMenuItem.separatorItem];
    [self item:m title:@"Add" key:@"plus"].submenu=[self newMenu];
    if (!p.role) {
        [self item:m title:@"Rename…" key:@"rename"];
        [self item:m title:@"Duplicate" key:@"duplicate"];
        [self item:m title:@"Move Up" key:@"up"];
        [self item:m title:@"Move Down" key:@"down"];
        NSMenu *locations=[self menu:@"Move To"];
        for (BLPart *part in self.binder.all) if (part.folder && !part.discarded && p.parent!=part && ![p.subtree containsObject:part])
            [self item:locations title:part.level>1 ?
                [NSString stringWithFormat:@"%@  /  %@",part.parent.title,part.title] : part.title key:[@"move:" stringByAppendingString:part.uid]];
        [self item:m title:@"Move To" key:@"move"].submenu=locations;
        NSMenu *icons=[self menu:@"Icon"];
        NSArray *symbols=@[@"doc.text",@"folder.fill",@"person.fill",@"mappin.and.ellipse",@"flag.fill",@"star.fill",@"book",@"pencil",@"lightbulb",@"film"];
        NSArray *names=@[@"Text",@"Folder",@"Character",@"Place",@"Flag",@"Star",@"Book",@"Pencil",@"Idea",@"Screenplay"];
        for (NSUInteger i=0;i<symbols.count;i++) {
            NSMenuItem *item=[self item:icons title:names[i] key:[@"icon:" stringByAppendingString:symbols[i]]];
            item.image=[NSImage imageWithSystemSymbolName:symbols[i] accessibilityDescription:nil]; item.state=[p.icon isEqual:symbols[i]];
        }
        [self item:m title:@"Change Icon" key:@"icon"].submenu=icons;
        if (!p.asset && !p.folder) {
            [self item:m title:@"Save as Template" key:@"saveTemplate"];
            [self item:m title:@"Take Snapshot" key:@"snapshot"];
            [self item:m title:@"Split at Cursor…" key:@"slice"].enabled=self.mode==BLWriting && self.loaded.count==1;
        }
        [m addItem:NSMenuItem.separatorItem];
        [self item:m title:@"Move to Trash" key:@"remove"];
    }
    return m;
}
- (NSMenu *)collectionMenu {
    NSMenu *m=[self menu:@"Collections"];
    [self item:m title:@"All Sections" key:@"all"];
    [m addItem:NSMenuItem.separatorItem];
    NSMutableOrderedSet *collections=[NSMutableOrderedSet orderedSet];
    for (BLPart *p in self.binder.all)
        for (NSString *name in [p.data[@"collection"] componentsSeparatedByString:@","]) if (trim(name).length) [collections addObject:trim(name)];
    if (!collections.count) [self item:m title:@"Set collections in Metadata" key:@"none"].enabled=NO;
    for (NSString *name in collections) [self item:m title:name key:[@"collection:" stringByAppendingString:name]];
    return m;
}
- (NSMenu *)targetsMenu {
    NSMenu *m=[self menu:@"Writing Targets"];
    for (NSString *type in @[@"project",@"section",@"session"]) {
        NSInteger n=0;
        BLPart *p=[type isEqual:@"project"] ? self.binder.draft : self.part;
        BOOL session=[type isEqual:@"session"];
        NSDictionary *d=session ? self.binder.options : p.data;
        BOOL metric=[d[session ? @"sessionUnit" : @"targetUnit"] boolValue];
        NSInteger goal=[d[session ? @"session" : @"target"] integerValue];
        if (session) n=metric ? self.sessionCharacters : self.sessionWords;
        else for (BLPart *node in p.subtree) n+=BLTextCount(node.body,metric);
        NSString *label = [NSString stringWithFormat:@"%@  ·  %ld%@ %@",type.capitalizedString,(long)n,
            goal>0 ? [NSString stringWithFormat:@" / %ld",(long)goal] : @"",metric ? @"characters":@"words"];
        NSMenu *units=[self menu:type.capitalizedString];
        for (NSString *u in @[@"Words",@"Characters"])
            [self item:units title:[u stringByAppendingString:@"…"] key:[NSString stringWithFormat:@"goal:%@:%@",type,u]].enabled=!self.readOnly;
        [self item:m title:label key:type].submenu=units;
    }
    [m addItem:NSMenuItem.separatorItem];
    [self item:m title:@"Reset Session" key:@"resetSession"];
    NSMenu *history=[self menu:@"Writing History"];
    NSDictionary *days=self.binder.options[@"history"];
    for (NSString *day in [days.allKeys sortedArrayUsingSelector:@selector(compare:)].reverseObjectEnumerator)
        [self item:history title:[NSString stringWithFormat:@"%@    %+.0f words",day,[days[day] doubleValue]] key:@"none"].enabled=NO;
    [self item:m title:@"Writing History" key:@"days"].submenu=history;
    [m itemWithTitle:@"Writing History"].enabled=days.count>0;
    return m;
}
- (NSMenu *)scriptMenu {
    NSMenu *menu=[self menu:@"Screenwriting"];
    NSArray *elements=@[@"Scene Heading",@"Action",@"Character",@"Dialogue",@"Parenthetical",@"Transition"];
    for (NSInteger i=0;i<(NSInteger)elements.count;i++)
        [self item:menu title:elements[i] key:[NSString stringWithFormat:@"script:%ld",(long)i]].enabled=self.text.editable;
    return menu;
}
- (NSMenu *)commandsForName:(NSString *)name {
    if ([name isEqual:@"Project"]) {
        NSMenu *m=[self menu:name];
        [self item:m title:@"Add" key:@"plus"].submenu=self.newMenu;
        [m itemWithTitle:@"Add"].enabled=!self.readOnly;
        [self item:m title:@"Section" key:@"section"].submenu=[self partCommands:self.part];
        [self item:m title:@"Collections" key:@"collections"].submenu=self.collectionMenu;
        [self item:m title:@"Writing Targets" key:@"targets"].submenu=self.targetsMenu;
        [self item:m title:@"Screenwriting" key:@"script"].submenu=self.scriptMenu;
        [self item:m title:@"Story Tools" key:@"story"].submenu=self.storyCommands;
        [self addContinuity:m];
        [self addProduction:m];
        [self addVerse:m];
        [self addResearchWork:m];
        [self item:m title:@"Research Tools" key:@"sources"].submenu=self.sourceCommands;
        [self item:m title:@"Review Scene Notes…" key:@"sceneNotes"];
        [m addItem:NSMenuItem.separatorItem];
        [self item:m title:@"Compile" key:@"publish"].submenu=self.compileMenu;
        [self item:m title:@"Back Up Manuscript…" key:@"backup"];
        [self item:m title:@"Back Up on Close" key:@"automaticBackup"].state=[self.binder.options[@"autoBackup"] boolValue];
        [m itemWithTitle:@"Back Up on Close"].enabled=!self.readOnly;
        return m;
    }
    if ([name isEqual:@"View"]) {
        NSMenu *m=[self menu:name];
        NSInteger i=0;
        for (NSString *key in @[@"edit",@"cards",@"outline"]) {
            NSMenuItem *item=[self item:m title:@[@"Editor",@"Corkboard",@"Outliner"][i] key:key];
            item.state=self.mode==i;
            item.keyEquivalent=@(++i).stringValue;
        }
        [m addItem:NSMenuItem.separatorItem];
        [self item:m title:@"Show Binder" key:@"binder"].state=!self.search.hidden;
        NSMenuItem *reveal=[self item:m title:@"Reveal Section in Binder" key:@"revealSection"];
        reveal.keyEquivalent=@"b"; reveal.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption;
        if (self.scopedFolder) [self item:m title:@"Show Entire Binder" key:@"clearBinderScope"];
        BLPart *focusFolder=self.part.folder ? self.part : self.part.parent;
        if (focusFolder.parent && !focusFolder.discarded && ![focusFolder.uid isEqual:self.scopedFolder])
            [self item:m title:@"Focus Binder on This Folder" key:@"focusBinderScope"];
        [self item:m title:@"Show Inspector" key:@"inspect"].state=!self.inspector.hidden;
        [self item:m title:@"Binder Display" key:@"display"].submenu=self.binderDisplay;
        if (self.annotationOrigin) [self tool:m name:@"Return to Writing Position" code:@"returnAnnotation"];
        [self tool:m name:@"Pane Sizes…" code:@"paneSize"];
        NSMenuItem *reset=[self item:m title:@"Reset Pane Sizes" key:@"resetPanes"];
        reset.keyEquivalent=@"0";
        reset.keyEquivalentModifierMask=NSEventModifierFlagOption|NSEventModifierFlagCommand;
        [self item:m title:@"Show Toolbar" key:@"expand"].state=!self.barOff;
        [self item:m title:@"Open Alongside" key:@"split"].submenu=self.referenceMenu;
        [self item:m title:@"Composition Mode" key:@"focus"].state=self.composition;
        NSMenu *layout=[self menu:@"Corkboard Layout"];
        for (NSString *key in @[@"Grid",@"Freeform",@"Group by Label"]) {
            NSInteger idx=layout.numberOfItems;
            [self item:layout title:key key:[NSString stringWithFormat:@"layout:%ld",(long)idx]].state=self.cards.cardLayout==idx;
        }
        [self addBoardCommands:layout];
        [self item:m title:@"Corkboard Layout" key:@"layout"].submenu=layout;
        NSMenu *column=[self menu:@"Outliner Column"];
        for (NSString *key in @[@"status",@"label",@"keywords",@"collection",@"metadata"])
            [self item:column title:key.capitalizedString key:[@"column:" stringByAppendingString:key]].state=[self.outline.column isEqual:key];
        [self item:m title:@"Outliner Column" key:@"column"].submenu=column;
        NSMenu *doc=[self.format documentMenuNamed:@"View"];
        for (NSString *key in @[@"paper",@"zoom",@"ruler",@"invisibles",@"comments",@"fullscreen"]) {
            for (NSMenuItem *item in doc.itemArray) if ([item.identifier isEqual:key]) {
                [doc removeItem:item]; [m addItem:item]; break;
            }
        }
        return m;
    }
    NSMenu *m=[self.format documentMenuNamed:name];
    if ([name isEqual:@"Edit"]) {
        [m addItem:NSMenuItem.separatorItem];
        NSMenuItem *find=[self item:m title:@"Find in Project" key:@"findProject"];
        find.keyEquivalent=@"f"; find.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagShift;
        if (self.findingProjectMatches && self.projectResults.rows.count) {
            for (NSUInteger i=0;i<2;i++) {
                NSMenuItem *step=[self item:m title:i ? @"Previous Project Match" : @"Next Project Match" key:i ? @"previousProjectMatch" : @"nextProjectMatch"];
                step.keyEquivalent=@"g"; step.keyEquivalentModifierMask=NSEventModifierFlagCommand|NSEventModifierFlagOption|(i ? NSEventModifierFlagShift : 0);
            }
        }
    }
    return m;
}
- (void)popup:(NSMenu *)menu from:(NSString *)key {
    NSButton *anchor=self.controls[key];
    if (!anchor || anchor.hidden) anchor=self.controls[@"options"];
    [BLGlassMenu show:menu below:anchor];
}


#pragma mark - Structure and revisions

- (void)addPart:(BLPart *)part parent:(BLPart *)parent {
    if (!parent || parent.discarded || ![self canNavigate]) return;
    if (parent.level>=32) { BLMessage(self.window,@"Folder too deep",@"Choose a higher-level folder."); return; }
    [parent append:part];
    [self updateTree];
    [self select:part mode:part.folder ? BLCorkboard : BLWriting record:YES];
    [self notice]; [self focusEditor];
}
- (BOOL)recoverHistoricalScene:(BLPart *)old {
    if (!old || old.folder || old.asset || self.readOnly || self.recovery || !self.binder.draft ||
        ![self decodeText:old into:self.codec]) return NO;
    // A new scene must never inherit a Scrivener mapping or an existing binder ID.
    BLPart *copy=[BLPart named:[old.title stringByAppendingString:@" (recovered)"] folder:NO];
    for (NSString *key in @[@"body",@"rtfd",@"synopsis",@"notes",@"footnotes",@"status",
                            @"label",@"keywords",@"metadata",@"target",@"icon"])
        if (old.data[key]) copy.data[key]=[old.data[key] copy];
    [self addPart:copy parent:self.binder.draft];
    return copy.parent!=nil;
}
- (void)chooseSceneFromHistory:(NSString *)archive panel:(NSWindow *)panel done:(dispatch_block_t)done {
    BLBinder *project=[BLBinder decode:archive];
    NSMutableArray *scenes=[NSMutableArray array], *rows=[NSMutableArray array];
    for (BLPart *p in project.draft.subtree) {
        if (p.folder || p.asset) continue;
        [scenes addObject:p];
        NSRange preview=[p.body rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,MIN(125,p.body.length))];
        [rows addObject:@[p.title, [NSString stringWithFormat:@"%@ · %@",p.parent.title,[p.body substringWithRange:preview]]]];
    }
    if (!rows.count) { BLMessage(panel,@"No scenes to recover",@"This revision has no readable draft scenes."); return; }
    BLReviewRows(panel,@"Recover a scene",@"Add a copy at the end of the draft. Your current scenes stay intact.",
                 rows,@"Create copy",NO,^(NSIndexSet *picked){
        if (picked.firstIndex>=scenes.count) return;
        if ([self recoverHistoricalScene:scenes[picked.firstIndex]]) done();
        else BLMessage(panel,@"Couldn’t recover this scene",@"Check that the draft is writable and the scene’s rich text is readable.");
    });
}
- (void)create:(NSString *)key {
    BLPart *parent=self.part.folder ? self.part : self.part.parent;
    if (parent.discarded || parent==self.binder.root) parent=self.binder.draft;
    BLPart *template=[key hasPrefix:@"template:"] ? [self.binder section:[key substringFromIndex:9]] : nil;
    if (template && [template.icon isEqual:@"person"]) parent=[self.binder group:@"characters"];
    if (template && [template.icon isEqual:@"mappin.and.ellipse"]) parent=[self.binder group:@"places"];
    BOOL folder=[key isEqual:@"folder"];
    NSString *type=folder ? @"Folder" : @"Scene";
    NSString *name=template.title ?: [NSString stringWithFormat:@"%@ %lu",type,(unsigned long)parent.children.count+1];
    BLTextPromptWithAction(self.window,template ? @"New from Template" : [@"New " stringByAppendingString:type],
        [NSString stringWithFormat:@"Add to %@",parent.title],name,@"Add",^(NSString *s) {
        BLPart *part=template.copySection ?: [BLPart named:name folder:folder];
        part.data[@"title"]=trim(s).length ? trim(s) : name;
        [self addPart:part parent:parent];
    });
}
- (void)movePart:(NSString *)key {
    BLPart *p=self.part,*parent=p.parent;
    if (p.role || !parent || ![self canNavigate]) return;
    NSInteger idx=[parent.children indexOfObjectIdenticalTo:p],dest=-1;
    BLPart *target=parent;
    if ([key isEqual:@"remove"]) {
        p.data[@"previous"]=parent.uid;
        target=self.binder.trash;
    } else if ([key isEqual:@"recover"]) {
        target=[self.binder section:p.data[@"previous"]];
        if (!target || target.discarded) target=self.binder.draft;
    } else if ([key hasPrefix:@"move:"]) target=[self.binder section:[key substringFromIndex:5]];
    else dest=[key isEqual:@"up"] ? MAX(0,idx-1) : idx+2;
    if (![p moveTo:target at:dest]) return;
    if ([key isEqual:@"remove"]) p=parent.children.count ? parent.children[MIN((NSUInteger)idx,parent.children.count-1)] : parent;
    [self select:p mode:p.folder ? BLCorkboard : BLWriting record:NO]; [self updateTree]; [self notice];
}
- (void)splitScene {
    if (self.loaded.count!=1 || self.part.folder || ![self canNavigate]) return;
    BLPart *current=self.part;
    NSUInteger index=self.text.selectedRange.location;
    NSAttributedString *before=[self.text.textStorage attributedSubstringFromRange:NSMakeRange(0,index)];
    NSAttributedString *after=[self.text.textStorage attributedSubstringFromRange:NSMakeRange(index,self.text.string.length-index)];
    if ([self.binder.options[@"scrivPackage"] length]) {
        NSAttributedString *preview=BLScrivenerLinkPreview(self.binder,current,nil,index,NO);
        if (!preview) { BLMessage(self.window,@"Couldn’t inspect original links",@"Check that the original Scrivener snapshot is readable."); return; }
        BLProjectReport(self.window,@"Review split and links",@"Check which links follow the text before creating the second scene.",@[preview],@"Continue…",nil,^(id choice){
            if ([choice isEqual:@"accept"] && self.part==current && self.text.selectedRange.location==index)
                [self confirmSplit:current before:before after:after];
        }); return;
    }
    [self confirmSplit:current before:before after:after];
}
- (void)confirmSplit:(BLPart *)current before:(NSAttributedString *)before after:(NSAttributedString *)after {
    BLTextPromptWithAction(self.window,@"Split at Cursor",@"Text after the cursor will move to a new scene.",@"Untitled Scene",@"Split",^(NSString *name){
        BLPart *next=[BLPart named:trim(name).length ? trim(name) : @"Untitled Scene" folder:NO];
        if (![self decodeText:current into:self.codec]) return;
        [self.codec.textStorage setAttributedString:after];
        NSString *second=[self.codec encodedDocument:NULL];
        [self.codec.textStorage setAttributedString:before];
        NSString *first=[self.codec encodedDocument:NULL];
        if (!first || !second) { BLMessage(self.window,@"Couldn’t split the scene",@"The original is unchanged."); return; }
        [self snapshot:current];
        current.data[@"rtfd"]=first; current.data[@"body"]=before.string;
        next.data[@"rtfd"]=second; next.data[@"body"]=after.string;
        [next moveTo:current.parent at:[current.parent.children indexOfObjectIdenticalTo:current]+1];
        [self select:next mode:BLWriting record:YES]; [self updateTree]; [self notice];
    });
}
- (void)snapshot:(BLPart *)p {
    NSMutableArray *snaps=[p.data[@"snapshots"] mutableCopy] ?: [NSMutableArray array];
    NSString *date=[NSDateFormatter localizedStringFromDate:NSDate.date dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterMediumStyle];
    [snaps insertObject:@{@"title":date,@"body":p.body,@"rtfd":p.data[@"rtfd"] ?: @"",
        @"capturedAt":@(NSDate.date.timeIntervalSince1970).stringValue} atIndex:0];
    p.data[@"snapshots"]=snaps;
}
- (void)restoreSnapshot {
    NSDictionary *snap=self.inspector.selectedSnapshot;
    BLPart *p=self.part;
    if (!snap || ![self canNavigate]) return;
    BLChoice(self.window,@"Restore Snapshot?",@"Your current scene will also be kept as a snapshot.",@"Restore",@"Compare",^(BOOL primary){
        if (!primary) { [self addReference:p snapshot:snap]; return; }
        [self snapshot:p];
        p.data[@"rtfd"]=snap[@"rtfd"]; p.data[@"body"]=snap[@"body"];
        [self render]; [self notice];
    });
}
- (void)setGoal:(NSString *)key {
    NSArray *keys=[key componentsSeparatedByString:@":"];
    NSString *type=keys[1]; BOOL session=[type isEqual:@"session"];
    BLPart *p=[type isEqual:@"project"] ? self.binder.draft : self.part;
    NSMutableDictionary *options=session ? self.binder.options : p.data;
    NSString *goal=session ? @"session" : @"target";
    NSString *title=[NSString stringWithFormat:@"%@ Target · %@",type.capitalizedString,keys.lastObject];
    BLTextPromptWithAction(self.window,title,@"Enter a whole number or 0 to clear the target.",[options[goal] stringValue] ?: @"",@"Set Target",^(NSString *value) {
        NSScanner *scan=[NSScanner scannerWithString:trim(value)];
        NSInteger n;
        if (![scan scanInteger:&n] || !scan.atEnd || n<0) { BLMessage(self.window,@"Invalid Target",@"Use a positive whole number or zero."); return; }
        options[goal]=@(n);
        options[session ? @"sessionUnit" : @"targetUnit"]=@([keys.lastObject isEqual:@"Characters"]);
        [self notice]; self.needsLayout=YES;
    });
}
- (void)script:(NSInteger)element {
    if (self.mode!=BLWriting || !self.text.editable) return;
    NSRange range=[self.text.string paragraphRangeForRange:self.text.selectedRange];
    NSMutableParagraphStyle *style=[NSMutableParagraphStyle new];
    style.headIndent=style.firstLineHeadIndent=((CGFloat[]){0,0,135,76,106,0})[element];
    style.tailIndent=((CGFloat[]){0,0,-44,-80,-107,0})[element];
    style.paragraphSpacingBefore=element==3 || element==4 ? 0 : 12;
    if (element==5) style.alignment=NSTextAlignmentRight;
    NSDictionary *attrs=@{NSParagraphStyleAttributeName:style,NSFontAttributeName:[NSFont fontWithName:@"Courier" size:12] ?: bookFont()};
    if (range.length && [self.text shouldChangeTextInRange:range replacementString:nil]) {
        [self.text.textStorage addAttributes:attrs range:range]; [self.text didChangeText];
    }
    self.text.typingAttributes=attrs;
    [self focusEditor];
}
- (void)run:(NSString *)key {
    if (!self.part) return;
    if ([key isEqual:@"resetPanes"]) {
        self.leftGrip.resetSize(); self.rightGrip.resetSize(); self.splitGrip.resetSize();
        return;
    }
    if ([key isEqual:@"readerEdition"]) { [self readingEdition]; return; }
    if ([key isEqual:@"submissionPackage"]) { [self submissionForm:nil]; return; }
    if ([key isEqual:@"sceneNotes"]) { [self showSceneNotes]; return; }
    if ([key isEqual:@"revealSection"]) { [self revealSectionInBinder]; return; }
    if ([key isEqual:@"focusBinderScope"]) { [self focusBinderScope]; return; }
    if ([key isEqual:@"clearBinderScope"]) { [self clearBinderScope:nil]; return; }
    if ([key isEqual:@"nextProjectMatch"] || [key isEqual:@"previousProjectMatch"]) {
        [self advanceProjectMatch:[key isEqual:@"previousProjectMatch"]];return;
    }
    if ([key hasPrefix:@"source:"]) { [self evidenceCommand:[key substringFromIndex:7]]; return; }
    if ([key hasPrefix:@"cue:"]) { [self interviewCommand:[key substringFromIndex:4]]; return; }
    if ([key hasPrefix:@"poem:"]) { [self verseCommand:[key substringFromIndex:5]]; return; }
    if ([key hasPrefix:@"film:"]) { [self productionCommand:[key substringFromIndex:5]]; return; }
    if ([key hasPrefix:@"arc:"]) { [self narrativeCommand:[key substringFromIndex:4] options:nil]; return; }
    if ([key hasPrefix:@"author:"]) { [self authorAction:[key substringFromIndex:7]]; return; }
    if ([key isEqual:@"binder"] || [key isEqual:@"findProject"]) {
        self.showTree=self.search.hidden || [key isEqual:@"findProject"]; self.treeOff=!self.showTree;
        if (self.showTree) self.showInspector=NO;
        self.needsLayout=YES; [self layoutSubtreeIfNeeded];
        if (self.showTree) BLReveal(self.projectResults.hidden ? (NSView *)self.tree : self.projectResults,-9,0);
        if ([key isEqual:@"findProject"]) [self.search selectText:nil];
    } else if ([key isEqual:@"inspect"]) {
        self.showInspector=self.inspector.hidden; self.inspectorOff=!self.showInspector;
        if (self.showInspector) self.showTree=NO;
        self.needsLayout=YES;
        [self layoutSubtreeIfNeeded];
        if (self.showInspector) BLReveal(self.inspector,9,0);
    } else if ([key isEqual:@"edit"] || [key isEqual:@"cards"] || [key isEqual:@"outline"]) {
        BLBookMode mode=[key isEqual:@"edit"] ? BLWriting : [key isEqual:@"cards"] ? BLCorkboard : BLOutliner;
        [self select:self.part mode:mode record:NO];
        if (mode==BLWriting) [self focusEditor];
    } else if ([key isEqual:@"expand"]) { self.barOff=!self.barOff; self.needsLayout=YES; }
    else if ([key isEqual:@"options"]) [self popup:[self partCommands:self.part] from:key];
    else if ([key isEqual:@"split"]) [self popup:self.referenceMenu from:key];
    else if ([key isEqual:@"publish"]) [self popup:self.compileMenu from:key];
    else if ([key isEqual:@"collections"]) [self popup:self.collectionMenu from:key];
    else if ([key isEqual:@"targets"]) [self popup:self.targetsMenu from:key];
    else if ([key isEqual:@"focus"]) [self toggleComposition];
    else if ([key isEqual:@"appearance"]) {
        NSMenu *m=[self menu:@"Composition"];
        for (NSString *name in @[@"Paper",@"Mist",@"Sand"]) [self item:m title:name key:[@"theme:" stringByAppendingString:name]];
        [self popup:m from:key];
    } else if ([key hasPrefix:@"theme:"]) {
        self.binder.options[@"theme"]=[key substringFromIndex:6]; [self applyTheme]; [self notice];
    } else if ([key isEqual:@"back"] || [key isEqual:@"forward"]) {
        BOOL back=[key isEqual:@"back"];
        NSMutableArray *stack=back ? self.back : self.forward;
        while (stack.count) {
            BLPart *target=[self.binder section:stack.lastObject]; [stack removeLastObject];
            if (target) {
                [(back?self.forward:self.back) addObject:self.part.uid];
                [self select:target mode:target.folder ? BLCorkboard : BLWriting record:NO]; break;
            }
        }
    } else if ([key hasPrefix:@"layout:"]) {
        self.cards.cardLayout=[key substringFromIndex:7].integerValue;
        self.binder.options[@"layout"]=@(self.cards.cardLayout);
        [self select:self.part mode:BLCorkboard record:NO]; [self notice];
    } else if ([key hasPrefix:@"column:"]) {
        self.outline.column=self.binder.options[@"column"]=[key substringFromIndex:7];
        self.outline.needsDisplay=YES;
        [self select:self.part mode:BLOutliner record:NO]; [self notice];
    } else if ([key hasPrefix:@"reference:"]) {
        BLPart *part=[self.binder section:[key substringFromIndex:10]];
        if (part) [self addReference:part snapshot:nil];
    } else if ([key isEqual:@"unsplit"]) {
        for (BLReference *ref in self.references) [ref removeFromSuperview];
        [self.references removeAllObjects]; self.needsLayout=YES;
    } else if ([key isEqual:@"compare"]) {
        if (self.inspector.selectedSnapshot) [self addReference:self.part snapshot:self.inspector.selectedSnapshot];
    } else if ([key isEqual:@"backup"]) [self backup:nil];
    else if ([key isEqual:@"resetSession"]) {
        self.sessionWords=self.sessionCharacters=0; [self refreshStatus];
    } else if ([key isEqual:@"all"] || [key hasPrefix:@"collection:"]) {
        [self run:@"findProject"];
        self.planFilter=nil;
        self.collection=[key hasPrefix:@"collection:"] ? [key substringFromIndex:11] : nil;
        self.findingProjectMatches=NO;
        self.query=self.search.stringValue=self.collection ?: @"";
        [self updateTree];
    } else if (self.readOnly) return;
    else if ([key isEqual:@"automaticBackup"]) {
        self.binder.options[@"autoBackup"]=@(![self.binder.options[@"autoBackup"] boolValue]); [self notice];
    } else if ([key isEqual:@"plus"]) [self popup:self.newMenu from:key];
    else if ([key isEqual:@"import"] || [key isEqual:@"research"]) [self importMaterial:key];
    else if ([key isEqual:@"scene"] || [key isEqual:@"folder"] || [key hasPrefix:@"template:"]) [self create:key];
    else if ([key isEqual:@"recover"] || [key isEqual:@"remove"] || [key isEqual:@"up"] || [key isEqual:@"down"] || [key hasPrefix:@"move:"]) [self movePart:key];
    else if ([key isEqual:@"emptyTrash"]) {
        BLConfirmDeletion(self.window,@"Empty Manuscript Trash?",@"This removes the sections and snapshots inside the manuscript’s Trash.",@"Empty Trash",^{
            [self.binder.trash.children removeAllObjects]; [self updateTree]; [self render]; [self notice];
        });
    } else if ([key hasPrefix:@"goal:"]) [self setGoal:key];
    else if ([key hasPrefix:@"script:"]) [self script:[key substringFromIndex:7].integerValue];
    else if (self.part.discarded) return;
    else if ([key isEqual:@"snapshot"] && !self.part.folder && !self.part.asset && [self canNavigate]) {
        [self snapshot:self.part]; [self inspectPart]; [self notice];
        self.editorStatus.stringValue=@"Snapshot saved";
    } else if ([key isEqual:@"restore"]) [self restoreSnapshot];
    else if ([key isEqual:@"rename"]) {
        BLTextPrompt(self.window,@"Rename Section",@"",self.part.title,^(NSString *s) {
            if (!trim(s).length) return;
            self.part.data[@"title"]=trim(s); [self updateTree]; [self inspectPart]; [self showOverview]; [self notice];
        });
    } else if ([key hasPrefix:@"icon:"]) {
        self.part.data[@"icon"]=[key substringFromIndex:5]; [self updateTree]; [self showOverview]; [self notice];
    } else if ([key isEqual:@"slice"]) [self splitScene];
    else if (([key isEqual:@"duplicate"] || [key isEqual:@"saveTemplate"]) && [self canNavigate]) {
        BLPart *copy=self.part.copySection;
        BOOL template=[key isEqual:@"saveTemplate"];
        if (!template) copy.data[@"title"]=[copy.title stringByAppendingString:@" copy"];
        [self addPart:copy parent:template ? [self.binder group:@"templates"] : self.part.parent];
    }
}


#pragma mark - Research, side-by-side view, compare and compile

- (void)importMaterial:(id)sender {
    if (self.readOnly || self.window.attachedSheet) return;
    NSOpenPanel *panel=NSOpenPanel.openPanel;
    panel.allowedContentTypes=BLMaterialTypes();
    panel.allowsMultipleSelection=YES;
    panel.title=@"Import into Manuscript"; panel.prompt=@"Import";
    panel.message=@"Writing goes into the selected folder. PDFs, images and recordings go into Research.";
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK || ![self canNavigate]) return;
        BLPart *folder=self.part.folder ? self.part : self.part.parent;
        if (folder.discarded || folder.level>=32) folder=self.binder.draft;
        BLPart *last=nil;
        NSMutableArray *failed=[NSMutableArray array];
        for (NSURL *url in panel.URLs) {
            NSError *error=nil;
            BLPart *p=BLReadMaterial(url,&error);
            if (!p) { [failed addObject:[NSString stringWithFormat:@"%@ — %@",url.lastPathComponent,error.localizedDescription ?: @"Could not read this file."]]; continue; }
            BOOL research=p.asset || [sender isEqual:@"research"];
            [research ? [self.binder group:@"research"] : folder append:p];
            last=p;
        }
        if (last) {
            [self updateTree]; [self notice];
            if ([sender isEqual:@"research"]) [self addReference:last snapshot:nil];
            else [self select:last mode:BLWriting record:YES];
        }
        if (failed.count) BLMessage(self.window,@"Some files could not be imported",[failed componentsJoinedByString:@"\n"]);
    }];
}
- (void)closeReference:(NSButton *)sender {
    BLReference *ref=(BLReference *)sender.superview;
    [self.references removeObjectIdenticalTo:ref]; [ref removeFromSuperview];
    self.needsLayout=YES;
}
- (void)chooseReference:(NSButton *)sender {
    NSMenu *menu=[self referenceMenu];
    for (NSMenuItem *item in menu.itemArray) if ([item.identifier hasPrefix:@"reference:"]) {
        item.action=@selector(changeReference:);
        item.representedObject=sender.superview;
    }
    [BLGlassMenu show:menu below:sender];
}
- (void)changeReference:(NSMenuItem *)sender {
    BLReference *ref=sender.representedObject;
    [self closeReference:ref.close];
    [self run:sender.identifier];
}
- (void)addReference:(BLPart *)p snapshot:(NSDictionary *)snap {
    if (!p || ![self canNavigate]) return;
    if (self.mode!=BLWriting) [self select:self.part mode:BLWriting record:NO];
    if (NSWidth(self.bounds)<480) {
        if (snap) BLMessage(self.window,@"Compare Scenes",@"Widen the window to see both versions side by side.");
        else [self select:p mode:BLWriting record:YES];
        return;
    }
    if (self.references.count>=3) [self closeReference:self.references.lastObject.close];
    BLReference *ref=[BLReference new]; ref.part=p; ref.snapshot=snap;
    BLHoverButton *choose=[BLHoverButton new]; choose.title=snap ? [@"Snapshot · " stringByAppendingString:snap[@"title"]] : p.title;
    BLUseInterfaceType(choose,12); choose.lineBreakMode=NSLineBreakByTruncatingTail;
    choose.target=self; choose.action=@selector(chooseReference:);
    choose.toolTip=@"Change reference"; ref.choose=choose;
    BLHoverButton *close=[BLHoverButton new]; close.image=[NSImage imageWithSystemSymbolName:@"xmark" accessibilityDescription:@"Close split"];
    close.imagePosition=NSImageOnly; close.target=self; close.action=@selector(closeReference:); ref.close=close;
    [ref addSubview:choose]; [ref addSubview:close];
    if (p.asset) ref.preview=BLPreviewWithCache(p,self.thumbnails);
    else {
        NSScrollView *scroller=[NSScrollView new]; scroller.hasVerticalScroller=YES; scroller.autohidesScrollers=YES;
        NSTextView *v=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,300,300)];
        v.autoresizingMask=NSViewWidthSizable; v.textContainer.widthTracksTextView=YES;
        v.textContainerInset=NSMakeSize(14,16); v.verticallyResizable=YES;
        v.maxSize=NSMakeSize(CGFLOAT_MAX,CGFLOAT_MAX); v.editable=NO;
        [self.codec loadBody:snap ? snap[@"body"] : p.body archive:(snap ?: p.data)[@"rtfd"] ?: @""];
        [v.textStorage setAttributedString:self.codec.textStorage];
        if (snap) {
            // Highlight earlier lines which were removed or rewritten in the draft.
            NSArray *old=[v.string componentsSeparatedByString:@"\n"];
            NSArray *now=[p.body componentsSeparatedByString:@"\n"];
            NSMutableIndexSet *changed=[NSMutableIndexSet indexSet];
            for (NSOrderedCollectionChange *change in [now differenceFromArray:old].removals) [changed addIndex:change.index];
            NSUInteger offset=0;
            for (NSUInteger i=0;i<old.count;i++) {
                if ([changed containsIndex:i]) [v.textStorage addAttribute:NSBackgroundColorAttributeName value:BLRGB(0xFFE5BD)
                    range:NSMakeRange(offset,[old[i] length])];
                offset+=[old[i] length]+1;
            }
        }
        scroller.documentView=v; ref.preview=scroller;
    }
    if (!ref.preview) return;
    [ref addSubview:ref.preview];
    [self.references addObject:ref]; [self addSubview:ref positioned:NSWindowBelow relativeTo:self.splitGrip];
    BLReveal(ref,8,0);
    self.needsLayout=YES;
}
- (NSArray<NSDictionary *> *)sections {
    if (![self canNavigate] || self.recovery) return nil;
    NSMutableArray *sections=[NSMutableArray array];
    for (BLPart *group in @[[self.binder group:@"front"],self.binder.draft]) {
        for (BLPart *p in group.subtree) {
            if (p==group || p.asset) continue;
            BOOL skip=NO;
            for (BLPart *parent=p;parent;parent=parent.parent) if ([parent.data[@"exclude"] boolValue]) { skip=YES; break; }
            if (skip) continue;
            if (![self decodeText:p into:self.codec]) { BLMessage(self.window,@"Couldn’t read section",p.title); return nil; }
            [sections addObject:@{@"uid":p.uid,@"restricted":[self confidentialSources:self.codec.textStorage part:p],@"front":@([group.role isEqual:@"front"]),@"collection":p.data[@"collection"] ?: @"",@"title":p.title,@"text":[self.codec.textStorage copy],@"level":@(p.level-1),@"folder":@(p.folder),
                @"footnotes":p.data[@"footnotes"] ?: @"",@"notes":p.data[@"notes"] ?: @""}];
        }
    }
    return sections;
}
- (BLExportJump)bookExportJump {
    __weak BLManuscriptEditor *me=self;
    __weak BLBinder *source=self.binder;
    return ^(NSString *uid,NSRange range) {
        if (!source || source!=me.binder || ![source section:uid]) return;
        [me goToPart:uid offset:range.location];
        if (me.activeWriting && [me.part.uid isEqual:uid] && range.location<=me.text.string.length && range.length<=me.text.string.length-range.location) {
            me.text.selectedRange=range;
            [me.text scrollRangeToVisible:range];
            if (range.length) [me.text showFindIndicatorForRange:range];
        }
    };
}
- (void)reviewBookConversion:(NSString *)format sections:(NSArray *)sections proceed:(dispatch_block_t)proceed {
    // These editions always omit inspector notes, even if a different
    // publishing preset includes them.
    NSMutableArray *included=[NSMutableArray array];
    for (NSDictionary *section in sections) {
        NSMutableDictionary *copy=section.mutableCopy;
        [copy removeObjectForKey:@"notes"];
        [included addObject:copy];
    }
    BLConfirmSourceExport(self.window,included,^{
        BLReviewExport(self.window,format,included,self.binder.options[@"discussion"],nil,nil,self.bookExportJump,proceed);
    });
}
- (NSMenu *)compileMenu {
    __weak BLManuscriptEditor *me=self;
    NSString *title=self.projectTitle ?: self.window.title ?: @"Manuscript";
    BLManuscriptSections all=^NSArray *{ return [me sections]; };
    NSMenu *menu=BLPublishMenu(self.window,title,all);
    NSMenu *presets=BLPublishPresets(self.window,title,all);
    [menu addItem:NSMenuItem.separatorItem];
    [self item:menu title:@"Reading Edition…" key:@"readerEdition"];
    [self item:menu title:@"Submission Package…" key:@"submissionPackage"];
    if (presets.numberOfItems) [self item:menu title:@"Saved Presets" key:@"presets"].submenu=presets;
    NSMenu *chapters=[self menu:@"Selected Chapter"];
    for (BLPart *chapter in self.binder.draft.children) {
        if (chapter.asset || [chapter.data[@"exclude"] boolValue]) continue;
        NSString *uid=chapter.uid;
        NSMenu *formats=BLPublishMenu(self.window,chapter.title,^NSArray *{
            NSArray *sections=[me sections];
            NSSet *included=[NSSet setWithArray:[[me.binder section:uid].subtree valueForKey:@"uid"] ?: @[]];
            return [sections filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *s,NSDictionary *bindings){
                (void)bindings; return [included containsObject:s[@"uid"]];
            }]];
        });
        [self item:chapters title:chapter.title key:uid].submenu=formats;
    }
    if (chapters.numberOfItems) [self item:menu title:@"Compile Chapter" key:@"compileChapter"].submenu=chapters;
    NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet];
    for (BLPart *p in self.binder.draft.subtree) {
        for (NSString *s in [p.data[@"collection"] componentsSeparatedByString:@","]) if (trim(s).length) [names addObject:trim(s)];
    }
    NSMenu *collections=[self menu:@"Compile Collection"];
    for (NSString *name in names) {
        [self item:collections title:name key:name].submenu=BLPublishMenu(self.window,name,^NSArray *{
            return [[me sections] filteredArrayUsingPredicate:[NSPredicate predicateWithBlock:^BOOL(NSDictionary *s,NSDictionary *bindings){
                (void)bindings;
                for (NSString *value in [s[@"collection"] componentsSeparatedByString:@","]) if ([trim(value) isEqual:name]) return YES;
                return NO;
            }]];
        });
    }
    if (collections.numberOfItems) [self item:menu title:@"Compile Collection" key:@"compileCollection"].submenu=collections;
    BLBindPublicationMenu(menu,self.binder.options[@"discussion"],self.bookExportJump);
    return menu;
}
- (void)backupOnClose:(uint64_t)entry {
    if (self.readOnly || ![self.binder.options[@"autoBackup"] boolValue]) return;
    NSError *error=nil;
    if (!BLBackupProject(self.projectTitle ?: self.window.title,@(entry).stringValue,self.serializedProject,&error))
        BLMessage(self.window,@"Manuscript saved, but backup failed",error.localizedDescription);
}
- (void)backup:(id)sender {
    (void)sender;
    NSString *archive=self.serializedProject;
    if (!archive || self.window.attachedSheet) return;
    NSString *name=[(self.projectTitle ?: self.window.title) stringByAppendingPathExtension:@"manuscript"];
    NSData *bytes=[archive dataUsingEncoding:NSUTF8StringEncoding];
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    BLReportLine(out,name,[NSByteCountFormatter stringFromByteCount:bytes.length countStyle:NSByteCountFormatterCountStyleFile],nil);
    BLReportLine(out,@"Complete local backup",self.recovery ?
        @"This preserves the original unreadable project for recovery. Its contents could not be inspected." :
        @"Includes all binder items, research originals, inspector notes, snapshots, comments and trash. Imported Scrivener package data is retained. Local file permissions and save destinations are excluded.",nil);
    if (!self.recovery) for (BLPart *part in self.binder.all) {
        NSMutableArray *items=[NSMutableArray array];
        if ([part.data[@"confidential"] boolValue]) [items addObject:@"Confidential"];
        if ([part.data[@"notes"] length]) [items addObject:@"Notes"];
        if ([part.data[@"snapshots"] count]) [items addObject:@"Snapshots"];
        if ([part.data[@"transcript"] length]) [items addObject:@"Interview transcript"];
        if (part.asset) [items addObject:@"Original attachment"];
        if (items.count) BLReportLine(out,BLScrivenerLocation(part),[items componentsJoinedByString:@"    ·    "],part.discarded ? nil : part.uid);
    }
    BLProjectReport(self.window,@"Back Up Manuscript",@"This file contains private project data. Store it somewhere safe.",@[out],@"Back Up…",nil,^(id key) {
        if (![key isEqual:@"accept"]) { if ([self.binder section:key]) [self openDiscussionSection:key]; return; }
        NSSavePanel *panel=NSSavePanel.savePanel;
        panel.title=@"Back Up Manuscript";
        panel.nameFieldStringValue=name;
        panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"manuscript"]];
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
            if (response==NSModalResponseOK) BLWriteBookData(self.window,bytes,panel.URL);
        }];
    });
}
- (void)applyTheme {
    NSString *name=self.binder.options[@"theme"];
    self.scroll.drawsBackground=self.composition;
    self.scroll.backgroundColor=[name isEqual:@"Mist"] ? BLRGB(0xEFF4FA) : [name isEqual:@"Sand"] ? BLRGB(0xFAF5EA) : pageColor();
    self.text.composing=self.composition;
    [self.text fitDocumentToSize:self.scroll.contentView.bounds.size];
    self.text.needsDisplay=YES; self.needsLayout=YES;
    if (self.globalAction) self.globalAction(self.composition ? @"compose" : @"endCompose");
}
- (void)endComposition {
    if (!self.composition) return;
    self.composition=NO; [self applyTheme];
    if (self.composedFull && (self.window.styleMask & NSWindowStyleMaskFullScreen)) [self.window toggleFullScreen:nil];
    self.composedFull=NO;
}
- (void)toggleComposition {
    if (self.composition) { [self endComposition]; return; }
    if (self.mode!=BLWriting) [self select:self.part mode:BLWriting record:NO];
    self.composition=YES;
    self.composedFull=self.window.visible && !(self.window.styleMask & NSWindowStyleMaskFullScreen);
    if (self.composedFull) [self.window toggleFullScreen:nil];
    [self applyTheme]; [self focusEditor];
}
- (NSDictionary *)discussionScopes {
    if (!self.activeWriting || self.loading) return @{};
    NSArray<NSValue *> *ranges=self.ranges;
    NSMutableDictionary *result=[NSMutableDictionary dictionary];
    if (ranges.count==self.loaded.count)
        for (NSUInteger i=0;i<ranges.count;i++) result[self.loaded[i].uid]=ranges[i];
    return result;
}
- (NSString *)discussionSection { return self.part.uid; }
- (BOOL)openDiscussionSection:(NSString *)uid {
    BLPart *p=[self.binder section:uid];
    if (!p || p.discarded) return NO;
    [self select:p mode:BLWriting record:YES];
    return self.part==p;
}
- (BLWritingView *)activeWriting {
    return self.mode==BLWriting && !self.asset ? self.text : nil;
}
- (void)find:(BOOL)replace {
    if (!self.activeWriting) { [self run:@"findProject"]; return; }
    if (self.globalAction) self.globalAction(replace ? @"replace" : @"find");
}
- (void)formatAction:(NSString *)action {
    if ([action isEqual:@"fold"]) [self run:@"expand"];
    else if ([action isEqual:@"find"] || [action isEqual:@"replace"]) [self find:[action isEqual:@"replace"]];
    else if ([action isEqual:@"print"]) {
        NSMenu *menu=self.compileMenu;
        NSInteger index=[menu indexOfItemWithTitle:@"Print…"];
        if (index>=0) [menu performActionForItemAtIndex:index];
    }
    else if ([action hasPrefix:@"zoom"] || [action isEqual:@"actual"]) {
        self.manualZoom=![action isEqual:@"actual"];
        if ([action hasPrefix:@"zoom:"]) self.zoom=[action substringFromIndex:5].doubleValue*0.0122;
        else if ([action isEqual:@"actual"]) self.zoom=1.22;
        else self.zoom+=[action isEqual:@"zoomIn"] ? .25 : -.25;
        self.zoom=MIN(3,MAX(.5,self.zoom));
        self.format.zoomPercent=self.zoom/1.22*100;
        self.needsLayout=YES;
    } else if ([action isEqual:@"ruler"]) self.needsLayout=YES;
    else if ([action isEqual:@"count"]) [self popup:self.targetsMenu from:@"targets"];
    else if (self.globalAction) self.globalAction(action);
}
- (BOOL)handleShortcut:(NSEvent *)event {
    NSEventModifierFlags cmd=NSEventModifierFlagCommand;
    NSEventModifierFlags flags=event.modifierFlags & (cmd|NSEventModifierFlagShift|NSEventModifierFlagOption|NSEventModifierFlagControl);
    NSString *key=event.charactersIgnoringModifiers.lowercaseString;
    if (flags==(cmd|NSEventModifierFlagControl) && [key isEqual:@"p"]) { [self proofManuscript]; return YES; }
    if (flags==(cmd|NSEventModifierFlagControl) && [@[@"h",@"k",@"l",@"u"] containsObject:key] && self.mediaSource) {
        [self mediaCommand:[key isEqual:@"h"] ? @"rewind" : [key isEqual:@"k"] ? @"play" : [key isEqual:@"u"] ? @"lastCue" : @"mark"]; return YES;
    }
    if (!flags && event.keyCode==53 && self.composition) { [self endComposition]; return YES; }
    if (flags==(cmd|NSEventModifierFlagShift) && [key isEqual:@"f"]) { [self run:@"findProject"]; return YES; }
    if (!flags && event.keyCode==53 && self.findingProjectMatches && self.window.firstResponder==self.projectResults.table) {
        [self clearProjectSearch:nil];return YES;
    }
    if (!flags && (event.keyCode==36 || event.keyCode==76) && self.window.firstResponder==self.projectResults.table) {
        [self openProjectMatch:self.projectResults.table.selectedRow];return YES;
    }
    NSEventModifierFlags projectMatch=cmd|NSEventModifierFlagOption;
    if ((flags & ~NSEventModifierFlagShift)==projectMatch && [key isEqual:@"g"] && self.findingProjectMatches) {
        [self advanceProjectMatch:(flags&NSEventModifierFlagShift)!=0];return YES;
    }
    if (flags==(cmd|NSEventModifierFlagOption) && [key isEqual:@"0"]) { [self run:@"resetPanes"]; return YES; }
    if (flags==(cmd|NSEventModifierFlagOption) && [key isEqual:@"b"]) { [self revealSectionInBinder]; return YES; }
    if (flags==(cmd|NSEventModifierFlagOption) && [key isEqual:@"r"]) { [self run:@"expand"]; return YES; }
    if (flags==cmd) {
        if ([@[@"1",@"2",@"3"] containsObject:key]) { [self run:@[@"edit",@"cards",@"outline"][key.intValue-1]]; return YES; }
        if ([key isEqual:@"p"]) { [self formatAction:@"print"]; return YES; }
        if ([key isEqual:@"="] || [key isEqual:@"+"]) { [self formatAction:@"zoomIn"]; return YES; }
        if ([key isEqual:@"-"]) { [self formatAction:@"zoomOut"]; return YES; }
        if ([key isEqual:@"0"]) { [self formatAction:@"actual"]; return YES; }
        if (event.keyCode==51 && self.window.firstResponder==self.tree.outline) { [self run:@"remove"]; return YES; }
    }
    return self.window.firstResponder==self.text && [self.text editingShortcut:event];
}
@end
