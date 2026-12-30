#import <AppKit/AppKit.h>
#import "bridge.h"

@interface BLListEntry : NSObject
@property uint64_t entryID;
@property (nonatomic, copy) NSString *title;
@property (nonatomic, copy) NSString *preview;
@property BOOL favorite;
@property BLFileKind kind;
@property uint64_t modified, created;
@property (nonatomic,copy) NSString *day;
@property (nonatomic,copy) NSDictionary *organization;
@property uint64_t pin,bytes,words,opened,comments;
@property (nonatomic,copy) NSString *folder,*scope,*targetPath;
@property BOOL folderRow;
@end

@protocol BLBrowserActions <NSObject>
- (BOOL)send:(BLAction)action entry:(uint64_t)entry value:(NSString *)value;
- (void)showNewMenu:(NSButton *)sender;
- (void)importFiles:(id)sender;
- (void)importURL:(NSURL *)url;
- (void)fileAreaMenuAt:(NSPoint)point inView:(NSView *)view;
- (void)createEntry:(id)sender;
- (void)changeSection:(NSButton *)sender;
- (void)showFilters:(NSButton *)sender;
- (void)openEntry:(uint64_t)entry;
- (void)selectForActions:(uint64_t)entry;
- (void)starEntry:(uint64_t)entry;
- (void)menuForEntry:(uint64_t)entry at:(NSPoint)point inView:(NSView *)view;
- (void)clearFilters:(id)sender;
- (void)emptyTrash:(id)sender;
- (void)showLibraryTools:(NSButton *)sender;
- (void)undoTrash:(id)sender;
- (void)pickLibraryFolder:(NSButton *)sender;
- (void)newLibraryFolder:(id)sender;
- (void)openLibraryFolder:(NSString *)path;
- (void)libraryFolderMenu:(NSString *)path at:(NSPoint)point inView:(NSView *)view;
- (BOOL)moveLibraryItems:(NSArray *)keys toFolder:(NSString *)path;
- (BOOL)moveLibraryFolder:(NSString *)old toFolder:(NSString *)path;
- (void)clearLibraryFilter:(NSButton *)sender;
- (void)showLibraryPreview:(id)sender;
- (void)startEmptySection:(id)sender;
- (void)showExcludedMatches:(NSUInteger)mask;
@optional
- (BOOL)queueLibraryPreview:(NSString *)query completion:(void (^)(NSArray *))completion;
- (void)cancelLibraryPreview:(BOOL)discard;
@end

@interface BLBrowser : NSView
@property (nonatomic, readonly) NSTextField *search;
@property (nonatomic, readonly) NSTableView *table;
@property (nonatomic, weak) id<BLBrowserActions> target;
@property (nonatomic, strong) NSArray<BLListEntry *> *rows;
- (instancetype)initWithTarget:(id<BLBrowserActions>)target;
- (void)reloadSection:(BLSection)section filter:(NSString *)filter selected:(uint64_t)selected hasEntries:(BOOL)hasEntries;
- (void)openSelection;
- (BOOL)receivePreview:(NSArray<BLListEntry *> *)rows;
- (void)resetSearch;
@property (nonatomic) BOOL sidebarCollapsed;
@property (nonatomic,copy) NSString *folderPath,*folderNote,*special;
@property (nonatomic,copy) NSDictionary<NSNumber *,NSNumber *> *folderRanks;
@property (nonatomic,copy) NSArray<NSString *> *folderPaths;
@property (nonatomic) NSInteger density,infoColumn;
@property (nonatomic) NSUInteger removeFilters,infoMask;
@property (nonatomic,readonly) NSArray<NSNumber *> *selectedIDs;
@property (nonatomic,readonly) NSString *selectedFolderPath;
- (void)selectFolder:(NSString *)path;
@property (nonatomic,readonly) NSString *currentSearch;
- (void)submitSearch:(NSString *)text;
- (void)showEmptyHint:(NSString *)detail suggestion:(NSString *)suggestion;
- (void)presentUndo:(NSUInteger)count;
- (void)clearUndo;
- (void)restoreSelection:(NSArray<NSNumber *> *)keys origin:(NSPoint)origin;
- (void)replaceChips:(NSArray *)chips;
@end
