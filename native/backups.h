#import <Foundation/Foundation.h>

NSURL *BLBackupDirectory(void);
BOOL BLBackupProject(NSString *title, NSString *projectID, NSString *serialized, NSError **error);
