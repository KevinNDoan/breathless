// Exercise actual sheets offscreen without starting a modal session or
// writing the scale setting into the user's preferences domain.
@interface BLScaleHost : NSWindow
@property (nonatomic,strong) NSWindow *captured;
@end
@implementation BLScaleHost
- (void)beginSheet:(NSWindow *)sheet completionHandler:(void (^)(NSModalResponse))handler {
    (void)handler; self.captured=sheet;
}
@end

static void checkInterfaceType(BLController *c) {
    NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
    NSDictionary *original=[defaults volatileDomainForName:NSArgumentDomain];
    NSSize initial=c.window.contentView.bounds.size;
    NSAttributedString *before=c.writing.textStorage.copy;
    NSFont *code=[c.tex valueForKeyPath:@"source.font"];
    BLScaleHost *host=[[BLScaleHost alloc] initWithContentRect:NSMakeRect(0,0,360,470)
        styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    for (NSNumber *n in @[@.95,@1,@1.10,@1.2]) {
        CGFloat size=n.doubleValue;
        NSMutableDictionary *arguments=original.mutableCopy ?: [NSMutableDictionary dictionary];
        arguments[@"BLInterfaceScale"]=n;
        [defaults removeVolatileDomainForName:NSArgumentDomain];
        [defaults setVolatileDomain:arguments forName:NSArgumentDomain];
        for (NSNumber *width in @[@360,@1440]) {
            NSSize bounds=NSMakeSize(width.doubleValue,560);
            [host setContentSize:bounds];
            [c.window setContentSize:bounds]; [c.window.contentView layoutSubtreeIfNeeded];
            CGFloat zoom=c.writingScroll.magnification;
            [c rescaleChrome]; [c updateLayout]; [c.window.contentView layoutSubtreeIfNeeded];
            [c rescaleChrome]; [c.window.contentView layoutSubtreeIfNeeded];
            checkWindowStrip(c);
            check(fabs(c.titleField.font.pointSize-15*size)<.01 && fabs(c.saveLabel.font.pointSize-12*size)<.01 &&
                  fabs(c.counter.font.pointSize-12*size)<.01,@"Title, status and count scale once");
            NSFont *hint=[c.browser.search.placeholderAttributedString attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL];
            check(fabs(c.browser.search.font.pointSize-14*size)<.01 && fabs(hint.pointSize-14*size)<.01,@"Search and hint use the selected scale");
            BLBrowser *library=[[BLBrowser alloc] initWithTarget:c]; library.frame=NSMakeRect(0,0,bounds.width,bounds.height);
            [library layoutSubtreeIfNeeded];
            NSView *import=[library valueForKey:@"import"],*create=[library valueForKey:@"create"];
            check(NSContainsRect(library.bounds,library.search.superview.frame) && NSContainsRect(library.bounds,create.frame) &&
                !NSIntersectsRect(library.search.superview.frame,import.frame) && !NSIntersectsRect(import.frame,create.frame),
                @"Library commands fit beside or below scaled search");
            check(fabs([[c.tex valueForKeyPath:@"position.font"] pointSize]-12*size)<.01 &&
                  fabs([[c.book valueForKeyPath:@"editorStatus.font"] pointSize]-12*size)<.01,@"Source and manuscript captions");
            check([code isEqual:[c.tex valueForKeyPath:@"source.font"]] && [before isEqualToAttributedString:c.writing.textStorage] &&
                  fabs(c.writingScroll.magnification-zoom)<.001,@"Scale leaves rich text, source font and document zoom intact");
            for (NSButton *menu in c.menuButtons) {
                check(fabs(menu.font.pointSize-13*size)<.01,@"Menus follow the interface scale");
                if (!menu.hidden) check(NSContainsRect(c.windowBar.bounds,menu.frame) &&
                    NSWidth(menu.frame)>=[menu.title sizeWithAttributes:@{NSFontAttributeName:menu.font}].width,@"Scaled menus fit or overflow");
            }
            NSTextField *points=[c.formatBar valueForKey:@"sizeField"];
            check(fabs(points.font.pointSize-13*size)<.01 && (points.hidden ||
                NSContainsRect(c.formatBar.bounds,points.frame)),@"Formatting controls adapt to toolbar width");
            for (NSView *control in c.formatBar.subviews) if (!control.hidden)
                check(NSContainsRect(c.formatBar.bounds,control.frame),@"Visible toolbar controls stay in bounds");
            BLProjectForm(host,@"Settings",@[@[@"name",@"Name",@"River"],@[@"flag",@"Include notes",@YES]],@"Save",^(NSDictionary *v){(void)v;});
            NSDictionary *fields=[host.captured valueForKey:@"fields"];
            NSTextField *name=fields[@"name"];NSButton *toggle=fields[@"flag"];
            check(fabs(name.font.pointSize-13*size)<.01 && fabs(toggle.font.pointSize-13*size)<.01 &&
                [name.stringValue isEqual:@"River"] && !NSIntersectsRect(name.frame,toggle.frame) &&
                NSContainsRect(name.superview.bounds,name.frame) && NSWidth(host.captured.contentView.bounds)<=bounds.width,@"Scale project form and preserve input");
            NSMutableAttributedString *report=[NSMutableAttributedString new];BLReportLine(report,@"Revision",@"Details",nil);
            check(fabs([[report attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] pointSize]-14*size)<.01 &&
                fabs([[report attribute:NSFontAttributeName atIndex:report.length-1 effectiveRange:NULL] pointSize]-12*size)<.01,
                @"Scale report captions");
            BLRevisionPreview(host,@"The document at this revision",before,^{});
            BOOL proof=NO;
            for (NSView *child in host.captured.contentView.subviews) {
                check(NSContainsRect(host.captured.contentView.bounds,child.frame),@"Revision controls fit the sheet");
                if ([child isKindOfClass:NSScrollView.class]) {
                    NSTextView *view=((NSScrollView *)child).documentView;
                    proof=[view.textStorage isEqualToAttributedString:before];
                }
            }
            check(proof,@"Revision preview keeps authored formatting");
        }
    }
    [defaults removeVolatileDomainForName:NSArgumentDomain];
    if (original) [defaults setVolatileDomain:original forName:NSArgumentDomain];
    [c.window setContentSize:initial];[c rescaleChrome];[c updateLayout];[c.window.contentView layoutSubtreeIfNeeded];
    puts("Interface type scales at four sizes on narrow and wide windows without changing documents or zoom.");
}

