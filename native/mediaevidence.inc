// Decode through the same local-only resource loader as the preview.
// Individual windows own their loop. No media or transcript is uploaded.
BOOL BLMaterialLoop(NSView *view,double start,double end,BOOL play) {
    if (!BLMediaAvailable(view)) return NO;
    BLMaterialView *m=(BLMaterialView *)view;
    double length=CMTimeGetSeconds(m.player.currentItem.duration);
    if (play && (!isfinite(start) || !isfinite(end) || !isfinite(length) || start<0 || start>=end || end>length+.025)) return NO;
    if (m.loopToken) { [m.player removeTimeObserver:m.loopToken]; m.loopToken=nil; }
    if (!play) { [m.player pause]; return YES; }
    CMTime a=CMTimeMakeWithSeconds(start,600), b=CMTimeMakeWithSeconds(MIN(length-.001,end),600);
    m.loopStart=a;
    __weak BLMaterialView *weak=m;
    m.loopToken=[m.player addBoundaryTimeObserverForTimes:@[[NSValue valueWithCMTime:b]] queue:dispatch_get_main_queue() usingBlock:^{
        [weak.player seekToTime:a toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
    }];
    [m.player seekToTime:a toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero]; [m.player play]; return YES;
}
void BLAudioPeaks(NSView *view,void (^done)(NSArray<NSNumber *> *,double)) {
    if (!BLMediaAvailable(view)) { done(nil,0); return; }
    AVPlayerItem *item=[(BLMaterialView *)view player].currentItem;
    AVAsset *asset=item.asset; double length=CMTimeGetSeconds(item.duration);
    if (!isfinite(length) || length<=0) { done(nil,0); return; }
    [asset loadTracksWithMediaType:AVMediaTypeAudio completionHandler:^(NSArray<AVAssetTrack *> *tracks,NSError *error){
        (void)error;
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
            NSArray *result=nil;
            @try {
                AVAssetReader *reader=tracks.count ? [[AVAssetReader alloc] initWithAsset:asset error:NULL] : nil;
                AVAssetReaderTrackOutput *output=reader ? [[AVAssetReaderTrackOutput alloc] initWithTrack:tracks.firstObject outputSettings:@{
                    AVFormatIDKey:@(kAudioFormatLinearPCM),AVLinearPCMBitDepthKey:@16,AVLinearPCMIsFloatKey:@NO,
                    AVLinearPCMIsBigEndianKey:@NO,AVLinearPCMIsNonInterleaved:@NO}] : nil;
                if (reader && [reader canAddOutput:output]) {
                    [reader addOutput:output];
                    int peaks[512]={0}; NSUInteger count=0;
                    if ([reader startReading]) while (reader.status==AVAssetReaderStatusReading) @autoreleasepool {
                        CMSampleBufferRef buf=[output copyNextSampleBuffer]; if (!buf) break;
                        CMBlockBufferRef samples=CMSampleBufferGetDataBuffer(buf);
                        size_t bytes=samples ? CMBlockBufferGetDataLength(samples) : 0;
                        double offset=CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(buf));
                        double duration=CMTimeGetSeconds(CMSampleBufferGetDuration(buf));
                        if (!isfinite(duration)) duration=0;
                        if (isfinite(offset) && bytes && bytes<32*1024*1024) {
                            NSMutableData *raw=[NSMutableData dataWithLength:bytes];
                            if (!CMBlockBufferCopyDataBytes(samples,0,bytes,raw.mutableBytes)) {
                                const int16_t *values=raw.bytes;
                                for (size_t i=0;i<bytes/2;i++) {
                                    double pos=(offset+duration*(double)i/(bytes/2))/length;
                                    NSUInteger bin=(NSUInteger)MAX(0,MIN(511,pos*512));
                                    peaks[bin]=MAX(peaks[bin],abs(values[i]));
                                }
                                count+=bytes/2;
                            }
                        }
                        CFRelease(buf);
                    }
                    if (reader.status==AVAssetReaderStatusCompleted && count) {
                        NSMutableArray *p=[NSMutableArray array];
                        for (NSUInteger i=0;i<512;i++) [p addObject:@(peaks[i]/32768.0)];
                        result=p;
                    }
                }
            } @catch (NSException *e) { (void)e; }
            dispatch_async(dispatch_get_main_queue(),^{ done(result,length); });
        });
    }];
}
BLPart *BLScanCopy(BLPart *source,NSString *order) {
    if (![source.data[@"extension"] isEqual:@"pdf"]) return nil;
    PDFDocument *original=[[PDFDocument alloc] initWithData:[[NSData alloc] initWithBase64EncodedString:source.data[@"asset"] options:0]];
    if (original.isLocked || !original.allowsCopying || !original.pageCount) return nil;
    PDFDocument *working=[PDFDocument new]; NSMutableIndexSet *seen=[NSMutableIndexSet indexSet];
    for (NSString *piece in [order componentsSeparatedByString:@","]) {
        NSScanner *s=[NSScanner scannerWithString:piece];
        NSInteger page=0,turn=0;
        if (![s scanInteger:&page] || page<1 || page>(NSInteger)original.pageCount || [seen containsIndex:page]) return nil;
        [seen addIndex:page];
        if (!s.atEnd && (![s scanInteger:&turn] || !s.atEnd || turn%90 || turn>360 || turn< -360)) return nil;
        PDFPage *copy=[[original pageAtIndex:page-1] copy]; copy.rotation=(copy.rotation+turn+360)%360;
        [working insertPage:copy atIndex:working.pageCount];
    }
    NSData *bytes=working.dataRepresentation;
    if (!bytes.length || !working.pageCount || [[PDFDocument alloc] initWithData:bytes].pageCount!=working.pageCount) return nil;
    BLPart *part=source.copySection;
    part.data[@"asset"]=[bytes base64EncodedStringWithOptions:0]; part.data[@"body"]=working.string ?: @"";
    part.data[@"title"]=[source.title stringByAppendingString:@" · Working copy"];
    [part.data removeObjectsForKeys:@[@"ocr",@"scrivID",@"scrivBaseline",@"scrivOpaque",@"position",@"evidence"]];
    part.data[@"originalScan"]=source.uid;
    return part;
}

