#import "discussion.h"
#import <PDFKit/PDFKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import "appearance.h"
#import "dialogs.h"
#import "glass.h"
#import "reviewarea.inc"
#import "markeroutline.inc"

static NSString *const markKey = @"breathless.review";
static NSString *clean(NSString *text) {
    return [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSString *compact(NSString *text) {
    return [[text componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsJoinedByString:@" "];
}
static NSRange anchor(NSDictionary *thread) {
    return NSMakeRange([thread[@"start"] unsignedIntegerValue],[thread[@"length"] unsignedIntegerValue]);
}
static BOOL validRange(NSRange range,NSUInteger length) {
    return range.location<=length && range.length<=length-range.location;
}
static void attach(NSMutableDictionary *t,NSString *scope,NSString *text,NSRange r) {
    t[@"scope"]=scope;
    t[@"start"]=@(r.location);
    t[@"length"]=@(r.length);
    t[@"quote"]=[text substringWithRange:r];
    if (!t[@"original"]) t[@"original"]=t[@"quote"];
    [t removeObjectForKey:@"lost"];
}
static NSMutableDictionary *message(NSString *text) {
    return [@{@"text":text,@"date":@(NSDate.date.timeIntervalSince1970)} mutableCopy];
}
static BOOL validThread(id t) {
    if (![t isKindOfClass:NSDictionary.class]) return NO;
    for (NSString *key in @[@"id",@"scope",@"quote"])
        if (![t[key] isKindOfClass:NSString.class]) return NO;
    if (![t[@"id"] length] || ![t[@"messages"] isKindOfClass:NSArray.class] || ![t[@"messages"] count]) return NO;
    for (NSString *key in @[@"start",@"length",@"lost",@"resolved",@"task",@"pdfPage",@"cursor",@"question"])
        if (t[key] && ![t[key] isKindOfClass:NSNumber.class]) return NO;
    if (!t[@"start"] || !t[@"length"] || !validRange(anchor(t),NSIntegerMax)) return NO;
    for (NSString *key in @[@"original",@"after",@"due",@"proposal",@"was",@"expected",@"area",@"proposedText",@"oldRTF",@"category",@"pass",@"related",@"decision"])
        if (t[key] && ![t[key] isKindOfClass:NSString.class]) return NO;
    if (t[@"links"] && ![t[@"links"] isKindOfClass:NSArray.class]) return NO;
    for (id link in t[@"links"]) {
        if (![link isKindOfClass:NSDictionary.class] || ![link[@"scope"] isKindOfClass:NSString.class] ||
            ![link[@"quote"] isKindOfClass:NSString.class] || ![link[@"id"] isKindOfClass:NSString.class] ||
            ![link[@"start"] isKindOfClass:NSNumber.class] || ![link[@"length"] isKindOfClass:NSNumber.class] ||
            (link[@"lost"] && ![link[@"lost"] isKindOfClass:NSNumber.class]) || !validRange(anchor(link),NSIntegerMax)) return NO;
    }
    for (id m in t[@"messages"]) {
        if (![m isKindOfClass:NSDictionary.class] || ![m[@"text"] isKindOfClass:NSString.class] ||
            ![m[@"date"] isKindOfClass:NSNumber.class]) return NO;
        if ((m[@"initials"] && ![m[@"initials"] isKindOfClass:NSString.class]) || (m[@"reaction"] && ![m[@"reaction"] isKindOfClass:NSString.class]) ||
            (m[@"edited"] && ![m[@"edited"] isKindOfClass:NSNumber.class])) return NO;
    }
    return YES;
}

// Transform a half-open UTF-16 range across an actual TextKit edit. Insertions
// exactly at the leading/trailing edges belong to the surrounding prose.
// Removing all anchored text keeps the conversation available for reattachment.
static BOOL shiftAnchor(NSMutableDictionary *t, NSRange before, NSUInteger inserted, NSString *text) {
    NSRange old=anchor(t);
    if ([t[@"lost"] boolValue]) {
        NSString *quote=t[@"quote"];
        if (!quote.length || !validRange(old,text.length) || ![[text substringWithRange:old] isEqual:quote]) return NO;
        [t removeObjectForKey:@"lost"];
        return YES;
    }
    NSInteger delta=(NSInteger)inserted-(NSInteger)before.length;
    if (!old.length && t[@"was"] && before.location<old.location) {
        if (NSMaxRange(before)>old.location) { t[@"lost"]=@YES; return YES; }
        t[@"start"]=@((NSInteger)old.location+delta);
        return delta!=0;
    }
    if (!old.length || before.location>=NSMaxRange(old)) return NO;
    if (NSMaxRange(before)<=old.location) {
        if (!delta) return NO;
        t[@"start"]=@((NSInteger)old.location+delta);
        return YES;
    }
    NSUInteger lo=MIN(before.location,old.location);
    NSUInteger hi=NSMaxRange(before)>=NSMaxRange(old) ? before.location+inserted : NSMaxRange(old)+delta;
    if (lo>=hi || hi>text.length) { t[@"lost"]=@YES; return YES; }
    NSRange next=NSMakeRange(lo,hi-lo);
    NSString *quote=t[@"quote"];
    // Whole-file replacements (for example, Replace All) may include a
    // substantial unchanged substring. Recover the original passage first.
    if (before.location<old.location || NSMaxRange(before)>NSMaxRange(old)) {
        NSRange retained=[text rangeOfString:quote options:NSLiteralSearch range:next];
        if (retained.location!=NSNotFound) next=retained;
        else if (before.location<old.location && NSMaxRange(before)>NSMaxRange(old)) {
            t[@"lost"]=@YES; return YES;
        }
    }
    attach(t,t[@"scope"],text,next);
    return YES;
}

// An unfinished reply must never undo edits in the associated document.
@interface BLReviewInput : NSTextView <BLPlainTextMenu>
@property (strong) NSUndoManager *draftUndo;
@end
@implementation BLReviewInput
- (NSUndoManager *)undoManager {
    if (!_draftUndo) _draftUndo=[NSUndoManager new];
    return _draftUndo;
}
@end

@interface BLReviewList : NSView
@end
@implementation BLReviewList
- (BOOL)isFlipped { return YES; }
@end

@interface BLReviewCard : BLReviewList
@property (copy) void (^activate)(void);
@property (copy) NSString *threadID;
@end
@implementation BLReviewCard
- (NSView *)hitTest:(NSPoint)point {
    NSView *hit=[super hitTest:point];
    return !hit || [hit isKindOfClass:NSButton.class] ? hit : self;
}
- (void)mouseDown:(NSEvent *)event { (void)event; if (self.activate) self.activate(); }
- (void)resetCursorRects { [self addCursorRect:self.bounds cursor:NSCursor.pointingHandCursor]; }
- (BOOL)accessibilityPerformPress { if (self.activate) self.activate(); return YES; }
@end

@interface BLReviewButton : BLHoverButton
@property (copy) void (^click)(NSButton *);
@end
@implementation BLReviewButton
- (void)pressed:(id)sender { if (self.click) self.click(sender); }
@end

static BLReviewButton *button(NSString *title,NSString *icon,void (^action)(NSButton *)) {
    BLReviewButton *b=[BLReviewButton new];
    b.click=action; b.target=b; b.action=@selector(pressed:);
    BLUseInterfaceType(b,12); b.toolTip=title;
    [b setAccessibilityLabel:title];
    b.title=icon ? @"" : title;
    if (icon) {
        b.image=[[NSImage imageWithSystemSymbolName:icon accessibilityDescription:title]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:13 weight:NSFontWeightRegular]];
        b.imagePosition=NSImageOnly;
    }
    b.contentTintColor=BLRGB(0x495873);
    return b;
}
static NSTextField *caption(NSView *parent,NSString *s,CGFloat size,NSColor *color,NSRect rect) {
    NSTextField *label=[NSTextField labelWithString:s ?: @""];
    BLUseInterfaceType(label,size);
    label.textColor=color;
    label.lineBreakMode=NSLineBreakByTruncatingTail;
    label.frame=rect;
    [parent addSubview:label];
    return label;
}
static NSString *dateLabel(NSDictionary *m) {
    if (![m[@"date"] doubleValue]) return @"Imported";
    NSDate *d=[NSDate dateWithTimeIntervalSince1970:[m[@"date"] doubleValue]];
    BOOL today=[NSCalendar.currentCalendar isDateInToday:d];
    return [NSDateFormatter localizedStringFromDate:d dateStyle:today ? NSDateFormatterNoStyle : NSDateFormatterShortStyle
        timeStyle:today ? NSDateFormatterShortStyle : NSDateFormatterNoStyle];
}

@interface BLDiscussionPanel () <NSTextViewDelegate,NSSearchFieldDelegate>
@property (strong) NSMutableArray<NSMutableDictionary *> *threads;
@property (strong) NSMutableOrderedSet *migrated;
@property (strong) NSMutableDictionary *round;
@property (copy) NSString *category;
@property (strong) NSMutableDictionary *draft,*selected,*editing;
@property (strong) NSSearchField *search;
@property (strong) NSTextField *titleLabel,*draftLabel;
@property (strong) NSButton *close,*add,*previous,*next,*filter,*post,*cancel;
@property (strong) NSScrollView *scroll,*composeScroll;
@property (strong) NSTextView *input;
@property (strong) BLReviewList *list;
@property (weak,readwrite) NSTextView *source;
@property (copy) NSArray *visibleThreads;
@property (copy) NSString *filterName,*unrecognized;
@property (strong) id clickMonitor;
@property (copy) NSDictionary *pendingAnchors;
@property (strong) NSData *reviewBaseline;
@property (strong) NSUUID *reviewSession;
@property (strong) NSMutableArray *pendingReviews,*typingReview;
@property (strong) NSButton *suggestButton;
@property (strong) NSMutableArray<NSView *> *suggestionMarks;
@property BOOL marked,needsCards,queuedHighlights,replacing;
@property CGFloat previousWidth;
@property BOOL tracking,reviewing,marginLayout;
@property (copy) NSString *lastText;
@property (strong) NSMutableAttributedString *richSource;
@property (strong) NSMutableDictionary *latestEdit;
@property NSTimeInterval lastChange;
- (void)renderCards;
- (void)showThread:(NSMutableDictionary *)t jump:(BOOL)jump;
- (void)highlight;
- (void)save;
- (void)cancelDraft;
- (void)showOptions:(NSButton *)sender thread:(NSMutableDictionary *)t message:(NSMutableDictionary *)m;
- (void)showFilters:(NSButton *)sender;
- (void)step:(NSInteger)direction;
- (void)postComment;
@end

@implementation BLDiscussionPanel
#import "reviewundo.inc"
#import "reviewtools.inc"
#import "suggestions.inc"
#import "exchange.inc"
#import "rounds.inc"
- (BOOL)isFlipped { return YES; }
- (BOOL)locked { return self.readOnly || self.unrecognized.length; }
- (NSUInteger)openCount {
    NSUInteger n=0;
    for (NSDictionary *t in self.threads) if (![t[@"resolved"] boolValue]) n++;
    return n;
}
- (NSString *)encoded {
    if (self.unrecognized) return self.unrecognized;
    BOOL draft=self.draft && self.input.string.length;
    if (!self.threads.count && !self.migrated.count && !draft && !self.tracking && !self.round.count) return nil;
    NSMutableDictionary *object=[@{@"version":@1,@"threads":self.threads,@"legacy":self.migrated.array} mutableCopy];
    if (self.round.count) object[@"reviewRound"]=self.round;
    if (self.tracking) object[@"tracking"]=@YES;
    if (draft) object[@"draft"]=@{@"thread":self.draft,@"text":self.input.string,@"editing":@(self.editing ? (NSInteger)[self.draft[@"messages"] indexOfObjectIdenticalTo:self.editing] : -1)};
    NSData *data=[NSJSONSerialization dataWithJSONObject:object
        options:NSJSONWritingSortedKeys error:NULL];
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
}
- (void)loadJSON:(NSString *)json {
    [self observeSource:nil];
    self.pendingAnchors=nil;
    self.reviewSession=NSUUID.UUID;
    self.pendingReviews=self.typingReview=nil;
    self.threads=[NSMutableArray array];
    self.round=[NSMutableDictionary dictionary]; self.category=nil;
    self.migrated=[NSMutableOrderedSet orderedSet];
    self.selected=self.draft=self.editing=nil;
    self.input.string=@"";
    self.search.stringValue=@"";
    self.filterName=@"Open";
    self.unrecognized=nil; self.tracking=NO; self.latestEdit=nil; self.lastText=nil;
    if (json.length) {
        id data=[NSJSONSerialization JSONObjectWithData:[json dataUsingEncoding:NSUTF8StringEncoding]
            options:NSJSONReadingMutableContainers error:NULL];
        if (![data isKindOfClass:NSDictionary.class] || ![data[@"version"] isEqual:@1] ||
            ![data[@"threads"] isKindOfClass:NSArray.class]) self.unrecognized=json;
        else {
            for (id item in data[@"threads"]) if (!validThread(item)) { self.unrecognized=json; break; }
            if (!self.unrecognized) {
                self.threads=data[@"threads"];
                self.round=checkedRound(data[@"reviewRound"]);
                self.tracking=[data[@"tracking"] isEqual:@YES];
                if ([data[@"draft"] isKindOfClass:NSDictionary.class]) [self resumeDraft:data[@"draft"]];
                if ([data[@"legacy"] isKindOfClass:NSArray.class])
                    for (id key in data[@"legacy"]) if ([key isKindOfClass:NSString.class]) [self.migrated addObject:key];
            }
        }
    }
    self.reviewBaseline=self.reviewSnapshot;
    [self refresh];
}
// The project history stores only the identities and prior link state.
// A subsequent reply or a manual reattachment must survive file restoration.
- (NSDictionary *)anchorsForRemovedFiles:(NSSet<NSString *> *)paths {
    NSMutableDictionary *result=[NSMutableDictionary dictionary];
    for (NSDictionary *thread in [self anchoredThreads]) if (thread[@"id"] && [paths containsObject:thread[@"scope"]])
        result[thread[@"id"]]=@[thread[@"scope"],@([thread[@"lost"] boolValue])];
    return result.copy;
}
- (void)restoreRemovedFileAnchors:(NSDictionary *)anchors {
    BOOL changed=NO;
    for (NSMutableDictionary *thread in [self anchoredThreads]) {
        NSArray *prior=thread[@"id"] ? anchors[thread[@"id"]] : nil;
        if (!prior || ![thread[@"scope"] isEqual:[@"deleted:" stringByAppendingString:prior[0]]]) continue;
        thread[@"scope"]=prior[0];
        thread[@"lost"]=[prior[1] boolValue] ? @YES : nil;
        changed=YES;
    }
    if (changed) [self saveReview:nil withText:YES];
}
- (void)renameScope:(NSString *)oldPath to:(NSString *)newPath {
    if (!oldPath.length) return;
    BOOL changed=NO;
    for (NSMutableDictionary *t in [self anchoredThreads]) {
        NSString *s=t[@"scope"];
        if (![s isEqual:oldPath] && ![s hasPrefix:[oldPath stringByAppendingString:@"/"]]) continue;
        if (newPath) t[@"scope"]=[newPath stringByAppendingString:[s substringFromIndex:oldPath.length]];
        else { t[@"scope"]=[@"deleted:" stringByAppendingString:s]; t[@"lost"]=@YES; }
        changed=YES;
    }
    if (changed) [self saveReview:nil withText:YES];
}
- (NSArray *)anchoredThreads {
    NSMutableArray *all=self.threads.mutableCopy;
    if (self.draft && ![all containsObject:self.draft]) [all addObject:self.draft];
    for (NSDictionary *t in self.threads) if (t[@"links"]) [all addObjectsFromArray:t[@"links"]];
    return all;
}
// TextKit coalesces the inverse edit, too. Restore only anchor coordinates
// once the undo group finishes. Replies and changed review status stay intact.
- (NSDictionary *)positions {
    NSDictionary *scopes=self.ranges();
    NSMutableDictionary *result=[NSMutableDictionary dictionary];
    for (NSDictionary *t in [self anchoredThreads]) {
        if (!scopes[t[@"scope"]]) continue;
        NSMutableDictionary *position=[@{@"start":t[@"start"],@"length":t[@"length"],@"quote":t[@"quote"],
                            @"lost":@([t[@"lost"] boolValue])} mutableCopy];
        if (t[@"messages"]) {
            NSMutableArray *slices=[NSMutableArray array];
            for (NSDictionary *link in t[@"links"]) if ([link[@"movedSlice"] isEqual:@YES]) [slices addObject:link.copy];
            position[@"movedLinks"]=slices;
        }
        result[t[@"id"]]=position;
    }
    return result;
}
- (void)restorePositions:(NSArray *)pair {
    NSUndoManager *undo=self.source.undoManager;
    [[undo prepareWithInvocationTarget:self] restorePositions:pair];
    self.pendingAnchors=pair[undo.isUndoing ? 0 : 1];
}
- (void)finishTextUndo:(NSNotification *)note {
    if (note.object!=self.source.undoManager) return;
    self.typingReview=nil; self.latestEdit=nil;
    if (!self.pendingReviews.count && !self.pendingAnchors) return;
    [self finishReviewChanges];
    NSDictionary *scopes=self.ranges();
    for (NSMutableDictionary *t in [self anchoredThreads]) {
        NSDictionary *position=self.pendingAnchors[t[@"id"]];
        NSValue *block=scopes[t[@"scope"]];
        if (!position || !block) continue;
        NSRange r=anchor(position);
        if (![position[@"lost"] boolValue]) {
            if (!validRange(r,block.rangeValue.length)) continue;
            r.location+=block.rangeValue.location;
            if (![[self.source.string substringWithRange:r] isEqual:position[@"quote"]]) continue;
        }
        if (position[@"movedLinks"]) {
            for (NSDictionary *link in [t[@"links"] copy]) if ([link[@"movedSlice"] isEqual:@YES]) [t[@"links"] removeObjectIdenticalTo:link];
            for (NSDictionary *slice in position[@"movedLinks"]) {
                if (!t[@"links"]) t[@"links"]=[NSMutableArray array];
                [t[@"links"] addObject:slice.mutableCopy];
            }
        }
        for (NSString *key in @[@"start",@"length",@"quote",@"lost"]) t[key]=position[key];
    }
    self.pendingAnchors=nil;
    [self saveReview:nil withText:YES];
}
- (void)trackReorder:(NSArray<NSValue *> *)ranges destination:(NSRange)dest perform:(void (^)(void))apply {
    if (self.locked || (!self.threads.count && !self.draft)) { apply(); return; }
    NSDictionary *before=self.ranges(), *positions=self.positions;
    NSString *source=self.source.string.copy;
    self.replacing=YES;
    @try { apply(); } @finally { self.replacing=NO; }
    NSDictionary *after=self.ranges();
    if ([source isEqual:self.source.string]) return;
    BOOL changed=NO;
    for (NSMutableDictionary *t in self.anchoredThreads) {
        NSString *key=t[@"scope"];
        NSRange r=anchor(t), block=[after[key] rangeValue];
        if (!before[key] || !after[key] || !r.length || [t[@"lost"] boolValue]) continue;
        r.location+=[before[key] rangeValue].location;
        if (!NSIntersectionRange(r,dest).length) continue;
        NSUInteger next=dest.location;
        BOOL found=NO;
        for (NSValue *v in ranges) {
            NSRange old=v.rangeValue;
            if (NSEqualRanges(NSIntersectionRange(old,r),r)) {
                NSRange mapped=NSMakeRange(next+(r.location-old.location),r.length);
                if (validRange(mapped,self.source.string.length) && NSEqualRanges(NSIntersectionRange(block,mapped),mapped)
                    && [[self.source.string substringWithRange:mapped] isEqual:t[@"quote"]]) {
                    t[@"start"]=@(mapped.location-block.location);
                    found=YES;
                }
                break;
            }
            next+=old.length;
        }
        // A selection crossing reordered paragraphs can become disjoint.
        // Preserve the exact pieces, including text outside the moved span.
        if (!found && t[@"messages"] && validRange(r,source.length) && [[source substringWithRange:r] isEqual:t[@"quote"]]) {
            NSMutableArray *parts=[NSMutableArray array];
            NSUInteger newOffset=dest.location,total=0;
            NSMutableArray *order=ranges.mutableCopy;
            if (dest.location) [order insertObject:[NSValue valueWithRange:NSMakeRange(0,dest.location)] atIndex:0];
            if (NSMaxRange(dest)<source.length) [order addObject:[NSValue valueWithRange:NSMakeRange(NSMaxRange(dest),source.length-NSMaxRange(dest))]];
            newOffset=0;
            for (NSValue *v in order) {
                NSRange old=v.rangeValue,hit=NSIntersectionRange(old,r);
                if (hit.length) {
                    NSRange mapped=NSMakeRange(newOffset+(hit.location-old.location),hit.length);
                    if (!validRange(mapped,self.source.string.length) || !NSEqualRanges(NSIntersectionRange(mapped,block),mapped) ||
                        ![[source substringWithRange:hit] isEqual:[self.source.string substringWithRange:mapped]]) break;
                    total+=hit.length;
                    if (parts.count && NSMaxRange([parts.lastObject rangeValue])==mapped.location) {
                        mapped=NSUnionRange([parts.lastObject rangeValue],mapped); [parts removeLastObject];
                    }
                    [parts addObject:[NSValue valueWithRange:mapped]];
                }
                newOffset+=old.length;
            }
            if (total==r.length && parts.count) {
                NSString *text=[self.source.string substringWithRange:block];
                for (NSValue *v in parts) {
                    NSRange piece=v.rangeValue; piece.location-=block.location;
                    NSMutableDictionary *link=t;
                    if (found) {
                        if (!t[@"links"]) t[@"links"]=[NSMutableArray array];
                        link=[@{@"id":NSUUID.UUID.UUIDString,@"movedSlice":@YES} mutableCopy];
                        [t[@"links"] addObject:link];
                    }
                    attach(link,key,text,piece); found=YES;
                }
            }
        }
        if (!found) t[@"lost"]=@YES;
        changed=YES;
    }
    if (changed && ![positions isEqual:self.positions]) {
        [[self.source.undoManager prepareWithInvocationTarget:self] restorePositions:@[positions,self.positions]];
        [self saveReview:nil withText:YES];
    }
}
// Preserve match identity even when a phrase occurs more than once. The
// ranges are in the original text, so later edits can be mapped first.
- (void)trackReplacements:(NSArray<NSValue *> *)hits length:(NSUInteger)length perform:(void (^)(void))apply {
    [self trackReplacements:hits values:nil fixed:length perform:apply];
}
- (void)trackReplacements:(NSArray<NSValue *> *)hits values:(NSArray<NSString *> *)values perform:(void (^)(void))apply {
    [self trackReplacements:hits values:values fixed:0 perform:apply];
}
- (void)trackReplacements:(NSArray<NSValue *> *)hits values:(NSArray<NSString *> *)values fixed:(NSUInteger)fixed perform:(void (^)(void))apply {
    if (self.locked || (!self.tracking && !self.threads.count && !self.draft)) { apply(); return; }
    NSDictionary *before=self.ranges(), *positions=self.positions;
    NSString *original=[self.source.string copy];
    NSAttributedString *formatted=[self.richSource copy];
    self.replacing=YES;
    @try { apply(); } @finally { self.replacing=NO; }
    if ([original isEqual:self.source.string]) return;
    NSDictionary *after=self.ranges();
    BOOL changed=NO;
    for (NSMutableDictionary *t in [self anchoredThreads]) {
        NSString *key=t[@"scope"];
        NSRange initial=anchor(t);
        if (!before[key] || !after[key] || [t[@"lost"] boolValue]) continue;
        NSRange prior=[before[key] rangeValue], current=[after[key] rangeValue];
        if (!initial.length && t[@"was"]) {
            NSUInteger index=hits.count;
            for (NSValue *match in hits.reverseObjectEnumerator) {
                NSUInteger length=values ? values[--index].length : fixed;
                NSRange r=match.rangeValue;
                if (r.location<prior.location) break;
                r.location-=prior.location;
                if (validRange(r,prior.length)) changed=shiftAnchor(t,r,length,@"") || changed;
                if ([t[@"lost"] boolValue]) break;
            }
            continue;
        }
        if (!initial.length) continue;
        if (!validRange(initial,prior.length) || !validRange(current,self.source.string.length)) continue;
        NSUInteger lo=initial.location, hi=NSMaxRange(initial);
        NSUInteger k=hits.count;
        for (NSValue *match in hits.reverseObjectEnumerator) {
            NSUInteger length=values ? values[--k].length : fixed;
            NSRange r=match.rangeValue;
            if (r.location<prior.location) break;
            r.location-=prior.location;
            if (!validRange(r,prior.length) || r.location>=hi) continue;
            if (NSMaxRange(r)<=lo) lo=lo-r.length+length;
            else lo=MIN(lo,r.location);
            hi=NSMaxRange(r)>=hi ? r.location+length : hi-r.length+length;
            if (lo==hi) break;
        }
        if (hi<=lo || hi>current.length) t[@"lost"]=@YES;
        else {
            NSString *newQuote=[self.source.string substringWithRange:NSMakeRange(current.location+lo,hi-lo)];
            if (initial.location==lo && [newQuote isEqual:t[@"quote"]]) continue;
            t[@"start"]=@(lo); t[@"length"]=@(hi-lo); t[@"quote"]=newQuote;
        }
        changed=YES;
    }
    if (self.tracking && !self.reviewing && hits.count<=500) {
        // Ranges belong to the pre-edit document. Map each to its final
        // location so rejecting one change leaves the other matches intact.
        NSInteger offset=0;
        NSString *text=self.source.string;
        for (NSUInteger i=0;i<hits.count;i++) {
            NSRange old=hits[i].rangeValue;
            NSRange result=NSMakeRange((NSInteger)old.location+offset,values ? values[i].length : fixed);
            offset+=(NSInteger)result.length-(NSInteger)old.length;
            if (!validRange(old,original.length) || !validRange(result,text.length) ||
                old.length>50000 || result.length>50000) continue;
            NSString *was=[original substringWithRange:old], *now=[text substringWithRange:result];
            if ([was isEqual:now] || [was containsString:@"\uFFFC"] || [now containsString:@"\uFFFC"]) continue;
            for (NSString *key in before) {
                if (!after[key]) continue;
                NSRange prior=[before[key] rangeValue], current=[after[key] rangeValue];
                if (prior.location>old.location || NSMaxRange(prior)<NSMaxRange(old) ||
                    current.location>result.location || NSMaxRange(current)<NSMaxRange(result) ||
                    !validRange(current,text.length)) continue;
                NSMutableDictionary *t=[@{@"id":NSUUID.UUID.UUIDString,@"original":was,@"was":was,@"expected":now,@"proposedText":now,
                    @"messages":[NSMutableArray arrayWithObject:message([@"Original text\n" stringByAppendingString:was])]} mutableCopy];
                attach(t,key,[text substringWithRange:current],NSMakeRange(result.location-current.location,result.length));
                if (old.length && validRange(old,formatted.length))
                    [self keepOriginal:[formatted attributedSubstringFromRange:old] thread:t];
                [self.threads insertObject:t atIndex:0];
                changed=YES;
                break;
            }
        }
        self.latestEdit=nil;
    }
    if (changed) {
        [[self.source.undoManager prepareWithInvocationTarget:self] restorePositions:@[positions,self.positions]];
        [self saveReview:self.tracking ? @"Suggest Replacements" : nil withText:YES];
    } else [self highlight];
}
- (void)storageEdited:(NSNotification *)note {
    NSTextStorage *store=note.object;
    NSString *prior=self.lastText;
    NSRange reported=store.editedRange;
    NSAttributedString *originalRun=nil;
    if (self.tracking && self.richSource && validRange(reported,store.length)) {
        NSRange old=NSMakeRange(reported.location,(NSInteger)reported.length-store.changeInLength);
        if (validRange(old,self.richSource.length)) {
            if (old.length && (store.editedMask & NSTextStorageEditedCharacters))
                originalRun=[self.richSource attributedSubstringFromRange:old];
            [self.richSource replaceCharactersInRange:old withAttributedString:[store attributedSubstringFromRange:reported]];
        } else self.richSource=[[NSMutableAttributedString alloc] initWithAttributedString:store];
    }
    if (self.tracking && (store.editedMask & NSTextStorageEditedCharacters)) self.lastText=store.string;
    if (self.replacing) return;
    if (!(store.editedMask & NSTextStorageEditedCharacters) || self.locked || (!self.tracking && !self.threads.count && !self.draft)) return;
    NSRange edited=store.editedRange;
    NSInteger delta=store.changeInLength;
    if (!validRange(edited,store.length) || (NSInteger)edited.length<delta) return;
    // TextKit can expand editedRange to include the rest of a formatted
    // paragraph. Preserve the actual selection and ignore unchanged runs.
    if (self.tracking && prior && validRange(NSMakeRange(edited.location,(NSInteger)edited.length-delta),prior.length)) {
        NSRange old=NSMakeRange(edited.location,(NSInteger)edited.length-delta), selected=self.source.selectedRange;
        NSUInteger head=0,tail=0,common=MIN(old.length,edited.length);
        while (tail<common && [prior characterAtIndex:NSMaxRange(old)-tail-1]==[store.string characterAtIndex:NSMaxRange(edited)-tail-1]) tail++;
        while (head<common-tail && [prior characterAtIndex:old.location+head]==[store.string characterAtIndex:edited.location+head]) head++;
        if (selected.location>=old.location && NSMaxRange(selected)<=NSMaxRange(old) &&
            selected.location-old.location<=head && NSMaxRange(old)-NSMaxRange(selected)<=tail) {
            head=selected.location-old.location; tail=NSMaxRange(old)-NSMaxRange(selected);
        }
        if (head && head<old.length && CFStringIsSurrogateLowCharacter([prior characterAtIndex:old.location+head])) head--;
        if (tail && CFStringIsSurrogateLowCharacter([prior characterAtIndex:NSMaxRange(old)-tail])) tail--;
        edited=NSMakeRange(edited.location+head,edited.length-head-tail);
        if (originalRun && validRange(NSMakeRange(head,old.length-head-tail),originalRun.length))
            originalRun=[originalRun attributedSubstringFromRange:NSMakeRange(head,old.length-head-tail)];
    }
    NSDictionary *previousEdit=self.latestEdit.copy;
    NSDictionary *scopes=self.ranges();
    BOOL changed=NO;
    NSMutableDictionary *texts=[NSMutableDictionary dictionary];
    for (NSMutableDictionary *t in [self anchoredThreads]) {
        NSValue *v=scopes[t[@"scope"]];
        if (!v) continue;
        NSRange block=v.rangeValue;
        if (edited.location<block.location || NSMaxRange(edited)>NSMaxRange(block) || !validRange(block,store.length)) continue;
        NSRange old=NSMakeRange(edited.location-block.location,(NSInteger)edited.length-delta);
        if (!texts[t[@"scope"]]) texts[t[@"scope"]]=[store.string substringWithRange:block];
        NSString *quote=t[@"quote"];
        BOOL wasLost=[t[@"lost"] boolValue];
        if (!shiftAnchor(t,old,edited.length,texts[t[@"scope"]])) continue;
        changed=YES;
        if (wasLost!=[t[@"lost"] boolValue] || ![quote isEqual:t[@"quote"]]) self.needsCards=YES;
    }
    BOOL suggested=self.tracking && !self.reviewing && prior && !self.source.undoManager.isUndoing && !self.source.undoManager.isRedoing &&
        [self recordEdit:edited old:prior current:store.string delta:delta blocks:scopes previous:previousEdit formatted:originalRun];
    changed=changed || suggested;
    if (changed && !self.reviewing) [self checkpointReview:suggested ? @"Suggest Edit" : nil withText:YES];
    // Never ask TextKit to lay out glyphs while it is processing the edit.
    if (changed && self.change) self.change(self.encoded);
    if (self.queuedHighlights) return;
    self.queuedHighlights=YES;
    dispatch_async(dispatch_get_main_queue(),^{
        self.queuedHighlights=NO;
        if (self.needsCards) { self.needsCards=NO; [self refresh]; }
        else [self highlight];
    });
}
- (void)clearHighlights {
    [self clearSuggestionMarks];
    if (!self.marked) return;
    self.marked=NO;
    NSLayoutManager *layout=self.source.layoutManager;
    for (NSUInteger i=0;i<self.source.string.length;) {
        NSRange r;
        NSColor *old=[layout temporaryAttribute:markKey atCharacterIndex:i effectiveRange:&r];
        if (r.location==NSNotFound || NSMaxRange(r)<=i) break;
        if (old) {
            NSColor *bg=[layout temporaryAttribute:NSBackgroundColorAttributeName atCharacterIndex:i effectiveRange:NULL];
            if ([old isEqual:bg]) [layout removeTemporaryAttribute:NSBackgroundColorAttributeName forCharacterRange:r];
            NSNumber *line=[layout temporaryAttribute:NSUnderlineStyleAttributeName atCharacterIndex:i effectiveRange:NULL];
            if ([line isEqual:@(NSUnderlineStyleSingle|NSUnderlinePatternDash)] || [line isEqual:@(NSUnderlineStyleDouble|NSUnderlinePatternDash)])
                [layout removeTemporaryAttribute:NSUnderlineStyleAttributeName forCharacterRange:r];
            if ([old isEqual:BLRGB(0xD3F3E3)]) {
                [layout removeTemporaryAttribute:NSUnderlineStyleAttributeName forCharacterRange:r];
                [layout removeTemporaryAttribute:NSUnderlineColorAttributeName forCharacterRange:r];
            } else if ([old isEqual:BLRGB(0xFFE1E1)]) {
                [layout removeTemporaryAttribute:NSStrikethroughStyleAttributeName forCharacterRange:r];
                [layout removeTemporaryAttribute:NSStrikethroughColorAttributeName forCharacterRange:r];
            }
            [layout removeTemporaryAttribute:markKey forCharacterRange:r];
        }
        i=NSMaxRange(r);
    }
}
- (void)importLegacyNotes {
    if (self.locked || !self.source.string.length) return;
    NSTextStorage *storage=self.source.textStorage;
    NSDictionary *scopes=self.ranges();
    NSMutableArray *legacy=[NSMutableArray array];
    [storage enumerateAttribute:NSToolTipAttributeName inRange:NSMakeRange(0,storage.length) options:0
        usingBlock:^(NSString *value,NSRange r,BOOL *stop) {
            (void)stop;
            if (![value isKindOfClass:NSString.class] || !value.length) return;
            [legacy addObject:[NSValue valueWithRange:r]];
            for (NSString *key in scopes) {
                NSRange block=[scopes[key] rangeValue];
                if (!NSIntersectionRange(block,r).length || [self.migrated containsObject:key]) continue;
                NSRange part=NSIntersectionRange(block,r); part.location-=block.location;
                NSMutableDictionary *msg=message(value);
                msg[@"date"]=@0;
                NSMutableDictionary *t=[@{@"id":NSUUID.UUID.UUIDString,@"messages":[NSMutableArray arrayWithObject:msg]} mutableCopy];
                attach(t,key,[storage.string substringWithRange:block],part);
                [self.threads addObject:t];
            }
        }];
    if (!legacy.count) return;
    for (NSValue *v in legacy) [storage removeAttribute:NSToolTipAttributeName range:v.rangeValue];
    NSMutableDictionary *attrs=self.source.typingAttributes.mutableCopy;
    [attrs removeObjectForKey:NSToolTipAttributeName];
    self.source.typingAttributes=attrs;
    [self.migrated addObjectsFromArray:scopes.allKeys];
    self.reviewBaseline=self.reviewSnapshot;
    if (self.change) self.change(self.encoded);
}
- (void)reviewScrolled:(NSNotification *)note {
    (void)note;
    if (!self.marginLayout && !self.threads.count) return;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(reflowMargin) object:nil];
    [self performSelector:@selector(reflowMargin) withObject:nil afterDelay:.09];
}
- (void)reflowMargin {
    [self placeSuggestionMarks];
    if (self.marginLayout && !self.hiddenOrHasHiddenAncestor) [self renderCards];
}
- (void)observeSource:(NSTextView *)view {
    if (self.source!=view) {
        [NSNotificationCenter.defaultCenter removeObserver:self name:NSViewBoundsDidChangeNotification object:nil];
        [NSNotificationCenter.defaultCenter removeObserver:self name:NSViewFrameDidChangeNotification object:nil];
        if (view) {
            view.postsFrameChangedNotifications=YES;
            [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(reviewScrolled:) name:NSViewFrameDidChangeNotification object:view];
        }
        NSClipView *clip=view.enclosingScrollView.contentView;
        if (clip) {
            clip.postsBoundsChangedNotifications=YES;
            [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(reviewScrolled:) name:NSViewBoundsDidChangeNotification object:clip];
        }
        [self clearHighlights];
        [NSNotificationCenter.defaultCenter removeObserver:self name:NSTextStorageDidProcessEditingNotification object:nil];
        self.source=view; self.latestEdit=nil; self.typingReview=nil;
        [self resetSuggestionSource];
        if (view) [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(storageEdited:)
            name:NSTextStorageDidProcessEditingNotification object:view.textStorage];
    }
    if (view.richText) [self importLegacyNotes];
    [self refresh];
}
- (void)highlight {
    [self clearHighlights];
    if (!self.source || (!self.threads.count && !self.draft)) return;
    NSDictionary *ranges=self.ranges();
    // Paint suggestions last, so overlapping comment highlights can't
    // hide the change or leave its temporary underline behind on resolution.
    NSMutableArray *marks=[NSMutableArray array], *edits=[NSMutableArray array];
    for (NSDictionary *t in self.anchoredThreads) [(t[@"was"] || t[@"proposal"] ? edits : marks) addObject:t];
    [marks addObjectsFromArray:edits];
    for (NSDictionary *t in marks) {
        NSValue *value=ranges[t[@"scope"]];
        if (!value || [self hiddenPass:t] || [t[@"lost"] boolValue] || [t[@"resolved"] boolValue]) continue;
        NSRange block=value.rangeValue, r=anchor(t);
        if (!r.length || !validRange(r,block.length) || !validRange(block,self.source.string.length)) continue;
        r.location+=block.location;
        NSColor *color=(!self.hidden && (t==self.selected || t==self.draft)) ? BLRGB(0xFFDA80) : [self passColor:t[@"pass"]];
        BOOL edit=t[@"was"] || t[@"proposal"];
        if (edit) color=BLRGB(t[@"was"] ? 0xD3F3E3 : 0xFFE1E1);
        [self.source.layoutManager addTemporaryAttributes:@{NSBackgroundColorAttributeName:color,markKey:color} forCharacterRange:r];
        if (edit) {
            [self.source.layoutManager addTemporaryAttributes:t[@"was"] ?
                @{NSUnderlineStyleAttributeName:@(NSUnderlineStyleSingle),NSUnderlineColorAttributeName:BLRGB(0x147A51)} :
                @{NSStrikethroughStyleAttributeName:@(NSUnderlineStyleSingle),NSStrikethroughColorAttributeName:BLRGB(0xBD4049)}
                forCharacterRange:r];
        } else if ([NSUserDefaults.standardUserDefaults boolForKey:@"BLReviewPatterns"])
            [self.source.layoutManager addTemporaryAttribute:NSUnderlineStyleAttributeName value:@(([t[@"task"] boolValue] ? NSUnderlineStyleDouble : NSUnderlineStyleSingle)|NSUnderlinePatternDash) forCharacterRange:r];
        self.marked=YES;
    }
    [self placeSuggestionMarks];
}
- (void)openAt:(NSUInteger)offset {
    if (!self.threads.count || self.draft || !self.source || offset>=self.source.string.length) return;
    NSDictionary *ranges=self.ranges();
    for (NSMutableDictionary *t in self.threads) {
        NSValue *block=ranges[t[@"scope"]];
        if (!block || [t[@"resolved"] boolValue] || [t[@"lost"] boolValue]) continue;
        NSRange r=anchor(t); r.location+=block.rangeValue.location;
        if (!NSLocationInRange(offset,r)) continue;
        if (self.hidden) self.command(@"open");
        self.filterName=@"Open"; self.search.stringValue=@"";
        [self showThread:t jump:NO];
        break;
    }
}
- (void)dealloc {
    if (_clickMonitor) [NSEvent removeMonitor:_clickMonitor];
    [NSNotificationCenter.defaultCenter removeObserver:self];
}


- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    self.hidden=YES;
    self.wantsLayer=YES;
    self.layer.backgroundColor=BLRGB(0xF7F8FA).CGColor;
    __weak BLDiscussionPanel *me=self;
    self.titleLabel=caption(self,@"Comments",16,ink(),NSZeroRect);
    self.close=button(@"Close comments",@"xmark",^(NSButton *b){ (void)b; me.command(@"close"); });
    self.add=button(@"New comment (⌥⌘M)",@"plus.bubble",^(NSButton *b){ (void)b; me.command(@"comment"); });
    self.add.contentTintColor=BLAccent();
    self.suggestButton=button(@"Suggest edits",nil,^(NSButton *b){ [me toggleSuggesting:b]; });
    [self addSubview:self.suggestButton];
    self.previous=button(@"Previous comment",@"chevron.up",^(NSButton *b){ (void)b; [me step:-1]; });
    self.next=button(@"Next comment",@"chevron.down",^(NSButton *b){ (void)b; [me step:1]; });
    self.filter=button(@"Filter comments",@"chevron.down",^(NSButton *b){ [me showFilters:b]; });
    self.filter.imagePosition=NSImageRight;
    self.search=[BLPanelSearchField new]; self.search.placeholderString=@"Search comments";
    BLUseInterfaceType(self.search,12);
    [self.search setAccessibilityLabel:@"Search comments"];
    self.search.delegate=self; self.search.sendsSearchStringImmediately=YES;
    BLStyleInput(self.search);
    self.scroll=[NSScrollView new];
    self.scroll.drawsBackground=NO;
    self.scroll.hasVerticalScroller=YES;
    self.scroll.scrollerStyle=NSScrollerStyleOverlay;
    self.scroll.autohidesScrollers=YES;
    self.list=[BLReviewList new]; self.scroll.documentView=self.list;
    self.composeScroll=[NSScrollView new];
    self.composeScroll.hasVerticalScroller=YES;
    self.composeScroll.scrollerStyle=NSScrollerStyleOverlay;
    self.composeScroll.autohidesScrollers=YES;
    self.composeScroll.wantsLayer=YES;
    self.composeScroll.layer.cornerRadius=9;
    self.composeScroll.layer.borderColor=BLAccent().CGColor;
    self.composeScroll.layer.borderWidth=1;
    self.input=[[BLReviewInput alloc] initWithFrame:NSMakeRect(0,0,265,64)];
    self.input.delegate=self;
    self.input.richText=NO; self.input.allowsUndo=YES;
    self.input.textContainerInset=NSMakeSize(7,9);
    self.input.autoresizingMask=NSViewWidthSizable;
    self.input.font=[NSFont systemFontOfSize:13]; self.input.textColor=ink();
    [self.input setAccessibilityLabel:@"Comment text"];
    self.composeScroll.documentView=self.input;
    self.draftLabel=caption(self,@"",12,muted(),NSZeroRect);
    self.post=BLActionButton(@"Comment",self,@selector(postComment),YES);
    self.post.toolTip=@"Post (⌘Return)";
    self.cancel=BLActionButton(@"Cancel",self,@selector(cancelDraft),NO);
    for (NSView *v in @[self.previous,self.next,self.close,self.add,self.filter,self.search,self.scroll,
        self.composeScroll,self.cancel,self.post]) [self addSubview:v];
    [self loadJSON:nil];
    for (NSNotificationName name in @[NSUndoManagerDidUndoChangeNotification,NSUndoManagerDidRedoChangeNotification])
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(finishTextUndo:) name:name object:nil];
    self.clickMonitor=[NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown handler:^NSEvent *(NSEvent *e){
        NSTextView *view=me.source;
        if (!me.marked || me.draft || view.hiddenOrHasHiddenAncestor || e.window!=view.window ||
            e.clickCount!=1 || (e.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask & ~NSEventModifierFlagCapsLock)) return e;
        NSPoint p=[view convertPoint:e.locationInWindow fromView:nil];
        NSView *canvas=view.window.contentView;
        if (!NSPointInRect(p,view.visibleRect) ||
            [canvas hitTest:[canvas.superview convertPoint:e.locationInWindow fromView:nil]]!=view) return e;
        NSPoint origin=view.textContainerOrigin;
        p.x-=origin.x; p.y-=origin.y;
        NSUInteger g=[view.layoutManager glyphIndexForPoint:p inTextContainer:view.textContainer];
        if (g>=view.layoutManager.numberOfGlyphs || !NSPointInRect(p,[view.layoutManager boundingRectForGlyphRange:NSMakeRange(g,1)
            inTextContainer:view.textContainer])) return e;
        NSUInteger offset=[view.layoutManager characterIndexForGlyphAtIndex:g];
        dispatch_async(dispatch_get_main_queue(),^{
            if (view==me.source && !view.selectedRange.length) [me openAt:offset];
        });
        return e;
    }];
    return self;
}
- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    [lineColor() setFill];
    NSRectFill(NSMakeRect(0,0,1,NSHeight(self.bounds)));
    NSRectFill(NSMakeRect(1,NSMinY(self.scroll.frame)-1,NSWidth(self.bounds)-1,1));
}
- (void)layout {
    [super layout];
    CGFloat w=NSWidth(self.bounds), h=NSHeight(self.bounds);
    if (w<100 || h<50) return;
    self.titleLabel.frame=NSMakeRect(16,15,w-145,22);
    self.close.frame=NSMakeRect(w-40,11,29,28);
    self.add.frame=NSMakeRect(w-74,11,30,28);
    self.next.frame=NSMakeRect(w-105,11,27,28);
    self.previous.frame=NSMakeRect(w-132,11,27,28);
    BOOL compact=h<265 && self.draft;
    self.search.hidden=self.filter.hidden=compact;
    self.search.frame=NSMakeRect(13,49,w-125,30);
    self.filter.frame=NSMakeRect(w-106,50,94,28);
    self.suggestButton.hidden=compact || self.locked;
    self.suggestButton.frame=NSMakeRect(13,85,w-26,27);
    CGFloat y=compact ? 46 : self.locked ? 92 : 120;
    for (NSView *v in @[self.draftLabel,self.composeScroll,self.post,self.cancel]) v.hidden=!self.draft;
    CGFloat height=self.draft ? MAX(38,MIN(92,h-130)) : 0;
    self.draftLabel.frame=NSMakeRect(16,h-height-87,w-32,19);
    self.composeScroll.frame=NSMakeRect(13,h-height-61,w-26,height);
    self.post.frame=NSMakeRect(w-114,h-49,101,34);
    self.cancel.frame=NSMakeRect(w-200,h-49,77,34);
    self.scroll.frame=NSMakeRect(1,y,w-1,MAX(0,h-y-(self.draft ? height+97 : 0)));
    if (self.previousWidth!=w) { self.previousWidth=w; [self renderCards]; }
    self.needsDisplay=YES;
}
- (void)controlTextDidChange:(NSNotification *)note {
    if (note.object==self.search) { [self renderCards]; [self.list scrollPoint:NSZeroPoint]; }
}
- (void)textDidChange:(NSNotification *)note {
    (void)note; self.post.enabled=clean(self.input.string).length>0;
    if (self.draft && self.change && !self.locked) self.change(self.encoded);
}
- (void)updateSourceAnchor:(NSMutableDictionary *)t {
    NSString *scope=self.defaultScope() ?: @"";
    NSDictionary *map=self.ranges();
    NSRange selection=self.source.selectedRange;
    for (NSString *key in map) {
        NSRange block=[map[key] rangeValue];
        if (selection.location<block.location || NSMaxRange(selection)>NSMaxRange(block) ||
            !validRange(block,self.source.string.length)) continue;
        if (!selection.length && block.length && selection.location<NSMaxRange(block)) {
            NSRange word=[self.source selectionRangeForProposedRange:selection granularity:NSSelectByWord];
            if (validRange(word,self.source.string.length) && clean([self.source.string substringWithRange:word]).length)
                selection=NSIntersectionRange(block,word);
        }
        selection.location-=block.location;
        attach(t,key,[self.source.string substringWithRange:block],selection);
        return;
    }
    attach(t,scope,@"",NSMakeRange(0,0));
}
- (void)begin:(NSMutableDictionary *)t editing:(NSMutableDictionary *)m {
    if (self.locked) return;
    if (self.draft && self.input.string.length && (self.draft!=t || self.editing!=m)) {
        [self.window makeFirstResponder:self.input]; NSBeep(); return;
    }
    self.editing=m; self.draft=t;
    BOOL reply=[self.threads containsObject:t];
    self.selected=reply ? t : nil;
    NSString *quote=compact(t[@"quote"]);
    self.draftLabel.stringValue=m ? @"Edit message" : reply ? @"Reply to thread" :
        quote.length ? [@"“" stringByAppendingFormat:@"%@”",quote] : self.scopeName(t[@"scope"]) ?: @"Document comment";
    self.post.title=m ? @"Save" : reply ? @"Reply" : @"Comment";
    [self.post setAccessibilityLabel:self.post.title];
    self.input.string=m[@"text"] ?: @"";
    self.post.enabled=self.input.string.length>0;
    [self refresh]; [self layoutSubtreeIfNeeded];
    [self.window makeFirstResponder:self.input];
    [self.input.undoManager removeAllActions];
    self.input.selectedRange=NSMakeRange(self.input.string.length,0);
    BLReveal(self.composeScroll,0,5);
}
- (void)compose {
    if (self.draft) { [self.window makeFirstResponder:self.input]; return; }
    NSMutableDictionary *t=[@{@"id":NSUUID.UUID.UUIDString,@"messages":[NSMutableArray array]} mutableCopy];
    [self updateSourceAnchor:t];
    [self begin:t editing:nil];
}
- (void)cancelDraft {
    self.draft=self.editing=nil;
    self.input.string=@"";
    [self save];
    if (self.source) [self.window makeFirstResponder:self.source];
}
- (void)postComment {
    NSString *text=clean(self.input.string);
    if (!text.length || !self.draft || self.locked) return;
    NSMutableDictionary *t=self.draft;
    NSString *action=self.editing ? @"Edit Comment" : [t[@"messages"] count] ? @"Reply" : @"Add Comment";
    if (self.editing) {
        self.editing[@"text"]=text; self.editing[@"edited"]=@YES;
    } else {
        [t[@"messages"] addObject:message(text)];
        if (![self.threads containsObject:t]) [self.threads insertObject:t atIndex:0];
    }
    self.selected=t; self.draft=self.editing=nil; self.input.string=@"";
    self.search.stringValue=@"";
    self.filterName=[t[@"resolved"] boolValue] ? @"Resolved" : @"Open";
    [self saveReview:action withText:NO]; [self layoutSubtreeIfNeeded];
    [self showThread:t jump:NO];
    if (self.source) [self.window makeFirstResponder:self.source];
}
- (void)save {
    [self saveReview:@"Change Comment" withText:NO];
}
- (void)refresh {
    [self highlight];
    self.add.enabled=!self.locked;
    self.suggestButton.enabled=!self.locked && (self.source.editable || self.tracking);
    self.suggestButton.title=self.tracking ? @"Suggesting  ·  Stop" : @"Suggest edits";
    self.suggestButton.toolTip=self.tracking ? @"Return to normal editing" : @"Keep typed changes for review";
    [self.suggestButton setAccessibilityLabel:self.suggestButton.title];
    ((BLHoverButton *)self.suggestButton).emphasized=self.tracking;
    self.suggestButton.contentTintColor=self.tracking ? BLRGB(0x147A51) : BLAccent();
    self.titleLabel.stringValue=self.openCount ? [NSString stringWithFormat:@"Comments  %lu",self.openCount] : @"Comments";
    self.needsLayout=YES;
    if (!self.hidden) [self renderCards];
}
- (BOOL)handleShortcut:(NSEvent *)event {
    NSEventModifierFlags f=event.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagOption|NSEventModifierFlagShift|NSEventModifierFlagControl);
    if (self.hidden) return NO;
    if (self.draft && self.window.firstResponder==self.input && f==NSEventModifierFlagCommand && (event.keyCode==36 || event.keyCode==76)) {
        [self postComment]; return YES;
    }
    if (!f && event.keyCode==53) {
        if (self.draft) [self cancelDraft];
        else if (self.search.stringValue.length) { self.search.stringValue=@""; [self renderCards]; }
        else self.command(@"close");
        return YES;
    }
    return NO;
}
- (NSArray<NSDictionary *> *)reviewMarkers {
    // Do not exclude hidden, unlinked or resolved comments from the outline.
    NSMutableDictionary *order=[NSMutableDictionary dictionary];
    NSUInteger position=0;
    for (NSString *scope in self.scopeOrder ? self.scopeOrder() : @[]) order[scope]=@(position++);
    NSArray *sorted=[self.threads sortedArrayUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
        NSInteger i=[order[a[@"scope"]] ?: @(NSIntegerMax) integerValue], j=[order[b[@"scope"]] ?: @(NSIntegerMax) integerValue];
        if (i!=j) return i<j ? NSOrderedAscending : NSOrderedDescending;
        return [a[@"start"] compare:b[@"start"]];
    }];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *t in sorted) {
        NSString *scope=t[@"pdfPage"] ? [NSString stringWithFormat:@"PDF page %@",t[@"pdfPage"]] :
            (self.scopeName ? self.scopeName(t[@"scope"]) : nil) ?: @"Body";
        NSString *place=[t[@"lost"] boolValue] ? @"Unlinked" : t[@"pdfPage"] ? scope :
            [NSString stringWithFormat:@"%@, character %lu",scope,anchor(t).location+1];
        NSMutableArray *text=[NSMutableArray array];
        if (t[@"was"]) {
            [text addObject:[NSString stringWithFormat:@"Before\n%@\nAfter\n%@",[t[@"was"] length] ? t[@"was"] : @"(empty)",
                [t[@"expected"] length] ? t[@"expected"] : @"(empty)"]];
        } else if ([t[@"quote"] length]) [text addObject:[@"Passage\n" stringByAppendingString:t[@"quote"]]];
        for (NSDictionary *m in t[@"messages"]) {
            if (t[@"was"] && m==[t[@"messages"] firstObject]) continue;
            [text addObject:m[@"text"]];
        }
        NSString *kind=t[@"was"] ? @"Tracked edit" : t[@"area"] ? @"Area comment" : @"Comment";
        NSString *heading=[NSString stringWithFormat:@"%@%@, %@",[t[@"resolved"] boolValue] ? @"Resolved " : @"",kind,place];
        [rows addObject:@{@"id":t[@"id"],@"heading":heading,@"text":[text componentsJoinedByString:@"\n\n"]}];
    }
    return rows;
}
- (void)openReviewMarker:(NSString *)identity {
    for (NSMutableDictionary *t in self.threads) if ([t[@"id"] isEqual:identity]) {
        if (![self matches:t]) { self.filterName=@"All"; self.search.stringValue=@""; }
        [self showThread:t jump:YES];
        // Move the insertion/selection point too, so VoiceOver follows it.
        if (!t[@"area"] && ![t[@"lost"] boolValue]) {
            NSValue *block=self.ranges()[t[@"scope"]];
            NSRange r=anchor(t);
            if (block && validRange(r,block.rangeValue.length)) {
                r.location+=block.rangeValue.location;
                if (validRange(r,self.source.string.length)) {
                    [self.window makeFirstResponder:self.source];
                    self.source.selectedRange=r;
                    [self.source scrollRangeToVisible:r];
                }
            }
        }
        return;
    }
}
- (void)showThread:(NSMutableDictionary *)t jump:(BOOL)jump {
    self.selected=t;
    if (jump && t[@"area"] && ![t[@"lost"] boolValue]) {
        [self inspectArea:t editing:NO];
    } else if (jump && ![t[@"lost"] boolValue]) {
        NSValue *block=self.ranges()[t[@"scope"]];
        if (!block && self.navigate(t[@"scope"])) block=self.ranges()[t[@"scope"]];
        NSRange r=anchor(t);
        if (block && validRange(r,block.rangeValue.length)) {
            r.location+=block.rangeValue.location;
            [self.source scrollRangeToVisible:r];
            if (r.length) [self.source showFindIndicatorForRange:r];
            if (NSWidth(self.superview.bounds)<680) self.command(@"close");
        }
    }
    [self refresh];
    for (BLReviewCard *card in self.list.subviews) if ([card isKindOfClass:BLReviewCard.class] && [card.threadID isEqual:t[@"id"]]) {
        [self.list scrollRectToVisible:card.frame];
        break;
    }
}
- (void)step:(NSInteger)direction {
    NSInteger count=self.visibleThreads.count;
    if (!count) return;
    NSInteger index=[self.visibleThreads indexOfObject:self.selected];
    NSInteger next=index==NSNotFound ? (direction>0 ? 0 : count-1) : (index+direction+count)%count;
    [self showThread:self.visibleThreads[next] jump:YES];
}
- (void)showFilters:(NSButton *)sender {
    NSMenu *menu=[NSMenu new];
    for (NSString *name in @[@"Open",@"Queue",@"Resolved",@"All",@"Tasks",@"Overdue",@"Today",@"Later",@"Suggestions",@"Unlinked"]) {
        NSMenuItem *item=[menu addItemWithTitle:name action:@selector(filterChosen:) keyEquivalent:@""];
        item.target=self; item.state=[self.filterName isEqual:name];
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Review rounds" action:nil keyEquivalent:@""].submenu=self.roundMenu;
    for (NSString *title in @[@"Align with text",@"Review report…"]) {
        NSMenuItem *i=[menu addItemWithTitle:title action:@selector(reviewOption:) keyEquivalent:@""];
        i.target=self; i.state=[title hasPrefix:@"Align"] && self.marginLayout;
    }
    [BLGlassMenu show:menu below:sender];
}
- (void)filterChosen:(NSMenuItem *)item {
    self.category=nil; self.filterName=item.title;
    [self renderCards]; [self.list scrollPoint:NSZeroPoint];
}
- (BOOL)matches:(NSDictionary *)t {
    if ([self hiddenPass:t] || (self.category && ![t[@"category"] isEqual:self.category])) return NO;
    BOOL resolved=[t[@"resolved"] boolValue];
    if ([@[@"Overdue",@"Today",@"Later"] containsObject:self.filterName] && (resolved || ![self.filterName isEqual:[self dueGroup:t]])) return NO;
    if ([self.filterName isEqual:@"Suggestions"] && ((!t[@"was"] && !t[@"proposal"]) || resolved)) return NO;
    if ((([self.filterName isEqual:@"Open"] || [self.filterName isEqual:@"Queue"]) && resolved) || ([self.filterName isEqual:@"Resolved"] && !resolved) ||
        ([self.filterName isEqual:@"Tasks"] && ![t[@"task"] boolValue]) ||
        ([self.filterName isEqual:@"Unlinked"] && ![t[@"lost"] boolValue])) return NO;
    NSString *query=clean(self.search.stringValue);
    if (!query.length || [t[@"quote"] localizedStandardContainsString:query] ||
        [self.scopeName(t[@"scope"]) localizedStandardContainsString:query]) return YES;
    for (NSDictionary *m in t[@"messages"]) if ([m[@"text"] localizedStandardContainsString:query]) return YES;
    return NO;
}


- (void)showOptions:(NSButton *)sender thread:(NSMutableDictionary *)t message:(NSMutableDictionary *)m {
    NSMenu *menu=[NSMenu new];
    BOOL first=m==[t[@"messages"] firstObject];
    void (^item)(NSMenu *,NSString *,NSString *)=^(NSMenu *target,NSString *title,NSString *action) {
        NSMenuItem *option=[target addItemWithTitle:title action:@selector(option:) keyEquivalent:@""];
        option.target=self; option.identifier=action; option.representedObject=@[t,m];
    };
    item(menu,@"Copy text",@"copy");
    if (self.locked) { [BLGlassMenu show:menu below:sender]; return; }
    item(menu,first ? @"Edit comment" : @"Edit reply",@"edit");
    NSMenu *reactions=[NSMenu new];
    for (NSString *icon in @[@"👍",@"❤️",@"💡",@"👏",@"👀",@"✅"]) {
        item(reactions,icon,@"react");
        reactions.itemArray.lastObject.state=[m[@"reaction"] isEqual:icon];
    }
    if (m[@"reaction"]) item(reactions,@"Remove reaction",@"removeReaction");
    [menu addItemWithTitle:@"React" action:nil keyEquivalent:@""].submenu=reactions;
    if (first) {
        [menu addItem:NSMenuItem.separatorItem];
        NSMenu *extra=[NSMenu new];
        [menu addItemWithTitle:@"Review tools" action:nil keyEquivalent:@""].submenu=extra;
        item(extra,@"Category…",@"xcategory"); item(extra,@"Review pass…",@"xpass");
        item(extra,[t[@"question"] boolValue] ? @"Remove reader question" : @"Mark as reader question",@"xquestion");
        item(extra,@"Link discussion…",@"xlink");
        if (t[@"related"]) item(extra,@"Open related discussion",@"xvisit");
        if (!t[@"was"]) { item(extra,@"Combine with…",@"xmerge"); item(extra,@"Decline with reason…",@"xdecline"); }
        item(menu,[t[@"task"] boolValue] ? @"Remove from tasks" : @"Mark as task",@"task");
        if (!t[@"was"] || [t[@"resolved"] boolValue])
            item(menu,[t[@"resolved"] boolValue] ? @"Reopen" : @"Resolve",@"resolve");
        if (self.source.selectedRange.length) {
            item(menu,@"Attach to selection",@"attach");
            item(menu,@"Link another selection",@"link");
        }
        if ([t[@"links"] count]) item(menu,@"Next linked passage",@"cycle");
        if (t[@"area"] || [t[@"quote"] isEqual:@"\uFFFC"]) item(menu,t[@"area"] ? @"Resize marked area…" : @"Mark a figure area…",@"area");
        item(menu,@"Set due date…",@"due");
        if (t[@"due"]) item(menu,@"Clear due date",@"undue");
        if (!t[@"was"] && [t[@"quote"] length] && ![t[@"resolved"] boolValue] && ![t[@"lost"] boolValue]) item(menu,@"Suggest replacement…",@"suggest");
        if (t[@"proposal"] && ![t[@"resolved"] boolValue]) item(menu,@"Review suggestion…",@"apply");
        if (t[@"was"] && ![t[@"resolved"] boolValue]) {
            item(menu,@"Review edit…",@"decision");
            item(menu,@"Accept edit",@"resolve"); item(menu,@"Review and reject edit…",@"reject");
        }
        item(menu,@"Compare passages…",@"compare");
    }
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,first ? @"Delete thread…" : @"Delete reply…",@"delete");
    [BLGlassMenu show:menu below:sender];
}
- (void)resolve:(NSMutableDictionary *)t {
    if (self.locked) return;
    t[@"resolved"]=@(![t[@"resolved"] boolValue]);
    if ([t[@"resolved"] boolValue]) t[@"after"]=t[@"quote"];
    self.latestEdit=nil;
    if (self.draft==t) { self.draft=self.editing=nil; self.input.string=@""; }
    self.selected=nil;
    NSString *action=[t[@"resolved"] boolValue] ? @"Resolve Comment" : @"Reopen Comment";
    if ([t[@"resolved"] boolValue] && (t[@"was"] || t[@"proposal"]))
        action=(t[@"was"] ? self.reviewing : !self.reviewing) ? @"Reject Suggestion" : @"Accept Suggestion";
    [self saveReview:action withText:self.reviewing];
}
- (void)option:(NSMenuItem *)item {
    NSMutableDictionary *t=item.representedObject[0],*m=item.representedObject[1];
    if (![self.threads containsObject:t]) return;
    NSString *key=item.identifier;
    if ([key isEqual:@"copy"]) {
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setString:m[@"text"] forType:NSPasteboardTypeString];
        return;
    }
    if (self.locked) return;
    if ([key hasPrefix:@"x"]) { [self threadTools:key thread:t]; return; }
    if ([self handleReview:key thread:t]) return;
    if ([key isEqual:@"delete"]) {
        BOOL first=m==[t[@"messages"] firstObject];
        BLConfirmDeletion(self.window,first ? @"Delete this thread?" : @"Delete this reply?",
            first ? @"This removes the comment and its replies from the draft." : @"The rest of the thread will stay in place.",
            @"Delete",^{
                if (self.draft==t && (first || m==self.editing)) [self cancelDraft];
                if (first) { [self.threads removeObjectIdenticalTo:t]; if (self.selected==t) self.selected=nil; }
                else [t[@"messages"] removeObjectIdenticalTo:m];
                [self saveReview:first ? @"Delete Comment" : @"Delete Reply" withText:NO];
            });
        return;
    }
    if ([key isEqual:@"edit"]) { [self begin:t editing:m]; return; }
    if ([key isEqual:@"resolve"]) { [self resolve:t]; return; }
    if ([key isEqual:@"attach"]) [self updateSourceAnchor:t];
    if ([key isEqual:@"task"]) t[@"task"]=@(![t[@"task"] boolValue]);
    if ([key isEqual:@"react"]) m[@"reaction"]=[m[@"reaction"] isEqual:item.title] ? nil : item.title;
    if ([key isEqual:@"removeReaction"]) [m removeObjectForKey:@"reaction"];
    [self save];
}
- (BLReviewCard *)cardFor:(NSMutableDictionary *)t width:(CGFloat)w {
    BLReviewCard *card=[BLReviewCard new];
    BOOL resolved=[t[@"resolved"] boolValue], task=[t[@"task"] boolValue], chosen=t==self.selected;
    __weak BLDiscussionPanel *me=self;
    card.activate=^{ [me showThread:t jump:YES]; };
    card.threadID=t[@"id"];
    card.wantsLayer=YES;
    card.layer.cornerRadius=13; card.layer.cornerCurve=kCACornerCurveContinuous;
    card.layer.backgroundColor=pageColor().CGColor;
    card.layer.borderWidth=chosen ? 1.25 : 1;
    card.layer.borderColor=BLRGB(chosen ? 0x85ACEA : 0xDFE4EC).CGColor;
    CGFloat y=12;
    NSString *scope=t[@"pdfPage"] ? [NSString stringWithFormat:@"PDF page %@",t[@"pdfPage"]] : t[@"area"] ? @"Figure area" : self.scopeName(t[@"scope"]);
    BOOL changed=t[@"original"] && ![t[@"original"] isEqual:t[@"quote"]];
    BOOL suggestion=t[@"was"] || t[@"proposal"];
    if (task || resolved || t[@"category"] || t[@"pass"] || scope.length || changed || t[@"was"] || t[@"proposal"] || [t[@"lost"] boolValue]) {
        NSMutableArray *parts=[NSMutableArray array];
        if (t[@"category"]) [parts addObject:t[@"category"]];
        if (t[@"pass"]) [parts addObject:t[@"pass"]];
        if ([t[@"question"] boolValue]) [parts addObject:@"Question"];
        if (task) [parts addObject:t[@"due"] ? [NSString stringWithFormat:@"%@ · %@",[self dueGroup:t],t[@"due"]] : @"Task"];
        if (suggestion) [parts addObject:@"Suggestion"];
        else if (changed) [parts addObject:@"Text changed"];
        if (resolved) [parts addObject:suggestion && t[@"after"] ?
            ([t[@"after"] isEqual:t[@"proposedText"] ?: t[@"proposal"]] ? @"Accepted" : @"Rejected") : @"Resolved"];
        if (scope.length) [parts addObject:scope];
        if ([t[@"lost"] boolValue]) [parts addObject:@"Unlinked"];
        caption(card,[parts componentsJoinedByString:@"  ·  "],11,resolved ? BLRGB(0x25745E) : muted(),NSMakeRect(14,y,w-28,16));
        y+=22;
    }
    if (suggestion) y=[self addSuggestion:t to:card at:y width:w];
    else if ([t[@"quote"] length]) {
        NSView *line=[NSView new]; line.frame=NSMakeRect(14,y+1,3,16);
        line.wantsLayer=YES; line.layer.cornerRadius=1.5;
        line.layer.backgroundColor=BLRGB(resolved ? 0xC7D1DB : 0xEFB952).CGColor;
        [card addSubview:line];
        NSString *s=[compact(t[@"quote"]) stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@"Image"];
        caption(card,s,12,muted(),NSMakeRect(24,y,w-38,18)).toolTip=s;
        y+=27;
    }
    for (NSMutableDictionary *m in t[@"messages"]) {
        BOOL first=m==[t[@"messages"] firstObject];
        if (t[@"proposal"] && [m[@"text"] isEqual:[@"Suggested text\n" stringByAppendingString:t[@"proposal"]]]) continue;
        if (!first) {
            NSView *line=[[NSView alloc] initWithFrame:NSMakeRect(14,y,w-28,1)];
            line.wantsLayer=YES; line.layer.backgroundColor=lineColor().CGColor;
            [card addSubview:line]; y+=9;
        }
        NSImageView *avatar=[NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"person.fill"
            accessibilityDescription:@"You"]];
        avatar.imageScaling=NSImageScaleNone;
        avatar.frame=NSMakeRect(14,y,25,25); avatar.wantsLayer=YES;
        avatar.layer.cornerRadius=12.5; avatar.layer.backgroundColor=BLRGB(0xE4EDFC).CGColor;
        avatar.contentTintColor=BLRGB(0x426AB0); [card addSubview:avatar];
        caption(card,m[@"initials"] ?: @"You",13,ink(),NSMakeRect(47,y+4,30,18));
        NSString *when=[dateLabel(m) stringByAppendingString:m[@"edited"] ? @"  ·  edited" : @""];
        NSTextField *stamp=caption(card,when,11,muted(),NSMakeRect(80,y+5,MAX(1,w-151),16));
        stamp.toolTip=[NSDateFormatter localizedStringFromDate:[NSDate dateWithTimeIntervalSince1970:[m[@"date"] doubleValue]]
            dateStyle:NSDateFormatterMediumStyle timeStyle:NSDateFormatterShortStyle];
        BLReviewButton *more=button(@"More options",@"ellipsis",^(NSButton *b){ [me showOptions:b thread:t message:m]; });
        more.frame=NSMakeRect(w-36,y-1,26,26); [card addSubview:more];
        if (first && !self.locked && (resolved || !suggestion)) {
            NSButton *resolve=button(resolved ? @"Reopen thread" : t[@"was"] ? @"Accept edit" : @"Resolve thread",resolved ? @"arrow.uturn.backward" : @"checkmark",
                ^(NSButton *b){ (void)b; [me resolve:t]; });
            resolve.frame=NSMakeRect(w-64,y-1,26,26); [card addSubview:resolve];
        }
        y+=33;
        if (first && t[@"was"] && ![m[@"edited"] boolValue] && !m[@"reaction"]) continue;
        NSTextField *body=[NSTextField wrappingLabelWithString:m[@"text"]];
        body.font=[NSFont systemFontOfSize:13*BLInterfaceScale()]; body.textColor=ink();
        body.preferredMaxLayoutWidth=w-28;
        CGFloat h=MAX(18,ceil(body.intrinsicContentSize.height)+1);
        body.frame=NSMakeRect(14,y,w-28,h); [card addSubview:body]; y+=h+10;
        if (m[@"reaction"]) {
            BLReviewButton *reaction=button(m[@"reaction"],nil,^(NSButton *b){
                (void)b; if (!me.locked) { [m removeObjectForKey:@"reaction"]; [me save]; }
            });
            reaction.emphasized=YES;
            reaction.frame=NSMakeRect(13,y-3,36,23); [card addSubview:reaction]; y+=28;
        }
    }
    if (!self.locked && !resolved) {
        NSButton *reply=button(@"Reply",nil,^(NSButton *b){ (void)b; [me begin:t editing:nil]; });
        reply.image=[NSImage imageWithSystemSymbolName:@"arrowshape.turn.up.left" accessibilityDescription:nil];
        reply.imagePosition=NSImageLeft; reply.contentTintColor=BLAccent();
        reply.frame=NSMakeRect(8,y-5,70,26); [card addSubview:reply];
        if (suggestion) {
            NSButton *accept=button(@"Accept",nil,^(NSButton *b){ (void)b; [me decideSuggestion:t accept:YES]; });
            NSButton *reject=button(@"Reject",nil,^(NSButton *b){ (void)b; [me decideSuggestion:t accept:NO]; });
            accept.frame=NSMakeRect(w-77,y-5,67,26); reject.frame=NSMakeRect(w-144,y-5,64,26);
            accept.contentTintColor=BLRGB(0x147A51); reject.contentTintColor=BLRGB(0xA73C41);
            accept.enabled=reject.enabled=![t[@"lost"] boolValue] && (!t[@"expected"] || [t[@"expected"] isEqual:t[@"quote"]]);
            if (!accept.enabled) accept.toolTip=reject.toolTip=@"The original passage has changed.";
            [card addSubview:accept]; [card addSubview:reject];
        }
        y+=21;
    }
    [card setAccessibilityLabel:[NSString stringWithFormat:@"Go to comment. %@",[t[@"messages"] firstObject][@"text"]]];
    card.frame=NSMakeRect(11,0,w,y+9);
    return card;
}
- (void)renderCards {
    CGFloat w=NSWidth(self.bounds)-23;
    if (w<160) return;
    self.filter.title=[self.filterName stringByAppendingString:@"  "];
    self.list.subviews=@[];
    NSMutableArray *visible=[NSMutableArray array];
    CGFloat y=11;
    __block NSUInteger stack=0;
    __block BLReviewCard *top=nil;
    void (^finishStack)(void)=^{
        if (stack<2 || !top) return;
        NSTextField *badge=caption(top,[NSString stringWithFormat:@"%lu nearby",stack],10,BLAccent(),NSMakeRect(w-79,5,70,16));
        badge.alignment=NSTextAlignmentCenter; badge.drawsBackground=YES; badge.backgroundColor=BLSelection();
        badge.wantsLayer=YES; badge.layer.cornerRadius=6;
        badge.toolTip=@"Comments stacked beside overlapping passages";
    };
    for (NSMutableDictionary *t in [self orderedThreads]) {
        if (![self matches:t]) continue;
        [visible addObject:t];
        BLReviewCard *card=[self cardFor:t width:w];
        if (self.marginLayout) {
            CGFloat at=[self marginY:t];
            if (!top || !at || y<=at) { finishStack(); stack=0; top=at ? card : nil; }
            if (top) stack++;
            y=MAX(y,at);
        }
        [card setFrameOrigin:NSMakePoint(11,y)];
        [self.list addSubview:card];
        y+=NSHeight(card.frame)+10;
    }
    finishStack();
    self.visibleThreads=visible;
    self.previous.enabled=self.next.enabled=visible.count>0;
    if (!visible.count && !self.draft) {
        BOOL filtered=self.threads.count || self.search.stringValue.length;
        NSImageView *symbol=[NSImageView imageViewWithImage:[[NSImage imageWithSystemSymbolName:filtered ? @"text.magnifyingglass" : @"bubble.left.and.bubble.right"
            accessibilityDescription:nil] imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:24 weight:NSFontWeightLight]]];
        symbol.frame=NSMakeRect(11,44,w,36); symbol.contentTintColor=BLRGB(0x8091AD);
        [self.list addSubview:symbol];
        NSString *title=self.unrecognized ? @"Comments unavailable" : filtered ? @"No matching comments" : @"No comments yet";
        caption(self.list,title,14,ink(),NSMakeRect(11,92,w,20)).alignment=NSTextAlignmentCenter;
        if (!self.locked) {
            NSString *instruction=filtered ? @"Try another filter or search." : self.tracking ? @"Type in the document to suggest changes." : @"Select text and press ⌥⌘M to comment.";
            caption(self.list,instruction,12,muted(),NSMakeRect(11,118,w,18)).alignment=NSTextAlignmentCenter;
        }
        y=151;
    }
    self.list.frame=NSMakeRect(0,0,w+22,y);
}
@end

