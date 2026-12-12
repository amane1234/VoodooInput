/*
 * TrackpointDevice.hpp
 * VoodooTrackpoint
 *
 * Copyright (c) 2019 Leonard Kleinhans <leo-labs>
 *
 */

#ifndef TrackpointDevice_hpp
#define TrackpointDevice_hpp

#include <IOKit/hidsystem/IOHIPointing.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include "VoodooInputMessages.h"
#include "VoodooInputEvent.h"
#include "../VoodooInputCore/VoodooInputCore.h"

enum MiddlePressedState {
    NOT_PRESSED,
    PRESSED,
    SCROLLED
};

class TrackpointDevice : public IOHIPointing {
    typedef IOHIPointing super;
    OSDeclareDefaultStructors(TrackpointDevice);
private:
    vi_trackpoint_config config {1, 1, 1, 1, 1, 1, 1, 1, 1};
    vi_trackpoint_state state {VI_MIDDLE_NOT_PRESSED};
    int btnCount {3};
    
    void getOSIntValue(OSDictionary *dict, int *val, const char *key);
    void getOSShortValue(OSDictionary *dict, short *val, const char *key);
protected:
    virtual IOItemCount buttonCount() override;
    virtual IOFixed resolution() override;
    
public:
    bool start(IOService* provider) override;
    void stop(IOService* provider) override;
    bool willTerminate(IOService* provider, IOOptionBits options) override;
    
    virtual UInt32 deviceType() override;
    virtual UInt32 interfaceID() override;
    
    void updateRelativePointer(int dx, int dy, int buttons, uint64_t timestamp);
    void updateScrollwheel(short deltaAxis1, short deltaAxis2, short deltaAxis3, uint64_t timestamp);
    void updateTrackpointProperties();
    void reportPacket(TrackpointReport &report);
    static void relativePointerThunk(void* context, int dx, int dy, int buttons, uint64_t timestamp);
    static void scrollWheelThunk(void* context, short axis1, short axis2, short axis3, uint64_t timestamp);
};

#endif /* TrackpointDevice_hpp */
