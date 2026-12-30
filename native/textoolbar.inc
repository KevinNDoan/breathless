// Preserve command identity when buttons move. Only the editing cluster
// reorders. File navigation, recompilation and layout have fixed positions.
- (NSArray<NSButton *> *)sourceButtons {
    NSArray *defaults=@[self.undo,self.redo,self.comment,self.insert,self.search];
    NSMutableArray *ordered=[NSMutableArray array];
    for (id n in [NSUserDefaults.standardUserDefaults arrayForKey:@"BLTeXToolOrder"]) {
        if (![n isKindOfClass:NSNumber.class] || [n unsignedIntegerValue]>=defaults.count) continue;
        NSButton *b=defaults[[n unsignedIntegerValue]];
        if (![ordered containsObject:b]) [ordered addObject:b];
    }
    for (NSButton *b in defaults) if (![ordered containsObject:b]) [ordered addObject:b];
    return ordered;
}
- (void)adjustTools:(NSMenuItem *)sender {
    NSUserDefaults *settings=NSUserDefaults.standardUserDefaults;
    if (!sender.representedObject) {
        [settings removeObjectForKey:@"BLTeXToolOrder"];
        [settings removeObjectForKey:@"BLTeXToolPriority"];
    } else {
        NSArray *defaults=@[self.undo,self.redo,self.comment,self.insert,self.search];
        NSNumber *n=sender.representedObject;
        if (sender.tag==2) {
            NSMutableArray *priority=[[settings arrayForKey:@"BLTeXToolPriority"] mutableCopy] ?: [NSMutableArray array];
            if ([priority containsObject:n]) [priority removeObject:n]; else [priority addObject:n];
            [settings setObject:priority forKey:@"BLTeXToolPriority"];
        } else {
            NSMutableArray *arranged=[NSMutableArray array];
            for (NSButton *b in self.sourceButtons) [arranged addObject:@([defaults indexOfObject:b])];
            NSInteger index=[arranged indexOfObject:n];
            if (index==NSNotFound) return;
            NSInteger target=sender.tag==0 ? 0 : index+sender.tag;
            if (target<0 || target>=(NSInteger)arranged.count) return;
            [arranged removeObjectAtIndex:index]; [arranged insertObject:n atIndex:target];
            [settings setObject:arranged forKey:@"BLTeXToolOrder"];
        }
    }
    self.needsLayout=YES;
}
- (NSMenu *)toolArrangement {
    NSMenu *menu=actions(@"Customize Toolbar");
    NSArray *defaults=@[self.undo,self.redo,self.comment,self.insert,self.search];
    NSArray *priority=[NSUserDefaults.standardUserDefaults arrayForKey:@"BLTeXToolPriority"];
    NSInteger i=0;
    for (NSButton *b in self.sourceButtons) {
        NSMenu *options=childMenu(menu,b.toolTip,nil);
        NSNumber *n=@([defaults indexOfObject:b]);
        for (NSString *name in @[@"Keep Visible Longer",@"Move to Start",@"Move Left",@"Move Right"]) {
            NSMenuItem *row=item(options,name,nil,self,@selector(adjustTools:));
            row.representedObject=n;
            row.tag=[@[@2,@0,@(-1),@1][options.numberOfItems-1] integerValue];
            if (row.tag==2) row.state=[priority containsObject:n];
            else row.enabled=row.tag==1 ? i+1<(NSInteger)defaults.count : i>0;
        }
        i++;
    }
    [menu addItem:NSMenuItem.separatorItem];
    item(menu,@"Restore Defaults",nil,self,@selector(adjustTools:));
    return menu;
}
- (NSMenu *)sourceOverflowMenu {
    NSMenu *m=actions(@"More source tools");
    for (NSButton *b in self.sourceButtons) {
        if (!b.hidden) continue;
        NSMenuItem *row=item(m,b.toolTip,nil,self,b.action);
        if (b==self.insert) { row.action=NULL; row.target=nil; row.submenu=self.insertMenu; }
        row.image=b.image;
        row.enabled=b.enabled;
    }
    return m;
}
- (void)showSourceOverflow:(NSView *)sender {
    [BLGlassMenu show:self.sourceOverflowMenu below:sender];
}
- (CGFloat)placeSourceButtons:(CGFloat)right left:(CGFloat)left visible:(BOOL)editor {
    NSArray *buttons=self.sourceButtons;
    NSArray *defaults=@[self.undo,self.redo,self.comment,self.insert,self.search];
    NSArray *priority=[NSUserDefaults.standardUserDefaults arrayForKey:@"BLTeXToolPriority"];
    NSInteger space=editor ? MAX(0,floor((right-left-160)/30)) : 0;
    // Borrow a little filename width when the last slot is needed for
    // overflow. The priority algorithm still gets the same number of slots.
    self.sourceOverflow.hidden=!editor || space>=(NSInteger)buttons.count || right-left<82;
    if (!self.sourceOverflow.hidden) {
        right-=30;
        self.sourceOverflow.frame=NSMakeRect(right,6,28,30);
    }
    NSMutableSet *visible=[NSMutableSet set];
    for (NSInteger pass=0;pass<2;pass++) for (NSButton *b in buttons.reverseObjectEnumerator) {
        BOOL keep=[priority containsObject:@([defaults indexOfObject:b])];
        if (space>0 && keep==(pass==0)) { [visible addObject:b]; space--; }
    }
    for (NSButton *b in buttons.reverseObjectEnumerator) {
        b.hidden=![visible containsObject:b];
        if (!b.hidden) { right-=30; b.frame=NSMakeRect(right,6,28,30); }
    }
    return right;
}
