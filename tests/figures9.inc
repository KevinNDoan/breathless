@interface BLArtboard : NSView
@property (nonatomic,strong) NSMutableArray<NSMutableDictionary *> *nodes;
- (void)moveTo:(NSPoint)point;
- (NSData *)vectorPDF;
- (NSString *)payload;
@end
@interface BLWritingView (FigureChecks)
- (BOOL)insertImageFile:(NSURL *)url;
- (NSArray *)placedFigures;
- (NSArray *)imageGroups;
- (void)consolidateFigures:(NSArray *)groups;
- (BOOL)saveOriginals:(NSArray *)figures folder:(NSURL *)folder error:(NSError **)error;
- (BOOL)linkFile:(NSURL *)url update:(BOOL)update;
- (NSData *)filteredImage:(NSData *)src angle:(double)angle white:(double)white gray:(BOOL)gray warnings:(NSMutableArray *)warnings;
- (BLArtboard *)artboard:(NSString *)kind calibration:(CGFloat)calibration length:(CGFloat)length unit:(NSString *)unit;
- (void)saveDrawing:(NSData *)pdf state:(NSString *)state replace:(BOOL)replace;
- (void)editPicture:(NSInteger)degrees crop:(NSString *)edges;
@end
@interface BLFormatBar (PanelChecks)
- (BOOL)makePanels:(NSString *)caption range:(NSRange)selection;
@end
static void checkFigureTools(BLWritingView *view,BLFormatBar *bar) {
    [view loadBody:@"" archive:@""];
    NSFileManager *fm=NSFileManager.defaultManager;
    NSURL *folder=[fm.temporaryDirectory URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
    check([fm createDirectoryAtURL:folder withIntermediateDirectories:NO attributes:nil error:NULL],@"Fresh image fixture directory");
    NSURL *src=[folder URLByAppendingPathComponent:@"Map.png"];
    NSImage *image=[[NSImage alloc] initWithSize:NSMakeSize(240,180)];
    [image lockFocus];
    [BLRGB(0xFF0000) setFill]; NSRectFill(NSMakeRect(0,0,120,140));
    [BLRGB(0x004A00) setFill]; NSRectFill(NSMakeRect(120,0,120,140));
    [image unlockFocus];
    NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithCGImage:[image CGImageForProposedRect:NULL context:nil hints:nil]];
    NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    check([png writeToURL:src atomically:YES],@"Create transparent PNG");
    check([view insertImageFile:src] && [view linkFile:src update:NO],@"Embed and link local pictures");
    NSArray *placed=view.placedFigures;
    check(placed.count==2 && [placed[0][@"name"] isEqual:@"Map.png"] && [placed[1][@"link"] isEqual:src.path],@"Contact sheet retains file and link");
    check([placed[0][@"profile"] length] && [placed[0][@"page"] integerValue]==1 && [placed[0][@"width"] doubleValue]>0,@"Contact sheet dimensions and profile");
    [view selectImageAtIndex:0]; [view setImageWidth:400];
    [view setPublicationValue:@"240" key:@"resolution"];
    check([view.placedFigures[0][@"low"] boolValue],@"Low resolution at larger printed size");
    [view setImageWidth:48];
    check(![view.placedFigures[0][@"low"] boolValue],@"Resolution recovers after shrinking image");
    [view editPicture:0 crop:@"0,25,0,0"];
    [view selectImageAtIndex:1]; [view editPicture:0 crop:@"0,0,50,0"];
    NSArray *groups=view.imageGroups;
    check(groups.count==1 && [groups[0] count]==2,@"Detect identical sources across two different crops");
    [view consolidateFigures:groups];
    NSString *saved=[view encodedDocument:NULL];
    NSFileWrapper *package=[[NSFileWrapper alloc] initWithSerializedRepresentation:[[NSData alloc] initWithBase64EncodedString:saved options:0]];
    NSInteger masters=0;
    for (NSString *filename in package.fileWrappers) if ([filename hasPrefix:@"breathless-master-"]) masters++;
    check(masters==1,@"One original for two independent crops");
    check([view loadBody:view.string.copy archive:saved],@"Reopen shared source archive");
    placed=view.placedFigures;
    check(placed.count==2 && [placed[0][@"source"] isEqual:png] && [placed[1][@"source"] isEqual:png] &&
        ![placed[0][@"render"] isEqual:placed[1][@"render"]],@"Independent crops and byte-perfect shared master survive archive");
    NSURL *destination=[folder URLByAppendingPathComponent:@"Originals" isDirectory:YES];
    check([view saveOriginals:placed folder:destination error:NULL],@"Extract image originals");
    NSData *manifest=[NSData dataWithContentsOfURL:[destination URLByAppendingPathComponent:@"manifest.json"]];
    NSArray *records=[NSJSONSerialization JSONObjectWithData:manifest options:0 error:NULL];
    check(records.count==2 && [records[1][@"index"] integerValue]==1 && [[NSData dataWithContentsOfURL:[destination URLByAppendingPathComponent:records[0][@"file"]]] isEqual:png],@"Manifest maps exact original to location");
    check(![view saveOriginals:placed folder:destination error:NULL],@"Refuse to overwrite extracted originals");
    [view selectImageAtIndex:1]; check([view linkFile:src update:YES],@"Refresh linked image from local source");
    NSMutableArray *warnings=[NSMutableArray array];
    NSData *gray=[view filteredImage:png angle:0 white:1 gray:YES warnings:warnings];
    check(gray.length && warnings.count>0,@"Detect different hues with the same grayscale value");
    NSData *clean=[view filteredImage:png angle:2.5 white:.88 gray:NO warnings:nil];
    check(clean.length && ![clean isEqual:png] && ![view filteredImage:png angle:90 white:.1 gray:NO warnings:nil],@"Deskew and whiten safely");
    BLArtboard *board=[view artboard:@"notes" calibration:0 length:0 unit:nil];
    board.nodes[0][@"label"]=@"Viewpoint";
    [board moveTo:NSMakePoint(170,90)];
    NSData *pdf=board.vectorPDF;
    PDFDocument *proof=[[PDFDocument alloc] initWithData:pdf];
    check([proof.string containsString:@"Viewpoint"],@"Callout legend rendered as vector text");
    [view saveDrawing:pdf state:board.payload replace:YES];
    [view selectImageAtIndex:1];
    BLArtboard *reopened=[view artboard:@"notes" calibration:0 length:0 unit:nil];
    check([reopened.nodes.firstObject[@"label"] isEqual:@"Viewpoint"],@"Callout remains editable");
    BLArtboard *scale=[view artboard:@"scale" calibration:100 length:25 unit:@"km"];
    proof=[[PDFDocument alloc] initWithData:scale.vectorPDF];
    check([proof.string containsString:@"25 km"],@"Calibrated scale bar label");
    check([bar makePanels:@"Region" range:NSMakeRange(0,2)] && [view.string containsString:@"(a)"] && [view.string containsString:@"(b)"] && [view.string containsString:@"Region"],@"Figure panels with letters and shared caption");
    [view loadBody:@"" archive:@""];
    BLArtboard *flow=[view artboard:@"diagram" calibration:0 length:0 unit:nil];
    [flow moveTo:NSMakePoint(225,138)]; flow.nodes[0][@"label"]=@"Intake";
    [view saveDrawing:flow.vectorPDF state:flow.payload replace:NO];
    saved=[view encodedDocument:NULL]; [view loadBody:view.string.copy archive:saved]; [view selectImageAtIndex:0];
    BLArtboard *again=[view artboard:@"diagram" calibration:0 length:0 unit:nil];
    check(again.nodes.count==3 && [again.nodes[0][@"label"] isEqual:@"Intake"] && fabs([flow.nodes[0][@"x"] doubleValue]-[again.nodes[0][@"x"] doubleValue])<.01,@"Vector labels and positions survive archive");
    check([fm removeItemAtURL:folder error:NULL],@"Remove temporary fixture files");
}
