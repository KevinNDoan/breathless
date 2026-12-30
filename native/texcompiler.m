#import "texcompiler.h"
#import <fcntl.h>
#import <signal.h>
#import <spawn.h>
#import <sys/stat.h>
#import <sys/wait.h>
#import <unistd.h>
#import <libproc.h>

// One job owns the temporary source tree, compiler process group and log. The
// actual document files and application data directory never become its cwd.
static const NSTimeInterval jobTimeout = 180;
static const NSUInteger logLimit = 2 * 1024 * 1024;
static NSString *const cancelledMessage = @"Compilation cancelled.";

static NSString *bundledBin(void) {
    NSBundle *bundle = NSBundle.mainBundle;
    if (![bundle.bundlePath.pathExtension isEqual:@"app"]) return nil;
    return [bundle.resourcePath stringByAppendingPathComponent:@"texlive/bin/universal-darwin"];
}

static NSArray<NSString *> *binaryDirectories(BOOL includeTectonic) {
    NSBundle *bundle = NSBundle.mainBundle;
    NSMutableOrderedSet *dirs = [NSMutableOrderedSet orderedSet];
    NSString *override = NSProcessInfo.processInfo.environment[@"BREATHLESS_TEX_BIN"];
    if (override.isAbsolutePath) [dirs addObject:override];
    NSString *installed = bundledBin();
    if (installed) {
        // Never execute a tool found next to a moved app. Keep each job on
        // a single TeX tree, even if this Mac has another TeX distribution.
        [dirs addObject:installed];
        if (!includeTectonic) return dirs.array;
    } else {
        // cargo run puts the executable under target/[target-triple/]debug.
        // Never discover executables relative to the user's project files.
        NSString *directory = bundle.executablePath.stringByDeletingLastPathComponent;
        for (int i=0; i<3 && directory.length; i++,directory=directory.stringByDeletingLastPathComponent) {
            if ([directory.lastPathComponent isEqual:@"target"]) {
                [dirs addObject:[directory stringByAppendingPathComponent:@"texlive/bin/universal-darwin"]];
                break;
            }
        }
    }
    [dirs addObject:@"/Library/TeX/texbin"];
    NSArray *installs = [NSFileManager.defaultManager contentsOfDirectoryAtPath:@"/usr/local/texlive" error:nil];
    for (NSString *name in [installs sortedArrayUsingSelector:@selector(compare:)].reverseObjectEnumerator) {
        if (name.integerValue < 2000) continue;
        [dirs addObject:[NSString stringWithFormat:@"/usr/local/texlive/%@/bin/universal-darwin",name]];
    }
    [dirs addObjectsFromArray:@[@"/opt/homebrew/bin",@"/usr/local/bin"]];
    return dirs.array;
}

static NSString *toolPath(NSString *directory, NSString *binary) {
    NSString *path = [directory stringByAppendingPathComponent:binary];
    if ([binary isEqual:@"biber"]) {
        NSString *arm = [directory stringByAppendingPathComponent:@"breathless-biber/thin/biber"];
        if ([NSFileManager.defaultManager isExecutableFileAtPath:arm]) return arm;
    }
    BOOL isDirectory = NO;
    if (![NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&isDirectory] || isDirectory ||
        ![NSFileManager.defaultManager isExecutableFileAtPath:path]) return nil;
    // Resolve the directory but preserve the engine's argv[0]. pdftex and
    // luahbtex use the name of the symlink to choose the format.
    return [directory.stringByResolvingSymlinksInPath stringByAppendingPathComponent:binary];
}

static NSString *compilerFor(NSString *engine, NSData *main) {
    NSString *name = engine.lowercaseString;
    NSArray *choices = @[name];
    if ([name isEqual:@"automatic"]) {
        choices = @[@"pdflatex", @"xelatex", @"lualatex", @"tectonic"];
        NSString *source = [[NSString alloc] initWithData:[main subdataWithRange:NSMakeRange(0,MIN(main.length,8192))]
                                                 encoding:NSISOLatin1StringEncoding];
        NSRegularExpression *magic = [NSRegularExpression regularExpressionWithPattern:
            @"(?im)^\\s*%\\s*!\\s*tex\\s+(?:ts-)?program\\s*=\\s*(pdflatex|xelatex|lualatex|tectonic)\\b"
            options:0 error:nil];
        NSTextCheckingResult *match = [magic firstMatchInString:source options:0 range:NSMakeRange(0,source.length)];
        if (match) choices = @[[source substringWithRange:[match rangeAtIndex:1]].lowercaseString];
        else if ([source containsString:@"{fontspec}"] || [source containsString:@"{unicode-math}"] ||
                 [source containsString:@"{polyglossia}"]) choices = @[@"xelatex",@"lualatex",@"tectonic"];
    }
    NSArray *dirs = binaryDirectories(NO);
    for (NSString *binary in choices) {
        for (NSString *directory in ([binary isEqual:@"tectonic"] ? binaryDirectories(YES) : dirs)) {
            NSString *path = toolPath(directory,binary);
            if (path) return path;
        }
    }
    return nil;
}

static NSString *readLog(NSData *data) {
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]
        ?: [[NSString alloc] initWithData:data encoding:NSISOLatin1StringEncoding] ?: @"";
}

// Treat all TeX input as untrusted. Restrict child processes independently of
// TeX's own file rules, including Lua, bibliography tools and latexmk. Never
// retry outside the sandbox when a machine cannot apply the profile.
static NSString *const profile =
    @"(version 1)\n"
    @"(allow default)\n"
    @"(deny network* file-write* file-read-data process-exec)\n"
    @"(allow file-read-data file-write* (subpath (param \"JOB\")) (literal \"/dev/null\"))\n"
    @"(allow file-read-data (subpath (param \"TEXROOT\")) (subpath (param \"BINDIR\"))"
    @" (subpath (param \"USERFONTS\")) (subpath (param \"USERTEX\")) (subpath (param \"USERTEXALT\"))"
    @" (subpath (param \"BUNDLE\")) (literal (param \"BUNDLE\"))"
    @" (literal \"/\") (subpath \"/System/Library\") (subpath \"/System/Cryptexes\")"
    @" (subpath \"/System/Volumes/Preboot/Cryptexes\") (subpath \"/Library/Fonts\") (subpath \"/Library/TeX\")"
    @" (subpath \"/Library/Perl\") (subpath \"/usr/bin\") (subpath \"/usr/lib\") (subpath \"/usr/libexec\")"
    @" (subpath \"/usr/share\") (subpath \"/bin\") (subpath \"/opt/homebrew/Cellar\")"
    @" (subpath \"/opt/homebrew/etc/fonts\") (subpath \"/private/etc/fonts\")"
    @" (subpath \"/private/var/db/timezone\") (subpath \"/private/var/db/dyld\")"
    @" (literal \"/private/etc/localtime\") (literal \"/dev/random\") (literal \"/dev/urandom\"))\n"
    @"(allow process-exec (subpath (param \"BINDIR\")) (literal (param \"REALENGINE\"))"
    @" (subpath (param \"SCRIPTS\")) (literal \"/bin/sh\") (literal \"/bin/bash\")"
    @" (literal \"/usr/bin/env\") (literal \"/usr/bin/perl\") (regex #\"^/usr/bin/perl5[.][0-9]+$\")"
    @" (literal \"/usr/bin/uname\") (literal \"/usr/bin/dirname\") (literal \"/usr/bin/basename\"))\n";

@interface BLTeXJob : NSObject
@property (atomic) BOOL cancelled;
@property (nonatomic, copy) NSString *root, *work, *bin, *engine;
@property (nonatomic, copy) NSArray<NSString *> *sandbox, *environment;
@property (nonatomic, strong) NSMutableString *log;
@property NSTimeInterval deadline,timeout;
@property uint64_t memoryLimit,peakBytes,outputLimit;
@property (copy) NSString *outputPath;
@property (strong) NSDictionary *record;
@property (strong) NSMutableArray *stages;
@property (nonatomic,strong) BLTeXMap *sourceMap;
@end

#import "synctex.inc"

@implementation BLTeXJob
- (void)configureFor:(NSString *)path {
    self.bin = path.stringByDeletingLastPathComponent;
    self.engine = path.lastPathComponent;
    NSString *texRoot = self.bin;
    if ([self.bin.stringByDeletingLastPathComponent.lastPathComponent isEqual:@"bin"]) {
        texRoot = self.bin.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
    }
    NSString *userTex = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/texmf"];
    NSString *userTexAlt = [NSHomeDirectory() stringByAppendingPathComponent:@"texmf"];
    NSString *bundle = NSProcessInfo.processInfo.environment[@"BREATHLESS_TECTONIC_BUNDLE"];
    if (!bundle.isAbsolutePath) bundle = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"tectonic-bundle"];
    if (![NSFileManager.defaultManager fileExistsAtPath:bundle]) bundle = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Caches/Tectonic"];
    NSDictionary *parameters = @{
        @"JOB":self.root, @"TEXROOT":texRoot, @"BINDIR":self.bin, @"REALENGINE":path.stringByResolvingSymlinksInPath,
        @"SCRIPTS":[texRoot stringByAppendingPathComponent:@"texmf-dist/scripts"],
        @"USERFONTS":[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Fonts"],
        @"USERTEX":userTex, @"USERTEXALT":userTexAlt, @"BUNDLE":bundle.stringByResolvingSymlinksInPath
    };
    NSMutableArray *args = [NSMutableArray arrayWithObject:@"/usr/bin/sandbox-exec"];
    for (NSString *name in parameters) {
        [args addObject:@"-D"];
        NSString *value = parameters[name];
        // Seatbelt compares canonical paths (notably /private/var for /var).
        char *resolved = realpath(value.fileSystemRepresentation,NULL);
        if (resolved) {
            value = [NSString stringWithUTF8String:resolved];
            free(resolved);
        }
        [args addObject:[NSString stringWithFormat:@"%@=%@",name,value]];
    }
    [args addObjectsFromArray:@[@"-p",profile]];
    self.sandbox = args;
    NSString *biber = [self.bin stringByAppendingPathComponent:@"breathless-biber"];
    NSString *binList = self.bin;
    // The universal Biber launcher normally runs developer tools and expands a
    // Perl runtime into TMPDIR. Prefer its pre-expanded, read-only native copy.
    BOOL prepared = [NSFileManager.defaultManager isExecutableFileAtPath:[biber stringByAppendingPathComponent:@"thin/biber"]];
    if (prepared) binList = [NSString stringWithFormat:@"%@/thin:%@",biber,self.bin];
    self.environment = @[
        [@"PATH=" stringByAppendingFormat:@"%@:/usr/bin:/bin:/usr/sbin:/sbin", binList],
        [@"HOME=" stringByAppendingString:self.root],
        [@"TMPDIR=" stringByAppendingFormat:@"%@/", self.root],
        [@"TEXMFHOME=" stringByAppendingFormat:@"%@:%@",userTex,userTexAlt],
        [@"TEXMFVAR=" stringByAppendingFormat:@"%@/var",self.root],
        [@"TEXMFCONFIG=" stringByAppendingFormat:@"%@/config",self.root],
        // luaotfload needs a relative cache when openout_any is restricted.
        [@"TEXMFCACHE=./font-cache-" stringByAppendingString:NSUUID.UUID.UUIDString],
        [@"XDG_CACHE_HOME=" stringByAppendingFormat:@"%@/cache",self.root],
        @"openin_any=p", @"openout_any=p", @"shell_escape=f", @"TEXMF_OUTPUT_DIRECTORY=.",
        @"USER=breathless", @"LANG=en_US.UTF-8", @"LC_ALL=en_US.UTF-8", @"max_print_line=1000"
    ];
    if (prepared) self.environment = [self.environment arrayByAddingObject:[@"PAR_GLOBAL_TEMP=" stringByAppendingString:biber]];
}

static char **cStrings(NSArray<NSString *> *strings) {
    char **array = calloc(strings.count+1, sizeof(char *));
    for (NSUInteger i=0; i<strings.count; i++) array[i] = (char *)strings[i].UTF8String;
    return array;
}

static int spawnJob(NSArray<NSString *> *arguments, NSArray<NSString *> *environment, NSString *work,
                    const char *logpath, pid_t *child) {
    posix_spawn_file_actions_t files;
    posix_spawnattr_t attributes;
    int error = posix_spawn_file_actions_init(&files);
    if (error) return error;
    error = posix_spawnattr_init(&attributes);
    if (error) { posix_spawn_file_actions_destroy(&files); return error; }
    if (@available(macOS 26.0, *)) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
        error = posix_spawn_file_actions_addchdir(&files, work.fileSystemRepresentation);
#else
        error = posix_spawn_file_actions_addchdir_np(&files, work.fileSystemRepresentation);
#endif
    } else {
        error = posix_spawn_file_actions_addchdir_np(&files, work.fileSystemRepresentation);
    }
    if (!error) error = posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    if (!error) error = posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, logpath, O_CREAT|O_TRUNC|O_WRONLY|O_NOFOLLOW, 0600);
    if (!error) error = posix_spawn_file_actions_adddup2(&files, STDOUT_FILENO, STDERR_FILENO);
    if (!error) error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_CLOEXEC_DEFAULT);
    if (!error) error = posix_spawnattr_setpgroup(&attributes,0);
    if (!error) {
        char **argv = cStrings(arguments), **env = cStrings(environment);
        error = posix_spawn(child, argv[0], &files, &attributes, argv, env);
        free(argv);
        free(env);
    }
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&files);
    return error;
}

// The compiler may have created output files itself. Accept only regular,
// bounded files in this job and never follow a symlink returned by a project.
- (NSData *)readFile:(NSString *)file max:(NSUInteger)max {
    NSString *base = file.stringByDeletingLastPathComponent.stringByResolvingSymlinksInPath;
    if (![base isEqual:self.root] && ![base isEqual:self.work]) return nil;
    int fd = open(file.fileSystemRepresentation, O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
    if (fd < 0) return nil;
    struct stat st;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size < 0 || (uint64_t)st.st_size > max) {
        close(fd);
        return nil;
    }
    NSFileHandle *handle = [[NSFileHandle alloc] initWithFileDescriptor:fd closeOnDealloc:YES];
    NSData *data = [handle readDataUpToLength:max error:nil];
    [handle closeAndReturnError:nil];
    return data;
}

#import "texrecord.inc"
- (BOOL)run:(NSString *)binary arguments:(NSArray *)arguments {
    NSTimeInterval before=NSProcessInfo.processInfo.systemUptime;
    if (self.cancelled) return NO;
    NSString *executable = toolPath(self.bin,binary);
    if (!executable) {
        [self.log appendFormat:@"The selected TeX installation is missing %@.\n", binary];
        return NO;
    }
    NSArray *args = [[self.sandbox arrayByAddingObject:executable] arrayByAddingObjectsFromArray:arguments];
    NSString *trace = [self.root stringByAppendingPathComponent:@"compiler-output.txt"];
    pid_t pid = 0;
    int error = spawnJob(args, self.environment, self.work, trace.fileSystemRepresentation, &pid);
    if (error) {
        [self.log appendFormat:@"Could not start %@ in the local sandbox. %s\n",binary,strerror(error)];
        return NO;
    }
    int status = 0;
    NSString *stopReason = nil;
    for (;;) {
        pid_t result = waitpid(pid,&status,WNOHANG);
        if (result == pid) break;
        if (result == -1) {
            if (errno == EINTR) continue;
            [self.log appendFormat:@"Could not wait for %@ to exit. %s\n", binary,strerror(errno)];
            return NO;
        }
        struct stat st;
        if (self.cancelled) stopReason = cancelledMessage;
        else if (NSProcessInfo.processInfo.systemUptime >= self.deadline)
            stopReason = [NSString stringWithFormat:@"Compilation timed out after %.0f seconds.",self.timeout ?: 6];
        else if (self.outputPath && !lstat(self.outputPath.fileSystemRepresentation,&st) && (uint64_t)st.st_size>self.outputLimit)
            stopReason=@"Compilation exceeded your PDF size limit.";
        else if (self.memoryLimit) {
            uint64_t resident=texGroupMemory(pid);
            self.peakBytes=MAX(self.peakBytes,resident);
            if (resident>self.memoryLimit) stopReason=@"Compilation exceeded your process group memory limit.";
        }
        if (!stopReason && !lstat(trace.fileSystemRepresentation,&st) && (uint64_t)st.st_size > logLimit)
            stopReason = @"Compilation stopped because the log exceeded 2 MiB.";
        if (stopReason) {
            // The child has its own process group. Stop any latexmk helpers too.
            kill(-pid,SIGKILL);
            while (waitpid(pid,&status,0) == -1 && errno == EINTR) {}
            break;
        }
        usleep(25000);
    }
    [self.stages addObject:@{@"tool":binary,@"seconds":@(NSProcessInfo.processInfo.systemUptime-before)}];
    NSData *data = [self readFile:trace max:logLimit];
    if (data) [self.log appendFormat:@"\n%@\n",readLog(data)];
    if (stopReason) { [self.log appendString:stopReason]; return NO; }
    if (!data || self.log.length > logLimit) {
        [self.log appendString:@"The combined compiler log exceeded 2 MiB."];
        return NO;
    }
    if (WIFEXITED(status) && !WEXITSTATUS(status)) return YES;
    if ([self.log containsString:@"sandbox_apply:"]) {
        [self.log appendString:@"macOS could not isolate the compiler. Open breathless directly from Finder to compile."];
    } else if (WIFSIGNALED(status)) {
        [self.log appendFormat:@"%@ stopped with signal %d.",binary,WTERMSIG(status)];
    } else {
        [self.log appendFormat:@"%@ exited with status %d.",binary,WEXITSTATUS(status)];
    }
    return NO;
}

- (BOOL)runTeX:(NSString *)main jobName:(NSString *)stem {
    if ([self.engine isEqual:@"tectonic"]) {
        NSMutableArray *args = [@[@"--untrusted", @"--only-cached", @"--synctex", @"--keep-logs", @"--color", @"never",
                                  @"--outdir", @"."] mutableCopy];
        NSString *bundle = NSProcessInfo.processInfo.environment[@"BREATHLESS_TECTONIC_BUNDLE"];
        if (!bundle.isAbsolutePath) bundle = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"tectonic-bundle"];
        if ([NSFileManager.defaultManager fileExistsAtPath:bundle]) [args addObjectsFromArray:@[@"--bundle",bundle]];
        [args addObject:main];
        return [self run:self.engine arguments:args];
    }
    NSMutableArray *flags = [@[@"-recorder",@"-synctex=1", @"-interaction=nonstopmode", @"-file-line-error", @"-halt-on-error"] mutableCopy];
    // LuaTeX has no parse-first-line option.
    BOOL lua = [self.engine isEqual:@"lualatex"];
    // latexmk invokes other programs through its own command interpreter.
    // Only pass it simple input paths and a fixed, app-supplied command.
    BOOL simple = [main rangeOfString:@"[^a-zA-Z0-9_+./ -]" options:NSRegularExpressionSearch].location == NSNotFound;
    if (simple && toolPath(self.bin,@"latexmk")) {
        NSString *mode = @{@"pdflatex":@"-pdf", @"xelatex":@"-pdfxe", @"lualatex":@"-pdflua"}[self.engine];
        NSString *command = [NSString stringWithFormat:@"-%@=%@ %%O -no-shell-escape %@ %%S",
                             self.engine,self.engine,lua ? @"" : @"-no-parse-first-line"];
        NSArray *options = [@[@"-norc", mode, command, @"-g"] arrayByAddingObjectsFromArray:flags];
        return [self run:@"latexmk" arguments:[options arrayByAddingObject:main]];
    }
    // BasicTeX and small TeX Live installations may omit latexmk.
    if (!lua) [flags addObject:@"-no-parse-first-line"];
    NSArray *args = [flags arrayByAddingObjectsFromArray:@[@"-no-shell-escape", main]];
    [self.log appendString:@"\nRun number 1 of the engine\n"];
    if (![self run:self.engine arguments:args]) return NO;
    NSString *base = [self.work stringByAppendingPathComponent:stem];
    NSData *aux = [self readFile:[base stringByAppendingPathExtension:@"aux"] max:logLimit];
    BOOL bibliography = NO;
    if ([NSFileManager.defaultManager fileExistsAtPath:[base stringByAppendingPathExtension:@"bcf"]]) {
        if (![self run:@"biber" arguments:@[stem]]) return NO;
        bibliography = YES;
    } else if (aux && [readLog(aux) containsString:@"\\bibdata{"]) {
        if (![self run:@"bibtex" arguments:@[stem]]) return NO;
        bibliography = YES;
    }
    if ([self readFile:[base stringByAppendingPathExtension:@"idx"] max:logLimit].length) {
        if (![self run:@"makeindex" arguments:@[[stem stringByAppendingPathExtension:@"idx"]]]) return NO;
    }
    for (int pass=0; pass<4; pass++) {
        [self.log appendFormat:@"\nRun number %d of the engine\n",pass+2];
        if (![self run:self.engine arguments:args]) return NO;
        NSData *updated = [self readFile:[base stringByAppendingPathExtension:@"aux"] max:logLimit];
        if ((pass || !bibliography) && (!updated || [updated isEqualToData:aux])) break;
        if (updated && ![updated isEqualToData:aux]) [self.log appendString:@"\nReferences changed in the auxiliary file. Rerun to read the new values.\n"];
        aux = updated;
    }
    return YES;
}

- (NSData *)build:(NSDictionary<NSString *, NSData *> *)files main:(NSString *)main engine:(NSString *)engine {
    self.log = [NSMutableString string];
    self.stages=[NSMutableArray array];
    self.deadline = NSProcessInfo.processInfo.systemUptime + self.timeout;
    if (![BLTeXCompiler isValidProjectPath:main] || ![@[@"tex",@"ltx"] containsObject:main.pathExtension.lowercaseString] ||
        !files[main] || [main.lastPathComponent hasPrefix:@"-"]) {
        [self.log appendString:@"Select an existing .tex or .ltx file as the project’s main file."];
        return nil;
    }
    if (![BLTeXCompiler.engines containsObject:engine]) {
        [self.log appendString:@"Choose a supported LaTeX compiler."];
        return nil;
    }
    NSString *path = compilerFor(engine,files[main]);
    if (!path) {
        [self.log appendFormat:@"Couldn’t find a TeX engine for %@. Check the compiler setting and any %% !TeX program directive. ",engine];
        [self.log appendString:bundledBin() ? @"If the built-in compiler is missing, replace breathless with a complete app bundle."
                                            : @"Run scripts/setup-tex.sh or set BREATHLESS_TEX_BIN to a TeX Live bin directory."];
        return nil;
    }
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *template = [NSTemporaryDirectory() stringByAppendingPathComponent:@"breathless-tex.XXXXXX"];
    char *name = strdup(template.fileSystemRepresentation);
    if (mkdtemp(name)) {
        self.root = [fm stringWithFileSystemRepresentation:name length:strlen(name)].stringByResolvingSymlinksInPath;
    }
    free(name);
    if (!self.root) { [self.log appendString:@"Couldn’t create a temporary project."]; return nil; }
    self.work = [self.root stringByAppendingPathComponent:@"project"];
    for (NSString *directory in @[@"cache", @"var", @"config"]) {
        if (![fm createDirectoryAtPath:[self.root stringByAppendingPathComponent:directory]
           withIntermediateDirectories:NO attributes:nil error:nil]) {
            [self.log appendString:@"Couldn’t create a temporary TeX cache."];
            return nil;
        }
    }
    [self configureFor:path];
    NSString *stem = main.lastPathComponent.stringByDeletingPathExtension;
    NSString *output = [stem stringByAppendingPathExtension:@"pdf"];
    BOOL builtIn = [self.bin isEqual:bundledBin().stringByResolvingSymlinksInPath];
    [self.log appendFormat:@"%@   ·   %@   ·   %@\n",self.engine,main,builtIn ? @"Built-in TeX Live" : @"Local TeX"];
    for (NSString *file in files) {
        if (self.cancelled) return nil;
        if (![BLTeXCompiler isValidProjectPath:file] || ![files[file] isKindOfClass:NSData.class]) {
            [self.log appendString:@"A file has an invalid project path or unreadable contents."];
            return nil;
        }
        if ([file caseInsensitiveCompare:output] == NSOrderedSame ||
            [file.lowercaseString hasSuffix:@".synctex.gz"] || [file.lowercaseString hasSuffix:@".synctex"]) continue;
        NSString *destination = [self.work stringByAppendingPathComponent:file];
        NSError *error = nil;
        if (![fm createDirectoryAtPath:destination.stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:&error] ||
            ![files[file] writeToFile:destination options:NSDataWritingWithoutOverwriting error:&error]) {
            [self.log appendFormat:@"Couldn’t stage %@. %@",file,error.localizedDescription];
            return nil;
        }
    }
    NSString *input = [main hasPrefix:@"-"] ? [@"./" stringByAppendingString:main] : main;
    self.outputPath=[self.work stringByAppendingPathComponent:output];
    BOOL success=[self runTeX:input jobName:stem];
    if (!self.cancelled) [self collectRecords:files stem:stem];
    if (!success) return nil;
    NSData *pdf = [self readFile:self.outputPath max:self.outputLimit];
    if (!pdf && self.outputLimit<256*1024*1024) { [self.log appendString:@"No PDF within the configured output size limit."]; return nil; }
    if (pdf.length < 5 || memcmp(pdf.bytes,"%PDF-",5)) {
        [self.log appendString:@"No valid PDF was produced. Check that the document has content and the PDF fits within 256 MiB."];
        return nil;
    }
    if (toolPath(self.bin,@"synctex")) {
        for (NSString *suffix in @[@"synctex.gz",@"synctex"]) {
            NSString *map=[self.work stringByAppendingPathComponent:[stem stringByAppendingPathExtension:suffix]];
            NSData *index=[self readFile:map max:64*1024*1024];
            if (!index.length) continue;
            BLTeXMap *sync=[BLTeXMap new];
            sync.bin=self.bin; sync.directory=self.work; sync.index=index; sync.pdf=pdf;
            sync.paths=[NSSet setWithArray:files.allKeys]; sync.suffix=suffix;
            self.sourceMap=sync;
            break;
        }
    }
    return pdf;
}
@end

@interface BLTeXCompiler ()
@property (nonatomic, strong) BLTeXJob *current;
@property (nonatomic, strong, readwrite) NSDictionary *record;
@property (nonatomic, copy, readwrite) NSString *distribution;
@property (nonatomic, strong, readwrite) BLTeXMap *sourceMap;
@end

@implementation BLTeXCompiler
+ (NSArray<NSString *> *)engines {
    NSArray *engines = @[@"Automatic", @"pdfLaTeX", @"XeLaTeX", @"LuaLaTeX"];
    if (compilerFor(@"Tectonic",nil)) return [engines arrayByAddingObject:@"Tectonic"];
    return engines;
}

+ (BOOL)isValidProjectPath:(NSString *)path {
    if (![path isKindOfClass:NSString.class] || !path.length || path.length>1024 || path.isAbsolutePath ||
        [path hasPrefix:@"~"] || [path containsString:@"\\"] || [path containsString:@":"] ||
        [path rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound) return NO;
    for (NSString *part in [path componentsSeparatedByString:@"/"]) {
        if (!part.length || [part isEqual:@"."] || [part isEqual:@".."]) return NO;
    }
    return YES;
}

- (void)compileFiles:(NSDictionary<NSString *,NSData *> *)files main:(NSString *)main
              engine:(NSString *)engine completion:(void (^)(NSData *,NSString *))completion {
    [self cancel];
    BLTeXJob *job = [BLTeXJob new];
    self.current = job;
    job.timeout=MIN(jobTimeout,MAX(1,[self.limits[@"seconds"] doubleValue] ?: jobTimeout));
    job.outputLimit=MIN(256,MAX(1,[self.limits[@"output"] integerValue] ?: 256))*1024ULL*1024;
    NSInteger memory=[self.limits[@"memory"] integerValue];
    job.memoryLimit=memory ? MIN(65536,MAX(32,memory))*1024ULL*1024 : 0;
    NSDictionary *snapshot = [files copy];
    NSString *input = [main copy], *mode = [engine copy];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        @autoreleasepool {
            NSData *pdf = [job build:snapshot main:input engine:mode];
            if (job.root) [NSFileManager.defaultManager removeItemAtPath:job.root error:nil];
            dispatch_async(dispatch_get_main_queue(), ^{
                if (job==self.current && !job.cancelled) {
                    self.sourceMap=job.sourceMap; self.record=job.record;
                    self.distribution=[[job.bin.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent
                        stringByAppendingPathComponent:@"texmf-dist"] stringByResolvingSymlinksInPath];
                }
                if (job.cancelled) completion(nil,cancelledMessage);
                else completion(pdf,[job.log copy]);
            });
        }
    });
}

- (void)cancel { self.current.cancelled = YES; }
- (void)dealloc { [self cancel]; }
@end
