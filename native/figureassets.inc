// The in-document rendition and its source have different roles. Never
// replace the source when changing size, cropping, or adding a proof layer.
static NSData *sourceOfPicture(NSDictionary *a) {
    NSString *original=a[@"BLPDFSource"] ?: a[@"BLImageOriginal"];
    NSTextAttachment *picture=a[NSAttachmentAttributeName];
    return original.length ? [[NSData alloc] initWithBase64EncodedString:original options:0] :
        picture.fileWrapper.isRegularFile ? picture.fileWrapper.regularFileContents : nil;
}
static NSDictionary *pixelInfo(NSData *bytes) {
    if (!bytes.length) return @{};
    CGImageSourceRef src=CGImageSourceCreateWithData((__bridge CFDataRef)bytes,(__bridge CFDictionaryRef)@{(__bridge NSString *)kCGImageSourceShouldCache:@NO});
    if (!src) return @{};
    NSDictionary *props=CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(src,0,NULL));
    CFRelease(src);
    return props ?: @{};
}
static NSImage *smallPicture(NSData *data) {
    if (!data.length) return nil;
    CGImageSourceRef source=CGImageSourceCreateWithData((__bridge CFDataRef)data,NULL);
    if (!source) return nil;
    NSDictionary *options=@{(__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
                            (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform:@YES,
                            (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize:@135};
    CGImageRef thumb=CGImageSourceCreateThumbnailAtIndex(source,0,(__bridge CFDictionaryRef)options);
    CFRelease(source);
    if (!thumb) return nil;
    NSImage *image=[[NSImage alloc] initWithCGImage:thumb size:NSZeroSize];
    CGImageRelease(thumb);
    return image;
}
static CGFloat printedResolution(NSDictionary *info,CGFloat width) {
    CGFloat pixels=[info[[info[@"Orientation"] integerValue]>=5 ? @"PixelHeight" : @"PixelWidth"] doubleValue];
    return width>0 ? 72*pixels/width : 0;
}

@interface BLPictureIndex : NSView <NSTableViewDelegate,NSTableViewDataSource>
@property (nonatomic,strong) NSArray *figures;
@property (nonatomic,strong) NSTableView *list;
@end
@implementation BLPictureIndex
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return self.figures.count; }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table;
    NSDictionary *record=self.figures[row];
    NSView *cell=[[NSView alloc] initWithFrame:NSMakeRect(0,0,column.width,88)];
    NSImage *preview=smallPicture(record[@"render"]) ?: [[NSImage alloc] initWithData:record[@"render"]];
    if (preview) {
        NSImageView *image=[NSImageView imageViewWithImage:preview]; image.frame=NSMakeRect(10,8,90,72);
        image.imageScaling=NSImageScaleProportionallyUpOrDown; [cell addSubview:image];
    }
    for (NSUInteger i=0;i<3;i++) {
        NSString *s=record[@[@"name",@"dimensions",@"profile"][i]];
        NSTextField *t=[NSTextField labelWithString:s];
        t.frame=NSMakeRect(118,58-i*22,column.width-124,20); t.toolTip=s;
        t.font=[NSFont systemFontOfSize:i ? 12 : 14];
        t.textColor=i==1 && [record[@"low"] boolValue] ? BLRGB(0xA54630) : i ? muted() : ink();
        t.lineBreakMode=NSLineBreakByTruncatingMiddle; [cell addSubview:t];
    }
    return cell;
}
- (void)finish:(id)sender {
    if (sender==self.list && self.list.selectedRow<0) return;
    [self.window.sheetParent endSheet:self.window returnCode:sender==self.list ? self.list.selectedRow+1 : 0];
}
- (void)present:(NSWindow *)window figures:(NSArray *)figures select:(void (^)(NSUInteger at))select {
    self.figures=figures;
    CGFloat w=MAX(320,MIN(620,NSWidth(window.contentView.bounds)-24));
    CGFloat h=MAX(190,MIN(120+figures.count*90,MIN(610,NSHeight(window.contentView.bounds)-16)));
    self.frame=NSMakeRect(0,0,w,h);
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:self.frame styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.contentView=self;
    NSTextField *title=[NSTextField labelWithString:@"Image contact sheet"];
    title.frame=NSMakeRect(20,h-38,w-40,26); title.font=[NSFont systemFontOfSize:18]; [self addSubview:title];
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(14,54,w-28,h-101)];
    scroll.hasVerticalScroller=YES; scroll.autohidesScrollers=YES;
    self.list=[[NSTableView alloc] initWithFrame:scroll.bounds];
    NSTableColumn *column=[[NSTableColumn alloc] initWithIdentifier:@"Asset"]; column.width=w-48;
    [self.list addTableColumn:column]; self.list.rowHeight=88; self.list.headerView=nil;
    self.list.dataSource=self; self.list.delegate=self; self.list.target=self; self.list.doubleAction=@selector(finish:);
    self.list.usesAlternatingRowBackgroundColors=YES; scroll.documentView=self.list; [self addSubview:scroll];
    NSTextField *hint=[NSTextField labelWithString:@"Double-click a picture to locate it."];
    hint.frame=NSMakeRect(18,17,w-146,20); hint.textColor=muted(); [self addSubview:hint];
    NSButton *done=BLActionButton(@"Close",self,@selector(finish:),YES);
    done.frame=NSMakeRect(w-110,11,94,30); done.keyEquivalent=@"\e"; [self addSubview:done];
    [window beginSheet:panel completionHandler:^(NSModalResponse r){
        if (r>0 && (NSUInteger)r<=self.figures.count) select([self.figures[r-1][@"index"] unsignedIntegerValue]);
    }];
}
@end
