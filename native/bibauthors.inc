// Split BibTeX names only on a top-level "and". A braced organization
// can contain a conjunction, commas or balanced groups of its own.
static NSArray<NSString *> *BLBibParts(NSString *s,BOOL quoted,BOOL splitNames) {
    NSMutableArray *names=[NSMutableArray array];
    NSCharacterSet *space=NSCharacterSet.whitespaceAndNewlineCharacterSet;
    NSUInteger start=0,depth=0;
    for (NSUInteger i=0;i<s.length;i++) {
        unichar c=[s characterAtIndex:i];
        if (c=='\\') { if (++i>=s.length) return nil; continue; }
        if (c=='{') depth++;
        if (c=='}') { if (!depth) return nil; depth--; }
        if (!depth && quoted && c=='"') return nil;
        if (!splitNames || depth || i==0 || i+3>=s.length || (c!='a' && c!='A') ||
            ![space characterIsMember:[s characterAtIndex:i-1]] || ![space characterIsMember:[s characterAtIndex:i+3]] ||
            [s compare:@"and" options:NSCaseInsensitiveSearch range:NSMakeRange(i,3)]!=NSOrderedSame) continue;
        NSString *name=[[s substringWithRange:NSMakeRange(start,i-start)] stringByTrimmingCharactersInSet:space];
        if (!name.length) return nil;
        [names addObject:name]; start=i+3; i+=2;
    }
    NSString *last=[[s substringFromIndex:start] stringByTrimmingCharactersInSet:space];
    if (depth || (names.count && !last.length)) return nil;
    if (last.length) [names addObject:last];
    return names;
}

static NSArray<NSString *> *BLBibNames(NSString *s) { return BLBibParts(s,NO,YES); }

// Edit only a literal author field that contains the insertion point.
// Leave concatenated values, macro expressions and all other fields alone.
static NSRange BLBibField(NSString *text,NSUInteger cursor) {
    NSRange none=NSMakeRange(NSNotFound,0);
    NSRegularExpression *author=pattern(@"(?i)(?:^[\\t ]*|,\\s*)author\\s*=\\s*([{\"])");
    for (NSTextCheckingResult *m in [author matchesInString:text options:0 range:NSMakeRange(0,text.length)]) {
        if (m.range.location>cursor) break;
        BOOL quoted=[text characterAtIndex:NSMaxRange(m.range)-1]=='"';
        NSUInteger begin=NSMaxRange(m.range),depth=0;
        for (NSUInteger i=begin;i<text.length;i++) {
            unichar c=[text characterAtIndex:i];
            if (c=='\\') { i++; continue; }
            if (c=='{') depth++;
            else if (c=='}' && depth) depth--;
            else if (!depth && c==(quoted ? '"' : '}')) {
                if (cursor<=i+1) {
                    NSUInteger end=i+1;
                    while (end<text.length && [NSCharacterSet.whitespaceAndNewlineCharacterSet characterIsMember:[text characterAtIndex:end]]) end++;
                    if (end<text.length && [@",})" rangeOfString:[text substringWithRange:NSMakeRange(end,1)]].length)
                        return NSMakeRange(begin,i-begin);
                    return none;
                }
                break;
            }
        }
    }
    return none;
}
static NSView *BLBibRows(NSWindow *sheet) {
    for (NSView *v in sheet.contentView.subviews) if ([v isKindOfClass:NSScrollView.class]) return [(NSScrollView *)v documentView];
    return nil;
}
static void BLArrangeAuthors(NSView *rows) {
    NSSize size=rows.enclosingScrollView.contentSize;
    CGFloat height=MAX(size.height,rows.subviews.count*40+6);
    rows.frame=NSMakeRect(0,0,size.width,height);
    NSUInteger n=0;
    for (NSView *row in rows.subviews) {
        row.frame=NSMakeRect(3,height-(++n)*40,size.width-14,36);
        NSTextField *field=(id)row.subviews.firstObject;
        field.frame=NSMakeRect(0,2,NSWidth(row.bounds)-41,32);
        [field setAccessibilityLabel:[NSString stringWithFormat:@"Author %lu",n]];
        NSButton *remove=(id)row.subviews.lastObject;
        remove.frame=NSMakeRect(NSWidth(row.bounds)-33,2,32,32);
        [remove setAccessibilityLabel:[NSString stringWithFormat:@"Remove author %lu",n]];
    }
}
- (NSTextField *)appendAuthor:(NSString *)value toRows:(NSView *)rows {
    NSView *row=[NSView new];
    NSTextField *field=[NSTextField textFieldWithString:value];
    BLStyleInput(field); field.placeholderString=@"Family, Given";
    NSButton *remove=BLActionButton(@"−",self,@selector(removeAuthorRow:),NO);
    [row addSubview:field]; [row addSubview:remove]; [rows addSubview:row];
    return field;
}
- (void)addAuthorRow:(NSButton *)sender {
    NSView *rows=BLBibRows(sender.window);
    NSTextField *field=[self appendAuthor:@"" toRows:rows];
    BLArrangeAuthors(rows);
    [sender.window makeFirstResponder:field];
    [field scrollRectToVisible:field.bounds];
}
- (void)removeAuthorRow:(NSButton *)sender {
    NSView *rows=sender.superview.superview;
    [sender.superview removeFromSuperview];
    BLArrangeAuthors(rows);
}
static NSArray *BLCollectAuthors(NSView *rows,BOOL quoted) {
    NSMutableArray *names=[NSMutableArray array];
    for (NSView *row in rows.subviews) {
        NSString *s=[[(NSTextField *)row.subviews.firstObject stringValue] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        if (!s.length) continue;
        if (BLBibParts(s,quoted,YES).count!=1) return nil;
        [names addObject:s];
    }
    return names;
}
- (void)finishAuthors:(NSButton *)sender {
    NSWindow *sheet=sender.window;
    if (sender.tag && !BLCollectAuthors(BLBibRows(sheet),sender.tag==2)) {
        NSTextField *hint=(id)[sheet.contentView viewWithTag:71];
        hint.stringValue=@"Use one name per row and balance braces. Check quotation marks.";
        hint.textColor=BLRGB(0xB43831); return;
    }
    [sheet.sheetParent endSheet:sheet returnCode:sender.tag ? NSModalResponseOK : NSModalResponseCancel];
}
- (NSPanel *)bibAuthorPanel:(NSArray *)authors quoted:(BOOL)quoted {
    CGFloat width=MIN(500,NSWidth(self.window.contentView.bounds)-12);
    NSPanel *sheet=[[NSPanel alloc] initWithContentRect:NSMakeRect(0,0,width,365) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
    sheet.title=@"BibTeX authors"; sheet.titleVisibility=NSWindowTitleHidden; sheet.titlebarAppearsTransparent=YES;
    sheet.backgroundColor=BLRGB(0xFBFCFE);
    NSTextField *heading=label(@"Authors",18,ink()); heading.frame=NSMakeRect(22,322,width-44,26);
    NSTextField *hint=[NSTextField wrappingLabelWithString:@"One name per row. Wrap organizations in braces, like {Arts and Sciences}."];
    hint.tag=71; hint.textColor=muted(); hint.frame=NSMakeRect(22,278,width-44,40);
    NSScrollView *list=[[NSScrollView alloc]initWithFrame:NSMakeRect(19,70,width-38,208)];
    list.hasVerticalScroller=YES; list.autohidesScrollers=YES; list.drawsBackground=NO; list.documentView=[NSView new];
    NSButton *add=BLActionButton(@"+ Add author",self,@selector(addAuthorRow:),NO);
    NSButton *cancel=BLActionButton(@"Cancel",self,@selector(finishAuthors:),NO);
    NSButton *ok=BLActionButton(@"Save",self,@selector(finishAuthors:),YES);
    cancel.keyEquivalent=@"\e"; ok.keyEquivalent=@"\r"; ok.tag=quoted ? 2 : 1;
    add.frame=NSMakeRect(22,20,119,32); cancel.frame=NSMakeRect(width-202,20,86,32); ok.frame=NSMakeRect(width-108,20,86,32);
    for (NSView *v in @[heading,hint,list,add,cancel,ok]) [sheet.contentView addSubview:v];
    for (NSString *name in authors.count ? authors : @[@""]) [self appendAuthor:name toRows:list.documentView];
    BLArrangeAuthors(list.documentView);
    NSView *first=[(NSView *)list.documentView subviews].firstObject;
    sheet.initialFirstResponder=first.subviews.firstObject;
    [first scrollRectToVisible:first.bounds];
    return sheet;
}
- (void)showBibAuthors:(NSArray *)authors quoted:(BOOL)quoted save:(void(^)(NSString *))save {
    NSWindow *parent=self.window;
    if (!parent || parent.attachedSheet) return;
    if (authors.count>500) { [self showError:@"Edit author lists over 500 names directly in the source."]; return; }
    NSPanel *sheet=[self bibAuthorPanel:authors quoted:quoted];
    NSString *path=self.active; NSUInteger revision=self.revision;
    [parent beginSheet:sheet completionHandler:^(NSModalResponse result){
        if (result==NSModalResponseOK && self.revision==revision && [self.active isEqual:path] && self.source.editable && !self.readOnly)
            save([BLCollectAuthors(BLBibRows(sheet),quoted) componentsJoinedByString:@" and "]);
    }];
}
- (void)editBibAuthors:(id)sender {
    (void)sender;
    NSString *text=self.source.string;
    NSRange r=BLBibField(text,self.source.selectedRange.location);
    NSArray *names=r.location==NSNotFound ? nil : BLBibNames([text substringWithRange:r]);
    if (!names) { [self showError:@"Place the cursor in a braced or quoted author field. Edit concatenated expressions directly in the source."]; return; }
    [self showBibAuthors:names quoted:[text characterAtIndex:r.location-1]=='"' save:^(NSString *authors){
        [self.source insertText:authors replacementRange:r];
    }];
}

- (BOOL)bibKeyUsed:(NSString *)key {
    NSRegularExpression *rx=pattern([NSString stringWithFormat:@"(?i)@\\w+\\s*[{(]\\s*%@\\s*,",[NSRegularExpression escapedPatternForString:key]]);
    for (NSString *path in self.files) if ([path.pathExtension.lowercaseString isEqual:@"bib"]) {
        NSString *text=decodeText(self.files[path]) ?: @"";
        if ([rx firstMatchInString:text options:0 range:NSMakeRange(0,text.length)]) return YES;
    }
    return NO;
}
static NSString *BLBibArticle(NSString *key,NSString *title,NSString *names) {
    return [NSString stringWithFormat:@"\n@article{%@,\n  title = {{%@}},\n  author = {%@},\n  journal = {},\n  year = {}\n}\n",key,title,names];
}
