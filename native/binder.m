#import "binder.h"

@implementation BLPart
+ (instancetype)named:(NSString *)title folder:(BOOL)folder {
    BLPart *part = [BLPart new];
    part.children = [NSMutableArray array];
    part.data = [@{@"id":NSUUID.UUID.UUIDString,@"title":title,@"folder":@(folder),@"body":@"",
        @"status":folder ? @"" : @"First draft"} mutableCopy];
    return part;
}
- (NSString *)uid { return self.data[@"id"]; }
- (NSString *)title { return self.data[@"title"]; }
- (NSString *)body { return self.data[@"body"]; }
- (NSString *)role { return self.data[@"role"]; }
- (BOOL)folder { return [self.data[@"folder"] boolValue]; }
- (BOOL)asset { return self.data[@"asset"] != nil; }
- (BOOL)discarded { return [self.role isEqual:@"trash"] || self.parent.discarded; }
- (NSInteger)level { return self.parent ? self.parent.level + 1 : 0; }
- (NSString *)icon {
    return self.data[@"icon"] ?: (self.folder ? @"folder.fill" : self.asset ? @"paperclip" : @"doc.text");
}
- (void)append:(BLPart *)part {
    [self.children addObject:part];
    part.parent = self;
}
- (BOOL)moveTo:(BLPart *)parent at:(NSInteger)index {
    if (self.role || !parent || !parent.folder || !parent.parent || [self.subtree containsObject:parent]) return NO;
    NSInteger previous = [self.parent.children indexOfObjectIdenticalTo:self];
    if (index < 0) index = parent.children.count;
    if (parent == self.parent && index > previous) index--;
    if (parent == self.parent && index == previous) return NO;
    NSInteger depth = 0;
    for (BLPart *part in self.subtree) depth = MAX(depth,part.level-self.level);
    if (parent.level + depth + 1 > 32) return NO;
    [self.parent.children removeObjectIdenticalTo:self];
    [parent.children insertObject:self atIndex:MIN((NSUInteger)index,parent.children.count)];
    self.parent = parent;
    return YES;
}
- (NSArray *)subtree {
    NSMutableArray *result = [NSMutableArray arrayWithObject:self];
    for (BLPart *child in self.children) [result addObjectsFromArray:child.subtree];
    return result;
}
- (NSDictionary *)record {
    NSMutableDictionary *d = self.data.mutableCopy;
    NSMutableArray *nodes = [NSMutableArray array];
    for (BLPart *child in self.children) [nodes addObject:child.record];
    d[@"children"] = nodes;
    return d;
}
- (BLPart *)copySection {
    BLPart *copy = [BLPart named:self.title folder:self.folder];
    copy.data = self.data.mutableCopy;
    copy.data[@"id"] = NSUUID.UUID.UUIDString;
    [copy.data removeObjectsForKeys:@[@"role",@"previous",@"snapshots",@"cardX",@"cardY"]];
    for (BLPart *child in self.children) [copy append:child.copySection];
    return copy;
}
@end

static BLPart *readPart(NSDictionary *d, NSMutableSet *ids, NSInteger depth) {
    if (depth > 32 || ![d isKindOfClass:NSDictionary.class] || ![d[@"children"] isKindOfClass:NSArray.class]) return nil;
    for (NSString *key in @[@"id",@"title",@"body"]) if (![d[key] isKindOfClass:NSString.class]) return nil;
    if (![d[@"id"] length] || [ids containsObject:d[@"id"]] || (d[@"role"] && depth != 1)) return nil;
    [ids addObject:d[@"id"]];
    for (NSString *key in d) {
        if ([key isEqual:@"children"]) continue;
        if ([key isEqual:@"snapshots"]) {
            if (![d[key] isKindOfClass:NSArray.class]) return nil;
            for (NSDictionary *snap in d[key]) {
                if (![snap isKindOfClass:NSDictionary.class]) return nil;
                for (NSString *k in @[@"title",@"body",@"rtfd"]) if (![snap[k] isKindOfClass:NSString.class]) return nil;
            }
        } else if ([@[@"folder",@"exclude",@"target",@"cardX",@"cardY",@"targetUnit",@"position"] containsObject:key]) {
            if (![d[key] isKindOfClass:NSNumber.class]) return nil;
        } else if (![d[key] isKindOfClass:NSString.class]) return nil;
    }
    if (d[@"asset"] && ![d[@"extension"] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
        return nil;
    BLPart *part = [BLPart new];
    part.data = d.mutableCopy;
    [part.data removeObjectForKey:@"children"];
    part.children = [NSMutableArray array];
    if (!part.folder && [d[@"children"] count]) return nil;
    for (NSDictionary *raw in d[@"children"]) {
        BLPart *child = readPart(raw,ids,depth+1);
        if (!child) return nil;
        [part append:child];
    }
    return part;
}

@implementation BLBinder
+ (instancetype)starter {
    BLBinder *book = [BLBinder new];
    book.root = [BLPart named:@"Binder" folder:YES];
    book.options = [NSMutableDictionary dictionary];
    for (NSArray *group in @[
        @[@"Manuscript",@"draft",@"book.closed"],@[@"Characters",@"characters",@"person.2"],
        @[@"Places",@"places",@"map"],@[@"Front Matter",@"front",@"doc.on.doc"],
        @[@"Research",@"research",@"tray.full"],@[@"Notes",@"notes",@"note.text"],
        @[@"Templates",@"templates",@"square.on.square"],@[@"Trash",@"trash",@"trash"]]) {
        BLPart *node = [BLPart named:group[0] folder:YES];
        node.data[@"role"] = group[1]; node.data[@"icon"] = group[2];
        [book.root append:node];
    }
    BLPart *chapter = [BLPart named:@"Chapter One" folder:YES];
    [book.draft append:chapter];
    BLPart *scene = [BLPart named:@"Untitled Scene" folder:NO];
    [chapter append:scene];
    book.options[@"active"] = scene.uid;
    for (NSArray *row in @[
        @[@"Character sketch",@"person",@"Name\n\nRole in the story\n\nAppearance\n\nMotivation\n\nConflict\n\nHow they change\n"],
        @[@"Setting sketch",@"mappin.and.ellipse",@"Location\n\nTime\n\nAtmosphere\n\nSensory details\n\nSignificance\n"],
        @[@"Scene plan",@"text.book.closed",@"Point of view\n\nGoal\n\nObstacle\n\nTurning point\n\nOutcome\n"],
        @[@"Screenplay",@"film",@"INT. LOCATION – DAY\n\n"],
        @[@"Research paper · APA",@"graduationcap",@"Title\nAuthor\nAffiliation\n\nAbstract\n\nIntroduction\n\nMethod\n\nResults\n\nDiscussion\n\nReferences\n"],
        @[@"Essay · MLA",@"graduationcap",@"Name\nInstructor\nCourse\nDate\n\nTitle\n\n\nWorks Cited\n"]]) {
        BLPart *part = [BLPart named:row[0] folder:NO];
        part.data[@"icon"] = row[1]; part.data[@"body"] = row[2];
        [[book group:@"templates"] append:part];
    }
    return book;
}
+ (instancetype)decode:(NSString *)string {
    if (!string.length) return nil;
    NSDictionary *json = [NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    if (![json isKindOfClass:NSDictionary.class] || ![json[@"version"] isEqual:@1] ||
        ![json[@"options"] isKindOfClass:NSDictionary.class]) return nil;
    BLBinder *book = [BLBinder new];
    book.root = readPart(json[@"root"],[NSMutableSet set],0);
    if (!book.root || !book.root.folder) return nil;
    NSMutableSet *groups = [NSMutableSet set];
    for (BLPart *part in book.root.children) {
        // Scrivener also allows ordinary text documents at the binder root.
        if (!part.role && [json[@"options"][@"scrivPackage"] isKindOfClass:NSString.class]) continue;
        if (!part.role || !part.folder || [groups containsObject:part.role]) return nil;
        [groups addObject:part.role];
    }
    for (NSString *key in @[@"draft",@"templates",@"trash",@"research",@"front",@"notes",@"characters",@"places"])
        if (![groups containsObject:key]) return nil;
    book.options = [json[@"options"] mutableCopy];
    for (NSString *key in book.options) {
        id value = book.options[key];
        if ([key isEqual:@"queries"] || [key isEqual:@"history"]) {
            if (![value isKindOfClass:NSDictionary.class]) return nil;
            for (NSString *k in value) if (![value[k] isKindOfClass:[key isEqual:@"queries"] ? NSString.class : NSNumber.class]) return nil;
        } else if ([key isEqual:@"column"]) {
            // The outliner uses this value as a key into each section's text metadata.
            if (![@[@"status",@"label",@"keywords",@"collection",@"metadata"] containsObject:value]) return nil;
        } else if ([@[@"active",@"theme",@"scrivIdentifier",@"scrivPackage",@"chapterOrder",@"deadline",@"weekdays",@"glossary",@"labelColors",@"fantasyMonths",@"fantasyEras",@"productionCast",@"rounds"] containsObject:key]) {
            if (![value isKindOfClass:NSString.class]) return nil;
        } else if ([@[@"layout",@"autoBackup",@"session",@"sessionUnit",@"target",@"targetUnit"] containsObject:key]) {
            if (![value isKindOfClass:NSNumber.class]) return nil;
        } else if (![value isKindOfClass:NSString.class] && ![value isKindOfClass:NSNumber.class]) return nil;
    }
    return book;
}
- (NSString *)encoded {
    NSData *data = [NSJSONSerialization dataWithJSONObject:@{@"version":@1,@"root":self.root.record,@"options":self.options}
        options:NSJSONWritingSortedKeys error:NULL];
    return data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
}
- (BLPart *)group:(NSString *)role {
    for (BLPart *part in self.root.children) if ([part.role isEqual:role]) return part;
    return nil;
}
- (BLPart *)draft { return [self group:@"draft"]; }
- (BLPart *)trash { return [self group:@"trash"]; }
- (NSArray *)all {
    NSMutableArray *rows = [NSMutableArray array];
    for (BLPart *group in self.root.children) [rows addObjectsFromArray:group.subtree];
    return rows;
}
- (BLPart *)section:(NSString *)uid {
    for (BLPart *part in self.all) if ([part.uid isEqual:uid]) return part;
    return nil;
}
- (NSString *)searchableText {
    NSMutableArray *strings = [NSMutableArray array];
    for (BLPart *part in self.draft.subtree) if (!part.role && !part.asset) {
        if (part.title.length) [strings addObject:part.title];
        if (part.body.length) [strings addObject:part.body];
    }
    return [strings componentsJoinedByString:@"\n\n"];
}
- (NSArray *)matches:(NSString *)query {
    NSMutableArray *matches = [NSMutableArray array];
    for (BLPart *p in self.all) {
        if (p.discarded) continue;
        for (NSString *key in @[@"title",@"body",@"synopsis",@"notes",@"keywords",@"status",@"label",@"metadata",@"collection",@"footnotes",@"storyDate",@"thread",@"creator",@"published",@"pages",@"citation",@"ocr"]) {
            if ([p.data[key] localizedStandardContainsString:query]) { [matches addObject:p]; break; }
        }
    }
    return matches;
}
@end
#import "projectsheet.inc"
#import "timeline.inc"
