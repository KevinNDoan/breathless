#import "counts.h"
#import "editor.h"
#import "glass.h"

NSUInteger BLTextCount(NSString *text, NSInteger metric) {
    __block NSUInteger count = 0;
    NSStringEnumerationOptions unit = metric == 0 ? NSStringEnumerationByWords :
        metric == 3 ? NSStringEnumerationByParagraphs : NSStringEnumerationByComposedCharacterSequences;
    if (metric != 2) unit |= NSStringEnumerationSubstringNotRequired;
    [text enumerateSubstringsInRange:NSMakeRange(0,text.length) options:unit usingBlock:^(NSString *word, NSRange r, NSRange enclosing, BOOL *stop) {
        (void)r; (void)enclosing; (void)stop;
        if (metric != 2 || ![NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[word characterAtIndex:0]]) count++;
    }];
    return count;
}

@implementation BLDocumentCounter
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.target = self;
        self.action = @selector(showOptions:);
        self.font = [NSFont systemFontOfSize:12];
        self.image = [[NSImage imageWithSystemSymbolName:@"chevron.down" accessibilityDescription:nil]
            imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:10 weight:NSFontWeightRegular]];
        self.imagePosition = NSImageRight;
        self.contentTintColor = muted();
        self.layer.borderColor = BLRGB(0xD9DFE7).CGColor;
        self.layer.borderWidth = 1;
        self.toolTip = @"Choose what to count";
        _metric = MIN(3,MAX(0,[NSUserDefaults.standardUserDefaults integerForKey:@"CounterMetric"]));
        _shown = [NSUserDefaults.standardUserDefaults boolForKey:@"ShowDocumentCounter"];
        [self refreshBackground];
    }
    return self;
}
- (void)refreshBackground {
    self.layer.backgroundColor = (self.hovering ? BLRGB(0xEAF1FF) : NSColor.whiteColor).CGColor;
}
- (void)setShown:(BOOL)shown {
    _shown = shown;
    [NSUserDefaults.standardUserDefaults setBool:shown forKey:@"ShowDocumentCounter"];
    [self refresh];
    self.superview.needsLayout = YES;
}
- (NSString *)sample {
    NSRange r = self.writing.selectedRange;
    if (!r.length || NSMaxRange(r)>self.writing.string.length) r = NSMakeRange(0,self.writing.string.length);
    return [[self.writing textWithoutListMarkersInRange:r] stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@""];
}
- (NSString *)labelFor:(NSInteger)i sample:(NSString *)sample {
    NSUInteger n = BLTextCount(sample,i);
    NSString *unit = (n == 1 ? @[@"word",@"character",@"character without spaces",@"paragraph"] :
        @[@"words",@"characters",@"characters without spaces",@"paragraphs"])[i];
    return [NSString stringWithFormat:@"%@ %@%@",[NSNumberFormatter localizedStringFromNumber:@(n) numberStyle:NSNumberFormatterDecimalStyle],
        unit,self.writing.selectedRange.length ? @" selected" : @""];
}
- (void)refresh {
    if (!self.shown) return;
    NSString *title = [self labelFor:self.metric sample:self.sample];
    if ([self.title isEqual:title]) return;
    self.title = title;
    [self setAccessibilityLabel:title];
    self.superview.needsLayout = YES;
}
- (void)pick:(NSMenuItem *)sender {
    if (sender.tag < 0) self.shown = NO;
    else {
        self.metric = sender.tag;
        [NSUserDefaults.standardUserDefaults setInteger:self.metric forKey:@"CounterMetric"];
        [self refresh];
    }
}
- (void)showOptions:(id)sender {
    (void)sender;
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Document statistics"];
    NSString *text = self.sample;
    for (NSInteger i=0;i<4;i++) {
        NSMenuItem *item = [menu addItemWithTitle:[self labelFor:i sample:text] action:@selector(pick:) keyEquivalent:@""];
        item.target = self;
        item.tag = i;
        item.state = self.metric==i;
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSMenuItem *hide = [menu addItemWithTitle:@"Hide Count" action:@selector(pick:) keyEquivalent:@""];
    hide.target = self;
    hide.tag = -1;
    [BLGlassMenu show:menu at:NSMakePoint(0,self.flipped ? 0 : NSHeight(self.bounds)) inView:self];
}
@end
