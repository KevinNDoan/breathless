#import "../native/planning.m"

// Exercise the destination delegates without using the user's clipboard.
@interface BLDragProbe : NSObject
@property (nonatomic,strong) NSView *draggingSource;
@property (nonatomic,strong) NSPasteboardItem *draggingPasteboard;
@property NSPoint draggingLocation;
@property NSInteger numberOfValidItemsForDrop;
@end
@implementation BLDragProbe
@end

@interface BLBatchBoard : NSObject
@property (nonatomic,copy) NSArray *pasteboardItems;
@end
@implementation BLBatchBoard
@end

static void check(BOOL ok, NSString *message) {
    if (!ok) {
        NSLog(@"Planner test failed. %@",message);
        exit(1);
    }
}

static BLPart *add(BLPart *parent, NSString *title, NSString *label) {
    BLPart *part=[BLPart named:title folder:NO];
    part.data[@"label"]=label;
    [parent append:part];
    return part;
}

static void shot(NSView *view, NSString *name) {
    NSString *base=NSProcessInfo.processInfo.environment[@"BREATHLESS_PLAN_SHOTS"];
    if (!base.length) return;
    [view layoutSubtreeIfNeeded];
    NSBitmapImageRep *bitmap=[view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:bitmap];
    [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[base stringByAppendingPathComponent:name] atomically:YES];
}

int main(void) {
    @autoreleasepool {
        [NSApplication.sharedApplication setActivationPolicy:NSApplicationActivationPolicyProhibited];
        NSWindow *window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1010,510)
                styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
        BLBinder *book=BLBinder.starter;
        BLPart *chapter=book.draft.children.firstObject, *first=chapter.children.firstObject;
        first.data[@"title"]=@"Night crossing";
        first.data[@"synopsis"]=@"Rain cuts off the main road. The last boat leaves in fifteen minutes.";
        first.data[@"label"]=@"Chapter";
        first.data[@"body"]=@"The tide had been coming in all night.";
        BLPart *second=add(chapter,@"The ticket office",@"Character");
        second.data[@"synopsis"]=@"Eve recognizes a face in the crowd but can't remember the name.";
        BLPart *third=add(chapter,@"On the far bank",@"Location");
        third.data[@"body"]=@"A pair of headlights sweep the empty pier.";
        BLPart *finale=[BLPart named:@"Epilogue" folder:YES]; [chapter append:finale];
        finale.data[@"label"]=@"Chapter";
        BLPlanner *tree=[[BLPlanner alloc] initWithMode:BLTree];
        BLPlanner *board=[[BLPlanner alloc] initWithMode:BLCards];
        BLPlanner *outline=[[BLPlanner alloc] initWithMode:BLTable];
        tree.frame=NSMakeRect(0,0,220,510);
        board.frame=outline.frame=NSMakeRect(220,0,790,510);
        [window.contentView addSubview:tree];
        [window.contentView addSubview:board];
        [window.contentView addSubview:outline];
        outline.hidden=YES;
        __block NSInteger moves=0;
        for (BLPlanner *p in @[tree,board,outline]) p.moved=^(BLPart *part){ (void)part; moves++; };
        [tree show:book.root.children select:first flat:NO];
        [board show:chapter.children select:first flat:NO];
        [window.contentView layoutSubtreeIfNeeded];
        check(board.board.subviews.count==4 && tree.outline.numberOfRows>=(NSInteger)book.root.children.count,@"Initial planner views");
        NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
        NSDictionary *original=[defaults volatileDomainForName:NSArgumentDomain];
        void (^toggle)(BOOL)=^(BOOL on) {
            NSMutableDictionary *overrides=original.mutableCopy ?: [NSMutableDictionary dictionary];
            overrides[@"BLReviewPatterns"]=@(on);
            [defaults removeVolatileDomainForName:NSArgumentDomain];
            [defaults setVolatileDomain:overrides forName:NSArgumentDomain];
            for (BLPlanner *plan in @[tree,board,outline]) [plan refreshReviewPatterns];
        };
        toggle(NO);
        check(!reviewKey(first,tree).length,@"The normal appearance adds no inline review codes");
        NSIndexSet *picked=tree.outline.selectedRowIndexes;
        NSString *saved=book.encoded;
        toggle(YES);
        check([reviewKey(first,tree) isEqual:@"◆1"] && [reviewKey(second,board) isEqual:@"●1"] &&
              [reviewKey(third,outline) isEqual:@"▲1"],@"Shared non-color cues distinguish three planner labels");
        board.palette=@{@"label:Chapter":@"Purple",@"status:First draft":@"Red"};
        check([reviewKey(first,board) isEqual:@"●1"] && [reviewKey(second,board) isEqual:@"✚1"],@"Shapes follow overrides with the same label-first precedence as colors");
        board.palette=nil;
        BLPart *custom=[BLPart named:@"Custom" folder:NO];
        custom.data[@"label"]=@"Archive"; custom.data[@"status"]=@"Done";
        check([reviewKey(custom,tree) isEqual:@"A✓"],@"Custom labels use their first grapheme, completed work shows a check");
        NSTableCellView *cell=(NSTableCellView *)[tree outlineView:tree.outline viewForTableColumn:tree.outline.outlineTableColumn item:first];
        NSTextField *badge=nil;
        for (NSTextField *field in cell.subviews) if ([field.identifier isEqual:@"reviewCue"]) badge=field;
        check([badge.stringValue isEqual:@"◆1"] && [badge.toolTip containsString:@"Chapter"] &&
              [badge.toolTip containsString:@"First draft"] && NSMaxX(badge.frame)<=NSMinX(cell.textField.frame),
              @"The Binder shows a separate nonoverlapping key and describes it in full");
        BLCard *sample=(BLCard *)board.board.subviews.firstObject;
        check([sample.accessibilityLabel containsString:@"Chapter"] && [sample.accessibilityLabel containsString:@"First draft"],
              @"Card accessibility labels include both fields");
        shot(window.contentView,@"patterns.png");
        toggle(NO);
        check([tree.outline.selectedRowIndexes isEqual:picked] && [book.encoded isEqual:saved] && !reviewKey(first,tree).length,
              @"Switching patterns preserves selection and manuscript data");
        [defaults removeVolatileDomainForName:NSArgumentDomain];
        if (original) [defaults setVolatileDomain:original forName:NSArgumentDomain];
        shot(tree,@"tree.png");
        shot(window.contentView,@"cards.png");
        board.hidden=YES; outline.hidden=NO;
        [outline show:chapter.children select:first flat:NO];
        shot(window.contentView,@"outliner.png");
        board.hidden=NO; outline.hidden=YES;
        BLCard *lastCard=(BLCard *)board.board.subviews.lastObject;
        BLDrop *drop=[board boardDrop:first point:NSMakePoint(NSMidX(lastCard.frame),NSMidY(lastCard.frame)) offset:NSZeroPoint];
        check(drop.folder==finale && !finale.children.count,@"Hover on folder leaves the project intact");
        check([board commitDrop:drop part:first] && first.parent==finale,@"Place card in folder");
        check(![tree treeDrop:chapter item:finale index:-1 point:NSZeroPoint],@"Reject cycles");
        [board show:finale.children select:first flat:NO];
        BLDragProbe *probe=[BLDragProbe new];
        probe.draggingSource=board.board.subviews.firstObject;
        check([tree outlineView:tree.outline validateDrop:(id)probe proposedItem:book.trash proposedChildIndex:-1]==NSDragOperationMove,
              @"A card can be dragged onto binder Trash");
        check([tree outlineView:tree.outline acceptDrop:(id)probe item:book.trash childIndex:-1] &&
              first.discarded && [first.data[@"previous"] isEqual:finale.uid],@"Trash retains old parent");
        [outline show:finale.children select:finale flat:NO];
        drop=[outline treeDrop:first item:nil index:-1 point:NSZeroPoint];
        check([outline commitDrop:drop part:first] && first.parent==finale && !first.discarded,@"Drop in an empty outliner");
        [board show:chapter.children select:chapter flat:NO];
        probe.draggingSource=tree.outline;
        probe.draggingPasteboard=(NSPasteboardItem *)[tree outlineView:tree.outline pasteboardWriterForItem:first];
        probe.draggingLocation=[board.board convertPoint:NSMakePoint(10,480) toView:nil];
        check([board.board draggingEntered:(id)probe]==NSDragOperationMove && first.parent==finale,@"Binder to board drag preview");
        [board.board draggingExited:(id)probe];
        check(!board.pending && first.parent==finale,@"Cancelling drag preserves binder");
        check([board.board performDragOperation:(id)probe] && first.parent==chapter && chapter.children.lastObject==first,
              @"Blank area below cards appends");
        drop=[tree treeDrop:second item:nil index:book.root.children.count point:NSZeroPoint];
        check([tree commitDrop:drop part:second] && chapter.children.lastObject==second && !second.discarded,
              @"Binder blank space appends without discarding");
        board.cardLayout=2;
        [board show:chapter.children select:third flat:NO];
        shot(window.contentView,@"lanes.png");
        BLCard *last=(BLCard *)board.board.subviews.lastObject;
        drop=[board boardDrop:third point:NSMakePoint(NSMaxX(last.frame)+38,NSMidY(last.frame)) offset:NSZeroPoint];
        check([board commitDrop:drop part:third] && [third.data[@"label"] isEqual:second.data[@"label"]],@"Relabel using an empty lane position");
        check([labelColor(first,nil) isEqual:BLRGB(0x6898CF)] && [labelColor(second,nil) isEqual:BLRGB(0x987ABC)],@"Named inspector label palette");
        board.cardLayout=1;
        [board show:chapter.children select:first flat:NO];
        NSArray *order=chapter.children.copy;
        drop=[board boardDrop:first point:NSMakePoint(183,84) offset:NSMakePoint(10,22)];
        check([board commitDrop:drop part:first] && [first.data[@"cardX"] integerValue]==173 &&
              [first.data[@"cardY"] integerValue]==62 && [order isEqual:chapter.children],@"Freeform leaves the draft order intact");
        check(moves==7,@"One project change callback per accepted drop");
        check([board placeCard:first at:NSMakePoint(704,119)] && NSEqualPoints([board cardFrame:first].origin,NSMakePoint(704,119)) &&
              [order isEqual:chapter.children],@"Numeric coordinates change the freeform frame without moving the scene");
        check(![board placeCard:first at:NSMakePoint(-1,200)] && ![board placeCard:first at:NSMakePoint(400,INFINITY)] &&
              [[[BLBinder decode:book.encoded] section:first.uid].data[@"cardX"] integerValue]==704,@"Invalid coordinates leave the saved position intact");
        // A deterministic noncontiguous selection independent of the preceding label-lane move.
        for (BLPart *scene in @[third,finale,first,second]) [scene moveTo:chapter at:-1];
        [tree show:book.root.children select:second flat:NO];
        BLBatchBoard *batch=[BLBatchBoard new];
        batch.pasteboardItems=@[[tree outlineView:tree.outline pasteboardWriterForItem:second],
                                [tree outlineView:tree.outline pasteboardWriterForItem:third]];
        probe.draggingPasteboard=(id)batch;
        probe.draggingSource=tree.outline;
        NSArray *before=chapter.children.copy;
        NSInteger prior=moves;
        check(tree.outline.allowsMultipleSelection &&
              tree.outline.draggingDestinationFeedbackStyle==NSTableViewDraggingDestinationFeedbackStyleGap &&
              [tree outlineView:tree.outline validateDrop:(id)probe proposedItem:chapter proposedChildIndex:1]==NSDragOperationMove &&
              probe.numberOfValidItemsForDrop==2 && [chapter.children isEqual:before],@"Preview a gap and two-item badge without mutation");
        check([tree outlineView:tree.outline acceptDrop:(id)probe item:chapter childIndex:1] &&
              [chapter.children isEqual:@[third,second,finale,first]] && moves==prior+1,@"Move nonadjacent scenes in binder order with one change callback");
        check([tree outlineView:tree.outline acceptDrop:(id)probe item:finale childIndex:-1] &&
              [finale.children isEqual:@[third,second]],@"Multi-drop into a folder preserves order");
        batch.pasteboardItems=@[[tree outlineView:tree.outline pasteboardWriterForItem:first],
                                [tree outlineView:tree.outline pasteboardWriterForItem:finale],
                                [tree outlineView:tree.outline pasteboardWriterForItem:third]];
        check([tree draggedParts:(id)probe].count==2 &&
              [tree outlineView:tree.outline validateDrop:(id)probe proposedItem:finale proposedChildIndex:-1]==NSDragOperationNone &&
              probe.numberOfValidItemsForDrop==0 && ![tree outlineView:tree.outline acceptDrop:(id)probe item:finale childIndex:-1] &&
              first.parent==chapter && third.parent==finale,@"Collapse nested rows and reject the whole batch for a cycle");
        check([tree outlineView:tree.outline acceptDrop:(id)probe item:book.trash childIndex:-1] &&
              [first.data[@"previous"] isEqual:chapter.uid] && [finale.data[@"previous"] isEqual:chapter.uid] &&
              third.parent==finale,@"Trash retains both parents and their nested hierarchy");
        check([tree outlineView:tree.outline acceptDrop:(id)probe item:chapter childIndex:-1] &&
              !first.discarded && !finale.discarded && !first.data[@"previous"] && !finale.data[@"previous"],@"Restore multiple sections");
        board.readOnly=YES;
        check(![board commitDrop:drop part:first] && ![board boardDrop:first point:NSZeroPoint offset:NSZeroPoint],@"Read-only project cannot move");
        BLBinder *other=BLBinder.starter;
        check(![tree treeDrop:first item:other.draft index:-1 point:NSZeroPoint],@"No cross-library moves");
        check([BLBinder decode:book.encoded]!=nil,@"Project remains valid");
        puts("Binder, corkboard, outliner, label lanes, drag and drop and trash recovery passed.");
    }
    return 0;
}
