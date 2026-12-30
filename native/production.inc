// Production pages use 55 rows of 68 fixed-pitch characters. Each draft
// section is a production scene. A trailing caret pairs dialogue blocks.
static NSString *bookJSON(id obj) {
    NSData *data=[NSJSONSerialization dataWithJSONObject:obj options:0 error:NULL];
    return data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
}
static id bookReadJSON(NSString *string,Class cls) {
    if (![string isKindOfClass:NSString.class] || !string.length) return nil;
    id obj=[NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:NULL];
    return [obj isKindOfClass:cls] ? obj : nil;
}
static BOOL scriptHeading(NSString *s) {
    return [s hasPrefix:@"INT."] || [s hasPrefix:@"EXT."] || [s hasPrefix:@"INT/EXT."] || [s hasPrefix:@"I/E."];
}
static NSString *cueType(NSString *line) {
    NSString *s=line.uppercaseString;
    for (NSString *prefix in @[@"LX ",@"LX:",@"LIGHTS:",@"LIGHTING:"]) if ([s hasPrefix:prefix]) return @"Lighting";
    for (NSString *prefix in @[@"SFX ",@"SFX:",@"SOUND:",@"MUSIC:"]) if ([s hasPrefix:prefix]) return @"Sound";
    if ([s hasPrefix:@"VFX:"] || [s hasPrefix:@"FX:"]) return @"Effects";
    if ([s hasPrefix:@"PROP:"] || [s hasPrefix:@"PROPS:"]) return @"Props";
    if ([s hasPrefix:@"["] || [s hasPrefix:@"("] || [s hasPrefix:@"STAGE:"]) return @"Stage";
    return nil;
}
static BOOL isScriptRole(NSString *s) {
    return s.length && s.length<=55 && [s isEqual:s.uppercaseString] && [s rangeOfCharacterFromSet:NSCharacterSet.letterCharacterSet].length &&
        ![s hasSuffix:@":"] && !scriptHeading(s) && !cueType(s);
}
static NSArray<NSDictionary *> *scriptBlocks(NSArray<BLPart *> *scenes) {
    NSMutableArray *all=[NSMutableArray array];
    for (BLPart *scene in scenes) {
        if ([scene.data[@"exclude"] boolValue]) continue;
        NSArray *lines=[scene.body componentsSeparatedByString:@"\n"];
        NSUInteger offset=0; BOOL first=YES;
        for (NSUInteger i=0;i<lines.count;i++) {
            NSString *s=trim(lines[i]); NSUInteger start=offset; offset+=[lines[i] length]+1;
            if (!s.length) continue;
            NSString *kind=cueType(s) ?: (scriptHeading(s) ? @"Heading" : @"Action"), *speaker=@"";
            BOOL dual=NO;
            if ([kind isEqual:@"Action"] && isScriptRole(s) && i+1<lines.count && trim(lines[i+1]).length) {
                dual=[s hasSuffix:@"^"];
                speaker=dual ? trim([s substringToIndex:s.length-1]) : s;
                if ([speaker hasPrefix:@"@"]) speaker=[speaker substringFromIndex:1];
                NSMutableArray *paragraphs=[NSMutableArray array]; kind=@"Dialogue";
                while (i+1<lines.count) {
                    NSString *next=trim(lines[i+1]);
                    if (!next.length || scriptHeading(next) || (cueType(next) && ![next hasPrefix:@"("])) break;
                    [paragraphs addObject:next]; offset+=[lines[++i] length]+1;
                }
                if (!paragraphs.count) { kind=@"Action"; speaker=@""; dual=NO; }
                else s=[paragraphs componentsJoinedByString:@"\n"];
            }
            [all addObject:@{@"id":scene.uid,@"offset":@(start),@"kind":kind,@"text":s,@"role":speaker,
                @"dual":@(dual),@"number":first ? (scene.data[@"productionNumber"] ?: @"") : @""}];
            first=NO;
        }
    }
    return all;
}
static NSArray *scriptWrap(NSString *text,NSUInteger width) {
    NSMutableArray *rows=[NSMutableArray array];
    for (NSString *paragraph in [text componentsSeparatedByString:@"\n"]) {
        NSUInteger start=0;
        while (start<paragraph.length) {
            NSUInteger count=MIN(width,paragraph.length-start);
            if (start+count<paragraph.length) {
                NSRange word=[paragraph rangeOfCharacterFromSet:NSCharacterSet.whitespaceCharacterSet options:NSBackwardsSearch range:NSMakeRange(start,count)];
                if (word.location!=NSNotFound && word.location>start) count=NSMaxRange(word)-start;
            }
            NSRange r=[paragraph rangeOfComposedCharacterSequencesForRange:NSMakeRange(start,count)];
            [rows addObject:trim([paragraph substringWithRange:r])]; start=NSMaxRange(r);
        }
    }
    return rows;
}
static NSString *paddedScript(NSString *left,NSString *right) {
    NSString *s=left ?: @"";
    if (!right.length) return s;
    return [[s stringByPaddingToLength:MAX(35,s.length+1) withString:@" " startingAtIndex:0] stringByAppendingString:right];
}
static NSArray<NSString *> *productionPages(NSArray<NSDictionary *> *blocks,BOOL television) {
    NSMutableArray *pages=[NSMutableArray array],*page=[NSMutableArray array];
    void (^finish)(void)=^{
        if (!page.count) return;
        [pages addObject:[page componentsJoinedByString:@"\n"]]; [page removeAllObjects];
    };
    for (NSUInteger i=0;i<blocks.count;i++) {
        NSDictionary *block=blocks[i],*partner=nil;
        if ([block[@"number"] length]) {
            if (page.count>=51) finish();
            [page addObject:[@"# " stringByAppendingString:block[@"number"]]];
        }
        BOOL dialogue=[block[@"role"] length]>0;
        if (dialogue && i+1<blocks.count && [blocks[i+1][@"dual"] boolValue] && [blocks[i+1][@"id"] isEqual:block[@"id"]]) partner=blocks[++i];
        NSArray *left=scriptWrap(block[@"text"],partner ? 31 : (dialogue ? 40 : 67));
        NSArray *right=partner ? scriptWrap(partner[@"text"],31) : @[];
        NSUInteger row=0,count=MAX(left.count,right.count);
        while (row<count) {
            if (page.count+(dialogue ? 3 : 1)>55) finish();
            if (dialogue) {
                NSString *suffix=!row ? @"" : television ? @" (CONTINUED)" : @" (CONT’D)";
                NSString *l=row<left.count ? [block[@"role"] stringByAppendingString:suffix] : @"";
                NSString *r=row<right.count ? [partner[@"role"] stringByAppendingString:suffix] : @"";
                [page addObject:partner ? paddedScript(l,r) : [@"                 " stringByAppendingString:l]];
            }
            NSUInteger fit=MIN(count-row,55-page.count);
            BOOL continuing=dialogue && row+fit<count;
            if (continuing) fit--;
            for (NSUInteger n=0;n<fit;n++,row++) {
                NSString *l=row<left.count ? left[row] : @"",*r=row<right.count ? right[row] : @"";
                [page addObject:partner ? paddedScript(l,r) : dialogue ? [@"           " stringByAppendingString:l] : l];
            }
            if (continuing) {
                NSString *marker=television ? @"(CONTINUES)" : @"(MORE)";
                [page addObject:partner ? paddedScript(row<left.count ? marker : @"",row<right.count ? marker : @"")
                    : [@"                 " stringByAppendingString:marker]];
            }
            if (row<count || page.count>=55) finish();
        }
        if (page.count) [page addObject:@""];
    }
    finish(); return pages;
}
static NSString *sceneSuffix(NSUInteger index) {
    NSString *s=@"";
    do { index--; s=[NSString stringWithFormat:@"%c%@",(char)('A'+index%26),s]; index/=26; } while (index);
    return s;
}
static void lockSceneNumbers(NSArray<BLPart *> *scenes) {
    NSMutableSet *taken=[NSMutableSet set];
    for (BLPart *p in scenes) if ([p.data[@"productionNumber"] length]) [taken addObject:p.data[@"productionNumber"]];
    BOOL first=!taken.count; NSUInteger previous=0;
    for (BLPart *p in scenes) {
        NSString *num=p.data[@"productionNumber"];
        if (!num.length) {
            if (first) num=@(++previous).stringValue;
            else {
                NSUInteger i=1;
                do { num=[NSString stringWithFormat:@"%lu%@",previous,sceneSuffix(i++)]; } while ([taken containsObject:num]);
            }
            p.data[@"productionNumber"]=num; [taken addObject:num];
        }
        previous=MIN(999999,MAX(0,num.integerValue));
    }
}
static NSIndexSet *revisedPages(NSArray *pages,NSArray *previous) {
    NSMutableIndexSet *changed=[NSMutableIndexSet indexSet];
    for (NSUInteger i=0;i<pages.count;i++) if (i>=previous.count || ![pages[i] isEqual:previous[i]]) [changed addIndex:i];
    return changed;
}
static NSColor *roundColor(NSString *name) {
    return @{@"blue":BLRGB(0xDCECFB),@"pink":BLRGB(0xFCE1E8),@"yellow":BLRGB(0xFFF2C7),
        @"green":BLRGB(0xDBF0E3),@"gold":BLRGB(0xFFE0A0),@"white":NSColor.whiteColor}[name.lowercaseString] ?: NSColor.whiteColor;
}
static NSData *scriptPDF(NSArray *pages,NSIndexSet *selected,NSString *color,NSString *name) {
    if (!selected.count || selected.lastIndex>=pages.count) return nil;
    NSMutableData *data=[NSMutableData data]; CGRect page=CGRectMake(0,0,612,792);
    CGDataConsumerRef consumer=CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data);
    CGContextRef context=CGPDFContextCreate(consumer,&page,NULL); CGDataConsumerRelease(consumer);
    if (!context) return nil;
    [NSGraphicsContext saveGraphicsState]; NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
    NSDictionary *attrs=@{NSFontAttributeName:[NSFont fontWithName:@"Courier" size:11.5] ?: bookFont(),NSForegroundColorAttributeName:NSColor.blackColor};
    [selected enumerateIndexesUsingBlock:^(NSUInteger idx,BOOL *stop){
        (void)stop; CGPDFContextBeginPage(context,NULL);
        [roundColor(color) setFill]; NSRectFill(page);
        [[NSString stringWithFormat:@"%@   ·   %lu",name,idx+1] drawAtPoint:NSMakePoint(72,746) withAttributes:attrs];
        CGFloat y=716;
        for (NSString *s in [pages[idx] componentsSeparatedByString:@"\n"]) { [s drawAtPoint:NSMakePoint(72,y) withAttributes:attrs]; y-=12; }
        CGPDFContextEndPage(context);
    }];
    [NSGraphicsContext restoreGraphicsState]; CGPDFContextClose(context); CGContextRelease(context); return data;
}
static double dialogueSeconds(NSString *speech,double wpm,double pause) {
    NSArray *lines=[speech componentsSeparatedByString:@"[pause]"];
    return BLTextCount([lines componentsJoinedByString:@" "],0)*60.0/(wpm>=20 && wpm<=500 ? wpm : 145)+
        (lines.count-1)*(pause>=0 && pause<=60 ? pause : 1);
}
- (void)addProduction:(NSMenu *)menu {
    [self addWritingGroup:@"Script Production" menu:menu prefix:@"film:" rows:@[
        @[@"dual",@"Insert Dual Dialogue…",@"scene"],@[@"convention",@"Page Conventions…",@"edit"],
        @[@"lock",@"Lock or Update Scene Numbers",@"edit"],@[@"pages",@"Preview Script Pages…"],
        @[@"breakdown",@"Production Breakdown…"],@[@"cues",@"Stage, Lighting & Sound Cues…"],@[],
        @[@"pace",@"Voices & Speaking Pace…",@"edit"],@[@"read",@"Table Read…"],@[@"stop",@"Stop Reading"],
        @[@"timing",@"Dialogue Timing…"],@[],@[@"revision",@"Start Revision Round…",@"edit"],@[@"changes",@"Review Revision Pages…"]]];
}
- (void)saveBookData:(NSData *)data name:(NSString *)name type:(UTType *)type {
    if (!data.length) { BLMessage(self.window,@"No output",@"There’s no content available to export."); return; }
    NSSavePanel *panel=NSSavePanel.savePanel; panel.allowedContentTypes=@[type]; panel.nameFieldStringValue=name;
    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response!=NSModalResponseOK) return;
        BLWriteBookData(self.window,data,panel.URL);
    }];
}
- (void)scriptPreview:(NSArray *)pages indexes:(NSIndexSet *)selection color:(NSString *)color name:(NSString *)name {
    if (!selection.count) { BLMessage(self.window,@"No pages to show",@"No current script pages match this selection."); return; }
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    [selection enumerateIndexesUsingBlock:^(NSUInteger idx,BOOL *stop) {
        (void)stop;
        BLReportLine(out,[NSString stringWithFormat:@"%@    ·    Page %lu",name,idx+1],nil,nil);
        NSString *body=[pages[idx] stringByAppendingString:@"\n\n"];
        [out appendAttributedString:[[NSAttributedString alloc] initWithString:body attributes:@{NSFontAttributeName:[NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular],NSBackgroundColorAttributeName:roundColor(color),NSForegroundColorAttributeName:ink()}]];
    }];
    BLProjectReport(self.window,@"Production pages",@"Page numbers refer to the full script. Each draft section begins a production scene.",@[out],@"Export PDF…",nil,^(id action) {
        if ([action isEqual:@"accept"]) {
            NSArray *sections=self.sections; if (!sections.count) return;
            [self reviewBookConversion:@"script-pdf" sections:sections proceed:^{
                [self saveBookData:scriptPDF(pages,selection,color,name) name:[name stringByAppendingPathExtension:@"pdf"] type:UTTypePDF];
            }];
        }
    });
}
- (NSAttributedString *)scriptReport:(NSArray *)blocks mode:(NSString *)mode options:(NSDictionary *)options links:(NSMutableDictionary *)links {
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    NSMutableDictionary *groups=[NSMutableDictionary dictionary];
    double total=0;
    for (NSDictionary *block in blocks) {
        NSString *kind=block[@"kind"],*text=block[@"text"],*role=block[@"role"],*uid=block[@"id"];
        BLPart *p=[self.binder section:uid]; NSString *number=p.data[@"productionNumber"];
        NSString *scene=number.length ? [NSString stringWithFormat:@"%@  ·  %@",number,p.title] : p.title;
        NSString *token=@(links.count).stringValue; links[token]=block;
        if ([mode isEqual:@"cues"]) {
            if ([@[@"Stage",@"Sound",@"Lighting",@"Effects"] containsObject:kind])
                BLReportLine(out,[NSString stringWithFormat:@"%@   ·   %@",kind,scene],text,token);
        } else if ([mode isEqual:@"breakdown"]) {
            NSMutableArray *keys=[NSMutableArray array];
            if ([kind isEqual:@"Heading"]) {
                NSString *slug=[[text stringByReplacingOccurrencesOfString:@"–" withString:@"-"] stringByReplacingOccurrencesOfString:@"—" withString:@"-"];
                NSArray *parts=storyList(slug,@" - ");
                if (parts.count) [keys addObject:[@"Location   ·   " stringByAppendingString:parts.firstObject]];
                if (parts.count>1) [keys addObject:[@"Time   ·   " stringByAppendingString:parts.lastObject]];
            }
            if (role.length) [keys addObject:[@"Cast   ·   " stringByAppendingString:role]];
            if ([@[@"Props",@"Effects",@"Sound",@"Lighting"] containsObject:kind]) [keys addObject:[NSString stringWithFormat:@"%@   ·   %@",kind,text]];
            for (NSString *key in keys) {
                if (!groups[key]) groups[key]=[NSMutableDictionary dictionary];
                groups[key][scene]=token;
            }
        } else if (role.length) {
            NSDictionary *actor=[options[role] isKindOfClass:NSDictionary.class] ? options[role] : @{};
            double seconds=dialogueSeconds(text,[actor[@"wpm"] doubleValue],actor[@"pause"] ? [actor[@"pause"] doubleValue] : 1);
            total+=seconds;
            BLReportLine(out,[NSString stringWithFormat:@"%@   ·   %@    %.1f s",role,scene,seconds],text,token);
        }
    }
    for (NSString *group in [groups.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
        BLReportLine(out,group,nil,nil);
        for (NSString *p in [groups[group] allKeys]) BLReportLine(out,[@"    " stringByAppendingString:p],nil,groups[group][p]);
    }
    if (total) BLReportLine(out,[NSString stringWithFormat:@"Total spoken time    %ld min %.1f s",(long)(total/60),fmod(total,60)],@"Overlapping dialogue is timed independently.",nil);
    return out;
}


static NSDictionary *productionCast(NSArray *blocks,NSString *raw) {
    NSDictionary *saved=bookReadJSON(raw,NSDictionary.class);
    NSMutableDictionary *cast=[NSMutableDictionary dictionary];
    NSArray<AVSpeechSynthesisVoice *> *voices=[AVSpeechSynthesisVoice.speechVoices sortedArrayUsingComparator:^NSComparisonResult(AVSpeechSynthesisVoice *a,AVSpeechSynthesisVoice *b){
        NSString *language=NSLocale.preferredLanguages.firstObject ?: @"en-US";
        BOOL left=[a.language hasPrefix:[language componentsSeparatedByString:@"-"].firstObject];
        BOOL right=[b.language hasPrefix:[language componentsSeparatedByString:@"-"].firstObject];
        return left==right ? [a.name localizedStandardCompare:b.name] : left ? NSOrderedAscending : NSOrderedDescending;
    }];
    NSMutableSet *used=[NSMutableSet set];
    for (NSDictionary *block in blocks) {
        NSString *role=block[@"role"];
        if (!role.length || cast[role]) continue;
        NSDictionary *person=[saved[role] isKindOfClass:NSDictionary.class] ? saved[role] : @{};
        NSString *identifier=[person[@"voice"] isKindOfClass:NSString.class] ? person[@"voice"] : @"";
        AVSpeechSynthesisVoice *voice=identifier.length ? [AVSpeechSynthesisVoice voiceWithIdentifier:identifier] : nil;
        if (!voice || [used containsObject:voice.identifier]) {
            voice=nil;
            for (AVSpeechSynthesisVoice *item in voices) if (![used containsObject:item.identifier]) { voice=item; break; }
        }
        if (voice) [used addObject:voice.identifier];
        NSString *w=[person[@"wpm"] isKindOfClass:NSString.class] ? person[@"wpm"] : @"145";
        NSString *p=[person[@"pause"] isKindOfClass:NSString.class] ? person[@"pause"] : @"1";
        cast[role]=@{@"voice":voice.identifier ?: @"",@"name":voice.name ?: @"System default",@"wpm":w,@"pause":p};
    }
    return cast;
}
- (void)editCast:(NSDictionary *)cast {
    NSMutableArray *rows=[NSMutableArray array],*names=[NSMutableArray array];
    NSArray *voices=AVSpeechSynthesisVoice.speechVoices;
    for (AVSpeechSynthesisVoice *voice in voices) [names addObject:[NSString stringWithFormat:@"%@    ·    %@",voice.name,voice.language]];
    NSArray *roles=[cast.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)];
    for (NSString *role in roles) [rows addObject:@[role,[NSString stringWithFormat:@"%@    ·    %@ words/min",cast[role][@"name"],cast[role][@"wpm"]]]];
    if (!rows.count || !voices.count) { BLMessage(self.window,@"No cast available",@"Use an uppercase speaker on its own line followed by dialogue, and install a macOS voice."); return; }
    BLReviewRows(self.window,@"Cast and timing",@"Choose a role to edit.",rows,@"Edit",NO,^(NSIndexSet *selected){
        if (!selected.count) return;
        NSString *role=roles[selected.firstIndex];
        NSMutableArray *choices=[NSMutableArray array]; NSUInteger i=0;
        for (NSString *name in names) { [choices addObject:@[name,[(AVSpeechSynthesisVoice *)voices[i++] identifier]]]; }
        BLReviewRows(self.window,role,@"Choose an installed voice.",choices,@"Continue",NO,^(NSIndexSet *idx){
            if (!idx.count) return;
            AVSpeechSynthesisVoice *voice=voices[idx.firstIndex];
            BLProjectForm(self.window,role,storyFields(cast[role],@[@[@"wpm",@"Measured words per minute"],@[@"pause",@"Seconds for each [pause] mark"]]),@"Save",^(NSDictionary *values){
                NSInteger w=0; double pause=0; NSScanner *scan=[NSScanner scannerWithString:values[@"pause"]];
                if (!plannerInteger(values[@"wpm"],20,500,&w) || ![scan scanDouble:&pause] || !scan.isAtEnd || !isfinite(pause) || pause<0 || pause>60) {
                    BLMessage(self.window,@"Check speaking pace",@"Use 20–500 words per minute and 0–60 seconds per pause."); return;
                }
                NSMutableDictionary *updated=cast.mutableCopy;
                for (NSString *other in roles) if (![other isEqual:role] && [cast[other][@"voice"] isEqual:voice.identifier]) {
                    NSMutableDictionary *swap=[cast[other] mutableCopy]; swap[@"voice"]=cast[role][@"voice"]; updated[other]=swap;
                }
                updated[role]=@{@"wpm":values[@"wpm"],@"pause":values[@"pause"],@"voice":voice.identifier};
                self.binder.options[@"productionCast"]=bookJSON(updated); [self notice];
            });
        });
    });
}
- (void)startTableRead:(NSArray *)blocks cast:(NSDictionary *)cast {
    [self.performers stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    self.performers=[AVSpeechSynthesizer new];
    for (NSDictionary *block in blocks) {
        NSDictionary *actor=cast[block[@"role"]]; if (!actor) continue;
        AVSpeechSynthesisVoice *voice=[AVSpeechSynthesisVoice voiceWithIdentifier:actor[@"voice"]];
        NSArray *segments=[block[@"text"] componentsSeparatedByString:@"[pause]"];
        for (NSUInteger idx=0;idx<segments.count;idx++) {
            NSString *line=trim(segments[idx]); if (!line.length) continue;
            AVSpeechUtterance *speech=[AVSpeechUtterance speechUtteranceWithString:line];
            speech.voice=voice; speech.rate=MAX(AVSpeechUtteranceMinimumSpeechRate,MIN(AVSpeechUtteranceMaximumSpeechRate,
                AVSpeechUtteranceDefaultSpeechRate*[actor[@"wpm"] doubleValue]/145));
            speech.postUtteranceDelay=idx+1<segments.count ? [actor[@"pause"] doubleValue] : .18;
            [self.performers speakUtterance:speech];
        }
    }
}
- (void)productionCommand:(NSString *)mode {
    if ([mode isEqual:@"stop"]) { [self.performers stopSpeakingAtBoundary:AVSpeechBoundaryImmediate]; self.performers=nil; return; }
    if (![self canNavigate]) return;
    NSMutableDictionary *opts=self.binder.options;
    if (self.readOnly && [@[@"dual",@"lock",@"pace",@"convention",@"revision"] containsObject:mode]) return;
    if ([mode isEqual:@"dual"]) {
        if (!self.activeWriting || !self.text.editable) return;
        BLProjectForm(self.window,@"Dual dialogue",storyFields(@{},@[@[@"a",@"Left speaker"],@[@"lineA",@"Left dialogue"],@[@"b",@"Right speaker"],@[@"lineB",@"Right dialogue"]]),@"Insert",^(NSDictionary *v) {
            for (NSString *key in @[@"a",@"b",@"lineA",@"lineB"]) if (![v[key] length]) { BLMessage(self.window,@"Complete both parts",@"Enter two speakers and dialogue for each."); return; }
            NSString *source=[NSString stringWithFormat:@"\n\n%@\n%@\n\n%@ ^\n%@\n\n",[v[@"a"] uppercaseString],v[@"lineA"],[v[@"b"] uppercaseString],v[@"lineB"]];
            [self.text insertText:source replacementRange:self.text.selectedRange]; [self focusEditor];
        }); return;
    }
    if ([mode isEqual:@"convention"]) {
        BLProjectForm(self.window,@"Page conventions",@[@[@"tv",@"Television continuations instead of film",@([opts[@"tv"] boolValue])]],@"Save",^(NSDictionary *v){
            opts[@"tv"]=v[@"tv"]; [self notice];
        }); return;
    }
    NSArray *scenes=self.storyScenes;
    if ([mode isEqual:@"lock"]) {
        lockSceneNumbers(scenes); [self notice];
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        for (BLPart *p in scenes) BLReportLine(out,[NSString stringWithFormat:@"%@    %@",p.data[@"productionNumber"],p.title],nil,p.uid);
        BLProjectReport(self.window,@"Locked production scenes",@"Run again after inserting sections. Existing numbers remain fixed.",@[out],nil,nil,^(id uid){ [self goToPart:uid offset:0]; });
        return;
    }
    NSArray *blocks=scriptBlocks(scenes);
    if (!blocks.count) { BLMessage(self.window,@"No script yet",@"Add a screenplay to the draft first."); return; }
    if ([@[@"pages",@"revision",@"changes"] containsObject:mode]) {
        NSArray *pages=productionPages(blocks,[opts[@"tv"] boolValue]);
        if ([mode isEqual:@"pages"]) { [self scriptPreview:pages indexes:[NSIndexSet indexSetWithIndexesInRange:NSMakeRange(0,pages.count)] color:@"white" name:@"Script"]; return; }
        NSMutableDictionary *rounds=[bookReadJSON(opts[@"rounds"],NSDictionary.class) mutableCopy] ?: [NSMutableDictionary dictionary];
        if ([mode isEqual:@"revision"]) {
            BLProjectForm(self.window,@"Start revision round",@[@[@"name",@"Round name",[NSString stringWithFormat:@"Round %lu",rounds.count+1]],
                @[@"color",@"Blue, pink, yellow, green, gold or white",@"Blue"]],@"Capture Pages",^(NSDictionary *v) {
                NSString *color=[v[@"color"] lowercaseString],*name=v[@"name"];
                if (!name.length || rounds[name] || ![@[@"blue",@"pink",@"yellow",@"green",@"gold",@"white"] containsObject:color]) {
                    BLMessage(self.window,@"Check the revision round",@"Use an unused name and one of the listed colors."); return;
                }
                rounds[name]=@{@"color":color,@"pages":pages}; opts[@"rounds"]=bookJSON(rounds); [self notice];
            }); return;
        }
        NSMutableAttributedString *out=[NSMutableAttributedString new];
        for (NSString *name in [rounds.allKeys sortedArrayUsingSelector:@selector(localizedStandardCompare:)]) {
            if (![rounds[name] isKindOfClass:NSDictionary.class] || ![rounds[name][@"pages"] isKindOfClass:NSArray.class] ||
                ![rounds[name][@"color"] isKindOfClass:NSString.class]) continue;
            NSArray *base=rounds[name][@"pages"];
            BLReportLine(out,name,[NSString stringWithFormat:@"%@   ·   %lu current pages changed   ·   %lu previous pages   ·   %lu current pages",
                [rounds[name][@"color"] capitalizedString],revisedPages(pages,base).count,base.count,pages.count],name);
        }
        if (!out.length) { BLMessage(self.window,@"No revision rounds",@"Start a round before making edits."); return; }
        BLProjectReport(self.window,@"Revision rounds",@"Select a round to preview only current pages that differ.",@[out],nil,nil,^(id key){
            NSDictionary *round=rounds[key]; if (!round) return;
            [self scriptPreview:pages indexes:revisedPages(pages,round[@"pages"]) color:round[@"color"] name:key];
        }); return;
    }
    BOOL read=[mode isEqual:@"read"];
    NSDictionary *cast=read || [mode isEqual:@"pace"] || [mode isEqual:@"timing"] ? productionCast(blocks,opts[@"productionCast"]) : @{};
    if ([mode isEqual:@"pace"]) { [self editCast:cast]; return; }
    NSMutableDictionary *links=[NSMutableDictionary dictionary];
    NSMutableAttributedString *out=[NSMutableAttributedString new];
    if (read) for (NSString *role in [cast.allKeys sortedArrayUsingSelector:@selector(compare:)])
        BLReportLine(out,role,cast[role][@"name"],nil);
    [out appendAttributedString:[self scriptReport:blocks mode:mode options:cast links:links]];
    NSString *title=@{@"timing":@"Dialogue timing",@"read":@"Table read",@"cues":@"Cue sheet",@"breakdown":@"Production breakdown"}[mode];
    if (!out.length) BLReportLine(out,@"No matching lines",@"Use scene headings, uppercase speaker names, bracketed directions, LX, SFX, VFX or PROP cues.",nil);
    BLProjectReport(self.window,title,read ? @"Use Stop Reading in Script Production to end playback." : @"Select a line to open the script.",@[out],read && cast.count ? @"Read Aloud" : nil,nil,^(id token) {
        if (read && [token isEqual:@"accept"]) [self startTableRead:blocks cast:cast];
        else if (links[token]) [self goToPart:links[token][@"id"] offset:[links[token][@"offset"] unsignedIntegerValue]];
    });
}

