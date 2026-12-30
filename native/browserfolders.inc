static NSPasteboardType const BLDocumentDrag=@"com.breathless.library-document";
static NSPasteboardType const BLFolderDrag=@"com.breathless.library-folder";

@interface BLBrowser (FolderImports)
- (NSURL *)droppedFile:(id<NSDraggingInfo>)drag;
@end

@interface BLFolderList : NSView
@end
@implementation BLFolderList
- (BOOL)isFlipped { return YES; }
@end

@interface BLFolderButton : BLNavButton <NSDraggingSource>
@property (nonatomic,weak) BLBrowser *browser;
@property (nonatomic,copy) NSString *path;
@property BOOL dropTarget;
@end

static NSDragOperation libraryFolderDrop(BLBrowser *browser,id<NSDraggingInfo> drag,NSString *path,BOOL perform) {
    id source=drag.draggingSource;
    NSMutableOrderedSet<NSNumber *> *files=[NSMutableOrderedSet orderedSet];
    NSString *folder=nil;
    if (source==browser.table) {
        NSSet *visible=[NSSet setWithArray:[browser.rows valueForKey:@"entryID"] ?: @[]];
        for (NSPasteboardItem *item in drag.draggingPasteboard.pasteboardItems) {
            NSString *identifier=[item stringForType:BLDocumentDrag];
            NSString *moving=[item stringForType:BLFolderDrag];
            if (moving.length && !folder && !files.count && !identifier) { folder=moving; continue; }
            NSNumber *key=@(strtoull(identifier.UTF8String ?: "",NULL,10));
            if (moving || folder || !key.unsignedLongLongValue || ![key.stringValue isEqual:identifier] || ![visible containsObject:key])
                return NSDragOperationNone;
            [files addObject:key];
        }
    } else if ([source isKindOfClass:BLFolderButton.class]) {
        BLFolderButton *button=source;
        if (button.browser!=browser) return NSDragOperationNone;
        folder=button.path;
        if (!folder.length) return NSDragOperationNone;
    } else {
        NSURL *url=[browser droppedFile:drag];
        if (!url) return NSDragOperationNone;
        if (perform) { [browser.target openLibraryFolder:path]; [browser.target importURL:url]; }
        return NSDragOperationCopy;
    }

    if (folder) {
        if (![browser.folderPaths containsObject:folder] || [path isEqual:folder] ||
            [path hasPrefix:[folder stringByAppendingString:@"/"]] ||
            [path isEqual:folder.stringByDeletingLastPathComponent] ||
            [browser.folderPaths containsObject:[path stringByAppendingPathComponent:folder.lastPathComponent]]) return NSDragOperationNone;
        if (perform && ![browser.target moveLibraryFolder:folder toFolder:path]) return NSDragOperationNone;
    } else {
        if (!files.count || (perform && ![browser.target moveLibraryItems:files.array toFolder:path])) return NSDragOperationNone;
    }
    return NSDragOperationMove;
}

@implementation BLFolderButton
- (void)configure:(BLBrowser *)browser path:(NSString *)path {
    self.browser=browser;self.path=path;
    [self registerForDraggedTypes:@[BLDocumentDrag,BLFolderDrag,NSPasteboardTypeFileURL]];
}
- (NSMenu *)menuForEvent:(NSEvent *)event { (void)event;return nil; }
- (void)rightMouseDown:(NSEvent *)event {
    NSPoint point=[self convertPoint:event.locationInWindow fromView:nil];
    if (self.path.length) [self.browser.target libraryFolderMenu:self.path at:point inView:self];
    else [self.browser.target fileAreaMenuAt:point inView:self];
}
- (void)mouseDown:(NSEvent *)event {
    if (event.modifierFlags & NSEventModifierFlagControl) { [self rightMouseDown:event];return; }
    if (!self.path.length) { [super mouseDown:event];return; }
    NSPoint start=event.locationInWindow;
    while (YES) {
        NSEvent *next=[self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged|NSEventMaskLeftMouseUp];
        if (!next) return;
        NSPoint position=next.locationInWindow;
        if (next.type==NSEventTypeLeftMouseUp) {
            if (NSPointInRect([self convertPoint:position fromView:nil],self.bounds)) [self sendAction:self.action to:self.target];
            return;
        }
        if (hypot(position.x-start.x,position.y-start.y)<4) continue;
        NSPasteboardItem *payload=[NSPasteboardItem new];
        [payload setString:self.path forType:BLFolderDrag];
        NSDraggingItem *item=[[NSDraggingItem alloc] initWithPasteboardWriter:payload];
        NSBitmapImageRep *bitmap=[self bitmapImageRepForCachingDisplayInRect:self.bounds];
        [self cacheDisplayInRect:self.bounds toBitmapImageRep:bitmap];
        NSImage *image=[[NSImage alloc] initWithSize:self.bounds.size];[image addRepresentation:bitmap];
        [item setDraggingFrame:self.bounds contents:image];
        [self beginDraggingSessionWithItems:@[item] event:next source:self];
        return;
    }
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    (void)session;return context==NSDraggingContextWithinApplication ? NSDragOperationMove : NSDragOperationNone;
}
- (NSDragOperation)operationForDrag:(id<NSDraggingInfo>)drag {
    return libraryFolderDrop(self.browser,drag,self.path,NO);
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)drag {
    NSDragOperation op=[self operationForDrag:drag];
    self.dropTarget=op!=NSDragOperationNone;self.needsDisplay=YES;
    return op;
}
- (void)draggingExited:(id<NSDraggingInfo>)drag {
    (void)drag;self.dropTarget=NO;self.needsDisplay=YES;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)drag {
    [self draggingExited:drag];
    return libraryFolderDrop(self.browser,drag,self.path,YES)!=NSDragOperationNone;
}
- (void)drawRect:(NSRect)rect {
    [super drawRect:rect];
    if (self.dropTarget) {
        [BLPrimary() setStroke];
        NSBezierPath *line=[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds,1,1) xRadius:8 yRadius:8];
        line.lineWidth=2;[line stroke];
    }
}
@end
