#import "backups.h"
#import <CommonCrypto/CommonDigest.h>
#import <sys/stat.h>
#import <sys/xattr.h>
#import <unistd.h>

// Only files created by this code carry the ownership marker. A backup that
// someone has moved, copied, edited or replaced is no longer ours to rotate.
static const char markerKey[] = "com.breathless.manuscript.auto-backup.v1";
static const NSUInteger limit = 5;

NSURL *BLBackupDirectory(void) {
    NSDictionary *env = NSProcessInfo.processInfo.environment;
    NSString *dir = env[@"BREATHLESS_DATA_DIR"];
    if (!dir.length) dir = [(env[@"HOME"] ?: NSHomeDirectory())
        stringByAppendingPathComponent:@"Library/Application Support/breathless"];
    return [[NSURL fileURLWithPath:dir isDirectory:YES] URLByAppendingPathComponent:@"Backups" isDirectory:YES];
}

static BOOL failure(NSError **error, int code) {
    if (error) *error = [NSError errorWithDomain:NSPOSIXErrorDomain code:code userInfo:nil];
    return NO;
}

static NSData *digest(NSData *data) {
    unsigned char buffer[CC_SHA256_DIGEST_LENGTH];
    if (!data || data.length > UINT32_MAX) return nil;
    CC_SHA256(data.bytes,(CC_LONG)data.length,buffer);
    return [NSData dataWithBytes:buffer length:sizeof buffer];
}

static NSString *safeTitle(NSString *title) {
    NSMutableCharacterSet *unsafe = NSCharacterSet.controlCharacterSet.mutableCopy;
    [unsafe addCharactersInString:@"/:"];
    NSString *clean = [[title componentsSeparatedByCharactersInSet:unsafe] componentsJoinedByString:@"-"];
    clean = [clean stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@" ."]];
    // Leave room for a sortable timestamp, a disambiguator and the extension.
    NSMutableString *name = [NSMutableString string];
    [clean enumerateSubstringsInRange:NSMakeRange(0,clean.length) options:NSStringEnumerationByComposedCharacterSequences
        usingBlock:^(NSString *part, NSRange r, NSRange all, BOOL *stop) {
            (void)r; (void)all;
            if ([name lengthOfBytesUsingEncoding:NSUTF8StringEncoding]+[part lengthOfBytesUsingEncoding:NSUTF8StringEncoding] > 120) {
                *stop = YES; return;
            }
            [name appendString:part];
        }];
    return name.length ? name : @"Manuscript";
}

static NSDictionary *ownedBackup(NSURL *url, NSString *projectID) {
    struct stat info;
    if (lstat(url.fileSystemRepresentation,&info) || !S_ISREG(info.st_mode) || info.st_nlink != 1) return nil;
    unsigned char bytes[2048];
    ssize_t count = getxattr(url.fileSystemRepresentation,markerKey,bytes,sizeof bytes,0,XATTR_NOFOLLOW);
    if (count <= 0) return nil;
    NSData *data = [NSData dataWithBytes:bytes length:count];
    NSDictionary *tag = [NSPropertyListSerialization propertyListWithData:data options:0 format:NULL error:NULL];
    if (![tag isKindOfClass:NSDictionary.class] || ![projectID isEqual:tag[@"project"]] ||
        ![url.lastPathComponent.precomposedStringWithCanonicalMapping isEqual:tag[@"name"]] ||
        ![@(info.st_ino) isEqual:tag[@"inode"]] || ![@(info.st_size) isEqual:tag[@"size"]] ||
        ![@(info.st_mtimespec.tv_sec) isEqual:tag[@"seconds"]] || ![@(info.st_mtimespec.tv_nsec) isEqual:tag[@"nanos"]] ||
        ![tag[@"date"] isKindOfClass:NSDate.class] || ![tag[@"digest"] isKindOfClass:NSData.class]) return nil;
    return tag;
}

BOOL BLBackupProject(NSString *title, NSString *projectID, NSString *serialized, NSError **error) {
    if (!projectID.length || !serialized.length) return failure(error,EINVAL);
    NSFileManager *fm = NSFileManager.defaultManager;
    NSURL *dir = BLBackupDirectory();
    if (![fm createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions:@0700} error:error]) return NO;
    struct stat info;
    if (lstat(dir.fileSystemRepresentation,&info)) return failure(error,errno);
    if (!S_ISDIR(info.st_mode)) return failure(error,ENOTDIR);

    NSData *data = [serialized dataUsingEncoding:NSUTF8StringEncoding];
    NSData *hash = digest(data);
    if (!hash) return failure(error,EFBIG);
    NSArray *files = [fm contentsOfDirectoryAtURL:dir includingPropertiesForKeys:@[] options:NSDirectoryEnumerationSkipsHiddenFiles error:error];
    if (!files) return NO;
    NSMutableDictionary<NSURL *,NSDate *> *backups = [NSMutableDictionary dictionary];
    for (NSURL *file in files) {
        if (![file.pathExtension isEqual:@"manuscript"]) continue;
        NSDictionary *tag = ownedBackup(file,projectID);
        if (!tag) continue;
        if ([hash isEqual:tag[@"digest"]] && [data isEqual:[NSData dataWithContentsOfURL:file options:NSDataReadingMappedIfSafe error:NULL]])
            return YES;
        backups[file] = tag[@"date"];
    }

    NSDate *now = NSDate.date;
    NSDateFormatter *formatter = [NSDateFormatter new];
    formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    formatter.dateFormat = @"yyyy-MM-dd HH.mm.ss";
    NSString *uuid = NSUUID.UUID.UUIDString;
    NSString *name = [NSString stringWithFormat:@"%@ — %@ — %@.manuscript",safeTitle(title),
        [formatter stringFromDate:now],[uuid substringToIndex:8]];
    NSURL *target = [dir URLByAppendingPathComponent:name];
    NSURL *temporary = [dir URLByAppendingPathComponent:[@"." stringByAppendingString:uuid]];
    if (![data writeToURL:temporary options:NSDataWritingWithoutOverwriting error:error]) return NO;
    BOOL saved = NO;
    @try {
        if (chmod(temporary.fileSystemRepresentation,0600) || lstat(temporary.fileSystemRepresentation,&info)) return failure(error,errno);
        NSDictionary *tag = @{@"project":projectID,@"date":now,@"name":name.precomposedStringWithCanonicalMapping,
            @"inode":@(info.st_ino),@"size":@(info.st_size),@"digest":hash,
            @"seconds":@(info.st_mtimespec.tv_sec),@"nanos":@(info.st_mtimespec.tv_nsec)};
        NSData *attributes = [NSPropertyListSerialization dataWithPropertyList:tag format:NSPropertyListBinaryFormat_v1_0 options:0 error:error];
        if (!attributes) return NO;
        if (setxattr(temporary.fileSystemRepresentation,markerKey,attributes.bytes,attributes.length,0,XATTR_CREATE|XATTR_NOFOLLOW))
            return failure(error,errno);
        saved = [fm moveItemAtURL:temporary toURL:target error:error];
    } @finally {
        if (!saved) unlink(temporary.fileSystemRepresentation);
    }
    if (!saved) return NO;

    // Only rotate after the new backup is complete. Recheck the marker,
    // identity and full contents of each expired file immediately before
    // unlinking it. Never recursively delete anything in the backup folder.
    NSArray *ordered = [backups keysSortedByValueUsingSelector:@selector(compare:)];
    for (NSUInteger i = 0; i+limit <= ordered.count; i++) {
        NSURL *url = ordered[i];
        NSDictionary *tag = ownedBackup(url,projectID);
        if (!tag) continue;
        NSData *bytes = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:NULL];
        if (![tag[@"digest"] isEqual:digest(bytes)] || ![tag isEqual:ownedBackup(url,projectID)]) continue;
        if (unlink(url.fileSystemRepresentation) && errno != ENOENT) return failure(error,errno);
    }
    return YES;
}
