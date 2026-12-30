// Inspect a private copy of the font declarations before AppKit replaces
// unavailable fonts. Never unpack an external ZIP onto the file system.
#import <sys/stat.h>
#if __has_include(<archive.h>)
#include <archive.h>
#include <archive_entry.h>
#else
struct archive;
struct archive_entry;
extern struct archive *archive_read_new(void);
extern int archive_read_support_format_zip(struct archive *);
extern int archive_read_open_memory(struct archive *, const void *, size_t);
extern int archive_read_next_header(struct archive *, struct archive_entry **);
extern const char *archive_entry_pathname(struct archive_entry *);
extern mode_t archive_entry_filetype(struct archive_entry *);
extern const char *archive_entry_hardlink(struct archive_entry *);
extern ssize_t archive_read_data(struct archive *, void *, size_t);
extern int archive_read_free(struct archive *);
extern struct archive *archive_write_new(void);
extern int archive_write_set_format_zip(struct archive *);
extern int archive_write_set_bytes_per_block(struct archive *, int);
extern int archive_write_open(struct archive *, void *, int (*)(struct archive *, void *),
    ssize_t (*)(struct archive *, void *, const void *, size_t), int (*)(struct archive *, void *));
extern int archive_write_header(struct archive *, struct archive_entry *);
extern ssize_t archive_write_data(struct archive *, const void *, size_t);
extern int archive_write_close(struct archive *);
extern int archive_write_free(struct archive *);
extern struct archive_entry *archive_entry_new(void);
extern void archive_entry_free(struct archive_entry *);
extern void archive_entry_set_pathname_utf8(struct archive_entry *, const char *);
extern void archive_entry_set_filetype(struct archive_entry *, unsigned int);
extern void archive_entry_set_perm(struct archive_entry *, mode_t);
extern void archive_entry_set_size(struct archive_entry *, int64_t);
#endif

static ssize_t BLAppendFontArchive(struct archive *archive, void *context, const void *buffer, size_t length) {
    (void)archive;
    [(__bridge NSMutableData *)context appendBytes:buffer length:length];
    return (ssize_t)length;
}

static NSData *BLPackOpenXML(NSDictionary<NSString *,NSData *> *files) {
    NSMutableData *data = [NSMutableData data];
    struct archive *zip = archive_write_new();
    if (!zip) return nil;
    archive_write_set_format_zip(zip);
    archive_write_set_bytes_per_block(zip,0);
    int result = archive_write_open(zip,(__bridge void *)data,NULL,BLAppendFontArchive,NULL);
    for (NSString *name in files) {
        if (result != 0) break;
        NSData *payload = files[name];
        struct archive_entry *entry = archive_entry_new();
        archive_entry_set_pathname_utf8(entry,name.UTF8String);
        archive_entry_set_filetype(entry,S_IFREG);
        archive_entry_set_perm(entry,0644);
        archive_entry_set_size(entry,(int64_t)payload.length);
        result = archive_write_header(zip,entry);
        if (result == 0 && payload.length &&
            archive_write_data(zip,payload.bytes,payload.length) != (ssize_t)payload.length) result = -1;
        archive_entry_free(entry);
    }
    int closed = archive_write_close(zip);
    archive_write_free(zip);
    return result == 0 && closed == 0 ? data : nil;
}

static NSDictionary<NSString *,NSData *> *BLUnpackEditionZIP(NSData *bytes) {
    if (!bytes.length || bytes.length>128*1024*1024) return nil;
    struct archive *zip=archive_read_new();
    if (!zip) return nil;
    archive_read_support_format_zip(zip);
    int state=archive_read_open_memory(zip,bytes.bytes,bytes.length);
    struct archive_entry *entry=NULL;
    NSMutableDictionary *files=[NSMutableDictionary dictionary];
    NSUInteger total=0;
    while (!state && (state=archive_read_next_header(zip,&entry))==0) {
        if (archive_entry_filetype(entry)==S_IFDIR) continue;
        if (files.count>=10000 || archive_entry_filetype(entry)!=S_IFREG || archive_entry_hardlink(entry)) break;
        const char *raw=archive_entry_pathname(entry);
        NSString *name=raw ? [NSString stringWithUTF8String:raw] : nil;
        if (!name.length || files[name] || name.isAbsolutePath || [name.pathComponents containsObject:@".."]) break;
        NSMutableData *data=[NSMutableData data];
        uint8_t chunk[65536];ssize_t count=0;
        while ((count=archive_read_data(zip,chunk,sizeof chunk))>0) {
            total+=count;
            if (total>128*1024*1024) break;
            [data appendBytes:chunk length:count];
        }
        if (count) break;
        files[name]=data;
    }
    archive_read_free(zip);
    return state==1 ? files : nil;
}
static NSDictionary<NSString *,NSData *> *BLUnpackOpenXML(NSData *bytes) {
    NSDictionary *files=BLUnpackEditionZIP(bytes);
    return files[@"word/document.xml"] ? files : nil;
}

static BOOL BLFontAvailable(NSString *name) {
    static NSSet *names;static dispatch_once_t once;
    dispatch_once(&once,^{
        NSMutableSet *lookup=[NSMutableSet set];
        NSFontManager *m=NSFontManager.sharedFontManager;
        for (NSString *family in m.availableFontFamilies) [lookup addObject:family.lowercaseString];
        for (NSString *face in m.availableFonts) [lookup addObject:face.lowercaseString];
        names=lookup.copy;
    });
    return [names containsObject:name.lowercaseString] || [name hasPrefix:@"."] || [name hasPrefix:@"+"];
}
static NSRegularExpression *BLFontPattern(NSString *pattern) {
    return [NSRegularExpression regularExpressionWithPattern:pattern options:0 error:NULL];
}
// Locate declaration ranges only. Ordinary words, field text, links and
// image data are never subject to a global text replacement.
static NSArray<NSTextCheckingResult *> *BLImportFontRanges(NSString *source,BOOL xml) {
    NSMutableArray *matches=[NSMutableArray array];
    if (xml) {
        NSRegularExpression *tags=BLFontPattern(@"<(?:w:rFonts|a:latin|w:font)\\b[^<>]{0,8192}>");
        NSRegularExpression *attrs=BLFontPattern(@"\\s(?:w:ascii|w:hAnsi|w:eastAsia|w:cs|w:name|typeface)\\s*=\\s*[\"']([^\"'<>]{1,180})[\"']");
        for (NSTextCheckingResult *tag in [tags matchesInString:source options:0 range:NSMakeRange(0,source.length)])
            [matches addObjectsFromArray:[attrs matchesInString:source options:0 range:tag.range]];
    } else {
        NSRange start=[source rangeOfString:@"{\\fonttbl"];
        if (start.location==NSNotFound) return @[];
        NSInteger depth=1;
        for (NSUInteger i=NSMaxRange(start);i<source.length && i-start.location<1024*1024;i++) {
            unichar ch=[source characterAtIndex:i];
            if (ch=='\\') {i++;continue;}
            if (ch=='{') depth++;
            if (ch=='}' && --depth==0) {
                NSRegularExpression *fonts=BLFontPattern(@"\\\\f[0-9]+(?:\\s*\\\\[a-zA-Z]+-?[0-9]*)*\\s+([^{};\\\\\\r\\n]{1,180});");
                [matches addObjectsFromArray:[fonts matchesInString:source options:0 range:NSMakeRange(start.location,i-start.location+1)]];
                break;
            }
        }
    }
    return matches;
}
static NSString *BLImportFontValue(NSString *source,NSTextCheckingResult *match) {
    return [[source substringWithRange:[match rangeAtIndex:1]] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}
static NSData *BLApplyImportFonts(NSData *bytes,BOOL xml,NSMutableSet *missing,NSString *family) {
    NSStringEncoding encoding=xml ? NSUTF8StringEncoding : NSISOLatin1StringEncoding;
    // Latin-1 gives a one-to-one mapping between RTF byte and string offsets.
    NSString *source=[[NSString alloc]initWithData:bytes encoding:encoding];
    if (!source) return bytes;
    NSArray *ranges=BLImportFontRanges(source,xml);
    NSMutableString *result=nil;
    for (NSTextCheckingResult *match in ranges.reverseObjectEnumerator) {
        NSString *value=BLImportFontValue(source,match);
        if (!value.length) continue;
        if (!family) {
            if (!BLFontAvailable(value)) [missing addObject:value];
            continue;
        }
        if (![missing containsObject:value]) continue;
        if (!result) result=source.mutableCopy;
        NSString *replacement=family;
        if (xml) {
            replacement=[[[family stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"]
                stringByReplacingOccurrencesOfString:@"\"" withString:@"&quot;"] stringByReplacingOccurrencesOfString:@"'" withString:@"&apos;"];
        } else {
            NSFontManager *manager=NSFontManager.sharedFontManager;
            NSFontTraitMask traits=0;
            if ([value localizedCaseInsensitiveContainsString:@"bold"]) traits|=NSBoldFontMask;
            if ([value localizedCaseInsensitiveContainsString:@"italic"] || [value localizedCaseInsensitiveContainsString:@"oblique"]) traits|=NSItalicFontMask;
            NSFont *font=[manager fontWithFamily:family traits:traits weight:5 size:12] ?: [manager fontWithFamily:family traits:0 weight:5 size:12];
            replacement=font.fontName ?: family;
            if (![replacement canBeConvertedToEncoding:NSASCIIStringEncoding] ||
                [replacement rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"{}\\;"]].location!=NSNotFound) continue;
        }
        [result replaceCharactersInRange:[match rangeAtIndex:1] withString:replacement];
    }
    return result ? [result dataUsingEncoding:encoding] : bytes;
}

static NSDictionary *BLImportFontMembers(NSDictionary *files,BOOL xml,NSMutableSet *missing,NSString *family) {
    NSMutableDictionary *changed=files.mutableCopy;
    for (NSString *path in files) {
        if (xml && (![path hasPrefix:@"word/"] || ![path.pathExtension isEqual:@"xml"])) continue;
        // Font tables may list many unused families. Only offer replacements
        // referenced in text/style declarations or the Latin theme fonts.
        if (!family && [path isEqual:@"word/fontTable.xml"]) continue;
        if (xml && [path hasPrefix:@"word/theme/"]) {
            NSData *needle=[@"Theme=" dataUsingEncoding:NSUTF8StringEncoding];
            BOOL theme=NO;
            for (NSString *file in @[@"word/document.xml",@"word/styles.xml"]) {
                NSData *data=files[file];
                if (data && [data rangeOfData:needle options:0 range:NSMakeRange(0,data.length)].location!=NSNotFound) {theme=YES;break;}
            }
            if (!theme) continue;
        }
        changed[path]=BLApplyImportFonts(files[path],xml,missing,family);
    }
    return changed;
}

// Replace only the in-memory TXT.rtf member. Preserve the package's other
// members, including images and private layout metadata, byte for byte.
static BOOL BLInstallRTFMember(NSFileWrapper *package,NSString *name,NSData *source) {
    NSFileWrapper *existing=package.isDirectory ? package.fileWrappers[name] : nil;
    if (!existing.isRegularFile || !source.length) return NO;
    NSFileWrapper *member=[[NSFileWrapper alloc]initRegularFileWithContents:source];
    member.preferredFilename=name;
    [package removeFileWrapper:existing];
    return [[package addFileWrapper:member] isEqual:name];
}
static void BLReadFormattedImport(NSWindow *window,NSURL *url,NSData *input,NSString *type,
                                  void (^finish)(NSAttributedString *,NSFileWrapper *,NSError *)) {
    BOOL xml=[type isEqual:NSOfficeOpenXMLTextDocumentType],bundle=[type isEqual:NSRTFDTextDocumentType];
    NSError *error=nil;
    NSFileWrapper *package=bundle ? (input ? [[NSFileWrapper alloc]initWithSerializedRepresentation:input] :
        [[NSFileWrapper alloc]initWithURL:url options:NSFileWrapperReadingImmediate error:&error]) : nil;
    NSString *rtfName=@"TXT.rtf";
    if (package.isDirectory) for (NSString *name in package.fileWrappers)
        if ([name caseInsensitiveCompare:rtfName]==NSOrderedSame) {rtfName=name;break;}
    NSFileWrapper *rtf=package.isDirectory ? package.fileWrappers[rtfName] : nil;
    NSData *data=bundle ? (rtf.isRegularFile ? rtf.regularFileContents : nil) :
        input ?: [NSData dataWithContentsOfURL:url options:0 error:&error];
    if (!data) { finish(nil,nil,error);return; }
    NSDictionary *files=xml ? BLUnpackOpenXML(data) : @{rtfName:data};
    NSMutableSet *missing=[NSMutableSet set];
    if (files) BLImportFontMembers(files,xml,missing,nil);
    void (^read)(NSString *)=^(NSString *family){
        NSError *problem=nil;
        NSData *source=data;
        if (family) {
            NSDictionary *updated=BLImportFontMembers(files,xml,missing,family);
            source=xml ? BLPackOpenXML(updated) : updated[rtfName];
            if (!source.length) { finish(nil,nil,nil);return; }
            if (bundle && !BLInstallRTFMember(package,rtfName,source)) { finish(nil,nil,nil);return; }
        }
        NSAttributedString *doc=bundle ? [[NSAttributedString alloc]initWithRTFDFileWrapper:package documentAttributes:NULL] :
            [[NSAttributedString alloc]initWithData:source options:@{NSDocumentTypeDocumentOption:type} documentAttributes:NULL error:&problem];
        NSFileWrapper *result=bundle && doc ? package : [doc fileWrapperFromRange:NSMakeRange(0,doc.length)
            documentAttributes:@{NSDocumentTypeDocumentAttribute:NSRTFDTextDocumentType} error:&problem];
        finish(doc,result,problem);
    };
    if (!missing.count) {read(nil);return;}
    NSArray *available=[NSFontManager.sharedFontManager.availableFontFamilies sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    NSMutableArray *rows=[NSMutableArray arrayWithObject:@[@"Automatic",@"Let macOS choose substitutes for this copy."]];
    for (NSString *family in available) [rows addObject:@[family]];
    NSString *names=[[missing.allObjects sortedArrayUsingSelector:@selector(localizedStandardCompare:)] componentsJoinedByString:@", "];
    NSString *subtitle=[NSString stringWithFormat:@"Unavailable fonts — %@. Choose one replacement for this imported copy. The original remains unchanged.",names];
    BLReviewRows(window,@"Choose a substitute font",subtitle,rows,@"Import",NO,^(NSIndexSet *selected){
        if (selected.firstIndex>=rows.count) return;
        read(selected.firstIndex ? available[selected.firstIndex-1] : nil);
    });
}
