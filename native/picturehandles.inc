// Keep controls outside the attachment so they don't cover its pixels or
// become part of exported content. TextKit continues to own the selection.
- (BOOL)canAdjustPicture:(NSRect)frame {
    if (!self.editable || NSWidth(frame)<32 || NSHeight(frame)<32 || !self.hasSelectedImage) return NO;
    NSDictionary *a=self.currentAttributes;
    NSTextAttachment *attachment=a[NSAttachmentAttributeName];
    return !a[@"BLEquation"] && !a[@"BLPDFSource"] && !a[@"BLDrawing"] &&
        [attachment.attachmentCell isKindOfClass:BLImageCell.class] && attachment.fileWrapper.isRegularFile;
}

- (void)pictureButton:(NSButton *)sender {
    if (!self.hasSelectedImage || !self.editable) return;
    NSString *key=sender.identifier;
    if ([key isEqual:@"more"]) { [BLGlassMenu show:self.imageMenu below:sender]; return; }
    if ([key isEqual:@"crop"]) { [self beginPictureCrop]; return; }
    if ([key isEqual:@"apply"] || [key isEqual:@"cancel"]) { [self endPictureCrop:[key isEqual:@"apply"]]; return; }
    if ([key isEqual:@"turn"]) { [self editPicture:-90 crop:nil]; return; }
    NSDictionary *a=self.currentAttributes;
    if (![(a[@"BLImageWrap"] ?: @"inline") isEqual:key])
        [self wrapPicture:key gap:a[@"BLImageGap"] ? [a[@"BLImageGap"] integerValue] : 8];
}
- (void)pictureViewChanged:(NSNotification *)note {
    if (note.object==self) self.needsDisplay=YES;
    [self refreshPictureBar];
}
- (void)refreshPictureBar {
    NSTextAttachment *attachment=self.hasSelectedImage ? self.currentAttributes[NSAttachmentAttributeName] : nil;
    if (self.cropAttachment && attachment!=self.cropAttachment) {
        self.cropAttachment=nil; self.pictureGesture=nil;
    }
    NSNotificationCenter *center=NSNotificationCenter.defaultCenter;
    if (!self.editable || ![attachment.attachmentCell isKindOfClass:BLImageCell.class] ||
        self.currentAttributes[@"BLEquation"] || !self.supportsPageElements) {
        if (self.pictureBar) {
            [center removeObserver:self name:NSTextViewDidChangeSelectionNotification object:self];
            if (self.pictureClip) [center removeObserver:self name:NSViewBoundsDidChangeNotification object:self.pictureClip];
            self.pictureClip=nil;
            [self.pictureBar removeFromSuperview]; self.pictureBar=nil;
        }
        return;
    }
    NSRect frame=self.selectedImageRect, visible=self.visibleRect;
    // Reflow or changing the window width can move the image mid-crop.
    // Keep the pending cut attached to the same region of source pixels.
    if (self.cropAttachment && !self.pictureGesture && !NSIsEmptyRect(frame) && !NSIsEmptyRect(self.dragFrame)
        && !NSEqualRects(frame,self.dragFrame)) {
        NSRect f=self.dragFrame,c=self.pictureCut;
        CGFloat sx=NSWidth(frame)/NSWidth(f),sy=NSHeight(frame)/NSHeight(f);
        self.pictureCut=NSMakeRect(NSMinX(frame)+(NSMinX(c)-NSMinX(f))*sx,NSMinY(frame)+(NSMinY(c)-NSMinY(f))*sy,
                                   NSWidth(c)*sx,NSHeight(c)*sy);
        self.dragFrame=frame;
        self.needsDisplay=YES;
    }
    if (!self.pictureBar) {
        NSView *bar=[NSView new];
        bar.wantsLayer=YES;
        bar.layer.cornerRadius=9;
        bar.layer.borderColor=BLRGB(0xCED6E1).CGColor;
        bar.layer.borderWidth=1;
        bar.layer.backgroundColor=NSColor.whiteColor.CGColor;
        for (NSArray *spec in @[@[@"inline",@"Inline"],@[@"square",@"Wrap"],@[@"block",@"Break text"],
              @[@"crop",@"Crop image",@"crop"],@[@"turn",@"Rotate right",@"rotate.right"],
              @[@"more",@"More image options",@"ellipsis"],@[@"cancel",@"Cancel"],@[@"apply",@"Apply crop"]]) {
            BLHoverButton *b=[BLHoverButton new];
            b.identifier=spec[0]; b.target=self; b.action=@selector(pictureButton:);
            b.font=[NSFont systemFontOfSize:12];
            b.toolTip=spec[1]; [b setAccessibilityLabel:spec[1]];
            if (spec.count>2) {
                b.image=[NSImage imageWithSystemSymbolName:spec[2] accessibilityDescription:spec[1]];
                b.imagePosition=NSImageOnly;
            } else b.title=spec[1];
            [bar addSubview:b];
        }
        self.pictureBar=bar;
        [self addSubview:bar];
        [center addObserver:self selector:@selector(pictureViewChanged:) name:NSTextViewDidChangeSelectionNotification object:self];
        self.pictureClip=self.enclosingScrollView.contentView;
        if (self.pictureClip) [center addObserver:self selector:@selector(pictureViewChanged:) name:NSViewBoundsDidChangeNotification object:self.pictureClip];
        BLReveal(bar,0,2);
    }
    NSView *bar=self.pictureBar;
    bar.hidden=self.dragCell || self.pictureGesture || !NSIntersectsRect(frame,visible);
    if (bar.hidden) return;
    BOOL cropping=self.cropAttachment!=nil;
    NSString *mode=self.currentAttributes[@"BLImageWrap"] ?: @"inline";
    BOOL table=[self.currentAttributes[NSParagraphStyleAttributeName] textBlocks].count>0;
    CGFloat x=4;
    for (BLHoverButton *b in bar.subviews) {
        NSString *key=b.identifier;
        BOOL cropAction=[key isEqual:@"cancel"] || [key isEqual:@"apply"];
        b.hidden=cropAction!=cropping || (([key isEqual:@"crop"] || [key isEqual:@"turn"]) && ![self canAdjustPicture:frame]) ||
            (table && ([key isEqual:@"square"] || [key isEqual:@"block"]));
        if (b.hidden) continue;
        BOOL active=[key isEqual:mode] || [key isEqual:@"apply"];
        if (b.emphasized!=active) b.emphasized=active;
        [b setAccessibilityValue:@(active)];
        b.contentTintColor=active ? BLAccent() : ink();
        CGFloat width=b.image ? 30 : ceil([b.title sizeWithAttributes:@{NSFontAttributeName:b.font}].width)+18;
        b.frame=NSMakeRect(x,4,width,26); x+=width+1;
    }
    NSSize size=NSMakeSize(x+3,34);
    CGFloat scale=MIN(MAX(.1,(NSWidth(visible)-8)/size.width),[self convertSize:NSMakeSize(1,1) fromView:nil].width);
    CGFloat w=size.width*scale,h=size.height*scale;
    x=MAX(NSMinX(visible)+4,MIN(NSMidX(frame)-w/2,NSMaxX(visible)-w-4));
    CGFloat y=NSMaxY(frame)+10;
    if (y+h>NSMaxY(visible)-4) {
        y=NSMinY(frame)-h-(cropping ? 10 : 34);
        if (y<NSMinY(visible)+4) y=NSMaxY(visible)-h-6;
    }
    NSRect target=NSMakeRect(x,y,w,h);
    if (!NSEqualRects(bar.frame,target)) bar.frame=target;
    if (!NSEqualSizes(bar.bounds.size,size)) bar.boundsSize=size;
}

- (void)beginPictureCrop {
    if (![self canAdjustPicture:self.selectedImageRect]) return;
    [self.window makeFirstResponder:self];
    self.cropAttachment=self.currentAttributes[NSAttachmentAttributeName];
    self.dragFrame=self.pictureCut=self.selectedImageRect;
    self.needsDisplay=YES;
    [self refreshPictureBar];
}
- (void)endPictureCrop:(BOOL)apply {
    if (!self.cropAttachment) return;
    BOOL valid=self.hasSelectedImage && self.editable && self.cropAttachment==self.currentAttributes[NSAttachmentAttributeName];
    self.cropAttachment=nil; self.pictureGesture=nil;
    NSRect f=self.dragFrame,c=self.pictureCut;
    self.needsDisplay=YES;
    if (apply && valid && !NSEqualRects(f,c) && !NSIsEmptyRect(f) && !NSIsEmptyRect(c)) {
        NSString *edges=[NSString stringWithFormat:@"%.6f,%.6f,%.6f,%.6f",
            100*(NSMinY(c)-NSMinY(f))/NSHeight(f),100*(NSMaxX(f)-NSMaxX(c))/NSWidth(f),
            100*(NSMaxY(f)-NSMaxY(c))/NSHeight(f),100*(NSMinX(c)-NSMinX(f))/NSWidth(f)];
        [self editPicture:0 crop:edges];
    }
    [self refreshPictureBar];
}
- (NSRect)pictureGrip:(NSInteger)index frame:(NSRect)box {
    CGFloat x=NSMidX(box), y=NSMidY(box);
    switch (index) {
        case 0: return NSMakeRect(x-7,NSMinY(box)-2,14,4);
        case 1: return NSMakeRect(NSMaxX(box)-2,y-7,4,14);
        case 2: return NSMakeRect(x-7,NSMaxY(box)-2,14,4);
        case 3: return NSMakeRect(NSMinX(box)-2,y-7,4,14);
        case 4: return NSMakeRect(x-5,NSMinY(box)-24,10,10);
        default: return NSMakeRect(((index-5)&1 ? NSMaxX(box) : NSMinX(box))-4,
                                   ((index-5)&2 ? NSMaxY(box) : NSMinY(box))-4,8,8);
    }
}
- (NSInteger)pictureHandleAt:(NSPoint)p {
    if (!self.hasSelectedImage) return -1;
    NSRect frame=self.selectedImageRect;
    if (![self canAdjustPicture:frame]) return -1;
    if (!self.cropAttachment) return NSPointInRect(p,NSInsetRect([self pictureGrip:4 frame:frame],-4,-4)) ? 4 : -1;
    for (NSInteger i=8;i>=0;i--)
        if (i!=4 && NSPointInRect(p,NSInsetRect([self pictureGrip:i frame:self.pictureCut],-4,-4))) return i;
    return NSPointInRect(p,self.pictureCut) ? 9 : -1;
}
- (void)drawPictureGrips:(NSRect)frame {
    if (!self.cropAttachment) {
        NSRect grip=[self pictureGrip:4 frame:frame];
        [BLAccent() setStroke]; [NSColor.whiteColor setFill];
        [NSBezierPath strokeLineFromPoint:NSMakePoint(NSMidX(frame),NSMinY(frame)) toPoint:NSMakePoint(NSMidX(grip),NSMidY(grip))];
        NSBezierPath *handle=[NSBezierPath bezierPathWithOvalInRect:grip];
        handle.lineWidth=1.5; [handle fill]; [handle stroke];
        return;
    }
    [BLRGB(0x17202E) setFill]; [NSColor.whiteColor setStroke];
    for (NSInteger i=0;i<9;i++) if (i!=4) {
        NSBezierPath *shape=[NSBezierPath bezierPathWithRoundedRect:[self pictureGrip:i frame:frame] xRadius:1 yRadius:1];
        [shape fill]; [shape stroke];
    }
}
- (BOOL)startPictureGesture:(NSPoint)p {
    NSInteger grip=[self pictureHandleAt:p];
    if (grip<0) return NO;
    [self.window makeFirstResponder:self];
    self.pictureGesture=self.currentAttributes[NSAttachmentAttributeName];
    self.pictureGrip=grip;
    if (!self.cropAttachment) self.dragFrame=self.pictureCut=self.selectedImageRect;
    self.initialCut=self.pictureCut;
    self.dragOrigin=p; self.pictureAngle=0;
    self.pictureBar.hidden=YES;
    self.needsDisplay=YES;
    return YES;
}
- (void)movePictureGesture:(NSEvent *)event {
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    NSRect f=self.dragFrame,c=self.initialCut;
    CGFloat dx=p.x-self.dragOrigin.x,dy=p.y-self.dragOrigin.y;
    NSInteger grip=self.pictureGrip;
    if (grip==4) {
        CGFloat x=NSMidX(f),y=NSMidY(f);
        if (hypot(p.x-x,p.y-y)<3) return;
        CGFloat start=atan2(self.dragOrigin.y-y,self.dragOrigin.x-x);
        CGFloat turn=remainder((start-atan2(p.y-y,p.x-x))*180/M_PI,360);
        self.pictureAngle=(event.modifierFlags&NSEventModifierFlagShift) ? lround(turn/15)*15 : lround(turn);
    } else if (grip==9) {
        dx=MAX(NSMinX(f)-NSMinX(c),MIN(NSMaxX(f)-NSMaxX(c),dx));
        dy=MAX(NSMinY(f)-NSMinY(c),MIN(NSMaxY(f)-NSMaxY(c),dy));
        self.pictureCut=NSOffsetRect(c,dx,dy);
    } else {
        CGFloat l=NSMinX(c),r=NSMaxX(c),t=NSMinY(c),b=NSMaxY(c);
        if (grip==0 || grip==5 || grip==6) t=MIN(b-24,MAX(NSMinY(f),t+dy));
        if (grip==1 || grip==6 || grip==8) r=MAX(l+24,MIN(NSMaxX(f),r+dx));
        if (grip==2 || grip==7 || grip==8) b=MAX(t+24,MIN(NSMaxY(f),b+dy));
        if (grip==3 || grip==5 || grip==7) l=MIN(r-24,MAX(NSMinX(f),l+dx));
        self.pictureCut=NSMakeRect(l,t,r-l,b-t);
    }
    self.needsDisplay=YES;
}
- (void)drawPictureGesture {
    NSRect frame=self.dragFrame, cut=self.pictureCut;
    if (NSIsEmptyRect(frame)) return;
    if (self.cropAttachment) {
        NSBezierPath *shade=[NSBezierPath bezierPathWithRect:frame];
        shade.windingRule=NSWindingRuleEvenOdd; [shade appendBezierPathWithRect:cut];
        [[NSColor.blackColor colorWithAlphaComponent:.52] setFill]; [shade fill];
        [[NSColor.whiteColor colorWithAlphaComponent:.82] setStroke];
        [NSBezierPath strokeRect:cut];
        for (int i=1;i<3;i++) {
            CGFloat x=NSMinX(cut)+NSWidth(cut)*i/3, y=NSMinY(cut)+NSHeight(cut)*i/3;
            [NSBezierPath strokeLineFromPoint:NSMakePoint(x,NSMinY(cut)) toPoint:NSMakePoint(x,NSMaxY(cut))];
            [NSBezierPath strokeLineFromPoint:NSMakePoint(NSMinX(cut),y) toPoint:NSMakePoint(NSMaxX(cut),y)];
        }
        [self drawPictureGrips:cut];
        return;
    }
    NSImage *image=[(BLImageCell *)self.pictureGesture.attachmentCell image];
    [NSGraphicsContext saveGraphicsState];
    [(self.pageTint ?: NSColor.whiteColor) setFill]; NSRectFill(frame);
    NSAffineTransform *turn=[NSAffineTransform transform];
    [turn translateXBy:NSMidX(frame) yBy:NSMidY(frame)];
    [turn rotateByDegrees:-self.pictureAngle];
    [turn translateXBy:-NSMidX(frame) yBy:-NSMidY(frame)];
    [turn concat];
    [image drawInRect:frame fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:.92 respectFlipped:YES hints:nil];
    [BLAccent() setStroke]; [NSBezierPath strokeRect:frame];
    [NSGraphicsContext restoreGraphicsState];
    NSString *tip=[NSString stringWithFormat:@"%ld°   ⇧ 15°",self.pictureAngle];
    NSDictionary *attrs=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular],
                          NSForegroundColorAttributeName:NSColor.whiteColor};
    CGFloat width=[tip sizeWithAttributes:attrs].width+14;
    NSRect pill=NSMakeRect(NSMidX(frame)-width/2,NSMidY(frame)-10,width,20);
    [[NSColor.blackColor colorWithAlphaComponent:.76] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:pill xRadius:6 yRadius:6] fill];
    [tip drawAtPoint:NSMakePoint(NSMinX(pill)+7,NSMinY(pill)+3) withAttributes:attrs];
}
- (void)cancelPictureGesture {
    if (!self.dragCell && !self.pictureGesture) return;
    if (self.dragCell) {
        self.dragCell.preferredWidth=self.originalWidth;
        self.dragCell=nil;
        [self relayoutImage];
    }
    if (self.pictureGesture) self.pictureCut=self.initialCut;
    self.pictureGesture=nil;
    self.needsDisplay=YES;
    if (self.pictureBar) [self refreshPictureBar];
}
- (void)completePictureGesture {
    BOOL valid=self.hasSelectedImage && self.editable && self.pictureGesture==self.currentAttributes[NSAttachmentAttributeName];
    self.pictureGesture=nil;
    if (valid && self.pictureGrip==4 && self.pictureAngle) [self editPicture:self.pictureAngle crop:nil];
    [self refreshPictureBar];
    self.needsDisplay=YES;
}
