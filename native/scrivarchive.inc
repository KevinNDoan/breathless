// ZIP backups are parsed directly in memory. Restrict archives to one
// unambiguous binder and never use a member name as an extraction path.
NSArray<NSString *> *BLScrivenerCollisions(NSArray<NSString *> *names) {
    NSMutableDictionary *seen=[NSMutableDictionary dictionary];
    NSMutableOrderedSet *hits=[NSMutableOrderedSet orderedSet];
    for (NSString *path in names) {
        NSString *full=@"";
        for (NSString *piece in path.pathComponents) {
            full=[full stringByAppendingPathComponent:piece];
            NSString *folded=full.precomposedStringWithCanonicalMapping.lowercaseString;
            if (seen[folded] && ![seen[folded] isEqual:full])
                [hits addObject:[NSString stringWithFormat:@"%@ ↔ %@",seen[folded],full]];
            else seen[folded]=full;
        }
    }
    return hits.array;
}

BLBinder *BLScrivenerBackup(NSURL *url,NSError **error) {
    if (![url.pathExtension.lowercaseString isEqual:@"zip"]) return BLReadScrivener(url,NULL,error);
    struct stat file;
    if (!url.fileURL || lstat(url.fileSystemRepresentation,&file) || !S_ISREG(file.st_mode) || (uint64_t)file.st_size>maxBytes)
        return fail(error,@"Select a local ZIP backup of up to 256 MiB.");
    struct archive *zip=archive_read_new();
    if (!zip) return fail(error,@"The ZIP reader is unavailable.");
    archive_read_support_format_zip(zip);
    int state=archive_read_open_filename(zip,url.fileSystemRepresentation,65536);
    BLPackage *members=[BLPackage dictionary];
    struct archive_entry *entry;
    NSUInteger count=0,total=0;
    NSString *binder=nil;
    while (state==0 && (state=archive_read_next_header(zip,&entry))==0) {
        if (++count>maxFiles*2) break;
        if (archive_entry_filetype(entry)==S_IFDIR) continue;
        if (members.count>=maxFiles || archive_entry_filetype(entry)!=S_IFREG || archive_entry_hardlink(entry)) break;
        const char *name=archive_entry_pathname(entry);
        NSString *path=name ? [NSString stringWithUTF8String:name] : nil;
        while ([path hasPrefix:@"./"]) path=[path substringFromIndex:2];
        if (!safePath(path) || members[path] || locked(path)) break;
        if ([path hasPrefix:@"__MACOSX/"] || [path.lastPathComponent hasPrefix:@"._"]) continue;
        if ([path.pathExtension.lowercaseString isEqual:@"scrivx"]) {
            if (binder) break;
            binder=path;
        }
        NSMutableData *bytes=[NSMutableData data];
        ssize_t n=0; char buffer[65536];
        while ((n=archive_read_data(zip,buffer,sizeof buffer))>0) {
            if ((NSUInteger)n>maxBytes-total) break;
            total+=n; [bytes appendBytes:buffer length:n];
        }
        if (n!=0) break;
        members[path]=bytes;
    }
    archive_read_free(zip);
    if (state!=1 || !binder || BLScrivenerCollisions(members.allKeys).count)
        return fail(error,@"Use a single unlocked Scrivener backup with unique names and at most 256 MiB of uncompressed files.");
    NSString *prefix=[binder substringToIndex:binder.length-binder.lastPathComponent.length];
    BLPackage *package=[BLPackage dictionary];
    for (NSString *key in members)
        if (!prefix.length || [key hasPrefix:prefix]) package[[key substringFromIndex:prefix.length]]=members[key];
    return openPackage(package,NULL,error);
}

static NSString *sizeLabel(NSUInteger bytes) {
    return [NSByteCountFormatter stringFromByteCount:(long long)bytes countStyle:NSByteCountFormatterCountStyleFile];
}
static void flattenSettings(NSXMLElement *e,NSString *path,NSMutableArray *rows) {
    if (!e || path.length>1024 || rows.count>5000) return;
    NSString *name=path.length ? [NSString stringWithFormat:@"%@ › %@",path,e.name] : e.name;
    NSMutableArray *fields=[NSMutableArray array];
    for (NSXMLNode *a in e.attributes) [fields addObject:[NSString stringWithFormat:@"%@ = %@",a.name,a.stringValue]];
    if (scrivPlain(e) && scrivTrim(e.stringValue).length) [fields addObject:scrivTrim(e.stringValue)];
    if (fields.count) [rows addObject:@[name,[fields componentsJoinedByString:@"  ·  "]]];
    for (NSXMLNode *n in e.children) if (n.kind==NSXMLElementKind) flattenSettings((id)n,name,rows);
}
#import "scrivimpact.inc"
NSArray<NSArray *> *BLScrivenerInspection(BLBinder *book,NSString *mode,NSString *scope) {
    BLPackage *pkg=unpack(book.options[@"scrivPackage"],NULL);
    if (!pkg) return @[];
    NSXMLElement *root=readBinder(pkg,NULL).rootElement;
    NSMutableArray *rows=[NSMutableArray array];
    if ([mode isEqual:@"identity"]) {
        for (NSString *field in @[@"Creator",@"Version",@"Identifier",@"Modified"])
            [rows addObject:@[field,attr(root,field) ?: @"Unrecorded"]];
        [rows addObject:@[@"Project snapshot",[NSString stringWithFormat:@"%lu files  ·  %@",pkg.count,sizeLabel(packageSize(pkg))]]];
    } else if ([mode isEqual:@"tree"]) {
        NSString *last=nil;
        for (NSString *key in [pkg.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
            NSString *folder=key.stringByDeletingLastPathComponent;
            if (![folder isEqual:last]) { last=folder; [rows addObject:@[folder.length ? folder : @"Project root",@""]]; }
            NSString *leaf=key.lastPathComponent;
            BOOL mapped=[leaf.pathExtension.lowercaseString isEqual:@"scrivx"] || [@[@"content.rtf",@"notes.rtf",@"synopsis.txt"] containsObject:leaf];
            [rows addObject:@[[@"    " stringByAppendingString:leaf],[NSString stringWithFormat:@"%@  ·  %@",sizeLabel(pkg[key].length),mapped ? @"Mapped to editor" : @"Preserved in project snapshot"]]];
        }
    } else if ([mode isEqual:@"fields"]) {
        NSMutableDictionary *samples=[NSMutableDictionary dictionary];
        for (NSXMLElement *item in [root nodesForXPath:@".//CustomMetaData/MetaDataItem" error:NULL]) {
            NSString *identifier=value(item,@"FieldID"),*sample=value(item,@"Value");
            if (!identifier.length || !sample.length) continue;
            if (!samples[identifier]) samples[identifier]=[NSMutableOrderedSet orderedSet];
            if ([samples[identifier] count]<3) [samples[identifier] addObject:sample];
        }
        for (NSXMLElement *field in [child(root,@"CustomMetaDataSettings") elementsForName:@"MetaDataField"]) {
            NSString *key=attr(field,@"ID") ?: @"";
            NSString *title=value(field,@"Title");
            NSString *examples=[[samples[key] array] componentsJoinedByString:@"  ·  "];
            [rows addObject:@[title.length ? title : key,[NSString stringWithFormat:@"%@  ·  %@\n%@",attr(field,@"Type") ?: @"Unknown",key,examples.length ? examples : @"No values"],key]];
        }
    } else if ([mode isEqual:@"formats"]) {
        for (NSXMLNode *node in root.children) if (node.kind==NSXMLElementKind && [node.name.lowercaseString containsString:@"compile"])
            flattenSettings((id)node,@"",rows);
        for (NSString *name in [pkg.allKeys sortedArrayUsingSelector:@selector(compare:)]) if ([name.lowercaseString containsString:@"compile"] || [name.pathExtension.lowercaseString isEqual:@"scrformat"]) {
            [rows addObject:@[name,sizeLabel(pkg[name].length)]];
            if (pkg[name].length<4*1024*1024) flattenSettings(xml(pkg[name],NULL).rootElement,name,rows);
        }
    } else if ([mode isEqual:@"paths"]) {
        for (NSString *s in BLScrivenerCollisions(pkg.allKeys)) [rows addObject:@[s,@"Case or normalization conflict"]];
    } else if ([mode isEqual:@"links"] && scope.length) {
        BLPart *p=[book section:scope];
        if (p) [rows addObject:@[p.title,p.uid]];
        [rows addObjectsFromArray:scrivLinkRows(book,pkg,root,p)];
    }
    return rows;
}
NSArray<NSArray *> *BLScrivenerConversion(NSURL *url,NSError **error) {
    BLPackage *package=readFiles(BLScrivenerRoot(url),error);
    if (!package) return nil;
    NSString *name=manifest(package,error);
    if (!name) return nil;
    NSXMLElement *root=xml(package[name],error).rootElement;
    if (![root.name isEqual:@"ScrivenerProject"]) return fail(error,@"This XML is not a Scrivener binder.");
    NSMutableArray *rows=[NSMutableArray arrayWithObject:@[@"Source format",attr(root,@"Version") ?: @"No version"]];
    NSUInteger count=0;
    for (NSXMLElement *item in [root nodesForXPath:@".//BinderItem" error:NULL]) if (!validID(uid(item))) {
        count++;
        [rows addObject:@[value(item,@"Title"),[NSString stringWithFormat:@"Legacy ID %@ requires a UUID.",attr(item,@"ID") ?: @"missing"]]];
    }
    if (count || ![attr(root,@"Version") isEqual:@"2.0"]) {
        for (NSString *key in [package.allKeys sortedArrayUsingSelector:@selector(compare:)])
            if ([key hasPrefix:@"Files/Docs/"] || [key hasPrefix:@"Files/Research/"])
                [rows addObject:@[key,@"Legacy storage requires a matching UUID folder."]];
        [rows addObject:@[@"Next step",@"Upgrade a duplicate in Scrivener 3, then compare its binder before importing. The source has not been modified."]];
    } else [rows addObject:@[@"Modern UUID binder",@"Open a working copy with File → Open."]];
    return rows;
}

BLBinder *BLScrivenerSelection(BLBinder *book,NSSet<NSString *> *selected) {
    if (!selected.count) return nil;
    BLBinder *fresh=BLBinder.starter;
    [fresh.draft.children removeAllObjects]; [[fresh group:@"templates"].children removeAllObjects];
    NSString *active=nil;
    for (BLPart *p in book.all) {
        if (![selected containsObject:p.uid] || p.role || p.discarded) continue;
        BLPart *top=p; BOOL covered=NO;
        while (top.parent!=book.root) {
            top=top.parent;
            if ([selected containsObject:top.uid]) { covered=YES; break; }
        }
        if (covered) continue;
        BLPart *dest=[fresh group:top.role ?: @"research"] ?: [fresh group:@"research"];
        BLPart *part=p.copySection;
        // Carry author content, snapshots and comments. Strip native package
        // identities, destination bookkeeping and external write authority.
        NSArray *source=p.subtree,*copies=part.subtree;
        for (NSUInteger i=0;i<source.count;i++) {
            BLPart *a=source[i],*b=copies[i];
            if (a.data[@"scrivOpaque"]) return nil;
            if (a.data[@"snapshots"]) b.data[@"snapshots"]=a.data[@"snapshots"];
            for (NSString *k in b.data.allKeys) if ([k hasPrefix:@"scriv"] && ![k isEqual:@"scrivComments"]) [b.data removeObjectForKey:k];
        }
        [dest append:part];
        if (!active) active=part.uid;
    }
    if (!active) return nil;
    fresh.options[@"active"]=active;
    return [BLBinder decode:fresh.encoded];
}

BLBinder *BLScrivenerSample(BLBinder *book) {
    BLBinder *sample=BLBinder.starter;
    BLPart *scene=[sample section:sample.options[@"active"]];
    NSMutableSet *seen=[NSMutableSet set];
    NSMutableAttributedString *styles=[NSMutableAttributedString new];
    for (BLPart *p in book.draft.subtree) {
        if (p.asset || p.folder || styles.length>10000) continue;
        NSAttributedString *text=BLScrivenerSceneText(p);
        [text enumerateAttributesInRange:NSMakeRange(0,text.length) options:0 usingBlock:^(NSDictionary *attrs,NSRange r,BOOL *stop){
            (void)r;
            if (styles.length>10000) { *stop=YES; return; }
            NSMutableDictionary *safe=[NSMutableDictionary dictionary];
            for (NSString *key in @[NSFontAttributeName,NSForegroundColorAttributeName,NSBackgroundColorAttributeName,NSUnderlineStyleAttributeName,NSStrikethroughStyleAttributeName,NSKernAttributeName,NSBaselineOffsetAttributeName,NSParagraphStyleAttributeName]) if (attrs[key]) safe[key]=attrs[key];
            if ([safe[NSParagraphStyleAttributeName] textBlocks].count) [safe removeObjectForKey:NSParagraphStyleAttributeName];
            if ([seen containsObject:safe]) return;
            [seen addObject:safe];
            [styles appendAttributedString:[[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"Style %lu — Harbor at dawn. 0123\n",seen.count] attributes:safe]];
        }];
    }
    if (!styles.length) return nil;
    scene.data[@"body"]=styles.string.copy; scene.data[@"title"]=@"Formatting sample";
    scene.data[@"rtfd"]=encodeRTFD(styles,NULL) ?: @"";
    return sample;
}

NSDictionary *BLScrivenerReceipt(NSURL *url,NSURL *backup,NSString *token) {
    BLPackage *now=readFiles(url,NULL), *prior=backup ? readFiles(backup,NULL) : [BLPackage dictionary];
    if (!prior || !now || ![fingerprint(now) isEqual:token]) return nil;
    NSMutableArray *rows=[NSMutableArray array];
    NSMutableSet *names=[NSMutableSet setWithArray:now.allKeys]; [names addObjectsFromArray:prior.allKeys];
    for (NSString *key in [names.allObjects sortedArrayUsingSelector:@selector(compare:)])
        if (!same(now[key],prior[key])) [rows addObject:@[key,@(prior[key].length),@(now[key].length),now[key] ? @"Written" : @"Removed"]];
    return @{@"date":NSDate.date,@"changes":rows,@"bytes":@(packageSize(now))};
}

// Replay a single change on the original rich text to distinguish a blocked
// edit from an unrelated small change in the same scene. Never write a file.
NSInteger BLScrivenerBlockedChange(BLBinder *local,BLBinder *project,NSString *section,NSArray *spans) {
    BLPart *a=[local section:section], *b=[project section:section];
    if (!a || !b || !spans.count || spans.count>128 || MAX(a.body.length,b.body.length)>200000) return NSNotFound;
    BLPackage *pkg=unpack(project.options[@"scrivPackage"],NULL);
    NSData *raw=pkg[[base(section) stringByAppendingString:@"content.rtf"]];
    if (!raw.length) return NSNotFound;
    NSAttributedString *old=BLScrivenerSceneText(b), *edited=BLScrivenerSceneText(a);
    if (BLScrivUpdateRTF(raw,old,edited,NULL)) return NSNotFound;
    NSUInteger index=NSNotFound, shortest=NSUIntegerMax;
    for (NSUInteger i=0;i<spans.count;i++) @autoreleasepool {
        NSRange x=[spans[i][0] rangeValue],y=[spans[i][1] rangeValue];
        NSUInteger size=MAX(x.length,y.length);
        if (size>=shortest || NSMaxRange(x)>edited.length || NSMaxRange(y)>old.length) continue;
        NSMutableAttributedString *probe=old.mutableCopy;
        [probe replaceCharactersInRange:y withAttributedString:[edited attributedSubstringFromRange:x]];
        if (!BLScrivUpdateRTF(raw,old,probe,NULL)) { index=i; shortest=size; }
    }
    return index;
}
BLBinder *BLScrivenerSelectivePatch(BLBinder *book,BLPart *external,NSArray *reviewed,NSIndexSet *selected) {
    BLPart *local=[book section:external.uid];
    if (!local || !selected.count || selected.lastIndex>=reviewed.count) return nil;
    if (same(local.data[@"scrivComments"] ?: @"",external.data[@"scrivComments"] ?: @""))
        return BLScrivenerPatchCopy(book,external,reviewed,selected);
    NSAttributedString *left=BLScrivenerSceneText(local), *right=BLScrivenerSceneText(external);
    if (![BLScrivenerSpans(left,right) isEqual:reviewed]) return nil;
    // A range containing an annotation link must remain with its catalog.
    for (NSUInteger i=selected.firstIndex;i!=NSNotFound;i=[selected indexGreaterThanIndex:i]) {
        for (NSUInteger side=0;side<2;side++) {
            NSAttributedString *text=side ? right : left;
            NSRange range=[reviewed[i][side] rangeValue];
            __block BOOL linked=NO;
            [text enumerateAttribute:NSLinkAttributeName inRange:range options:0 usingBlock:^(id link,NSRange r,BOOL *stop){
                (void)r;
                if ([[[link description] lowercaseString] hasPrefix:@"scrivcmt:"]) { linked=YES; *stop=YES; }
            }];
            if (linked) return nil;
        }
    }
    BLPart *detached=[BLPart named:external.title folder:NO];
    detached.data=external.data.mutableCopy;
    detached.data[@"scrivComments"]=local.data[@"scrivComments"] ?: @"";
    return BLScrivenerPatchCopy(book,detached,reviewed,selected);
}

NSUInteger BLScrivenerMapField(BLBinder *book,NSString *identifier,NSString *property) {
    if (![@[@"viewpoint",@"creator",@"published",@"citation",@"thread",@"pages"] containsObject:property]) return 0;
    BLPackage *pkg=unpack(book.options[@"scrivPackage"],NULL);
    NSXMLElement *root=pkg ? readBinder(pkg,NULL).rootElement : nil;
    NSMutableDictionary *index=[NSMutableDictionary dictionary];
    for (BLPart *p in book.all) index[p.uid]=p;
    NSUInteger changed=0;
    for (NSXMLElement *node in [root nodesForXPath:@"./Binder//BinderItem" error:NULL]) {
        NSString *key=uid(node); BLPart *p=key ? index[key] : nil;
        if (!p || [p.data[property] length]) continue;
        for (NSXMLElement *item in [child(child(node,@"MetaData"),@"CustomMetaData") elementsForName:@"MetaDataItem"]) {
            if (![value(item,@"FieldID") isEqual:identifier] || !value(item,@"Value").length) continue;
            p.data[property]=value(item,@"Value"); changed++; break;
        }
    }
    return changed;
}
