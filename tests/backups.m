#import "backups.h"

static void check(BOOL passed, NSString *description) {
    if (passed) return;
    fprintf(stderr,"Backup test failed. %s\n",description.UTF8String);
    exit(1);
}

static NSArray<NSURL *> *allFiles(void) {
    return [NSFileManager.defaultManager contentsOfDirectoryAtURL:BLBackupDirectory()
        includingPropertiesForKeys:nil options:0 error:NULL];
}

static void save(NSString *title, NSString *key, NSString *contents) {
    NSError *error = nil;
    BOOL ok = BLBackupProject(title,key,contents,&error);
    check(ok, error.localizedDescription ?: @"save");
}

int main(int argc, char **argv) {
    @autoreleasepool {
        check(argc == 2,@"temporary test directory");
        NSURL *root = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]] isDirectory:YES];
        NSURL *dir = BLBackupDirectory();
        check([dir isEqual:[root URLByAppendingPathComponent:@"Backups" isDirectory:YES]],@"only use the test data directory");
        NSFileManager *fm = NSFileManager.defaultManager;
        save(@"A/Book: Édition",@"../../outside",@"first");
        NSURL *first = allFiles().firstObject;
        check([first.pathExtension isEqual:@"manuscript"] && [first.URLByDeletingLastPathComponent isEqual:dir],@"portable filename");
        check([[fm attributesOfItemAtPath:first.path error:NULL] filePosixPermissions] == 0600,@"backup file permissions");
        save(@"Changed title",@"../../outside",@"first");
        check(allFiles().count == 1,@"identical close skipped");
        NSURL *personal = [dir URLByAppendingPathComponent:@"Personal.manuscript"];
        NSURL *clone = [dir URLByAppendingPathComponent:@"Copy.manuscript"];
        NSURL *link = [dir URLByAppendingPathComponent:@"Link.manuscript"];
        check([@"private" writeToURL:personal atomically:YES encoding:NSUTF8StringEncoding error:NULL],@"user fixture");
        check([fm copyItemAtURL:first toURL:clone error:NULL],@"user copy");
        check([fm createSymbolicLinkAtURL:link withDestinationURL:personal error:NULL],@"user symlink");
        NSFileHandle *handle = [NSFileHandle fileHandleForWritingToURL:first error:NULL];
        check([handle writeData:[@"OTHER" dataUsingEncoding:NSUTF8StringEncoding] error:NULL],@"in-place modification");
        [handle closeFile];
        save(@"Different book",@"B",@"first");
        for (int i=0; i<9; i++) save(i<5 ? @"A" : @"Renamed",@"../../outside",[NSString stringWithFormat:@"state-%d",i]);
        save(@"Renamed",@"../../outside",@"state-8");
        NSArray *files = allFiles();
        check(files.count == 10,@"keep five snapshots per project and all personal files");
        check([files containsObject:personal] && [files containsObject:clone] && [files containsObject:link] &&
              [files containsObject:first],@"never rotate modified backups, copies, unrelated files or symlinks");
        NSCountedSet *contents = [NSCountedSet set];
        for (NSURL *url in files)
            [contents addObject:[NSString stringWithContentsOfURL:url encoding:NSUTF8StringEncoding error:NULL]];
        check([contents countForObject:@"first"] == 2 && [contents countForObject:@"OTHER"] == 1 &&
              [contents countForObject:@"private"] == 2,@"existing contents unchanged");
        for (int i=0; i<9; i++) check([contents countForObject:[NSString stringWithFormat:@"state-%d",i]] == (i>=4),@"latest five");
        NSError *error = nil;
        check(!BLBackupProject(@"Title",@"",@"body",&error) && error != nil,@"reject missing project ID");
        NSURL *elsewhere = [root URLByAppendingPathComponent:@"Elsewhere"];
        check([fm moveItemAtURL:dir toURL:elsewhere error:NULL],@"move fixture directory");
        check([fm createSymbolicLinkAtURL:dir withDestinationURL:elsewhere error:NULL],@"backup root symlink");
        check(!BLBackupProject(@"Title",@"B",@"never write",&error),@"don't follow a replacement directory symlink");
        puts("Backup retention, duplicate suppression, permissions and user file preservation passed.");
    }
    return 0;
}
