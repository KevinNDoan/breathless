static void checkProjectUndo(BLTeXEditor *e, NSURL *temp) {
    BLFiles *files=@{@"main.tex":utf8(@"One"),@"chapter.tex":utf8(@"Two")};
    NSString *saved=packProject(files,@"main.tex",@"Automatic");
    [e loadProject:saved body:@""];
    [e.source insertText:@"!" replacementRange:NSMakeRange(3,0)];
    [e setMainFile:[[e fileMenu:@"chapter.tex"] itemWithTitle:@"Set as main file"]];
    check([e.root isEqual:@"chapter.tex"],@"Set a new TeX root");
    [e undo:nil];
    check([e.root isEqual:@"main.tex"] && [e.mainSource isEqual:@"One!"],@"Undo changing main without rolling back preceding typing");
    [e undo:nil]; check([e.mainSource isEqual:@"One"],@"Prior typing remains undoable");
    [e redo:nil]; [e redo:nil];
    check([e.root isEqual:@"chapter.tex"] && [e.files[@"main.tex"] isEqual:utf8(@"One!")],@"Redo typed source and main change separately");
    NSString *other=BLTeXCompiler.engines.lastObject;
    [e changeEngine:[[e.compilerMenu itemWithTitle:@"Compiler"].submenu itemWithTitle:other]];
    check([e.engine isEqual:other],@"Select another compiler");
    [e undo:nil]; check([e.engine isEqual:@"Automatic"] && [e.root isEqual:@"chapter.tex"],@"Undo only compiler choice");
    [e redo:nil]; check([e.engine isEqual:other],@"Redo compiler choice");

    NSURL *file=[temp URLByAppendingPathComponent:@"imported.tex"],*pic=[temp URLByAppendingPathComponent:@"chart.png"];
    NSData *bytes=[NSData dataWithBytes:"\x89PNG\0\xff" length:6];
    check([utf8(@"Evening") writeToURL:file atomically:YES] && [bytes writeToURL:pic atomically:YES],@"Write temporary import fixtures");
    check([e addFiles:@[file,pic]] && [e.files[@"chart.png"] isEqual:bytes],@"Import source and binary");
    [e undo:nil]; check(!e.files[@"chart.png"] && !e.files[@"imported.tex"],@"Undo a multi-file import in one step");
    [e redo:nil]; check([e.files[@"chart.png"] isEqual:bytes] && [e.files[@"imported.tex"] isEqual:utf8(@"Evening")],@"Redo restores exact imported bytes");

    [e loadProject:saved body:@""];
    [e.source insertText:@"?" replacementRange:NSMakeRange(3,0)];
    NSUndoManager *original=e.sourceUndo;
    __block NSString *scope=@"main.tex";
    e.discussionScopeChanged=^(NSString *old,NSString *path){ if (old && [scope isEqual:old]) scope=path; };
    check([e updatePath:@"main.tex" to:@"src/main.tex" duplicate:NO] && [scope isEqual:@"src/main.tex"],@"Move root and comment scope");
    [e undo:nil];
    check([e.root isEqual:@"main.tex"] && [scope isEqual:@"main.tex"] && e.sourceUndo==original &&
        [e.mainSource isEqual:@"One?"],@"Undo root move with the same source history");
    [e undo:nil]; check([e.mainSource isEqual:@"One"],@"Typing before the rename is still undoable");
    [e redo:nil]; [e redo:nil];
    check([e.root isEqual:@"src/main.tex"] && [scope isEqual:e.root] && [e.mainSource isEqual:@"One?"],@"Redo rename and scope change");
    e.discussionScopeChanged=nil;

    [e loadProject:saved body:@""];
    check([e updatePath:nil to:@"new.tex" duplicate:NO] && [e.active isEqual:@"new.tex"],@"Create and focus new source");
    [e.source insertText:@"new" replacementRange:NSMakeRange(0,0)];
    [e undo:nil]; check(!e.source.string.length && e.files[@"new.tex"],@"Undo typing before undoing file creation");
    [e undo:nil]; check([e.active isEqual:@"main.tex"] && !e.files[@"new.tex"] && e.sourceUndo.canRedo,@"Undo creation from inside its new file");
    [e redo:nil]; check([e.active isEqual:@"new.tex"] && e.files[@"new.tex"],@"Redo creation and reopen the source");
    [e redo:nil]; check([e.source.string isEqual:@"new"],@"Redo typing inside recreated source");
    check([e updatePath:@"new.tex" to:@"copy.tex" duplicate:YES],@"Duplicate an existing source");
    [e undo:nil]; check([e.active isEqual:@"new.tex"] && !e.files[@"copy.tex"],@"Undo duplication without changing the original");
    [e redo:nil]; check([e.active isEqual:@"copy.tex"] && [e.source.string isEqual:@"new"],@"Redo duplicate");
    [e removeProjectFile:@"copy.tex"];
    check([e.active isEqual:@"main.tex"] && !e.files[@"copy.tex"],@"Removing the active file selects the main file");
    [e undo:nil]; check([e.files[@"copy.tex"] isEqual:utf8(@"new")],@"Undo deletion restores the exact source");
    [e redo:nil]; check(!e.files[@"copy.tex"],@"Redo deletion");
    [e removeProjectFile:e.root]; check(e.files[e.root]!=nil,@"The selected root cannot be removed");
    [e loadProject:saved body:@""];
    check(!e.sourceUndo.canUndo && !e.sourceUndo.canRedo,@"File operations are scoped to the loaded project");
}
