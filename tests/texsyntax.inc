static BOOL syntaxHas(BLTeXSyntax *syntax,BLTeXColor kind,NSString *needle,NSString *source) {
    NSRange range=[source rangeOfString:needle];
    return range.location!=NSNotFound && [syntax.colors[kind] containsIndexesInRange:range];
}

static void checkSyntaxAndLint(BLTeXEditor *editor) {
    NSString *valid=@"\\section[Short]{A {nested} title}\n"
        @"\\label{sec:work} \\input{parts/chapter} \\citep{doe2020}\n"
        @"A percent \\% and a plain word. \\\\% everything here is a comment { $\n"
        @"\\begin{align}\na_i &= \\int_0^1 x\\,dx\n\\end{align}\n"
        @"\\[y = x^2\\]\n\\verb|Here $ and { are literal|\n"
        @"\\lstinline[language=Python]|call({}|\n"
        @"\\url{https://example.test/a%20b}\n"
        @"\\begin{verbatim}\n\\section{Fake section} { } $$$\n\\end{verbatim}\n";
    BLTeXSyntax *syntax=texSourceSyntax(valid,YES);
    check(!syntax.issues.count,@"Valid macros, math, escapes, comments and verbatim produce no live diagnostics");
    check(syntax.outline.count==1 && [syntax.outline[0][@"title"] isEqual:@"A {nested} title"],@"Section outline uses balanced arguments and skips verbatim text");
    check(syntaxHas(syntax,BLTeXKey,@"sec:work",valid) && syntaxHas(syntax,BLTeXKey,@"doe2020",valid) &&
          syntaxHas(syntax,BLTeXFile,@"parts/chapter",valid),@"References, citations and file paths have distinct tokens");
    check(syntaxHas(syntax,BLTeXComment,@"everything here is a comment { $",valid) &&
          syntaxHas(syntax,BLTeXControlWord,@"\\%",valid) && syntaxHas(syntax,BLTeXLiteral,@"Fake section",valid) &&
          syntaxHas(syntax,BLTeXLiteral,@"https://example.test/a%20b",valid),@"Escaped percent, literal URLs, and comments have separate scopes");
    check(syntaxHas(syntax,BLTeXMath,@"y = x",valid) && syntaxHas(syntax,BLTeXDelimiter,@"^",valid) &&
          !syntaxHas(syntax,BLTeXMath,@"plain word",valid),@"Display math highlights operators and operands without coloring prose");

    NSString *invalid=@"\\section{Résumé}\r\n}\r\n\\begin{align}\r\n\\end{gather}\r\nA missing {\r\n";
    [editor loadProject:packProject(@{@"main.tex":utf8(invalid),@"refs.bib":utf8(@"@article{doe2020,\n title = {Water Quality},\n}\n"),
        @"child.tex":utf8(@"Closing brace }\n")},@"main.tex",@"Automatic") body:@""];
    check(editor.sourceIssues.count>=3 && [editor.gutterIssues[@( [invalid rangeOfString:@"}\r\n\\begin"].location )] count]>0,
          @"Unbalanced groups and environments appear on the correct CRLF source lines");
    NSMenu *menu=[editor sourceIssuesMenu:editor.sourceIssues];
    NSMenuItem *issue=[menu itemAtIndex:0];
    [editor jumpToSourceIssue:issue];
    check([[editor.source.string substringWithRange:editor.source.selectedRange] isEqual:@"}"],@"Clicking a diagnostic selects the exact offending character");
    [editor toggleSourceChecks:nil];
    check(!editor.sourceIssues.count && !editor.sourceChecksEnabled && syntaxHas(editor.syntax,BLTeXStructure,@"\\section",invalid),
          @"Disabling lint preserves syntax coloring");
    [editor openPath:@"child.tex"];
    check(editor.sourceChecksEnabled && editor.sourceIssues.count==1,@"A file's lint preference does not affect other files");
    [editor openPath:@"refs.bib"];
    check(!editor.sourceIssues.count && syntaxHas(editor.syntax,BLTeXStructure,@"@article",editor.source.string) &&
          syntaxHas(editor.syntax,BLTeXKey,@"doe2020",editor.source.string) && syntaxHas(editor.syntax,BLTeXLiteral,@"Water Quality",editor.source.string),
          @"BibTeX highlights entry types, citation keys and values");
    [editor loadProject:editor.serializedProject body:@""];
    check(!editor.sourceChecksEnabled,@"The per-file setting survives reopening");
    [editor toggleSourceChecks:nil];
    check(editor.sourceIssues.count>=3,@"Re-enabling live checks recomputes the diagnostics");

    [editor loadProject:@"" body:valid];
    [editor captureBuild:@"LaTeX Warning: Reference `sec:missing' undefined on input line 2.\n" pdf:nil start:0 partial:nil];
    editor.warningRevision=editor.revision;
    [editor refreshSourceIssues];
    check(editor.sourceIssues.count==1 && [editor.sourceIssues.firstObject[@"source"] isEqual:@"Compile warning"],
          @"A compiler warning is linked to source and distinguished from live checks");
    [editor.source insertText:@"% line inserted\n" replacementRange:NSMakeRange(0,0)];
    check(!editor.sourceIssues.count,@"Editing clears line diagnostics from a previous compile");
    [editor refreshSource];
    check(!editor.sourceIssues.count,@"Valid edits do not create live errors");
    NSLog(@"LaTeX syntax scopes, source ranges, BibTeX, per-file checks and stale build warnings passed.");
}
