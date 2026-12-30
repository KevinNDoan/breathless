// Store time as integer milliseconds. Preserve cue identifiers and settings
// when editing text. A voice span is never evaluated as HTML.
static NSInteger cueMilliseconds(NSString *input) {
    if (![input isKindOfClass:NSString.class] || [input rangeOfString:@"^(?:[0-9]{2,6}:)?[0-5][0-9]:[0-5][0-9]\\.[0-9]{3}$" options:NSRegularExpressionSearch].location==NSNotFound) return -1;
    NSArray *fields=[input componentsSeparatedByString:@":"];
    NSArray *second=[fields.lastObject componentsSeparatedByString:@"."];
    return ((fields.count==3 ? [fields[0] integerValue] : 0)*3600+[fields[fields.count-2] integerValue]*60+[second[0] integerValue])*1000+[second[1] integerValue];
}
static NSString *cueStamp(NSInteger n) {
    return [NSString stringWithFormat:@"%02ld:%02ld:%02ld.%03ld",n/3600000,n/60000%60,n/1000%60,n%1000];
}
static NSArray *transcriptCues(NSString *source) {
    if (!source.length) return nil;
    source=[[source stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"] stringByReplacingOccurrencesOfString:@"\r" withString:@"\n"];
    if ([source hasPrefix:@"\uFEFF"]) source=[source substringFromIndex:1];
    if (![source hasPrefix:@"WEBVTT"]) return nil;
    NSArray *blocks=[source componentsSeparatedByString:@"\n\n"];
    NSMutableArray *result=[NSMutableArray array];
    NSInteger previous=-1;
    for (NSUInteger n=1;n<blocks.count;n++) {
        NSString *block=trim(blocks[n]);
        if (!block.length || [block hasPrefix:@"NOTE"] || [block hasPrefix:@"STYLE\n"] || [block hasPrefix:@"REGION\n"]) continue;
        NSArray *lines=[block componentsSeparatedByString:@"\n"];
        NSUInteger i=[lines.firstObject containsString:@"-->"] ? 0 : 1;
        if (lines.count<i+2) return nil;
        NSArray *times=storyList(lines[i],@"-->");
        if (times.count!=2) return nil;
        NSString *right=times[1]; NSRange space=[right rangeOfCharacterFromSet:NSCharacterSet.whitespaceCharacterSet];
        NSString *end=space.length ? [right substringToIndex:space.location] : right;
        NSInteger a=cueMilliseconds(times[0]),b=cueMilliseconds(end);
        if (a<0 || a<previous || b<=a) return nil;
        previous=a;
        NSString *text=[[lines subarrayWithRange:NSMakeRange(i+1,lines.count-i-1)] componentsJoinedByString:@"\n"];
        NSString *speaker=@"";
        if ([text hasPrefix:@"<v "] && [text containsString:@">"]) {
            NSUInteger p=[text rangeOfString:@">"].location;
            speaker=[text substringWithRange:NSMakeRange(3,p-3)]; text=[text substringFromIndex:p+1];
            if ([text hasSuffix:@"</v>"]) text=[text substringToIndex:text.length-4];
        }
        [result addObject:@{@"start":times[0],@"end":end,@"settings":space.length ? [right substringFromIndex:space.location] : @"",
            @"speaker":speaker,@"text":text,@"id":i ? lines[0] : @"",@"topic":@""}];
    }
    return result.count ? result : nil;
}
static NSArray *storedCues(BLPart *source) {
    NSArray *raw=bookReadJSON(source.data[@"transcript"],NSArray.class);
    for (id v in raw) {
        if (![v isKindOfClass:NSDictionary.class]) return nil;
        for (NSString *key in @[@"start",@"end",@"text",@"speaker",@"topic",@"settings",@"id"]) if (![v[key] isKindOfClass:NSString.class]) return nil;
        if (cueMilliseconds(v[@"start"])<0 || cueMilliseconds(v[@"end"])<=cueMilliseconds(v[@"start"])) return nil;
    }
    return raw;
}
static NSString *transcriptExport(NSArray *cues,BOOL quotes) {
    NSMutableString *out=[NSMutableString stringWithString:quotes ? @"" : @"WEBVTT\n\n"];
    for (NSDictionary *c in cues) {
        if (quotes) [out appendFormat:@"%@    %@ – %@    %@\n“%@”\n\n",c[@"speaker"],c[@"start"],c[@"end"],c[@"topic"],c[@"text"]];
        else {
            if ([c[@"id"] length]) [out appendFormat:@"%@\n",c[@"id"]];
            [out appendFormat:@"%@ --> %@%@\n",c[@"start"],c[@"end"],c[@"settings"]];
            if ([c[@"speaker"] length]) [out appendFormat:@"<v %@>%@</v>\n\n",c[@"speaker"],c[@"text"]];
            else [out appendFormat:@"%@\n\n",c[@"text"]];
        }
    }
    return out;
}
- (void)editInterviewCue:(BLPart *)p cues:(NSArray *)old index:(NSUInteger)index {
    if (self.readOnly) return;
    NSInteger start=MAX(0,MAX(cueMilliseconds([old.lastObject objectForKey:@"end"]),(NSInteger)(BLMaterialPosition(self.mediaSource.preview)*1000)));
    NSDictionary *current=index<old.count ? old[index] : @{@"start":cueStamp(start),@"end":cueStamp(start+2000),@"id":@"",@"settings":@""};
    BLProjectForm(self.window,@"Interview passage",storyFields(current,@[
        @[@"speaker",@"Speaker"],@[@"topic",@"Topics, separated by commas"],@[@"text",@"Passage"],
        @[@"start",@"Start    hours:minutes:seconds.milliseconds"],@[@"end",@"End    hours:minutes:seconds.milliseconds"],
        @[@"remove",@"Remove passage",@YES]]),@"Save",^(NSDictionary *v){
        NSMutableArray *next=old.mutableCopy ?: [NSMutableArray array];
        if (index<next.count) [next removeObjectAtIndex:index];
        if (![v[@"remove"] boolValue]) {
            if (cueMilliseconds(v[@"start"])<0 || cueMilliseconds(v[@"end"])<=cueMilliseconds(v[@"start"]) || ![v[@"text"] length] ||
                [v[@"text"] containsString:@"-->"] || [v[@"speaker"] rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@"<>\n"]].length) {
                BLMessage(self.window,@"Check the passage",@"Enter the text and a valid interval, for example 00:01:02.500 to 00:01:04.000."); return;
            }
            NSMutableDictionary *row=current.mutableCopy; [row addEntriesFromDictionary:v]; [row removeObjectForKey:@"remove"];
            [next addObject:row]; [next sortUsingComparator:^NSComparisonResult(NSDictionary *a,NSDictionary *b) {
                return [@(cueMilliseconds(a[@"start"])) compare:@(cueMilliseconds(b[@"start"]))];
            }];
        }
        if (next.count && !transcriptCues(transcriptExport(next,NO))) { BLMessage(self.window,@"Invalid WebVTT cue",@"Check for blank lines inside the passage."); return; }
        p.data[@"transcript"]=bookJSON(next); [self notice];
    });
}
- (void)waveform:(BLReference *)ref {
    if (!ref) { BLMessage(self.window,@"Open a recording",@"Select an audio or video file or pin it in the split view."); return; }
    BLBinder *book=self.binder; NSArray *cues=storedCues(ref.part);
    BLAudioPeaks(ref.preview,^(NSArray *peaks,double seconds){
        if (self.binder!=book || !self.window || !ref.preview.window) return;
        if (!peaks.count) { BLMessage(self.window,@"Waveform unavailable",@"Wait for the recording to load, then try again."); return; }
        NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(512,112)]; [image lockFocus];
        [BLAccent() setFill];
        for (NSUInteger i=0;i<peaks.count;i++) {
            double height=MAX(.6,54*[peaks[i] doubleValue]); NSRectFill(NSMakeRect(i,56-height,.85,height*2));
        }
        [image unlockFocus]; NSTextAttachment *a=[NSTextAttachment new]; a.image=image;
        NSMutableAttributedString *out=[[NSAttributedString attributedStringWithAttachment:a] mutableCopy];
        BLReportLine(out,[NSString stringWithFormat:@"0:00                                              %@",cueStamp(seconds*1000)],nil,nil);
        for (NSUInteger i=0;i<cues.count;i++) {
            NSDictionary *c=cues[i];
            BLReportLine(out,[NSString stringWithFormat:@"%@ – %@    %@",c[@"start"],c[@"end"],c[@"speaker"]],c[@"text"],@(i).stringValue);
        }
        BLProjectReport(self.window,@"Recording loop",@"Choose a transcript sentence or set precise times.",@[out],@"Set Times…",@"Stop Loop",^(id key){
            if ([key isEqual:@"alternate"]) { BLMaterialLoop(ref.preview,0,0,NO); return; }
            NSDictionary *cue=[key isEqual:@"accept"] ? nil : cues[[key integerValue]];
            double current=BLMaterialPosition(ref.preview);
            BLProjectForm(self.window,@"Loop selection",@[@[@"start",@"Start",cue[@"start"] ?: cueStamp(current*1000)],
                @[@"end",@"End",cue[@"end"] ?: cueStamp(MIN(current+4,seconds)*1000)]],@"Play Loop",^(NSDictionary *v){
                if (!BLMaterialLoop(ref.preview,cueMilliseconds(v[@"start"])/1000.0,cueMilliseconds(v[@"end"])/1000.0,YES))
                    BLMessage(self.window,@"Check loop times",@"The loop must fit inside the recording. Use 00:00:00.000 format.");
            });
        });
    });
}
- (void)reviewTranscript:(NSArray *)cues source:(BLPart *)part quotes:(BOOL)quotes {
    NSString *body=transcriptExport(cues,quotes);
    NSString *name=quotes ? [part.title stringByAppendingString:@" quotations.txt"] : [part.title stringByAppendingPathExtension:@"vtt"];
    NSMutableAttributedString *preview=[NSMutableAttributedString new];
    BLReportLine(preview,part.title,quotes ?
        @"Plain text includes selected speakers, topics, times and quotations. Cue identifiers, settings and media are excluded." :
        @"WebVTT includes cue identifiers, settings, speakers and times. Topic tags and media are excluded.",@"source");
    [preview appendAttributedString:[[NSAttributedString alloc] initWithString:body attributes:@{
        NSFontAttributeName:[NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular],NSForegroundColorAttributeName:ink()}]];
    NSArray *restricted=[part.data[@"confidential"] boolValue] ? @[part.title] : @[];
    BLConfirmSourceExport(self.window,@[@{@"restricted":restricted}],^{
        BLProjectReport(self.window,@"Transcript proof",@"Check the exact text before saving. Select the source title to return to the interview.",@[preview],@"Save…",nil,^(id action){
            if ([action isEqual:@"source"]) { [self goToPart:part.uid offset:0]; BLSeekMaterial(self.asset,cueMilliseconds(cues.firstObject[@"start"])/1000.); }
            else if ([action isEqual:@"accept"]) [self saveBookData:[body dataUsingEncoding:NSUTF8StringEncoding] name:name
                type:quotes ? UTTypePlainText : ([UTType typeWithFilenameExtension:@"vtt"] ?: UTTypePlainText)];
        });
    });
}
- (void)interviewCommand:(NSString *)mode {
    if (![self canNavigate]) return;
    BLReference *ref=self.mediaSource;
    if ([mode isEqual:@"wave"]) { [self waveform:ref]; return; }
    if ([mode isEqual:@"stop"]) { BLMaterialLoop(ref.preview,0,0,NO); return; }
    BLPart *p=ref.part ?: self.part; NSArray *cues=storedCues(p);
    if ([mode isEqual:@"import"]) {
        if (self.readOnly) return;
        NSOpenPanel *panel=NSOpenPanel.openPanel; panel.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"vtt"]];
        [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse answer){
            if (answer!=NSModalResponseOK) return;
            NSArray *parsed=transcriptCues([NSString stringWithContentsOfURL:panel.URL encoding:NSUTF8StringEncoding error:NULL]);
            if (!parsed.count) { BLMessage(self.window,@"Couldn’t read WebVTT",@"Check cue order, time ranges and the WEBVTT header."); return; }
            void (^apply)(void)=^{ p.data[@"transcript"]=bookJSON(parsed); [self notice]; };
            if (cues.count) BLConfirmDeletion(self.window,@"Replace transcript?",@"This will replace all current passages and topic tags.",@"Replace",apply);
            else apply();
        }]; return;
    }
    if ([mode isEqual:@"new"]) { [self editInterviewCue:p cues:cues index:NSNotFound]; return; }
    if (!cues.count) { BLMessage(self.window,@"No transcript attached",@"Import WebVTT or add an interview passage first."); return; }
    if ([mode isEqual:@"export"]) {
        [self reviewTranscript:cues source:p quotes:NO]; return;
    }
    BOOL quotes=[mode isEqual:@"quotes"];
    NSMutableArray *rows=[NSMutableArray array];
    for (NSDictionary *c in cues) [rows addObject:@[[NSString stringWithFormat:@"%@   %@ – %@   %@",c[@"speaker"],c[@"start"],c[@"end"],c[@"topic"]],c[@"text"]]];
    BLReviewRows(self.window,p.title,quotes ? @"Choose passages to include with speakers, topics and times." : @"Choose a passage to edit or tag.",rows,quotes ? @"Export…" : @"Edit",quotes,^(NSIndexSet *indexes){
        if (!indexes.count) return;
        if (!quotes) [self editInterviewCue:p cues:cues index:indexes.firstIndex];
        else [self reviewTranscript:[cues objectsAtIndexes:indexes] source:p quotes:YES];
    });
}

