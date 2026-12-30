// gamepad-wake: switches on USB gamepad dongles that macOS leaves unconfigured.
//
// Some ShanWan-based dongles try several USB identities in turn until the host
// configures one. macOS has no driver for their Xbox One identity (24c6:542a),
// so nothing talks to it and the dongle stays there. Selecting configuration 1
// and then reading the greeting it sends makes the dongle move on to its Xbox 360
// identity (045e:028e), which macOS supports with its own driver. Selecting the
// configuration alone is not enough.

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define VERSION "1.0.1"
#define ATTEMPTS 5
#define READ_SECONDS 3.0

typedef struct { SInt32 vendor, product; } DeviceID;

// Add other dongles that get stuck in the same way here.
static const DeviceID kDevices[] = {
    {0x24c6, 0x542a},  // ShanWan, sold as the Ant Esports GP300 Pro V2
};
#define DEVICE_COUNT (sizeof kDevices / sizeof kDevices[0])

static int woken, failed;

static IOUSBDeviceInterface650 **open_interface(io_service_t service) {
    IOCFPlugInInterface **plugin = NULL;
    IOUSBDeviceInterface650 **device = NULL;
    SInt32 score;
    if (IOCreatePlugInInterfaceForService(service, kIOUSBDeviceUserClientTypeID,
                                          kIOCFPlugInInterfaceID, &plugin, &score) != kIOReturnSuccess || !plugin)
        return NULL;
    (*plugin)->QueryInterface(plugin, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID650), (LPVOID *)&device);
    IODestroyPlugInInterface(plugin);
    return device;
}

static IOReturn configure(io_service_t service) {
    IOUSBDeviceInterface650 **device = open_interface(service);
    if (!device) return kIOReturnNoResources;
    UInt8 current = 0;
    IOReturn result = (*device)->GetConfiguration(device, &current);
    if (result != kIOReturnSuccess || current == 0) {
        result = (*device)->USBDeviceOpenSeize(device);
        if (result == kIOReturnSuccess) {
            result = (*device)->SetConfiguration(device, 1);
            (*device)->USBDeviceClose(device);
        }
    }
    (*device)->Release(device);
    return result;
}

static IOUSBInterfaceInterface300 **first_interface(IOUSBDeviceInterface650 **device) {
    IOUSBFindInterfaceRequest any = {kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare,
                                     kIOUSBFindInterfaceDontCare, kIOUSBFindInterfaceDontCare};
    io_iterator_t iterator = 0;
    if ((*device)->CreateInterfaceIterator(device, &any, &iterator) != kIOReturnSuccess) return NULL;
    io_service_t service = IOIteratorNext(iterator);
    IOObjectRelease(iterator);
    if (!service) return NULL;
    IOCFPlugInInterface **plugin = NULL;
    IOUSBInterfaceInterface300 **interface = NULL;
    SInt32 score;
    if (IOCreatePlugInInterfaceForService(service, kIOUSBInterfaceUserClientTypeID,
                                          kIOCFPlugInInterfaceID, &plugin, &score) == kIOReturnSuccess && plugin) {
        (*plugin)->QueryInterface(plugin, CFUUIDGetUUIDBytes(kIOUSBInterfaceInterfaceID300), (LPVOID *)&interface);
        IODestroyPlugInInterface(plugin);
    }
    IOObjectRelease(service);
    return interface;
}

typedef struct { int done; IOReturn result; } Read;

static void on_read(void *context, IOReturn result, void *length) {
    (void)length;
    Read *read = context;
    read->done = 1;
    read->result = result;
}

// Reads from the dongle until it disconnects to change identity. Returns
// kIOReturnSuccess once it has gone, or an error if it is still there.
static IOReturn read_until_gone(io_service_t service) {
    IOUSBDeviceInterface650 **device = open_interface(service);
    if (!device) return kIOReturnNoResources;
    IOUSBInterfaceInterface300 **interface = first_interface(device);
    (*device)->Release(device);
    if (!interface) return kIOReturnNotReady;  // It appears shortly after configuring.

    IOReturn result = (*interface)->USBInterfaceOpenSeize(interface);
    if (result != kIOReturnSuccess) {
        (*interface)->Release(interface);
        return result;
    }
    UInt8 count = 0, pipe = 0;
    UInt16 size = 0;
    (*interface)->GetNumEndpoints(interface, &count);
    for (UInt8 i = 1; i <= count && !pipe; i++) {
        UInt8 direction, number, type, interval;
        if ((*interface)->GetPipeProperties(interface, i, &direction, &number, &type, &size, &interval) == kIOReturnSuccess
            && direction == kUSBIn && type == kUSBInterrupt)
            pipe = i;
    }
    CFRunLoopSourceRef source = NULL;
    UInt8 buffer[1024];
    if (!pipe || size > sizeof buffer) result = kIOReturnUnsupported;
    else result = (*interface)->CreateInterfaceAsyncEventSource(interface, &source);
    if (result == kIOReturnSuccess) {
        // A private mode keeps USB notifications from arriving while we wait.
        CFStringRef mode = CFSTR("gamepad-wake.read");
        CFRunLoopAddSource(CFRunLoopGetCurrent(), source, mode);
        CFAbsoluteTime deadline = CFAbsoluteTimeGetCurrent() + READ_SECONDS;
        while (result == kIOReturnSuccess) {
            Read read = {0, kIOReturnSuccess};
            result = (*interface)->ReadPipeAsync(interface, pipe, buffer, size, on_read, &read);
            if (result != kIOReturnSuccess) break;
            int timed_out = 0;
            while (!read.done) {
                CFTimeInterval left = deadline - CFAbsoluteTimeGetCurrent();
                if (left <= 0 && !timed_out) {
                    timed_out = 1;
                    (*interface)->AbortPipe(interface, pipe);
                }
                // An aborted read still completes, and must before its buffer goes.
                CFRunLoopRunInMode(mode, timed_out ? 1.0 : left, true);
            }
            result = timed_out ? kIOReturnTimeout : read.result;
        }
        CFRunLoopRemoveSource(CFRunLoopGetCurrent(), source, mode);
    }
    (*interface)->USBInterfaceClose(interface);
    (*interface)->Release(interface);
    if (result == kIOReturnTimeout || result == kIOReturnUnsupported) return result;

    // The read failed, normally because the dongle left. Check that it did.
    for (int i = 0; i < 10; i++) {
        uint64_t id = 0;
        IORegistryEntryGetRegistryEntryID(service, &id);
        io_service_t found = id ? IOServiceGetMatchingService(kIOMainPortDefault, IORegistryEntryIDMatching(id)) : 0;
        if (!found) return kIOReturnSuccess;
        IOObjectRelease(found);
        usleep(100000);
    }
    return result;
}

static void on_devices(void *context, io_iterator_t iterator) {
    const DeviceID *id = context;
    io_service_t service;
    // Emptying the iterator is also what arms the next notification.
    while ((service = IOIteratorNext(iterator))) {
        IOReturn result = kIOReturnError;
        for (int i = 0; i < ATTEMPTS; i++) {
            if (i) usleep(200000);
            result = configure(service);
            if (result == kIOReturnSuccess) result = read_until_gone(service);
            if (result == kIOReturnSuccess || result == kIOReturnNoDevice) break;
            fprintf(stderr, "%04x:%04x attempt %d: 0x%08x\n", id->vendor, id->product, i + 1, result);
        }
        if (result == kIOReturnSuccess) {
            woken++;
            printf("%04x:%04x switched on\n", id->vendor, id->product);
        } else {
            failed++;
            fprintf(stderr, "%04x:%04x could not be switched on (0x%08x)\n", id->vendor, id->product, result);
        }
        IOObjectRelease(service);
    }
}

static void usage(FILE *out) {
    fprintf(out, "Usage: gamepad-wake [--once | --version | --help]\n\n"
                 "Waits for supported gamepad dongles and switches them on.\n"
                 "  --once     Switch on dongles that are connected now, then exit\n");
}

int main(int argc, char **argv) {
    int once = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 2) { usage(stderr); return 64; }
    if (argc == 2) {
        if (!strcmp(argv[1], "--version")) { puts("gamepad-wake " VERSION); return 0; }
        if (!strcmp(argv[1], "--help")) { usage(stdout); return 0; }
        if (strcmp(argv[1], "--once")) { usage(stderr); return 64; }
        once = 1;
    }

    IONotificationPortRef port = IONotificationPortCreate(kIOMainPortDefault);
    if (!port) { fputs("Could not listen for USB devices\n", stderr); return 1; }
    CFRunLoopAddSource(CFRunLoopGetCurrent(), IONotificationPortGetRunLoopSource(port), kCFRunLoopDefaultMode);

    for (size_t i = 0; i < DEVICE_COUNT; i++) {
        CFMutableDictionaryRef match = IOServiceMatching("IOUSBHostDevice");
        CFNumberRef vendor = CFNumberCreate(NULL, kCFNumberSInt32Type, &kDevices[i].vendor);
        CFNumberRef product = CFNumberCreate(NULL, kCFNumberSInt32Type, &kDevices[i].product);
        CFDictionarySetValue(match, CFSTR("idVendor"), vendor);
        CFDictionarySetValue(match, CFSTR("idProduct"), product);
        CFRelease(vendor);
        CFRelease(product);
        io_iterator_t iterator = 0;
        kern_return_t result = IOServiceAddMatchingNotification(port, kIOFirstMatchNotification, match,
                                                                on_devices, (void *)&kDevices[i], &iterator);
        if (result != KERN_SUCCESS) {
            fprintf(stderr, "Could not listen for USB devices (0x%08x)\n", result);
            return 1;
        }
        on_devices((void *)&kDevices[i], iterator);
    }

    if (once) {
        if (!woken && !failed) puts("No dongle is waiting to be switched on");
        return failed ? 1 : 0;
    }
    CFRunLoopRun();
    return 0;
}
