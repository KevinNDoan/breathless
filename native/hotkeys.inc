// Commands are resolved against the current menu, including contextual
// validation. A shortcut never holds a pointer to a previously opened editor.
- (NSString *)bindingKey { return [NSString stringWithFormat:@"commands-%ld",self.inEntry ? (long)self.kind : -1]; }
- (NSString *)keyLabel:(NSString *)key flags:(NSEventModifierFlags)flags {
    if (!key.length) return @"";
    return [NSString stringWithFormat:@"%@%@%@%@%@",flags&NSEventModifierFlagControl ? @"⌃" : @"",
        flags&NSEventModifierFlagOption ? @"⌥" : @"",flags&NSEventModifierFlagShift ? @"⇧" : @"",
        flags&NSEventModifierFlagCommand ? @"⌘" : @"",key.uppercaseString];
}
- (NSString *)parseKey:(NSString *)s {
    NSString *input=[s.lowercaseString stringByReplacingOccurrencesOfString:@" " withString:@""];
    for (NSArray *pair in @[@[@"control",@"⌃"],@[@"ctrl",@"⌃"],@[@"option",@"⌥"],@[@"alt",@"⌥"],@[@"shift",@"⇧"],@[@"command",@"⌘"],@[@"cmd",@"⌘"],@[@"+",@""]])
        input=[input stringByReplacingOccurrencesOfString:pair[0] withString:pair[1]];
    NSEventModifierFlags flags=0;
    while (input.length>1) {
        unichar c=[input characterAtIndex:0];
        if (c==0x2303) flags|=NSEventModifierFlagControl;
        else if (c==0x2325) flags|=NSEventModifierFlagOption;
        else if (c==0x21e7) flags|=NSEventModifierFlagShift;
        else if (c==0x2318) flags|=NSEventModifierFlagCommand;
        else return nil;
        input=[input substringFromIndex:1];
    }
    if (!(flags&NSEventModifierFlagCommand) || input.length!=1) return nil;
    if (![NSCharacterSet.alphanumericCharacterSet characterIsMember:[input characterAtIndex:0]] && ![@",./[];'=-" containsString:input]) return nil;
    return [self keyLabel:input flags:flags];
}
- (void)addBindings:(NSMutableDictionary *)map menu:(NSMenu *)menu path:(NSString *)path {
    for (NSMenuItem *i in menu.itemArray) {
        if (!i.title.length || i.hidden || i.separatorItem || [i.title isEqual:@"Custom shortcuts"]) continue;
        NSString *name=[NSString stringWithFormat:@"%@  ›  %@",path,i.title];
        if (i.submenu) [self addBindings:map menu:i.submenu path:name];
        else if (i.action) map[name]=i;
    }
}
- (NSDictionary *)currentCommands {
    NSMutableDictionary *result=[NSMutableDictionary dictionary];
    NSArray *names=self.inEntry ? self.isBook ? @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Project"] :
        self.isTeX ? @[@"File",@"Edit",@"Project",@"View",@"Compiler"] : @[@"File",@"Edit",@"View",@"Insert",@"Format",@"Tools"] : @[@"File",@"View"];
    for (NSString *name in names) [self addBindings:result menu:self.inEntry ? [self commandsForName:name] : [self menuBarCommands:name] path:name];
    [self addBindings:result menu:self.workspaceMenu path:@"Workspace"];
    return result;
}
- (BOOL)handleCustomCommand:(NSEvent *)event {
    if (!(event.modifierFlags&NSEventModifierFlagCommand) || self.window.attachedSheet) return NO;
    NSDictionary *keys=self.libraryPreferences[self.bindingKey]; if (!keys.count) return NO;
    NSString *path=keys[[self keyLabel:event.charactersIgnoringModifiers flags:event.modifierFlags]];
    if (!path) return NO;
    NSMenuItem *item=self.currentCommands[path];
    if (!item || !item.enabled) { NSBeep(); return YES; }
    id target=[NSApp targetForAction:item.action to:item.target from:item];
    if ([target respondsToSelector:@selector(validateMenuItem:)] && ![(id<NSMenuItemValidation>)target validateMenuItem:item]) { NSBeep(); return YES; }
    if (target) [NSApp sendAction:item.action to:target from:item]; else NSBeep();
    return YES;
}
- (void)assignCommand:(id)sender {
    (void)sender;
    NSDictionary *commands=self.currentCommands; NSString *scope=self.bindingKey;
    NSDictionary *saved=self.libraryPreferences[scope];
    NSArray *names=[commands.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    NSMutableArray *rows=[NSMutableArray array];
    NSMutableDictionary *used=[NSMutableDictionary dictionary];
    for (NSString *name in names) {
        NSMenuItem *item=commands[name];
        NSString *existing=[self keyLabel:item.keyEquivalent flags:item.keyEquivalentModifierMask];
        if (existing.length) used[existing]=name;
        NSString *override=[saved allKeysForObject:name].firstObject;
        [rows addObject:@[name,override ?: (existing.length ? existing : @"No menu shortcut")]];
    }
    BLReviewRows(self.window,@"Assign shortcut",@"Choose a command in this workspace. Original shortcuts continue to work.",rows,@"Choose",NO,^(NSIndexSet *selection){
        NSString *path=names[selection.firstIndex];
        BLTextPromptWithAction(self.window,@"New shortcut",@"Include Cmd and one letter, number or punctuation mark, for example Cmd+Ctrl+Shift+B. Enter “remove” to clear.",[saved allKeysForObject:path].firstObject ?: @"",@"Save",^(NSString *input){
            NSMutableDictionary *keys=saved.mutableCopy ?: [NSMutableDictionary dictionary];
            for (NSString *key in [keys allKeysForObject:path]) [keys removeObjectForKey:key];
            if (![input.lowercaseString isEqual:@"remove"]) {
                NSString *key=[self parseKey:input];
                if (!key.length) { [self showError:@"Include Command and a letter, number or punctuation mark."]; return; }
                NSString *collision=keys[key] ?: used[key];
                NSArray *reserved=@[@"⌘Q",@"⌘W",@"⌘H",@"⌘N",@"⌘O",@"⌘M",@"⌘S",@"⌘Z",@"⌘A",@"⌘X",@"⌘C",@"⌘V",@"⌘F",@"⌃⌘F",@"⌃⌘J",@"⌃⌥⌘F",@"⌃⌥⌘T",@"⌃⌥⌘E",@"⌃⌥⌘/",@"⌘,",@"⌘P",@"⌥⌘M"];
                if (collision || [reserved containsObject:key]) {
                    BLMessage(self.window,@"Shortcut already in use",collision ?: @"This key is reserved for a standard action."); return;
                }
                keys[key]=path;
            }
            self.libraryPreferences[scope]=keys; [self saveLibraryPreferences];
        });
    });
}
- (void)printBindings:(id)sender {
    (void)sender;
    NSDictionary *keys=self.libraryPreferences[self.bindingKey];
    if (!keys.count) { BLMessage(self.window,@"No custom keys",@"Use Assign shortcut to add a command first."); return; }
    NSTextView *text=[[NSTextView alloc] initWithFrame:NSMakeRect(0,0,495,650)];
    NSMutableString *s=[NSMutableString stringWithString:@"breathless     /     Custom shortcuts\n\n"];
    for (NSString *key in [keys.allKeys sortedArrayUsingSelector:@selector(compare:)]) [s appendFormat:@"%@     %@\n\n",key,keys[key]];
    text.string=s; text.font=[NSFont systemFontOfSize:11]; [text sizeToFit];
    [[NSPrintOperation printOperationWithView:text] runOperationModalForWindow:self.window delegate:nil didRunSelector:NULL contextInfo:NULL];
}
- (void)resetBindings:(id)sender {
    (void)sender; [self.libraryPreferences removeObjectForKey:self.bindingKey]; [self saveLibraryPreferences];
}
- (NSMenu *)bindingMenu {
    NSMenu *m=[NSMenu new];
    [m addItemWithTitle:@"Assign shortcut…" action:@selector(assignCommand:) keyEquivalent:@""].target=self;
    [m addItemWithTitle:@"Print custom shortcuts…" action:@selector(printBindings:) keyEquivalent:@""].target=self;
    [m addItemWithTitle:@"Reset custom shortcuts" action:@selector(resetBindings:) keyEquivalent:@""].target=self;
    return m;
}
