#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef void (^RCXReply)(int status, id _Nullable value);

@protocol RCXModule <NSObject>
- (nullable dispatch_block_t)invoke:(NSString *)method args:(NSArray *)args reply:(RCXReply)reply;
@end

NS_ASSUME_NONNULL_END
