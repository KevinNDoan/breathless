#import "scrivener.h"
#import "importprogress.h"
#import "scrivrtf.h"
#import "editor.h"
#import <CommonCrypto/CommonDigest.h>
#import <sys/stat.h>
#import <stdio.h>
#import <zlib.h>

// The macOS SDK distributes libarchive and its manual pages without headers.
// Read ZIP members directly into memory. No untrusted path is ever extracted.
#if __has_include(<archive.h>)
#include <archive.h>
#include <archive_entry.h>
#else
struct archive;
struct archive_entry;
extern struct archive *archive_read_new(void);
extern int archive_read_support_format_zip(struct archive *);
extern int archive_read_open_filename(struct archive *, const char *, size_t);
extern int archive_read_next_header(struct archive *, struct archive_entry **);
extern const char *archive_entry_pathname(struct archive_entry *);
extern mode_t archive_entry_filetype(struct archive_entry *);
extern const char *archive_entry_hardlink(struct archive_entry *);
extern ssize_t archive_read_data(struct archive *, void *, size_t);
extern int archive_read_free(struct archive *);
#endif

typedef NSMutableDictionary<NSString *, NSData *> BLPackage;
static const NSUInteger maxBytes = 256*1024*1024;
static const NSUInteger maxFiles = 30000;
static NSFileManager *files(void) { return NSFileManager.defaultManager; }
static id fail(NSError **error, NSString *message) {
    if (error) *error=[NSError errorWithDomain:@"com.breathless.scrivener" code:1
        userInfo:@{NSLocalizedDescriptionKey:message}];
    return nil;
}
static NSData *utf8(NSString *s) { return [s dataUsingEncoding:NSUTF8StringEncoding]; }
static NSString *string(NSData *d) { return d ? [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding] : nil; }
static NSString *hashData(NSData *data) {
    unsigned char out[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes,(CC_LONG)data.length,out);
    return [[NSData dataWithBytes:out length:sizeof out] base64EncodedStringWithOptions:0];
}
static NSString *fingerprint(BLPackage *package) {
    NSMutableData *d=[NSMutableData data];
    for (NSString *key in [package.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
        if ([key.lastPathComponent isEqual:@".DS_Store"]) continue;
        [d appendData:utf8(hashData(utf8(key)))];
        [d appendData:utf8(hashData(package[key]))];
    }
    return hashData(d);
}
NSString *BLScrivenerDraftID(BLBinder *book) {
    NSMutableArray *rows=[NSMutableArray array];
    for (BLPart *p in book.all) {
        NSMutableDictionary *fields=p.data.mutableCopy;
        [fields removeObjectForKey:@"position"];
        [rows addObject:@[p.parent.uid,fields]];
    }
    NSData *data=[NSJSONSerialization dataWithJSONObject:rows options:NSJSONWritingSortedKeys error:NULL];
    return data ? hashData(data) : nil;
}
NSURL *BLScrivenerRoot(NSURL *url) {
    return [url.pathExtension.lowercaseString isEqual:@"scrivx"] ? url.URLByDeletingLastPathComponent : url;
}
static BOOL safePath(NSString *path) {
    if (![path isKindOfClass:NSString.class] || !path.length || path.isAbsolutePath ||
        [path containsString:@"\\"] || [path containsString:@":"] ||
        [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location!=NSNotFound) return NO;
    for (NSString *part in [path componentsSeparatedByString:@"/"])
        if (!part.length || [part isEqual:@"."] || [part isEqual:@".."]) return NO;
    return YES;
}
static BOOL isDirectory(NSURL *url) {
    struct stat s;
    return url.fileURL && !lstat(url.fileSystemRepresentation,&s) && S_ISDIR(s.st_mode);
}
static BOOL locked(NSString *path) {
    NSString *name=path.lastPathComponent.lowercaseString;
    return [name hasSuffix:@".lock"] || [name isEqual:@"user.lock"] ||
        [name isEqual:@"project.lockfile"] || [name isEqual:@"lockfile"];
}
static BLPackage *readFiles(NSURL *root, NSError **error) {
    if (!isDirectory(root)) return fail(error,@"Choose an available .scriv project on this Mac.");
    __block NSError *failure=nil;
    NSDirectoryEnumerator *items=[files() enumeratorAtURL:root includingPropertiesForKeys:@[] options:0
        errorHandler:^BOOL(NSURL *url,NSError *e){ (void)url; failure=e; return NO; }];
    BLPackage *package=[NSMutableDictionary dictionary];
    NSProgress *progress=BLImportProgress();
    if (progress) {
        // Count only regular files. Validate each member again when reading.
        uint64_t size=0;
        for (NSURL *url in [files() enumeratorAtURL:root includingPropertiesForKeys:@[] options:0 errorHandler:nil]) {
            if (progress.cancelled) return nil;
            struct stat meta;
            if (!lstat(url.fileSystemRepresentation,&meta) && S_ISREG(meta.st_mode)) size+=(uint64_t)meta.st_size;
            if (size>maxBytes) break;
        }
        progress.totalUnitCount=(int64_t)MIN(size,maxBytes)+1;
    }
    NSUInteger total=0;
    for (NSURL *url in items) {
        if (progress.cancelled) return nil;
        // NSFileManager normalizes parent aliases such as /var and
        // /private/var. Use the enumerator's depth, not prefix byte length.
        NSUInteger level=items.level;
        NSArray *components=url.pathComponents;
        if (level<1 || level>=components.count) return fail(error,@"Couldn’t determine the project’s internal paths.");
        NSString *path=[[components subarrayWithRange:NSMakeRange(components.count-level,level)] componentsJoinedByString:@"/"];
        struct stat st;
        if (!safePath(path) || lstat(url.fileSystemRepresentation,&st))
            return fail(error,@"Couldn’t read every file in this project. Download the complete package first.");
        if (locked(path)) return fail(error,@"Close the project in Scrivener before continuing. A lock or recovery file is present.");
        if (S_ISDIR(st.st_mode)) continue;
        if (!S_ISREG(st.st_mode)) return fail(error,@"This project contains linked files. Embed the research in Scrivener before opening it here.");
        if (package.count>=maxFiles || (uint64_t)st.st_size>maxBytes-total)
            return fail(error,@"This project exceeds the 256 MB or 30,000 file import limit.");
        NSData *bytes=BLReadImportBytes(url,path,maxBytes-total,error);
        if (!bytes) return nil;
        total+=bytes.length;
        if (total>maxBytes) return fail(error,@"This project exceeds the 256 MB import limit.");
        package[path]=bytes;
    }
    if (failure) { if (error) *error=failure; return nil; }
    return package;
}

static BOOL matches(BLPackage *current, NSString *expected, NSError **error) {
    if (!current) return NO;
    if ([fingerprint(current) isEqual:expected]) return YES;
    fail(error,@"This project has changed in another app. Export your draft as a new .scriv copy or reopen the updated project.");
    return NO;
}
BOOL BLScrivenerMatches(NSURL *url, NSString *expected, NSError **error) {
    return matches(readFiles(url,error),expected,error);
}

// The package snapshot travels with the manuscript, including unknown files,
// styles, compile settings, indexes, research and annotations. Size-limit
// decompression even when the .manuscript came from someone else.
static NSString *pack(BLPackage *package, NSError **error) {
    NSData *raw=[NSPropertyListSerialization dataWithPropertyList:package format:NSPropertyListBinaryFormat_v1_0 options:0 error:error];
    if (!raw) return nil;
    if (raw.length>maxBytes+16*1024*1024) return fail(error,@"The project snapshot is too large.");
    uint32_t n=htonl((uint32_t)raw.length);
    uLongf length=compressBound(raw.length);
    NSMutableData *out=[NSMutableData dataWithLength:length+4];
    memcpy(out.mutableBytes,&n,4);
    if (compress2((Bytef *)out.mutableBytes+4,&length,raw.bytes,raw.length,Z_BEST_SPEED)!=Z_OK)
        return fail(error,@"Couldn’t preserve the Scrivener package.");
    out.length=length+4;
    return [out base64EncodedStringWithOptions:0];
}
static BLPackage *unpack(NSString *encoded, NSError **error) {
    if (![encoded isKindOfClass:NSString.class]) return fail(error,@"Missing Scrivener source.");
    NSData *bytes=[[NSData alloc] initWithBase64EncodedString:encoded options:0];
    NSString *invalid=@"This embedded Scrivener package is damaged. Restore an earlier version.";
    if (bytes.length<5) return fail(error,invalid);
    uint32_t n; memcpy(&n,bytes.bytes,4);
    uLongf len=ntohl(n);
    if (!len || len>maxBytes+16*1024*1024) return fail(error,invalid);
    NSMutableData *data=[NSMutableData dataWithLength:len];
    if (uncompress(data.mutableBytes,&len,(const Bytef *)bytes.bytes+4,bytes.length-4)!=Z_OK || len!=data.length)
        return fail(error,invalid);
    NSDictionary *raw=[NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:error];
    if (![raw isKindOfClass:NSDictionary.class] || raw.count>maxFiles) return fail(error,invalid);
    NSUInteger total=0;
    for (NSString *path in raw) {
        if (!safePath(path) || locked(path) || ![raw[path] isKindOfClass:NSData.class]) return fail(error,invalid);
        total+=[raw[path] length];
        if (total>maxBytes) return fail(error,invalid);
    }
    return raw.mutableCopy;
}
static NSString *manifest(BLPackage *package,NSError **error) {
    NSString *found=nil;
    for (NSString *key in package) {
        if ([key containsString:@"/"] || ![key.pathExtension.lowercaseString isEqual:@"scrivx"] || [key hasPrefix:@"._"]) continue;
        if (found) return fail(error,@"There are multiple .scrivx binders in this project. Open it in Scrivener to resolve the conflict first.");
        found=key;
    }
    return found ?: fail(error,@"No .scrivx binder was found. Choose the complete .scriv package.");
}
static NSXMLDocument *xml(NSData *bytes,NSError **error) {
    if (!bytes.length || [bytes rangeOfData:utf8(@"<!DOCTYPE") options:0 range:NSMakeRange(0,bytes.length)].location!=NSNotFound)
        return fail(error,@"The project XML is missing or contains an unsupported document declaration.");
    NSXMLDocument *doc=[[NSXMLDocument alloc] initWithData:bytes options:
        NSXMLNodeLoadExternalEntitiesNever|NSXMLNodePreserveWhitespace|NSXMLNodePreserveCDATA|NSXMLNodePreserveAttributeOrder error:error];
    if (doc.DTD) return fail(error,@"This project has an unsupported XML document type.");
    return doc;
}
static NSXMLElement *child(NSXMLElement *p,NSString *s) { return [p elementsForName:s].firstObject; }
static NSXMLElement *addElement(NSXMLElement *p,NSString *name) {
    NSXMLElement *e=[NSXMLElement elementWithName:name]; [p addChild:e]; return e;
}
static NSXMLElement *ensure(NSXMLElement *p,NSString *s) { return child(p,s) ?: addElement(p,s); }
static NSString *attr(NSXMLElement *e,NSString *key) { return [e attributeForName:key].stringValue; }
static void putAttr(NSXMLElement *e,NSString *key,NSString *v) {
    if ([e attributeForName:key]) [e attributeForName:key].stringValue=v;
    else [e addAttribute:[NSXMLNode attributeWithName:key stringValue:v]];
}
static NSString *value(NSXMLElement *e,NSString *key) { return child(e,key).stringValue ?: @""; }
static NSString *uid(NSXMLElement *e) { return attr(e,@"UUID"); }
static BOOL validID(NSString *s) { return s.length==36 && [[NSUUID alloc] initWithUUIDString:s]!=nil; }
static NSString *base(NSString *id_) { return [NSString stringWithFormat:@"Files/Data/%@/",id_]; }
static NSString *timestamp(NSDate *date) {
    NSDateFormatter *f=[NSDateFormatter new]; f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    f.dateFormat=@"yyyy-MM-dd HH:mm:ss Z"; return [f stringFromDate:date];
}
static NSXMLDocument *readBinder(BLPackage *package, NSError **error) {
    NSString *name=manifest(package,error);
    if (!name) return nil;
    NSXMLDocument *doc=xml(package[name],error);
    if (!doc) return nil;
    NSXMLElement *root=doc.rootElement;
    if (![root.name isEqual:@"ScrivenerProject"] || ![attr(root,@"Version") isEqual:@"2.0"] || !child(root,@"Binder"))
        return fail(error,@"Choose a Scrivener 3 project. For an older project, upgrade a copy in Scrivener first.");
    return doc;
}
static NSString *encodeRTFD(NSAttributedString *text,NSError **error) {
    if (!text.length) return @"";
    NSFileWrapper *wrapper=[text fileWrapperFromRange:NSMakeRange(0,text.length)
        documentAttributes:@{NSDocumentTypeDocumentAttribute:NSRTFDTextDocumentType} error:error];
    return [wrapper.serializedRepresentation base64EncodedStringWithOptions:0];
}
static NSAttributedString *decodeRTFD(NSString *archive,NSString *body,NSError **error) {
    if (!archive.length) return [[NSAttributedString alloc] initWithString:body ?: @""];
    BLWritingView *view=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,600,500)];
    if (![view loadBody:body archive:archive]) return fail(error,@"The section’s formatting could not be read.");
    return [view.textStorage copy];
}
static NSString *baseline(BLPart *p) {
    return [hashData(utf8(p.body)) stringByAppendingString:hashData(utf8(p.data[@"rtfd"]))];
}
static NSString *kindForRole(NSString *role) {
    return role ? @{@"draft":@"DraftFolder",@"research":@"ResearchFolder",@"trash":@"TrashFolder"}[role] : nil;
}
static NSString *roleFor(NSXMLElement *node,NSXMLElement *root) {
    NSString *type=attr(node,@"Type");
    if ([type isEqual:@"DraftFolder"]) return @"draft";
    if ([type isEqual:@"ResearchFolder"]) return @"research";
    if ([type isEqual:@"TrashFolder"]) return @"trash";
    if ([uid(node) isEqual:value(root,@"TemplateFolderUUID")]) return @"templates";
    if (![type isEqual:@"Folder"]) return nil;
    return @{@"characters":@"characters",@"places":@"places",@"front matter":@"front",@"notes":@"notes",
        @"templates":@"templates",@"template sheets":@"templates"}[value(node,@"Title").lowercaseString];
}
static NSArray *namedValues(NSXMLElement *root, NSString *kind) {
    NSXMLElement *settings=child(root,[kind stringByAppendingString:@"Settings"]);
    return [child(settings,[kind isEqual:@"Label"] ? @"Labels" : @"StatusItems") elementsForName:kind];
}
static NSString *lookup(NSXMLElement *root, NSString *kind, NSString *key) {
    if (!key.length || [key isEqual:@"-1"]) return @"";
    for (NSXMLElement *e in namedValues(root,kind)) if ([attr(e,@"ID") isEqual:key]) return e.stringValue;
    return @"";
}
static NSString *assignValue(NSXMLElement *root,NSString *kind,NSString *name) {
    if (!name.length) return @"-1";
    NSInteger highest=0;
    for (NSXMLElement *e in namedValues(root,kind)) {
        highest=MAX(highest,attr(e,@"ID").integerValue);
        if ([name caseInsensitiveCompare:e.stringValue]==NSOrderedSame) return attr(e,@"ID");
    }
    BOOL label=[kind isEqual:@"Label"];
    NSXMLElement *group=ensure(root,[kind stringByAppendingString:@"Settings"]);
    NSXMLElement *e=addElement(ensure(group,label ? @"Labels" : @"StatusItems"),kind);
    putAttr(e,@"ID",@(highest+1).stringValue);
    if (label) putAttr(e,@"Color",@"0.56 0.73 0.92");
    e.stringValue=name;
    return attr(e,@"ID");
}


#import "scrivsnapshots.inc"
static NSString *customFields(NSXMLElement *root,NSXMLElement *meta) {
    NSMutableArray *fields=[NSMutableArray array];
    for (NSXMLElement *item in [child(meta,@"CustomMetaData") elementsForName:@"MetaDataItem"]) {
        NSString *key=value(item,@"FieldID"),*title=key;
        for (NSXMLElement *field in [child(root,@"CustomMetaDataSettings") elementsForName:@"MetaDataField"]) {
            if ([key isEqual:attr(field,@"ID")] && value(field,@"Title").length) title=value(field,@"Title");
        }
        if (title.length) [fields addObject:[NSString stringWithFormat:@"%@  %@",title,value(item,@"Value")]];
    }
    return [fields componentsJoinedByString:@"\n"];
}
#import "scrivfields.inc"

static BOOL same(id a,id b) { return a==b || [a isEqual:b]; }
// Read recognized comment records into a display-only index. The XML and the
// RTF fields that own these identifiers always stay in the original package.
static NSString *annotationIndex(NSData *data) {
    if (!data.length || data.length>8*1024*1024) return nil;
    NSXMLDocument *doc=xml(data,NULL);
    if (!doc) return nil;
    NSMutableDictionary *map=[NSMutableDictionary dictionary];
    for (NSXMLElement *item in [doc nodesForXPath:@"//*[local-name()='Comment' or local-name()='Footnote' or local-name()='Annotation']" error:NULL]) {
        NSString *key=uid(item) ?: attr(item,@"ID") ?: attr(item,@"Id") ?: attr(item,@"Identifier") ?: value(item,@"ID");
        if (!key.length) key=value(item,@"UUID");
        if (!key.length) continue;
        NSString *raw=nil;
        for (NSString *name in @[@"Text",@"Content",@"RTF",@"Data",@"Body"]) if (child(item,name)) { raw=value(item,name); break; }
        raw=[(raw ?: item.stringValue) stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!raw.length) continue;
        NSData *rtf=nil;
        if ([raw hasPrefix:@"{\\rtf"]) rtf=[raw dataUsingEncoding:NSUTF8StringEncoding];
        if ([raw hasPrefix:@"e1xydG"]) rtf=[[NSData alloc] initWithBase64EncodedString:raw options:NSDataBase64DecodingIgnoreUnknownCharacters];
        if (rtf) raw=BLScrivReadRTF(rtf,NULL).string;
        if (raw.length) map[[key.lowercaseString stringByReplacingOccurrencesOfString:@"scrivcmt://" withString:@""]]=raw;
    }
    return map.count ? [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:map options:NSJSONWritingSortedKeys error:NULL]
        encoding:NSUTF8StringEncoding] : nil;
}

static BLPart *readSection(NSXMLElement *node, NSXMLElement *root, BLPackage *package,
                           NSMutableSet *ids, NSInteger depth, NSError **error) {
    if (BLImportProgress().cancelled) return nil;
    NSString *key=uid(node),*type=attr(node,@"Type");
    if (depth>32 || !validID(key) || [ids containsObject:key.uppercaseString] || !type.length)
        return fail(error,@"The Scrivener binder has invalid or duplicate section IDs, or is nested too deeply.");
    [ids addObject:key.uppercaseString];
    NSArray *children=[child(node,@"Children") elementsForName:@"BinderItem"];
    BOOL folder=[type hasSuffix:@"Folder"] || children.count;
    NSString *title=value(node,@"Title");
    BLPart *p=[BLPart named:title.length ? title : @"Untitled" folder:folder];
    NSMutableDictionary *d=p.data;
    d[@"id"]=key;
    NSXMLElement *meta=child(node,@"MetaData");
    d[@"label"]=lookup(root,@"Label",value(meta,@"LabelID"));
    d[@"status"]=lookup(root,@"Status",value(meta,@"StatusID"));
    d[@"metadata"]=customFields(root,meta);
    BLReadScrivFields(p,node,root);
    if ([value(meta,@"IncludeInCompile").lowercaseString isEqual:@"no"]) d[@"exclude"]=@YES;
    NSString *dir=base(key);
    NSString *ext=value(meta,@"FileExtension");
    NSData *rtf=package[[dir stringByAppendingString:@"content.rtf"]];
    if (rtf.length) {
        NSAttributedString *text=BLScrivReadRTF(rtf,error);
        if (!text) return nil;
        NSString *rtfd=encodeRTFD(text,error);
        if (!rtfd) return nil;
        d[@"rtfd"]=rtfd; d[@"body"]=text.string;
    } else if (![type isEqual:@"Text"] && ![type hasSuffix:@"Folder"]) {
        if (!ext.length && [@[@"PDF",@"WebArchive"] containsObject:type]) ext=type.lowercaseString;
        NSString *media=[[dir stringByAppendingString:@"content"] stringByAppendingPathExtension:ext];
        if (ext.length && !package[media]) {
            for (NSString *path in package) if ([media caseInsensitiveCompare:path]==NSOrderedSame) {
                media=path; break;
            }
        }
        if (ext.length && safePath(ext) && ![ext containsString:@"/"] && package[media]) {
            d[@"asset"]=[package[media] base64EncodedStringWithOptions:0]; d[@"extension"]=ext.lowercaseString;
        } else {
            // Unrecognized binder types are still kept as their original XML and files.
            d[@"scrivOpaque"]=type;
        }
    }
    NSString *annotations=annotationIndex(package[[dir stringByAppendingString:@"content.comments"]]);
    if (annotations) d[@"scrivComments"]=annotations;
    NSData *notes=package[[dir stringByAppendingString:@"notes.rtf"]];
    if (notes.length) {
        NSAttributedString *text=BLScrivReadRTF(notes,error);
        if (!text) return nil;
        d[@"notes"]=text.string;
    }
    NSData *syn=package[[dir stringByAppendingString:@"synopsis.txt"]];
    if (syn) {
        NSString *s=string(syn);
        if (!s) return fail(error,@"A synopsis is not valid UTF-8. Resave the project in Scrivener before importing.");
        d[@"synopsis"]=s;
    }
    NSArray *snaps=snapshotsFor(package,key);
    if (snaps.count) d[@"snapshots"]=snaps;
    d[@"scrivBaseline"]=baseline(p);
    for (NSXMLElement *nested in children) {
        BLPart *c=readSection(nested,root,package,ids,depth+1,error);
        if (!c) return nil;
        [p append:c];
    }
    return p;
}
static NSArray *localFields(NSDictionary *a, NSDictionary *b) {
    NSMutableArray *keys=[@[@"keywords",@"collection",@"metadata",@"footnotes",@"target",@"targetUnit",@"cardX",@"cardY",@"icon",@"cast",@"places",@"storyDate",@"thread",@"creator",@"published",@"pages",@"citation",@"cues",
        @"viewpoint",@"plotBeat",@"tension",@"promise",@"clue",@"resolved",@"sceneTime",@"sceneDuration",@"fictionDate",
        @"memoryDate",@"learns",@"depends",@"spoiler",@"aliases",@"whereCast",@"whereProps",@"whereChoices",@"castChecked",
        @"propsChecked",@"decisionsChecked",@"productionNumber",@"scansion",@"evidence",@"webCapture",@"articleBody",@"captured",@"sourceAddress",
        @"assessment",@"reliability",@"rights",@"expires",@"confidential",@"transcript",@"originalScan",@"pinMap",@"pinX",@"pinY"] mutableCopy];
    for (NSDictionary *record in @[a ?: @{},b ?: @{}])
        for (NSString *key in record) if ([key hasPrefix:@"relation."] && ![keys containsObject:key]) [keys addObject:key];
    return keys;
}
static NSString *const sidecar=@"Settings/breathless-manuscript-v1.json";
static void restoreExtras(BLBinder *book,BLPackage *package) {
    if (!package[sidecar]) return;
    NSDictionary *extra=[NSJSONSerialization JSONObjectWithData:package[sidecar] options:0 error:NULL];
    if (![extra isKindOfClass:NSDictionary.class] || ![extra[@"format"] isEqual:@"breathless-1"]) return;
    for (BLPart *p in book.all) {
        NSDictionary *props=extra[p.uid];
        if (![props isKindOfClass:NSDictionary.class]) continue;
        for (NSString *field in localFields(props,nil)) {
            Class cls=[@[@"target",@"targetUnit",@"cardX",@"cardY"] containsObject:field] ? NSNumber.class : NSString.class;
            // A change made later in Scrivener always wins over a local representation.
            id native=props[[@"native:" stringByAppendingString:field]];
            if (native && !same(native,p.data[field] ?: @"")) continue;
            if ([props[field] isKindOfClass:cls]) p.data[field]=props[field];
        }
    }
}
static BLBinder *importBinder(BLPackage *package,NSXMLElement *root,NSError **error) {
    BLBinder *book=BLBinder.starter;
    NSArray *groups=book.root.children.copy;
    [book.root.children removeAllObjects];
    NSMutableSet *ids=[NSMutableSet set],*roles=[NSMutableSet set];
    for (NSXMLElement *node in [child(root,@"Binder") elementsForName:@"BinderItem"]) {
        BLPart *part=readSection(node,root,package,ids,1,error);
        if (!part) return nil;
        NSString *role=roleFor(node,root);
        if (part.folder && role && ![roles containsObject:role]) {
            [roles addObject:role];
            part.data[@"role"]=role;
            for (BLPart *g in groups) if ([g.role isEqual:role]) part.data[@"icon"]=g.icon;
        } else if (kindForRole(role)) return fail(error,@"A special Scrivener folder is duplicated or malformed.");
        [book.root append:part];
    }
    if (!book.draft || !book.trash || ![book group:@"research"])
        return fail(error,@"This Scrivener project is missing a Draft, Research or Trash folder.");
    BLPart *trash=book.trash;
    BOOL trashLast=book.root.children.lastObject==trash;
    if (trashLast) [book.root.children removeLastObject];
    for (BLPart *group in groups) if (![roles containsObject:group.role]) {
        [group.children removeAllObjects]; group.data[@"scrivVirtual"]=group.title;
        [book.root append:group]; // Local destinations stay out of the native binder until used.
    }
    if (trashLast) [book.root append:trash];
    for (BLPart *p in book.draft.subtree) if (!p.folder && !p.asset) { book.options[@"active"]=p.uid; break; }
    if (![ids containsObject:[book.options[@"active"] uppercaseString]]) book.options[@"active"]=book.draft.uid;
    restoreExtras(book,package);
    return book;
}
static BLBinder *openPackage(BLPackage *package,NSString **signature,NSError **error) {
    @try {
        NSXMLDocument *doc=package ? readBinder(package,error) : nil;
        if (!doc) return nil;
        BLBinder *book=importBinder(package,doc.rootElement,error);
        if (!book) return nil;
        NSString *template=pack(package,error);
        if (!template) return nil;
        book.options[@"scrivPackage"]=template;
        book.options[@"scrivIdentifier"]=attr(doc.rootElement,@"Identifier") ?: @"";
        NSUInteger size=0;
        for (NSData *file in package.allValues) size+=file.length;
        book.options[@"scrivBytes"]=@(size);
        if (signature) *signature=fingerprint(package);
        return book;
    } @catch (NSException *e) {
        (void)e; return fail(error,@"This project couldn’t be read safely. Your original files are unchanged.");
    }
}


BLBinder *BLReadScrivener(NSURL *url,NSString **signature,NSError **error) {
    NSURL *root=BLScrivenerRoot(url);
    if (![root.pathExtension.lowercaseString isEqual:@"scriv"]) return fail(error,@"Choose a complete .scriv project.");
    BLPackage *members=readFiles(root,error);
    NSProgress *progress=BLImportProgress();
    if (!members || progress.cancelled) return nil;
    progress.localizedDescription=@"Reading binder and formatting";
    BLBinder *book=openPackage(members,signature,error);
    if (book) progress.completedUnitCount=progress.totalUnitCount;
    return progress.cancelled ? nil : book;
}

static BOOL keep(BLPart *p) {
    if (!p.data[@"scrivVirtual"] || p.children.count || p.body.length ||
        !same(p.title,p.data[@"scrivVirtual"]) || [p.data[@"snapshots"] count]) return YES;
    for (NSString *field in @[@"notes",@"synopsis",@"status",@"label",@"keywords",@"collection",@"metadata",@"footnotes"])
        if ([p.data[field] length]) return YES;
    return [p.data[@"target"] integerValue] || [p.data[@"exclude"] boolValue];
}
static BOOL sameTree(NSXMLElement *parent,BLPart *part) {
    NSArray *children=[parent elementsForName:@"BinderItem"];
    NSUInteger i=0;
    for (BLPart *p in part.children) if (keep(p)) {
        if (i>=children.count || !same(uid(children[i]),p.uid) || !sameTree(child(children[i],@"Children"),p)) return NO;
        i++;
    }
    return children.count==i;
}
static NSString *assetKind(NSString *ext) {
    if ([ext isEqual:@"pdf"]) return @"PDF";
    if ([@[@"mp3",@"m4a",@"wav",@"aiff",@"aac",@"flac"] containsObject:ext]) return @"Sound";
    if ([@[@"mp4",@"mov",@"m4v"] containsObject:ext]) return @"Movie";
    if ([@[@"jpeg",@"png",@"tiff",@"webp",@"gif",@"heic",@"jpg",@"tif",@"bmp"] containsObject:ext]) return @"Image";
    return @"Other";
}
static void attachSections(NSXMLElement *parent,BLPart *part,NSMutableDictionary *nodes) {
    for (BLPart *p in part.children) if (keep(p)) {
        NSXMLElement *item=nodes[p.uid];
        if (!item) {
            item=[NSXMLElement elementWithName:@"BinderItem"];
            nodes[p.uid]=item;
            putAttr(item,@"UUID",p.uid);
            putAttr(item,@"Type",kindForRole(p.role) ?: (p.asset ? assetKind(p.data[@"extension"]) : p.folder ? @"Folder" : @"Text"));
            putAttr(item,@"Created",timestamp(NSDate.date));
        }
        [parent addChild:item];
        if (p.children.count) attachSections(ensure(item,@"Children"),p,nodes);
        else if (!child(item,@"Children").childCount) [child(item,@"Children") detach];
    }
}
static BOOL rewriteText(BLPart *p,BLPart *original,BLPackage *package,NSError **error) {
    NSString *dir=base(p.uid),*main=[dir stringByAppendingString:@"content.rtf"];
    if (p.asset) {
        if (original && (!same(original.data[@"asset"],p.data[@"asset"]) || !same(original.data[@"extension"],p.data[@"extension"])))
            return fail(error,@"To replace embedded research, add the new file as a separate item.")!=nil;
        if (!original) {
            NSString *ext=p.data[@"extension"];
            NSData *asset=[[NSData alloc] initWithBase64EncodedString:p.data[@"asset"] options:0];
            if (!ext.length || [ext containsString:@"/"] || !safePath(ext) || !asset)
                return fail(error,@"An attachment is missing or has an invalid extension.")!=nil;
            package[[[dir stringByAppendingString:@"content"] stringByAppendingPathExtension:ext]]=asset;
        }
    } else if (original ? !same(p.data[@"scrivBaseline"],baseline(p)) || !same(original.body,p.body) : p.body.length || [p.data[@"rtfd"] length]) {
        if (p.data[@"scrivOpaque"]) return fail(error,@"This research item can only be edited in Scrivener.")!=nil;
        NSAttributedString *edited=decodeRTFD(p.data[@"rtfd"],p.body,error);
        if (!edited) return NO;
        NSAttributedString *old=original ? decodeRTFD(original.data[@"rtfd"],original.body,error) : nil;
        if (original && !old) return NO;
        NSData *data=package[main].length ? BLScrivUpdateRTF(package[main],old,edited,error) : BLScrivWriteRTF(nil,edited,error);
        if (!data) return NO;
        package[main]=data;
    }
    NSString *notes=[dir stringByAppendingString:@"notes.rtf"];
    NSString *before=original.data[@"notes"] ?: @"",*after=p.data[@"notes"] ?: @"";
    if (!same(before,after)) {
        NSData *data=BLScrivUpdateNotes(package[notes],before,after,error);
        if (!data) return NO;
        package[notes]=data;
    }
    NSString *syn=p.data[@"synopsis"] ?: @"";
    if (!same(original.data[@"synopsis"] ?: @"",syn)) package[[dir stringByAppendingString:@"synopsis.txt"]]=utf8(syn);
    return writeSnapshots(p,original,package,error);
}
static BOOL rewriteMeta(BLPart *p,BLPart *old,NSXMLElement *node,NSXMLElement *root) {
    BOOL changed=BLWriteScrivFields(p,old,node,root);
    if (!old || !same(p.title,old.title)) {
        NSXMLElement *title=child(node,@"Title");
        if (!title) {
            title=[NSXMLElement elementWithName:@"Title"]; [node insertChild:title atIndex:0];
        }
        title.stringValue=p.title;
        changed=YES;
    }
    if (!old || [p.data[@"exclude"] boolValue]!=[old.data[@"exclude"] boolValue]) {
        ensure(ensure(node,@"MetaData"),@"IncludeInCompile").stringValue=[p.data[@"exclude"] boolValue] ? @"No" : @"Yes";
        changed=YES;
    }
    if (!old && p.asset) ensure(ensure(node,@"MetaData"),@"FileExtension").stringValue=p.data[@"extension"];
    for (NSString *kind in @[@"Label",@"Status"]) {
        NSString *field=kind.lowercaseString;
        NSString *s=p.data[field] ?: @"";
        if (same(s,old.data[field] ?: @"")) continue;
        ensure(ensure(node,@"MetaData"),[kind stringByAppendingString:@"ID"]).stringValue=assignValue(root,kind,s);
        changed=YES;
    }
    return changed;
}
static NSXMLDocument *newManifest(void) {
    NSXMLElement *root=[NSXMLElement elementWithName:@"ScrivenerProject"];
    putAttr(root,@"Version",@"2.0"); putAttr(root,@"Identifier",NSUUID.UUID.UUIDString);
    putAttr(root,@"Creator",@"breathless"); putAttr(root,@"Device",@"Mac");
    addElement(root,@"Binder");
    NSXMLDocument *doc=[[NSXMLDocument alloc] initWithRootElement:root]; doc.version=@"1.0"; doc.characterEncoding=@"UTF-8";
    return doc;
}
static BLPackage *buildPackage(BLBinder *book,NSString *name,NSError **error) {
    NSString *saved=book.options[@"scrivPackage"];
    BLPackage *package=saved ? unpack(saved,error) : [NSMutableDictionary dictionary];
    if (!package) return nil;
    NSXMLDocument *doc=saved ? readBinder(package,error) : newManifest();
    if (!doc) return nil;
    NSXMLElement *root=doc.rootElement,*binder=child(root,@"Binder");
    BLBinder *prior=saved ? importBinder(package,root,error) : nil;
    if (saved && !prior) return nil;
    NSMutableDictionary *originals=[NSMutableDictionary dictionary],*nodes=[NSMutableDictionary dictionary];
    for (BLPart *p in prior.all) originals[p.uid]=p;
    NSMutableSet *all=[NSMutableSet set];
    for (BLPart *p in book.all) {
        if (!validID(p.uid) || [all containsObject:p.uid.uppercaseString])
            return fail(error,@"The project contains an invalid or repeated section ID.");
        [all addObject:p.uid.uppercaseString];
    }
    for (NSXMLElement *node in [binder nodesForXPath:@".//BinderItem" error:NULL]) nodes[uid(node)]=node;
    BOOL changed=!sameTree(binder,book.root);
    if (changed) {
        // Reparent the original elements, retaining unknown attributes and children.
        for (NSXMLElement *node in nodes.allValues) [node detach];
        attachSections(binder,book.root,nodes);
    }
    if (!saved) {
        package[@"Files/version.txt"]=utf8(@"23");
        ensure(root,@"TemplateFolderUUID").stringValue=[book group:@"templates"].uid;
    }
    NSMutableDictionary *extras=[NSMutableDictionary dictionary];
    BOOL extrasChanged=NO;
    if (package[sidecar]) {
        id oldExtra=[NSJSONSerialization JSONObjectWithData:package[sidecar] options:0 error:NULL];
        if ([oldExtra isKindOfClass:NSDictionary.class] && [oldExtra[@"format"] isEqual:@"breathless-1"])
            [extras addEntriesFromDictionary:oldExtra];
    }
    for (BLPart *p in book.all) {
        if (!keep(p)) continue;
        BLPart *old=originals[p.uid];
        NSXMLElement *node=nodes[p.uid];
        if (!node) return fail(error,@"A section couldn’t be matched to its native binder item.");
        if (p.asset && [book.draft.subtree containsObject:p] && !old.asset)
            return fail(error,@"Move media attachments out of the draft into Research before exporting to Scrivener.");
        NSError *why=nil;
        if (!rewriteText(p,old,package,&why))
            return fail(error,[NSString stringWithFormat:@"“%@” couldn’t be saved. %@",p.title,
                why.localizedDescription ?: @"The original project is unchanged."]);
        BOOL modified=rewriteMeta(p,old,node,root) || !same(old.body,p.body) ||
            !same(old.data[@"notes"],p.data[@"notes"]) || !same(old.data[@"synopsis"],p.data[@"synopsis"]) ||
            !sameSnapshots(old,p);
        if (old && !same(p.data[@"scrivBaseline"],baseline(p))) modified=YES;
        if (modified) { putAttr(node,@"Modified",timestamp(NSDate.date)); changed=YES; }
        BLPart *native=nil;
        for (NSString *field in localFields(p.data,old.data)) {
            id v=p.data[field];
            if (same(old.data[field],v) || (!old && [field isEqual:@"icon"] && p.role)) continue;
            NSMutableDictionary *info=[extras[p.uid] isKindOfClass:NSDictionary.class] ? [extras[p.uid] mutableCopy] : [NSMutableDictionary dictionary];
            if ([@[@"keywords",@"collection",@"metadata"] containsObject:field]) {
                if (!native) {
                    native=[BLPart named:@"" folder:NO];
                    native.data[@"metadata"]=customFields(root,child(node,@"MetaData"));
                    BLReadScrivFields(native,node,root);
                }
                NSString *key=[@"native:" stringByAppendingString:field];
                NSString *written=native.data[field] ?: @"";
                if (same(v ?: @"",written)) {
                    if (!info[field] && !info[key]) continue;
                    [info removeObjectForKey:key];
                    [info removeObjectForKey:field];
                } else {
                    info[key]=written;
                    info[field]=v ?: @"";
                }
            } else if (v) info[field]=v;
            else [info removeObjectForKey:field];
            if (info.count) extras[p.uid]=info;
            else [extras removeObjectForKey:p.uid];
            extrasChanged=YES;
        }
    }
    if (extrasChanged) {
        if (package[sidecar] && !extras[@"format"]) return fail(error,@"A settings file with the same name already exists in this project.");
        extras[@"format"]=@"breathless-1";
        NSData *data=[NSJSONSerialization dataWithJSONObject:extras options:NSJSONWritingSortedKeys error:error];
        if (!data) return nil;
        package[sidecar]=data;
    }
    NSString *oldName=saved ? manifest(package,error) : nil;
    NSData *bytes=oldName ? package[oldName] : nil;
    if (changed) {
        putAttr(root,@"Modified",timestamp(NSDate.date)); putAttr(root,@"ModID",NSUUID.UUID.UUIDString);
        bytes=[doc XMLDataWithOptions:NSXMLNodePreserveWhitespace|NSXMLNodePreserveCDATA|NSXMLNodePreserveAttributeOrder];
        if (!xml(bytes,error)) return nil;
        // Derived search/display data must be regenerated from edited text.
        [package removeObjectsForKeys:@[@"Files/search.indexes",@"QuickLook/Preview.html",@"QuickLook/Thumbnail.jpg"]];
    }
    if (!name) name=oldName;
    if (oldName) [package removeObjectForKey:oldName];
    if (!bytes || !safePath(name) || [name containsString:@"/"]) return fail(error,@"Choose a valid project filename.");
    package[name]=bytes;
    return package;
}

static BOOL writeStage(BLPackage *package,NSURL *stage,NSError **error) {
    if (![files() createDirectoryAtURL:stage withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    for (NSString *path in package) {
        if (!safePath(path)) { fail(error,@"Invalid file path in the Scrivener package."); return NO; }
        NSURL *url=[stage URLByAppendingPathComponent:path];
        if (![files() createDirectoryAtURL:url.URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:error] ||
            ![package[path] writeToURL:url options:NSDataWritingWithoutOverwriting error:error]) return NO;
    }
    for (NSString *path in @[@"Files/Data",@"Settings"])
        if (![files() createDirectoryAtURL:[stage URLByAppendingPathComponent:path] withIntermediateDirectories:YES attributes:nil error:error]) return NO;
    return YES;
}

// Validate what actually reached disk before the original can be replaced.
static BOOL verifyContents(BLPackage *filesOnDisk, BLBinder *book, NSError **error) {
    NSXMLDocument *doc=readBinder(filesOnDisk,error);
    BLBinder *roundtrip=doc ? importBinder(filesOnDisk,doc.rootElement,error) : nil;
    if (!roundtrip) return NO;
    if (!sameTree(child(doc.rootElement,@"Binder"),book.root)) {
        fail(error,@"The saved binder structure differs from the draft. The original is unchanged.");
        return NO;
    }
    NSMutableDictionary *parts=[NSMutableDictionary dictionary];
    for (BLPart *q in roundtrip.all) parts[q.uid]=q;
    for (BLPart *p in book.all) if (keep(p)) {
        BLPart *q=parts[p.uid];
        for (NSString *field in @[@"title",@"body",@"synopsis",@"notes",@"asset"]) {
            NSString *v=p.data[field] ?: @"";
            if ([field isEqual:@"title"] && !v.length) v=@"Untitled";
            if (q && same(v,q.data[field] ?: @"")) continue;
            fail(error,[NSString stringWithFormat:@"Couldn’t verify the %@ for “%@”. The original is unchanged.",field,p.title]);
            return NO;
        }
    }
    return YES;
}
NSString *BLWriteScrivener(BLBinder *book,NSURL *url,NSString *expected,NSURL **backup,NSError **error) {
    if (backup) *backup=nil;
    if (!book || !url.isFileURL || ![url.pathExtension.lowercaseString isEqual:@"scriv"])
        return fail(error,@"Choose a project name ending in .scriv.");
    NSURL *parent=url.URLByDeletingLastPathComponent;
    NSString *name=[url.lastPathComponent.stringByDeletingPathExtension stringByAppendingPathExtension:@"scrivx"];
    __block NSURL *stage=[parent URLByAppendingPathComponent:[@".breathless-" stringByAppendingString:NSUUID.UUID.UUIDString] isDirectory:YES];
    @try {
        BLPackage *package=buildPackage(book,expected ? nil : name,error);
        if (!package) return nil;
        if (BLScrivenerCollisions(package.allKeys).count)
            return fail(error,@"File names collide on a case-insensitive volume. Check project portability before saving.");
        if (!writeStage(package,stage,error)) return nil;
        BLPackage *read=readFiles(stage,error);
        if (!read || !verifyContents(read,book,error)) return nil;
        if (![read isEqual:package]) return fail(error,@"Couldn’t verify the saved project. Try a different disk.");
        NSString *signature=fingerprint(read);
        if (!expected) {
            if (renamex_np(stage.fileSystemRepresentation,url.fileSystemRepresentation,RENAME_EXCL))
                return fail(error,@"Couldn’t create a new project here. Choose an unused name in a writable folder.");
            stage=nil;
            return signature;
        }
        // Serialize cooperating writers. Exchange directories atomically so
        // there is always a complete project at the original URL.
        NSFileCoordinator *coordinator=[[NSFileCoordinator alloc] initWithFilePresenter:nil];
        __block NSError *failure=nil;
        __block NSURL *previous=nil;
        __block BOOL ok=NO;
        NSError *coordError=nil;
        [coordinator coordinateWritingItemAtURL:url options:NSFileCoordinatorWritingForReplacing error:&coordError
            byAccessor:^(NSURL *current) {
                BLPackage *existing=readFiles(current,&failure);
                if (!matches(existing,expected,&failure)) return;
                if ([existing isEqual:package]) { ok=YES; return; }
                NSDateFormatter *f=[NSDateFormatter new]; f.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
                f.dateFormat=@"yyyy-MM-dd HH.mm.ss";
                NSString *title=url.lastPathComponent.stringByDeletingPathExtension;
                if (title.length>36) title=[title substringWithRange:[title rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,36)]];
                NSString *backupName=[NSString stringWithFormat:@"%@ — before breathless %@ %@.scriv",title,
                    [f stringFromDate:NSDate.date],[NSUUID.UUID.UUIDString substringToIndex:6]];
                previous=[parent URLByAppendingPathComponent:backupName isDirectory:YES];
                if (renamex_np(stage.fileSystemRepresentation,previous.fileSystemRepresentation,RENAME_EXCL)) {
                    fail(&failure,@"Couldn’t reserve a backup copy. Your original is unchanged."); return;
                }
                stage=previous;
                if (renamex_np(current.fileSystemRepresentation,previous.fileSystemRepresentation,RENAME_SWAP)) {
                    fail(&failure,@"This disk does not support safe project replacement. Export a separate copy instead."); return;
                }
                stage=nil; ok=YES;
            }];
        if (!ok) { if (error) *error=failure ?: coordError; return nil; }
        if (backup) *backup=previous;
        return signature;
    } @catch (NSException *exception) {
        (void)exception; return fail(error,@"The Scrivener package could not be verified. Export stopped.");
    } @finally {
        if (stage) [files() removeItemAtURL:stage error:NULL];
    }
}


static unsigned long long packageSize(BLPackage *package) {
    unsigned long long size=0;
    for (NSData *file in package.allValues) size+=file.length;
    return size;
}
NSDictionary *BLScrivenerPreflight(BLBinder *book,BOOL validate,NSError **error) {
    if (!book) return fail(error,@"Open a manuscript first.");
    NSString *saved=book.options[@"scrivPackage"];
    NSURL *stage=nil;
    @try {
        BLPackage *package=buildPackage(book,saved ? nil : @"Preview.scrivx",error);
        if (!package) return nil;
        if (validate) {
            stage=[[NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES] URLByAppendingPathComponent:
                [NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"scriv"] isDirectory:YES];
            if (!writeStage(package,stage,error)) return nil;
            BLPackage *read=readFiles(stage,error);
            if (!read || !verifyContents(read,book,error)) return nil;
            if (![read isEqual:package]) return fail(error,@"The temporary package did not match the draft.");
        }
        return @{@"count":@(package.count),@"stage":@(packageSize(package)),@"validated":@(validate)};
    } @catch (NSException *e) {
        (void)e; return fail(error,@"Couldn’t validate this draft. The project is unchanged.");
    } @finally {
        if (stage) [files() removeItemAtURL:stage error:NULL];
    }
}
BOOL BLScrivenerSameProject(BLBinder *draft, BLBinder *candidate) {
    if (!draft.draft.uid.length || !same(draft.draft.uid,candidate.draft.uid)) return NO;
    NSString *a=draft.options[@"scrivIdentifier"], *b=candidate.options[@"scrivIdentifier"];
    // Older projects sometimes have no Identifier. In those projects, require
    // the other mandatory native folder UUIDs to match as well.
    if (a.length || b.length) return a.length && same(a,b);
    return same(draft.trash.uid,candidate.trash.uid) && same([draft group:@"research"].uid,[candidate group:@"research"].uid);
}
NSDictionary<NSString *,NSArray<BLPart *> *> *BLScrivenerCompatibility(BLBinder *book) {
    NSMutableArray *editable=[NSMutableArray array], *assets=[NSMutableArray array], *opaque=[NSMutableArray array];
    for (BLPart *part in book.all) {
        if (!keep(part)) continue;
        if (part.data[@"scrivOpaque"]) [opaque addObject:part];
        else if (part.asset) [assets addObject:part];
        else [editable addObject:part];
    }
    return @{@"Editable":editable.copy,@"Preserved research":assets.copy,@"Scrivener only":opaque.copy};
}
NSString *BLScrivenerLocation(BLPart *part) {
    NSMutableArray *path=[NSMutableArray array];
    for (BLPart *p=part;p.parent;p=p.parent) [path insertObject:p.title atIndex:0];
    return [path componentsJoinedByString:@"  ›  "];
}
NSAttributedString *BLScrivenerSceneText(BLPart *part) {
    return decodeRTFD(part.data[@"rtfd"],part.body,NULL) ?: [[NSAttributedString alloc] initWithString:part.body ?: @""];
}
BLBinder *BLScrivenerSceneCopy(BLBinder *book, BLPart *external) {
    if (!external || external.asset || external.folder || external.data[@"scrivOpaque"]) return nil;
    BLBinder *copy=[BLBinder decode:book.encoded];
    BLPart *target=[copy section:external.uid];
    if (!target || target.folder || target.asset || target.data[@"scrivOpaque"]) return nil;
    NSMutableArray *snaps=[target.data[@"snapshots"] mutableCopy] ?: [NSMutableArray array];
    [snaps insertObject:@{@"title":@"Before comparison",@"body":target.body,@"rtfd":target.data[@"rtfd"] ?: @"",
        @"capturedAt":@(NSDate.date.timeIntervalSince1970).stringValue} atIndex:0];
    target.data[@"snapshots"]=snaps;
    target.data[@"body"]=external.body;
    target.data[@"rtfd"]=external.data[@"rtfd"] ?: @"";
    copy.options[@"active"]=target.uid;
    return copy;
}
static NSDictionary *binderIndex(BLBinder *book) {
    NSMutableDictionary *index=[NSMutableDictionary dictionary];
    for (BLPart *parent in [book.all arrayByAddingObject:book.root]) {
        NSUInteger i=0;
        for (BLPart *part in parent.children) if (keep(part)) {
            index[part.uid]=@[part,parent==book.root ? @"root" : parent.uid,@(i++)];
        }
    }
    return index;
}
NSArray<NSDictionary *> *BLScrivenerChanges(BLBinder *draft,BLBinder *other) {
    NSDictionary *local=binderIndex(draft), *remote=binderIndex(other);
    NSMutableArray *changes=[NSMutableArray array];
    NSMutableOrderedSet *ordered=[NSMutableOrderedSet orderedSetWithArray:[draft.all valueForKey:@"uid"]];
    [ordered addObjectsFromArray:[other.all valueForKey:@"uid"]];
    for (NSString *key in ordered) {
        NSArray *a=local[key], *b=remote[key];
        BLPart *p=a.firstObject,*q=b.firstObject;
        if (!p && !q) continue;
        BLPart *section=p ?: q;
        BOOL research=section.asset || section.data[@"scrivOpaque"];
        for (BLPart *node=section;node && !research;node=node.parent) research=[node.role isEqual:@"research"];
        void (^row)(NSString *,NSString *)=^(NSString *group,NSString *detail) {
            [changes addObject:@{@"uid":key,@"group":group,@"title":BLScrivenerLocation(section),@"detail":detail}];
        };
        if (!p || !q) { row(research ? @"Research" : @"Sections",p ? @"Only in local draft" : @"Only in project"); continue; }
        if (!same(a[1],b[1]) || !same(a[2],b[2]))
            row(@"Moved sections",[NSString stringWithFormat:@"Project position %ld  ·  Local position %ld", [b[2] integerValue]+1,[a[2] integerValue]+1]);
        if (!same(p.body,q.body)) row(research ? @"Research" : @"Edited scenes",@"Text changed");
        else if (!same(p.data[@"rtfd"] ?: @"",q.data[@"rtfd"] ?: @"") &&
                 ![BLScrivenerSceneText(p) isEqualToAttributedString:BLScrivenerSceneText(q)])
            row(research ? @"Research" : @"Edited scenes",@"Formatting changed");
        if (!same(p.data[@"asset"],q.data[@"asset"])) row(@"Research",@"Attachment changed");
        NSMutableArray *fields=[NSMutableArray array];
        for (NSString *field in [@[@"title",@"notes",@"synopsis",@"status",@"label",@"exclude"] arrayByAddingObjectsFromArray:localFields(p.data,q.data)]) {
            if (!same(p.data[field] ?: @"",q.data[field] ?: @"")) [fields addObject:field];
        }
        if (!same([p.data[@"snapshots"] valueForKey:@"title"] ?: @[],[q.data[@"snapshots"] valueForKey:@"title"] ?: @[]) ||
            !same([p.data[@"snapshots"] valueForKey:@"body"] ?: @[],[q.data[@"snapshots"] valueForKey:@"body"] ?: @[]))
            [fields addObject:@"snapshots"];
        if (fields.count) row(research ? @"Research" : @"Metadata",[fields componentsJoinedByString:@", "]);
    }
    return changes;
}
NSArray<NSURL *> *BLScrivenerBackups(NSURL *url,NSError **error) {
    if (!url.isFileURL) return @[];
    NSString *name=url.lastPathComponent.stringByDeletingPathExtension;
    if (name.length>36) name=[name substringWithRange:[name rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,36)]];
    NSString *prefix=[name stringByAppendingString:@" — before breathless "];
    NSArray *contents=[files() contentsOfDirectoryAtURL:url.URLByDeletingLastPathComponent includingPropertiesForKeys:nil
        options:NSDirectoryEnumerationSkipsHiddenFiles error:error];
    if (!contents) return nil;
    NSMutableArray *found=[NSMutableArray array];
    for (NSURL *item in contents)
        if ([item.lastPathComponent hasPrefix:prefix] && [item.pathExtension.lowercaseString isEqual:@"scriv"] && isDirectory(item)) [found addObject:item];
    return [found sortedArrayUsingComparator:^NSComparisonResult(NSURL *a,NSURL *b){ return [b.lastPathComponent compare:a.lastPathComponent]; }];
}


// Materialize selected ranges only in a detached draft. The existing scene
// copy path also snapshots the complete local RTFD before any replacements.
BLBinder *BLScrivenerPatchCopy(BLBinder *book,BLPart *external,NSArray *reviewed,NSIndexSet *selected) {
    if (!selected.count || selected.lastIndex>=reviewed.count || !external.uid.length) return nil;
    BLPart *local=[book section:external.uid];
    if (!local ||
        !same(local.data[@"scrivComments"] ?: @"",external.data[@"scrivComments"] ?: @"")) return nil;
    BLWritingView *view=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,600,500)];
    if (![view loadBody:local.body archive:local.data[@"rtfd"] ?: @""]) return nil;
    NSAttributedString *incoming=decodeRTFD(external.data[@"rtfd"],external.body,NULL);
    NSAttributedString *original=decodeRTFD(local.data[@"rtfd"],local.body,NULL);
    if (!incoming || !original || ![BLScrivenerSpans(original,incoming) isEqual:reviewed] ||
        ![view.string isEqual:original.string]) return nil;
    [selected enumerateIndexesWithOptions:NSEnumerationReverse usingBlock:^(NSUInteger i,BOOL *stop) {
        (void)stop;
        NSRange old=[reviewed[i][0] rangeValue], new=[reviewed[i][1] rangeValue];
        [view.textStorage replaceCharactersInRange:old withAttributedString:[incoming attributedSubstringFromRange:new]];
    }];
    NSString *archive=[view encodedDocument:NULL];
    if (!archive || ![decodeRTFD(archive,view.string,NULL).string isEqual:view.string]) return nil;
    BLBinder *copy=BLScrivenerSceneCopy(book,external);
    BLPart *scene=[copy section:external.uid];
    if (!scene) return nil;
    scene.data[@"body"]=view.string.copy; scene.data[@"rtfd"]=archive;
    return copy;
}

#import "scrivarchive.inc"
