// Capture the recorder before the private job is removed. The recorder
// belongs to untrusted input. Never open arbitrary paths mentioned by it.
static NSString *texLocalPath(NSString *raw,NSString *base) {
    NSString *p=[raw stringByStandardizingPath];
    if ([p hasPrefix:[base stringByAppendingString:@"/"]]) p=[p substringFromIndex:base.length+1];
    if ([p hasPrefix:@"./"]) p=[p substringFromIndex:2];
    return [BLTeXCompiler isValidProjectPath:p] ? p : nil;
}
- (void)collectRecords:(NSDictionary<NSString *,NSData *> *)files stem:(NSString *)stem {
    NSMutableArray *deps=[NSMutableArray array], *aux=[NSMutableArray array];
    NSString *dist=[[self.bin.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"texmf-dist"] stringByResolvingSymlinksInPath];
    NSString *fls=[self.work stringByAppendingPathComponent:[stem stringByAppendingPathExtension:@"fls"]];
    NSMutableSet *seen=[NSMutableSet set], *external=[NSMutableSet set], *versions=[NSMutableSet set];
    NSFileManager *fm=NSFileManager.defaultManager;
    // Index each literal import once on the compiler queue. Limit reads to
    // regular, verified recorder inputs and never execute package macros.
    NSMutableDictionary *imports=[NSMutableDictionary dictionary],*commands=[NSMutableDictionary dictionary];
    NSRegularExpression *import=[NSRegularExpression regularExpressionWithPattern:
        @"\\\\(?:usepackage|input|include|includegraphics|RequirePackage|LoadClass|documentclass|addbibresource|bibliography)\\*?\\s*(?:\\[[^\\]]*\\])?\\s*\\{([^{}]+)\\}" options:0 error:nil];
    NSRegularExpression *definition=[NSRegularExpression regularExpressionWithPattern:
        @"\\\\(?:newcommand|renewcommand|providecommand|DeclareRobustCommand|DeclareMathOperator|NewDocumentCommand|ProvideDocumentCommand|def|gdef|let)\\*?\\s*\\{?\\\\([A-Za-z@]+)" options:0 error:nil];
    NSUInteger remaining=8*1024*1024;
    for (NSString *line in [readLog([self readFile:fls max:8*1024*1024] ?: NSData.data) componentsSeparatedByString:@"\n"]) {
        if (![line hasPrefix:@"INPUT "] || deps.count>=10000) continue;
        NSString *raw=[line substringFromIndex:6];
        NSString *local=texLocalPath(raw,self.work), *name=nil, *where=nil;
        if (local && files[local]) { name=local; where=@"Project"; }
        else if ([raw hasPrefix:[dist stringByAppendingString:@"/"]]) {
            name=texLocalPath(raw,dist);
            if (name) where=@"TeX Live";
        }
        if (!name) {
            // An untrusted recorder must never trigger reads outside the
            // private project and distribution. Retain only bare filenames
            // for fonts, local packages and prebuilt engine dependencies.
            if (raw.isAbsolutePath && ![raw hasPrefix:[self.root stringByAppendingString:@"/"]] &&
                [@[@"ttf",@"otf",@"ttc",@"sty",@"cls",@"fmt",@"def",@"tex",@"bst",@"cfg",@"cnf"] containsObject:raw.pathExtension.lowercaseString] &&
                raw.lastPathComponent.length<=240 && external.count<2048)
                [external addObject:raw.lastPathComponent];
            continue;
        }
        if ([seen containsObject:name]) continue;
        [seen addObject:name];
        NSString *path=[local ? self.work : dist stringByAppendingPathComponent:name];
        if (![path.stringByResolvingSymlinksInPath hasPrefix:[(local ? self.work : dist) stringByAppendingString:@"/"]]) continue;
        NSDictionary *info=[fm attributesOfItemAtPath:path error:nil];
        if (![info.fileType isEqual:NSFileTypeRegular]) continue;
        if (info.fileSize<=MIN(remaining,1024*1024) &&
            [@[@"tex",@"sty",@"cls",@"ltx",@"def"] containsObject:name.pathExtension.lowercaseString]) {
            remaining-=info.fileSize;
            NSData *bytes=local ? files[name] : [NSData dataWithContentsOfFile:path options:NSDataReadingMappedIfSafe error:nil];
            NSString *s=readLog(bytes ?: NSData.data);
            for (NSTextCheckingResult *m in [import matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
                for (NSString *rawName in [[s substringWithRange:[m rangeAtIndex:1]] componentsSeparatedByString:@","]) {
                    NSString *key=[rawName stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
                    if (key.length && key.length<500 && !imports[key] && imports.count<10000) imports[key]=name;
                }
            }
            if (!local) for (NSTextCheckingResult *m in [definition matchesInString:s options:0 range:NSMakeRange(0,s.length)]) {
                NSString *key=[s substringWithRange:[m rangeAtIndex:1]];
                if (key.length<=128 && !commands[key] && commands.count<12000) commands[key]=name.lastPathComponent;
            }
        }
        [deps addObject:@{@"name":name,@"origin":where,@"bytes":@(info.fileSize),
            @"date":[(local ? @"Staged " : @"") stringByAppendingString:info.fileModificationDate.description ?: @""]}];
    }
    for (NSUInteger i=0;i<deps.count;i++) {
        NSMutableDictionary *item=[deps[i] mutableCopy]; NSString *path=item[@"name"], *leaf=path.lastPathComponent;
        NSString *via=imports[path] ?: imports[path.stringByDeletingPathExtension] ?: imports[leaf] ?: imports[leaf.stringByDeletingPathExtension];
        if (via && ![via isEqual:path]) { item[@"via"]=via; deps[i]=item; }
    }
    NSDirectoryEnumerator *walk=[fm enumeratorAtPath:self.work];
    for (NSString *p in walk) {
        if (aux.count>=10000) break;
        if (files[p] || ![BLTeXCompiler isValidProjectPath:p] || [p isEqual:[stem stringByAppendingPathExtension:@"pdf"]]) continue;
        NSDictionary *a=walk.fileAttributes;
        if ([a.fileType isEqual:NSFileTypeRegular]) [aux addObject:@{@"name":p,@"bytes":@(a.fileSize)}];
    }
    NSString *version=@"";
    NSMutableArray *passes=[NSMutableArray array];
    for (NSString *line in [self.log componentsSeparatedByString:@"\n"]) {
        if ([line hasPrefix:@"This is "] && [line containsString:@"TeX"] && !version.length) version=line;
        if (line.length<300 && versions.count<16 &&
            ([line hasPrefix:@"LaTeX2e <"] || [line hasPrefix:@"L3 programming layer <"] ||
             [line hasPrefix:@"Latexmk: This is Latexmk"] || [line hasPrefix:@"This is BibTeX"] ||
             [line hasPrefix:@"INFO - This is Biber"])) [versions addObject:line];
        if ([line hasPrefix:@"Run number"] || [line containsString:@"Label(s) may have changed"] ||
            [line containsString:@"Rerun to get"] || [line containsString:@"References changed"] ||
            [line containsString:@"Changed files"] || [line hasPrefix:@"Latexmk: applying rule"])
            [passes addObject:line];
    }
    self.record=@{@"engine":self.engine,@"version":version,
        @"versions":[versions.allObjects sortedArrayUsingSelector:@selector(compare:)],
        @"external":[external.allObjects sortedArrayUsingSelector:@selector(compare:)],@"dependencies":deps,@"commands":commands,@"generated":aux,@"passes":passes,
        @"stages":self.stages ?: @[],@"peak":@(self.peakBytes)};
}
static uint64_t texGroupMemory(pid_t pid) {
    pid_t members[128]={0};
    int size=proc_listpids(PROC_PGRP_ONLY,(uint32_t)pid,members,sizeof(members));
    if (size<=0) return 0;
    uint64_t bytes=0;
    for (int i=0;i<(int)(size/sizeof(pid_t)) && i<128;i++) {
        struct proc_taskinfo t={0};
        if (members[i]>0 && proc_pidinfo(members[i],PROC_PIDTASKINFO,0,&t,sizeof(t))==sizeof(t))
            bytes+=t.pti_resident_size;
    }
    return bytes;
}

