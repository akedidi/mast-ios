// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// What bridges/input uses of Apple's HID devices, which an app on iOS has no way to: there are none, and none ever comes.
// The controllers are all of GameController's.

#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <mach/mach.h>

typedef kern_return_t IOReturn;
typedef uint32_t IOOptionBits;
typedef struct __IOHIDDevice *IOHIDDeviceRef;
typedef struct __IOHIDManager *IOHIDManagerRef;
typedef const struct __CFSet *CFSetRef;
typedef enum { kIOHIDReportTypeInput, kIOHIDReportTypeOutput, kIOHIDReportTypeFeature } IOHIDReportType;
typedef void (*IOHIDDeviceCallback)(void *context, IOReturn, void *sender, IOHIDDeviceRef);
typedef void (*IOHIDReportCallback)(void *context, IOReturn, void *sender, IOHIDReportType, uint32_t number, uint8_t *report, CFIndex length);
enum { kIOReturnSuccess = 0, kIOReturnUnsupported = (int)0xE00002C7, kIOHIDOptionsTypeNone = 0 };
#ifndef MAST_APPLE_SDK
enum { kCFNumberSInt32Type = 3 };
#endif
#define kIOHIDTransportKey "Transport"
#define kIOHIDPrimaryUsagePageKey "PrimaryUsagePage"
#define kIOHIDPrimaryUsageKey "PrimaryUsage"
#define kIOHIDReportDescriptorKey "ReportDescriptor"
#define kIOHIDVendorIDKey "VendorID"
#define kIOHIDProductIDKey "ProductID"
#define kIOHIDVersionNumberKey "VersionNumber"
#define kIOHIDManufacturerKey "Manufacturer"
#define kIOHIDProductKey "Product"
#define kIOHIDSerialNumberKey "SerialNumber"
#define kIOHIDLocationIDKey "LocationID"
#define kIOHIDMaxInputReportSizeKey "MaxInputReportSize"

#ifndef MAST_APPLE_SDK
__BEGIN_DECLS
CFTypeID CFStringGetTypeID(void);
CFTypeID CFDataGetTypeID(void);
Boolean CFStringGetCString(CFStringRef, char *to, CFIndex size, uint32_t encoding);
__END_DECLS
enum { kCFStringEncodingUTF8 = 0x08000100 };

static inline CFIndex CFSetGetCount(CFSetRef) { return 0; }
static inline void CFSetGetValues(CFSetRef, const void **) {}
#endif
static inline CFTypeRef IOHIDDeviceGetProperty(IOHIDDeviceRef, CFStringRef) { return 0; }
static inline IOReturn IOHIDDeviceOpen(IOHIDDeviceRef, IOOptionBits) { return kIOReturnUnsupported; }
static inline IOReturn IOHIDDeviceSetReport(IOHIDDeviceRef, IOHIDReportType, CFIndex, const uint8_t *, CFIndex) { return kIOReturnUnsupported; }
static inline IOReturn IOHIDDeviceGetReport(IOHIDDeviceRef, IOHIDReportType, CFIndex, uint8_t *, CFIndex *) { return kIOReturnUnsupported; }
static inline void IOHIDDeviceRegisterInputReportCallback(IOHIDDeviceRef, uint8_t *, CFIndex, IOHIDReportCallback, void *) {}
typedef uint32_t io_service_t;
static inline io_service_t IOHIDDeviceGetService(IOHIDDeviceRef) { return 0; }
static inline IOHIDDeviceRef IOHIDDeviceCreate(CFAllocatorRef, io_service_t) { return 0; }
static inline void IOHIDDeviceSetDispatchQueue(IOHIDDeviceRef, dispatch_queue_t) {}
static inline void IOHIDDeviceSetCancelHandler(IOHIDDeviceRef, dispatch_block_t) {}
static inline void IOHIDDeviceActivate(IOHIDDeviceRef) {}
static inline void IOHIDDeviceCancel(IOHIDDeviceRef) {}
static inline IOHIDManagerRef IOHIDManagerCreate(CFAllocatorRef, IOOptionBits) { return 0; }
static inline void IOHIDManagerSetDeviceMatching(IOHIDManagerRef, CFDictionaryRef) {}
static inline CFSetRef IOHIDManagerCopyDevices(IOHIDManagerRef) { return 0; }
static inline void IOHIDManagerRegisterDeviceMatchingCallback(IOHIDManagerRef, IOHIDDeviceCallback, void *) {}
static inline void IOHIDManagerRegisterDeviceRemovalCallback(IOHIDManagerRef, IOHIDDeviceCallback, void *) {}
static inline void IOHIDManagerSetDispatchQueue(IOHIDManagerRef, dispatch_queue_t) {}
static inline void IOHIDManagerActivate(IOHIDManagerRef) {}
