#import "texcompiler.h"
#import <PDFKit/PDFKit.h>

static void check(BOOL success, NSString *message) {
    if (success) return;
    fprintf(stderr, "Compiler test failed. %s\n",message.UTF8String);
    exit(1);
}

static NSData *bytes(NSString *s) { return [s dataUsingEncoding:NSUTF8StringEncoding]; }

static NSString *compile(BLTeXCompiler *compiler, NSDictionary *files, NSString *main, NSString *engine,
                         BOOL cancel, NSData **result) {
    __block NSData *pdf = nil;
    __block NSString *log = nil;
    [compiler compileFiles:files main:main engine:engine completion:^(NSData *document, NSString *text) {
        check(NSThread.isMainThread,@"Compilation completed off the main thread.");
        pdf = document;
        log = text;
    }];
    if (cancel) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,100 * NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            [compiler cancel];
        });
    }
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:cancel ? 5 : 190];
    while (!log && deadline.timeIntervalSinceNow>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.015]];
    check(log != nil,@"Compilation did not complete.");
    *result = pdf;
    return log;
}

int main(void) {
    @autoreleasepool {
        for (NSString *path in @[@"../private.tex",@"/root.tex",@"a/../b",@"a/./b",@"a//b",@"d:\\x",@"foo\n.tex",@""]) {
            check(![BLTeXCompiler isValidProjectPath:path],path);
        }
        check([BLTeXCompiler isValidProjectPath:@"sections/écriture 1.tex"],@"Valid nested file rejected.");
        BLTeXCompiler *compiler = [BLTeXCompiler new];
        NSData *pdf;
        NSString *log = compile(compiler,@{},@"file.tex",@"Automatic",NO,&pdf);
        check(!pdf && [log containsString:@"existing .tex"],log);

        NSDictionary *files = @{
            @"main.tex":bytes(@"\\documentclass{article}\n\\usepackage{amsmath}\n\\begin{document}\n"
                @"\\input{parts/hello}\nSee section \\ref{intro}. \\cite{test}\n"
                @"\\bibliographystyle{plain}\\bibliography{sources}\n\\end{document}\n"),
            @"parts/hello.tex":bytes(@"\\section{Welcome}\\label{intro}Here is a formula: $\\frac{1}{2}$.\n"),
            @"sources.bib":bytes(@"@book{test,author={Alex Sample},title={Breathless},publisher={Local},year={2025}}\n"),
            @".latexmkrc":bytes(@"die 'Project configuration was executed';\n")
        };
        log = compile(compiler,files,@"main.tex",@"Automatic",NO,&pdf);
        check(pdf.length > 256 && ![log containsString:@"uninitialized value"],log);
        PDFDocument *document = [[PDFDocument alloc] initWithData:pdf];
        check(document.pageCount >= 1 && [document.string containsString:@"Welcome"] &&
              [document.string containsString:@"Sample"] && ![document.string containsString:@"??"],log);
        NSArray *names=[compiler.record[@"dependencies"] valueForKey:@"name"];
        check([names containsObject:@"main.tex"] && [names containsObject:@"parts/hello.tex"] &&
            [names filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF ENDSWITH %@",@"amsmath.sty"]].count,
            [NSString stringWithFormat:@"Recorder dependencies %@",names]);
        check([compiler.record[@"generated"] count] && [compiler.record[@"stages"] count] && [compiler.record[@"version"] length],@"Build record, stages and auxiliary inventory");
        BOOL attributed=NO;
        for (NSDictionary *dep in compiler.record[@"dependencies"]) {
            if ([dep[@"name"] hasSuffix:@"amsmath.sty"] && [dep[@"via"] isEqual:@"main.tex"] && [dep[@"date"] length]) attributed=YES;
        }
        check(attributed && [[compiler.record[@"commands"] allValues] containsObject:@"amsmath.sty"],@"Resolve input provenance and runtime package definitions");
        compiler.limits=@{@"memory":@16384,@"output":@1};
        log=compile(compiler,@{@"big.tex":bytes(@"\\pdfcompresslevel=0\\documentclass{article}\\begin{document}Hello\\immediate\\pdfobj stream file {filler.bin}\\end{document}"),@"filler.bin":[NSMutableData dataWithLength:1500000]},@"big.tex",@"pdfLaTeX",NO,&pdf);
        check(!pdf && [log containsString:@"size limit"],@"Enforce PDF limit for a large stream");
        check([compiler.record[@"peak"] unsignedLongLongValue]>0,@"Sample process group memory");
        compiler.limits=@{@"seconds":@1};
        compile(compiler,@{@"slow.tex":bytes(@"\\documentclass{article}\\begin{document}\\loop\\iftrue\\repeat")},@"slow.tex",@"pdfLaTeX",NO,&pdf);
        check(!pdf,@"Elapsed limit interrupts an infinite sample");
        compiler.limits=nil;
        puts("Multi-file input, build records, timeout, bibliography, cross-references and PDF reading passed.");
        log = compile(compiler,@{@"letter.ltx":bytes(@"\\documentclass{article}\n\\begin{document}Hello!\\end{document}\n")},
                      @"letter.ltx",@"Automatic",NO,&pdf);
        check(pdf.length > 256,log);

        BOOL bundled = [NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_BUNDLE"] boolValue];
        NSString *dir = NSProcessInfo.processInfo.environment[@"BREATHLESS_TEX_BIN"];
        if (bundled) {
            check([log containsString:@"Built-in TeX Live"],log);
            dir = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"texlive/bin/universal-darwin"];
        }
        if (!dir.length) dir = @"/Library/TeX/texbin";
        for (NSString *engine in @[@"pdfLaTeX",@"XeLaTeX",@"LuaLaTeX"]) {
            if (!bundled && ![NSFileManager.defaultManager isExecutableFileAtPath:[dir stringByAppendingPathComponent:engine.lowercaseString]]) continue;
            NSString *source = [NSString stringWithFormat:@"%% !TeX program = %@\n\\documentclass{article}\n"
                @"\\begin{document}\nHello from %@.\n\\end{document}\n",engine.lowercaseString,engine];
            log = compile(compiler,@{@"root file.tex":bytes(source)},@"root file.tex",@"Automatic",NO,&pdf);
            check(pdf.length > 256 && [log hasPrefix:engine.lowercaseString],log);
            if (bundled) check([log containsString:@"Built-in TeX Live"],log);
            if (bundled) {
                check(compiler.sourceMap!=nil,@"Bundled TeX engine did not emit SyncTeX data");
                __block NSArray *hits=nil;
                [compiler.sourceMap locateFile:@"root file.tex" line:4 column:1 completion:^(NSArray *rows){ hits=rows; }];
                NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:8];
                while (!hits && deadline.timeIntervalSinceNow>0) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
                check([hits.firstObject[@"page"] integerValue]==1,[NSString stringWithFormat:@"%@ forward SyncTeX failed in relocated app",engine]);
                NSRect box=[hits.firstObject[@"rect"] rectValue];
                __block NSString *file=nil; __block NSUInteger sourceLine=0;
                [compiler.sourceMap locatePage:1 point:NSMakePoint(NSMinX(box)+2,NSMidY(box)) completion:^(NSString *name,NSUInteger line,NSInteger column){
                    (void)column; file=name ?: @""; sourceLine=line;
                }];
                while (!file && deadline.timeIntervalSinceNow>0) [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
                check([file isEqual:@"root file.tex"] && sourceLine==4,[NSString stringWithFormat:@"%@ reverse SyncTeX produced %@ line %lu",engine,file,sourceLine]);
            }
            printf("%s compilation passed.\n",engine.UTF8String);
        }
        if (bundled || [NSFileManager.defaultManager isExecutableFileAtPath:[dir stringByAppendingPathComponent:@"biber"]]) {
            NSDictionary *biblatex = @{
                @"article.tex":bytes(@"\\documentclass{article}\n\\usepackage[backend=biber]{biblatex}\n"
                    @"\\addbibresource{sources.bib}\n\\begin{document}\nCitation: \\cite{test}.\\printbibliography\n\\end{document}\n"),
                @"sources.bib":files[@"sources.bib"]
            };
            log = compile(compiler,biblatex,@"article.tex",@"pdfLaTeX",NO,&pdf);
            check(pdf.length && [[[PDFDocument alloc] initWithData:pdf].string containsString:@"Sample"],log);
            puts("BibLaTeX and Biber passed.");
        }
        if ([NSProcessInfo.processInfo.environment[@"BREATHLESS_TEST_PACKAGES"] boolValue]) {
            // TS1 bullets at 6pt and 10pt need scalable fonts in the read-only runtime.
            // Missing outlines can otherwise fail only when pdfTeX ships the page.
            NSString *resume = @"\\documentclass[11pt,letterpaper]{article}\n"
                @"\\usepackage[top=0.44in,bottom=0.44in,left=0.50in,right=0.50in]{geometry}\n"
                @"\\usepackage{enumitem}\\usepackage{microtype}\\usepackage[hidelinks]{hyperref}\n"
                @"\\input{glyphtounicode}\\pdfgentounicode=1\n"
                @"\\setlist[itemize]{label=\\raisebox{0.2ex}{\\tiny\\textbullet},itemsep=0pt}\n"
                @"\\begin{document}\\raggedright\\small\n"
                @"\\href{https://example.org}{\\underline{Portfolio}}\n"
                @"\\begin{itemize}\\item Designed a local editor for a team's $10^3$ tests.\\end{itemize}\n"
                @"\\textbullet{} Local tools\\par\n"
                @"\\end{document}\n";
            log = compile(compiler,@{@"resume.tex":bytes(resume)},@"resume.tex",@"Automatic",NO,&pdf);
            check(pdf.length && [log hasPrefix:@"pdflatex"] && ![log containsString:@"Running mktexpk"],log);
            PDFDocument *resumePDF = [[PDFDocument alloc] initWithData:pdf];
            check(resumePDF.pageCount == 1 && [resumePDF.string containsString:@"Portfolio"] &&
                  [resumePDF.string containsString:@"Designed a local editor"] &&
                  [resumePDF.string containsString:@"Local tools"],log);
            BOOL hasLink = NO;
            for (PDFAnnotation *annotation in [resumePDF pageAtIndex:0].annotations) {
                if ([annotation.URL.host isEqual:@"example.org"]) hasLink = YES;
            }
            check(hasLink,@"The résumé PDF lost its portfolio link.");
            puts("Résumé with Unicode mappings, microtype, links and 6/10 pt TS1 bullets passed.");

            NSDictionary *conference = @{
                @"paper.tex":bytes(@"\\documentclass{article}\n\\usepackage{conference}\n"
                    @"\\begin{document}\n{\\iclrtenhv Conference template sample}\n\\end{document}\n"),
                @"conference.sty":bytes(@"\\font\\iclrtenhv=phvb at 8pt\n")
            };
            log = compile(compiler,conference,@"paper.tex",@"pdfLaTeX",NO,&pdf);
            PDFDocument *conferencePDF = [[PDFDocument alloc] initWithData:pdf];
            check(conferencePDF.pageCount == 1 && [conferencePDF.string containsString:@"Conference template sample"] &&
                  ![log containsString:@"Running mktexpk"],log);
            puts("Conference template with a direct Helvetica font declaration passed.");

            NSString *source = @"\\documentclass{article}\n"
                @"\\usepackage{tikz,pgfplots,siunitx,booktabs,microtype,mathtools,cleveref}\n"
                @"\\pgfplotsset{compat=1.18}\n\\begin{document}\n"
                @"\\begin{tikzpicture}\\begin{axis}\\addplot {x^2};\\end{axis}\\end{tikzpicture}\n"
                @"\\SI{10}{\\metre} and $\\frac{1}{2}$.\n\\end{document}\n";
            log = compile(compiler,@{@"figure.tex":bytes(source)},@"figure.tex",@"pdfLaTeX",NO,&pdf);
            check(pdf.length,log);
            puts("TikZ, PGFPlots, siunitx, booktabs, microtype, mathtools and cleveref passed.");
        }
        log = compile(compiler,@{@"main.tex":bytes(@"\\documentclass{article}\n\\begin{document}\n"
                                      @"\\breathlessUndefinedCommand\n\\end{document}\n")},@"main.tex",@"Automatic",NO,&pdf);
        check(!pdf && [log.localizedLowercaseString containsString:@"undefined control sequence"],log);
        log = compile(compiler,@{@"main.tex":bytes(@"\\documentclass{article}\n\\begin{document}\n"
                                      @"\\loop\\iftrue\\repeat\n\\end{document}\n")},@"main.tex",@"Automatic",YES,&pdf);
        check(!pdf && [log isEqual:@"Compilation cancelled."],log);
        puts("Error reporting and cancellation passed.");
    }
    return 0;
}
