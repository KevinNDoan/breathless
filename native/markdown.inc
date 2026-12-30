#import "editor.h"
// Read inline markup without fetching a single linked resource. Map each
// block to the same TextKit attributes and list metadata used while typing.
static NSString *BLMarkdownEscape(NSString *s) {
    for (NSString *ch in @[@"\\",@"*",@"_", @"[",@"]",@"\x60"])
        s=[s stringByReplacingOccurrencesOfString:ch withString:[@"\\" stringByAppendingString:ch]];
    return s;
}
static BLWritingView *BLReadMarkdown(NSString *body) {
    BLWritingView *view=[[BLWritingView alloc] initWithFrame:NSMakeRect(0,0,600,600)];
    [view loadBody:@"" archive:@""];
    NSAttributedStringMarkdownParsingOptions *options=[NSAttributedStringMarkdownParsingOptions new];
    options.interpretedSyntax=NSAttributedStringMarkdownInterpretedSyntaxInlineOnlyPreservingWhitespace;
    NSRegularExpression *blocks=[NSRegularExpression regularExpressionWithPattern:@"^( *)(?:(#{1,6}) |([*+-]|[0-9]+\\.) +(?:\\[([ xX])\\] )?)" options:0 error:NULL];
    NSMutableAttributedString *result=[NSMutableAttributedString new]; BOOL code=NO;
    NSArray *lines=[[[body stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"] stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"] componentsSeparatedByString:@"\n"];
    for (NSUInteger j=0;j<lines.count;j++) {
        NSString *line=lines[j];
        if ([line hasPrefix:@"\x60\x60\x60"]) { code=!code; continue; }
        NSMutableDictionary *attrs=[view.bodyAttributes mutableCopy];
        NSMutableParagraphStyle *p=[attrs[NSParagraphStyleAttributeName] mutableCopy] ?: [NSMutableParagraphStyle new];
        attrs[NSParagraphStyleAttributeName]=p;
        NSTextCheckingResult *match=code ? nil : [blocks firstMatchInString:line options:0 range:NSMakeRange(0,line.length)];
        if (match && [match rangeAtIndex:2].location!=NSNotFound) {
            p.headerLevel=[match rangeAtIndex:2].length;
            attrs[NSFontAttributeName]=[NSFont systemFontOfSize:p.headerLevel==1 ? 21 : p.headerLevel==2 ? 17 : 14];
            p.paragraphSpacingBefore=10; p.paragraphSpacing=8;
        }
        if (match && [match rangeAtIndex:3].location!=NSNotFound) {
            NSString *mark=[line substringWithRange:[match rangeAtIndex:3]];
            NSInteger depth=MIN(8,[match rangeAtIndex:1].length/2);
            BOOL numbered=[mark hasSuffix:@"."], task=[match rangeAtIndex:4].location!=NSNotFound;
            BOOL done=task && ![[line substringWithRange:[match rangeAtIndex:4]] isEqual:@" "];
            NSString *prefix=task ? done ? @"☑ " : @"☐ " : numbered ? [mark stringByAppendingString:@" "] : @"• ";
            NSString *style=task ? done ? @"done" : @"box" : numbered ? @"decimal" : @"disc";
            p.firstLineHeadIndent=18+depth*24; p.headIndent=p.firstLineHeadIndent+[prefix sizeWithAttributes:attrs].width;
            NSMutableAttributedString *bullet=[[NSMutableAttributedString alloc] initWithString:prefix attributes:attrs];
            [bullet addAttribute:@"BLList" value:@{@"marker":prefix,@"depth":@(depth),@"style":style,@"ordinal":@(MAX(1,mark.integerValue)),@"first":@0,@"head":@0,@"start":@0} range:NSMakeRange(0,1)];
            [result appendAttributedString:bullet];
        }
        if (match) line=[line substringFromIndex:NSMaxRange(match.range)];
        if (code) attrs[NSFontAttributeName]=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
        NSAttributedString *inlineText=code || [line containsString:@"!["] ? nil :
            [[NSAttributedString alloc] initWithMarkdownString:line options:options baseURL:nil error:NULL];
        if (!inlineText) [result appendAttributedString:[[NSAttributedString alloc] initWithString:line attributes:attrs]];
        else [inlineText enumerateAttributesInRange:NSMakeRange(0,inlineText.length) options:0 usingBlock:^(NSDictionary *source,NSRange range,BOOL *stop){
            (void)stop;
            NSMutableDictionary *run=attrs.mutableCopy; NSFont *font=attrs[NSFontAttributeName];
            NSUInteger flags=[source[NSInlinePresentationIntentAttributeName] unsignedIntegerValue];
            if (flags&NSInlinePresentationIntentCode) font=[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
            if (flags&NSInlinePresentationIntentEmphasized) font=[NSFontManager.sharedFontManager convertFont:font toHaveTrait:NSItalicFontMask];
            if (flags&NSInlinePresentationIntentStronglyEmphasized) font=[NSFontManager.sharedFontManager convertFont:font toHaveTrait:NSBoldFontMask];
            if (flags&NSInlinePresentationIntentStrikethrough) run[NSStrikethroughStyleAttributeName]=@1;
            run[NSFontAttributeName]=font;
            if (source[NSLinkAttributeName]) run[NSLinkAttributeName]=source[NSLinkAttributeName];
            [result appendAttributedString:[[NSAttributedString alloc] initWithString:[inlineText.string substringWithRange:range] attributes:run]];
        }];
        if (j+1<lines.count) [result appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:attrs]];
    }
    [view.textStorage setAttributedString:result];
    return view;
}
static NSString *BLMarkdownBody(NSAttributedString *doc,NSString *folder,NSMutableDictionary *images) {
    NSMutableString *md=[NSMutableString string];
    for (NSUInteger pos=0;pos<doc.length;) {
        NSRange line=[doc.string lineRangeForRange:NSMakeRange(pos,0)];
        NSUInteger end=NSMaxRange(line); BOOL newline=[NSCharacterSet.newlineCharacterSet characterIsMember:[doc.string characterAtIndex:end-1]];
        if (newline) end--;
        NSParagraphStyle *paragraph=[doc attribute:NSParagraphStyleAttributeName atIndex:pos effectiveRange:NULL];
        NSDictionary *list=[doc attribute:@"BLList" atIndex:pos effectiveRange:NULL];
        if (paragraph.headerLevel>0 && paragraph.headerLevel<=6) {
            for (NSInteger level=0;level<paragraph.headerLevel;level++) [md appendString:@"#"];
            [md appendString:@" "];
        }
        if ([list[@"marker"] length] && [list[@"marker"] length]<=end-pos && [[doc.string substringWithRange:NSMakeRange(pos,[list[@"marker"] length])] isEqual:list[@"marker"]]) {
            for (NSInteger i=0;i<MIN(8,[list[@"depth"] integerValue]);i++) [md appendString:@"  "];
            NSString *style=list[@"style"];
            if ([@[@"disc",@"dash",@"circle",@"square"] containsObject:style]) [md appendString:@"- "];
            else if ([style isEqual:@"box"] || [style isEqual:@"done"]) [md appendString:[style isEqual:@"done"] ? @"- [x] " : @"- [ ] "];
            else [md appendFormat:@"%ld. ",MAX(1,[list[@"ordinal"] integerValue])];
            pos+=[list[@"marker"] length];
        }
        [doc enumerateAttributesInRange:NSMakeRange(pos,end-pos) options:0 usingBlock:^(NSDictionary *a,NSRange r,BOOL *stop) {
            (void)stop;
            NSTextAttachment *attachment=a[NSAttachmentAttributeName];
            if (attachment) {
                NSFileWrapper *file=attachment.image && !attachment.contents ? nil : attachment.fileWrapper;
                NSData *image=file.isRegularFile ? file.regularFileContents : attachment.contents;
                NSString *ext=(file.preferredFilename ?: file.filename).pathExtension.lowercaseString;
                if (![@[@"jpg",@"jpeg",@"png",@"gif",@"tiff",@"webp",@"pdf",@"heic"] containsObject:ext]) {
                    NSImage *picture=attachment.image ?: (image ? [[NSImage alloc] initWithData:image] : nil);
                    image=picture.TIFFRepresentation; ext=@"tiff";
                }
                if (!image.length) { [md appendString:@"[Attachment]"]; return; }
                unsigned char hash[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(image.bytes,(CC_LONG)image.length,hash);
                NSMutableString *filename=[NSMutableString stringWithString:@"image-"];
                for (NSUInteger k=0;k<12;k++) [filename appendFormat:@"%02x",hash[k]];
                [filename appendFormat:@".%@",ext]; images[filename]=image;
                NSString *path=[[folder stringByAppendingPathComponent:filename] stringByAddingPercentEncodingWithAllowedCharacters:NSCharacterSet.URLPathAllowedCharacterSet];
                [md appendFormat:@"![Image](<%@>)",path]; return;
            }
            NSString *s=BLMarkdownEscape([doc.string substringWithRange:r]);
            NSFont *font=a[NSFontAttributeName]; NSFontTraitMask traits=font ? [NSFontManager.sharedFontManager traitsOfFont:font] : 0;
            if (traits&NSItalicFontMask) s=[NSString stringWithFormat:@"*%@*",s];
            if (traits&NSBoldFontMask) s=[NSString stringWithFormat:@"**%@**",s];
            if ([a[NSStrikethroughStyleAttributeName] integerValue]) s=[NSString stringWithFormat:@"~~%@~~",s];
            if (a[NSLinkAttributeName]) s=[NSString stringWithFormat:@"[%@](<%@>)",s,[a[NSLinkAttributeName] description]];
            [md appendString:s];
        }];
        pos=NSMaxRange(line);
        if (newline) [md appendString:@"\n"];
    }
    return md;
}
static BOOL BLWriteMarkdown(NSURL *url,NSString *markdown,NSDictionary *images,NSString *folder,NSError **error) {
    NSURL *base=[url.URLByDeletingLastPathComponent URLByAppendingPathComponent:folder isDirectory:YES];
    NSFileManager *fm=NSFileManager.defaultManager;
    if (images.count) {
        if (![fm fileExistsAtPath:base.path] && ![fm createDirectoryAtURL:base withIntermediateDirectories:NO attributes:nil error:error]) return NO;
        NSDictionary *attributes=[fm attributesOfItemAtPath:base.path error:error];
        if (![attributes.fileType isEqual:NSFileTypeDirectory]) return NO;
        for (NSString *name in images) {
            NSURL *target=[base URLByAppendingPathComponent:name];
            if ([fm fileExistsAtPath:target.path]) {
                if (![[fm attributesOfItemAtPath:target.path error:error].fileType isEqual:NSFileTypeRegular] ||
                    ![[NSData dataWithContentsOfURL:target] isEqual:images[name]]) return NO;
            } else if (![images[name] writeToURL:target options:NSDataWritingWithoutOverwriting error:error]) return NO;
        }
    }
    return [markdown writeToURL:url atomically:YES encoding:NSUTF8StringEncoding error:error];
}
