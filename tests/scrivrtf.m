#import "scrivrtf.h"

static void check(BOOL ok,NSString *message) {
    if (!ok) { NSLog(@"Scrivener RTF test failed. %@",message); exit(1); }
}

static NSData *sample(NSString *body) {
    return [[NSString stringWithFormat:@"{\\rtf1\\ansi\\ansicpg1252\\cocoartf2864\n"
        @"{\\fonttbl\\f0\\fswiss\\fcharset0 Helvetica;}\n"
        @"{\\colortbl;\\red255\\green255\\blue255;}\\pard\\f0\\fs24 %@}",body]
        dataUsingEncoding:NSISOLatin1StringEncoding];
}
static NSString *source(NSData *data) {
    return [[NSString alloc] initWithData:data encoding:NSISOLatin1StringEncoding];
}
static NSAttributedString *readRTF(NSData *raw) {
    NSError *error=nil;
    NSAttributedString *text=BLScrivReadRTF(raw,&error);
    check(text!=nil,error.localizedDescription);
    return text;
}
static NSData *update(NSData *raw,NSAttributedString *baseline,NSAttributedString *edit) {
    NSError *error=nil;
    NSData *out=BLScrivUpdateRTF(raw,baseline,edit,&error);
    check(out!=nil,error.localizedDescription);
    check([readRTF(out).string isEqualToString:edit.string],@"Exact edited text round-trips");
    return out;
}
static void checkTrait(NSAttributedString *text,NSString *word,NSFontTraitMask trait) {
    NSRange range=[text.string rangeOfString:word];
    check(range.location!=NSNotFound,word);
    NSFont *font=[text attribute:NSFontAttributeName atIndex:range.location effectiveRange:NULL];
    check(([NSFontManager.sharedFontManager traitsOfFont:font]&trait)!=0,[@"Font trait on " stringByAppendingString:word]);
}
static void checkProtected(void) {
    NSString *hidden=@"{\\*\\Scrv_data revision\\{1\\} {\\*\\custom hi}}";
    NSString *note=@"{\\footnote Other {\\i footnote} information}";
    NSString *link=@"{\\field{\\*\\fldinst HYPERLINK \"scrivcmt://4D6C5D\"}{\\fldrslt Notes}}";
    NSString *markers=@"<$Scr_H::3>{\\b North}<!$Scr_H::3>";
    NSString *body=[NSString stringWithFormat:@"A %@ road %@%@with %@. %@ %@" ,markers,hidden,note,link,
        @"{\\i Rain} fell.",@"\\'97\\u945?\\\nEnd."];
    NSData *raw=sample(body);
    NSAttributedString *text=readRTF(raw);
    check([text.string isEqual:@"A North road with Notes. Rain fell. —α\nEnd."],text.string);
    check([update(raw,text,text.mutableCopy) isEqual:raw],@"Unchanged bytes preserved");
    NSMutableAttributedString *edit=text.mutableCopy;
    [edit replaceCharactersInRange:[edit.string rangeOfString:@"road"] withString:@"coast {path} \\\\雪🌊"];
    [edit replaceCharactersInRange:[edit.string rangeOfString:@"fell"] withString:@"stopped"];
    [edit replaceCharactersInRange:NSMakeRange(edit.length,0) withString:@"\nA new ending."];
    NSData *saved=update(raw,text,edit);
    NSString *serialized=source(saved);
    for (NSString *keep in @[hidden,note,link,markers]) check([serialized containsString:keep],keep);
    checkTrait(readRTF(saved),@"North",NSBoldFontMask);
    checkTrait(readRTF(saved),@"Rain",NSItalicFontMask);
    NSRange r=[edit.string rangeOfString:@"stopped"];
    NSFont *base=[edit attribute:NSFontAttributeName atIndex:r.location effectiveRange:NULL];
    [edit addAttribute:NSFontAttributeName value:[NSFontManager.sharedFontManager convertFont:base toHaveTrait:NSBoldFontMask] range:r];
    checkTrait(readRTF(update(raw,text,edit)),@"stopped",NSBoldFontMask);
    [edit addAttribute:NSForegroundColorAttributeName value:NSColor.redColor range:r];
    [edit addAttribute:NSFontAttributeName value:[NSFont fontWithName:@"Palatino" size:16] range:r];
    NSData *rich=update(raw,text,edit);
    check([source(rich) containsString:link],@"Linked comment survives color and font changes");
    NSAttributedString *reopened=readRTF(rich);
    NSFont *changed=[reopened attribute:NSFontAttributeName atIndex:r.location effectiveRange:NULL];
    NSColor *color=[reopened attribute:NSForegroundColorAttributeName atIndex:r.location effectiveRange:NULL];
    check([changed.familyName isEqual:@"Palatino"] && fabs(changed.pointSize-16)<.01,@"New font in protected file");
    check([color colorUsingColorSpace:NSColorSpace.sRGBColorSpace].redComponent>.95,@"Color in protected file");
    [edit addAttribute:NSLinkAttributeName value:@"https://example.test" range:r];
    NSError *error=nil;
    check(!BLScrivUpdateRTF(raw,text,edit,&error) && error!=nil,@"Reject unsupported edits to protected content");
    edit=text.mutableCopy;
    [edit deleteCharactersInRange:[edit.string rangeOfString:@"Notes"]];
    check(!BLScrivUpdateRTF(raw,text,edit,NULL),@"Deleting a linked note's complete anchor requires Scrivener");
    NSData *simple=[@"{\\rtf1\\ansi Salt {\\i water}. {\\*\\Scrv_meta retained}}" dataUsingEncoding:NSUTF8StringEncoding];
    NSAttributedString *simpleText=readRTF(simple);
    edit=simpleText.mutableCopy;
    NSFont *emoji=[NSFont fontWithName:@"AppleColorEmoji" size:12];
    [edit appendAttributedString:[[NSAttributedString alloc] initWithString:@"🍵" attributes:@{NSFontAttributeName:emoji}]];
    check([source(update(simple,simpleText,edit)) containsString:@"retained"],@"TextKit emoji fallback needs no new font table");
}

static void checkNotes(void) {
    NSData *raw=sample(@"Before {\\i dark} and {\\b dawn}.\\par Notes");
    NSAttributedString *base=[[NSAttributedString alloc] initWithString:readRTF(raw).string];
    NSMutableAttributedString *edit=base.mutableCopy;
    [edit replaceCharactersInRange:NSMakeRange(0,6) withString:@"After"];
    [edit replaceCharactersInRange:NSMakeRange(edit.length,0) withString:@": check the tide."];
    NSData *saved=update(raw,base,edit);
    check([BLScrivUpdateNotes(raw,base.string,edit.string,NULL) isEqual:saved],@"The inspector preserves formatted note runs");
    checkTrait(readRTF(saved),@"dark",NSItalicFontMask);
    checkTrait(readRTF(saved),@"dawn",NSBoldFontMask);
    check([source(saved) containsString:@"{\\i dark} and {\\b dawn}."],@"Inspector edits preserve original rich source");
    [edit replaceCharactersInRange:NSMakeRange(0,edit.length) withString:@"Other"];
    check(!BLScrivUpdateRTF(raw,edit,base,NULL),@"Reject stale text");
    check(!BLScrivReadRTF([@"{\\rtf1\\ansi\\bin999 bad}" dataUsingEncoding:NSUTF8StringEncoding],NULL),@"Reject truncated binary data");
    check(!BLScrivReadRTF([@"{\\rtf1\\ansi text" dataUsingEncoding:NSUTF8StringEncoding],NULL),@"Reject truncated groups");
}

static void checkPicture(void) {
    NSBitmapImageRep *r=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:3 pixelsHigh:2 bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    [r setColor:NSColor.redColor atX:0 y:0];
    NSData *png=[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSFileWrapper *file=[[NSFileWrapper alloc] initRegularFileWithContents:png];
    file.preferredFilename=@"breathless-108-red.png";
    NSTextAttachment *attachment=[[NSTextAttachment alloc] initWithFileWrapper:file];
    NSMutableAttributedString *scene=[[NSMutableAttributedString alloc] initWithString:@"One "];
    [scene appendAttributedString:[NSAttributedString attributedStringWithAttachment:attachment]];
    [scene appendAttributedString:[[NSAttributedString alloc] initWithString:@" two"]];
    NSData *original=update(nil,nil,scene);
    check([source(original) containsString:@"\\pngblip"] && [source(original) containsString:@"\\picwgoal2160"],@"Embedded PNG dimensions");
    NSAttributedString *a=readRTF(original);
    NSTextAttachment *img=[a attribute:NSAttachmentAttributeName atIndex:4 effectiveRange:NULL];
    check([img.fileWrapper.regularFileContents isEqual:png],@"Embedded PNG bytes survive a round trip");
    NSFileWrapper *wrapper=[a fileWrapperFromRange:NSMakeRange(0,a.length) documentAttributes:@{NSDocumentTypeDocumentAttribute:NSRTFDTextDocumentType} error:NULL];
    NSAttributedString *rtfd=[[NSAttributedString alloc] initWithRTFDFileWrapper:wrapper documentAttributes:NULL];
    NSTextAttachment *rtfdImage=[rtfd attribute:NSAttachmentAttributeName atIndex:4 effectiveRange:NULL];
    check([rtfdImage.fileWrapper.preferredFilename hasPrefix:@"breathless-108-"],@"RTFD preserves image dimensions");
    NSMutableAttributedString *edit=rtfd.mutableCopy;
    [edit replaceCharactersInRange:NSMakeRange(0,3) withString:@"First"];
    NSString *saved=source(update(original,rtfd,edit));
    NSRange picture=[source(original) rangeOfString:@"{\\pict"];
    NSRange closing=[source(original) rangeOfString:@"}" options:0 range:NSMakeRange(picture.location,source(original).length-picture.location)];
    check([saved containsString:[source(original) substringWithRange:NSMakeRange(picture.location,NSMaxRange(closing)-picture.location)]],
          @"Existing picture group remains byte identical");
}

static void checkAppKit(void) {
    NSFont *font=[NSFont fontWithName:@"Palatino-Italic" size:15];
    NSMutableAttributedString *a=[[NSMutableAttributedString alloc] initWithString:@"The sea 🌊\nAt dawn."
        attributes:@{NSFontAttributeName:font}];
    NSData *raw=update(nil,nil,a);
    checkTrait(readRTF(raw),@"sea",NSItalicFontMask);
    NSMutableAttributedString *edit=readRTF(raw).mutableCopy;
    [edit addAttribute:NSForegroundColorAttributeName value:NSColor.redColor range:NSMakeRange(0,3)];
    check(![update(raw,nil,edit) isEqual:raw],@"Save ordinary Cocoa formatting");
    [edit replaceCharactersInRange:NSMakeRange(0,edit.length) withString:@""];
    check(!readRTF(update(raw,nil,edit)).length,@"Clear text");
    check(!readRTF(update(nil,nil,edit)).length,@"Empty new section");
}

int main(int argc,const char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
        checkProtected();
        checkNotes();
        checkPicture();
        checkAppKit();
        for (int i=1;i<argc;i++) {
            NSData *raw=[NSData dataWithContentsOfFile:@(argv[i])];
            NSAttributedString *base=readRTF(raw);
            check([update(raw,base,base.mutableCopy) isEqual:raw],@"Sample untouched");
            NSMutableAttributedString *edit=base.mutableCopy;
            [edit replaceCharactersInRange:NSMakeRange(edit.length,0) withString:@"\nSample edit 界 !"];
            update(raw,base,edit);
        }
        puts("Scrivener RTF edits, formatting, pictures, styles, anchors, notes and loss guards passed.");
    }
    return 0;
}
