#import "editor.h"
#import "texcompiler.h"
#import "appearance.h"
#import "glass.h"

// A PDF attachment keeps the formula sharp when resized or printed.
// Its editable TeX source lives in a private RTFD member.
@interface BLEquationPanel : NSPanel <NSTextFieldDelegate>
@property (nonatomic,strong) BLTeXCompiler *compiler;
@property (nonatomic,strong) NSTextField *input, *status;
@property (nonatomic,strong) NSImageView *preview;
@property (nonatomic,strong) NSButton *insert;
@property (nonatomic,strong) NSData *result;
@property (nonatomic) NSUInteger generation;
@property (nonatomic,copy) NSArray<NSValue *> *slots;
@property NSInteger slot;
@property NSUInteger previousLength;
@end

@implementation BLEquationPanel
- (instancetype)initWithWidth:(CGFloat)width source:(NSString *)source {
    self = [super initWithContentRect:NSMakeRect(0,0,width,268) styleMask:NSWindowStyleMaskTitled
                              backing:NSBackingStoreBuffered defer:NO];
    if (!self) return nil;
    self.titlebarAppearsTransparent = YES;
    self.titleVisibility = NSWindowTitleHidden;
    self.backgroundColor = pageColor();
    self.title = source ? @"Edit equation" : @"Insert equation";
    _compiler = [BLTeXCompiler new];
    NSTextField *heading = [NSTextField labelWithString:self.title];
    heading.font = [NSFont systemFontOfSize:18];
    heading.frame = NSMakeRect(18,224,width-36,26);
    _input = [NSTextField textFieldWithString:source ?: @""];
    _input.placeholderString = @"\\frac{a}{b} + \\sqrt{x}";
    _input.usesSingleLineMode = YES;
    _input.font = [NSFont monospacedSystemFontOfSize:14 weight:NSFontWeightRegular];
    _input.frame = NSMakeRect(20,182,width-40,29);
    BLStyleInput(_input);
    _input.delegate = self;
    [_input setAccessibilityLabel:@"LaTeX math"];
    self.initialFirstResponder = _input;
    _preview = [NSImageView new];
    _preview.frame = NSMakeRect(20,103,width-40,68);
    _preview.imageScaling = NSImageScaleProportionallyDown;
    _status = [NSTextField wrappingLabelWithString:@"Enter LaTeX math without dollar signs."];
    _status.frame = NSMakeRect(18,55,width-36,39);
    _status.font = [NSFont systemFontOfSize:12];
    _status.textColor = muted();
    NSButton *fragments = BLActionButton(@"Fragments  ⌄",self,@selector(fragments:),NO);
    fragments.frame = NSMakeRect(width-146,220,126,31);
    fragments.toolTip = @"Insert a template and use Tab to move between fields.";
    NSButton *cancel = BLActionButton(@"Cancel",self,@selector(cancelOperation:),NO);
    cancel.keyEquivalent = @"\e";
    cancel.frame = NSMakeRect(width-212,13,91,32);
    _insert = BLActionButton(source ? @"Update" : @"Insert",self,@selector(accept:),YES);
    _insert.frame = NSMakeRect(width-117,13,102,32);
    _insert.keyEquivalent = @"\r";
    _insert.enabled = NO;
    for (NSView *item in @[heading,_input,_preview,_status,cancel,_insert,fragments]) [self.contentView addSubview:item];
    return self;
}
- (void)fragments:(NSButton *)button {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Equation fragments"];
    NSArray *templates = @[
        @[@"Fraction", @"\\frac{«a»}{«b»}"], @[@"Radical", @"\\sqrt[«n»]{«x»}"],
        @[@"Superscript and subscript", @"«x»_{«i»}^{«2»}"],
        @[@"Sum", @"\\sum_{«i=1»}^{«n»} «x_i»"], @[@"Product",@"\\prod_{«i=1»}^{«n»} «x_i»"],
        @[@"Definite integral",@"\\int_{«a»}^{«b»} «f(x)»\\,\\mathrm{d}«x»"],
        @[@"Limit",@"\\lim_{«x»\\to «0»} «f(x)»"],
        @[@"Matrix", @"\\begin{pmatrix}«a»&«b»\\\\«c»&«d»\\end{pmatrix}"],
        @[@"Piecewise", @"\\begin{cases}«x» & «x\\ge0»\\\\«-x» & «x<0»\\end{cases}"],
        @[@"Vector", @"\\vec{«v»}"], @[@"Text",@"\\text{«where»}"]];
    for (NSArray *pair in templates) {
        NSMenuItem *item = [menu addItemWithTitle:pair[0] action:@selector(insertFragment:) keyEquivalent:@""];
        item.target = self;
        item.representedObject = pair[1];
    }
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Save current expression" action:@selector(saveFragment:) keyEquivalent:@""].target=self;
    NSArray *snippets = [NSUserDefaults.standardUserDefaults stringArrayForKey:@"BLEquationFragments"];
    if (snippets.count) {
        NSMenu *remove = [[NSMenu alloc] initWithTitle:@"Delete saved fragment"];
        for (NSString *source in snippets) {
            NSMenuItem *item = [menu addItemWithTitle:source action:@selector(insertFragment:) keyEquivalent:@""];
            item.target = self;
            item.representedObject = source;
            item.tag = 1;
            NSMenuItem *del = [remove addItemWithTitle:source action:@selector(saveFragment:) keyEquivalent:@""];
            del.target = self;
            del.representedObject = source;
        }
        [menu addItemWithTitle:remove.title action:nil keyEquivalent:@""].submenu = remove;
    }
    [BLGlassMenu show:menu below:button];
}
- (void)saveFragment:(NSMenuItem *)item {
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    NSMutableArray *saved = [prefs stringArrayForKey:@"BLEquationFragments"].mutableCopy ?: [NSMutableArray array];
    NSString *expression = item.representedObject ?: self.input.stringValue;
    if (!expression.length) { NSBeep(); return; }
    [saved removeObject:expression];
    if (!item.representedObject) [saved insertObject:expression atIndex:0];
    [prefs setObject:saved forKey:@"BLEquationFragments"];
}
- (void)insertFragment:(NSMenuItem *)item {
    [self makeFirstResponder:self.input];
    NSText *edit = self.input.currentEditor;
    NSRange range = edit.selectedRange;
    NSString *source = item.representedObject;
    NSMutableArray *slots = [NSMutableArray array];
    NSMutableString *fragment = [NSMutableString string];
    if (item.tag) [fragment appendString:source];
    else for (NSString *piece in [source componentsSeparatedByString:@"«"]) {
        NSRange end = [piece rangeOfString:@"»"];
        if (end.length) {
            [slots addObject:[NSValue valueWithRange:NSMakeRange(range.location+fragment.length,end.location)]];
            [fragment appendString:[piece stringByReplacingCharactersInRange:end withString:@""]];
        } else [fragment appendString:piece];
    }
    self.slots = nil;
    [edit insertText:fragment];
    self.previousLength = edit.string.length;
    self.slots = slots;
    self.slot = 0;
    if (slots.count) {
        edit.selectedRange = [slots[0] rangeValue];
        self.status.stringValue = @"Use Tab or Shift-Tab to move between fields.";
    }
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)command {
    if (control != self.input || !self.slots.count ||
        (command!=@selector(insertTab:) && command!=@selector(insertBacktab:))) return NO;
    self.slot += command==@selector(insertTab:) ? 1 : -1;
    if (self.slot < 0 || self.slot >= (NSInteger)self.slots.count) { self.slots=nil; return NO; }
    view.selectedRange = self.slots[self.slot].rangeValue;
    return YES;
}
- (void)controlTextDidChange:(NSNotification *)note {
    (void)note;
    if (self.slots.count) {
        NSText *edit = self.input.currentEditor;
        NSInteger delta = (NSInteger)edit.string.length - (NSInteger)self.previousLength;
        NSRange slot = self.slots[self.slot].rangeValue;
        if ((NSInteger)slot.length + delta < 0 || edit.selectedRange.location < slot.location ||
            edit.selectedRange.location > NSMaxRange(slot)+delta) self.slots=nil;
        else {
            NSMutableArray *changed = self.slots.mutableCopy;
            for (NSUInteger i=self.slot; i<changed.count; i++) {
                NSRange r = [changed[i] rangeValue];
                if (i==(NSUInteger)self.slot) r.length+=delta;
                else r.location+=delta;
                changed[i] = [NSValue valueWithRange:r];
            }
            self.previousLength = edit.string.length;
            self.slots = changed;
        }
    }
    ++self.generation;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(render) object:nil];
    [self.compiler cancel];
    self.result = nil;
    self.preview.image = nil;
    self.insert.enabled = NO;
    self.status.textColor = muted();
    self.status.toolTip = nil;
    self.status.stringValue = @"Enter LaTeX math without dollar signs.";
    if (self.input.stringValue.length)
        [self performSelector:@selector(render) withObject:nil afterDelay:0.4 inModes:@[NSRunLoopCommonModes]];
}
- (void)render {
    if (!self.input.stringValue.length) return;
    NSUInteger request = ++self.generation;
    self.status.stringValue = @"Typesetting…";
    NSString *source = [NSString stringWithFormat:
        @"\\documentclass[12pt]{article}\n\\usepackage{amsmath,amssymb}\n"
        @"\\begin{document}\n\\setbox0=\\hbox{$\\displaystyle\n%@\n$}\n"
        @"\\pdfpagewidth=\\dimexpr\\wd0+4pt\\relax\n"
        @"\\pdfpageheight=\\dimexpr\\ht0+\\dp0+4pt\\relax\n"
        @"\\pdfhorigin=2pt\\pdfvorigin=2pt\\shipout\\box0\n\\end{document}\n",self.input.stringValue];
    __weak BLEquationPanel *weak = self;
    [self.compiler compileFiles:@{@"formula.tex":[source dataUsingEncoding:NSUTF8StringEncoding]}
        main:@"formula.tex" engine:@"pdfLaTeX" completion:^(NSData *pdf, NSString *log) {
        BLEquationPanel *panel = weak;
        if (!panel || panel.generation != request) return;
        NSImage *image = pdf ? [[NSImage alloc] initWithData:pdf] : nil;
        if (image.isValid && image.size.width > 0 && image.size.height > 0) {
            panel.result = pdf;
            panel.insert.enabled = YES;
            image.size = NSMakeSize(image.size.width*1.7,image.size.height*1.7);
            panel.preview.image = image;
            panel.status.stringValue = @"Double-click the equation in the document to edit it.";
        } else {
            panel.status.textColor = BLRGB(0xA13737);
            panel.status.stringValue = [log containsString:@"Couldn’t find"] ? @"The pdfLaTeX compiler is missing. Check the app installation." :
                @"Check the formula, including braces and command names.";
            for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
                if ([line containsString:@"formula.tex:"]) { panel.status.stringValue = line; break; }
            }
            panel.status.toolTip = log;
        }
    }];
}
- (void)accept:(id)sender {
    (void)sender;
    if (self.result) [self.sheetParent endSheet:self returnCode:NSModalResponseOK];
}
- (void)cancelOperation:(id)sender {
    (void)sender;
    ++self.generation;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(render) object:nil];
    [self.compiler cancel];
    [self.sheetParent endSheet:self returnCode:NSModalResponseCancel];
}
@end

void BLEditEquation(BLWritingView *editor) {
    if (!editor.editable || !editor.window || editor.window.attachedSheet) return;
    [BLGlassMenu close];
    NSString *source = editor.hasSelectedImage ? editor.currentAttributes[@"BLEquation"] : nil;
    BLEquationPanel *sheet = [[BLEquationPanel alloc] initWithWidth:MIN(512,NSWidth(editor.window.contentView.bounds)-18)
                                                            source:source];
    [editor.window beginSheet:sheet completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK && sheet.result)
            [editor insertEquation:sheet.result source:sheet.input.stringValue];
    }];
    [sheet.input selectText:nil];
    [sheet render];
}
