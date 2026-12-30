// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What Mullion uses of Foundation, declared after Apple's documentation, so that building it needs no SDK.

#include <CoreGraphics/CoreGraphics.h>
#include <objc/NSObjCRuntime.h>
#include <objc/NSObject.h>
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>

#ifndef NS_ENUM
#define NS_RETURNS_RETAINED __attribute__((ns_returns_retained))
#define NS_ENUM(type, name) enum name : type name; enum name : type
#ifdef __cplusplus // whose | of two gives a number
#define NS_OPTIONS(type, name) type name; enum : type
#else
#define NS_OPTIONS(type, name) enum name : type name; enum name : type
#endif
#endif
typedef struct { NSUInteger location, length; } NSRange;
static inline NSRange NSMakeRange(NSUInteger at, NSUInteger n) { return (NSRange){ at, n }; }
typedef CGPoint NSPoint;
typedef CGSize NSSize;
typedef CGRect NSRect;
static inline NSRect NSMakeRect(CGFloat x, CGFloat y, CGFloat width, CGFloat height) { return CGRectMake(x, y, width, height); }
static inline BOOL NSEqualRects(NSRect a, NSRect b) {
    return a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.size.width == b.size.width && a.size.height == b.size.height;
}
typedef double NSTimeInterval;
typedef NS_ENUM(NSInteger, NSComparisonResult) { NSOrderedAscending = -1, NSOrderedSame, NSOrderedDescending };
typedef NSUInteger NSStringEncoding;
enum { NSASCIIStringEncoding = 1, NSUTF8StringEncoding = 4, NSUTF16LittleEndianStringEncoding = 0x94000100 };
typedef struct { NSInteger majorVersion, minorVersion, patchVersion; } NSOperatingSystemVersion;
typedef struct { unsigned long state; id __unsafe_unretained *itemsPtr; unsigned long *mutationsPtr; unsigned long extra[5]; } NSFastEnumerationState;
@class NSString, NSError, NSURL, NSDate, NSNumber, NSDictionary;

typedef NSString *NSErrorDomain, *NSErrorUserInfoKey;

@protocol NSCopying
- (id)copyWithZone:(struct _NSZone *)zone;
@end
@protocol NSFastEnumeration
- (NSUInteger)countByEnumeratingWithState:(NSFastEnumerationState *)state objects:(id __unsafe_unretained *)buffer count:(NSUInteger)count;
@end

@interface NSString : NSObject <NSCopying>
+ (instancetype)string;
+ (instancetype)stringWithUTF8String:(const char *)text;
+ (instancetype)stringWithFormat:(NSString *)format, ...;
+ (instancetype)stringWithCString:(const char *)text encoding:(NSStringEncoding)encoding;
- (instancetype)initWithCString:(const char *)text encoding:(NSStringEncoding)encoding;
- (instancetype)initWithBytes:(const void *)bytes length:(NSUInteger)length encoding:(NSStringEncoding)encoding;
- (instancetype)initWithBytesNoCopy:(void *)bytes length:(NSUInteger)length encoding:(NSStringEncoding)encoding freeWhenDone:(BOOL)free;
- (instancetype)initWithUTF8String:(const char *)text;
- (instancetype)initWithFormat:(NSString *)format, ...;
- (instancetype)initWithData:(id)data encoding:(NSStringEncoding)encoding;
- (BOOL)getCString:(char *)buffer maxLength:(NSUInteger)most encoding:(NSStringEncoding)encoding;
- (NSUInteger)lengthOfBytesUsingEncoding:(NSStringEncoding)encoding;
- (BOOL)isEqualToString:(NSString *)other;
- (BOOL)hasPrefix:(NSString *)start;
- (BOOL)hasSuffix:(NSString *)end;
- (BOOL)containsString:(NSString *)part;
- (NSString *)stringByAppendingString:(NSString *)more;
- (NSString *)stringByAppendingPathComponent:(NSString *)part;
- (NSString *)stringByAppendingPathExtension:(NSString *)part;
- (NSString *)stringByDeletingLastPathComponent;
- (NSString *)stringByDeletingPathExtension;
- (NSString *)stringByAppendingFormat:(NSString *)format, ...;
@property (readonly) const char *UTF8String;
@property (readonly) const char *fileSystemRepresentation;
@property (readonly) NSUInteger length;
@property (readonly, copy) NSString *lastPathComponent, *pathExtension;
- (id)dataUsingEncoding:(NSStringEncoding)encoding;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)atomically encoding:(NSStringEncoding)encoding error:(NSError **)error;
@end
@interface NSMutableString : NSString
- (void)appendFormat:(NSString *)format, ...;
- (void)appendString:(NSString *)more;
@end
@interface NSConstantString : NSString
@end

@interface NSArray<Type> : NSObject <NSCopying, NSFastEnumeration>
+ (instancetype)array;
+ (instancetype)arrayWithObjects:(const Type *)objects count:(NSUInteger)count;
+ (instancetype)arrayWithObject:(Type)object;
+ (instancetype)arrayWithObjects:(id)first, ...;
- (instancetype)initWithObjects:(const Type *)objects count:(NSUInteger)count;
- (instancetype)initWithObjects:(id)first, ...;
- (Type)objectAtIndex:(NSUInteger)index;
- (Type)objectAtIndexedSubscript:(NSUInteger)index;
- (BOOL)containsObject:(id)object;
- (NSString *)componentsJoinedByString:(NSString *)between;
- (NSArray<Type> *)sortedArrayUsingComparator:(NSComparisonResult (^)(Type, Type))order;
@property (readonly) NSUInteger count;
@property (readonly) Type firstObject, lastObject;
@end
@interface NSMutableArray<Type> : NSArray<Type>
+ (instancetype)arrayWithCapacity:(NSUInteger)capacity;
- (instancetype)initWithCapacity:(NSUInteger)capacity;
- (void)addObject:(Type)object;
- (void)addObjectsFromArray:(NSArray<Type> *)more;
- (void)insertObject:(Type)object atIndex:(NSUInteger)index;
- (void)removeLastObject;
- (void)removeAllObjects;
- (void)removeObject:(Type)object;
- (void)removeObjectAtIndex:(NSUInteger)index;
- (void)removeObjectsInRange:(NSRange)range;
- (void)replaceObjectAtIndex:(NSUInteger)index withObject:(Type)object;
- (void)setObject:(Type)object atIndexedSubscript:(NSUInteger)index;
- (void)sortUsingComparator:(NSComparisonResult (^)(Type, Type))order;
@end

@interface NSDictionary<Key, Type> : NSObject <NSCopying, NSFastEnumeration>
+ (instancetype)dictionaryWithObjects:(const Type *)objects forKeys:(const id *)keys count:(NSUInteger)count;
- (Type)objectForKey:(Key)key;
- (Type)objectForKeyedSubscript:(Key)key;
@property (readonly) NSUInteger count;
@property (readonly, copy) NSArray<Key> *allKeys;
@end
@interface NSMutableDictionary<Key, Type> : NSDictionary<Key, Type>
+ (instancetype)dictionary;
- (void)setObject:(Type)object forKey:(Key)key;
- (void)setObject:(Type)object forKeyedSubscript:(Key)key;
- (void)removeObjectForKey:(Key)key;
@end

@interface NSSet<Type> : NSObject <NSCopying, NSFastEnumeration>
- (BOOL)containsObject:(Type)object;
- (NSArray<Type> *)allObjects;
- (Type)anyObject;
@property (readonly) NSUInteger count;
@end
@interface NSMutableSet<Type> : NSSet<Type>
+ (instancetype)set;
- (void)addObject:(Type)object;
- (void)removeObject:(Type)object;
- (void)removeAllObjects;
- (void)minusSet:(NSSet<Type> *)other;
- (void)unionSet:(NSSet<Type> *)other;
@end

@interface NSData : NSObject <NSCopying>
+ (instancetype)dataWithBytes:(const void *)bytes length:(NSUInteger)length;
+ (instancetype)dataWithContentsOfFile:(NSString *)path;
+ (instancetype)dataWithBytesNoCopy:(void *)bytes length:(NSUInteger)length freeWhenDone:(BOOL)free;
- (instancetype)initWithBytes:(const void *)bytes length:(NSUInteger)length;
- (instancetype)initWithBytesNoCopy:(void *)bytes length:(NSUInteger)length freeWhenDone:(BOOL)free;
- (void)getBytes:(void *)to length:(NSUInteger)length;
- (BOOL)writeToFile:(NSString *)path atomically:(BOOL)atomically;
@property (readonly) NSUInteger length;
@property (readonly) const void *bytes;
@end
@interface NSMutableData : NSData
+ (instancetype)data;
+ (instancetype)dataWithCapacity:(NSUInteger)capacity;
+ (instancetype)dataWithLength:(NSUInteger)length;
- (instancetype)initWithLength:(NSUInteger)length;
- (instancetype)initWithCapacity:(NSUInteger)capacity;
- (void)appendBytes:(const void *)bytes length:(NSUInteger)length;
- (void)increaseLengthBy:(NSUInteger)more;
@property (readonly) void *mutableBytes;
@property NSUInteger length;
@end

@interface NSValue : NSObject <NSCopying>
+ (NSValue *)valueWithPointer:(const void *)pointer;
@end
@interface NSNull : NSObject <NSCopying>
+ (NSNull *)null;
@end

@interface NSNumber : NSValue
+ (NSNumber *)numberWithInt:(int)value;
+ (NSNumber *)numberWithUnsignedInt:(unsigned)value;
+ (NSNumber *)numberWithDouble:(double)value;
- (NSComparisonResult)compare:(NSNumber *)other;
+ (NSNumber *)numberWithBool:(BOOL)value;
+ (NSNumber *)numberWithUnsignedLongLong:(unsigned long long)value;
+ (NSNumber *)numberWithUnsignedInteger:(NSUInteger)value;
@property (readonly) unsigned unsignedIntValue;
@property (readonly) unsigned long long unsignedLongLongValue;
@property (readonly) long long longLongValue;
@property (readonly) NSUInteger unsignedIntegerValue;
@property (readonly) double doubleValue;
@property (readonly) BOOL boolValue;
@end

@interface NSError : NSObject <NSCopying>
+ (instancetype)errorWithDomain:(NSErrorDomain)domain code:(NSInteger)code userInfo:(NSDictionary *)info;
@property (readonly, copy) NSString *localizedDescription, *domain;
@property (readonly) NSInteger code;
@property (readonly, copy) NSDictionary *userInfo;
@end
@interface NSURL : NSObject <NSCopying>
+ (NSURL *)fileURLWithPath:(NSString *)path;
+ (NSURL *)fileURLWithPath:(NSString *)path isDirectory:(BOOL)folder;
- (instancetype)initFileURLWithPath:(NSString *)path;
- (NSURL *)URLByAppendingPathComponent:(NSString *)part;
- (BOOL)getResourceValue:(id *)value forKey:(NSString *)key error:(NSError **)error;
@property (readonly, copy) NSString *path;
@end
@interface NSDate : NSObject <NSCopying>
+ (NSDate *)date;
@property (readonly) NSTimeInterval timeIntervalSinceNow, timeIntervalSince1970;
@end
typedef NS_ENUM(NSUInteger, NSDateFormatterStyle) { NSDateFormatterNoStyle, NSDateFormatterShortStyle, NSDateFormatterMediumStyle };
@interface NSDateFormatter : NSObject
@property NSDateFormatterStyle dateStyle, timeStyle;
@property (copy) NSString *dateFormat;
+ (NSString *)localizedStringFromDate:(NSDate *)date dateStyle:(NSDateFormatterStyle)day timeStyle:(NSDateFormatterStyle)time;
- (NSString *)stringFromDate:(NSDate *)date;
@end
@interface NSEnumerator<Type> : NSObject <NSFastEnumeration>
- (Type)nextObject;
@end
@interface NSDirectoryEnumerator<Type> : NSEnumerator<Type>
- (void)skipDescendants;
@end
typedef NS_ENUM(NSUInteger, NSDirectoryEnumerationOptions) { NSDirectoryEnumerationSkipsNothing };
@interface NSFileManager : NSObject
@property (class, readonly) NSFileManager *defaultManager;
- (BOOL)fileExistsAtPath:(NSString *)path;
- (BOOL)fileExistsAtPath:(NSString *)path isDirectory:(BOOL *)folder;
- (BOOL)createDirectoryAtPath:(NSString *)path withIntermediateDirectories:(BOOL)all attributes:(NSDictionary *)attributes error:(NSError **)error;
- (BOOL)createDirectoryAtURL:(NSURL *)url withIntermediateDirectories:(BOOL)all attributes:(NSDictionary *)attributes error:(NSError **)error;
- (BOOL)removeItemAtPath:(NSString *)path error:(NSError **)error;
- (BOOL)removeItemAtURL:(NSURL *)url error:(NSError **)error;
- (BOOL)moveItemAtPath:(NSString *)path toPath:(NSString *)to error:(NSError **)error;
- (NSArray<NSString *> *)contentsOfDirectoryAtPath:(NSString *)path error:(NSError **)error;
- (NSDirectoryEnumerator<NSURL *> *)enumeratorAtURL:(NSURL *)url includingPropertiesForKeys:(NSArray<NSString *> *)keys options:(NSDirectoryEnumerationOptions)options errorHandler:(BOOL (^)(NSURL *, NSError *))handler;
- (NSDirectoryEnumerator<NSString *> *)enumeratorAtPath:(NSString *)path;
@end
@interface NSException : NSObject
@property (readonly, copy) NSString *name, *reason;
@end
typedef void NSUncaughtExceptionHandler(NSException *exception);

@interface NSProcessInfo : NSObject
@property (class, readonly) NSProcessInfo *processInfo;
@property (readonly, copy) NSString *processName;
@property (readonly) int processIdentifier;
@property (readonly) NSOperatingSystemVersion operatingSystemVersion;
@property (readonly) unsigned long long physicalMemory;
- (BOOL)isOperatingSystemAtLeastVersion:(NSOperatingSystemVersion)version;
@end
@interface NSBundle : NSObject
@property (class, readonly) NSBundle *mainBundle;
@property (readonly, copy) NSString *bundlePath, *bundleIdentifier;
@end
@interface NSThread : NSObject
@property (class, readonly) BOOL isMainThread;
@end
@interface NSNotification : NSObject
@property (readonly) id object;
@end
@interface NSNotificationCenter : NSObject
@property (class, readonly) NSNotificationCenter *defaultCenter;
- (id)addObserverForName:(NSString *)name object:(id)object queue:(id)queue usingBlock:(void (^)(NSNotification *))block;
- (void)addObserver:(id)observer selector:(SEL)selector name:(NSString *)name object:(id)object;
- (void)postNotificationName:(NSString *)name object:(id)object;
- (void)removeObserver:(id)observer;
@end
@interface NSAutoreleasePool : NSObject
- (void)drain;
@end

__BEGIN_DECLS
extern NSString *const NSURLTotalFileAllocatedSizeKey;
NSString *NSHomeDirectory(void);
NSString *NSTemporaryDirectory(void);
NSString *NSStringFromClass(Class);
SEL NSSelectorFromString(NSString *);
NSUncaughtExceptionHandler *NSGetUncaughtExceptionHandler(void);
void NSSetUncaughtExceptionHandler(NSUncaughtExceptionHandler *);
void NSLog(NSString *, ...);
__END_DECLS

// Foundation singleton used by the pipeline cache as its pending marker.
@interface NSNull : NSObject
+ (instancetype)null;
@end

// Metal library compilation errors are identified by this public error domain.
extern NSString * const MTLLibraryErrorDomain;
