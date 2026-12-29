// gamepad-wake: switches on USB gamepad dongles that macOS leaves unconfigured.
//
// Some ShanWan-based dongles try several USB identities in turn until the host
// configures one. macOS has no driver for their Xbox One identity (24c6:542a),
// so it never selects a configuration and the dongle stays there. Selecting
// configuration 1 makes the dongle move on to its Xbox 360 identity (045e:028e),
// which macOS supports with its own driver.

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define VERSION "1.0.0"
#define ATTEMPTS 5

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

static IOReturn configure(io_service_t service, int *already) {
    IOUSBDeviceInterface650 **device = open_interface(service);
    if (!device) return kIOReturnNoResources;
    UInt8 current = 0;
    IOReturn result = (*device)->GetConfiguration(device, &current);
    *already = result == kIOReturnSuccess && current != 0;
    if (!*already) {
        result = (*device)->USBDeviceOpenSeize(device);
        if (result == kIOReturnSuccess) {
            result = (*device)->SetConfiguration(device, 1);
            (*device)->USBDeviceClose(device);
        }
    }
    (*device)->Release(device);
    return result;
}

static void on_devices(void *context, io_iterator_t iterator) {
    const DeviceID *id = context;
    io_service_t service;
    // Emptying the iterator is also what arms the next notification.
    while ((service = IOIteratorNext(iterator))) {
        IOReturn result = kIOReturnError;
        int already = 0;
        for (int i = 0; i < ATTEMPTS; i++) {
            if (i) usleep(200000);
            result = configure(service, &already);
            if (result == kIOReturnSuccess || result == kIOReturnNoDevice) break;
        }
        if (result == kIOReturnSuccess) {
            woken++;
            printf("%04x:%04x %s\n", id->vendor, id->product, already ? "was already on" : "switched on");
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
