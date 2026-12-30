typedef NS_ENUM(NSUInteger,BLTeXColor) {
    BLTeXControlWord, BLTeXStructure, BLTeXKey, BLTeXFile, BLTeXMath,
    BLTeXDelimiter, BLTeXComment, BLTeXLiteral, BLTeXColorCount
};

@interface BLTeXSyntax : NSObject
@property (nonatomic,strong) NSArray<NSMutableIndexSet *> *colors;
@property (nonatomic,strong) NSMutableArray<NSDictionary *> *issues,*outline;
@end
@implementation BLTeXSyntax
- (instancetype)init {
    if ((self=[super init])) {
        NSMutableArray *colors=[NSMutableArray array];
        for (NSUInteger i=0;i<BLTeXColorCount;i++) [colors addObject:[NSMutableIndexSet indexSet]];
        self.colors=colors;
        self.issues=[NSMutableArray array];
        self.outline=[NSMutableArray array];
    }
    return self;
}
@end

static void texColor(BLTeXSyntax *syntax,BLTeXColor kind,NSRange range) {
    if (range.length) [syntax.colors[kind] addIndexesInRange:range];
}
static void texProblem(BLTeXSyntax *syntax,NSRange range,NSString *message) {
    // A partially pasted fragment can contain thousands of unmatched groups.
    if (syntax.issues.count<100) [syntax.issues addObject:@{@"range":[NSValue valueWithRange:range],@"message":message}];
}
static BOOL texNewline(unichar ch) { return ch=='\n' || ch=='\r' || ch==0x2028 || ch==0x2029; }
static BOOL texWordLetter(unichar ch,BOOL expl) {
    return (ch>='a' && ch<='z') || (ch>='A' && ch<='Z') || ch=='@' || (expl && (ch==':' || ch=='_'));
}
static NSUInteger texSkipSpace(NSString *text,NSUInteger i) {
    while (i<text.length) {
        unichar ch=[text characterAtIndex:i];
        if ([NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:ch]) i++;
        else if (ch=='%') i=NSMaxRange([text lineRangeForRange:NSMakeRange(i,0)]);
        else break;
    }
    return i;
}
static NSRange texArgument(NSString *text,NSUInteger start,unichar open,unichar close) {
    if (start>=text.length || [text characterAtIndex:start]!=open) return NSMakeRange(NSNotFound,0);
    NSUInteger depth=1, braces=0;
    // Semantic coloring only needs a command's name or argument. The main
    // lexer handles the rest, including long groups and missing terminators.
    NSUInteger stop=MIN(text.length,start+8192);
    for (NSUInteger i=start+1;i<stop;i++) {
        unichar ch=[text characterAtIndex:i];
        if (ch=='\\') { i++; continue; }
        if (ch=='%') { i=NSMaxRange([text lineRangeForRange:NSMakeRange(i,0)])-1; continue; }
        if (open=='[' && ch=='{') braces++;
        if (open=='[' && ch=='}' && braces) braces--;
        if (braces) continue;
        if (ch==open) depth++;
        else if (ch==close && !--depth) return NSMakeRange(start+1,i-start-1);
    }
    return NSMakeRange(NSNotFound,0);
}

static NSRange texCommandArgument(NSString *text,NSUInteger start) {
    NSUInteger i=texSkipSpace(text,start);
    while (i<text.length && [text characterAtIndex:i]=='[') {
        NSRange arg=texArgument(text,i,'[',']');
        if (arg.location==NSNotFound) return arg;
        i=texSkipSpace(text,NSMaxRange(arg)+1);
    }
    return texArgument(text,i,'{','}');
}
static BOOL texMathEnvironment(NSString *name) {
    if ([name hasSuffix:@"*"]) name=[name substringToIndex:name.length-1];
    return [@[@"math",@"displaymath",@"equation",@"align",@"alignat",@"flalign",@"gather",@"multline",@"eqnarray"] containsObject:name];
}
static BOOL texRawEnvironment(NSString *name) {
    return texVerbatimEnvironment(name) || [@[@"comment",@"filecontents",@"filecontents*",@"luacode",@"luacode*"] containsObject:name];
}

static BLTeXSyntax *texBibliographySyntax(NSString *text) {
    BLTeXSyntax *syntax=[BLTeXSyntax new];
    NSArray *matches=@[
        @[pattern(@"^[ \\t]*(@[A-Za-z]+)[ \\t]*[({]([^,={}()\\r\\n]+),"),@[@(BLTeXStructure),@(BLTeXKey)]],
        @[pattern(@"^[ \\t]*([A-Za-z][A-Za-z0-9_-]*)[ \\t]*=[ \\t]*([^\\r\\n]+)"),@[@(BLTeXControlWord),@(BLTeXLiteral)]],
        @[pattern(@"^[ \\t]*(%[^\\r\\n]*)"),@[@(BLTeXComment)]]
    ];
    for (NSArray *spec in matches) [spec[0] enumerateMatchesInString:text options:0 range:NSMakeRange(0,text.length)
        usingBlock:^(NSTextCheckingResult *match,NSMatchingFlags flags,BOOL *stop) {
            (void)flags; (void)stop;
            NSArray *colors=spec[1];
            for (NSUInteger i=0;i<colors.count;i++) texColor(syntax,[colors[i] unsignedIntegerValue],[match rangeAtIndex:i+1]);
        }];
    return syntax;
}

static BLTeXSyntax *texSourceSyntax(NSString *text,BOOL check) {
    BLTeXSyntax *syntax=[BLTeXSyntax new];
    NSMutableArray<NSValue *> *braces=[NSMutableArray array];
    NSMutableArray<NSArray *> *environments=[NSMutableArray array];
    NSUInteger mathEnvironments=0;
    NSString *closer=nil;
    NSRange mathStart=NSMakeRange(0,0);
    BOOL expl=NO;
    NSArray *headings=@[@"title",@"part",@"chapter",@"section",@"subsection",@"subsubsection",@"paragraph",@"subparagraph"];
    NSSet *files=[NSSet setWithArray:@[@"documentclass",@"usepackage",@"RequirePackage",@"input",@"include",@"includegraphics",@"addbibresource",@"bibliography",@"bibliographystyle"]];
    NSSet *keys=[NSSet setWithArray:@[@"label",@"ref",@"eqref",@"pageref",@"autoref",@"nameref",@"cref",@"Cref",@"cite",@"citep",@"citet",@"parencite",@"textcite",@"autocite",@"footcite",@"nocite"]];
    for (NSUInteger i=0;i<text.length;) {
        NSUInteger start=i++;
        unichar ch=[text characterAtIndex:start];
        if (ch=='%') {
            NSUInteger end;
            [text getLineStart:NULL end:&i contentsEnd:&end forRange:NSMakeRange(start,0)];
            texColor(syntax,BLTeXComment,NSMakeRange(start,end-start));
            continue;
        }

        NSString *command=nil;
        if (ch=='\\' && i<text.length) {
            unichar first=[text characterAtIndex:i++];
            if (texWordLetter(first,expl)) while (i<text.length && texWordLetter([text characterAtIndex:i],expl)) i++;
            command=[text substringWithRange:NSMakeRange(start+1,i-start-1)];
        }
        NSString *delimiter=nil;
        if (ch=='$') {
            if (i<text.length && [text characterAtIndex:i]=='$') { i++; delimiter=@"$$"; }
            else delimiter=@"$";
        } else if (command.length==1 && [@"()[]" containsString:command]) {
            delimiter=[@"\\" stringByAppendingString:command];
        }
        NSRange token=NSMakeRange(start,i-start);
        if (delimiter) {
            texColor(syntax,BLTeXDelimiter,token);
            if ([delimiter isEqual:closer]) { closer=nil; continue; }
            if (closer) {
                if (check) texProblem(syntax,token,[NSString stringWithFormat:@"Expected %@ to close this math expression.",closer]);
                continue;
            }
            NSString *end=@{@"\\(":@"\\)",@"\\[":@"\\]",@"$":@"$",@"$$":@"$$"}[delimiter];
            if (end && !mathEnvironments) { closer=end; mathStart=token; }
            else if (check && !end) texProblem(syntax,token,@"This math delimiter has no opening match.");
            continue;
        }
        if (command) {
            if ([command isEqual:@"ExplSyntaxOn"]) expl=YES;
            if ([command isEqual:@"ExplSyntaxOff"]) expl=NO;
            BOOL begin=[command isEqual:@"begin"], end=[command isEqual:@"end"];
            NSUInteger heading=[headings indexOfObject:command];
            BOOL file=[files containsObject:command], key=[keys containsObject:command];
            BOOL structure=begin || end || heading!=NSNotFound || file;
            texColor(syntax,structure ? BLTeXStructure : BLTeXControlWord,token);
            BOOL listing=[command isEqual:@"lstinline"];
            if ([command isEqual:@"verb"] || [command isEqual:@"Verb"] || listing) {
                if (i<text.length && [text characterAtIndex:i]=='*') i++;
                if (listing && i<text.length && [text characterAtIndex:i]=='[') {
                    NSRange option=texArgument(text,i,'[',']');
                    if (option.location!=NSNotFound) i=NSMaxRange(option)+1;
                }
                if (i<text.length && ![NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[text characterAtIndex:i]]) {
                    NSUInteger literal=i++;
                    unichar mark=[text characterAtIndex:literal];
                    if (listing && mark=='{') mark='}';
                    while (i<text.length && !texNewline([text characterAtIndex:i]) && [text characterAtIndex:i]!=mark) i++;
                    if (i<text.length && [text characterAtIndex:i]==mark) i++;
                    else if (check) texProblem(syntax,token,@"Close the inline verbatim text with the same delimiter.");
                    texColor(syntax,BLTeXLiteral,NSMakeRange(literal,i-literal));
                }
                continue;
            }
            if ([@[@"url",@"path",@"nolinkurl"] containsObject:command]) {
                NSUInteger arg=texSkipSpace(text,i);
                if (arg<text.length && [text characterAtIndex:arg]=='{') {
                    NSUInteger end=arg+1;
                    while (end<text.length && !texNewline([text characterAtIndex:end]) && [text characterAtIndex:end]!='}') {
                        BOOL escaped=[text characterAtIndex:end]=='\\' && end+1<text.length && !texNewline([text characterAtIndex:end+1]);
                        end+=escaped ? 2 : 1;
                    }
                    if (end<text.length && [text characterAtIndex:end]=='}') {
                        texColor(syntax,BLTeXLiteral,NSMakeRange(arg,end-arg+1));
                        i=end+1;
                    }
                }
                continue;
            }
            if (i<text.length && [text characterAtIndex:i]=='*') i++;
            NSRange arg=structure || key ? texCommandArgument(text,i) : NSMakeRange(NSNotFound,0);
            if (arg.location==NSNotFound || !arg.length) continue;
            NSString *value=[text substringWithRange:arg];
            if (heading!=NSNotFound) {
                NSUInteger depth=heading>=4 ? heading-3 : 0;
                NSString *title=[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                if (title.length) [syntax.outline addObject:@{@"range":[NSValue valueWithRange:arg],@"title":title,@"depth":@(depth)}];
                continue;
            }
            if ([value rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"{}\\%\r\n"]].location!=NSNotFound) continue;
            if (file || key) texColor(syntax,file ? BLTeXFile : BLTeXKey,arg);
            if (!begin && !end) continue;
            NSString *name=[value stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            texColor(syntax,BLTeXStructure,arg);
            texColor(syntax,BLTeXDelimiter,NSMakeRange(arg.location-1,1));
            texColor(syntax,BLTeXDelimiter,NSMakeRange(NSMaxRange(arg),1));
            // Scan optional arguments and any comments between the command and
            // its group normally. Only advance here if the group is adjacent.
            BOOL adjacent=[text rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"%["]
                options:0 range:NSMakeRange(i,arg.location-i)].location==NSNotFound;
            if (adjacent) i=NSMaxRange(arg)+1;
            if (begin && adjacent && texRawEnvironment(name)) {
                NSString *finish=[NSString stringWithFormat:@"\\end{%@}",name];
                NSRange literalEnd=[text rangeOfString:finish options:NSLiteralSearch range:NSMakeRange(i,text.length-i)];
                NSUInteger stop=literalEnd.location==NSNotFound ? text.length : literalEnd.location;
                texColor(syntax,[name isEqual:@"comment"] ? BLTeXComment : BLTeXLiteral,NSMakeRange(i,stop-i));
                if (literalEnd.location!=NSNotFound) texColor(syntax,BLTeXStructure,literalEnd);
                else if (check) texProblem(syntax,token,[NSString stringWithFormat:@"Add %@ to close this environment.",finish]);
                i=literalEnd.location==NSNotFound ? text.length : NSMaxRange(literalEnd);
            } else if (begin) {
                [environments addObject:@[name,[NSValue valueWithRange:token]]];
                if (texMathEnvironment(name)) mathEnvironments++;
            } else {
                NSString *open=environments.lastObject.firstObject;
                if ([open isEqual:name]) {
                    [environments removeLastObject];
                    if (texMathEnvironment(name)) mathEnvironments--;
                } else if (check) texProblem(syntax,arg,open.length ?
                    [NSString stringWithFormat:@"This closes %@, but %@ is still open.",name,open] :
                    [NSString stringWithFormat:@"No opening environment for %@.",name]);
            }
            continue;
        }
        if (ch=='{' || ch=='}') {
            texColor(syntax,BLTeXDelimiter,token);
            if (ch=='{') [braces addObject:[NSValue valueWithRange:token]];
            else if (braces.count) [braces removeLastObject];
            else if (check) texProblem(syntax,token,@"This closing brace has no opening brace.");
        } else if (closer || mathEnvironments) texColor(syntax,ch=='^' || ch=='_' || ch=='&' ? BLTeXDelimiter : BLTeXMath,token);
    }
    if (check) {
        if (closer) texProblem(syntax,mathStart,[NSString stringWithFormat:@"Add %@ to close this math expression.",closer]);
        for (NSValue *opening in braces) texProblem(syntax,opening.rangeValue,@"Add a closing brace for this group.");
        for (NSArray *opening in environments) texProblem(syntax,[opening[1] rangeValue],
            [NSString stringWithFormat:@"Add \\end{%@} to close this environment.",opening[0]]);
    }
    return syntax;
}
