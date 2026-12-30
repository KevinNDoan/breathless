@interface BLGlassMenu (TeXWritingFixture)
- (NSEvent *)handleEvent:(NSEvent *)event;
@end

@interface BLTeXTestApplication : BLApplication
@property (weak) NSWindow *testWindow;
@end
@implementation BLTeXTestApplication
- (NSWindow *)keyWindow { return self.testWindow ?: [super keyWindow]; }
@end

static BLGlassMenu *texCompletions(BLTeXEditor *editor) {
    NSView *last=editor.window.contentView.subviews.lastObject;
    return [last isKindOfClass:BLGlassMenu.class] && [last valueForKey:@"completionSource"]==editor.source
        ? (BLGlassMenu *)last : nil;
}

static NSMenu *texCompletionMenu(BLTeXEditor *editor) {
    return [[texCompletions(editor) valueForKey:@"stack"] lastObject];
}

static void pressTeX(BLTeXEditor *editor, NSString *character, unsigned short code, NSEventModifierFlags modifiers) {
    NSEvent *event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers
                                    timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:editor.window.windowNumber
                                      context:nil characters:character charactersIgnoringModifiers:character isARepeat:NO keyCode:code];
    BLGlassMenu *popup=texCompletions(editor);
    if (popup) event=[popup handleEvent:event];
    if (event) [editor.source keyDown:event];
}

static void typeTeX(BLTeXEditor *editor, NSString *text) {
    [text enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByComposedCharacterSequences
        usingBlock:^(NSString *character, NSRange range, NSRange enclosing, BOOL *stop) {
        (void)range; (void)enclosing; (void)stop;
        pressTeX(editor,character,0,0);
    }];
}

static void startAtEnd(BLTeXEditor *editor, NSString *text) {
    [editor loadProject:@"" body:text];
    [editor focusSource];
    editor.source.selectedRange=NSMakeRange(text.length,0);
    [editor.source scrollRangeToVisible:editor.source.selectedRange];
}

static void chooseTeXCompletion(BLTeXEditor *editor, NSString *title) {
    NSArray<NSButton *> *rows=[texCompletions(editor) valueForKey:@"items"];
    for (NSButton *row in rows) if ([row.title isEqual:title]) { [row performClick:nil]; return; }
    check(NO,[NSString stringWithFormat:@"Missing completion %@",title]);
}

static void checkTypingAssistance(BLTeXEditor *editor, NSWindow *window) {
    [window setContentSize:NSMakeSize(1120,690)];
    startAtEnd(editor,@"");
    typeTeX(editor,@"$");
    check([editor.mainSource isEqual:@"$$"] && editor.source.selectedRange.location==1,@"Typing dollar opens an inline math pair");
    settle(editor);
    [editor undo:nil];
    check(!editor.mainSource.length,@"Both dollar signs undo together");
    startAtEnd(editor,@"");
    typeTeX(editor,@"$x$");
    check([editor.mainSource isEqual:@"$x$"] && editor.source.selectedRange.location==3,@"A typed closer advances past its partner");
    startAtEnd(editor,@"");
    typeTeX(editor,@"$$");
    check([editor.mainSource isEqual:@"$$$$"] && editor.source.selectedRange.location==2,@"Two typed dollars open display math");
    pressTeX(editor,@"\177",51,0);
    check(!editor.mainSource.length,@"Backspace removes an empty math pair");
    startAtEnd(editor,@"x+y");
    [editor.source selectAll:nil];
    typeTeX(editor,@"$");
    check([editor.mainSource isEqual:@"$x+y$"] && NSEqualRanges(editor.source.selectedRange,NSMakeRange(1,3)),
          @"Wrapping a selection retains its text and selection");
    startAtEnd(editor,@"");
    typeTeX(editor,@"\\$");
    check([editor.mainSource isEqual:@"\\$"],@"An escaped dollar is literal");
    startAtEnd(editor,@"");
    typeTeX(editor,@"\\[x\\]");
    check([editor.mainSource isEqual:@"\\[x\\]"] && editor.source.selectedRange.location==5,@"Escaped math brackets pair and close");
    for (NSString *literal in @[@"% Price ",@"\\verb|", @"\\begin{verbatim}\n"]) {
        startAtEnd(editor,literal);
        typeTeX(editor,@"$\\begin");
        check([editor.mainSource isEqual:[literal stringByAppendingString:@"$\\begin"]] && !texCompletions(editor),
              @"Comments and verbatim content keep literal characters");
    }
    startAtEnd(editor,@"");
    [editor.source insertText:@"$" replacementRange:editor.source.selectedRange];
    check([editor.mainSource isEqual:@"$"],@"Programmatic insertion stays literal");

    NSString *document=@"\\documentclass{article}\r\n\\usepackage{amsmath}\r\n\\begin{document}\r\n  ";
    startAtEnd(editor,document);
    typeTeX(editor,@"\\begin");
    check([texCompletionMenu(editor) itemWithTitle:@"\\begin{equation}"] && window.firstResponder==editor.source,
          @"Typing begin offers environment templates without moving focus");
    typeTeX(editor,@"{al");
    check([editor.mainSource hasSuffix:@"\\begin{al}"] && [texCompletionMenu(editor) itemWithTitle:@"\\begin{align*}"],
          @"The completion list filters while the caret stays inside paired braces");
    check(NSContainsRect(window.contentView.bounds,texCompletions(editor).frame),@"Completion list fits beside the caret");
    settle(editor);
    NSString *before=editor.mainSource;
    chooseTeXCompletion(editor,@"\\begin{align*}");
    NSString *blank=[NSString stringWithFormat:@"\\begin{align*}\r\n  %@\r\n  \\end{align*}",editor.indentString];
    check([editor.mainSource isEqual:[document stringByAppendingString:blank]] &&
          [editor.mainSource characterAtIndex:editor.source.selectedRange.location]=='\r',
          @"Accepting an environment keeps CRLF and indents the matching end");
    settle(editor);
    [editor undo:nil];
    check([editor.mainSource isEqual:before],@"One undo removes both lines of the completion");
    settle(editor);
    [editor redo:nil];
    check([editor.mainSource hasSuffix:@"  \\end{align*}"],@"Redo restores both lines");
    startAtEnd(editor,@"\\begin{document}\n\\begin{quote}\n");
    typeTeX(editor,@"\\end");
    check([texCompletionMenu(editor).itemArray.firstObject.title isEqual:@"\\end{quote}"],@"Nearest unclosed environment comes first");
    pressTeX(editor,@"\t",48,0);
    check([editor.mainSource hasSuffix:@"\\end{quote}"],@"Tab accepts the selected environment");
    startAtEnd(editor,@"\\begin{quote}\nBody\n\\end{quote}\n");
    editor.source.selectedRange=NSMakeRange(9,0);
    [editor completeCommand:nil];
    chooseTeXCompletion(editor,@"\\begin{quote}");
    check([editor.mainSource isEqual:@"\\begin{quote}\nBody\n\\end{quote}\n"],@"Completing a paired environment does not add another end");
    startAtEnd(editor,@"");
    typeTeX(editor,@"\\fra");
    pressTeX(editor,@"\r",36,0);
    check([editor.mainSource isEqual:@"\\frac{}{}"] && editor.source.selectedRange.location==6,
          @"Return accepts a command and places the cursor in its first argument");
    typeTeX(editor,@"x");
    pressTeX(editor,@"\t",48,0);
    typeTeX(editor,@"y");
    check([editor.mainSource isEqual:@"\\frac{x}{y}"],@"Tab moves between the arguments after typing");
    startAtEnd(editor,@"\\textbf{");
    typeTeX(editor,@"\\em");
    check([texCompletionMenu(editor) itemWithTitle:@"\\emph"],@"Commands complete inside ordinary braced arguments");
    startAtEnd(editor,@"\\[\n");
    typeTeX(editor,@"\\begin");
    check([texCompletionMenu(editor).itemArray.firstObject.title isEqual:@"\\begin{aligned}"],
          @"Display math ranks nested math environments first across line breaks");
    startAtEnd(editor,@"");
    typeTeX(editor,@"\\s");
    check(texCompletions(editor)!=nil,@"Commands show a popup");
    pressTeX(editor,@"\033",53,0);
    check(!texCompletions(editor) && [editor.mainSource isEqual:@"\\s"],@"Escape dismisses suggestions without changing text");

    BLFiles *project=@{@"main.tex":utf8(@""),
        @"chapters/first.tex":utf8(@"\\label{sec:harbor}\n% \\label{sec:hidden}\n\\newtheorem{coastlemma}{Lemma}\n"),
        @"local.sty":utf8(@"\\newcommand{\\harbor}{The harbor}"),
        @"references.bib":utf8(@"@book{smith2020,title={A book}}\n@article{waters2024,title={A paper}}")};
    [editor loadProject:packProject(project,@"main.tex",@"Automatic") body:@""];
    [editor focusSource];
    typeTeX(editor,@"\\h");
    check([texCompletionMenu(editor).itemArray.firstObject.title isEqual:@"\\harbor"],@"Project macros rank above generic prefix matches");
    pressTeX(editor,@"\r",36,0);
    typeTeX(editor,@" \\ref{sec");
    check([texCompletionMenu(editor) itemWithTitle:@"sec:harbor"] && ![texCompletionMenu(editor) itemWithTitle:@"sec:hidden"],
          @"Cross-file labels exclude source comments");
    pressTeX(editor,@"\r",36,0);
    typeTeX(editor,@"}");
    typeTeX(editor,@" \\cite[p.~3]{smith2020, wat");
    check([texCompletionMenu(editor).itemArray.firstObject.title isEqual:@"waters2024"],@"Citations complete the current key in a list");
    pressTeX(editor,@"\r",36,0);
    typeTeX(editor,@"}");
    typeTeX(editor,@" \\input{fir");
    check([texCompletionMenu(editor) itemWithTitle:@"chapters/first"],@"Input paths match a filename in a project subfolder");
    pressTeX(editor,@"\r",36,0);
    typeTeX(editor,@"}");
    typeTeX(editor,@" \\begin{coast");
    check([texCompletionMenu(editor) itemWithTitle:@"\\begin{coastlemma}"],@"Project environments appear in suggestions");
    [BLGlassMenu close];
    check([editor.mainSource containsString:@"\\ref{sec:harbor}"] &&
          [editor.mainSource containsString:@"\\cite[p.~3]{smith2020, waters2024}"] &&
          [editor.mainSource containsString:@"\\input{chapters/first}"],@"Reference, citation and path completions preserve their delimiters");
    NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
    NSDictionary *beforeOptions=[defaults volatileDomainForName:NSArgumentDomain];
    NSMutableDictionary *options=beforeOptions.mutableCopy ?: [NSMutableDictionary dictionary];
    options[@"TeXNoCompletion"]=@YES;
    options[@"TeXNoPairs"]=@YES;
    [defaults removeVolatileDomainForName:NSArgumentDomain];
    [defaults setVolatileDomain:options forName:NSArgumentDomain];
    startAtEnd(editor,@"");
    typeTeX(editor,@"$\\fra");
    check([editor.mainSource isEqual:@"$\\fra"] && !texCompletions(editor),@"Both typing aids can be disabled");
    pressTeX(editor,@" ",49,NSEventModifierFlagControl);
    check([texCompletionMenu(editor) itemWithTitle:@"\\frac"],@"Control-Space still requests completions when automatic suggestions are disabled");
    [BLGlassMenu close];
    [defaults removeVolatileDomainForName:NSArgumentDomain];
    if (beforeOptions) [defaults setVolatileDomain:beforeOptions forName:NSArgumentDomain];
    NSLog(@"Typed pairs, environment and command completions, undo, keyboard control and project context passed.");
}

static void checkCompletedProjectBuild(BLTeXEditor *editor) {
    startAtEnd(editor,@"\\documentclass{article}\n\\usepackage{amsmath}\n\\begin{document}\n");
    typeTeX(editor,@"\\begin{equa");
    chooseTeXCompletion(editor,@"\\begin{equation}");
    typeTeX(editor,@"x");
    editor.source.selectedRange=NSMakeRange(editor.mainSource.length,0);
    [editor.source insertText:@"\n" replacementRange:editor.source.selectedRange];
    typeTeX(editor,@"\\end");
    pressTeX(editor,@"\r",36,0);
    check([editor.mainSource hasSuffix:@"\\end{equation}\n\\end{document}"],@"Nested environment completion closes the document correctly");
    [editor compile:nil];
    finishBuild(editor);
    check(editor.pdf.document.pageCount==1 && !editor.issues.count,editor.log.string);
    NSLog(@"Compiled a project typed with live environment completions.");
}
