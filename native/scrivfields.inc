// Scrivener 3 XML fields. The inspector lists memberships as comma-separated
// names, while native files use numeric keyword IDs and binder UUIDs. Edit
// individual memberships and retain the source's order, IDs and extensions.
// See dcfvg/scrivener-parser (main-v0), src/parsers/{binder,metadata}.ts.
static NSString *scrivTrim(NSString *text) {
    return [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static BOOL scrivPlain(NSXMLElement *element) {
    if (!element) return NO;
    for (NSXMLNode *n in element.children) if (n.kind!=NSXMLTextKind) return NO;
    return YES;
}
static BOOL scrivListName(NSString *name) {
    return name.length && [scrivTrim(name) isEqual:name] && ![name containsString:@","] &&
        [name rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].location==NSNotFound;
}
static NSArray *scrivNames(NSString *names) {
    NSMutableOrderedSet *result=[NSMutableOrderedSet orderedSet];
    for (NSString *s in [names componentsSeparatedByString:@","]) {
        NSString *name=scrivTrim(s);
        if (scrivListName(name)) [result addObject:name];
    }
    return result.array;
}
static NSString *scrivKeywordTitle(NSXMLElement *key) {
    NSXMLElement *title=child(key,@"Title") ?: key;
    return scrivPlain(title) ? scrivTrim(title.stringValue) : nil;
}
static NSXMLElement *scrivKeywordRefs(NSXMLElement *node) {
    return child(node,@"Keywords") ?: child(child(node,@"MetaData"),@"Keywords");
}
static NSArray *scrivKeywordDefs(NSXMLElement *root) {
    return [child(root,@"Keywords") nodesForXPath:@".//Keyword[@ID]" error:NULL] ?: @[];
}
static NSString *scrivRefName(NSXMLElement *ref,NSArray *defs) {
    if (!scrivPlain(ref) || !([ref.name isEqual:@"KeywordID"] || [ref.name isEqual:@"Keyword"])) return nil;
    NSString *raw=scrivTrim(ref.stringValue),*name=nil;
    for (NSXMLElement *entry in defs) if ([attr(entry,@"ID") isEqual:raw]) {
        if (name) return nil;
        name=scrivKeywordTitle(entry);
    }
    // Legacy text keywords have no dictionary. Never promote an unresolved
    // numeric ID to a literal tag.
    if (!name && [ref.name isEqual:@"Keyword"] && !defs.count &&
        [raw rangeOfCharacterFromSet:NSCharacterSet.decimalDigitCharacterSet.invertedSet].location!=NSNotFound) name=raw;
    return scrivListName(name) ? name : nil;
}
static NSArray *scrivCollectionIDs(NSXMLElement *collection) {
    NSXMLElement *list=child(collection,@"BinderUUIDs");
    if (list && !scrivPlain(list)) return nil;
    NSMutableArray *ids=[NSMutableArray array];
    NSMutableCharacterSet *delimiters=NSCharacterSet.whitespaceAndNewlineCharacterSet.mutableCopy;
    [delimiters addCharactersInString:@","];
    for (NSString *s in [list.stringValue componentsSeparatedByCharactersInSet:delimiters]) {
        if (!s.length) continue;
        if (!validID(s)) return nil;
        [ids addObject:s];
    }
    return ids;
}
static BOOL scrivHasID(NSArray *ids,NSString *key) {
    for (NSString *s in ids) if ([s caseInsensitiveCompare:key]==NSOrderedSame) return YES;
    return NO;
}
static void BLReadScrivFields(BLPart *p,NSXMLElement *node,NSXMLElement *root) {
    NSMutableOrderedSet *tags=[NSMutableOrderedSet orderedSet],*groups=[NSMutableOrderedSet orderedSet];
    NSXMLElement *refs=scrivKeywordRefs(node);
    if (refs) {
        NSArray *defs=scrivKeywordDefs(root);
        for (NSXMLNode *ref in refs.children) if (ref.kind==NSXMLElementKind) {
            NSString *title=scrivRefName((NSXMLElement *)ref,defs);
            if (title) [tags addObject:title];
        }
    }
    for (NSXMLElement *group in [child(root,@"Collections") elementsForName:@"Collection"]) {
        NSString *title=value(group,@"Title");
        if ([attr(group,@"Type") isEqual:@"Arbitrary"] && scrivListName(title) &&
            scrivHasID(scrivCollectionIDs(group),uid(node))) [groups addObject:title];
    }
    if (tags.count) p.data[@"keywords"]=[tags.array componentsJoinedByString:@", "];
    if (groups.count) p.data[@"collection"]=[groups.array componentsJoinedByString:@", "];
}

static BOOL scrivWriteTags(NSXMLElement *node,NSXMLElement *root,NSArray *before,NSArray *after) {
    if ([before isEqual:after]) return NO;
    NSXMLElement *refs=scrivKeywordRefs(node);
    NSArray *defs=scrivKeywordDefs(root);
    BOOL changed=NO;
    // Do not guess how to reconcile a hybrid or structured list.
    if ((child(node,@"Keywords") && child(child(node,@"MetaData"),@"Keywords")) ||
        ([refs elementsForName:@"KeywordID"].count && [refs elementsForName:@"Keyword"].count)) return NO;
    for (NSXMLNode *n in refs.children) {
        if (n.kind==NSXMLTextKind && scrivTrim(n.stringValue).length) return NO;
        if (n.kind==NSXMLElementKind && ([n.name isEqual:@"KeywordID"] || [n.name isEqual:@"Keyword"]) &&
            !scrivPlain((NSXMLElement *)n)) return NO;
    }
    BOOL legacy=[refs elementsForName:@"Keyword"].count>0;
    BOOL literal=legacy && !defs.count;
    NSMutableSet *kept=[NSMutableSet set];
    for (NSXMLNode *n in refs.children.copy) if (n.kind==NSXMLElementKind) {
        NSXMLElement *ref=(NSXMLElement *)n;
        NSString *name=scrivRefName(ref,defs);
        if (!name) continue;
        if ([before containsObject:name] && ![after containsObject:name] && !ref.attributes.count) {
            [ref detach];
            changed=YES;
        } else [kept addObject:name];
    }
    for (NSString *name in after) {
        if ([before containsObject:name] || [kept containsObject:name]) continue;
        NSString *target=nil;
        NSInteger largest=0;
        NSUInteger matches=0;
        for (NSXMLElement *def in defs) {
            NSString *ident=attr(def,@"ID");
            largest=MAX(largest,ident.integerValue);
            if ([scrivKeywordTitle(def) isEqual:name]) { target=ident; matches++; }
        }
        if (literal) target=name;
        else if (matches>1 || largest==NSIntegerMax) continue;
        else if (!matches) {
            // Reserve orphan IDs too. A newly created keyword must never
            // change the meaning of an unresolved reference in another scene.
            for (NSXMLNode *ref in [child(root,@"Binder") nodesForXPath:
                 @".//Keywords/KeywordID | .//Keywords/Keyword" error:NULL]) {
                largest=MAX(largest,ref.stringValue.integerValue);
            }
            if (largest==NSIntegerMax) continue;
            target=@(largest+1).stringValue;
            NSXMLElement *key=addElement(ensure(root,@"Keywords"),@"Keyword");
            putAttr(key,@"ID",target);
            putAttr(key,@"Color",@"0.55 0.72 0.88");
            addElement(key,@"Title").stringValue=name;
            defs=scrivKeywordDefs(root);
        }
        if (!target.length) continue;
        if (!refs) refs=addElement(node,@"Keywords");
        addElement(refs,legacy ? @"Keyword" : @"KeywordID").stringValue=target;
        changed=YES;
    }
    return changed;
}

static BOOL scrivWriteCollections(NSXMLElement *node,NSXMLElement *root,NSArray *before,NSArray *after) {
    if ([before isEqual:after]) return NO;
    BOOL changed=NO;
    NSMutableOrderedSet *names=[NSMutableOrderedSet orderedSetWithArray:before];
    [names addObjectsFromArray:after];
    for (NSString *name in names) {
        BOOL want=[after containsObject:name];
        if (want==[before containsObject:name]) continue;
        NSXMLElement *group=nil;
        NSUInteger matches=0;
        for (NSXMLElement *g in [child(root,@"Collections") elementsForName:@"Collection"]) {
            if (![attr(g,@"Type") isEqual:@"Arbitrary"] || ![value(g,@"Title") isEqual:name]) continue;
            group=g; matches++;
        }
        if (matches>1 || (!group && !want)) continue;
        if (!group) {
            group=addElement(ensure(root,@"Collections"),@"Collection");
            putAttr(group,@"Type",@"Arbitrary");
            putAttr(group,@"ID",NSUUID.UUID.UUIDString);
            putAttr(group,@"Color",@"0.72 0.84 0.96");
            addElement(group,@"Title").stringValue=name;
        }
        NSArray *ids=scrivCollectionIDs(group);
        if (!ids || [group elementsForName:@"BinderUUIDs"].count>1 || scrivHasID(ids,uid(node))==want) continue;
        NSMutableArray *next=[NSMutableArray array];
        for (NSString *s in ids) if ([s caseInsensitiveCompare:uid(node)]!=NSOrderedSame) [next addObject:s];
        if (want) [next addObject:uid(node)];
        NSXMLElement *list=ensure(group,@"BinderUUIDs");
        NSString *separator=[list.stringValue containsString:@"\n"] ? @"\n" :
            [list.stringValue containsString:@","] ? @"," : @" ";
        list.stringValue=[next componentsJoinedByString:separator];
        changed=YES;
    }
    return changed;
}

static NSString *scrivFieldValue(NSString *fields,NSString *title) {
    NSString *prefix=[title stringByAppendingString:@"  "],*match=nil;
    for (NSString *line in [fields componentsSeparatedByString:@"\n"]) if ([line hasPrefix:prefix]) {
        if (match) return nil;
        match=[line substringFromIndex:prefix.length];
    }
    return match;
}
static BOOL BLWriteScrivFields(BLPart *p,BLPart *old,NSXMLElement *node,NSXMLElement *root) {
    BOOL changed=scrivWriteTags(node,root,scrivNames(old.data[@"keywords"]),scrivNames(p.data[@"keywords"]));
    if (scrivWriteCollections(node,root,scrivNames(old.data[@"collection"]),scrivNames(p.data[@"collection"]))) changed=YES;
    NSString *before=old.data[@"metadata"],*after=p.data[@"metadata"];
    if (!old || !after.length || [before isEqual:after]) return changed;
    NSArray *fields=[child(root,@"CustomMetaDataSettings") elementsForName:@"MetaDataField"];
    NSArray *items=[child(child(node,@"MetaData"),@"CustomMetaData") elementsForName:@"MetaDataItem"];
    for (NSXMLElement *field in fields) {
        NSString *title=value(field,@"Title"),*key=attr(field,@"ID");
        NSString *type=(attr(field,@"Type") ?: value(field,@"Type")).lowercaseString;
        if (!key.length || !title.length || [title containsString:@"  "] || [title containsString:@"\n"] ||
            (type.length && ![type isEqual:@"text"]) || child(field,@"ListOptions")) continue;
        NSUInteger definitions=0;
        for (NSXMLElement *other in fields)
            if ([value(other,@"Title") isEqual:title] || [attr(other,@"ID") isEqual:key]) definitions++;
        if (definitions!=1) continue;
        NSString *from=scrivFieldValue(before,title),*to=scrivFieldValue(after,title);
        if (!from || !to || [from isEqual:to]) continue;
        NSXMLElement *existing=nil;
        NSUInteger found=0;
        for (NSXMLElement *item in items) if ([value(item,@"FieldID") isEqual:key]) {
            existing=child(item,@"Value");
            found+=[item elementsForName:@"Value"].count;
        }
        if (found!=1 || !scrivPlain(existing) || ![existing.stringValue isEqual:from]) continue;
        existing.stringValue=to;
        changed=YES;
    }
    return changed;
}
