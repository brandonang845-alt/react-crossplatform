#import "RCXModule.h"

NS_ASSUME_NONNULL_BEGIN

@interface RCXPromise<T> : NSObject
- (instancetype)initWithReply:(RCXReply)reply encode:(id (^)(id))encode;
- (void)resolve:(nullable T)value;
- (void)reject:(NSString *)message;
@end

@interface RCXEmitter<T> : NSObject
- (instancetype)initWithReply:(RCXReply)reply encode:(id (^)(id))encode;
- (void)emit:(nullable T)value;
@end

id _Nullable RCXAt(NSArray *args, NSUInteger index);
BOOL RCXIsNull(id _Nullable value);
double RCXNumber(id _Nullable value);
BOOL RCXBool(id _Nullable value);
NSString *RCXString(id _Nullable value);
NSArray *RCXArray(id _Nullable value);
NSDictionary *RCXDictionary(id _Nullable value);
NSArray *RCXMap(NSArray *items, id (^transform)(id));

NS_ASSUME_NONNULL_END
