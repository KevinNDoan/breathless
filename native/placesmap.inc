@interface BLPlacesMap : NSView
@property (strong) NSImage *image;
@property (strong) NSArray<BLPart *> *places;
@property (copy) NSString *imageID;
@property (copy) void (^selection)(BLPart *,NSPoint);
@end
@implementation BLPlacesMap
- (NSRect)canvas {
    NSSize s=self.image.size; if (s.width<=0 || s.height<=0) return NSZeroRect;
    CGFloat ratio=MIN(NSWidth(self.bounds)/s.width,NSHeight(self.bounds)/s.height);
    return NSMakeRect((NSWidth(self.bounds)-s.width*ratio)/2,(NSHeight(self.bounds)-s.height*ratio)/2,s.width*ratio,s.height*ratio);
}
- (NSPoint)pin:(BLPart *)place {
    NSRect f=self.canvas;
    return NSMakePoint(NSMinX(f)+[place.data[@"pinX"] doubleValue]*NSWidth(f),NSMinY(f)+[place.data[@"pinY"] doubleValue]*NSHeight(f));
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    [self.image drawInRect:self.canvas];
    for (BLPart *p in self.places) if ([p.data[@"pinMap"] isEqual:self.imageID]) {
        NSPoint pt=[self pin:p];
        NSBezierPath *dot=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(pt.x-6,pt.y-6,12,12)];
        [NSColor.systemRedColor setFill]; [dot fill]; [NSColor.whiteColor setStroke]; dot.lineWidth=2; [dot stroke];
        [p.title drawAtPoint:NSMakePoint(pt.x+9,pt.y-7) withAttributes:@{NSFontAttributeName:[NSFont systemFontOfSize:12],
            NSBackgroundColorAttributeName:[NSColor.whiteColor colorWithAlphaComponent:.9],NSForegroundColorAttributeName:NSColor.blackColor}];
    }
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint pt=[self convertPoint:event.locationInWindow fromView:nil];
    for (BLPart *p in self.places) if ([p.data[@"pinMap"] isEqual:self.imageID]) {
        NSPoint pin=[self pin:p];
        if (hypot(pt.x-pin.x,pt.y-pin.y)<11) { self.selection(p,NSZeroPoint); return; }
    }
    NSRect f=self.canvas;
    if (NSPointInRect(pt,f)) self.selection(nil,NSMakePoint((pt.x-NSMinX(f))/NSWidth(f),(pt.y-NSMinY(f))/NSHeight(f)));
}
@end
@interface BLMapPanel : NSPanel
@end
@implementation BLMapPanel
- (void)cancelOperation:(id)sender { (void)sender; [self.sheetParent endSheet:self returnCode:NSModalResponseCancel]; }
@end
