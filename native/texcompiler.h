#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// Bound to one successful build. Coordinates use PDF points from the top left.
@interface BLTeXMap : NSObject
- (void)locateFile:(NSString *)file line:(NSUInteger)line column:(NSUInteger)column
        completion:(void (^)(NSArray<NSDictionary *> *boxes))completion;
- (void)locatePage:(NSUInteger)page point:(NSPoint)point
        completion:(void (^)(NSString * _Nullable file, NSUInteger line, NSInteger column))completion;
@end

// Files are relative to the project root. Each compilation uses a fresh private
// workspace and returns a self-contained PDF. All callbacks run on the main queue.
@interface BLTeXCompiler : NSObject
@property (nonatomic, readonly, nullable) BLTeXMap *sourceMap;
@property (nonatomic, copy, nullable) NSDictionary *limits;
@property (nonatomic, readonly, nullable) NSDictionary *record;
@property (nonatomic, readonly, nullable) NSString *distribution;
+ (NSArray<NSString *> *)engines;
+ (BOOL)isValidProjectPath:(NSString *)path;
- (void)compileFiles:(NSDictionary<NSString *, NSData *> *)files
                main:(NSString *)main
              engine:(NSString *)engine
          completion:(void (^)(NSData * _Nullable pdf, NSString *log))completion;
- (void)cancel;
@end

NS_ASSUME_NONNULL_END
