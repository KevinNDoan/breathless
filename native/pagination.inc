// While a long draft is changing, typeset through the insertion line and
// one extra viewport first. Preserve scroll extent until the idle passes can
// publish a new page count. Printing uses its own complete layout.
- (void)cancelIdlePagination {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(paginateIdleChunk) object:nil];
    self.pendingPagination=NO;
    if ([self.textContainer isKindOfClass:BLPageContainer.class]) ((BLPageContainer *)self.textContainer).retainedPageCount=0;
}
- (void)finishIdlePagination {
    if (!self.pendingPagination) return;
    [self cancelIdlePagination];
    [self fitDocumentToSize:self.viewport];
}
- (void)paginateIdleChunk {
    if (!self.pendingPagination) return;
    NSLayoutManager *layout=self.layoutManager;
    NSUInteger offset=layout.firstUnlaidCharacterIndex;
    if (offset<self.string.length && self.string.length-offset>8192) {
        [layout ensureLayoutForCharacterRange:NSMakeRange(offset,8192)];
        if (layout.firstUnlaidCharacterIndex>offset) {
            [self performSelector:@selector(paginateIdleChunk) withObject:nil afterDelay:0.012];
            return;
        }
    }
    [self finishIdlePagination];
}
- (BOOL)prioritizeVisibleText:(NSSize)visible {
    if (!self.applyingKey || self.string.length<12000 ||
        ![self.textContainer isKindOfClass:BLPageContainer.class] ||
        !self.supportsPageElements || self.pageElementEditor ||
        visible.width<=0 || visible.height<=0) return NO;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(paginateIdleChunk) object:nil];
    self.pendingPagination=YES;
    ((BLPageContainer *)self.textContainer).retainedPageCount=self.renderedPages;
    NSRect area=self.visibleRect;
    area.origin.x=0;
    area.size.width=self.textContainer.size.width;
    area.origin.y=MAX(0,area.origin.y-self.textContainerOrigin.y);
    area.size.height=2*visible.height;
    [self.layoutManager ensureLayoutForBoundingRect:area inTextContainer:self.textContainer];
    if (self.selectedRange.location<self.string.length)
        [self.layoutManager ensureLayoutForCharacterRange:NSMakeRange(self.selectedRange.location,1)];
    [self performSelector:@selector(paginateIdleChunk) withObject:nil afterDelay:0.18];
    return YES;
}
