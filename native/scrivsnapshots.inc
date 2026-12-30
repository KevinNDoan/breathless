// Native Scrivener snapshots pair an index entry with an RTF identified by
// a capture timestamp. Keep the original XML, including unknown entries and
// metadata. Only editorial changes to previously readable snapshots apply.
static NSString *stampName(NSString *date) {
    if (date.length!=25) return nil;
    NSString *layout=@"0000-00-00 00:00:00 +0000";
    for (NSUInteger i=0;i<date.length;i++) {
        unichar c=[date characterAtIndex:i], expected=[layout characterAtIndex:i];
        if (expected=='0' ? (c<'0' || c>'9') : expected=='+' ? (c!='+' && c!='-') : c!=expected)
            return nil;
    }
    NSString *local=[[[date substringToIndex:19] stringByReplacingOccurrencesOfString:@":" withString:@"-"]
        stringByReplacingOccurrencesOfString:@" " withString:@"-"];
    return [local stringByAppendingFormat:@"-%@",[date substringFromIndex:21]];
}
static NSString *snapshotFile(BLPackage *package, NSString *dir,NSString *date) {
    NSString *stamp=stampName(date);
    if (!stamp) return nil;
    NSString *path=[dir stringByAppendingFormat:@"%@.rtf",stamp];
    if (!package[path] && [date characterAtIndex:20]=='+') {
        // Some writers retain the time-zone sign for a positive UTC offset.
        NSString *prefix=[dir stringByAppendingString:[stamp substringToIndex:19]];
        for (NSString *separator in @[@"+",@"-+"]) {
            NSString *legacy=[prefix stringByAppendingFormat:@"%@%@.rtf",separator,[date substringFromIndex:21]];
            if (package[legacy]) return legacy;
        }
    }
    return path;
}
static NSArray *snapshotsFor(BLPackage *package,NSString *key) {
    NSString *dir=[NSString stringWithFormat:@"Snapshots/%@.snapshots/",key];
    NSXMLDocument *index=xml(package[[dir stringByAppendingString:@"index.xml"]],NULL);
    if (![index.rootElement.name isEqual:@"Snapshots"]) return @[];
    NSArray *items=[index.rootElement elementsForName:@"Snapshot"];
    NSCountedSet *references=[NSCountedSet set];
    for (NSXMLElement *item in items) {
        NSString *path=snapshotFile(package,dir,value(item,@"Date"));
        if (path) [references addObject:path];
    }
    NSMutableArray *versions=[NSMutableArray array];
    for (NSXMLElement *item in items.reverseObjectEnumerator) {
        NSString *date=value(item,@"Date"),*path=snapshotFile(package,dir,date);
        if (!path || [references countForObject:path]!=1 || !package[path]) continue;
        NSAttributedString *text=BLScrivReadRTF(package[path],NULL);
        NSString *rtfd=text ? encodeRTFD(text,NULL) : nil;
        if (rtfd) [versions addObject:@{@"title":value(item,@"Title").length ? value(item,@"Title") : date,
            @"body":text.string,@"rtfd":rtfd,@"scrivDate":date}];
    }
    return versions;
}

// Snapshot RTFD archives can acquire different file-wrapper IDs when read
// again. A snapshot's immutable contents are identified by the native date.
static BOOL sameSnapshots(BLPart *a,BLPart *b) {
    NSArray *left=a.data[@"snapshots"],*right=b.data[@"snapshots"];
    if (left.count!=right.count) return NO;
    for (NSUInteger i=0;i<left.count;i++) {
        for (NSString *key in @[@"scrivDate",@"title",@"body"])
            if (![left[i][key] isEqual:right[i][key]]) return NO;
    }
    return YES;
}

static NSDate *snapshotCapture(NSDictionary *snap) {
    id capture=snap[@"capturedAt"];
    if ([capture isKindOfClass:NSString.class]) {
        NSScanner *scan=[NSScanner scannerWithString:capture];
        double seconds=0;
        if ([scan scanDouble:&seconds] && scan.isAtEnd && isfinite(seconds) && seconds>=0 && seconds<253402000000.)
            return [NSDate dateWithTimeIntervalSince1970:floor(seconds)];
    }
    // Older breathless snapshots used the localized timestamp as their name.
    NSDateFormatter *legacy=[NSDateFormatter new];
    legacy.dateStyle=legacy.timeStyle=NSDateFormatterMediumStyle;
    return [legacy dateFromString:snap[@"title"]] ?: NSDate.date;
}
static BOOL writeSnapshots(BLPart *p,BLPart *original,BLPackage *package,NSError **error) {
    if (sameSnapshots(original,p)) return YES;
    NSString *dir=[NSString stringWithFormat:@"Snapshots/%@.snapshots/",p.uid];
    NSString *path=[dir stringByAppendingString:@"index.xml"];
    NSXMLDocument *index=package[path] ? xml(package[path],error) :
        [[NSXMLDocument alloc] initWithRootElement:[NSXMLElement elementWithName:@"Snapshots"]];
    if (!index) return NO;
    if (![index.rootElement.name isEqual:@"Snapshots"])
        return fail(error,@"This snapshot index cannot be safely updated.")!=nil;
    if (!package[path]) putAttr(index.rootElement,@"Version",@"1.0");

    NSMutableDictionary<NSString *,NSDictionary *> *before=[NSMutableDictionary dictionary], *now=[NSMutableDictionary dictionary];
    for (NSDictionary *snap in original.data[@"snapshots"]) before[snap[@"scrivDate"]]=snap;
    for (NSDictionary *snap in p.data[@"snapshots"]) {
        NSString *date=snap[@"scrivDate"];
        if (!date) continue;
        if (![date isKindOfClass:NSString.class] || !before[date] || now[date] ||
            ![before[date][@"body"] isEqual:snap[@"body"]])
            return fail(error,@"A native snapshot could not be matched to its original contents.")!=nil;
        now[date]=snap;
    }

    // Unknown, missing, duplicate and malformed records never enter before.
    // Keep their XML and payload intact, even when the user deletes every
    // visible snapshot. Reserve missing entries' filenames as well.
    NSMutableSet *reserved=[NSMutableSet set];
    for (NSXMLElement *item in [index.rootElement elementsForName:@"Snapshot"]) {
        NSString *date=value(item,@"Date"),*file=snapshotFile(package,dir,date);
        if (file) [reserved addObject:file];
        if (!before[date]) continue;
        if (!now[date]) {
            [item detach];
            [package removeObjectForKey:file];
        } else if (![now[date][@"title"] isEqual:before[date][@"title"]]) {
            ensure(item,@"Title").stringValue=now[date][@"title"];
        }
    }
    NSDateFormatter *nativeDate=[NSDateFormatter new];
    nativeDate.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    nativeDate.timeZone=[NSTimeZone timeZoneForSecondsFromGMT:0];
    nativeDate.dateFormat=@"yyyy-MM-dd HH:mm:ss Z";
    for (NSDictionary *snap in [p.data[@"snapshots"] reverseObjectEnumerator]) {
        if (snap[@"scrivDate"]) continue;
        NSAttributedString *text=decodeRTFD(snap[@"rtfd"],snap[@"body"],error);
        NSData *rtf=text ? BLScrivWriteRTF(nil,text,error) : nil;
        if (!rtf) return NO;
        NSDate *time=snapshotCapture(snap);
        NSString *date,*file;
        do {
            date=[nativeDate stringFromDate:time];
            file=snapshotFile(package,dir,date);
            if (!file) return fail(error,@"The snapshot date cannot be represented in Scrivener.")!=nil;
            time=[time dateByAddingTimeInterval:1];
        } while (package[file] || [reserved containsObject:file]);
        NSXMLElement *entry=addElement(index.rootElement,@"Snapshot");
        addElement(entry,@"Title").stringValue=snap[@"title"];
        addElement(entry,@"Date").stringValue=date;
        package[file]=rtf;
    }
    package[path]=[index XMLDataWithOptions:NSXMLNodePreserveWhitespace|NSXMLNodePreserveCDATA|NSXMLNodePreserveAttributeOrder];
    return YES;
}
