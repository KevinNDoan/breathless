// A browsing session owns its thumbnails. No text or image cache is written
// to the file system and looking at a project never launches a compiler.
@interface BLCoverCard : NSCollectionViewItem
@property (nonatomic,strong) NSTextField *caption;
@end
@implementation BLCoverCard
- (void)loadView {
    self.view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,184,234)];
    self.view.wantsLayer=YES;self.view.layer.cornerRadius=11;
    NSImageView *image=[[NSImageView alloc]initWithFrame:NSMakeRect(20,41,144,182)];
    [self.view addSubview:image];self.imageView=image;
    self.imageView.imageScaling=NSImageScaleProportionallyUpOrDown;
    self.imageView.wantsLayer=YES;
    self.imageView.layer.borderWidth=.5;self.imageView.layer.borderColor=BLRGB(0xd4d8dc).CGColor;
    self.imageView.layer.backgroundColor=NSColor.whiteColor.CGColor;
    self.caption=field(@"",13,YES);self.caption.alignment=NSTextAlignmentCenter;
    self.caption.frame=NSMakeRect(8,11,168,20);
    [self.view addSubview:self.caption];
}
- (void)setSelected:(BOOL)selected {
    [super setSelected:selected];
    self.view.layer.backgroundColor=(selected ? BLSelection() : NSColor.clearColor).CGColor;
}
@end

@interface BLCoverGallery () <NSCollectionViewDataSource>
@property (nonatomic,strong) NSCollectionView *grid;
@property (nonatomic,strong) NSArray *files;
@property (nonatomic,strong) NSCache *cache;
@end
@implementation BLCoverGallery
- (BOOL)isFlipped { return YES; }
- (void)present:(NSArray *)items selected:(uint64_t)current window:(NSWindow *)parent {
    self.files=items;
    self.cache=[NSCache new];self.cache.countLimit=64;
    CGFloat width=MAX(300,MIN(940,NSWidth(parent.contentView.bounds)-30));
    CGFloat height=MAX(240,MIN(680,NSHeight(parent.contentView.bounds)-38));
    self.frame=NSMakeRect(0,0,width,height);
    NSPanel *sheet=[[NSPanel alloc]initWithContentRect:self.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.titlebarAppearsTransparent=YES;sheet.titleVisibility=NSWindowTitleHidden;
    sheet.backgroundColor=pageColor();sheet.contentView=self;
    NSTextField *heading=field(@"Cover gallery",20,YES);
    heading.frame=NSMakeRect(22,7,width-44,29);[self addSubview:heading];
    NSScrollView *scroll=[[NSScrollView alloc]initWithFrame:NSMakeRect(12,43,width-24,height-98)];
    scroll.hasVerticalScroller=YES;scroll.autohidesScrollers=YES;
    scroll.drawsBackground=NO;
    NSCollectionViewFlowLayout *layout=[NSCollectionViewFlowLayout new];
    layout.itemSize=NSMakeSize(184,234);layout.sectionInset=NSEdgeInsetsMake(6,8,6,8);
    layout.minimumLineSpacing=9;layout.minimumInteritemSpacing=5;
    self.grid=[[NSCollectionView alloc]initWithFrame:scroll.bounds];
    self.grid.collectionViewLayout=layout;
    self.grid.autoresizingMask=NSViewWidthSizable;
    self.grid.selectable=YES;self.grid.allowsMultipleSelection=NO;
    self.grid.backgroundColors=@[pageColor()];
    [self.grid registerClass:BLCoverCard.class forItemWithIdentifier:@"file"];
    self.grid.dataSource=self;
    NSClickGestureRecognizer *doubleClick=[[NSClickGestureRecognizer alloc]initWithTarget:self action:@selector(openAt:)];
    doubleClick.numberOfClicksRequired=2;
    [self.grid addGestureRecognizer:doubleClick];
    scroll.documentView=self.grid;[self addSubview:scroll];
    NSButton *close=BLActionButton(@"Close",self,@selector(close:),NO);
    close.frame=NSMakeRect(width-199,height-44,85,31);close.keyEquivalent=@"\e";[self addSubview:close];
    NSButton *open=BLActionButton(@"Open",self,@selector(open:),YES);
    open.frame=NSMakeRect(width-104,height-44,85,31);open.keyEquivalent=@"\r";[self addSubview:open];
    [parent beginSheet:sheet completionHandler:nil];
    [self.grid reloadData];[self.grid layoutSubtreeIfNeeded];
    NSUInteger index=[items indexOfObjectPassingTest:^BOOL(NSDictionary *item,NSUInteger i,BOOL *stop){
        (void)i;(void)stop;return [item[@"id"] unsignedLongLongValue]==current;
    }];
    if (items.count) {
        NSIndexPath *path=[NSIndexPath indexPathForItem:index==NSNotFound ? 0 : index inSection:0];
        [self.grid selectItemsAtIndexPaths:[NSSet setWithObject:path] scrollPosition:NSCollectionViewScrollPositionNearestVerticalEdge];
    }
    [sheet makeFirstResponder:self.grid];
}
- (void)close:(id)sender { (void)sender;[self.window.sheetParent endSheet:self.window]; }
- (void)open:(id)sender {
    (void)sender;
    NSIndexPath *path=self.grid.selectionIndexPaths.anyObject;
    if (!path || path.item<0 || (NSUInteger)path.item>=self.files.count) return;
    NSNumber *key=self.files[path.item][@"id"];
    [self close:nil];self.openFile(key);
}
- (void)openAt:(NSClickGestureRecognizer *)recognizer {
    NSIndexPath *path=[self.grid indexPathForItemAtPoint:[recognizer locationInView:self.grid]];
    if (path) {self.grid.selectionIndexPaths=[NSSet setWithObject:path];[self open:nil];}
}
- (NSInteger)collectionView:(NSCollectionView *)view numberOfItemsInSection:(NSInteger)section {
    (void)view;(void)section;return self.files.count;
}
- (NSImage *)coverFor:(NSDictionary *)record {
    NSImage *compiled=record[@"pdf"];
    if (compiled) return compiled;
    NSString *body=record[@"body"] ?: @"";
    NSString *archive=record[@"archive"];
    NSString *kind=record[@"kind"];
    NSAttributedString *text=nil;
    if ([kind isEqual:@"Document"] && archive.length) {
        @try {
            NSData *data=[[NSData alloc]initWithBase64EncodedString:archive options:0];
            NSFileWrapper *package=data ? [[NSFileWrapper alloc]initWithSerializedRepresentation:data] : nil;
            if (package.isDirectory) text=[[NSAttributedString alloc]initWithRTFDFileWrapper:package documentAttributes:NULL];
        } @catch (NSException *e) { (void)e; }
    } else if ([kind isEqual:@"Manuscript"] && archive.length) {
        NSDictionary *project=[NSJSONSerialization JSONObjectWithData:[archive dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
        if ([project isKindOfClass:NSDictionary.class] && project[@"root"]) {
            NSMutableArray *nodes=[NSMutableArray arrayWithObject:project[@"root"]];
            while (nodes.count) {
                NSDictionary *node=nodes.lastObject;[nodes removeLastObject];
                if (![node isKindOfClass:NSDictionary.class]) continue;
                if ([node[@"children"] isKindOfClass:NSArray.class]) [nodes addObjectsFromArray:node[@"children"]];
                if (![node[@"asset"] isKindOfClass:NSString.class] || ![node[@"title"] isKindOfClass:NSString.class] ||
                    ![node[@"title"] localizedCaseInsensitiveContainsString:@"cover"]) continue;
                NSData *bytes=[[NSData alloc]initWithBase64EncodedString:node[@"asset"] options:0];
                NSImage *art=bytes ? [[NSImage alloc]initWithData:bytes] : nil;
                if (art.isValid) return art;
            }
        }
    }
    BOOL latex=[kind isEqual:@"Latex"];
    if (!text) {
        NSFont *font=latex ? [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular] :
            [kind isEqual:@"Manuscript"] ? [NSFont fontWithName:@"Georgia" size:14] : [NSFont systemFontOfSize:13];
        text=[[NSAttributedString alloc]initWithString:body attributes:@{NSFontAttributeName:font ?: [NSFont systemFontOfSize:13],NSForegroundColorAttributeName:ink()}];
    }
    if (text.length>6000) text=[text attributedSubstringFromRange:[text.string rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,6000)]];
    return [NSImage imageWithSize:NSMakeSize(300,380) flipped:YES drawingHandler:^BOOL(NSRect rect){
        [NSColor.whiteColor setFill];NSRectFill(rect);
        [NSGraphicsContext saveGraphicsState];
        NSAffineTransform *scale=[NSAffineTransform transform];[scale scaleBy:.5];[scale concat];
        NSRect page=NSMakeRect(55,57,490,646);NSRectClip(page);
        [text drawWithRect:page options:NSStringDrawingUsesLineFragmentOrigin|NSStringDrawingUsesFontLeading];
        [NSGraphicsContext restoreGraphicsState];
        return YES;
    }];
}
- (NSCollectionViewItem *)collectionView:(NSCollectionView *)grid itemForRepresentedObjectAtIndexPath:(NSIndexPath *)path {
    BLCoverCard *card=(BLCoverCard *)[grid makeItemWithIdentifier:@"file" forIndexPath:path];
    NSDictionary *file=self.files[path.item];NSNumber *key=file[@"id"];
    (void)card.view;
    card.caption.stringValue=file[@"title"];
    card.caption.toolTip=file[@"title"];[card.view setAccessibilityLabel:file[@"title"]];
    NSImage *cover=[self.cache objectForKey:key];
    if (!cover) {
        NSDictionary *record=self.fetch(key);
        if (record) cover=[self coverFor:record];
        if (cover) [self.cache setObject:cover forKey:key];
    }
    // A placeholder is never cached as a cover. The next request after
    // reconnecting power can render this item normally.
    card.imageView.image=cover ?: [NSImage imageWithSystemSymbolName:file[@"symbol"] ?: @"doc" accessibilityDescription:file[@"title"]];
    return card;
}
@end
