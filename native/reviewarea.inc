// The annotation is a normalized rectangle on the displayed figure or
// compiled page. It never enters the graphic, the PDF or the TeX source.
@interface BLReviewArea : NSView
@property (strong) NSImage *picture;
@property NSRect area;
@property NSPoint start;
@property BOOL editing;
@end
@implementation BLReviewArea
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    [NSColor.whiteColor setFill]; NSRectFill(self.bounds);
    [self.picture drawInRect:self.bounds fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    NSRect box=self.area;
    [[BLAccent() colorWithAlphaComponent:.13] setFill]; NSRectFillUsingOperation(box,NSCompositingOperationSourceOver);
    [BLAccent() setStroke]; [NSBezierPath strokeRect:box];
    if (self.editing) {
        [BLAccent() setFill]; NSRectFill(NSMakeRect(NSMaxX(box)-4,NSMaxY(box)-4,8,8));
    }
}
- (void)mouseDown:(NSEvent *)event {
    if (!self.editing) return;
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    self.start=NSPointInRect(p,NSMakeRect(NSMaxX(self.area)-8,NSMaxY(self.area)-8,16,16)) ? self.area.origin : p;
}
- (void)mouseDragged:(NSEvent *)event {
    if (!self.editing) return;
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    NSRect next=NSIntersectionRect(self.bounds,NSMakeRect(MIN(p.x,self.start.x),MIN(p.y,self.start.y),fabs(p.x-self.start.x),fabs(p.y-self.start.y)));
    if (NSWidth(next)>3 && NSHeight(next)>3) { self.area=next; self.needsDisplay=YES; }
}
- (void)done:(NSButton *)sender { [self.window.sheetParent endSheet:self.window returnCode:sender.tag]; }
@end
static void BLMarkReviewArea(NSWindow *parent,NSImage *image,NSString *region,void (^save)(NSString *)) {
    if (!image || image.size.width<=0 || image.size.height<=0) { BLMessage(parent,@"Area unavailable",@"Open the original figure or recompile the PDF to review this area."); return; }
    CGFloat width=MAX(295,MIN(800,NSWidth(parent.contentView.bounds)-24)), height=MAX(200,MIN(720,NSHeight(parent.contentView.bounds)-62));
    NSPanel *panel=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,width,height) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    panel.title=@"Review area"; panel.backgroundColor=sidebarColor();
    CGFloat ratio=MIN((width-32)/image.size.width,(height-88)/image.size.height);
    CGFloat w=image.size.width*ratio,h=image.size.height*ratio;
    BLReviewArea *view=[[BLReviewArea alloc] initWithFrame:NSMakeRect((width-w)/2,54+(height-88-h)/2,w,h)];
    view.picture=image; view.editing=save!=nil;
    NSRect r=region ? NSIntersectionRect(NSMakeRect(0,0,1,1),NSRectFromString(region)) : NSZeroRect;
    view.area=NSIsEmptyRect(r) ? NSMakeRect(w*.25,h*.25,w*.5,h*.5) : NSMakeRect(r.origin.x*w,r.origin.y*h,r.size.width*w,r.size.height*h);
    [panel.contentView addSubview:view];
    NSTextField *hint=[NSTextField labelWithString:save ? @"Drag to mark a region. Drag its corner to resize." : @"Marked area"];
    hint.textColor=muted(); hint.frame=NSMakeRect(16,height-28,width-32,21); [panel.contentView addSubview:hint];
    NSButton *done=BLActionButton(save ? @"Use area" : @"Done",view,@selector(done:),YES);
    done.tag=NSModalResponseOK; done.keyEquivalent=@"\r"; done.frame=NSMakeRect(width-111,10,96,32); [panel.contentView addSubview:done];
    if (save) {
        NSButton *cancel=BLActionButton(@"Cancel",view,@selector(done:),NO);
        cancel.tag=NSModalResponseCancel; cancel.keyEquivalent=@"\e"; cancel.frame=NSMakeRect(width-213,10,94,32); [panel.contentView addSubview:cancel];
    }
    [parent beginSheet:panel completionHandler:^(NSModalResponse response){
        if (response!=NSModalResponseOK || !save) return;
        NSRect box=view.area;
        save(NSStringFromRect(NSMakeRect(box.origin.x/w,box.origin.y/h,box.size.width/w,box.size.height/h)));
    }];
}
