//
//  VoodooInput.hpp
//  VoodooInput
//
//  Copyright © 2019 Kishor Prins. All rights reserved.
//

#ifndef VOODOO_INPUT_HPP
#define VOODOO_INPUT_HPP

#include <IOKit/IOService.h>

class VoodooInputSimulatorDevice;
class VoodooInputActuatorDevice;
class TrackpointDevice;

#ifndef EXPORT
#define EXPORT __attribute__((visibility("default")))
#endif

class EXPORT VoodooInput : public IOService {
    OSDeclareDefaultStructors(VoodooInput);
    
    IOService* parentProvider = nullptr;
    
    VoodooInputSimulatorDevice* simulator = nullptr;
    VoodooInputActuatorDevice* actuator = nullptr;
    TrackpointDevice* trackpoint = nullptr;
    
    UInt8 transformKey = 0;
    
    UInt32 logicalMaxX = 0;
    UInt32 logicalMaxY = 0;
    UInt32 physicalMaxX = 0;
    UInt32 physicalMaxY = 0;

    // message() can run on the provider's thread while stop() releases the children: stop() raises
    // `stopping` and waits until no message() is inside the children any more
    bool stopping = false;
    volatile SInt32 messagesInFlight = 0;
    IOReturn dispatchMessage(UInt32 type, IOService *provider, void *argument);
public:
    bool start(IOService* provider) override;
    void stop(IOService* provider) override;
    bool willTerminate(IOService* provider, IOOptionBits options) override;
    
    UInt8 getTransformKey();

    UInt32 getPhysicalMaxX();
    UInt32 getPhysicalMaxY();

    UInt32 getLogicalMaxX();
    UInt32 getLogicalMaxY();

    bool updateProperties();

    IOReturn message(UInt32 type, IOService *provider, void *argument) override;
};

#endif
