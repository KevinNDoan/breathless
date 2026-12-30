// Core Spotlight is optional. An index is created only by explicit consent,
// under a random namespace independent of the path to the user's library.
- (NSArray *)indexRecords:(NSArray *)files settings:(NSDictionary *)settings {
    NSMutableArray *output=[NSMutableArray array];
    for (NSDictionary *file in files) {
        NSString *folder=@"";
        for (NSString *candidate in [settings[@"folders"] componentsSeparatedByString:@","]) {
            NSString *root=[candidate stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            if (!root.length) continue;
            if (([root isEqual:@"/"] && ![file[@"folder"] length]) || [file[@"folder"] isEqual:root] || [file[@"folder"] hasPrefix:[root stringByAppendingString:@"/"]]) { folder=root;break; }
        }
        if (!folder.length) continue;
        NSMutableDictionary *item=[@{@"id":file[@"id"]} mutableCopy];
        if ([settings[@"title"] boolValue]) item[@"title"]=file[@"title"];
        if ([settings[@"description"] boolValue]) item[@"description"]=file[@"organization"][@"description"] ?: @"";
        [output addObject:item];
    }
    return output;
}
- (void)configureLibrarySpotlight:(BOOL)remove {
    if (!remove) {
        NSDictionary *saved=self.libraryPreferences[@"spotlight"];
        BLProjectForm(self.window,@"Index in macOS Spotlight",@[
            @[@"folders",@"Folders, separated by commas. / means top level.",saved[@"folders"] ?: self.browser.folderPath ?: @""],
            @[@"title",@"Include titles",saved[@"title"] ?: @YES],
            @[@"description",@"Include file descriptions",saved[@"description"] ?: @NO]],
            @"Index now",^(NSDictionary *values) {
            if (![values[@"folders"] length] || (![values[@"title"] boolValue] && ![values[@"description"] boolValue])) {
                [self showError:@"Select at least one folder and one metadata field."];return;
            }
            self.libraryPreferences[@"spotlight"]=values;[self configureLibraryIndex:values];
        });
    } else [self configureLibraryIndex:nil];
}
- (void)configureLibraryIndex:(NSDictionary *)settings {
    [[NSBundle bundleWithPath:@"/System/Library/Frameworks/CoreSpotlight.framework"] load];
    Class indexType=NSClassFromString(@"CSSearchableIndex"),itemType=NSClassFromString(@"CSSearchableItem"),attributesType=NSClassFromString(@"CSSearchableItemAttributeSet");
    CSSearchableIndex *index=[indexType defaultSearchableIndex];
    if (!index || !itemType || !attributesType) { [self showError:@"Core Spotlight is unavailable."];return; }
    NSString *domain=self.libraryPreferences[@"indexDomain"] ?: [@"breathless." stringByAppendingString:NSUUID.UUID.UUIDString];
    self.libraryPreferences[@"indexDomain"]=domain;
    if (!settings) [self.libraryPreferences removeObjectForKey:@"spotlight"];
    [self saveLibraryPreferences];
    NSMutableArray *items=[NSMutableArray array];
    NSArray *files=settings ? [self libraryQuery:@{@"action":@"catalog"}][@"files"] : @[];
    for (NSDictionary *record in [self indexRecords:files settings:settings]) {
        CSSearchableItemAttributeSet *attrs=[[attributesType alloc]initWithContentType:UTTypeText];
        attrs.title=record[@"title"] ?: @"breathless";attrs.contentDescription=record[@"description"];
        NSString *identifier=[NSString stringWithFormat:@"%@/%@",domain,record[@"id"]];
        CSSearchableItem *item=[[itemType alloc]initWithUniqueIdentifier:identifier domainIdentifier:domain attributeSet:attrs];
        [items addObject:item];
    }
    void (^done)(NSError *)=^(NSError *error){
        dispatch_async(dispatch_get_main_queue(),^{
            if (error) [self showError:error.localizedDescription];
            else BLMessage(self.window,@"Spotlight",settings ? [NSString stringWithFormat:@"%lu files indexed. Run again to refresh the index after changes.",items.count] : @"Removed the Spotlight index for this library.");
        });
    };
    [index deleteSearchableItemsWithDomainIdentifiers:@[domain] completionHandler:^(NSError *error){
        if (error || !items.count) done(error);else [index indexSearchableItems:items completionHandler:done];
    }];
}
- (BOOL)application:(NSApplication *)app continueUserActivity:(NSUserActivity *)activity restorationHandler:(void (^)(NSArray<id<NSUserActivityRestoring>> *))handler {
    (void)app;(void)handler;
    NSString *domain=self.libraryPreferences[@"indexDomain"]; if (!domain.length || !self.window) return NO;
    for (id value in activity.userInfo.allValues) {
        if (![value isKindOfClass:NSString.class] || ![value hasPrefix:[domain stringByAppendingString:@"/"]]) continue;
        uint64_t key=[[value lastPathComponent] longLongValue];
        if (!key) return NO;
        [self libraryOpenFile:key];return YES;
    }
    return NO;
}
// Passwords are handled by the macOS disk image agent. No passphrase is
// passed on the command line, in the environment or through app preferences.
- (NSData *)diskImageTask:(NSArray *)args error:(NSError **)error {
    NSTask *task=[NSTask new];task.executableURL=[NSURL fileURLWithPath:@"/usr/bin/hdiutil"];
    task.arguments=args;NSPipe *pipe=[NSPipe pipe];task.standardOutput=pipe;task.standardInput=NSFileHandle.fileHandleWithNullDevice;
    task.standardError=NSFileHandle.fileHandleWithNullDevice;
    if (![task launchAndReturnError:error]) return nil;
    NSData *output=[pipe.fileHandleForReading readDataToEndOfFile]; [task waitUntilExit];
    if (task.terminationStatus) {
        if (error) *error=[NSError errorWithDomain:NSCocoaErrorDomain code:NSFileReadUnknownError userInfo:@{NSLocalizedDescriptionKey:@"macOS could not open the encrypted image. Check the passphrase, available space and whether the image is already mounted."}];
        return nil;
    }
    return output;
}
- (void)managePrivateLibrary:(NSString *)op {
    NSString *message=@"macOS protects a separate library in an encrypted disk image. Keep the passphrase and a backup of the closed image somewhere safe. There is no reset. The current library stays where it is. Files exported outside the image are not encrypted by breathless. After quitting the private window, check that the volume has ejected in Finder.";
    if ([op isEqual:@"vaultHelp"]) { BLMessage(self.window,@"Private library recovery",message);return; }
    BOOL create=[op isEqual:@"createVault"];
    BLChoice(self.window,create ? @"Create a private library?" : @"Open a private library?",message,@"Continue",@"Cancel",^(BOOL yes){
        if (!yes) return;
        NSSavePanel *panel=create ? NSSavePanel.savePanel : NSOpenPanel.openPanel;
        panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"sparsebundle"] ?: UTTypePackage];
        if (create) panel.nameFieldStringValue=@"Private library.sparsebundle";
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response){
            if (response!=NSModalResponseOK) return;
            NSURL *url=panel.URL;
            if (create && [NSFileManager.defaultManager fileExistsAtPath:url.path]) { [self showError:@"Choose a new name. Existing images are never overwritten."];return; }
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
                NSError *problem=nil;
                if (create) [self diskImageTask:@[@"create",@"-size",@"32g",@"-type",@"SPARSEBUNDLE",@"-fs",@"APFS",@"-volname",@"Private breathless",@"-encryption",@"AES-256",@"-agentpass",url.path] error:&problem];
                NSData *status=problem ? nil : [self diskImageTask:@[@"isencrypted",@"-plist",url.path] error:&problem];
                NSDictionary *state=status ? [NSPropertyListSerialization propertyListWithData:status options:0 format:NULL error:&problem] : nil;
                BOOL encrypted=[state[@"encrypted"] boolValue];
                NSData *result=encrypted ? [self diskImageTask:@[@"attach",@"-nobrowse",@"-noautoopen",@"-agentpass",@"-plist",url.path] error:&problem] : nil;
                NSDictionary *info=result ? [NSPropertyListSerialization propertyListWithData:result options:0 format:NULL error:&problem] : nil;
                NSString *mount=nil;for (NSDictionary *entity in info[@"system-entities"]) if (entity[@"mount-point"]) mount=entity[@"mount-point"];
                dispatch_async(dispatch_get_main_queue(),^{
                    if (!mount.length) { [self showError:problem.localizedDescription ?: @"Only encrypted sparse bundles are supported."];return; }
                    NSString *dir=[mount stringByAppendingPathComponent:@"breathless.noindex"];
                    if (![dir.stringByResolvingSymlinksInPath.stringByStandardizingPath isEqual:dir.stringByStandardizingPath]) {
                        [self showError:@"The library directory is linked elsewhere. Eject the image in Finder."];return;
                    }
                    NSTask *app=[NSTask new];app.executableURL=NSBundle.mainBundle.executableURL;
                    NSMutableDictionary *env=NSProcessInfo.processInfo.environment.mutableCopy;env[@"BREATHLESS_DATA_DIR"]=dir;
                    app.environment=env;
                    app.terminationHandler=^(NSTask *task){
                        (void)task;
                        if (![self diskImageTask:@[@"detach",mount] error:NULL]) dispatch_async(dispatch_get_main_queue(),^{
                            [self showError:@"The private volume is still mounted. Close any open files and eject it in Finder."];
                        });
                    };
                    NSError *error=nil;if (![app launchAndReturnError:&error]) [self showError:[error.localizedDescription stringByAppendingString:@" Eject the private volume in Finder."]];
                });
            });
        }];
    });
}
