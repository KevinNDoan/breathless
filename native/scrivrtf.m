#import "scrivrtf.h"

// AppKit knows how to display Cocoa RTF, but its RTF writer omits native RTF
// images, unknown destinations, Scrivener styles and notes. We keep the source
// intact, index its *visible* UTF-16 units back to byte spans, and splice edits
// only over those spans. No load through a URL, embedded object or file path.
static id failRTF(NSError **error, NSString *reason) {
    if (error) *error=[NSError errorWithDomain:@"com.breathless.scrivener.rtf" code:1
        userInfo:@{NSLocalizedDescriptionKey:reason}];
    return nil;
}

static NSData *latin(NSString *s) { return [s dataUsingEncoding:NSISOLatin1StringEncoding]; }
static NSString *sourceString(NSData *d) {
    return [[NSString alloc] initWithData:d encoding:NSISOLatin1StringEncoding];
}

static BOOL letter(unichar c) { return (c>='a' && c<='z') || (c>='A' && c<='Z'); }
static BOOL digit(unichar c) { return c>='0' && c<='9'; }
static int hexDigit(unichar c) {
    if (digit(c)) return c-'0';
    if (c>='A' && c<='F') return c-'A'+10;
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}

typedef struct { uint32_t start, end; } BLSourceSpan;
typedef struct {
    NSInteger uc;
    BOOL hidden, picture;
    NSUInteger open;
    NSUInteger table;
} BLGroup;

// Consume one RTF control, including its optional numeric parameter and the
// single delimiter space. A quoted byte or escaped symbol is one token.
static NSString *control(NSString *s, NSUInteger *offset, NSInteger *number) {
    NSUInteger i=*offset+1, start=i, end=s.length;
    if (i>=end) return nil;
    unichar c=[s characterAtIndex:i++];
    *number=0;
    if (c=='\'') {
        if (i+2>end) return nil;
        int a=hexDigit([s characterAtIndex:i]), b=hexDigit([s characterAtIndex:i+1]);
        if (a<0 || b<0) return nil;
        *number=a*16+b;
        *offset=i+2;
        return @"'";
    }
    if (!letter(c)) {
        if (c=='\r' && i<end && [s characterAtIndex:i]=='\n') i++;
        *offset=i;
        return [s substringWithRange:NSMakeRange(start,1)];
    }
    while (i<end && letter([s characterAtIndex:i])) i++;
    NSString *name=[s substringWithRange:NSMakeRange(start,i-start)];
    BOOL minus=i<end && [s characterAtIndex:i]=='-';
    if (minus) i++;
    while (i<end && digit([s characterAtIndex:i])) {
        *number=*number*10+[s characterAtIndex:i++]-'0';
        if (*number>UINT32_MAX) return nil;
    }
    if (minus) *number=-*number;
    if (i<end && [s characterAtIndex:i]==' ') i++;
    *offset=i;
    return name;
}

static NSData *pictureData(NSString *raw, NSSize *size) {
    // \pict accepts hexadecimal bytes as well as an explicit \bin payload.
    // Skip optional property groups. Never interpret object or path metadata.
    NSMutableData *data=[NSMutableData data];
    NSUInteger i=1, depth=0;
    int high=-1;
    while (i<raw.length-1) {
        unichar c=[raw characterAtIndex:i];
        if (c=='\\') {
            NSInteger n=0;
            NSString *key=control(raw,&i,&n);
            if (!key) return nil;
            if ([key isEqual:@"bin"]) {
                if (n<0 || (NSUInteger)n>raw.length-i) return nil;
                if (!depth) [data appendData:latin([raw substringWithRange:NSMakeRange(i,n)])];
                i+=n;
            } else if (!depth && n>0 && n<400000) {
                if ([key isEqual:@"picwgoal"]) size->width=n/20.;
                if ([key isEqual:@"pichgoal"]) size->height=n/20.;
            }
            continue;
        }
        i++;
        if (c=='{') { depth++; continue; }
        if (c=='}') { if (!depth) return nil; depth--; continue; }
        if (depth || c==' ' || c=='\n' || c=='\r' || c=='\t') continue;
        int digit=hexDigit(c);
        if (digit<0) return nil;
        if (high<0) high=digit;
        else {
            uint8_t b=high*16+digit;
            [data appendBytes:&b length:1];
            high=-1;
        }
    }
    return high<0 ? data : nil;
}

static NSTextAttachment *picture(NSString *raw) {
    NSSize size=NSZeroSize;
    NSData *data=pictureData(raw,&size);
    const uint8_t *b=data.bytes;
    NSString *ext=nil;
    if (data.length>8 && !memcmp(b,"\x89PNG\r\n\x1a\n",8)) ext=@"png";
    if (data.length>3 && b[0]==0xff && b[1]==0xd8 && b[2]==0xff) ext=@"jpg";
    if (!ext) return nil;
    NSImage *image=[[NSImage alloc] initWithData:data];
    if (!image.isValid || image.size.width<=0 || image.size.height<=0) return nil;
    NSFileWrapper *file=[[NSFileWrapper alloc] initRegularFileWithContents:data];
    file.preferredFilename=[(size.width>0 ? [NSString stringWithFormat:@"breathless-%ld-%@",lround(size.width),NSUUID.UUID.UUIDString] :
        [@"Scrivener-" stringByAppendingString:NSUUID.UUID.UUIDString]) stringByAppendingPathExtension:ext];
    NSTextAttachment *result=[[NSTextAttachment alloc] initWithFileWrapper:file];
    if (size.width>0 && size.height>0) {
        image.size=size;
        result.bounds=(NSRect){NSZeroPoint,size};
        result.attachmentCell=[[NSTextAttachmentCell alloc] initImageCell:image];
    }
    return result;
}

@interface BLScrivSource : NSObject
@property(copy) NSString *raw;
@property(strong) NSMutableData *spans;
@property(strong) NSMutableData *units;
@property(strong) NSMutableArray<NSValue *> *pictures;
@property(strong) NSAttributedString *text;
@property BOOL protectedData, aligned;
@property NSUInteger closing;
@property NSRange fonts,colors,expanded;
@property(strong) NSMutableArray<NSString *> *addedFonts,*addedColors;
@property NSInteger nextFont,nextColor;
- (NSInteger)addFont:(NSFont *)font;
- (NSInteger)addColor:(NSColor *)color;
- (BOOL)insertTables:(NSMutableString *)out;
@end

@implementation BLScrivSource
- (void)emit:(unichar)c from:(NSUInteger)start end:(NSUInteger)end {
    BLSourceSpan span={(uint32_t)start,(uint32_t)end};
    [self.spans appendBytes:&span length:sizeof span];
    [self.units appendBytes:&c length:sizeof c];
}
- (BOOL)scan {
    NSString *s=self.raw;
    if (s.length>UINT32_MAX || ![s hasPrefix:@"{\\rtf"]) return NO;
    NSSet *skip=[NSSet setWithArray:[@"fonttbl colortbl stylesheet info generator filetbl listtable listoverridetable "
        @"fldinst object objdata footnote annotation header footer headerl headerr footerl footerr headerf footerf "
        @"nonshppict pntext listtext xmlopen xmlattrname xmlattrvalue datastore themedata colorschememapping "
        @"bkmkstart bkmkend docvar revtbl rsidtbl latentstyles" componentsSeparatedByString:@" "]];
    NSDictionary *symbol=@{@"\\":@"\\",@"{":@"{",@"}":@"}",@"\n":@"\n",@"\r":@"\n",@"par":@"\n",
        @"line":@"\u2028",@"tab":@"\t",@"page":@"\f",@"~":@"\u00a0",@"_":@"\u2011",@"-":@"\u00ad",
        @"emdash":@"—",@"endash":@"–",@"bullet":@"•",@"lquote":@"‘",@"rquote":@"’",@"ldblquote":@"“",
        @"rdblquote":@"”",@"emspace":@"\u2003",@"enspace":@"\u2002"};
    BLGroup stack[256]={{.uc=1}};
    NSUInteger depth=0, i=0;
    while (i<s.length) {
        NSUInteger start=i;
        unichar c=[s characterAtIndex:i++];
        BLGroup *group=&stack[depth];
        if (c=='{') {
            if (depth>=255 || (depth==0 && start)) return NO;
            stack[++depth]=(BLGroup){.uc=group->uc,.hidden=group->hidden,.open=start};
        } else if (c=='}') {
            if (!depth) return NO;
            NSRange range=NSMakeRange(group->open,i-group->open);
            if (group->table==1) self.fonts=range;
            if (group->table==2) self.colors=range;
            if (group->table==3) self.expanded=range;
            if (group->picture) {
                [self.pictures addObject:[NSValue valueWithRange:NSMakeRange(group->open,i-group->open)]];
                [self emit:NSAttachmentCharacter from:group->open end:i];
            }
            if (--depth==0) self.closing=start;
        } else if (c=='\\') {
            if (!depth) return NO;
            i=start;
            NSInteger n=0;
            NSString *name=control(s,&i,&n);
            if (!name) return NO;
            if ([name isEqual:@"bin"]) {
                if (n<0 || (NSUInteger)n>s.length-i) return NO;
                i+=n;
                self.protectedData=YES;
                continue;
            }
            if (depth==2) {
                if ([name isEqual:@"fonttbl"]) group->table=1;
                if ([name isEqual:@"colortbl"]) group->table=2;
                if ([name isEqual:@"expandedcolortbl"]) group->table=3;
            }
            if (stack[2].table==1 && depth>=2 && [name isEqual:@"f"] && n>=0)
                self.nextFont=MAX(self.nextFont,n+1);
            if (group->hidden) continue;
            // A Word-compatible picture may be inside a starred wrapper,
            // followed by a nonshppict fallback of the same image.
            if ([name isEqual:@"*"] && [s rangeOfString:@"\\shppict" options:NSAnchoredSearch
                range:NSMakeRange(i,s.length-i)].location==i) continue;
            if ([name isEqual:@"pict"]) {
                group->hidden=group->picture=YES;
                self.protectedData=YES;
            } else if ([name isEqual:@"*"] || [skip containsObject:name]) {
                group->hidden=YES;
                if (!([name isEqual:@"fonttbl"] || [name isEqual:@"colortbl"] ||
                      ([name isEqual:@"*"] && [s rangeOfString:@"\\expandedcolortbl" options:NSAnchoredSearch
                          range:NSMakeRange(i,s.length-i)].location==i))) self.protectedData=YES;
            } else if ([name isEqual:@"uc"]) {
                if (n<0 || n>64) return NO;
                group->uc=n;
            } else if ([name isEqual:@"u"]) {
                for (NSInteger k=0;k<group->uc && i<s.length;k++) {
                    unichar next=[s characterAtIndex:i];
                    if (next=='{' || next=='}') break;
                    if (next=='\\') {
                        NSInteger dummy;
                        if (!control(s,&i,&dummy)) return NO;
                    } else i++;
                }
                [self emit:(unichar)n from:start end:i];
            } else if ([name isEqual:@"'"]) {
                uint8_t byte=(uint8_t)n;
                NSString *decoded=[[NSString alloc] initWithBytes:&byte length:1 encoding:NSWindowsCP1252StringEncoding];
                [self emit:[decoded characterAtIndex:0] from:start end:i];
            } else if (symbol[name]) {
                [self emit:[symbol[name] characterAtIndex:0] from:start end:i];
            } else if ([name hasPrefix:@"Scr"] || [name hasPrefix:@"scr"] || [name isEqual:@"field"] ||
                       [name isEqual:@"v"] || [name isEqual:@"s"] || [name isEqual:@"cs"]) {
                self.protectedData=YES;
            }
        } else if (!group->hidden && c!='\n' && c!='\r') {
            if (depth) [self emit:c from:start end:i];
            else if (c!=' ' && c!='\t') return NO;
        }
    }
    return !depth && self.closing;
}
// New fonts and colors get new table indices. Never reorder existing slots,
// because even unseen fields and destinations may refer to them.
- (NSInteger)addFont:(NSFont *)font {
    NSString *name=font.fontName;
    if (!self.fonts.length || !name.length || ![name canBeConvertedToEncoding:NSASCIIStringEncoding] ||
        [name rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"{};\\\n\r"]].location!=NSNotFound)
        return -1;
    if (!self.addedFonts) self.addedFonts=[NSMutableArray array];
    if (![self.addedFonts containsObject:name]) [self.addedFonts addObject:name];
    return self.nextFont+[self.addedFonts indexOfObject:name];
}
- (NSInteger)addColor:(NSColor *)color {
    if (!color) return 0;
    NSColor *rgb=[color colorUsingColorSpace:NSColorSpace.genericRGBColorSpace];
    if (!rgb || !self.colors.length || rgb.alphaComponent<.999) return -1;
    if (!self.addedColors) {
        self.addedColors=[NSMutableArray array];
        self.nextColor=[[self.raw substringWithRange:self.colors] componentsSeparatedByString:@";"].count-1;
        if (!self.nextColor) return -1;
    }
    NSString *entry=[NSString stringWithFormat:@"\\red%ld\\green%ld\\blue%ld;",lround(255*rgb.redComponent),
        lround(255*rgb.greenComponent),lround(255*rgb.blueComponent)];
    if (![self.addedColors containsObject:entry]) [self.addedColors addObject:entry];
    return self.nextColor+[self.addedColors indexOfObject:entry];
}
- (BOOL)insertTables:(NSMutableString *)out {
    if (!self.addedColors.count && !self.addedFonts.count) return YES;
    NSMutableDictionary<NSNumber *,NSString *> *inserts=[NSMutableDictionary dictionary];
    if (self.addedColors.count) {
        inserts[@(NSMaxRange(self.colors)-1)]=[self.addedColors componentsJoinedByString:@""];
        if (self.expanded.length) inserts[@(NSMaxRange(self.expanded)-1)]=
            [@"" stringByPaddingToLength:self.addedColors.count withString:@";" startingAtIndex:0];
    }
    if (self.addedFonts.count) {
        NSMutableString *rows=[NSMutableString string];
        BOOL grouped=[[self.raw substringWithRange:self.fonts] componentsSeparatedByString:@"{"].count>2;
        NSInteger i=self.nextFont;
        for (NSString *name in self.addedFonts) {
            if (grouped) [rows appendString:@"{"];
            [rows appendFormat:@"\\f%ld\\fnil\\fcharset0 %@;",(long)i++,name];
            if (grouped) [rows appendString:@"}"];
        }
        inserts[@(NSMaxRange(self.fonts)-1)]=rows;
    }
    for (NSNumber *index in [inserts.allKeys sortedArrayUsingSelector:@selector(compare:)].reverseObjectEnumerator) {
        NSUInteger i=index.unsignedIntegerValue;
        if (i>=out.length || [out characterAtIndex:i]!='}') return NO;
        [out insertString:inserts[index] atIndex:i];
    }
    return YES;
}
- (BOOL)load:(NSData *)data {
    self.raw=sourceString(data);
    self.spans=[NSMutableData data];
    self.units=[NSMutableData data];
    self.pictures=[NSMutableArray array];
    if (![self scan]) return NO;
    NSMutableString *preview=self.raw.mutableCopy;
    for (NSValue *v in self.pictures.reverseObjectEnumerator)
        [preview replaceCharactersInRange:v.rangeValue withString:@"{\\uc1\\u-4?}"];
    NSMutableAttributedString *display=[[[NSAttributedString alloc] initWithRTF:latin(preview) documentAttributes:NULL] mutableCopy];
    if (!display) return NO;
    NSString *indexed=[[NSString alloc] initWithCharacters:self.units.bytes length:self.units.length/sizeof(unichar)];
    self.aligned=[indexed isEqualToString:display.string];
    if (self.pictures.count && !self.aligned) return NO;
    const BLSourceSpan *spans=self.spans.bytes;
    NSUInteger cursor=0;
    for (NSValue *value in self.pictures) {
        NSRange range=value.rangeValue;
        while (cursor<display.length && spans[cursor].start<range.location) cursor++;
        if (cursor>=display.length || spans[cursor].start!=range.location) return NO;
        NSTextAttachment *attachment=picture([self.raw substringWithRange:range]);
        if (attachment) [display addAttribute:NSAttachmentAttributeName value:attachment range:NSMakeRange(cursor,1)];
        else [display replaceCharactersInRange:NSMakeRange(cursor,1) withString:@"\u25a3"];
    }
    // These are inline references into the project's content.styles file.
    // Hide just the delimiters in the editor, keeping their source bytes.
    NSRegularExpression *regex=[NSRegularExpression regularExpressionWithPattern:@"<!?\\$Scr_[A-Za-z]+::[0-9]+>"
        options:0 error:NULL];
    NSArray *marks=[regex matchesInString:display.string options:0 range:NSMakeRange(0,display.length)];
    for (NSTextCheckingResult *mark in marks.reverseObjectEnumerator) {
        self.protectedData=YES;
        [display deleteCharactersInRange:mark.range];
        if (self.aligned) {
            NSRange bytes=NSMakeRange(mark.range.location*sizeof(BLSourceSpan),mark.range.length*sizeof(BLSourceSpan));
            [self.spans replaceBytesInRange:bytes withBytes:NULL length:0];
        }
    }
    self.units=nil;
    self.text=display;
    return YES;
}
@end

NSAttributedString *BLScrivReadRTF(NSData *rtf, NSError **error) {
    @try {
        BLScrivSource *source=[BLScrivSource new];
        if ([source load:rtf]) return source.text;
    } @catch (NSException *exception) { (void)exception; }
    return failRTF(error,@"This Scrivener section contains unreadable or unsupported RTF. Its source was left intact.");
}

// AppKit drops attachments when producing plain RTF. Emit lossless PNG or
// JPEG data directly in standard pict groups, with the display size in twips.
static NSData *imageBytes(NSTextAttachment *a) {
    NSFileWrapper *wrapper=a.fileWrapper;
    return wrapper.isRegularFile ? wrapper.regularFileContents : a.contents;
}
static CGFloat displayWidth(NSTextAttachment *a) {
    NSString *name=a.fileWrapper.preferredFilename;
    if ([name hasPrefix:@"breathless-"]) return [name substringFromIndex:11].doubleValue;
    return a.bounds.size.width;
}
static NSString *pictureRTF(NSTextAttachment *a) {
    NSData *data=imageBytes(a);
    NSBitmapImageRep *rep=[NSBitmapImageRep imageRepWithData:data];
    if (!rep || rep.pixelsWide<1 || rep.pixelsHigh<1) return nil;
    const uint8_t *b=data.bytes;
    BOOL jpg=data.length>3 && b[0]==0xff && b[1]==0xd8 && b[2]==0xff;
    if (!jpg && !(data.length>8 && !memcmp(b,"\x89PNG\r\n\x1a\n",8)))
        data=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if (!data.length) return nil;
    CGFloat width=displayWidth(a);
    if (width<1) width=rep.size.width;
    CGFloat height=width*rep.pixelsHigh/rep.pixelsWide;
    NSMutableString *raw=[NSMutableString stringWithFormat:@"{\\pict\\%@\\picw%ld\\pich%ld\\picwgoal%ld\\pichgoal%ld\n",
        jpg ? @"jpegblip" : @"pngblip",(long)rep.pixelsWide,(long)rep.pixelsHigh,lround(width*20),lround(height*20)];
    static const char *digits="0123456789abcdef";
    b=data.bytes;
    NSMutableData *hex=[NSMutableData dataWithLength:data.length*2];
    char *bytes=hex.mutableBytes;
    for (NSUInteger i=0;i<data.length;i++) {
        bytes[2*i]=digits[b[i]>>4]; bytes[2*i+1]=digits[b[i]&15];
    }
    [raw appendString:sourceString(hex)];
    [raw appendString:@"}"];
    return raw;
}

static NSData *freshRTF(NSAttributedString *document) {
    NSMutableAttributedString *copy=document.mutableCopy;
    NSMutableDictionary *replacements=[NSMutableDictionary dictionary];
    for (NSUInteger i=copy.length;i>0;) {
        i--;
        if ([copy.string characterAtIndex:i]!=NSAttachmentCharacter) continue;
        NSTextAttachment *attachment=[document attribute:NSAttachmentAttributeName atIndex:i effectiveRange:NULL];
        NSString *body=attachment ? pictureRTF(attachment) : nil;
        if (!body) return nil;
        NSString *marker=NSUUID.UUID.UUIDString;
        replacements[marker]=body;
        [copy replaceCharactersInRange:NSMakeRange(i,1) withAttributedString:[[NSAttributedString alloc] initWithString:marker]];
    }
    NSData *data=[copy RTFFromRange:NSMakeRange(0,copy.length) documentAttributes:@{}];
    if (!replacements.count) return data;
    NSMutableString *s=sourceString(data).mutableCopy;
    for (NSString *marker in replacements) {
        NSRange r=[s rangeOfString:marker];
        if (r.location==NSNotFound) return nil;
        [s replaceCharactersInRange:r withString:replacements[marker]];
    }
    return latin(s);
}

static NSString *literal(NSAttributedString *document, NSRange range) {
    NSMutableString *s=[NSMutableString string];
    for (NSUInteger i=range.location;i<NSMaxRange(range);i++) {
        unichar c=[document.string characterAtIndex:i];
        if (c==NSAttachmentCharacter) {
            NSTextAttachment *a=[document attribute:NSAttachmentAttributeName atIndex:i effectiveRange:NULL];
            NSString *picture=a ? pictureRTF(a) : nil;
            if (!picture) return nil;
            [s appendString:picture];
        } else if (c=='\n') [s appendString:@"\\par "];
        else if (c=='\t') [s appendString:@"\\tab "];
        else if (c==0x2028) [s appendString:@"\\line "];
        else if (c=='\f') [s appendString:@"\\page "];
        else if (c<32 || c>126) [s appendFormat:@"\\u%d?",(int)(int16_t)c];
        else {
            if (c=='{' || c=='}' || c=='\\') [s appendString:@"\\"];
            [s appendFormat:@"%C",c];
        }
    }
    return s;
}

static NSArray<NSString *> *tokens(NSString *string) {
    // A word at a time avoids quadratic edit-distance work over individual
    // characters. Match punctuation and spaces independently of adjacent text.
    NSMutableArray *result=[NSMutableArray array];
    NSRegularExpression *words=[NSRegularExpression regularExpressionWithPattern:@"[\\p{L}\\p{M}\\p{N}_]+|[ \\t]+|(?s:.)"
        options:0 error:NULL];
    [words enumerateMatchesInString:string options:0 range:NSMakeRange(0,string.length)
        usingBlock:^(NSTextCheckingResult *match,NSMatchingFlags flags,BOOL *stop) {
        (void)flags;
        if (result.count>=250000) { *stop=YES; return; }
        [result addObject:[string substringWithRange:match.range]];
    }];
    return result.count<250000 ? result : nil;
}

// Pairs of old and new ranges. Common text between independent edits stays in
// its exact position, together with any invisible controls in that text.
static NSArray<NSArray<NSValue *> *> *changes(NSString *a, NSString *b) {
    if ([a isEqualToString:b]) return @[];
    NSArray<NSString *> *before=tokens(a), *after=tokens(b);
    if (!before || !after) return nil;
    NSUInteger p=0,q=0,start=0;
    while (p<before.count && p<after.count && [before[p] isEqualToString:after[p]]) start+=before[p++].length;
    while (q<before.count-p && q<after.count-p &&
        [before[before.count-q-1] isEqualToString:after[after.count-q-1]]) q++;
    before=[before subarrayWithRange:NSMakeRange(p,before.count-p-q)];
    after=[after subarrayWithRange:NSMakeRange(p,after.count-p-q)];
    NSMutableArray *result=[NSMutableArray array];
    NSMutableIndexSet *removed=[NSMutableIndexSet indexSet], *added=[NSMutableIndexSet indexSet];
    if (!before.count || !after.count) {
        [removed addIndexesInRange:NSMakeRange(0,before.count)];
        [added addIndexesInRange:NSMakeRange(0,after.count)];
    } else {
        if (before.count+after.count>80000) return nil;
        NSOrderedCollectionDifference *diff=[after differenceFromArray:before];
        for (NSOrderedCollectionChange *c in diff.removals) [removed addIndex:c.index];
        for (NSOrderedCollectionChange *c in diff.insertions) [added addIndex:c.index];
    }
    NSUInteger x=start,y=start,i=0,j=0;
    while (i<before.count || j<after.count) {
        NSUInteger old=x,new=y;
        while (i<before.count && [removed containsIndex:i]) x+=before[i++].length;
        while (j<after.count && [added containsIndex:j]) y+=after[j++].length;
        if (x!=old || y!=new) {
            NSUInteger end=x,other=y;
            // A partial edit within a word need not touch the entire word.
            while (old<end && new<other && [a characterAtIndex:old]==[b characterAtIndex:new] &&
                !CFStringIsSurrogateHighCharacter([a characterAtIndex:old])) { old++; new++; }
            while (old<end && new<other && [a characterAtIndex:end-1]==[b characterAtIndex:other-1] &&
                !CFStringIsSurrogateLowCharacter([a characterAtIndex:end-1])) { end--; other--; }
            [result addObject:@[[NSValue valueWithRange:NSMakeRange(old,end-old)],
                                [NSValue valueWithRange:NSMakeRange(new,other-new)]]];
        } else {
            if (i>=before.count || j>=after.count || ![before[i] isEqualToString:after[j]]) return nil;
            x+=before[i++].length; y+=after[j++].length;
        }
    }
    return result;
}

static BOOL same(id a, id b) { return a==b || [a isEqual:b]; }
static BOOL equivalentColor(NSColor *a, NSColor *b) {
    if (same(a,b)) return YES;
    if (!a || !b) return NO;
    a=[a colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    b=[b colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return a && b && fabs(a.redComponent-b.redComponent)<.005 &&
        fabs(a.greenComponent-b.greenComponent)<.005 && fabs(a.blueComponent-b.blueComponent)<.005 &&
        fabs(a.alphaComponent-b.alphaComponent)<.005;
}

// For edits to documents with opaque destinations, restrict style changes to
// portable inline controls. More complex formatting in ordinary Cocoa RTF is
// handled by the native writer, including its font, color and paragraph tables.
static NSString *styleDelta(BLScrivSource *source, NSDictionary *base, NSDictionary *edit) {
    if (same(base,edit) || !edit.count) return @"";
    NSMutableString *style=[NSMutableString string];
    NSFont *a=base[NSFontAttributeName], *b=edit[NSFontAttributeName];
    if (b && a && ![a isEqual:b]) {
        // TextKit gives emoji a system fallback font when inserting text.
        // Keep the surrounding font and let each reader resolve the glyph.
        if (![a.familyName isEqual:b.familyName] && ![b.fontName isEqual:@"AppleColorEmoji"]) {
            if (!source) return nil;
            NSInteger index=[source addFont:b];
            if (index<0) return nil;
            [style appendFormat:@"\\f%ld",(long)index];
        }
        if (fabs(a.pointSize-b.pointSize)>.01) [style appendFormat:@"\\fs%ld",lround(b.pointSize*2)];
        NSUInteger old=[NSFontManager.sharedFontManager traitsOfFont:a];
        NSUInteger new=[NSFontManager.sharedFontManager traitsOfFont:b];
        if ((old^new)&NSBoldFontMask) [style appendString:new&NSBoldFontMask ? @"\\b" : @"\\b0"];
        if ((old^new)&NSItalicFontMask) [style appendString:new&NSItalicFontMask ? @"\\i" : @"\\i0"];
    }
    for (NSString *key in @[NSUnderlineStyleAttributeName,NSStrikethroughStyleAttributeName]) {
        NSInteger x=[base[key] integerValue], y=[edit[key] integerValue];
        if (x==y) continue;
        if (y>1) return nil;
        if ([key isEqual:NSUnderlineStyleAttributeName]) [style appendString:y ? @"\\ul" : @"\\ulnone"];
        else [style appendString:y ? @"\\strike" : @"\\strike0"];
    }
    if (!same(base[NSLinkAttributeName],edit[NSLinkAttributeName]) ||
        !same(base[NSParagraphStyleAttributeName],edit[NSParagraphStyleAttributeName])) return nil;
    for (NSString *key in @[NSForegroundColorAttributeName,NSBackgroundColorAttributeName]) {
        if (equivalentColor(base[key],edit[key])) continue;
        if (!source) return nil;
        NSInteger index=[source addColor:edit[key]];
        if (index<0) return nil;
        [style appendFormat:@"\\%@%ld",[key isEqual:NSForegroundColorAttributeName]?@"cf":@"cb",(long)index];
    }
    for (NSString *key in @[NSSuperscriptAttributeName,NSBaselineOffsetAttributeName,NSKernAttributeName,NSLigatureAttributeName])
        if ([base[key] doubleValue]!=[edit[key] doubleValue]) return nil;
    return style;
}

static NSDictionary *attributes(NSAttributedString *text, NSUInteger index) {
    if (!text.length) return @{};
    return [text attributesAtIndex:MIN(index,text.length-1) effectiveRange:NULL];
}

static NSString *wrap(NSString *text, NSString *style) {
    if (!text.length) return @"";
    return [NSString stringWithFormat:@"{\\uc1%@ %@}",style,text];
}


// The RTF on either side of a run may include groups or destinations that
// have no on-screen characters. Split at every such boundary so replacing
// text can never erase an intervening note, field, picture, or style code.
static void replaceTokens(BLScrivSource *source, NSMutableString *out, NSRange old,
                          NSString *replacement, NSString *inlineStyle) {
    const BLSourceSpan *spans=source.spans.bytes;
    if (!old.length) return;
    NSUInteger end=NSMaxRange(old);
    while (end>old.location) {
        NSUInteger part=end-1;
        while (part>old.location && spans[part-1].end==spans[part].start) part--;
        NSRange bytes=NSMakeRange(spans[part].start,spans[end-1].end-spans[part].start);
        // Borrowed tokens keep their original Unicode fallback width.
        NSString *text=inlineStyle ? [NSString stringWithFormat:@"{%@ %@}",inlineStyle,[source.raw substringWithRange:bytes]] :
            part==old.location ? replacement : @"";
        [out replaceCharactersInRange:bytes withString:text];
        end=part;
    }
}

static BOOL applyStyle(BLScrivSource *source, NSMutableString *out, NSAttributedString *base, NSRange old,
                       NSAttributedString *edit, NSRange new) {
    if (old.length!=new.length) return NO;
    NSUInteger length=old.length;
    while (length) {
        NSRange a,b;
        NSDictionary *original=[base attributesAtIndex:old.location+length-1 effectiveRange:&a];
        NSDictionary *edited=[edit attributesAtIndex:new.location+length-1 effectiveRange:&b];
        NSUInteger n=MIN(length,MIN(old.location+length-a.location,new.location+length-b.location));
        if (!n) return NO;
        length-=n;
        NSRange slice=NSMakeRange(old.location+length,n);
        NSTextAttachment *left=original[NSAttachmentAttributeName], *right=edited[NSAttachmentAttributeName];
        if (left || right) {
            if (!left || !right) return NO;
            if (!same(imageBytes(left),imageBytes(right)) || fabs(displayWidth(left)-displayWidth(right))>.1) {
                NSString *picture=pictureRTF(right);
                if (!picture || n!=1) return NO;
                replaceTokens(source,out,slice,picture,nil);
            }
            continue;
        }
        NSString *delta=styleDelta(source,original,edited);
        if (!delta) return NO;
        if (delta.length) replaceTokens(source,out,slice,nil,delta);
    }
    return YES;
}

static NSData *splice(BLScrivSource *source, NSAttributedString *base, NSAttributedString *edit) {
    NSArray *changeset=changes(base.string,edit.string);
    if (!changeset) return nil;
    NSMutableString *out=source.raw.mutableCopy;
    const BLSourceSpan *spans=source.spans.bytes;
    NSUInteger oldEnd=base.length,newEnd=edit.length;
    for (NSArray<NSValue *> *pair in changeset.reverseObjectEnumerator) {
        NSRange old=pair[0].rangeValue, new=pair[1].rangeValue;
        if (!applyStyle(source,out,base,NSMakeRange(NSMaxRange(old),oldEnd-NSMaxRange(old)),
            edit,NSMakeRange(NSMaxRange(new),newEnd-NSMaxRange(new)))) return nil;
        oldEnd=old.location; newEnd=new.location;
        NSUInteger anchor=old.location;
        NSDictionary *inherited=attributes(base,anchor);
        NSUInteger point=anchor==base.length ? source.closing : spans[anchor].start;
        if (!old.length && anchor>0 && new.length) {
            NSDictionary *left=attributes(base,anchor-1);
            NSDictionary *incoming=attributes(edit,new.location);
            // Prefer an adjacent run with the insertion's existing attributes.
            // At the end of a link or closing style, keep new body text outside.
            BOOL leftMatches=[styleDelta(nil,left,incoming) isEqual:@""];
            BOOL rightMatches=anchor<base.length && [styleDelta(nil,inherited,incoming) isEqual:@""];
            if (leftMatches && !rightMatches) {
                point=spans[anchor-1].end;
                inherited=left;
            } else if (anchor==base.length && !incoming[NSLinkAttributeName] && left[NSLinkAttributeName]) {
                inherited=@{};
            }
        }
        NSMutableString *replacement=[NSMutableString string];
        for (NSUInteger i=new.location;i<NSMaxRange(new);) {
            NSRange run;
            NSDictionary *attrs=[edit attributesAtIndex:i effectiveRange:&run];
            run=NSIntersectionRange(run,new);
            NSString *bytes=literal(edit,run);
            if (!bytes || !run.length) return nil;
            NSString *delta=attrs[NSAttachmentAttributeName] || !inherited.count ? @"" : styleDelta(source,inherited,attrs);
            if (!delta) return nil;
            [replacement appendString:wrap(bytes,delta)];
            i=NSMaxRange(run);
        }
        if (old.length) {
            // An unsupported image is shown as a small box. Avoid deleting
            // the only copy of its bytes as a side effect of a text edit.
            for (NSUInteger i=old.location;i<NSMaxRange(old);i++) {
                if ([base.string characterAtIndex:i]==0x25a3 && spans[i].end-spans[i].start>8) return nil;
            }
            replaceTokens(source,out,old,replacement,nil);
        } else if (replacement.length) [out insertString:replacement atIndex:point];
    }
    if (!applyStyle(source,out,base,NSMakeRange(0,oldEnd),edit,NSMakeRange(0,newEnd))) return nil;
    return [source insertTables:out] ? latin(out) : nil;
}

// Re-read the exact bytes to be committed, not the editor's cached RTFD.
// In particular, a failed encoding conversion or a missing/extra picture
// must reject an update rather than produce a lossy "successful" export.
static NSCountedSet *linkedNotes(NSAttributedString *text) {
    NSCountedSet *ids=[NSCountedSet set];
    [text enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0,text.length) options:0 usingBlock:^(id link,NSRange r,BOOL *stop) {
        (void)r; (void)stop;
        NSString *url=[link description];
        if ([url.lowercaseString hasPrefix:@"scrivcmt://"]) [ids addObject:url];
    }];
    return ids;
}

static BOOL verified(NSData *data, NSAttributedString *expected, NSAttributedString *original) {
    if (!data.length) return NO;
    NSAttributedString *actual=BLScrivReadRTF(data,NULL);
    if (!actual || ![actual.string isEqualToString:expected.string]) return NO;
    if (original) {
        // A raw field with an empty result no longer anchors its sidebar note.
        NSCountedSet *before=linkedNotes(original);
        if (before.count) {
            NSCountedSet *after=linkedNotes(actual);
            for (NSString *key in before) if ([after countForObject:key]<[before countForObject:key]) return NO;
        }
    }
    for (NSUInteger i=0;i<expected.length;) {
        NSRange r;
        NSDictionary *attrs=[expected attributesAtIndex:i effectiveRange:&r];
        NSTextAttachment *image=attrs[NSAttachmentAttributeName];
        if (image && ![actual attribute:NSAttachmentAttributeName atIndex:i effectiveRange:NULL]) return NO;
        i=NSMaxRange(r);
    }
    return YES;
}

static NSData *updateRTF(NSData *original, NSAttributedString *baseline, NSAttributedString *edited, BOOL plainNotes, NSError **error) {
    @try {
        if (!edited) return failRTF(error,@"The edited section could not be read.");
        BLScrivSource *source=nil;
        if (original.length) {
            source=[BLScrivSource new];
            if (![source load:original])
                return failRTF(error,@"The original Scrivener section could not be read safely.");
            if (!baseline) baseline=source.text;
            if (![baseline.string isEqualToString:source.text.string])
                return failRTF(error,@"The Scrivener section differs from the copy that was opened. Reopen it before saving.");
            if ([baseline isEqualToAttributedString:edited]) return original;
            if (source.aligned && baseline.length) {
                NSData *updated=splice(source,baseline,edited);
                if ([updated isEqual:original] || verified(updated,edited,source.text)) return updated;
            }
            // The inspector edits notes as plain text. Rebuilding its display
            // string as fresh RTF would silently discard original formatting.
            if (plainNotes && source.text.length)
                return failRTF(error,@"This note needs to be edited in Scrivener to preserve its formatting.");
            if (source.protectedData)
                return failRTF(error,@"This edit would change protected Scrivener formatting or notes. Save a breathless copy or undo the edit.");
        }
        NSData *data=freshRTF(edited);
        if (verified(data,edited,source.text)) return data;
    } @catch (NSException *exception) { (void)exception; }
    return failRTF(error,@"This section could not be converted to RTF without losing content. The original was preserved.");
}

NSData *BLScrivUpdateRTF(NSData *original, NSAttributedString *baseline, NSAttributedString *edited, NSError **error) {
    return updateRTF(original,baseline,edited,NO,error);
}

NSData *BLScrivUpdateNotes(NSData *original, NSString *before, NSString *after, NSError **error) {
    NSAttributedString *baseline=[[NSAttributedString alloc] initWithString:before];
    NSAttributedString *edited=[[NSAttributedString alloc] initWithString:after];
    return updateRTF(original,baseline,edited,YES,error);
}

NSData *BLScrivWriteRTF(NSData *original, NSAttributedString *edited, NSError **error) {
    return BLScrivUpdateRTF(original,nil,edited,error);
}

static BOOL validSpan(NSString *s,NSRange range) {
    if (range.location>s.length || range.length>s.length-range.location) return NO;
    if (!range.length) return range.location==s.length || [s rangeOfComposedCharacterSequenceAtIndex:range.location].location==range.location;
    return NSEqualRanges(range,[s rangeOfComposedCharacterSequencesForRange:range]);
}
NSArray<NSArray<NSValue *> *> *BLScrivenerSpans(NSAttributedString *local,NSAttributedString *project) {
    if (!local || !project) return nil;
    NSArray *edits=changes(local.string,project.string);
    if (!edits || edits.count>2000) return nil;
    // Walk matching text runs as well, so two formatting-only edits do not
    // make the untouched words between them part of the proposed replacement.
    NSMutableArray *spans=[NSMutableArray array];
    NSUInteger x=0,y=0;
    for (NSUInteger i=0;i<=edits.count;i++) {
        NSRange a=i<edits.count ? [edits[i][0] rangeValue] : NSMakeRange(local.length,0);
        NSRange b=i<edits.count ? [edits[i][1] rangeValue] : NSMakeRange(project.length,0);
        if (a.location<x || b.location<y || a.location-x!=b.location-y ||
            !validSpan(local.string,a) || !validSpan(project.string,b)) return nil;
        while (x<a.location) {
            NSRange ra,rb;
            NSDictionary *left=[local attributesAtIndex:x effectiveRange:&ra];
            NSDictionary *right=[project attributesAtIndex:y effectiveRange:&rb];
            NSUInteger count=MIN(a.location-x,MIN(NSMaxRange(ra)-x,NSMaxRange(rb)-y));
            if (!count || spans.count>2000) return nil;
            NSRange one=NSMakeRange(x,count),two=NSMakeRange(y,count);
            if ([local.string compare:[project.string substringWithRange:two] options:NSLiteralSearch range:one]!=NSOrderedSame) return nil;
            if (![left isEqual:right]) {
                if (!validSpan(local.string,one) || !validSpan(project.string,two)) return nil;
                [spans addObject:@[[NSValue valueWithRange:one],[NSValue valueWithRange:two]]];
            }
            x+=count; y+=count;
        }
        if (i<edits.count) [spans addObject:edits[i]];
        x=NSMaxRange(a); y=NSMaxRange(b);
    }
    return spans;
}
