//
//  VoodooInputSimulatorDevice.hpp
//  VoodooInput
//
//  Copyright © 2019 Alexandre Daoud and Kishor Prins. All rights reserved.
//

#ifndef VOODOO_SIMULATOR_DEVICE_HPP
#define VOODOO_SIMULATOR_DEVICE_HPP

#include <IOKit/IOService.h>
#include <IOKit/hid/IOHIDDevice.h>

#include <kern/clock.h>

#include "../VoodooInput.hpp"
#include "../VoodooInputMultitouch/VoodooInputTransducer.h"
#include "../VoodooInputMultitouch/VoodooInputEvent.h"
#include "../VoodooInputMultitouch/MultitouchHelpers.h"
#include "../VoodooInputCore/VoodooInputCore.h"

#ifndef EXPORT
#define EXPORT __attribute__((visibility("default")))
#endif

#define MT2_MAX_X 8134
#define MT2_MAX_Y 5206

/* State bits reference: linux/drivers/hid/hid-magicmouse.c#L58-L63 */
#define MT2_TOUCH_STATE_BIT_TRANSITION (0x1)
#define MT2_TOUCH_STATE_BIT_NEAR (0x1 << 1)
#define MT2_TOUCH_STATE_BIT_CONTACT (0x1 << 2)

enum TouchStates {
    kTouchStateInactive = 0x0,
    kTouchStateStart = MT2_TOUCH_STATE_BIT_NEAR | MT2_TOUCH_STATE_BIT_TRANSITION,
    kTouchStateActive = MT2_TOUCH_STATE_BIT_CONTACT,
    kTouchStateStop = MT2_TOUCH_STATE_BIT_CONTACT | MT2_TOUCH_STATE_BIT_NEAR | MT2_TOUCH_STATE_BIT_TRANSITION
};

/* Finger Packet
+---+---+---+---+---+---+---+---+---+
|   | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
+---+---+---+---+---+---+---+---+---+
| 0 |           x: SInt13           |
+---+-----------+                   +
| 1 |           |                   |
+---+           +-------------------+
| 2 |           y: SInt13           |
+---+-----------+-----------+       +
| 3 |   state   |   finger  |       |
|   |   UInt3   |   UInt3   |       |
+---+-----------+-----------+-------+
| 4 |       touchMajor: UInt8       |
+---+-------------------------------+
| 5 |       touchMinor: UInt8       |
+---+-------------------------------+
| 6 |          size: UInt8          |
+---+-------------------------------+
| 7 |        pressure: UInt8        |
+---+-----------+---+---------------+
| 8 |   angle   | 0 |    touchID    |
|   |   UInt3   |   |     UInt4     |
+---+-----------+---+---------------+
*/
// The report layout lives in the C core
typedef vi_report_finger MAGIC_TRACKPAD_INPUT_REPORT_FINGER;
typedef vi_report MAGIC_TRACKPAD_INPUT_REPORT;

class EXPORT VoodooInputSimulatorDevice : public IOHIDDevice {
    OSDeclareDefaultStructors(VoodooInputSimulatorDevice);
    
public:
    void constructReport(const VoodooInputEvent& multitouch_event);

    IOReturn setReport(IOMemoryDescriptor* report, IOHIDReportType reportType, IOOptionBits options) override;

    IOReturn getReport(IOMemoryDescriptor* report, IOHIDReportType reportType, IOOptionBits options) override;
    IOReturn newReportDescriptor(IOMemoryDescriptor** descriptor) const override;

    OSNumber* newVendorIDNumber() const override;
    OSNumber* newProductIDNumber() const override;
    OSNumber* newVersionNumber() const override;
    OSString* newTransportString() const override;
    OSString* newManufacturerString() const override;
    OSNumber* newPrimaryUsageNumber() const override;
    OSNumber* newPrimaryUsagePageNumber() const override;
    OSString* newProductString() const override;
    OSString* newSerialNumberString() const override;
    OSNumber* newLocationIDNumber() const override;

    IOReturn setPowerState(unsigned long whichState, IOService* whatDevice) override;

    bool start(IOService* provider) override;
    void stop(IOService* provider) override;
    void releaseResources();

private:
    bool ready_for_reports {false};
    volatile SInt32 reports_in_flight {0};   // constructReport() calls that may still use the command gate
    VoodooInput* engine {nullptr};
    AbsoluteTime start_timestamp {};
    // Last feature request (report 0x1) as 0x100 | request id, 0 if none yet. getReport() builds the
    // reply from it on the stack, so there is no shared buffer that setReport() could free underneath it.
    UInt16 feature_request {0};
    vi_simulator sim {};
    IOWorkLoop* work_loop {nullptr};
    IOCommandGate* command_gate {nullptr};
    IOBufferMemoryDescriptor* input_report_buffer {nullptr};
    MAGIC_TRACKPAD_INPUT_REPORT* input_report {nullptr};

    void sendReport();
    void constructReportGated(const VoodooInputEvent& multitouch_event);
    static void sendReportThunk(void* context, size_t length);
};


#endif
