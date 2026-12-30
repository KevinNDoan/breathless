// Keep options supplied by a third-party class intact when changing a
// standard family. Commas nested in braces are part of the option's value.
static NSTextCheckingResult *classDeclaration(NSString *s) {
    return texMatches(s,@"\\\\documentclass\\s*(?:\\[([^\\]]*)\\])?\\s*\\{([^{}]+)\\}").firstObject;
}
static NSArray *classTokens(NSString *options) {
    NSMutableArray *tokens=[NSMutableArray array]; NSInteger depth=0; NSUInteger start=0;
    for (NSUInteger i=0;i<=options.length;i++) {
        unichar c=i<options.length ? [options characterAtIndex:i] : ',';
        if (c=='{') depth++;
        if (c=='}') depth--;
        if (!depth && c==',') {
            NSString *token=[options substringWithRange:NSMakeRange(start,i-start)];
            if (texTrim(token).length) [tokens addObject:token];
            start=i+1;
        }
    }
    return depth ? nil : tokens;
}
- (void)chooseClassSetting:(NSMenuItem *)sender {
    if (!self.source.editable) return;
    NSString *s=self.source.string;
    NSTextCheckingResult *decl=classDeclaration(s); if (!decl) return;
    NSRange r=[decl rangeAtIndex:1]; BOOL create=r.location==NSNotFound;
    NSString *value=create ? @"" : [s substringWithRange:r];
    NSArray *options=classTokens(value);
    if (!options || [value containsString:@"%"]) { [self showError:@"This class has custom comments or grouping. Use Edit options as text."]; return; }
    NSArray *family=sender.representedObject;
    NSMutableArray *updated=[NSMutableArray array]; BOOL used=NO;
    for (NSString *token in options) {
        if (![family containsObject:texTrim(token)]) [updated addObject:token];
        else if (!used && sender.tag!=0) {
            [updated addObject:[token stringByReplacingOccurrencesOfString:texTrim(token) withString:sender.title]]; used=YES;
        }
    }
    if (!used && sender.tag!=0) [updated addObject:sender.title];
    NSString *result=[updated componentsJoinedByString:@","];
    if (create) {
        if (!result.length) return;
        r=NSMakeRange([decl rangeAtIndex:2].location-1,0); result=[NSString stringWithFormat:@"[%@]",result];
    } else if (!result.length) r=NSMakeRange(r.location-1,r.length+2);
    [self texEdit:r text:result name:@"Class options"];
}
- (NSMenu *)classSettings {
    NSMenu *menu=actions(@"Document class options");
    NSString *s=self.source.string; NSTextCheckingResult *decl=classDeclaration(s);
    if (!decl) { item(menu,@"Open the file with the class declaration",nil,nil,NULL).enabled=NO; return menu; }
    NSRange r=[decl rangeAtIndex:1]; NSString *options=r.location==NSNotFound ? @"" : [s substringWithRange:r];
    NSArray *tokens=classTokens(options);
    NSDictionary *groups=@{@"Type size":@[@"10pt",@"11pt",@"12pt"],@"Paper":@[@"letterpaper",@"legalpaper",@"a4paper",@"a5paper",@"b5paper",@"executivepaper"],
        @"Columns":@[@"onecolumn",@"twocolumn"],@"Sides":@[@"oneside",@"twoside"],@"Title":@[@"titlepage",@"notitlepage"],@"Output":@[@"draft",@"final"]};
    item(menu,[s substringWithRange:[decl rangeAtIndex:2]],nil,nil,NULL).enabled=NO;
    for (NSString *group in @[@"Type size",@"Paper",@"Sides",@"Columns",@"Title",@"Output"]) {
        NSMenu *section=childMenu(menu,group,nil); NSArray *family=groups[group];
        NSMenuItem *reset=item(section,@"Class default",nil,self,@selector(chooseClassSetting:)); reset.representedObject=family; reset.state=YES;
        for (NSString *choice in family) {
            NSMenuItem *option=item(section,choice,nil,self,@selector(chooseClassSetting:)); option.tag=1; option.representedObject=family;
            for (NSString *v in tokens) if ([texTrim(v) isEqual:choice]) { option.state=YES; reset.state=NO; }
        }
    }
    item(menu,@"Edit options as text…",nil,self,@selector(texSourceCommand:)).tag=6;
    return menu;
}
