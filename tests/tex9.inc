// Exercise real isolated builds without opening or modifying a user project.
static void checkPackageTrials(BLTeXEditor *e, NSWindow *w) {
    NSString *source=@"\\documentclass{article}\n\\usepackage{amsmath}\n\\usepackage{breathlessmissingpackage}\n\\begin{document}Hello\\end{document}";
    NSDictionary *files=@{@"main.tex":utf8(source)};
    [e loadProject:packProject(files,@"main.tex",@"Automatic") body:@""];
    NSMutableArray *results=[NSMutableArray array];
    check(!e.currentExportPDF,@"An uncompiled source cannot be offered as a current PDF");
    e.isolation=[BLTeXCompiler new];
    [e testPackage:0 trials:texTrials(source) source:source files:files results:results];
    NSDate *end=[NSDate dateWithTimeIntervalSinceNow:75];
    while (e.isolation && end.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.04]];
    check(!e.isolation && results.count==2 && [results[0][1] hasPrefix:@"Still failed"] &&
          [results[1][1] hasPrefix:@"Build succeeded"] && [e.mainSource isEqual:source] &&
          [e.files isEqual:files],@"Real isolated builds identify a missing package without changing input");
    if (w.attachedSheet) [w endSheet:w.attachedSheet returnCode:NSModalResponseCancel];
    NSLog(@"Isolated package builds passed.");
}

static void checkStructuralCommands(BLTeXEditor *e) {
    NSString *source=@"\\documentclass[11pt,custom]{article}% keep\n\\newcommand{\\light}[2][blue]{#1 #2}\n\\begin{document}\n\\section{A}\n  \\light{dawn} % rest\n\\subsection{Detail}\n\\begin{tabular}{cc}\nHarbor & Pier \\\\ X & Y\n\\end{tabular}\n\\section{B}\nRain\n\\end{document}\n";
    [e loadProject:packProject(@{@"main.tex":utf8(source)},@"main.tex",@"Automatic") body:@""];
    [e refreshSource];
    check(e.structuralCommands.numberOfItems==13 && [e.projectMenu itemWithTitle:@"Structure & input"].submenu,@"Structural command routing");
    NSMenu *size=[e.classSettings itemWithTitle:@"Type size"].submenu;
    check([size itemWithTitle:@"11pt"].state,@"Class options reflect source");
    [e chooseClassSetting:[size itemWithTitle:@"12pt"]];
    check([e.mainSource hasPrefix:@"\\documentclass[12pt,custom]{article}% keep"],@"Class family retains comments and custom options");
    [e undo:nil]; check([e.mainSource isEqual:source],@"Undo class option change");
    check(classTokens(@"custom={a,b},11pt").count==2,@"Nested commas in class options");
    NSRange dawn=[source rangeOfString:@"dawn"];
    NSRange group=texExpand(source,dawn); check([[source substringWithRange:group] isEqual:@"{dawn}"] && [[source substringWithRange:texExpand(source,group)] isEqual:@"\\light{dawn}"],@"Select argument, group and command");
    check([e commandRecords:@"light"].count==2 && [[e commandRecords:@"light"][0][1] containsString:@"default blue"],@"Macro definition, parameters and usage");
    check([texEscapeProse(@"35% of $a_b$ & \\(x_2\\) ~") isEqual:@"35\\% of $a_b$ \\& \\(x_2\\) \\textasciitilde{}"],@"Prose escapes protect math");
    e.source.selectedRange=[source rangeOfString:@"Pier"];
    check([e.alignedMatrix containsString:@"Harbor   Pier"] && [e.alignedMatrix containsString:@"X        Y"],@"Aligned column preview");
    [e moveSection:[source rangeOfString:@"{A}"] by:1];
    check([e.mainSource rangeOfString:@"{B}"].location<[e.mainSource rangeOfString:@"{A}"].location && [e.mainSource rangeOfString:@"{Detail}"].location>[e.mainSource rangeOfString:@"{A}"].location && [e.mainSource hasSuffix:@"\\end{document}\n"],@"Move section with descendants");
    [e undo:nil]; check([e.mainSource isEqual:source],@"Undo section move");
    [e wrapSource:@"quote" range:[source rangeOfString:@"\\light{dawn}"]];
    check([e.mainSource containsString:@"  \\begin{quote}\n  \\light{dawn}\n  \\end{quote} % rest"],@"Environment preserves comment and indent");
    [e renamePair:texPairs(e.mainSource).firstObject name:@"verse"];
    check([e.mainSource containsString:@"\\end{verse}"] && [e.mainSource containsString:@"\\begin{verse}"],@"Atomic rename");
    check(![e extractBlock:[e.mainSource rangeOfString:@"Rain"] file:@"../outside.tex" replace:YES],@"Unsafe extraction refused");
    check([e extractBlock:[e.mainSource rangeOfString:@"Rain"] file:@"chapters/rain.tex" replace:YES] &&
          [e.mainSource containsString:@"\\input{chapters/rain.tex}"],@"Extract included source");
    check([e inlineInclude:[e.mainSource rangeOfString:@"chapters/rain.tex"]] && [e.mainSource containsString:@"Rain"],@"Inline source");
    [e.source insertText:@"👋" replacementRange:NSMakeRange(0,0)];
    check([e encodingLosses:NSISOLatin1StringEncoding].count==1 && ![e encodingLosses:NSUTF8StringEncoding].count,@"Preview conversion losses");
    [e loadProject:packProject(@{@"main.tex":utf8(@"\\usepackage{minted}\n% \\usepackage{ignore}\n\\label{same}\\addbibresource{one.bib}\\input{chapter}\\input{/Users/x.tex}"),
        @"chapter.tex":utf8(@"\\label{same}\\cite{A,B,C}\\bibliography{two}"),@"one.bib":utf8(@"@book{A,}"),@"two.bib":utf8(@"@book{B,}"),@"unused.bib":utf8(@"@book{C,}")},@"main.tex",@"Automatic") body:@""];
    check([e buildChecks:0].count==1 && [[e buildChecks:0][0][0] isEqual:@"C"],@"Resolve only included bibliographies");
    check([e buildChecks:1].count==2 && [e buildChecks:2].count==2,@"Linked duplicate labels, external programs, absolute paths");
    check(texTrials(e.mainSource).count==1 && [e.diagnosticMenu itemWithTitle:@"Isolate package imports…"],@"Ignore commented packages");
    check(texLimits(@"10, 256, 32") && !texLimits(@"180, -1, 1") && !texLimits(@"181,0,0"),@"Validate project limits");
    NSArray *reruns=texPassRows(@[@"Run number 1 of rule pdflatex",@"Changed files", @"Run number 2 of rule pdflatex",
        @"LaTeX Warning: Label(s) may have changed.",@"Run number 3 of rule pdflatex",@"References changed"]);
    check([reruns[0][0] hasPrefix:@"First reported"] && [reruns[0][1] hasPrefix:@"Run number 2"],@"First changed reference pass excludes unrelated file changes");
    NSDictionary *profile=texTiming(@{@"stages":@[@{@"tool":@"latexmk",@"seconds":@2}]},3);
    [e loadSettings:@{@"times":@[profile,@{@"total":@"bad"},texTiming(@{},1)],@"limits":texLimits(@"15,0,8")}];
    check(e.timingReport.count==2 && [e.timingReport[0][1] containsString:@"+2.00s"],@"Compare previous stage timing");
    NSData *legacy=[@"% café\n\\documentclass{article}" dataUsingEncoding:NSISOLatin1StringEncoding];
    [e loadProject:packProjectWithDiscussion(@{@"main.tex":legacy},@"main.tex",@"Automatic",nil,@{@"encodings":@{@"main.tex":@(NSISOLatin1StringEncoding)}}) body:@""];
    check([e.source.string containsString:@"café"] && e.sourceEncoding==NSISOLatin1StringEncoding,@"Explicit source encoding reopens");
    NSLog(@"Structural source commands and encoding checks passed.");
}
