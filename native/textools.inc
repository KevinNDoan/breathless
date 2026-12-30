static NSArray *validatedTimings(id raw) {
    if ([raw isKindOfClass:NSArray.class]) {
        NSMutableArray *times=[NSMutableArray array];
        for (id sample in raw) {
            if (times.count==12) break;
            if (![sample isKindOfClass:NSDictionary.class] || ![sample[@"when"] isKindOfClass:NSString.class] ||
                ![sample[@"total"] isKindOfClass:NSNumber.class] || ![sample[@"tools"] isKindOfClass:NSDictionary.class]) continue;
            BOOL valid=YES;
            for (id tool in sample[@"tools"]) if (![sample[@"tools"][tool] isKindOfClass:NSNumber.class]) valid=NO;
            if (valid) [times addObject:sample];
        }
        return times;
    }
    return @[];
}
// Source tools work on decoded project files. Folding changes the glyphs only,
// so save, find, copy, undo and SyncTeX all use the original character offsets.
- (NSString *)scholarJSON { return self.settingsData[@"scholar"]; }
- (void)setScholarJSON:(NSString *)text {
    if (text.length) self.settingsData[@"scholar"]=text.copy;
    else [self.settingsData removeObjectForKey:@"scholar"];
}
- (void)loadSettings:(id)raw {
    NSDictionary *s=[raw isKindOfClass:NSDictionary.class] ? raw : @{};
    self.settingsData=[NSMutableDictionary dictionary]; self.profileList=[NSMutableDictionary dictionary];
    self.pausedAuto=NO; self.revisionBefore=self.revisionAfter=nil; self.editingSnippet=nil;
    if ([s[@"scholar"] isKindOfClass:NSString.class]) self.scholarJSON=s[@"scholar"];
    if ([s[@"limits"] isKindOfClass:NSDictionary.class]) {
        NSMutableDictionary *limits=[NSMutableDictionary dictionary];
        for (NSString *key in @[@"seconds",@"memory",@"output"])
            if ([s[@"limits"][key] isKindOfClass:NSNumber.class]) limits[key]=s[@"limits"][key];
        self.settingsData[@"limits"]=limits;
    }
    if ([s[@"times"] isKindOfClass:NSArray.class]) self.settingsData[@"times"]=validatedTimings(s[@"times"]);
    if ([s[@"encodings"] isKindOfClass:NSDictionary.class]) {
        NSMutableDictionary *enc=[NSMutableDictionary dictionary];
        for (NSString *file in s[@"encodings"]) if ([@[@(NSUTF8StringEncoding),@(NSISOLatin1StringEncoding),@(NSMacOSRomanStringEncoding),@(NSWindowsCP1252StringEncoding)] containsObject:s[@"encodings"][file]]) enc[file]=s[@"encodings"][file];
        self.settingsData[@"encodings"]=enc;
    }
    if ([s[@"delay"] isKindOfClass:NSNumber.class] && [s[@"delay"] doubleValue]>=.2 && [s[@"delay"] doubleValue]<=60) self.settingsData[@"delay"]=s[@"delay"];
    if ([s[@"indent"] isKindOfClass:NSNumber.class] && [s[@"indent"] unsignedIntegerValue]<=8) self.settingsData[@"indent"]=s[@"indent"];
    if ([s[@"dictionary"] isKindOfClass:NSString.class]) self.settingsData[@"dictionary"]=s[@"dictionary"];
    if ([s[@"unchecked"] isKindOfClass:NSArray.class]) {
        NSMutableOrderedSet *paths=[NSMutableOrderedSet orderedSet];
        for (id path in s[@"unchecked"]) if ([path isKindOfClass:NSString.class] && self.files[path] && isMain(path)) [paths addObject:path];
        if (paths.count) self.settingsData[@"unchecked"]=[paths.array mutableCopy];
    }
    for (NSString *key in @[@"profiles",@"snippets"]) {
        if (![s[key] isKindOfClass:NSDictionary.class]) continue;
        NSMutableDictionary *valid=[NSMutableDictionary dictionary];
        for (NSString *name in s[key]) {
            id v=s[key][name];
            if ([key isEqual:@"profiles"]) {
                if (![v isKindOfClass:NSDictionary.class] || ![v[@"main"] isKindOfClass:NSString.class] ||
                    ![[BLTeXCompiler engines] containsObject:v[@"engine"] ?: @""]) continue;
            } else if (![v isKindOfClass:NSString.class]) continue;
            valid[name]=v;
        }
        if (valid.count) self.settingsData[key]=valid;
        if ([key isEqual:@"profiles"]) self.profileList=valid;
    }
}
- (void)updateRegions {
    NSString *s=self.source.string;
    self.regions=[NSMutableDictionary dictionary]; self.closedRegions=[NSMutableIndexSet indexSet];
    NSMutableArray *stack=[NSMutableArray array],*sections=[NSMutableArray array];
    NSArray *hierarchy=@[@"part",@"chapter",@"section",@"subsection",@"subsubsection",@"paragraph"];
    NSRegularExpression *rx=pattern(@"\\\\(?:(begin|end)\\{([^}]+)\\}|(part|chapter|section|subsection|subsubsection|paragraph)\\*?[\\[{])");
    void (^close)(NSDictionary *,NSUInteger)=^(NSDictionary *node,NSUInteger end){
        NSRange line=[node[@"line"] rangeValue];
        if (end<=NSMaxRange(line)) return;
        self.regions[@(line.location)]=@{@"range":[NSValue valueWithRange:NSMakeRange(NSMaxRange(line),end-NSMaxRange(line))],
            @"level":node[@"level"],@"name":node[@"name"]};
    };
    for (NSTextCheckingResult *m in [rx matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
        if (commentedAt(s,m.range.location)) continue;
        NSRange line=[s lineRangeForRange:m.range];
        if ([m rangeAtIndex:3].location!=NSNotFound) {
            NSString *name=[s substringWithRange:[m rangeAtIndex:3]];
            NSUInteger depth=[hierarchy indexOfObject:name];
            while (sections.count && [sections.lastObject[@"depth"] unsignedIntegerValue]>=depth) {
                close(sections.lastObject,line.location); [sections removeLastObject];
            }
            [sections addObject:@{@"name":name,@"level":@(sections.count+1),@"depth":@(depth),@"line":[NSValue valueWithRange:line]}];
        } else {
            NSString *name=[s substringWithRange:[m rangeAtIndex:2]];
            if ([[s substringWithRange:[m rangeAtIndex:1]] isEqual:@"begin"]) {
                [stack addObject:@{@"name":name,@"level":@(stack.count+1),@"line":[NSValue valueWithRange:line]}];
            } else if ([stack.lastObject[@"name"] isEqual:name]) {
                close(stack.lastObject,line.location); [stack removeLastObject];
                if ([name isEqual:@"document"]) {
                    for (NSDictionary *n in sections) close(n,line.location);
                    [sections removeAllObjects];
                }
            }
        }
    }
    for (NSDictionary *n in sections) close(n,s.length);
    [self applyRegions];
}
- (void)applyRegions {
    NSMutableIndexSet *hide=[NSMutableIndexSet indexSet];
    [self.closedRegions enumerateIndexesUsingBlock:^(NSUInteger k,BOOL *stop){
        (void)stop; [hide addIndexesInRange:[self.regions[@(k)][@"range"] rangeValue]];
    }];
    if (!hide.count && !self.hiddenCharacters.count) return;
    self.hiddenCharacters=hide;
    [self.source.layoutManager invalidateGlyphsForCharacterRange:NSMakeRange(0,self.source.string.length) changeInLength:0 actualCharacterRange:NULL];
    self.source.needsDisplay=YES;
}
- (void)expandEverything { [self.closedRegions removeAllIndexes]; [self applyRegions]; }
- (void)toggleRegion:(NSUInteger)start {
    if ([self.closedRegions containsIndex:start]) [self.closedRegions removeIndex:start];
    else if (self.regions[@(start)]) [self.closedRegions addIndex:start];
    [self applyRegions];
}
- (void)foldLevel:(NSInteger)level {
    if (level<=0) [self.closedRegions removeAllIndexes];
    if (level>=0) for (NSNumber *key in self.regions)
        if (!level || [self.regions[key][@"level"] integerValue]==level) [self.closedRegions addIndex:key.unsignedIntegerValue];
    [self applyRegions];
}
- (NSUInteger)layoutManager:(NSLayoutManager *)lm shouldGenerateGlyphs:(const CGGlyph *)glyphs
        properties:(const NSGlyphProperty *)props characterIndexes:(const NSUInteger *)indices font:(NSFont *)font forGlyphRange:(NSRange)r {
    if (!r.length || !self.hiddenCharacters.count || ![self.hiddenCharacters intersectsIndexesInRange:NSMakeRange(indices[0],indices[r.length-1]+1-indices[0])]) return 0;
    NSGlyphProperty *copy=malloc(sizeof(*props)*r.length);
    if (!copy) return 0;
    for (NSUInteger i=0;i<r.length;i++) copy[i]=[self.hiddenCharacters containsIndex:indices[i]] ? NSGlyphPropertyNull : props[i];
    [lm setGlyphs:glyphs properties:copy characterIndexes:indices font:font forGlyphRange:r]; free(copy);
    return r.length;
}
- (BOOL)layoutManager:(NSLayoutManager *)lm shouldSetLineFragmentRect:(inout NSRect *)rect lineFragmentUsedRect:(inout NSRect *)used
        baselineOffset:(inout CGFloat *)baseline inTextContainer:(NSTextContainer *)container forGlyphRange:(NSRange)range {
    (void)container;
    if (!range.length || !self.hiddenCharacters.count || ![self.hiddenCharacters containsIndex:[lm characterIndexForGlyphAtIndex:range.location]]) return NO;
    rect->size.height=used->size.height=.01; *baseline=0; return YES;
}
- (void)showDelimiters {
    NSString *s=self.source.string; NSLayoutManager *lm=self.source.layoutManager;
    for (NSValue *v in self.matchingRanges) if (NSMaxRange(v.rangeValue)<=s.length)
        [lm removeTemporaryAttribute:NSUnderlineStyleAttributeName forCharacterRange:v.rangeValue];
    self.matchingRanges=nil;
    NSUInteger p=self.source.selectedRange.location;
    if (!s.length || p>s.length || self.source.selectedRange.length) return;
    NSRange line=[s lineRangeForRange:NSMakeRange(p,0)];
    for (NSNumber *k in self.regions) {
        NSRange inside=[self.regions[k][@"range"] rangeValue];
        if (NSMaxRange(inside)>=s.length || (line.location!=k.unsignedIntegerValue && line.location!=NSMaxRange(inside))) continue;
        NSString *name=self.regions[k][@"name"];
        NSRange a=[s rangeOfString:[NSString stringWithFormat:@"\\begin{%@}",name] options:0 range:[s lineRangeForRange:NSMakeRange(k.unsignedIntegerValue,0)]];
        NSRange b=[s rangeOfString:[NSString stringWithFormat:@"\\end{%@}",name] options:0 range:[s lineRangeForRange:NSMakeRange(NSMaxRange(inside),0)]];
        if (a.location!=NSNotFound && b.location!=NSNotFound && ((p>=a.location && p<=NSMaxRange(a)) || (p>=b.location && p<=NSMaxRange(b)))) {
            self.matchingRanges=@[[NSValue valueWithRange:a],[NSValue valueWithRange:b]]; break;
        }
    }
    NSString *pairs=@"{}[]()";
    for (NSInteger off=0;off<=1 && !self.matchingRanges;off++) {
        if (p<(NSUInteger)off || p-off>=s.length) continue;
        NSInteger i=p-off;
        NSUInteger k=[pairs rangeOfString:[s substringWithRange:NSMakeRange(i,1)]].location;
        if (k==NSNotFound || (i && [s characterAtIndex:i-1]=='\\')) continue;
        NSInteger step=k%2 ? -1 : 1, depth=1;
        for (NSInteger j=i+step;j>=0 && j<(NSInteger)s.length && labs(j-i)<25000;j+=step) {
            if (j && [s characterAtIndex:j-1]=='\\') continue;
            unichar c=[s characterAtIndex:j];
            if (c==[pairs characterAtIndex:k]) depth++;
            if (c==[pairs characterAtIndex:k^1] && --depth==0) {
                self.matchingRanges=@[[NSValue valueWithRange:NSMakeRange(i,1)],[NSValue valueWithRange:NSMakeRange(j,1)]]; break;
            }
        }
    }
    for (NSValue *v in self.matchingRanges) [lm addTemporaryAttribute:NSUnderlineStyleAttributeName value:@(NSUnderlineStyleThick) forCharacterRange:v.rangeValue];
}
- (NSString *)indentString {
    NSUInteger n=[self.settingsData[@"indent"] ?: @2 unsignedIntegerValue];
    return n ? [@"" stringByPaddingToLength:n withString:@" " startingAtIndex:0] : @"\t";
}
- (void)indentProject:(NSMenuItem *)sender {
    if (sender.tag<0) {
        NSString *s=self.source.string;
        NSRange r=[s lineRangeForRange:self.source.selectedRange];
        NSMutableString *result=[NSMutableString string]; __block NSInteger depth=0;
        [s enumerateSubstringsInRange:NSMakeRange(0,NSMaxRange(r)) options:NSStringEnumerationByLines|NSStringEnumerationSubstringNotRequired usingBlock:^(NSString *str,NSRange l,NSRange line,BOOL *stop){
            (void)str; (void)stop;
            NSString *v=[[s substringWithRange:l] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            if ([v hasPrefix:@"\\end{"]) depth=MAX(0,depth-1);
            if (line.location>=r.location) {
                if (v.length) for (NSInteger i=0;i<depth;i++) [result appendString:self.indentString];
                [result appendString:v]; [result appendString:[s substringWithRange:NSMakeRange(NSMaxRange(l),NSMaxRange(line)-NSMaxRange(l))]];
            }
            if ([v hasPrefix:@"\\begin{"] && ![v containsString:@"\\end{"]) depth=MIN(depth+1,40);
        }];
        [self.source insertText:result replacementRange:r]; return;
    }
    self.settingsData[@"indent"]=@(sender.tag); if (self.changed) self.changed();
}

- (void)structure:(NSString *)file trail:(NSMutableSet *)trail visited:(NSMutableOrderedSet *)visited rows:(NSMutableArray *)rows {
    BOOL loop=[trail containsObject:file], known=[visited containsObject:file], exists=self.files[file]!=nil;
    NSString *padding=[@"" stringByPaddingToLength:trail.count*3 withString:@" " startingAtIndex:0];
    [rows addObject:@[[padding stringByAppendingString:file],loop ? @"Circular reference" : !exists ? @"Missing input" : known ? @"Already included" : (trail.count ? trail.anyObject : @"Main file"),file]];
    if (known || !exists || trail.count>64 || rows.count>8000) return;
    [visited addObject:file]; [trail addObject:file];
    NSString *s=decodeText(self.files[file]) ?: @"";
    NSRegularExpression *rx=pattern(@"\\\\(?:input|include|subfile|includegraphics|addbibresource|bibliography)(?:\\[[^\\]]*\\])?\\s*\\{([^{}]+)\\}");
    for (NSTextCheckingResult *m in [rx matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
        if (commentedAt(s,m.range.location)) continue;
        for (NSString *token in [[s substringWithRange:[m rangeAtIndex:1]] componentsSeparatedByString:@","]) {
            NSString *path=[token stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            if (!path.length || [path containsString:@"\\"]) continue;
            NSString *child=nil;
            for (NSString *base in @[self.root.stringByDeletingLastPathComponent,file.stringByDeletingLastPathComponent,@""]) {
                NSString *relative=[[base stringByAppendingPathComponent:path] stringByStandardizingPath];
                for (NSString *ext in @[@"",@"tex",@"bib",@"pdf",@"png",@"jpg"]) {
                    NSString *test=ext.length ? [relative stringByAppendingPathExtension:ext] : relative;
                    if (self.files[test]) { child=test; break; }
                }
                if (child) break;
            }
            [self structure:child ?: path trail:trail visited:visited rows:rows];
        }
    }
    [trail removeObject:file];
}
- (NSArray *)projectStructure {
    NSMutableArray *rows=[NSMutableArray array];
    NSMutableOrderedSet *files=[NSMutableOrderedSet orderedSet];
    if (self.root) [self structure:self.root trail:[NSMutableSet set] visited:files rows:rows];
    for (NSString *path in sortedPaths(self.files)) if (![files containsObject:path]) [rows addObject:@[path,@"Outside the detected include tree",path]];
    return rows;
}
- (NSArray<NSString *> *)sourceOrder {
    NSMutableOrderedSet *files=[NSMutableOrderedSet orderedSet];
    for (NSArray *row in self.projectStructure) if (self.files[row[2]]) [files addObject:row[2]];
    return files.array;
}
- (void)includeReport:(id)sender {
    (void)sender; NSArray *rows=self.projectStructure;
    BLReviewRows(self.window,@"Project structure",@"Literal file references in source order. Macros can load other files at build time.",rows,@"Open",NO,^(NSIndexSet *indexes){
        NSString *name=rows[indexes.firstIndex][2];
        if (self.files[name]) [self openPath:name]; else [self showError:[@"The project has no file named " stringByAppendingString:name]];
    });
}
- (void)peek:(id)sender {
    (void)sender;
    NSDictionary *hit=[self definitionAt:self.source.selectedRange.location];
    if (!hit) { [self goToDefinition:nil]; return; }
    NSString *text=decodeText(self.files[hit[@"path"]]) ?: @"";
    NSRange r=[hit[@"range"] rangeValue];
    if (NSMaxRange(r)>text.length) return;
    NSUInteger start=[text lineRangeForRange:r].location;
    NSString *v=[text substringWithRange:NSMakeRange(start,MIN(700,text.length-start))];
    [self.referencePreview close];
    NSViewController *vc=[NSViewController new];
    CGFloat width=MIN(438,MAX(250,NSWidth(self.bounds)-56));
    vc.view=[[NSView alloc] initWithFrame:NSMakeRect(0,0,width,228)];
    NSTextField *file=[NSTextField labelWithString:[NSString stringWithFormat:@"%@  ·  Line %lu",hit[@"path"],lineNumber(text,start)]];
    file.frame=NSMakeRect(16,191,width-32,20); file.textColor=green(); file.lineBreakMode=NSLineBreakByTruncatingMiddle;
    [vc.view addSubview:file];
    NSTextField *sample=[NSTextField wrappingLabelWithString:v];
    sample.font=[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    sample.frame=NSMakeRect(16,56,width-32,129); sample.textColor=slate(); sample.lineBreakMode=NSLineBreakByWordWrapping;
    sample.toolTip=v; [vc.view addSubview:sample];
    NSButton *jump=BLActionButton(@"Go to definition",self,@selector(followPeek:),YES);
    jump.frame=NSMakeRect(width-153,13,137,31); jump.keyEquivalent=@"\r"; [vc.view addSubview:jump];
    NSPopover *popover=[NSPopover new]; popover.contentViewController=vc;
    popover.appearance=[NSAppearance appearanceNamed:NSAppearanceNameAqua]; popover.animates=BLMotionEnabled();
    popover.behavior=NSPopoverBehaviorTransient;
    NSRect anchor=[self.source firstRectForCharacterRange:NSMakeRange(self.source.selectedRange.location,0) actualRange:NULL];
    anchor=[self.source convertRect:[self.window convertRectFromScreen:anchor] fromView:nil];
    anchor.size.width=MAX(anchor.size.width,2);
    if (!NSIntersectsRect(anchor,self.source.visibleRect)) anchor=NSMakeRect(NSMidX(self.source.visibleRect),NSMidY(self.source.visibleRect),1,1);
    self.referencePreview=popover;
    [popover showRelativeToRect:anchor ofView:self.source preferredEdge:NSRectEdgeMaxY];
}
- (void)followPeek:(id)sender {
    [self.referencePreview close];
    [self goToDefinition:sender];
}
- (void)chooseSymbol:(id)sender {
    (void)sender;
    NSArray *symbols=@[@"α alpha",@"β beta",@"γ gamma",@"δ delta",@"ε epsilon",@"θ theta",@"λ lambda",@"π pi",@"ρ rho",@"σ sigma",@"τ tau",@"φ phi",@"ω omega",@"Γ Gamma",@"Δ Delta",@"Σ Sigma",@"Ω Omega",@"∞ infty",@"± pm",@"× times",@"∑ sum",@"∏ prod",@"∫ int",@"∂ partial",@"∇ nabla",@"∀ forall",@"∃ exists",@"∈ in",@"≠ neq",@"≤ leq",@"≥ geq",@"≈ approx",@"⊂ subset",@"∩ cap",@"∪ cup",@"→ rightarrow",@"⇒ Rightarrow",@"⇔ Leftrightarrow",@"… ldots",@"∅ varnothing amssymb",@"∴ therefore amssymb",@"⊠ boxtimes amssymb",@"ℝ mathbb{R} amsfonts",@"ℂ mathbb{C} amsfonts",@"ℕ mathbb{N} amsfonts",@"ℤ mathbb{Z} amsfonts",@"∬ iint amsmath",@"∭ iiint amsmath"];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *v in symbols) {
        NSArray *parts=[v componentsSeparatedByString:@" "]; NSString *cmd=[@"\\" stringByAppendingString:parts[1]];
        [rows addObject:@[[NSString stringWithFormat:@"%@      %@",parts[0],cmd],parts.count==3 ? [@"Requires " stringByAppendingString:parts[2]] : @"Standard LaTeX",cmd]];
    }
    BLReviewRows(self.window,@"Math symbols",@"Inserts a command at the cursor. Use it in math mode.",rows,@"Insert",NO,^(NSIndexSet *indexes){
        [self.source insertText:[rows[indexes.firstIndex][2] stringByAppendingString:@" "] replacementRange:self.source.selectedRange];
    });
}
- (NSDictionary *)templates {
    NSMutableDictionary *t=[@{@"Figure":@"\\begin{figure}[htbp]\n  \\centering\n  \\includegraphics[width=\\linewidth]{‹file›}\n  \\caption{‹caption›}\n  \\label{fig:‹label›}\n\\end{figure}",
        @"Table":@"\\begin{table}\n  \\caption{‹caption›}\n  \\begin{tabular}{‹ll›}\n    ‹A› & ‹B› \\\\\n  \\end{tabular}\n\\end{table}",
        @"Proof":@"\\begin{proof}\n  ‹argument›\n\\end{proof}"} mutableCopy];
    if (self.settingsData[@"snippets"]) [t addEntriesFromDictionary:self.settingsData[@"snippets"]];
    return t;
}
- (void)customSnippet:(id)sender {
    (void)sender;
    NSString *value=[self.source.string substringWithRange:self.source.selectedRange];
    BLTextPrompt(self.window,@"Save selected text as a snippet",@"Wrap each field in ‹ › to jump to it using Tab. An existing name replaces that snippet.",@"",^(NSString *name){
        if (!name.length || !value.length) return;
        if (!self.settingsData[@"snippets"]) self.settingsData[@"snippets"]=[NSMutableDictionary dictionary];
        self.settingsData[@"snippets"][name]=value;
        if (self.changed) self.changed();
    });
}
- (void)insertTemplate:(NSMenuItem *)sender {
    NSString *body=self.templates[sender.title]; if (!body.length) return;
    NSRange r=self.source.selectedRange;
    [self.source insertText:body replacementRange:r];
    self.editingSnippet=body; self.snippetEnd=r.location+body.length;
    self.source.selectedRange=NSMakeRange(r.location,0); [self expandMarker:NO];
}
- (BOOL)expandMarker:(BOOL)previous {
    if (!self.editingSnippet) return NO;
    NSString *s=self.source.string; NSRange current=self.source.selectedRange;
    NSRange search=previous ? NSMakeRange(0,current.location) : NSMakeRange(NSMaxRange(current),s.length-NSMaxRange(current));
    NSArray *hits=[pattern(@"‹[^‹›\\n]+›") matchesInString:s options:0 range:search];
    if (!hits.count) { self.editingSnippet=nil; return NO; }
    NSRange r=[previous ? hits.lastObject : hits.firstObject range];
    self.source.selectedRange=r; [self.source scrollRangeToVisible:r]; return YES;
}
- (NSArray *)keyChanges:(NSString *)old newKey:(NSString *)replacement {
    if (!old.length || !replacement.length || [old isEqual:replacement]) return @[];
    NSRegularExpression *rx=pattern(@"(?:\\\\(?:label|(?:[A-Za-z]*ref|[A-Za-z]*cite[A-Za-z]*))\\*?(?:\\[[^\\]]*\\])*\\s*\\{([^{}]+)\\}|^\\s*@\\w+\\s*[{(]\\s*([^\\s,]+)\\s*,)");
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *path in sortedPaths(self.files)) {
        if (!isSource(path) && ![path.pathExtension.lowercaseString isEqual:@"bib"]) continue;
        NSString *s=decodeText(self.files[path]); if (!s) continue;
        for (NSTextCheckingResult *m in [rx matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
            if (commentedAt(s,m.range.location)) continue;
            NSRange r=[m rangeAtIndex:1]; if (r.location==NSNotFound) r=[m rangeAtIndex:2];
            for (NSTextCheckingResult *part in [pattern(@"[^,\\s]+") matchesInString:s options:0 range:r]) {
                NSString *key=[s substringWithRange:part.range];
                if ([key isEqual:replacement]) return nil;
                if ([key isEqual:old]) [rows addObject:@[[NSString stringWithFormat:@"%@  ·  Line %lu",path,lineNumber(s,part.range.location)],
                    [s substringWithRange:m.range],path,[NSValue valueWithRange:part.range]]];
            }
        }
    }
    return rows;
}
- (void)swapFiles:(BLFiles *)updates {
    NSString *current=self.active;
    [self.files addEntriesFromDictionary:updates];
    for (NSString *path in updates) [self.fileUndo removeObjectForKey:path];
    if (updates[current]) { self.active=nil; [self openPath:current]; }
    [self projectChanged];
}
- (void)rollbackRename:(id)sender {
    (void)sender;
    for (NSString *path in self.revisionAfter) if (![self.files[path] isEqual:self.revisionAfter[path]]) {
        [self showError:@"A renamed file has new edits. Undo those edits before rolling back the rename."]; return;
    }
    if (self.revisionBefore) [self swapFiles:self.revisionBefore];
    self.revisionAfter=self.revisionBefore=nil;
}
- (void)renameKey:(id)sender {
    (void)sender; NSString *initial=[self.source.string substringWithRange:self.source.selectedRange];
    BLTextPrompt(self.window,@"Rename a reference",@"Enter the exact label or citation key to update.",initial,^(NSString *old){
        BLTextPrompt(self.window,@"New key",@"Checks labels, references, citation commands and bibliography records.",old,^(NSString *value){
            NSArray *rows=[self keyChanges:old newKey:value];
            if (!rows.count || [value rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@" \t\n,{}\\%"]].location!=NSNotFound) {
                [self showError:rows ? @"No changes found or invalid key." : @"This key is already used in the project."]; return;
            }
            NSUInteger revision=self.revision;
            BLReviewRows(self.window,@"Review rename",[NSString stringWithFormat:@"%@  →  %@",old,value],rows,@"Rename",YES,^(NSIndexSet *picked){
                if (self.revision!=revision || self.readOnly) return;
                NSMutableDictionary *before=[NSMutableDictionary dictionary], *after=[NSMutableDictionary dictionary],*texts=[NSMutableDictionary dictionary];
                [picked enumerateIndexesWithOptions:NSEnumerationReverse usingBlock:^(NSUInteger i,BOOL *stop){
                    (void)stop; NSString *file=rows[i][2]; before[file]=self.files[file];
                    if (!texts[file]) texts[file]=[decodeText(before[file]) mutableCopy];
                    [texts[file] replaceCharactersInRange:[rows[i][3] rangeValue] withString:value];
                }];
                for (NSString *file in before) {
                    NSData *prefix=nil; NSStringEncoding encoding=0; decodeSource(before[file],&encoding,&prefix);
                    NSMutableData *data=prefix.mutableCopy ?: [NSMutableData data];
                    NSData *bytes=[texts[file] dataUsingEncoding:encoding];
                    if (!bytes) { [self showError:@"The new key cannot be stored in one of the source encodings."]; return; }
                    [data appendData:bytes]; after[file]=data;
                }
                self.revisionBefore=before; self.revisionAfter=after; [self swapFiles:after];
            });
        });
    });
}

- (void)chooseDictionary:(id)sender {
    (void)sender;
    BLTextPrompt(self.window,@"Project dictionary",@"Separate words and command names with spaces.",self.settingsData[@"dictionary"] ?: @"",^(NSString *words){
        self.settingsData[@"dictionary"]=words;
        [self syncDictionary]; if (self.changed) self.changed();
    });
}
- (void)syncDictionary {
    NSArray *words=[(self.settingsData[@"dictionary"] ?: @"") componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    [NSSpellChecker.sharedSpellChecker setIgnoredWords:words inSpellDocumentWithTag:self.source.spellCheckerDocumentTag];
}
- (void)checkProse:(id)sender {
    (void)sender;
    NSMutableString *s=self.source.string.mutableCopy;
    NSRegularExpression *rx=pattern(@"(?s)\\\\begin\\{(equation|align|gather|math|displaymath|verbatim)\\*?\\}.*?\\\\end\\{\\1\\*?\\}|\\\\\\[.*?\\\\\\]|\\\\\\(.*?\\\\\\)|\\$\\$.*?\\$\\$|\\$[^$\\n]+\\$|\\\\(?:cite|ref|label|input|include|begin|end|usepackage)\\{[^}]*\\}|\\\\[a-zA-Z@]+");
    for (NSTextCheckingResult *m in [rx matchesInString:s options:0 range:NSMakeRange(0,s.length)])
        [s replaceCharactersInRange:m.range withString:[@"" stringByPaddingToLength:m.range.length withString:@" " startingAtIndex:0]];
    NSMutableArray *rows=[NSMutableArray array]; NSUInteger start=0;
    while (start<s.length && rows.count<400) {
        NSRange hit=[NSSpellChecker.sharedSpellChecker checkSpellingOfString:s startingAt:start language:nil wrap:NO inSpellDocumentWithTag:self.source.spellCheckerDocumentTag wordCount:NULL];
        if (!hit.length || hit.location==NSNotFound || NSMaxRange(hit)<=start) break;
        [rows addObject:@[[s substringWithRange:hit],[NSString stringWithFormat:@"Line %lu",lineNumber(self.source.string,hit.location)],[NSValue valueWithRange:hit]]];
        start=NSMaxRange(hit);
    }
    if (!rows.count) { BLMessage(self.window,@"Check prose",@"No spelling issues found in the current file."); return; }
    BLReviewRows(self.window,@"Check prose",@"Skips commands and common math environments.",rows,@"Locate",NO,^(NSIndexSet *picked){
        NSRange hit=[rows[picked.firstIndex][2] rangeValue]; [self expandEverything]; [self focusSource];
        self.source.selectedRange=hit; [self.source scrollRangeToVisible:hit];
    });
}
#import "bibauthors.inc"
- (void)addReference:(id)sender {
    (void)sender;
    BLTextPrompt(self.window,@"New BibTeX article",@"Enter a unique citation key.",@"",^(NSString *key){
        if (!key.length || [key rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@" {}\n\t\\%,"]].location!=NSNotFound) { [self showError:@"Use a valid BibTeX key."]; return; }
        if ([self bibKeyUsed:key]) { [self showError:@"That key already exists."]; return; }
        BLTextPrompt(self.window,@"Article title",@"Double braces will preserve capitalization.",@"",^(NSString *title){
            if (!BLBibParts(title,NO,NO)) { [self showError:@"Check the braces in the article title."]; return; }
            [self showBibAuthors:@[] quoted:NO save:^(NSString *authors){
                NSString *record=BLBibArticle(key,title,authors);
                [self.source insertText:record replacementRange:NSMakeRange(self.source.string.length,0)];
            }];
        });
    });
}
- (void)foldChoice:(NSMenuItem *)sender { [self foldLevel:sender.tag]; }
- (NSMenu *)sourceTools {
    NSMenu *m=actions(@"Source tools"); BOOL edit=self.source.editable && !self.readOnly;
    item(m,@"Preview definition…",@"eye",self,@selector(peek:));
    item(m,@"Rename label or citation…",@"pencil",self,@selector(renameKey:)).enabled=edit;
    item(m,@"Roll back last rename",@"arrow.uturn.backward",self,@selector(rollbackRename:)).enabled=edit && self.revisionBefore.count;
    item(m,@"New BibTeX article…",@"books.vertical",self,@selector(addReference:)).enabled=edit && [self.active.pathExtension.lowercaseString isEqual:@"bib"];
    item(m,@"Edit BibTeX authors…",@"person.2",self,@selector(editBibAuthors:)).enabled=edit && [self.active.pathExtension.lowercaseString isEqual:@"bib"];
    item(m,@"Math symbols…",@"function",self,@selector(chooseSymbol:)).enabled=edit;
    NSMenu *snips=childMenu(m,@"Snippets",@"chevron.left.forwardslash.chevron.right");
    for (NSString *v in sortedPaths(self.templates)) item(snips,v,nil,self,@selector(insertTemplate:)).enabled=edit;
    item(snips,@"Save selection as snippet…",@"plus",self,@selector(customSnippet:)).enabled=edit && self.source.selectedRange.length;
    NSMenu *indent=childMenu(m,@"Indentation",@"increase.indent");
    for (NSNumber *n in @[@0,@2,@4,@8]) {
        NSMenuItem *i=item(indent,n.integerValue ? [NSString stringWithFormat:@"%@ spaces",n] : @"Tabs",nil,self,@selector(indentProject:));
        i.tag=n.integerValue; i.state=[n isEqual:(self.settingsData[@"indent"] ?: @2)]; i.enabled=edit;
    }
    item(indent,@"Reindent selected lines",nil,self,@selector(indentProject:)).tag=-1;
    indent.itemArray.lastObject.enabled=edit;
    NSMenu *fold=childMenu(m,@"Folding",@"rectangle.compress.vertical");
    for (NSInteger n=-1;n<=5;n++) item(fold,n<0 ? @"Expand all" : !n ? @"Fold all" : [NSString stringWithFormat:@"Fold level %ld",n],nil,self,@selector(foldChoice:)).tag=n;
    item(m,@"Check prose…",@"textformat.abc",self,@selector(checkProse:));
    item(m,@"Project dictionary…",@"character.book.closed",self,@selector(chooseDictionary:)).enabled=edit;
    return m;
}
