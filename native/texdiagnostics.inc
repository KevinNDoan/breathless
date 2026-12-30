
static NSDictionary *texKit(NSDictionary *files,NSDictionary *record,NSString *tree,NSString *main) {
    if (!files[main] || ![record[@"dependencies"] count] || ![tree.lastPathComponent isEqual:@"texmf-dist"]) return nil;
    NSMutableDictionary *kit=[NSMutableDictionary dictionary];
    for (NSString *file in files) {
        if (![BLTeXCompiler isValidProjectPath:file]) return nil;
        kit[[@"project" stringByAppendingPathComponent:file]]=files[file];
    }
    unsigned long long copied=0;
    for (NSDictionary *dep in record[@"dependencies"]) {
        if (![dep[@"origin"] isEqual:@"TeX Live"]) continue;
        NSString *name=dep[@"name"]; if (![BLTeXCompiler isValidProjectPath:name]) return nil;
        NSString *p=[tree stringByAppendingPathComponent:name];
        if (![p.stringByResolvingSymlinksInPath hasPrefix:[tree stringByAppendingString:@"/"]]) return nil;
        NSDictionary *info=[NSFileManager.defaultManager attributesOfItemAtPath:p error:nil];
        if (![info.fileType isEqual:NSFileTypeRegular] || info.fileSize!=[dep[@"bytes"] unsignedLongLongValue] ||
            (copied+=info.fileSize)>256*1024*1024) return nil;
        NSData *bytes=[NSData dataWithContentsOfFile:p options:NSDataReadingMappedIfSafe error:nil];
        if (!bytes) return nil;
        kit[[@"texmf" stringByAppendingPathComponent:name]]=bytes;
    }
    kit[@"build.json"]=[NSJSONSerialization dataWithJSONObject:record options:NSJSONWritingPrettyPrinted error:nil];
    NSString *guide=[NSString stringWithFormat:@"Main file  %@\nEngine  %@\n%@\n\nUse the matching TeX Live release. Set TEXMFHOME to the absolute path of the texmf folder beside this file. Open the project folder, select the main file and engine above, and compile there with shell escape disabled. Run the bibliography tool as needed and repeat until references settle. See build.json for the recorded passes. The kit includes the project and recorded texmf-dist inputs. Binaries, caches, system fonts and external tools are separate. Check redistribution permissions before sharing.\n",main,record[@"engine"],record[@"version"]];
    if ([record[@"versions"] count]) guide=[guide stringByAppendingFormat:@"\nRuntime details\n%@\n",[record[@"versions"] componentsJoinedByString:@"\n"]];
    if ([record[@"external"] count]) guide=[guide stringByAppendingFormat:@"\nOther inputs to check on the destination Mac\n%@\nThese filenames come from the recorder. Install the corresponding fonts, packages or engine formats separately.\n",[record[@"external"] componentsJoinedByString:@"\n"]];
    kit[@"README.txt"]=[guide dataUsingEncoding:NSUTF8StringEncoding]; return kit;
}
- (void)exportKit {
    NSDictionary *record=self.successfulRecord,*files=self.mappedInputs;
    NSString *tree=self.recordTree,*root=self.root;
    NSWindow *parent=self.window;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSDictionary *kit=texKit(files,record,tree,root); NSData *out=kit ? zipProject(kit) : nil;
        dispatch_async(dispatch_get_main_queue(),^{
            if (self.window!=parent || record!=self.successfulRecord) return;
            if (!out) { [self showError:@"Rebuild with TeX Live and verify the recorded runtime files are available and under 256 MiB."]; return; }
            [self exportData:out name:[root.stringByDeletingPathExtension.lastPathComponent stringByAppendingString:@"-reproduction.zip"] type:UTTypeZIP];
        });
    });
}
static NSArray *texTrials(NSString *source) {
    NSMutableArray *trials=[NSMutableArray array];
    for (NSTextCheckingResult *m in texMatches(source,@"\\\\(?:usepackage|RequirePackage)\\s*(?:\\[[^\\]]*\\])?\\{([^{}]+)\\}")) {
        if (trials.count>=24) break;
        [trials addObject:@[[source substringWithRange:[m rangeAtIndex:1]],[NSValue valueWithRange:m.range]]];
    }
    return trials;
}
- (void)testPackage:(NSUInteger)i trials:(NSArray *)trials source:(NSString *)source
              files:(NSDictionary *)files results:(NSMutableArray *)results {
    if (i>=trials.count) {
        self.isolation=nil;
        BLReviewRows(self.window,@"Package isolation",@"Each build omitted one import in a fresh copy. A successful trial identifies a candidate for investigation.",results,nil,NO,nil);
        return;
    }
    NSMutableDictionary *copy=[files mutableCopy];
    NSString *modified=[source stringByReplacingCharactersInRange:[trials[i][1] rangeValue] withString:@""];
    NSStringEncoding encoding=0; decodeSource(files[self.root],&encoding,NULL);
    NSData *bytes=[modified dataUsingEncoding:encoding ?: NSUTF8StringEncoding];
    if (!bytes) { self.isolation=nil; [self showError:@"Cannot encode this isolated source."]; return; }
    copy[self.root]=bytes;
    BLTeXCompiler *job=self.isolation;
    NSUInteger revision=self.revision;
    [job compileFiles:copy main:self.root engine:self.engine completion:^(NSData *pdf,NSString *log){
        if (job!=self.isolation) return;
        if (revision!=self.revision) { self.isolation=nil; [self showError:@"Package isolation stopped because the project changed."]; return; }
        [results addObject:@[trials[i][0],pdf.length ? @"Build succeeded without this import" : [NSString stringWithFormat:@"Still failed · %@",[texTrim(log) componentsSeparatedByString:@"\n"].lastObject ?: @"No PDF"]]];
        [self testPackage:i+1 trials:trials source:source files:files results:results];
    }];
}
- (NSArray *)recorderRows:(NSInteger)mode {
    NSDictionary *record=self.compiler.record;
    NSMutableArray *rows=[NSMutableArray array];
    NSString *inventory=nil;
    if (!mode && self.compiler.distribution) inventory=[NSString stringWithContentsOfFile:[self.compiler.distribution stringByAppendingPathComponent:@"ls-R"] encoding:NSUTF8StringEncoding error:nil];
    for (NSDictionary *dep in record[mode==2 ? @"generated" : @"dependencies"]) {
        NSString *name=dep[@"name"],*filename=name.lastPathComponent;
        if (!mode && ![@[@"sty",@"cls",@"def",@"clo"] containsObject:filename.pathExtension]) continue;
        BOOL shadows=!mode && [dep[@"origin"] isEqual:@"Project"] && [inventory containsString:[NSString stringWithFormat:@"\n%@\n",filename]];
        NSString *origin=shadows ? @"Local override of TeX Live" : dep[@"origin"] ?: @"Removed after build";
        NSString *size=[NSByteCountFormatter stringFromByteCount:[dep[@"bytes"] longLongValue] countStyle:NSByteCountFormatterCountStyleFile];
        NSString *via=[dep[@"via"] length] ? [@" · " stringByAppendingString:dep[@"via"]] : @"";
        [rows addObject:@[name,[NSString stringWithFormat:@"%@ · %@  %@%@",origin,size,dep[@"date"] ?: @"",via]]];
    }
    if (mode==1) for (NSString *name in record[@"external"])
        [rows addObject:@[name,@"External dependency · verify separately before moving the project"]];
    return rows;
}
static NSArray *texPassRows(NSArray *records) {
    NSMutableArray *lines=[NSMutableArray array];
    NSString *pass=@"Initial run";
    BOOL found=NO;
    for (NSString *line in records) {
        if ([line hasPrefix:@"Run number"]) { pass=line; continue; }
        BOOL change=[line containsString:@"Label(s) may have changed"] ||
                    [line containsString:@"References changed"] ||
                    [line containsString:@"Rerun to get cross-references"] ||
                    [line containsString:@"Rerun to get outlines"];
        if (!found && change) {
            found=YES;
            [lines insertObject:@[@"First reported reference change",
                [pass stringByAppendingString:@" · Recompile to read the updated labels and destinations."]] atIndex:0];
        }
        [lines addObject:@[line,pass]];
    }
    return lines;
}
- (void)diagnoseBuild:(NSMenuItem *)sender {
    NSInteger mode=sender.tag; NSString *title=sender.title;
    if (mode>=3 && mode<=5) { [self goTexRows:[self buildChecks:mode-3] title:title hint:@"Literal references and includes. Select a location to inspect it."]; return; }
    if (mode==6) {
        if (self.isolation) { [self.isolation cancel]; self.isolation=nil; return; }
        NSString *source=self.mainSource; NSArray *trials=texTrials(source);
        if (!trials.count) { [self showError:@"No package imports found in the main file."]; return; }
        BLChoice(self.window,@"Isolate package imports",[NSString stringWithFormat:@"Try %lu separate builds, each with one import omitted. The original stays intact. Stop from this menu at any time.",trials.count],@"Run trials",@"Cancel",^(BOOL yes){
            if (!yes) return;
            self.isolation=[BLTeXCompiler new]; self.isolation.limits=self.settingsData[@"limits"];
            [self testPackage:0 trials:trials source:source files:self.files.copy results:[NSMutableArray array]];
        }); return;
    }
    if (mode==11) {
        NSDictionary *l=self.settingsData[@"limits"];
        BLTextPrompt(self.window,title,@"Seconds (1–180), memory in MiB (32–65536, 0 disables), PDF in MiB (1–256).",
             [NSString stringWithFormat:@"%@, %@, %@",l[@"seconds"] ?: @180,l[@"memory"] ?: @0,l[@"output"] ?: @256],^(NSString *entry){
            NSDictionary *limits=texLimits(entry); if (!limits) { [self showError:@"Use three whole numbers in the displayed ranges."]; return; }
            self.settingsData[@"limits"]=limits; if (self.changed) self.changed();
        }); return;
    }
    if (mode==12) {
        [self exportKit]; return;
    }
    if (mode==8 || mode==9) {
        NSData *pdf=self.renderedPDF,*other=mode==9 ? self.priorPDF : nil;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            NSArray *rows=texPDFReport(pdf,other);
            dispatch_async(dispatch_get_main_queue(),^{
                if (self.renderedPDF!=pdf) return;
                if (!rows.count) BLMessage(self.window,title,other ? @"No differences in the inspected page content." : @"No font resources found.");
                else BLReviewRows(self.window,title,other ? @"Compares text, font resources, image streams and page bounds. Metadata is ignored." : @"Font resources by page and embedding status.",rows,nil,NO,nil);
            });
        }); return;
    }
    NSArray *rows; NSString *hint=@"Recorded during the latest build. Requesters are inferred from direct imports.";
    if (mode==7) {
        rows=texPassRows(self.compiler.record[@"passes"]);
        hint=@"Passes and rerun reasons reported by the compiler. A warning may affect more than one label.";
    } else if (mode==10) { rows=self.timingReport; hint=@"Successful builds · Change from the preceding run by tool."; }
    else { rows=[self recorderRows:mode]; if (mode==2) hint=@"The compiler already removed these files with its private build folder. Project files are untouched."; }
    if (rows.count) BLReviewRows(self.window,title,hint,rows,nil,NO,nil);
    else BLMessage(self.window,title,@"No matching records. Compile with TeX Live to collect build data.");
}
- (NSMenu *)diagnosticMenu {
    NSMenu *m=actions(@"Diagnostics & reproducibility");
    NSArray *names=@[@"Package paths & overrides",@"Build dependencies",@"Generated files",@"Unresolved citations",@"Duplicate labels",@"Project portability",
        self.isolation ? @"Stop package isolation" : @"Isolate package imports…",@"Passes & reference changes",@"PDF fonts",@"Compare last two PDFs",@"Build times",@"Build limits…",@"Export reproduction kit…"];
    for (NSInteger i=0;i<(NSInteger)names.count;i++) {
        if (i==3 || i==7 || i==11) [m addItem:NSMenuItem.separatorItem];
        NSMenuItem *command=item(m,names[i],nil,self,@selector(diagnoseBuild:)); command.tag=i;
        command.enabled=i==12 ? self.successfulRecord && !self.partialOutput && self.renderedRevision==self.revision :
            i==8 ? self.renderedPDF!=nil : i==9 ? self.priorPDF!=nil : i==11 ? !self.readOnly : YES;
    }
    return m;
}
