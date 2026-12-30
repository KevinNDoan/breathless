// Work in the original UTF-16 coordinates. The parser ignores comments and
// escaped braces and pairs nested environments by name, never by a global edit.
static NSArray *texMatches(NSString *s, NSString *expression) {
    NSMutableArray *out=[NSMutableArray array];
    for (NSTextCheckingResult *m in [pattern(expression) matchesInString:s options:0 range:NSMakeRange(0,s.length)])
        if (!commentedAt(s,m.range.location)) [out addObject:m];
    return out;
}
static BOOL texInside(NSRange a,NSRange b) {
    return b.location>=a.location && NSMaxRange(b)<=NSMaxRange(a);
}
static NSString *texTrim(NSString *s) {
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSArray *texPairs(NSString *s) {
    NSMutableArray *stack=[NSMutableArray array],*pairs=[NSMutableArray array];
    for (NSTextCheckingResult *m in texMatches(s,@"\\\\(begin|end)\\s*\\{([^{}]+)\\}")) {
        if ([[s substringWithRange:[m rangeAtIndex:1]] isEqual:@"begin"]) [stack addObject:m];
        else if (stack.count) {
            NSTextCheckingResult *start=stack.lastObject;
            if ([[s substringWithRange:[start rangeAtIndex:2]] isEqual:[s substringWithRange:[m rangeAtIndex:2]]])
                [pairs addObject:@[start,m]];
            [stack removeLastObject];
        }
    }
    return pairs;
}
static NSArray *texSections(NSString *s) {
    NSArray *levels=@[@"part",@"chapter",@"section",@"subsection",@"subsubsection",@"paragraph",@"subparagraph"];
    NSArray *hits=texMatches(s,@"\\\\(part|chapter|section|subsection|subsubsection|paragraph|subparagraph)\\*?\\s*(?:\\[[^\\]]*\\])?\\{([^{}]+)\\}|\\\\end\\{document\\}");
    NSMutableArray *result=[NSMutableArray array],*open=[NSMutableArray array];
    for (NSUInteger i=0;i<=hits.count;i++) {
        NSTextCheckingResult *m=i==hits.count ? nil : hits[i];
        BOOL end=!m || [m rangeAtIndex:1].location==NSNotFound;
        NSInteger depth=end ? -1 : (NSInteger)[levels indexOfObject:[s substringWithRange:[m rangeAtIndex:1]]];
        NSUInteger pos=m ? [s lineRangeForRange:m.range].location : s.length;
        if (m && texTrim([s substringWithRange:NSMakeRange(pos,m.range.location-pos)]).length) pos=m.range.location;
        while (open.count && [open.lastObject[@"level"] integerValue]>=depth) {
            NSMutableDictionary *entry=open.lastObject;
            NSUInteger from=[entry[@"start"] unsignedIntegerValue];
            entry[@"range"]=[NSValue valueWithRange:NSMakeRange(from,pos-from)];
            [open removeLastObject];
        }
        if (end) break;
        NSMutableDictionary *row=[@{@"title":[s substringWithRange:[m rangeAtIndex:2]],@"start":@(pos),@"level":@(depth)} mutableCopy];
        [open addObject:row]; [result addObject:row];
    }
    return result;
}
static NSRange texExpand(NSString *s,NSRange r) {
    NSRange best=NSMakeRange(NSNotFound,0);
    NSMutableArray *ranges=[NSMutableArray array], *stack=[NSMutableArray array];
    for (NSTextCheckingResult *m in texMatches(s,@"\\\\(?:[A-Za-z@]+\\*?|.)|[{}]")) {
        unichar c=[s characterAtIndex:m.range.location];
        if (c=='\\') [ranges addObject:[NSValue valueWithRange:m.range]];
        else if (c=='{') [stack addObject:@(m.range.location)];
        else if (stack.count) {
            NSUInteger start=[stack.lastObject unsignedIntegerValue]; [stack removeLastObject];
            NSRange group=NSMakeRange(start,NSMaxRange(m.range)-start);
            [ranges addObject:[NSValue valueWithRange:NSMakeRange(start+1,group.length-2)]];
            [ranges addObject:[NSValue valueWithRange:group]];
            NSUInteger p=start;
            while (p && [[NSCharacterSet letterCharacterSet] characterIsMember:[s characterAtIndex:p-1]]) p--;
            if (p && p<start && [s characterAtIndex:p-1]=='\\') [ranges addObject:[NSValue valueWithRange:NSMakeRange(p-1,NSMaxRange(group)-p+1)]];
        }
    }
    for (NSArray *pair in texPairs(s)) [ranges addObject:[NSValue valueWithRange:NSUnionRange([pair[0] range],[pair[1] range])]];
    for (NSDictionary *section in texSections(s)) [ranges addObject:section[@"range"]];
    for (NSValue *v in ranges) if (v.rangeValue.length>r.length && texInside(v.rangeValue,r) &&
        (best.location==NSNotFound || v.rangeValue.length<best.length)) best=v.rangeValue;
    return best.location==NSNotFound ? r : best;
}
static NSString *texEscapeProse(NSString *s) {
    NSDictionary *esc=@{@"#":@"\\#",@"%":@"\\%",@"&":@"\\&", @"_":@"\\_",@"$":@"\\$",@"{":@"\\{",@"}":@"\\}",
        @"^":@"\\textasciicircum{}",@"~":@"\\textasciitilde{}",@"\\":@"\\textbackslash{}"};
    NSMutableString *result=[NSMutableString string];
    NSRegularExpression *tokens=pattern(@"\\$\\$(?:\\\\.|[^$])+?\\$\\$|\\$(?:\\\\.|[^$\\n])+?\\$|\\\\\\([\\s\\S]*?\\\\\\)|\\\\\\[[\\s\\S]*?\\\\\\]|[#$%&_{}^~\\\\]");
    NSUInteger p=0;
    for (NSTextCheckingResult *m in [tokens matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
        [result appendString:[s substringWithRange:NSMakeRange(p,m.range.location-p)]];
        NSString *token=[s substringWithRange:m.range]; [result appendString:esc[token] ?: token];
        p=NSMaxRange(m.range);
    }
    [result appendString:[s substringFromIndex:p]]; return result;
}
- (BOOL)texEdit:(NSRange)r text:(NSString *)newText name:(NSString *)name {
    if (self.readOnly || !self.source.editable || NSMaxRange(r)>self.source.string.length ||
        ![newText canBeConvertedToEncoding:self.sourceEncoding]) return NO;
    [self.source breakUndoCoalescing];
    [self.source insertText:newText replacementRange:r];
    [self.source breakUndoCoalescing];
    [self.sourceUndo setActionName:name];
    [self refreshSource]; return YES;
}
- (void)wrapSource:(NSString *)name range:(NSRange)r {
    if (![pattern(@"\\A[A-Za-z@][A-Za-z0-9@*._-]*\\z") firstMatchInString:name options:0 range:NSMakeRange(0,name.length)]) {
        [self showError:@"Use an environment name such as align* or theorem."]; return;
    }
    NSString *s=self.source.string;
    NSUInteger p=[s lineRangeForRange:NSMakeRange(r.location,0)].location;
    NSString *indent=[s substringWithRange:NSMakeRange(p,r.location-p)];
    if (texTrim(indent).length) indent=@"";
    NSString *nl=[s containsString:@"\r\n"] ? @"\r\n" : @"\n";
    NSString *inner=[s substringWithRange:r];
    NSString *prefix=[NSString stringWithFormat:@"\\begin{%@}%@%@",name,nl,indent];
    NSString *suffix=[NSString stringWithFormat:@"%@%@\\end{%@}",[inner hasSuffix:@"\n"] ? @"" : nl,indent,name];
    if ([inner hasSuffix:@"\n"]) suffix=[suffix stringByAppendingString:nl];
    if ([self texEdit:r text:[NSString stringWithFormat:@"%@%@%@",prefix,inner,suffix] name:@"Wrap environment"])
        self.source.selectedRange=NSMakeRange(r.location+prefix.length,inner.length);
}
- (void)renamePair:(NSArray *)pair name:(NSString *)name {
    if (![pattern(@"\\A[A-Za-z@][A-Za-z0-9@*._-]*\\z") firstMatchInString:name options:0 range:NSMakeRange(0,name.length)]) {
        [self showError:@"Use a valid environment name."]; return;
    }
    NSRange a=[pair[0] rangeAtIndex:2],b=[pair[1] rangeAtIndex:2];
    NSRange whole=NSUnionRange(a,b);
    NSMutableString *v=[[self.source.string substringWithRange:whole] mutableCopy];
    [v replaceCharactersInRange:NSMakeRange(b.location-a.location,b.length) withString:name];
    [v replaceCharactersInRange:NSMakeRange(0,a.length) withString:name];
    [self texEdit:whole text:v name:@"Rename environment"];
}
- (void)moveSection:(NSRange)r by:(NSInteger)delta {
    NSString *s=self.source.string;
    NSArray *list=texSections(s); NSDictionary *current=nil;
    for (NSDictionary *row in list) if (texInside([row[@"range"] rangeValue],r)) current=row;
    if (!current) return;
    NSRange a=[current[@"range"] rangeValue];
    for (NSDictionary *row in list) {
        if (![row[@"level"] isEqual:current[@"level"]]) continue;
        NSRange b=[row[@"range"] rangeValue];
        if (delta<0 ? NSMaxRange(b)!=a.location : NSMaxRange(a)!=b.location) continue;
        NSRange block=NSUnionRange(a,b);
        NSString *one=[s substringWithRange:delta<0 ? a : b],*two=[s substringWithRange:delta<0 ? b : a];
        NSString *join=[one hasSuffix:@"\n"] ? @"" : @"\n";
        NSString *combined=[NSString stringWithFormat:@"%@%@%@",one,join,two];
        if ([self texEdit:block text:combined name:@"Move section"]) {
            [self.source setSelectedRange:NSMakeRange(block.location+(delta>0 ? one.length+join.length : 0)+r.location-a.location,r.length)];
            [self.source scrollRangeToVisible:self.source.selectedRange];
        }
        return;
    }
    self.status.stringValue=@"No sibling section in that direction";
}
- (NSMenu *)sectionCommands:(NSUInteger)index {
    NSMenu *m=actions(@"Move section");
    if (!self.liveSearch && index<self.outlineRows.count) {
        for (NSString *title in @[@"Move section up",@"Move section down"]) {
            NSMenuItem *i=item(m,title,nil,self,@selector(texSourceCommand:));
            i.tag=m.numberOfItems==1 ? 10 : 11; i.representedObject=self.outlineRows[index][@"range"];
            i.enabled=self.source.editable;
        }
    }
    return m;
}
- (BOOL)extractBlock:(NSRange)r file:(NSString *)name replace:(BOOL)replace {
    if (!self.source.editable || !r.length || !pathAvailable(self.files,name) || !isMain(name) ||
        [name rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"#%{}$^~&"]].location!=NSNotFound ||
        self.files.count>=maxFiles || NSMaxRange(r)>self.source.string.length) return NO;
    NSUInteger bytes=0; for (NSData *d in self.files.allValues) bytes+=d.length;
    NSData *data=[[self.source.string substringWithRange:r] dataUsingEncoding:self.sourceEncoding];
    if (!data || bytes+data.length>maxProjectBytes) return NO;
    if (replace && ![self texEdit:r text:[NSString stringWithFormat:@"\\input{%@}",name] name:@"Extract source"]) return NO;
    self.files[name]=data; [self refreshTree]; [self projectChanged]; return YES;
}
- (BOOL)inlineInclude:(NSRange)r {
    NSString *s=self.source.string;
    for (NSTextCheckingResult *m in texMatches(s,@"\\\\(?:input|include)\\s*\\{([^{}]+)\\}")) {
        if (!texInside(m.range,r) && !texInside(r,m.range)) continue;
        NSString *p=[s substringWithRange:[m rangeAtIndex:1]];
        if (!p.pathExtension.length) p=[p stringByAppendingPathExtension:@"tex"];
        if (!self.files[p] || !isMain(p) || [p isEqual:self.active]) continue;
        return [self texEdit:m.range text:decodeText(self.files[p]) name:[@"Inline " stringByAppendingString:p]];
    }
    return NO;
}
- (void)texSourceCommand:(NSMenuItem *)sender {
    NSInteger mode=sender.tag;
    NSString *s=[self.source.string copy];
    NSRange r=self.source.selectedRange;
    if (mode==0) BLTextPrompt(self.window,@"Wrap in environment",@"Keeps the selected source, indentation and comments.",@"align*",^(NSString *v){ [self wrapSource:texTrim(v) range:r]; });
    if (mode==1) {
        for (NSArray *pair in texPairs(s)) if (texInside(NSUnionRange([pair[0] range],[pair[1] range]),r)) {
            NSString *old=[s substringWithRange:[pair[0] rangeAtIndex:2]];
            NSString *info=[NSString stringWithFormat:@"Rename both %@ and %@ on lines %lu and %lu.",[s substringWithRange:[pair[0] range]],[s substringWithRange:[pair[1] range]],lineNumber(s,[pair[0] range].location),lineNumber(s,[pair[1] range].location)];
            BLTextPrompt(self.window,@"Rename environment",info,old,^(NSString *v){ [self renamePair:pair name:texTrim(v)]; });
            return;
        }
        [self showError:@"Place the caret inside a matched environment."];
    }
    if (mode==2) BLTextPrompt(self.window,@"Extract selection",@"Choose a new project-relative path.",@"section.tex",^(NSString *v){
        BLChoice(self.window,@"Create included file",@"Replace the selection with an input command or keep its original text?",@"Replace",@"Keep text",^(BOOL change){
            if (![self extractBlock:r file:texTrim(v) replace:change]) [self showError:@"Choose a unique .tex path and select a passage first."];
        });
    });
    if (mode==3 && ![self inlineInclude:r]) [self showError:@"Place the caret on a local input or include command."];
    if (mode==4) self.source.selectedRange=texExpand(s,r);
    if (mode==5) {
        NSString *v=[NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
        if (v) [self texEdit:r text:texEscapeProse(v) name:@"Paste TeX prose"];
    }
    if (mode==6) {
        NSTextCheckingResult *m=texMatches(s,@"\\\\documentclass\\s*(?:\\[([^\\]]*)\\])?\\s*\\{([^{}]+)\\}").firstObject;
        if (!m) { [self showError:@"Open the file containing the document class."]; return; }
        NSRange span=[m rangeAtIndex:1]; BOOL add=span.location==NSNotFound;
        if (add) span=NSMakeRange([m rangeAtIndex:2].location-1,0);
        BLTextPrompt(self.window,@"Document class options",[NSString stringWithFormat:@"Class  ·  %@     Separate options with commas.",[s substringWithRange:[m rangeAtIndex:2]]],add ? @"" : [s substringWithRange:span],^(NSString *v){
            if ([v containsString:@"]"]) { [self showError:@"Enter options without brackets."]; return; }
            [self texEdit:span text:add ? [NSString stringWithFormat:@"[%@]",v] : v name:@"Class options"];
        });
    }
    if (mode==7) [self previewArray];
    if (mode==8 || mode==9) [self showCommandReport:mode==8];
    if (mode==10 || mode==11) [self moveSection:sender.representedObject ? [sender.representedObject rangeValue] : r by:mode==10 ? -1 : 1];
}


- (NSString *)alignedMatrix {
    NSString *s=self.source.string;
    for (NSArray *pair in texPairs(s)) {
        NSTextCheckingResult *a=pair[0],*b=pair[1];
        if (!texInside(NSUnionRange(a.range,b.range),self.source.selectedRange)) continue;
        NSString *name=[s substringWithRange:[a rangeAtIndex:2]];
        if (![@[@"array",@"tabular",@"matrix",@"pmatrix",@"bmatrix",@"align",@"align*"] containsObject:name]) continue;
        NSString *inner=[s substringWithRange:NSMakeRange(NSMaxRange(a.range),b.range.location-NSMaxRange(a.range))];
        if ([@[@"array",@"tabular"] containsObject:name]) inner=[pattern(@"\\A\\s*(?:\\[[^]]*\\])?\\{[^}]*\\}") stringByReplacingMatchesInString:inner options:0 range:NSMakeRange(0,inner.length) withTemplate:@""];
        NSMutableArray *rows=[NSMutableArray array],*widths=[NSMutableArray array];
        for (NSString *raw in [inner componentsSeparatedByString:@"\\\\"]) {
            NSMutableArray *cells=[NSMutableArray array];
            for (NSString *v in [[raw stringByReplacingOccurrencesOfString:@"\\&" withString:@"﹠"] componentsSeparatedByString:@"&"]) {
                NSString *cell=[texTrim(v) stringByReplacingOccurrencesOfString:@"﹠" withString:@"&"];
                NSUInteger j=cells.count;
                if (j==widths.count) [widths addObject:@0];
                widths[j]=@(MAX([widths[j] unsignedIntegerValue],MIN(cell.length,120)));
                [cells addObject:cell];
            }
            [rows addObject:cells];
        }
        NSMutableString *out=[NSMutableString string];
        for (NSArray *cells in rows) {
            for (NSUInteger j=0;j<cells.count;j++) {
                NSString *v=cells[j];
                [out appendString:[v stringByPaddingToLength:MAX(v.length,[widths[j] unsignedIntegerValue])+3 withString:@" " startingAtIndex:0]];
            }
            [out appendString:@"\n"];
        }
        return out;
    }
    return nil;
}
- (void)previewArray {
    if (!self.alignedMatrix) { [self showError:@"Place the caret in an array, tabular, matrix or align environment."]; return; }
    if (!self.gridPreview) {
        self.gridPreview=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,480,245) styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskResizable|NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
        self.gridPreview.title=@"Aligned source"; self.gridPreview.releasedWhenClosed=NO;
        NSScrollView *scroll=[NSTextView scrollableTextView]; scroll.hasHorizontalScroller=YES;
        self.gridText=scroll.documentView; self.gridText.editable=NO;
        self.gridText.horizontallyResizable=YES; self.gridText.textContainer.widthTracksTextView=NO;
        self.gridText.textContainer.containerSize=NSMakeSize(100000,CGFLOAT_MAX);
        self.gridText.font=[NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightRegular];
        self.gridText.textContainerInset=NSMakeSize(16,16);
        self.gridPreview.contentView=scroll; [self.gridPreview center];
    }
    self.gridText.string=self.alignedMatrix;
    [self.window addChildWindow:self.gridPreview ordered:NSWindowAbove]; [self.gridPreview orderFront:nil]; [self focusSource];
}
- (void)goTexRows:(NSArray *)rows title:(NSString *)title hint:(NSString *)hint {
    if (!rows.count) { BLMessage(self.window,title,@"No matching locations in this project."); return; }
    BLReviewRows(self.window,title,hint,rows,@"Show source",NO,^(NSIndexSet *choice){
        NSArray *hit=rows[choice.firstIndex]; if (hit.count<4 || !self.files[hit[2]]) return;
        [self openPath:hit[2]]; [self focusSource];
        NSRange r=[hit[3] rangeValue];
        if (NSMaxRange(r)<=self.source.string.length) { self.source.selectedRange=r; [self.source scrollRangeToVisible:r]; }
    });
}
#import "texclass.inc"
- (NSArray *)commandRecords:(NSString *)wanted {
    NSMutableDictionary *known=[NSMutableDictionary dictionary]; NSMutableArray *rows=[NSMutableArray array];
    for (NSString *path in self.sourceOrder) if (isSource(path)) {
        NSString *s=decodeText(self.files[path]);
        for (NSTextCheckingResult *hit in texMatches(s,@"\\\\(?:newcommand|providecommand|renewcommand|DeclareRobustCommand|def)\\*?\\s*\\{?\\\\([a-zA-Z@]+)\\}?\\s*(?:\\[(\\d+)\\])?(?:\\[([^\\]]*)\\])?((?:#\\d)*)")) {
            NSString *name=[s substringWithRange:[hit rangeAtIndex:1]];
            NSUInteger count=[hit rangeAtIndex:2].length ? [[s substringWithRange:[hit rangeAtIndex:2]] integerValue] : [hit rangeAtIndex:4].length/2;
            NSString *opt=[hit rangeAtIndex:3].location==NSNotFound ? @"" : [@" · default " stringByAppendingString:[s substringWithRange:[hit rangeAtIndex:3]]];
            known[name]=[NSString stringWithFormat:@"%@ · %lu arguments%@ · %@",[path.pathExtension isEqual:@"sty"] ? @"Package" : @"Project",count,opt,path];
        }
    }
    NSDictionary *standard=@{@"section":@"LaTeX",@"begin":@"LaTeX",@"end":@"LaTeX",@"documentclass":@"LaTeX",@"usepackage":@"LaTeX",@"textbf":@"LaTeX",@"item":@"LaTeX",@"label":@"LaTeX",@"ref":@"LaTeX",@"includegraphics":@"graphicx",@"href":@"hyperref",@"url":@"url or hyperref",@"toprule":@"booktabs",@"midrule":@"booktabs",@"bottomrule":@"booktabs",@"SI":@"siunitx",@"mathbb":@"amsfonts",@"eqref":@"amsmath",@"cref":@"cleveref",@"autocite":@"biblatex",@"cite":@"LaTeX",@"newcommand":@"LaTeX",@"emph":@"LaTeX",@"frac":@"LaTeX"};
    for (NSString *path in self.sourceOrder) if (isSource(path)) {
        NSString *s=decodeText(self.files[path]);
        for (NSTextCheckingResult *hit in texMatches(s,@"\\\\([A-Za-z@]+)")) {
            NSString *name=[s substringWithRange:[hit rangeAtIndex:1]];
            if (wanted && ![name isEqual:wanted]) continue;
            NSString *package=self.renderedRevision==self.revision ? self.successfulRecord[@"commands"][name] : nil;
            NSString *origin=known[name] ?: package ?: standard[name] ?: @"Unclassified";
            [rows addObject:@[[@"\\" stringByAppendingString:name],[NSString stringWithFormat:@"%@ · %@, line %lu",origin,path,lineNumber(s,hit.range.location)],path,[NSValue valueWithRange:hit.range]]];
            if (rows.count>=5000) return rows;
        }
    }
    return rows;
}
- (void)showCommandReport:(BOOL)single {
    NSString *word=nil;
    if (single) {
        for (NSTextCheckingResult *m in texMatches(self.source.string,@"\\\\([A-Za-z@]+)"))
            if (texInside(m.range,self.source.selectedRange)) { word=[self.source.string substringWithRange:[m rangeAtIndex:1]]; break; }
        if (!word) { [self showError:@"Place the caret on a command."]; return; }
    }
    [self goTexRows:[self commandRecords:word] title:word ? [@"Uses of \\" stringByAppendingString:word] : @"Command index"
           hint:@"Literal source commands, up to 5,000 locations. Package attribution is a guide."];
}
- (NSMenu *)structuralCommands {
    NSMenu *m=actions(@"Structure & input");
    for (NSString *title in @[@"Wrap in environment…",@"Rename environment…",@"Extract selection…",@"Inline include",@"Expand syntax selection",@"Paste as TeX prose",@"Document class options…",@"Live column preview",@"Macro and uses…",@"Command index…",@"Move section up",@"Move section down"]) {
        NSMenuItem *i=item(m,title,nil,self,@selector(texSourceCommand:)); i.tag=m.numberOfItems-1;
        i.enabled=self.source.editable || i.tag==4 || (i.tag>=7 && i.tag<=9);
        if (i.tag==6) { i.title=@"Document class options"; i.action=NULL; i.submenu=self.classSettings; }
    }
    NSMenu *enc=childMenu(m,@"Source encoding",nil);
    for (NSNumber *v in @[@(NSUTF8StringEncoding),@(NSISOLatin1StringEncoding),@(NSWindowsCP1252StringEncoding),@(NSMacOSRomanStringEncoding)]) {
        NSMenuItem *i=item(enc,[NSString localizedNameOfStringEncoding:v.unsignedIntegerValue],nil,self,@selector(chooseSourceEncoding:));
        i.tag=v.integerValue; i.enabled=self.source.editable; i.state=self.sourceEncoding==v.unsignedIntegerValue;
    }
    return m;
}
- (NSArray *)encodingLosses:(NSStringEncoding)enc {
    NSMutableArray *fail=[NSMutableArray array]; NSString *s=self.source.string;
    [s enumerateSubstringsInRange:NSMakeRange(0,s.length) options:NSStringEnumerationByComposedCharacterSequences usingBlock:^(NSString *value,NSRange r,NSRange enclosing,BOOL *stop){
        (void)enclosing;
        if (![value canBeConvertedToEncoding:enc]) [fail addObject:@[value,[NSString stringWithFormat:@"Line %lu",lineNumber(s,r.location)],self.active,[NSValue valueWithRange:r]]];
        if (fail.count==100) *stop=YES;
    }];
    return fail;
}
- (void)chooseSourceEncoding:(NSMenuItem *)sender {
    NSStringEncoding enc=sender.tag;
    if (!self.source.editable || self.readOnly) return;
    NSData *bytes=self.files[self.active];
    NSString *read=[[NSString alloc] initWithData:bytes encoding:enc];
    NSString *sample=read.length>160 ? [read substringToIndex:160] : read;
    BLChoice(self.window,sender.title,read ? [NSString stringWithFormat:@"Read the existing bytes as this encoding?\n\n%@",sample] : @"The existing bytes cannot be decoded in this encoding. Convert the current text instead.",@"Reinterpret",@"Convert text",^(BOOL reopen){
        if (reopen && !read) { [self showError:@"This encoding cannot read all the bytes in the current file."]; return; }
        if (!reopen) {
            NSArray *losses=[self encodingLosses:enc];
            if (losses.count) { [self goTexRows:losses title:@"Characters unavailable in this encoding" hint:@"No bytes changed. Showing the first 100."]; return; }
            self.files[self.active]=[self.source.string dataUsingEncoding:enc];
        }
        NSMutableDictionary *map=[self.settingsData[@"encodings"] mutableCopy] ?: [NSMutableDictionary dictionary];
        map[self.active]=@(enc); self.settingsData[@"encodings"]=map;
        self.sourceEncoding=enc; self.encodingPrefix=nil;
        if (reopen) { self.loaded=NO; self.source.string=read; self.loaded=YES; }
        [self.sourceUndo removeAllActions]; [self refreshSource]; [self projectChanged];
    });
}

