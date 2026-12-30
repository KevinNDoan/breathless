// Completion reads project text and filenames without running TeX.
typedef NS_ENUM(NSInteger, BLTeXCompletionKind) {
    BLTeXCommand, BLTeXBegin, BLTeXEnd, BLTeXReference, BLTeXCitation, BLTeXPath, BLTeXPackage, BLTeXClass
};

static NSRegularExpression *texEnvironmentTokens(void) {
    static NSRegularExpression *tokens;
    static dispatch_once_t once;
    dispatch_once(&once,^{ tokens=pattern(@"\\\\(begin|end)\\s*\\{([A-Za-z@][A-Za-z0-9@*._-]*)\\}"); });
    return tokens;
}

static BOOL texVerbatimEnvironment(NSString *name) {
    return name.length && [@[@"verbatim",@"verbatim*",@"Verbatim",@"BVerbatim",@"LVerbatim",@"lstlisting",@"minted",@"comment"]
        containsObject:name];
}

static NSArray<NSString *> *texOpenEnvironments(NSString *text, NSUInteger limit) {
    NSMutableArray<NSString *> *stack=[NSMutableArray array];
    [texEnvironmentTokens() enumerateMatchesInString:text options:0 range:NSMakeRange(0,limit)
        usingBlock:^(NSTextCheckingResult *match, NSMatchingFlags flags, BOOL *stop) {
        (void)flags; (void)stop;
        if (!match || texEscapedAt(text,match.range.location) || commentedAt(text,match.range.location)) return;
        NSString *name=[text substringWithRange:[match rangeAtIndex:2]];
        BOOL opening=[[text substringWithRange:[match rangeAtIndex:1]] isEqual:@"begin"];
        if (!opening && [stack.lastObject isEqual:name]) [stack removeLastObject];
        else if (opening && !texVerbatimEnvironment(stack.lastObject)) [stack addObject:name];
    }];
    return stack;
}

static BOOL texLiteralAt(NSString *text, NSUInteger offset) {
    if (commentedAt(text,offset)) return YES;
    NSRange line=[text lineRangeForRange:NSMakeRange(offset,0)];
    NSRange before=NSMakeRange(line.location,offset-line.location);
    static NSRegularExpression *inlineLiteral, *literalBoundary;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        inlineLiteral=pattern(@"\\\\(?:verb\\*?|lstinline)([^A-Za-z\\s{])");
        literalBoundary=pattern(@"\\\\(begin|end)\\s*\\{(verbatim\\*?|[BL]?Verbatim|lstlisting|minted|comment)\\}");
    });
    for (NSTextCheckingResult *match in [inlineLiteral matchesInString:text options:0 range:before]) {
        if (texEscapedAt(text,match.range.location)) continue;
        NSUInteger start=NSMaxRange(match.range);
        NSString *delimiter=[text substringWithRange:[match rangeAtIndex:1]];
        NSRange stop=[text rangeOfString:delimiter options:NSLiteralSearch range:NSMakeRange(start,offset-start)];
        if (stop.location==NSNotFound) return YES;
    }
    __block NSString *literal=nil;
    [literalBoundary enumerateMatchesInString:text options:0 range:NSMakeRange(0,offset)
        usingBlock:^(NSTextCheckingResult *match, NSMatchingFlags flags, BOOL *stop) {
        (void)flags; (void)stop;
        if (!match || texEscapedAt(text,match.range.location) || commentedAt(text,match.range.location)) return;
        NSString *name=[text substringWithRange:[match rangeAtIndex:2]];
        BOOL opening=[[text substringWithRange:[match rangeAtIndex:1]] isEqual:@"begin"];
        if (opening && !literal) literal=name;
        if (!opening && [literal isEqual:name]) literal=nil;
    }];
    return literal!=nil;
}

static BOOL texMathAt(NSString *text, NSUInteger offset, NSArray<NSString *> *environments) {
    NSArray *math=@[@"math",@"displaymath",@"equation",@"equation*",@"align",@"align*",@"aligned",@"gather",
                    @"gather*",@"multline",@"multline*",@"cases",@"array",@"matrix",@"pmatrix",@"bmatrix"];
    for (NSString *name in environments.reverseObjectEnumerator) if ([math containsObject:name]) return YES;
    NSUInteger start=[text lineRangeForRange:NSMakeRange(offset-MIN(offset,8192),0)].location;
    NSRange paragraph=[text rangeOfString:@"\n\n" options:NSBackwardsSearch range:NSMakeRange(start,offset-start)];
    if (paragraph.location!=NSNotFound) start=NSMaxRange(paragraph);
    BOOL active=NO;
    for (NSUInteger i=start; i<offset; i++) {
        unichar c=[text characterAtIndex:i];
        if (c=='%' && !texEscapedAt(text,i)) {
            i=NSMaxRange([text lineRangeForRange:NSMakeRange(i,0)])-1;
        } else if (c=='$' && !texEscapedAt(text,i)) {
            active=!active;
            if (i+1<offset && [text characterAtIndex:i+1]=='$') i++;
        } else if (c=='\\' && !texEscapedAt(text,i) && i+1<offset) {
            unichar delimiter=[text characterAtIndex:++i];
            if (delimiter=='(' || delimiter=='[') active=YES;
            if (delimiter==')' || delimiter==']') active=NO;
        }
    }
    return active;
}

static NSArray<NSString *> *texWords(NSString *spaceSeparated) {
    return [spaceSeparated componentsSeparatedByString:@" "];
}

static NSDictionary<NSString *,NSString *> *texCommandArguments(void) {
    static NSDictionary *arguments;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        NSMutableDictionary *list=[NSMutableDictionary dictionary];
        for (NSString *name in texWords(@"documentclass usepackage RequirePackage label ref eqref pageref autoref nameref cref Cref "
            @"cite citep citet parencite textcite autocite footcite nocite bibliography addbibresource bibliographystyle "
            @"input include subfile includegraphics title author date caption chapter part section subsection subsubsection "
            @"paragraph subparagraph emph underline textbf textit texttt textsc textrm textsf text footnote url sqrt vec hat "
            @"overline underline tilde bar dot ddot mathbb mathbf mathrm mathcal operatorname vspace hspace setlength tag")) list[name]=@"{¦}";
        for (NSString *name in texWords(@"frac dfrac tfrac binom href textcolor colorbox setlength setcounter addtocounter")) list[name]=@"{¦}{¦}";
        list[@"raisebox"]=@"{¦}{¦}";
        list[@"newcommand"]=@"{\\¦}{¦}";
        list[@"newenvironment"]=@"{¦}{¦}{¦}";
        arguments=list.copy;
    });
    return arguments;
}

static BLTeXCompletionKind texArgumentKind(NSString *name) {
    if (!name.length) return BLTeXCommand;
    if ([name isEqual:@"begin"]) return BLTeXBegin;
    if ([name isEqual:@"end"]) return BLTeXEnd;
    if ([name isEqual:@"documentclass"] || [name isEqual:@"LoadClass"]) return BLTeXClass;
    if ([name isEqual:@"usepackage"] || [name isEqual:@"RequirePackage"]) return BLTeXPackage;
    if ([@[@"input",@"include",@"subfile",@"includegraphics",@"bibliography",@"addbibresource"] containsObject:name]) return BLTeXPath;
    if ([name.lowercaseString hasSuffix:@"cite"] ||
        [@[@"citep",@"citet",@"citealt",@"citeauthor",@"citeyear"] containsObject:name.lowercaseString])
        return BLTeXCitation;
    if ([name.lowercaseString hasSuffix:@"ref"] || [name.lowercaseString hasSuffix:@"refrange"]) return BLTeXReference;
    return BLTeXCommand;
}

static BOOL texNameCharacter(unichar c) {
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='@' || c=='*';
}

static NSUInteger texArgumentEnd(NSString *text, NSUInteger position) {
    NSCharacterSet *boundary=[NSCharacterSet characterSetWithCharactersInString:@"{},%\\\r\n\t "];
    while (position<text.length && ![boundary characterIsMember:[text characterAtIndex:position]]) position++;
    return position;
}

static NSDictionary *texCompletionSite(NSString *text, NSUInteger cursor, BOOL explicit) {
    NSRange line=[text lineRangeForRange:NSMakeRange(cursor,0)];
    NSRange head=NSMakeRange(MAX(line.location,cursor-MIN(cursor,512)),0);
    head.length=cursor-head.location;
    NSString *prefix=[text substringWithRange:head];
    static NSRegularExpression *argument, *command, *word;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        argument=pattern(@"\\\\([A-Za-z@]+)\\*?(?:\\s*\\[[^\\]\\r\\n]*\\])*\\s*\\{([^{}\\r\\n]*)\\z");
        command=pattern(@"\\\\([A-Za-z@]*\\*?)\\z");
        word=pattern(@"[A-Za-z@]+\\z");
    });
    NSTextCheckingResult *match=[argument firstMatchInString:prefix options:0 range:NSMakeRange(0,prefix.length)];
    if (match && (texEscapedAt(text,head.location+match.range.location) ||
                  [[prefix substringWithRange:[match rangeAtIndex:2]] containsString:@"\\"])) match=nil;
    NSString *name=match ? [prefix substringWithRange:[match rangeAtIndex:1]] : nil;
    BLTeXCompletionKind argumentKind=texArgumentKind(name);
    if (argumentKind!=BLTeXCommand) {
        NSRange field=[match rangeAtIndex:2];
        NSString *query=[prefix substringWithRange:field];
        NSRange comma=[query rangeOfString:@"," options:NSBackwardsSearch];
        NSUInteger start=head.location+field.location;
        if (comma.location!=NSNotFound) start+=NSMaxRange(comma);
        while (start<cursor && [NSCharacterSet.whitespaceCharacterSet characterIsMember:[text characterAtIndex:start]]) start++;
        NSUInteger end=texArgumentEnd(text,cursor);
        query=[text substringWithRange:NSMakeRange(start,cursor-start)];
        if (argumentKind==BLTeXBegin || argumentKind==BLTeXEnd) {
            start=head.location+match.range.location;
            if (texHasAt(text,@"}",end)) end++;
        }
        return @{@"kind":@(argumentKind),@"query":query,@"command":name,
                 @"range":[NSValue valueWithRange:NSMakeRange(start,end-start)]};
    }
    match=[command firstMatchInString:prefix options:0 range:NSMakeRange(0,prefix.length)];
    if (match && texEscapedAt(text,head.location+match.range.location)) return nil;
    if (!match) {
        if (!explicit) return nil;
        match=[word firstMatchInString:prefix options:0 range:NSMakeRange(0,prefix.length)];
    }
    if (!match && !explicit) return nil;
    NSUInteger start=match ? head.location+match.range.location : cursor;
    NSString *query=match ? [prefix substringWithRange:match.numberOfRanges==2 ? [match rangeAtIndex:1] : match.range] : @"";
    NSUInteger end=cursor;
    while (end<text.length && texNameCharacter([text characterAtIndex:end])) end++;
    BLTeXCompletionKind kind=BLTeXCommand;
    if (query.length>=3 && [@"begin" hasPrefix:query]) kind=BLTeXBegin;
    else if (query.length>=2 && [@"end" hasPrefix:query]) kind=BLTeXEnd;
    if (kind==BLTeXBegin || kind==BLTeXEnd) {
        query=@"";
        if (texHasAt(text,@"{",end)) {
            end=texArgumentEnd(text,end+1);
            if (texHasAt(text,@"}",end)) end++;
        }
    }
    return @{@"kind":@(kind),@"query":query,@"range":[NSValue valueWithRange:NSMakeRange(start,end-start)]};
}

static NSDictionary *texCompletionRecords(NSString *text, BOOL bibliography) {
    static NSRegularExpression *declarations, *entries;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        declarations=pattern(@"\\\\(?:newcommand|renewcommand|providecommand|DeclareRobustCommand|DeclareMathOperator|"
            @"(?:New|Renew|Provide|Declare)DocumentCommand)\\*?\\s*\\{?\\s*\\\\([A-Za-z@]+)"
            @"|\\\\(?:gdef|edef|def)\\s*\\\\([A-Za-z@]+)"
            @"|\\\\(?:newenvironment|renewenvironment|newtheorem|(?:New|Renew|Provide|Declare)DocumentEnvironment)\\*?\\s*\\{([A-Za-z@][A-Za-z0-9@*._-]*)\\}"
            @"|\\\\label\\s*\\{([^{}\\r\\n]+)\\}");
        entries=pattern(@"@([A-Za-z]+)\\s*[{(]\\s*([^,{}\\s]+)\\s*,");
    });
    NSArray *keys=@[@"commands",@"commands",@"environments",@"labels"];
    NSMutableDictionary *records=[NSMutableDictionary dictionary];
    __block NSUInteger collected=0;
    [(bibliography ? entries : declarations) enumerateMatchesInString:text options:0 range:NSMakeRange(0,text.length)
        usingBlock:^(NSTextCheckingResult *match, NSMatchingFlags flags, BOOL *stop) {
        (void)flags;
        if (!match) return;
        NSString *key=@"citations";
        NSRange value=[match rangeAtIndex:2];
        if (bibliography) {
            NSString *type=[text substringWithRange:[match rangeAtIndex:1]].lowercaseString;
            if ([@[@"comment",@"preamble",@"string"] containsObject:type]) return;
        } else {
            if (texEscapedAt(text,match.range.location) || commentedAt(text,match.range.location)) return;
            for (NSUInteger i=1;i<match.numberOfRanges;i++) {
                value=[match rangeAtIndex:i];
                if (value.location!=NSNotFound) { key=keys[i-1]; break; }
            }
        }
        if (!value.length || value.length>240) return;
        if (!records[key]) records[key]=[NSMutableOrderedSet orderedSet];
        [records[key] addObject:texTrim([text substringWithRange:value])];
        if (++collected>=3000) *stop=YES;
    }];
    return records;
}

- (NSArray<NSString *> *)projectCompletionNames:(NSString *)key {
    if (!self.completionIndex) self.completionIndex=[NSMutableDictionary dictionary];
    NSMutableOrderedSet *paths=[NSMutableOrderedSet orderedSetWithArray:sortedPaths(self.files)];
    for (NSString *priority in @[self.root ?: @"",self.active ?: @""]) {
        if (!self.files[priority]) continue;
        [paths removeObject:priority];
        [paths insertObject:priority atIndex:0];
    }
    BOOL bibliography=[key isEqual:@"citations"];
    NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet];
    NSUInteger remaining=3*1024*1024;
    for (NSString *path in paths) {
        if (bibliography ? ![path.pathExtension.lowercaseString isEqual:@"bib"] : !texAssistsPath(path)) continue;
        NSData *input=self.files[path];
        NSDictionary *cached=self.completionIndex[path];
        if (cached[@"input"]!=input) {
            if (input.length>MIN(1024*1024,remaining)) continue;
            remaining-=input.length;
            NSString *text=decodeText(input) ?: @"";
            cached=@{@"input":input,@"records":texCompletionRecords(text,bibliography)};
            self.completionIndex[path]=cached;
        }
        [names addObjectsFromArray:[cached[@"records"][key] array] ?: @[]];
    }
    return names.array;
}

- (NSArray<NSString *> *)completionPathsFor:(NSString *)command {
    BOOL graphics=[command isEqual:@"includegraphics"];
    BOOL bibliography=[@[@"bibliography",@"addbibresource"] containsObject:command];
    NSArray *extensions=graphics ? @[@"pdf",@"eps",@"png",@"jpg",@"jpeg",@"mps"] : bibliography ? @[@"bib"] : @[@"tex",@"ltx"];
    NSMutableOrderedSet *values=[NSMutableOrderedSet orderedSet];
    for (NSString *path in sortedPaths(self.files)) {
        if (![extensions containsObject:path.pathExtension.lowercaseString] || [path isEqual:self.active]) continue;
        NSString *name=path;
        if ([command isEqual:@"bibliography"] || (!graphics && !bibliography && [name.pathExtension.lowercaseString isEqual:@"tex"]))
            name=name.stringByDeletingPathExtension;
        [values addObject:name];
    }
    return values.array;
}

- (NSArray<NSString *> *)completionNamesAt:(NSDictionary *)site text:(NSString *)text {
    BLTeXCompletionKind kind=[site[@"kind"] integerValue];
    if (kind==BLTeXReference) return [self projectCompletionNames:@"labels"];
    if (kind==BLTeXCitation) return [self projectCompletionNames:@"citations"];
    if (kind==BLTeXPath) return [self completionPathsFor:site[@"command"]];
    if (kind==BLTeXPackage || kind==BLTeXClass) {
        NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet];
        NSString *suffix=kind==BLTeXPackage ? @"sty" : @"cls";
        for (NSString *path in sortedPaths(self.files)) if ([path.pathExtension isEqual:suffix])
            [names addObject:path.lastPathComponent.stringByDeletingPathExtension];
        [names addObjectsFromArray:kind==BLTeXPackage ?
            texWords(@"amsmath amssymb amsthm graphicx geometry xcolor hyperref cleveref booktabs array tabularx longtable "
                     @"mathtools microtype enumitem siunitx tikz pgfplots biblatex natbib fontspec unicode-math babel polyglossia "
                     @"listings minted float subcaption caption multicol xparse etoolbox fontenc inputenc lmodern") :
            texWords(@"article report book letter memoir beamer standalone scrartcl scrreprt scrbook amsart amsbook IEEEtran revtex4-2")];
        return names.array;
    }
    NSUInteger offset=[site[@"range"] rangeValue].location;
    NSArray *open=texOpenEnvironments(text,offset);
    if (kind==BLTeXEnd) return open.reverseObjectEnumerator.allObjects;
    BOOL math=texMathAt(text,offset,open);
    BOOL preamble=[self.active isEqual:self.root] && ![open containsObject:@"document"] && !math;
    NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSet];
    if (kind==BLTeXBegin) {
        if (preamble) [names addObject:@"document"];
        if (math) [names addObjectsFromArray:texWords(@"aligned cases pmatrix bmatrix matrix array gathered split")];
        [names addObjectsFromArray:[self projectCompletionNames:@"environments"]];
        [names addObjectsFromArray:texWords(@"itemize enumerate equation equation* align align* figure table tabular quote "
            @"description center abstract theorem proof gather gather* multline split aligned cases array matrix pmatrix bmatrix "
            @"verbatim lstlisting minted tikzpicture axis frame minipage tabularx longtable thebibliography document")];
        return names.array;
    }
    if (preamble) [names addObjectsFromArray:texWords(@"documentclass usepackage newcommand newenvironment title author date")];
    if (math) [names addObjectsFromArray:texWords(@"frac sqrt sum int lim alpha beta gamma delta pi theta left right text mathbb mathbf")];
    [names addObjectsFromArray:[self projectCompletionNames:@"commands"]];
    [names addObjectsFromArray:texWords(@"begin end section subsection chapter paragraph emph textbf textit label ref cite includegraphics "
        @"item caption centering documentclass usepackage title author date maketitle tableofcontents subsubsection part "
        @"texttt textsc textrm textsf textcolor underline input include subfile eqref autoref nameref cref Cref pageref "
        @"citet citep parencite textcite autocite footcite nocite bibliography bibliographystyle printbibliography addbibresource "
        @"hline frac dfrac tfrac sqrt binom sum prod int iint oint lim left right mathbb mathbf mathrm mathcal "
        @"text vec hat bar tilde dot ddot alpha beta gamma delta epsilon varepsilon theta lambda mu rho pi sigma phi "
        @"varphi omega Gamma Delta Theta Lambda Pi Sigma Phi Omega infty times cdot partial nabla leq geq neq approx "
        @"equiv pm to mapsto rightarrow leftarrow forall exists emptyset subset superset in notin sim mid ell zeta eta "
        @"newcommand renewcommand newenvironment newtheorem newpage clearpage footnote href url vspace hspace setlength tag")];
    return names.array;
}

- (void)addTypingOptions:(NSMenu *)menu {
    NSMenuItem *completion=item(menu,@"Auto-complete",@"character.cursor.ibeam",self,@selector(toggleTypingOption:));
    completion.representedObject=@"TeXNoCompletion";
    completion.state=![NSUserDefaults.standardUserDefaults boolForKey:completion.representedObject];
    NSMenuItem *pairs=item(menu,@"Close delimiters automatically",@"curlybraces",self,@selector(toggleTypingOption:));
    pairs.representedObject=@"TeXNoPairs";
    pairs.state=![NSUserDefaults.standardUserDefaults boolForKey:pairs.representedObject];
}

- (void)toggleTypingOption:(NSMenuItem *)sender {
    NSString *key=sender.representedObject;
    NSUserDefaults *defaults=NSUserDefaults.standardUserDefaults;
    [defaults setBool:![defaults boolForKey:key] forKey:key];
    [BLGlassMenu closeCompletionsInTextView:self.source];
}

- (void)updateCompletions:(BOOL)explicit {
    NSTextView *source=self.source;
    NSRange selection=source.selectedRange;
    if (!source.editable || !texAssistsPath(self.active) || !self.loaded || source.hasMarkedText ||
        source.hiddenOrHasHiddenAncestor || self.window.firstResponder!=source || selection.length ||
        (!explicit && [NSUserDefaults.standardUserDefaults boolForKey:@"TeXNoCompletion"])) {
        [BLGlassMenu closeCompletionsInTextView:source];
        return;
    }
    NSString *text=source.string;
    if (selection.location>text.length) return;
    NSDictionary *site=texCompletionSite(text,selection.location,explicit);
    if (!site || texLiteralAt(text,selection.location)) { [BLGlassMenu closeCompletionsInTextView:source]; return; }
    NSRange range=[site[@"range"] rangeValue];
    NSString *query=site[@"query"];
    BLTeXCompletionKind kind=[site[@"kind"] integerValue];
    NSMenu *menu=actions(@"Completions");
    NSString *symbol=@[@"function",@"curlybraces",@"curlybraces",@"link",@"quote.closing",@"doc",@"shippingbox",@"doc.text"][kind];
    NSMutableArray *prefixes=[NSMutableArray array], *contains=[NSMutableArray array];
    for (NSString *name in [self completionNamesAt:site text:text]) {
        if (!query.length || [name rangeOfString:query options:NSCaseInsensitiveSearch|NSAnchoredSearch].location==0)
            [prefixes addObject:name];
        else if (kind>=BLTeXReference && [name localizedCaseInsensitiveContainsString:query]) [contains addObject:name];
    }
    [prefixes addObjectsFromArray:contains];
    for (NSString *name in prefixes) {
        NSString *title=name;
        if (kind==BLTeXBegin || kind==BLTeXEnd) title=[NSString stringWithFormat:@"\\%@{%@}",kind==BLTeXBegin ? @"begin" : @"end",name];
        if (kind==BLTeXCommand) title=[@"\\" stringByAppendingString:name];
        if (!explicit && [title isEqual:[text substringWithRange:range]] &&
            (kind!=BLTeXCommand || !texCommandArguments()[name])) continue;
        NSMenuItem *row=item(menu,title,symbol,self,@selector(insertCompletion:));
        row.toolTip=kind==BLTeXBegin ? [NSString stringWithFormat:@"Insert %@ and its closing line",name] : title;
        row.representedObject=@{@"kind":@(kind),@"name":name,@"range":site[@"range"],@"caret":@(selection.location),
                                @"expected":[text substringWithRange:range]};
        if (menu.numberOfItems==9) break;
    }
    if (!menu.numberOfItems) { [BLGlassMenu closeCompletionsInTextView:source]; return; }
    NSRect screen=[source firstRectForCharacterRange:selection actualRange:NULL];
    NSRect caret=[source convertRect:[self.window convertRectFromScreen:screen] fromView:nil];
    if (NSHeight(caret)>0 && NSPointInRect(NSMakePoint(NSMinX(caret),NSMidY(caret)),source.visibleRect))
        [BLGlassMenu showCompletions:menu caret:caret inTextView:source];
    else [BLGlassMenu closeCompletionsInTextView:source];
}

- (void)insertCompletion:(NSMenuItem *)sender {
    NSDictionary *choice=sender.representedObject;
    NSString *text=self.source.string;
    NSRange range=[choice[@"range"] rangeValue];
    if (!self.source.editable || NSMaxRange(range)>text.length || self.source.selectedRange.length ||
        self.source.selectedRange.location!=[choice[@"caret"] unsignedIntegerValue] ||
        ![[text substringWithRange:range] isEqual:choice[@"expected"]]) return;
    BLTeXCompletionKind kind=[choice[@"kind"] integerValue];
    NSString *name=choice[@"name"];
    NSUInteger end=NSMaxRange(range);
    NSString *result=name;
    if (kind==BLTeXCommand) {
        NSString *arguments=texHasAt(text,@"{",end) || texHasAt(text,@"[",end) ? @"" : texCommandArguments()[name] ?: @"";
        result=[NSString stringWithFormat:@"\\%@%@",name,arguments];
    } else if (kind==BLTeXBegin || kind==BLTeXEnd) {
        NSString *command=kind==BLTeXBegin ? @"begin" : @"end";
        result=[NSString stringWithFormat:@"\\%@{%@}",command,name];
        if (kind==BLTeXBegin) {
            for (NSArray *pair in texPairs(text)) {
                if ([pair[0] range].location!=range.location) continue;
                NSString *current=[text substringWithRange:[pair[0] rangeAtIndex:2]];
                if (![current isEqual:name]) [self renamePair:pair name:name];
                self.source.selectedRange=NSMakeRange(range.location+result.length,0);
                return;
            }
            NSTextCheckingResult *next=[texEnvironmentTokens() firstMatchInString:text options:0 range:NSMakeRange(end,text.length-end)];
            BOOL alreadyClosed=next && [[text substringWithRange:[next rangeAtIndex:1]] isEqual:@"end"] &&
                [[text substringWithRange:[next rangeAtIndex:2]] isEqual:name] && !commentedAt(text,next.range.location);
            if (!alreadyClosed) {
                NSUInteger line=[text lineRangeForRange:NSMakeRange(range.location,0)].location;
                NSUInteger pad=line;
                while (pad<range.location && [NSCharacterSet.whitespaceCharacterSet characterIsMember:[text characterAtIndex:pad]]) pad++;
                NSString *indent=[text substringWithRange:NSMakeRange(line,pad-line)];
                NSString *newline=[text containsString:@"\r\n"] ? @"\r\n" : @"\n";
                NSString *intro=[@[@"itemize",@"enumerate",@"description"] containsObject:name] ? @"\\item " : @"";
                NSString *required=@{@"tabular":@"{¦}",@"tabularx":@"{\\linewidth}{¦}",@"array":@"{¦}",
                    @"minipage":@"{\\linewidth}",@"minted":@"{¦}",@"thebibliography":@"{99}"}[name] ?: @"";
                NSString *bodyIndent=[name isEqual:@"document"] || texVerbatimEnvironment(name) ? indent : [indent stringByAppendingString:self.indentString];
                result=[NSString stringWithFormat:@"%@%@%@%@%@¦%@%@\\end{%@}",result,required,newline,bodyIndent,intro,newline,indent,name];
            }
        }
    } else if (!texHasAt(text,@"}",end) && !texHasAt(text,@",",end) &&
               !texHasAt(text,@" ",end) && !texHasAt(text,@"\t",end)) {
        result=[result stringByAppendingString:@"}"];
    }
    NSMutableString *insertion=result.mutableCopy;
    NSMutableArray<NSNumber *> *arguments=[NSMutableArray array];
    if (kind==BLTeXCommand || kind==BLTeXBegin) {
        while (YES) {
            NSRange marker=[insertion rangeOfString:@"¦"];
            if (marker.location==NSNotFound) break;
            [arguments addObject:@(marker.location)];
            [insertion deleteCharactersInRange:marker];
        }
    }
    if (![insertion canBeConvertedToEncoding:self.sourceEncoding]) {
        [self showError:@"This file’s encoding cannot store that completion. Convert it to UTF-8 from the file menu."];
        return;
    }
    if (![self texEdit:range text:insertion name:@"Complete LaTeX"]) return;
    NSLayoutManager *layout=self.source.layoutManager;
    [layout removeTemporaryAttribute:BLTeXArgumentEnd forCharacterRange:NSMakeRange(0,self.source.string.length)];
    for (NSUInteger i=0;i+1<arguments.count;i++) {
        NSUInteger index=range.location+arguments[i].unsignedIntegerValue;
        NSUInteger distance=arguments[i+1].unsignedIntegerValue-arguments[i].unsignedIntegerValue;
        [layout addTemporaryAttribute:BLTeXArgumentEnd value:@(distance) forCharacterRange:NSMakeRange(index,1)];
    }
    NSUInteger position=range.location+(arguments.count ? arguments.firstObject.unsignedIntegerValue : insertion.length);
    if (kind==BLTeXCommand && !arguments.count && texHasAt(self.source.string,@"{",position)) position++;
    self.source.selectedRange=NSMakeRange(position,0);
    [self.source scrollRangeToVisible:self.source.selectedRange];
    if (kind==BLTeXCommand) [self updateCompletions:NO];
}

- (BOOL)advanceCompletionArgument {
    NSRange range=self.source.selectedRange;
    if (range.length || range.location>=self.source.string.length) return NO;
    NSNumber *distance=[self.source.layoutManager temporaryAttribute:BLTeXArgumentEnd
        atCharacterIndex:range.location effectiveRange:NULL];
    if (!distance || distance.unsignedIntegerValue>self.source.string.length-range.location) return NO;
    self.source.selectedRange=NSMakeRange(range.location+distance.unsignedIntegerValue,0);
    [self.source scrollRangeToVisible:self.source.selectedRange];
    return YES;
}
