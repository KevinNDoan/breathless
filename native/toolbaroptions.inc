// Preferences are kept per rich-text editor type. Reordering groups leaves
// existing buttons and keyboard commands attached to their original targets.
- (NSString *)toolbarKey {
    return _editor.supportsPageElements ? @"BLDocumentToolbar" : @"BLSceneToolbar";
}
- (void)loadToolbarChoices {
    NSDictionary *prefs=[NSUserDefaults.standardUserDefaults dictionaryForKey:self.toolbarKey];
    self.density=[prefs[@"density"] integerValue];
    self.individualTools=[prefs[@"individual"] boolValue];
    NSString *order=self.individualTools ? @"buttonOrder" : @"order", *priority=self.individualTools ? @"buttonPriority" : @"priority";
    self.priority=[NSSet setWithArray:prefs[priority] ?: @[]];
    NSMutableArray *groups=[NSMutableArray array], *available=[NSMutableArray array];
    for (NSArray *group in self.standardGroups) {
        if (self.individualTools) { for (NSString *key in group) [available addObject:@[key]]; }
        else [available addObject:group];
    }
    for (NSString *key in prefs[order]) {
        for (NSArray *group in available)
            if ([group.firstObject isEqual:key] && ![groups containsObject:group]) [groups addObject:group];
    }
    for (NSArray *group in available) if (![groups containsObject:group]) [groups addObject:group];
    self.groups=groups;
    self.needsLayout=YES;
}
- (void)alterToolbar:(NSMenuItem *)sender {
    NSString *key=sender.identifier;
    NSMutableArray *order=[NSMutableArray array];
    for (NSArray *group in self.groups) [order addObject:group.firstObject];
    NSMutableSet *priority=self.priority.mutableCopy;
    NSInteger density=self.density;
    if ([key isEqual:@"restore"]) {
        [NSUserDefaults.standardUserDefaults removeObjectForKey:self.toolbarKey];
        [self loadToolbarChoices]; return;
    }
    NSMutableDictionary *prefs=[[NSUserDefaults.standardUserDefaults dictionaryForKey:self.toolbarKey] mutableCopy] ?: [NSMutableDictionary dictionary];
    if ([key isEqual:@"individual"]) {
        prefs[@"individual"]=@(!self.individualTools);
        if (!self.individualTools && !prefs[@"buttonOrder"]) {
            NSMutableArray *keys=[NSMutableArray array], *pinned=[NSMutableArray array];
            for (NSArray *group in self.groups) {
                [keys addObjectsFromArray:group];
                if ([priority containsObject:group.firstObject]) [pinned addObjectsFromArray:group];
            }
            prefs[@"buttonOrder"]=keys;
            prefs[@"buttonPriority"]=pinned;
        }
    } else if ([key isEqual:@"density"]) density=sender.tag;
    else if ([key isEqual:@"priority"]) {
        if ([priority containsObject:sender.representedObject]) [priority removeObject:sender.representedObject];
        else [priority addObject:sender.representedObject];
    } else {
        NSInteger index=[order indexOfObject:sender.representedObject];
        if (index==NSNotFound) return;
        NSInteger destination=[key isEqual:@"first"] ? 0 : index+sender.tag;
        if (destination<0 || destination>=(NSInteger)order.count) return;
        [order removeObjectAtIndex:index]; [order insertObject:sender.representedObject atIndex:destination];
    }
    prefs[self.individualTools ? @"buttonOrder" : @"order"]=order;
    prefs[self.individualTools ? @"buttonPriority" : @"priority"]=priority.allObjects;
    prefs[@"density"]=@(density);
    [NSUserDefaults.standardUserDefaults setObject:prefs forKey:self.toolbarKey];
    [self loadToolbarChoices];
}
- (NSMenu *)toolbarOptions {
    NSMenu *m=[NSMenu new]; m.autoenablesItems=NO;
    NSMenuItem *(^put)(NSMenu *,NSString *,NSString *,NSInteger,id)=^NSMenuItem *(NSMenu *menu,NSString *title,NSString *key,NSInteger tag,id value){
        NSMenuItem *item=[menu addItemWithTitle:title action:@selector(alterToolbar:) keyEquivalent:@""];
        item.target=self; item.identifier=key; item.tag=tag; item.representedObject=value;
        return item;
    };
    NSInteger density=-1;
    for (NSString *label in @[@"Compact",@"Automatic",@"Spacious"]) {
        put(m,label,@"density",density,nil).state=density==self.density;
        density++;
    }
    [m addItem:NSMenuItem.separatorItem];
    NSDictionary *names=@{@"undo":@"Undo & Redo",@"minus":@"Font Size",@"bold":@"Text Formatting",@"color":@"Text Colors",
        @"link":@"Links & Comments",@"image":@"Pictures & Tables",@"align":@"Paragraphs",@"bullets":@"Lists",@"outdent":@"Indentation"};
    put(m,@"Arrange Individual Tools",@"individual",0,nil).state=self.individualTools;
    if (self.individualTools) names=@{};
    NSInteger i=0;
    for (NSArray *group in self.groups) {
        NSString *first=group.firstObject;
        NSMenu *sub=[NSMenu new]; sub.autoenablesItems=NO;
        put(sub,@"Keep Visible Longer",@"priority",0,first).state=[self.priority containsObject:first];
        [sub addItem:NSMenuItem.separatorItem];
        put(sub,@"Move to Start",@"first",0,first).enabled=i>0;
        put(sub,@"Move Left",@"move",-1,first).enabled=i>0;
        put(sub,@"Move Right",@"move",1,first).enabled=i+1<(NSInteger)self.groups.count;
        [m addItemWithTitle:names[first] ?: command(first)[0] action:nil keyEquivalent:@""].submenu=sub;
        i++;
    }
    [m addItem:NSMenuItem.separatorItem];
    put(m,@"Restore Defaults",@"restore",0,nil);
    return m;
}

