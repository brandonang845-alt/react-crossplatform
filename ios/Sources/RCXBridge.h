#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

NS_ASSUME_NONNULL_BEGIN

@protocol RCXViews
- (NSString *)invoke:(BOOL)background call:(int)call module:(NSString *)module method:(NSString *)method args:(NSString *)args;
- (void)releaseRef:(BOOL)background module:(NSString *)module refId:(NSString *)refId;
- (id _Nullable)callRef:(BOOL)background module:(NSString *)module refId:(NSString *)refId method:(NSString *)method args:(NSArray *)args;
- (void)create:(int)ident type:(NSString *)type;
- (void)update:(int)ident props:(NSString *)props;
- (void)insert:(int)parent child:(int)child index:(int)index;
- (void)remove:(int)ident;
- (void)frame:(int)ident rect:(CGRect)rect contentSize:(CGSize)contentSize;
- (CGSize)measure:(int)ident maxWidth:(CGFloat)maxWidth;
- (nullable NSString *)fetchStylesheet:(NSString *)url;
- (void)registerFont:(NSString *)family src:(NSString *)src weight:(NSString *)weight style:(NSString *)style;
@end

@interface RCXBridge : NSObject
- (instancetype)initWithViews:(id<RCXViews>)views;
- (void)start:(NSString *)main background:(NSString *)background size:(CGSize)size;
- (void)loadStylesheet:(NSString *)css;
- (void)setDarkMode:(BOOL)dark;
- (void)setViewportPrefs:(BOOL)reducedMotion canHover:(BOOL)canHover finePointer:(BOOL)finePointer fontScale:(float)fontScale;
- (void)setNodeState:(int)ident state:(uint8_t)state;
- (void)resize:(CGSize)size;
- (void)reply:(BOOL)background call:(int)call replies:(NSString *)replies;
- (void)event:(int)ident name:(NSString *)name json:(NSString *)json;
- (int)createBuffer:(NSUInteger)size;
- (nullable NSData *)bufferData:(int)ident;
- (nullable NSMutableData *)mutableBufferData:(int)ident;
- (void)retainBuffer:(int)ident;
- (void)releaseBuffer:(int)ident;
@end

NS_ASSUME_NONNULL_END
