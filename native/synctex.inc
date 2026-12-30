@interface BLTeXJob (SyncQuery)
- (void)configureFor:(NSString *)path;
- (BOOL)run:(NSString *)binary arguments:(NSArray *)arguments;
@end

@interface BLTeXMap ()
@property (nonatomic,copy) NSString *bin,*directory,*suffix;
@property (nonatomic,strong) NSSet<NSString *> *paths;
@property (nonatomic,strong) NSData *index,*pdf;
@property (nonatomic,strong) dispatch_queue_t queue;
@property (nonatomic,strong) BLTeXJob *reader;
@end

@implementation BLTeXMap
- (instancetype)init {
    if ((self=[super init])) _queue=dispatch_queue_create("breathless.synctex",DISPATCH_QUEUE_SERIAL);
    return self;
}
- (void)dealloc {
    if (_reader.root) [NSFileManager.defaultManager removeItemAtPath:_reader.root error:nil];
}
// The compiler’s job tree is always discarded. A query only needs two
// outputs, isolated from the source files and from the user's environment.
- (BOOL)prepare {
    if (self.reader) return YES;
    NSString *tool=toolPath(self.bin,@"synctex");
    if (!tool) return NO;
    char *tmp=strdup([NSTemporaryDirectory() stringByAppendingPathComponent:@"breathless-sync.XXXXXX"].fileSystemRepresentation);
    NSString *folder=mkdtemp(tmp) ? [NSString stringWithUTF8String:tmp].stringByResolvingSymlinksInPath : nil;
    free(tmp);
    if (!folder) return NO;
    NSString *sync=[@"preview" stringByAppendingPathExtension:self.suffix];
    if (![self.index writeToFile:[folder stringByAppendingPathComponent:sync] atomically:NO] ||
        ![self.pdf writeToFile:[folder stringByAppendingPathComponent:@"preview.pdf"] atomically:NO]) {
        [NSFileManager.defaultManager removeItemAtPath:folder error:nil];
        return NO;
    }
    BLTeXJob *job=[BLTeXJob new];
    job.root=job.work=folder;
    [job configureFor:tool];
    self.reader=job;
    self.index=nil; self.pdf=nil;
    return YES;
}
- (NSArray *)query:(NSArray *)args {
    if (![self prepare]) return @[];
    self.reader.log=[NSMutableString string];
    self.reader.deadline=NSProcessInfo.processInfo.systemUptime+6;
    if (![self.reader run:@"synctex" arguments:args]) return @[];
    NSMutableArray *result=[NSMutableArray array];
    NSMutableDictionary *current=nil;
    for (NSString *row in [self.reader.log componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet]) {
        if ([row hasPrefix:@"Output:"]) {
            if (result.count>=2048) break;
            current=[NSMutableDictionary dictionary];
            [result addObject:current];
        } else if ([row isEqual:@"SyncTeX result end"]) break;
        else if (current) {
            NSRange separator=[row rangeOfString:@":"];
            if (separator.location==NSNotFound) continue;
            current[[row substringToIndex:separator.location]]=[row substringFromIndex:NSMaxRange(separator)];
        }
    }
    return result;
}
- (void)locateFile:(NSString *)file line:(NSUInteger)line column:(NSUInteger)column completion:(void (^)(NSArray<NSDictionary *> *))completion {
    if (![self.paths containsObject:file] || !line) { completion(@[]); return; }
    dispatch_async(self.queue, ^{
        NSString *input=[NSString stringWithFormat:@"%lu:%lu:%@",line,column,file];
        NSArray *rows=[self query:@[@"view",@"-i",input,@"-o",@"preview.pdf"]];
        NSMutableArray *boxes=[NSMutableArray array];
        for (NSDictionary *row in rows) {
            NSInteger page=[row[@"Page"] integerValue];
            CGFloat x=[row[@"h"] doubleValue], y=[row[@"v"] doubleValue];
            CGFloat w=[row[@"W"] doubleValue], h=[row[@"H"] doubleValue];
            if (page<1 || !row[@"h"] || !row[@"v"] || !isfinite(x+y+w+h) ||
                fabs(x)+fabs(y)+fabs(w)+fabs(h)>1e6) continue;
            NSRect box=NSMakeRect(x,y-MAX(h,4),MAX(w,5),MAX(h,4));
            [boxes addObject:@{@"page":@(page),@"rect":[NSValue valueWithRect:box]}];
        }
        dispatch_async(dispatch_get_main_queue(),^{ completion(boxes); });
    });
}
- (void)locatePage:(NSUInteger)page point:(NSPoint)p completion:(void (^)(NSString *,NSUInteger,NSInteger))completion {
    dispatch_async(self.queue, ^{
        NSString *out=[NSString stringWithFormat:@"%lu:%.4f:%.4f:preview.pdf",page,p.x,p.y];
        NSString *found=nil;
        NSInteger line=0,column=0;
        for (NSDictionary *row in [self query:@[@"edit",@"-o",out]]) {
            NSString *path=row[@"Input"];
            if (!path.length || [row[@"Line"] integerValue]<=0) continue;
            NSString *prefix=[self.directory stringByAppendingString:@"/"];
            // Resolve only lexical project paths. Never open arbitrary paths
            // reported by an index, including installed class/package files.
            if ([path hasPrefix:@"/private/var/"]) path=[path substringFromIndex:8];
            if ([prefix hasPrefix:@"/private/var/"]) prefix=[prefix substringFromIndex:8];
            if ([path hasPrefix:prefix]) path=[path substringFromIndex:prefix.length];
            if (path.isAbsolutePath) continue;
            path=[[path pathComponents] componentsJoinedByString:@"/"];
            while ([path hasPrefix:@"./"]) path=[path substringFromIndex:2];
            path=[path stringByReplacingOccurrencesOfString:@"/./" withString:@"/"];
            if (![self.paths containsObject:path]) continue;
            found=path; line=[row[@"Line"] integerValue]; column=[row[@"Column"] integerValue]; break;
        }
        dispatch_async(dispatch_get_main_queue(),^{ completion(found,line,column); });
    });
}
@end
