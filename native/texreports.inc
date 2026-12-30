// Reports refer to the same input snapshot as the successful PDF, even if a
// subsequent build fails. Times are intentionally bounded in the project.
static NSDictionary *texTiming(NSDictionary *record,double elapsed) {
    NSMutableDictionary *tools=[NSMutableDictionary dictionary];
    for (NSDictionary *stage in record[@"stages"]) {
        NSString *tool=stage[@"tool"]; tools[tool]=@([tools[tool] doubleValue]+[stage[@"seconds"] doubleValue]);
    }
    return @{@"total":@(elapsed),@"tools":tools,@"when":NSDate.date.description};
}
- (void)noteSuccessfulBuild:(double)start {
    self.successfulRecord=self.compiler.record; self.recordTree=self.compiler.distribution;
    NSMutableArray *times=[self.settingsData[@"times"] mutableCopy] ?: [NSMutableArray array];
    [times insertObject:texTiming(self.successfulRecord,NSProcessInfo.processInfo.systemUptime-start) atIndex:0];
    while (times.count>12) [times removeLastObject];
    self.settingsData[@"times"]=times;
}
- (NSArray *)timingReport {
    NSMutableArray *rows=[NSMutableArray array]; NSArray *times=self.settingsData[@"times"];
    for (NSUInteger i=0;i<times.count;i++) {
        NSDictionary *t=times[i], *previous=i+1<times.count ? times[i+1][@"tools"] : nil;
        NSMutableArray *parts=[NSMutableArray array]; double largest=0; NSString *slow=nil;
        for (NSString *tool in t[@"tools"]) {
            double current=[t[@"tools"][tool] doubleValue],delta=current-[previous[tool] doubleValue];
            if (previous && delta>largest) { largest=delta; slow=tool; }
            [parts addObject:[NSString stringWithFormat:@"%@ %.2fs",tool,current]];
        }
        if (slow) [parts insertObject:[NSString stringWithFormat:@"%@ +%.2fs",slow,largest] atIndex:0];
        [rows addObject:@[[NSString stringWithFormat:@"%.2fs    %@",[t[@"total"] doubleValue],t[@"when"]],[parts componentsJoinedByString:@" · "]]];
    }
    return rows;
}
static NSDictionary *texLimits(NSString *entry) {
    NSArray *p=[entry componentsSeparatedByString:@","];
    if (p.count!=3) return nil;
    for (NSString *raw in p) if (!texTrim(raw).length || [texTrim(raw) rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound) return nil;
    NSInteger s=[p[0] integerValue], m=[p[1] integerValue], o=[p[2] integerValue];
    return s<1 || s>180 || (m && m<32) || m>65536 || o<1 || o>256 ? nil : @{@"seconds":@(s),@"memory":@(m),@"output":@(o)};
}
- (NSArray *)buildChecks:(NSInteger)mode {
    NSMutableSet *bib=[NSMutableSet set],*used=[NSMutableSet set];
    NSMutableArray *rows=[NSMutableArray array], *refs=[NSMutableArray array];
    NSMutableDictionary *labels=[NSMutableDictionary dictionary];
    NSMutableSet *sources=[NSMutableSet setWithObject:self.root];
    NSMutableArray *pending=[NSMutableArray arrayWithObject:self.root];
    while (pending.count) {
        NSString *file=pending.lastObject; [pending removeLastObject];
        NSString *s=decodeText(self.files[file]) ?: @"";
        for (NSTextCheckingResult *m in texMatches(s,@"\\\\(addbibresource|bibliography|include|input)\\s*(?:\\[[^\\]]*\\])?\\{([^{}]+)\\}")) {
            BOOL db=[[s substringWithRange:[m rangeAtIndex:1]] containsString:@"bib"];
            for (NSString *token in [[s substringWithRange:[m rangeAtIndex:2]] componentsSeparatedByString:@","]) {
                NSString *p=texTrim(token);
                if (!p.pathExtension.length) p=[p stringByAppendingPathExtension:db ? @"bib" : @"tex"];
                if (!self.files[p]) p=[file.stringByDeletingLastPathComponent stringByAppendingPathComponent:p];
                if (!self.files[p]) continue;
                if (db) [used addObject:p];
                else if (![sources containsObject:p]) { [sources addObject:p]; [pending addObject:p]; }
            }
        }
    }
    for (NSString *file in used) {
        NSString *s=decodeText(self.files[file]) ?: @"";
        for (NSTextCheckingResult *m in texMatches(s,@"@\\w+\\s*[{(]\\s*([^,\\s]+)\\s*,")) [bib addObject:[s substringWithRange:[m rangeAtIndex:1]]];
    }
    for (NSString *file in mode==2 ? self.sourceOrder : sources.allObjects) {
        if (!isSource(file)) continue;
        NSString *s=decodeText(self.files[file]) ?: @"";
        NSString *expr=mode==2 ? @"\\\\(?:write18|inputminted|includesvg|usepackage(?:\\[[^\\]]*\\])?\\{(?:minted|pythontex|gnuplottex)\\})|(?:\\{|\\[|,)\\s*(?:/|~/|[A-Za-z]:[\\\\/]|\\.\\./)[^}\\]\\n]*" :
            @"\\\\(label|bibitem|[a-zA-Z]*cite[A-Za-z]*)\\*?\\s*(?:\\[[^\\]]*\\]\\s*)*\\{([^{}]+)\\}";
        for (NSTextCheckingResult *m in texMatches(s,expr)) {
            NSString *where=[NSString stringWithFormat:@"%@ · Line %lu",file,(unsigned long)lineNumber(s,m.range.location)];
            if (mode==2) { [rows addObject:@[[s substringWithRange:m.range],where,file,[NSValue valueWithRange:m.range]]]; continue; }
            NSString *cmd=[s substringWithRange:[m rangeAtIndex:1]];
            for (NSString *raw in [[s substringWithRange:[m rangeAtIndex:2]] componentsSeparatedByString:@","]) {
                NSString *key=texTrim(raw); if ([key isEqual:@"*"]) continue;
                NSArray *row=@[key,where,file,[NSValue valueWithRange:m.range]];
                if ([cmd isEqual:@"label"]) {
                    if (!labels[key]) labels[key]=[NSMutableArray array];
                    [labels[key] addObject:row];
                } else if ([cmd isEqual:@"bibitem"]) [bib addObject:key];
                else [refs addObject:row];
            }
        }
    }
    if (!mode) for (NSArray *r in refs) if (![bib containsObject:r[0]]) [rows addObject:r];
    if (mode==1) for (NSArray *group in labels.allValues) if (group.count>1) [rows addObjectsFromArray:group];
    return rows;
}
static void texPDFResources(CGPDFDictionaryRef res, NSMutableSet *fonts, NSMutableArray *images, NSUInteger level) {
    if (!res || level>6 || images.count+fonts.count>10000) return;
    CGPDFDictionaryRef items=NULL;
    if (CGPDFDictionaryGetDictionary(res,"Font",&items)) CGPDFDictionaryApplyBlock(items,^bool(const char *key, CGPDFObjectRef obj, void *ctx) {
        (void)ctx; CGPDFDictionaryRef font=NULL, desc=NULL; CGPDFArrayRef descendants=NULL;
        if (!CGPDFObjectGetValue(obj,kCGPDFObjectTypeDictionary,&font)) return true;
        const char *name=key, *kind="";
        CGPDFDictionaryGetName(font,"BaseFont",&name); CGPDFDictionaryGetName(font,"Subtype",&kind);
        if (CGPDFDictionaryGetArray(font,"DescendantFonts",&descendants)) CGPDFArrayGetDictionary(descendants,0,&font);
        CGPDFStreamRef data=NULL;
        BOOL embedded=!strcmp(kind,"Type3") || (CGPDFDictionaryGetDictionary(font,"FontDescriptor",&desc) &&
            (CGPDFDictionaryGetStream(desc,"FontFile",&data) || CGPDFDictionaryGetStream(desc,"FontFile2",&data) || CGPDFDictionaryGetStream(desc,"FontFile3",&data)));
        NSString *n=[NSString stringWithUTF8String:name] ?: @"Unnamed";
        BOOL subset=[n rangeOfString:@"^[A-Z]{6}\\+" options:NSRegularExpressionSearch].location==0;
        [fonts addObject:[NSString stringWithFormat:@"%@ · %@",subset ? [n substringFromIndex:7] : n,
            !embedded ? @"External dependency" : subset ? @"Embedded subset" : @"Embedded"]];
        return true;
    },NULL);
    if (CGPDFDictionaryGetDictionary(res,"XObject",&items)) CGPDFDictionaryApplyBlock(items,^bool(const char *key, CGPDFObjectRef obj, void *ctx) {
        (void)key;(void)ctx; CGPDFStreamRef stream=NULL;
        if (!CGPDFObjectGetValue(obj,kCGPDFObjectTypeStream,&stream)) return true;
        CGPDFDictionaryRef d=CGPDFStreamGetDictionary(stream),nested=NULL;
        const char *kind="";
        if (!CGPDFDictionaryGetName(d,"Subtype",&kind)) return true;
        if (!strcmp(kind,"Form") && CGPDFDictionaryGetDictionary(d,"Resources",&nested)) texPDFResources(nested,fonts,images,level+1);
        if (!strcmp(kind,"Image")) {
            CGPDFInteger w=0,h=0;
            CGPDFDictionaryGetInteger(d,"Width",&w); CGPDFDictionaryGetInteger(d,"Height",&h);
            if (w>0 && h>0 && w<=8192 && h<=8192 && w*h<=32000000) {
                NSData *bytes=CFBridgingRelease(CGPDFStreamCopyData(stream,NULL));
                uint64_t hash=14695981039346656037ULL;
                const uint8_t *p=bytes.bytes;
                for (NSUInteger i=0;i<bytes.length;i++) hash=(hash^p[i])*1099511628211ULL;
                [images addObject:[NSString stringWithFormat:@"%lld×%lld %llu",(long long)w,(long long)h,hash]];
            } else [images addObject:@"Image outside inspection limit"];
        }
        return images.count<10000;
    },NULL);
}
static NSDictionary *texPageInventory(PDFPage *p) {
    NSMutableSet *fonts=[NSMutableSet set]; NSMutableArray *images=[NSMutableArray array];
    CGPDFDictionaryRef res=NULL;
    if (p.pageRef && CGPDFDictionaryGetDictionary(CGPDFPageGetDictionary(p.pageRef),"Resources",&res)) texPDFResources(res,fonts,images,0);
    return @{@"Text":p.string ?: @"",@"Fonts":[fonts.allObjects sortedArrayUsingSelector:@selector(compare:)],
             @"Images":[images sortedArrayUsingSelector:@selector(compare:)],
             @"Geometry":@[NSStringFromRect([p boundsForBox:kPDFDisplayBoxMediaBox]),NSStringFromRect([p boundsForBox:kPDFDisplayBoxCropBox]),@(p.rotation)]};
}
static NSArray *texPDFReport(NSData *current,NSData *old) {
    PDFDocument *a=[[PDFDocument alloc] initWithData:current], *b=old ? [[PDFDocument alloc] initWithData:old] : nil;
    NSMutableArray *rows=[NSMutableArray array];
    for (NSUInteger i=0;i<MAX(a.pageCount,b.pageCount);i++) @autoreleasepool {
        NSString *title=[NSString stringWithFormat:@"Page %lu",i+1];
        if (b && (i>=a.pageCount || i>=b.pageCount)) { [rows addObject:@[title,i>=a.pageCount ? @"Removed" : @"Added"]]; continue; }
        NSDictionary *page=texPageInventory([a pageAtIndex:i]);
        if (!b) { for (NSString *font in page[@"Fonts"]) [rows addObject:@[font,title]]; continue; }
        NSDictionary *other=texPageInventory([b pageAtIndex:i]);
        NSMutableArray *diff=[NSMutableArray array];
        for (NSString *key in @[@"Text",@"Fonts",@"Images",@"Geometry"]) if (![page[key] isEqual:other[key]]) [diff addObject:key];
        if (diff.count) [rows addObject:@[title,[diff componentsJoinedByString:@" · "]]];
    }
    return rows;
}
