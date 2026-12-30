#import "RCXSupport.h"

@implementation RCXPromise {
  RCXReply _reply;
  id (^_encode)(id);
}

- (instancetype)initWithReply:(RCXReply)reply encode:(id (^)(id))encode {
  if ((self = [super init])) {
    _reply = [reply copy];
    _encode = [encode copy];
  }
  return self;
}

- (void)resolve:(id)value {
  _reply(0, value == nil ? [NSNull null] : _encode(value));
}

- (void)reject:(NSString *)message {
  _reply(1, message);
}
@end

@implementation RCXEmitter {
  RCXReply _reply;
  id (^_encode)(id);
}

- (instancetype)initWithReply:(RCXReply)reply encode:(id (^)(id))encode {
  if ((self = [super init])) {
    _reply = [reply copy];
    _encode = [encode copy];
  }
  return self;
}

- (void)emit:(id)value {
  _reply(2, _encode(value));
}
@end

static id RCXExpect(id value, Class type) {
  if (![value isKindOfClass:type]) {
    @throw [NSException exceptionWithName:NSInvalidArgumentException reason:[NSString stringWithFormat:@"Expected %@", NSStringFromClass(type)] userInfo:nil];
  }
  return value;
}

id RCXAt(NSArray *args, NSUInteger index) { return index < args.count ? args[index] : nil; }
BOOL RCXIsNull(id value) { return value == nil || value == [NSNull null]; }
double RCXNumber(id value) { return [(NSNumber *)RCXExpect(value, [NSNumber class]) doubleValue]; }
BOOL RCXBool(id value) { return [(NSNumber *)RCXExpect(value, [NSNumber class]) boolValue]; }
NSString *RCXString(id value) { return RCXExpect(value, [NSString class]); }
NSArray *RCXArray(id value) { return RCXExpect(value, [NSArray class]); }
NSDictionary *RCXDictionary(id value) { return RCXExpect(value, [NSDictionary class]); }

NSArray *RCXMap(NSArray *items, id (^transform)(id)) {
  NSMutableArray *out = [NSMutableArray arrayWithCapacity:items.count];
  for (id item in items) [out addObject:transform(item)];
  return out;
}
