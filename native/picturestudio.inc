// Operate on full-size pixels, independently of document magnification.
// Alpha stays premultiplied when paper white is raised. The input is
// immutable, and the original is retained before the preview can be applied.
static NSData *proofPixels(NSData *src, double angle, double white, BOOL gray, NSMutableArray *warnings) {
    if (!src.length || !isfinite(angle) || fabs(angle)>15 || !isfinite(white) || white<.5 || white>1) return nil;
    NSImage *image=[[NSImage alloc] initWithData:src];
    if (!image.isValid) return nil;
    if (angle) image=[[NSImage alloc] initWithData:changedPicture(image,angle,nil)];
    CGImageRef cg=[image CGImageForProposedRect:NULL context:nil hints:nil];
    if (!cg) return nil;
    size_t w=CGImageGetWidth(cg),h=CGImageGetHeight(cg);
    if (!w || !h || w>20000 || h>20000 || w*h>32000000) return nil;
    NSBitmapImageRep *out=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:w pixelsHigh:h
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:w*4 bitsPerPixel:32];
    if (!out) return nil;
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:out];
    CGContextDrawImage(NSGraphicsContext.currentContext.CGContext,CGRectMake(0,0,w,h),cg);
    [NSGraphicsContext restoreGraphicsState];
    NSUInteger bins[4096]={0};
    for (size_t i=0;i<w*h;i++) {
        unsigned char *pixel=out.bitmapData+4*i;
        if (gray) {
            if (pixel[3]>224) bins[((pixel[0]>>4)<<8) | ((pixel[1]>>4)<<4) | (pixel[2]>>4)]++;
            UInt8 luma=(UInt8)round(.2126*pixel[0]+.7152*pixel[1]+.0722*pixel[2]);
            pixel[0]=pixel[1]=pixel[2]=luma;
        } else {
            for (int k=0;k<3;k++) pixel[k]=(UInt8)MIN(pixel[3],round(pixel[k]/white));
        }
    }
    if (gray && warnings) {
        // Ignore isolated antialiasing pixels. Quantize into a small palette
        // before comparing perceptually distant colors with similar luma.
        NSMutableArray<NSNumber *> *keys=[NSMutableArray array];
        for (NSUInteger k=0;k<4096;k++) if (bins[k]>=MAX(1,w*h/300)) [keys addObject:@(k)];
        for (NSUInteger i=0;i<keys.count && warnings.count<6;i++) for (NSUInteger j=i+1;j<keys.count && warnings.count<6;j++) {
            int a=keys[i].intValue,b=keys[j].intValue;
            int r=(a>>8)-(b>>8),g=((a>>4)&15)-((b>>4)&15),blue=(a&15)-(b&15);
            if (r*r+g*g+blue*blue<68 || fabs(.2126*r+.7152*g+.0722*blue)>0.8) continue;
            [warnings addObject:[NSString stringWithFormat:@"#%03X and #%03X",a,b]];
        }
    }
    return [out representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

@interface BLPictureComparison : NSView
@property (nonatomic,copy) NSArray<NSImage *> *sources;
@property (nonatomic,copy) NSArray<NSColor *> *papers;
@property (nonatomic,copy) NSArray<NSString *> *labels;
@end
@implementation BLPictureComparison
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    CGFloat w=NSWidth(self.bounds),h=NSHeight(self.bounds),cell=(w-24)/MAX(1,self.papers.count);
    for (NSUInteger i=0;i<self.papers.count;i++) {
        NSRect r=NSMakeRect(16+cell*i,88,cell-8,h-150);
        [self.papers[i] setFill]; NSRectFill(r);
        NSImage *source=self.sources[MIN(self.sources.count-1,i)];
        CGFloat scale=MIN((NSWidth(r)-12)/MAX(1,source.size.width),(NSHeight(r)-12)/MAX(1,source.size.height));
        NSSize size=NSMakeSize(source.size.width*scale,source.size.height*scale);
        [source drawInRect:NSMakeRect(NSMidX(r)-size.width/2,NSMidY(r)-size.height/2,size.width,size.height)
            fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1];
        [self.labels[i] drawAtPoint:NSMakePoint(NSMinX(r),NSMaxY(r)+6)
                    withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:13],NSForegroundColorAttributeName:ink()}];
    }
}
- (void)finish:(NSButton *)sender { [self.window.sheetParent endSheet:self.window returnCode:sender.tag]; }
- (void)show:(NSWindow *)window detail:(NSString *)detail confirm:(void (^)(void))confirm {
    CGFloat w=MAX(320,MIN(740,NSWidth(window.contentView.bounds)-24));
    CGFloat h=MAX(260,MIN(480,NSHeight(window.contentView.bounds)-20));
    self.frame=NSMakeRect(0,0,w,h);
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:self.bounds styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.contentView=self;
    NSTextField *hint=[NSTextField wrappingLabelWithString:detail];
    hint.frame=NSMakeRect(16,47,w-32,34); hint.font=[NSFont systemFontOfSize:12]; hint.textColor=muted(); [self addSubview:hint];
    for (NSInteger i=confirm ? 0 : 1;i<2;i++) {
        NSButton *b=BLActionButton(i ? (confirm ? @"Apply" : @"Close") : @"Cancel",self,@selector(finish:),i);
        b.frame=NSMakeRect(w-206+96*i,10,90,30); b.tag=i;
        b.keyEquivalent=i ? @"\r" : @"\e"; [self addSubview:b];
    }
    [window beginSheet:sheet completionHandler:^(NSModalResponse response){ if (response==1 && confirm) confirm(); }];
}
@end

// Vector shapes and their labels are stored as normalized coordinates,
// separate from the single-page PDF used by TextKit and external readers.
@interface BLArtboard : NSView
@property (nonatomic,strong) NSImage *backdrop;
@property (nonatomic,strong) NSMutableArray<NSMutableDictionary *> *nodes;
@property (nonatomic,copy) NSString *kind;
@property (nonatomic,strong) NSTextField *caption;
@property (nonatomic) NSInteger active;
@property (nonatomic) BOOL exporting;
@property (nonatomic) CGFloat calibration;
@property (nonatomic) double length;
@property (nonatomic,copy) NSString *units;
@end
@implementation BLArtboard
- (BOOL)isFlipped { return YES; }
- (NSRect)plot {
    NSRect rect=self.bounds;
    if ([self.kind isEqual:@"notes"]) rect.size.height=MAX(100,NSHeight(rect)-20*self.nodes.count-10);
    if (!self.backdrop) return rect;
    NSSize s=self.backdrop.size;
    CGFloat factor=MIN(NSWidth(rect)/MAX(1,s.width),NSHeight(rect)/MAX(1,s.height));
    return NSMakeRect(NSMidX(rect)-s.width*factor/2,NSMidY(rect)-s.height*factor/2,s.width*factor,s.height*factor);
}
- (NSPoint)position:(NSUInteger)i {
    NSRect plot=self.plot;
    return NSMakePoint(NSMinX(plot)+[self.nodes[i][@"x"] doubleValue]*NSWidth(plot),NSMinY(plot)+[self.nodes[i][@"y"] doubleValue]*NSHeight(plot));
}
- (NSRect)shape:(NSUInteger)i {
    NSPoint p=[self position:i];
    NSSize box=[self.kind isEqual:@"diagram"] ? NSMakeSize(MIN(112,NSWidth(self.bounds)*.28),48) : NSMakeSize(23,23);
    return NSMakeRect(p.x-box.width/2,p.y-box.height/2,box.width,box.height);
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    if (!self.exporting) { [NSColor.whiteColor setFill]; NSRectFill(self.bounds); }
    if (self.backdrop) [self.backdrop drawInRect:self.plot fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    if ([self.kind isEqual:@"scale"]) {
        NSPoint p=[self position:0];
        CGFloat w=NSWidth(self.plot)*self.length/self.calibration;
        NSString *text=[NSString stringWithFormat:@"%g %@",self.length,self.units];
        NSDictionary *attr=@{NSFontAttributeName:[NSFont systemFontOfSize:12],NSForegroundColorAttributeName:ink()};
        [NSColor.whiteColor setFill]; NSRectFill(NSMakeRect(p.x-7,p.y-22,MAX(w,[text sizeWithAttributes:attr].width)+14,34));
        [ink() setFill]; NSRectFill(NSMakeRect(p.x,p.y,w,3));
        for (NSInteger i=0;i<=4;i++) NSRectFill(NSMakeRect(p.x+w*i/4,p.y-3,1,9));
        [text drawAtPoint:NSMakePoint(p.x,p.y-20) withAttributes:attr];
        return;
    }
    BOOL diagram=[self.kind isEqual:@"diagram"];
    if (diagram) for (NSUInteger i=1;i<self.nodes.count;i++) {
        NSPoint a=[self position:i-1],b=[self position:i];
        NSRect shape=[self shape:i];
        CGFloat angle=atan2(b.y-a.y,b.x-a.x);
        CGFloat gap=MIN(NSWidth(shape)/2/MAX(.001,fabs(cos(angle))),NSHeight(shape)/2/MAX(.001,fabs(sin(angle))))+2;
        NSPoint end=NSMakePoint(b.x-gap*cos(angle),b.y-gap*sin(angle));
        NSBezierPath *arrow=[NSBezierPath bezierPath]; [arrow moveToPoint:a]; [arrow lineToPoint:end];
        for (NSInteger side=-1;side<=1;side+=2) {
            [arrow moveToPoint:end];
            [arrow lineToPoint:NSMakePoint(end.x-9*cos(angle+side*.5),end.y-9*sin(angle+side*.5))];
        }
        arrow.lineWidth=1.4; [muted() setStroke]; [arrow stroke];
    }
    for (NSUInteger i=0;i<self.nodes.count;i++) {
        NSString *label=self.nodes[i][@"label"];
        NSRect box=[self shape:i];
        NSBezierPath *path=diagram ? [NSBezierPath bezierPathWithRoundedRect:box xRadius:9 yRadius:9] : [NSBezierPath bezierPathWithOvalInRect:box];
        [diagram ? BLRGB(0xF1F6FC) : BLAccent() setFill]; [path fill];
        BOOL editing=!self.exporting && self.active==(NSInteger)i;
        [editing ? BLAccent() : diagram ? BLRGB(0x7894B9) : NSColor.whiteColor setStroke];
        path.lineWidth=editing ? 2 : 1; [path stroke];
        NSMutableParagraphStyle *p=[NSMutableParagraphStyle new]; p.alignment=NSTextAlignmentCenter; p.lineBreakMode=NSLineBreakByTruncatingTail;
        NSDictionary *style=@{NSParagraphStyleAttributeName:p,NSFontAttributeName:[NSFont systemFontOfSize:12],NSForegroundColorAttributeName:diagram ? ink() : NSColor.whiteColor};
        [diagram ? label : @(i+1).stringValue drawInRect:NSMakeRect(NSMinX(box)+2,NSMidY(box)-7,NSWidth(box)-4,16) withAttributes:style];
        if (!diagram) {
            NSDictionary *legend=@{NSFontAttributeName:[NSFont systemFontOfSize:12],NSForegroundColorAttributeName:ink()};
            [[NSString stringWithFormat:@"%lu   %@",i+1,label] drawInRect:NSMakeRect(10,NSHeight(self.bounds)-20*(self.nodes.count-i)-3,NSWidth(self.bounds)-20,18) withAttributes:legend];
        }
    }
}
- (void)capture {
    if (self.caption && self.active>=0 && self.active<(NSInteger)self.nodes.count) self.nodes[self.active][@"label"]=self.caption.stringValue;
    self.needsDisplay=YES;
}
- (void)controlTextDidChange:(NSNotification *)notification { (void)notification; [self capture]; }
- (void)activate:(NSInteger)i {
    [self capture]; self.active=i; self.caption.stringValue=self.nodes[i][@"label"]; self.needsDisplay=YES;
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint point=[self convertPoint:event.locationInWindow fromView:nil];
    for (NSInteger i=(NSInteger)self.nodes.count-1;i>=0;i--) if (NSPointInRect(point,NSInsetRect([self shape:i],-6,-6))) {
        [self activate:i]; return;
    }
    if ([self.kind isEqual:@"scale"]) { [self activate:0]; [self mouseDragged:event]; }
}
- (void)moveTo:(NSPoint)point {
    if (self.active<0 || self.active>=(NSInteger)self.nodes.count) return;
    NSRect frame=self.plot;
    CGFloat x=(point.x-NSMinX(frame))/MAX(1,NSWidth(frame));
    CGFloat y=(point.y-NSMinY(frame))/MAX(1,NSHeight(frame));
    CGFloat dx=MIN(.45,NSWidth([self shape:self.active])/2/MAX(1,NSWidth(frame))),dy=MIN(.45,NSHeight([self shape:self.active])/2/MAX(1,NSHeight(frame)));
    self.nodes[self.active][@"x"]=@(MAX(dx,MIN(1-dx,x)));
    self.nodes[self.active][@"y"]=@(MAX(dy,MIN(1-dy,y)));
    self.needsDisplay=YES;
}
- (void)mouseDragged:(NSEvent *)event { [self moveTo:[self convertPoint:event.locationInWindow fromView:nil]]; }
- (void)add:(id)sender {
    (void)sender; if (self.nodes.count>=8) return;
    NSUInteger i=self.nodes.count;
    [self.nodes addObject:[@{@"x":@(0.18+.31*(i%3)),@"y":@(0.2+.29*(i/3)),@"label":[NSString stringWithFormat:@"Label %lu",i+1]} mutableCopy]];
    [self activate:i];
}
- (void)removeNode:(id)sender {
    (void)sender;
    if (self.nodes.count<=1 || self.active<0) return;
    [self.nodes removeObjectAtIndex:self.active]; self.active=-1; [self activate:self.nodes.count-1];
}
- (NSString *)payload {
    NSDictionary *record=@{@"kind":self.kind,@"nodes":self.nodes,@"length":@(self.length),@"calibration":@(self.calibration),@"units":self.units ?: @""};
    NSData *data=[NSJSONSerialization dataWithJSONObject:record options:0 error:NULL];
    return data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
}
- (void)loadPayload:(NSString *)json {
    self.nodes=[NSMutableArray array]; self.active=-1;
    id record=json ? [NSJSONSerialization JSONObjectWithData:[json dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL] : nil;
    if ([record isKindOfClass:NSDictionary.class] && [record[@"kind"] isEqual:self.kind] && [record[@"nodes"] isKindOfClass:NSArray.class]) {
        for (id node in record[@"nodes"]) {
            if (![node isKindOfClass:NSDictionary.class] || ![node[@"label"] isKindOfClass:NSString.class] || ![node[@"x"] isKindOfClass:NSNumber.class] || ![node[@"y"] isKindOfClass:NSNumber.class] || self.nodes.count>=8) continue;
            CGFloat x=[node[@"x"] doubleValue],y=[node[@"y"] doubleValue];
            if (isfinite(x) && isfinite(y) && x>=0 && x<=1 && y>=0 && y<=1) [self.nodes addObject:[node mutableCopy]];
        }
    }
    if (!self.nodes.count) {
        [self add:nil]; if ([self.kind isEqual:@"diagram"]) { [self add:nil]; [self add:nil]; }
    }
    self.active=0;
}
- (NSData *)vectorPDF {
    [self capture]; self.exporting=YES;
    NSData *pdf=[self dataWithPDFInsideRect:self.bounds];
    self.exporting=NO; return pdf;
}
- (void)finish:(NSButton *)sender { [self.window.sheetParent endSheet:self.window returnCode:sender.tag]; }
- (void)present:(NSWindow *)window apply:(void (^)(NSData *pdf,NSString *state))apply {
    NSPanel *p=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,NSWidth(self.frame)+24,NSHeight(self.frame)+96) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    [self setFrameOrigin:NSMakePoint(12,78)]; [p.contentView addSubview:self];
    BOOL scale=[self.kind isEqual:@"scale"]; CGFloat w=NSWidth(p.contentView.bounds);
    if (!scale) {
        self.caption=[NSTextField textFieldWithString:self.nodes[0][@"label"]]; self.caption.frame=NSMakeRect(14,46,w-186,24);
        self.caption.delegate=(id)self; [p.contentView addSubview:self.caption];
        NSButton *add=BLActionButton(@"Add",self,@selector(add:),NO); add.frame=NSMakeRect(w-164,44,72,27); [p.contentView addSubview:add];
        NSButton *remove=BLActionButton(@"Remove",self,@selector(removeNode:),NO); remove.frame=NSMakeRect(w-88,44,75,27); [p.contentView addSubview:remove];
    }
    NSTextField *help=[NSTextField labelWithString:scale ? @"Click to place the calibrated scale." : @"Drag to move. Select to edit."];
    help.frame=NSMakeRect(15,14,w-220,20); help.textColor=muted(); help.font=[NSFont systemFontOfSize:12]; [p.contentView addSubview:help];
    for (NSInteger i=0;i<2;i++) {
        NSButton *b=BLActionButton(i ? @"Apply" : @"Cancel",self,@selector(finish:),i);
        b.frame=NSMakeRect(w-202+96*i,10,90,30); b.tag=i; b.keyEquivalent=i ? @"\r" : @"\e"; [p.contentView addSubview:b];
    }
    [window beginSheet:p completionHandler:^(NSModalResponse r){
        if (r==1) apply(self.vectorPDF,self.payload);
    }];
}
@end
