// Build from the preserved binder, rather than guessing from local titles.
// Internal destinations refer to binder IDs, never to a character offset.
static NSString *scrivOwner(NSXMLElement *node,BLBinder *book) {
    for (NSXMLNode *p=node.parent;p;p=p.parent) {
        if (![p.name isEqual:@"BinderItem"]) continue;
        BLPart *owner=[book section:uid((NSXMLElement *)p)];
        return owner ? BLScrivenerLocation(owner) : value((NSXMLElement *)p,@"Title") ?: @"Binder item";
    }
    return @"Project";
}
static BOOL scrivContainsID(NSString *text,NSString *identifier) {
    return text.length && identifier.length && [text rangeOfString:identifier options:NSCaseInsensitiveSearch].location!=NSNotFound;
}
static NSArray *scrivLinkRows(BLBinder *book,BLPackage *pkg,NSXMLElement *root,BLPart *part) {
    NSMutableArray *rows=[NSMutableArray array];
    if (!part.uid.length) return rows;
    for (NSXMLElement *collection in [child(root,@"Collections") elementsForName:@"Collection"]) {
        if (!scrivHasID(scrivCollectionIDs(collection),part.uid)) continue;
        NSString *title=value(collection,@"Title");
        [rows addObject:@[@"Collection",title.length ? title : attr(collection,@"ID") ?: @"Untitled"]];
    }
    for (NSXMLElement *ref in [root nodesForXPath:@".//*[local-name()='Bookmark' or local-name()='DocumentBookmark' or local-name()='Reference' or local-name()='Link']" error:NULL]) {
        BOOL points=scrivContainsID(ref.stringValue,part.uid);
        for (NSXMLNode *a in ref.attributes) if (scrivContainsID(a.stringValue,part.uid)) points=YES;
        if (points) [rows addObject:@[[ref.name.lowercaseString containsString:@"bookmark"] ? @"Bookmark" : @"Internal link",scrivOwner(ref,book)]];
    }
    NSMutableDictionary *lookup=[NSMutableDictionary dictionary];
    for (BLPart *p in book.all) lookup[p.uid.uppercaseString]=p;
    NSData *key=utf8(part.uid.uppercaseString), *lower=utf8(part.uid.lowercaseString);
    for (NSString *path in [pkg.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
        NSString *ext=path.pathExtension.lowercaseString;
        if (![@[@"xml",@"rtf",@"plist",@"txt",@"comments",@"bookmarks"] containsObject:ext]) continue;
        NSData *bytes=pkg[path]; NSRange all=NSMakeRange(0,bytes.length);
        if ([bytes rangeOfData:key options:0 range:all].location==NSNotFound && [bytes rangeOfData:lower options:0 range:all].location==NSNotFound) continue;
        NSArray *pieces=path.pathComponents;
        BLPart *owner=pieces.count>3 && [pieces[0] isEqual:@"Files"] && [pieces[1] isEqual:@"Data"] ? lookup[[pieces[2] uppercaseString]] : nil;
        NSString *label=[ext isEqual:@"rtf"] ? @"Rich-text reference" : [path.lowercaseString containsString:@"bookmark"] ? @"Bookmark" : @"Other reference";
        NSString *detail=owner ? [NSString stringWithFormat:@"%@   ·   %@",BLScrivenerLocation(owner),path.lastPathComponent] : path;
        [rows addObject:@[label,detail]];
    }
    return rows;
}
NSAttributedString *BLScrivenerLinkPreview(BLBinder *book,BLPart *first,BLPart *second,NSUInteger split,BOOL metadata) {
    BLPackage *pkg=unpack(book.options[@"scrivPackage"],NULL);
    if (!pkg || !first) return nil;
    NSXMLElement *root=readBinder(pkg,NULL).rootElement;
    if (!root) return nil;
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    if (second) {
        BLReportLine(out,@"Merge into the first scene",@"Both identifiers survive. The second section moves to Trash. Its links and bookmarks still target that separate section.",nil);
    } else {
        BLReportLine(out,@"Split at the cursor",@"The first section keeps its identifier, bookmarks and collections. The new section gets a fresh identifier. Existing links to the original still open the first part.",nil);
    }
    for (BLPart *part in second ? @[first,second] : @[first]) {
        NSString *status=part==second ? @"Moves to Trash" : @"Keeps its identifier";
        BLReportLine(out,part.title,[NSString stringWithFormat:@"%@   ·   %@",status,part.uid],nil);
        NSArray *rows=scrivLinkRows(book,pkg,root,part);
        for (NSArray *row in rows) {
            NSString *impact=part==second ? @"Still points to the section in Trash" : @"Still points to this section";
            if ([row[0] isEqual:@"Collection"]) {
                BOOL fill=part==second && metadata && ![first.data[@"collection"] length] && [second.data[@"collection"] length];
                impact=fill ? @"The first scene also inherits this membership" : part==second ? @"Membership stays with the section in Trash" : @"Membership stays with this section";
            }
            BLReportLine(out,[NSString stringWithFormat:@"%@    ·    %@",row[0],row[1]],impact,nil);
        }
        if (!rows.count) BLReportLine(out,@"No explicit incoming references found",nil,nil);
        NSAttributedString *scene=BLScrivenerSceneText(part);
        [scene enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0,scene.length) options:0 usingBlock:^(id link,NSRange r,BOOL *stop){
            (void)stop; if (!link) return;
            NSString *effect=second ? @"Included in merged text" : NSMaxRange(r)<=split ? @"Stays in first part" :
                r.location>=split ? @"Moves to second part" : @"Crosses the split and will appear in both parts";
            NSString *name=[scene.string substringWithRange:r];
            BLReportLine(out,[NSString stringWithFormat:@"Outgoing link    ·    %@",name],effect,nil);
        }];
    }
    BLReportLine(out,@"External package",@"This preview reads the imported snapshot. Saved searches may recalculate when Scrivener opens the project. Run validation before saving back.",nil);
    return out;
}

