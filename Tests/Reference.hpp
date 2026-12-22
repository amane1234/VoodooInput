// The code of VoodooInput 0d8c526 (the last commit before the C core) with its IOKit dependencies replaced by fakes.
// The bodies of constructReportGated(), buildFeatureReply() and TrackpointDevice::reportPacket() are verbatim except
// for the lines marked FAKE. The differential tests compare the C core against this.
#ifndef REFERENCE_HPP
#define REFERENCE_HPP

#include <cstdint>
#include <cstring>
#include <climits>
#include <vector>

typedef uint8_t UInt8; typedef uint16_t UInt16; typedef uint32_t UInt32; typedef uint64_t UInt64;
typedef int16_t SInt16; typedef int32_t SInt32; typedef int64_t SInt64;
typedef uint64_t AbsoluteTime; typedef int32_t IOFixed; typedef uint32_t vm_size_t;
#define AbsoluteTime_to_scalar(x) (*(uint64_t *)(x))
#define SUB_ABSOLUTETIME(t1, t2) (AbsoluteTime_to_scalar(t1) -= AbsoluteTime_to_scalar(t2))
enum { kIOFBSwapAxes = 1, kIOFBInvertX = 2, kIOFBInvertY = 4 };

#include "../VoodooInput/VoodooInputMultitouch/VoodooInputTransducer.h"
#include "../VoodooInput/VoodooInputMultitouch/VoodooInputEvent.h"

#define MT2_MAX_X 8134
#define MT2_MAX_Y 5206
#define MT2_TOUCH_STATE_BIT_TRANSITION (0x1)
#define MT2_TOUCH_STATE_BIT_NEAR (0x1 << 1)
#define MT2_TOUCH_STATE_BIT_CONTACT (0x1 << 2)
enum TouchStates {
    kTouchStateInactive = 0x0,
    kTouchStateStart = MT2_TOUCH_STATE_BIT_NEAR | MT2_TOUCH_STATE_BIT_TRANSITION,
    kTouchStateActive = MT2_TOUCH_STATE_BIT_CONTACT,
    kTouchStateStop = MT2_TOUCH_STATE_BIT_CONTACT | MT2_TOUCH_STATE_BIT_NEAR | MT2_TOUCH_STATE_BIT_TRANSITION
};

struct __attribute__((__packed__)) MAGIC_TRACKPAD_INPUT_REPORT_FINGER {
    SInt16 X: 13;
    SInt16 Y: 13;
    UInt8 Finger: 3;
    UInt8 State: 3;
    UInt8 Touch_Major;
    UInt8 Touch_Minor;
    UInt8 Size;
    UInt8 Pressure;
    UInt8 Identifier: 4;
    UInt8 : 1;
    UInt8 Angle: 3;
};

struct __attribute__((__packed__)) MAGIC_TRACKPAD_INPUT_REPORT {
    UInt8 ReportID;
    UInt8 Button;
    UInt8 Unused[5];
    UInt8 TouchActive;
    UInt8 multitouch_report_id;
    UInt8 timestamp_buffer[3];
    MAGIC_TRACKPAD_INPUT_REPORT_FINGER FINGERS[];
};

static inline SInt32 scaleCoordinate(UInt32 value, UInt32 logical_max, UInt32 range) {
    UInt64 scaled = (UInt64)value * range / logical_max;
    return (SInt32)(scaled > range ? range : scaled);
}

static inline void writeTimestamp(MAGIC_TRACKPAD_INPUT_REPORT* report, UInt64 milli_timestamp) {
    report->timestamp_buffer[0] = (milli_timestamp << 0x3) | 0x4;
    report->timestamp_buffer[1] = (milli_timestamp >> 0x5) & 0xFF;
    report->timestamp_buffer[2] = (milli_timestamp >> 0xd) & 0xFF;
}

struct FakeEngine {
    UInt8 transform = 0;
    UInt32 logical_max_x = 0, logical_max_y = 0, physical_max_x = 0, physical_max_y = 0;
    UInt8 getTransformKey() { return transform; }
    UInt32 getLogicalMaxX() { return logical_max_x; }
    UInt32 getLogicalMaxY() { return logical_max_y; }
    UInt32 getPhysicalMaxX() { return physical_max_x; }
    UInt32 getPhysicalMaxY() { return physical_max_y; }
};

struct RefSimulator {
    static constexpr size_t kCapacity = sizeof(MAGIC_TRACKPAD_INPUT_REPORT) + sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) * VOODOO_INPUT_MAX_TRANSDUCERS;
    FakeEngine* engine = nullptr;
    AbsoluteTime start_timestamp = 0;
    UInt16 feature_request = 0;
    bool touch_active[15] {false};
    uint8_t storage[kCapacity] {};                       // FAKE: input_report_buffer
    size_t buffer_length = kCapacity;                    // FAKE
    MAGIC_TRACKPAD_INPUT_REPORT* input_report = (MAGIC_TRACKPAD_INPUT_REPORT*)storage;
    std::vector<std::vector<uint8_t>> sent;              // FAKE: what handleReport() received

    void sendReport() { sent.emplace_back(storage, storage + buffer_length); } // FAKE

    void constructReportGated(const VoodooInputEvent& multitouch_event) {
        AbsoluteTime timestamp = multitouch_event.timestamp;

        input_report->ReportID = 0x02;
        input_report->Unused[0] = 0;
        input_report->Unused[1] = 0;
        input_report->Unused[2] = 0;
        input_report->Unused[3] = 0;
        input_report->Unused[4] = 0;

        const VoodooInputTransducer* transducer = &multitouch_event.transducers[0];

        // physical button
        input_report->Button = transducer->isPhysicalButtonDown;

        UInt8 transform = engine->getTransformKey();
        const UInt32 logical_max_x = engine->getLogicalMaxX();
        const UInt32 logical_max_y = engine->getLogicalMaxY();
        if (!logical_max_x || !logical_max_y) {
            memset(input_report, 0, sizeof(MAGIC_TRACKPAD_INPUT_REPORT));
            return;
        }

        const UInt8 contact_count = multitouch_event.contact_count < VOODOO_INPUT_MAX_TRANSDUCERS ?
            multitouch_event.contact_count : VOODOO_INPUT_MAX_TRANSDUCERS;

        input_report->multitouch_report_id = 0x31; // Magic

        AbsoluteTime relative_timestamp = timestamp;
        SUB_ABSOLUTETIME(&relative_timestamp, &start_timestamp);
        UInt64 milli_timestamp = relative_timestamp; // FAKE: absolutetime_to_nanoseconds() is the identity here
        milli_timestamp /= 1000000;

        writeTimestamp(input_report, milli_timestamp);

        bool input_active = input_report->Button;
        bool is_error_input_active = false;
        // DELIBERATE DIFFERENCE: written fingers are contiguous, and a dropped report keeps the touch state
        int finger_count = 0;
        bool previous_active[15];
        memcpy(previous_active, touch_active, sizeof(previous_active));

        for (int i = 0; i < contact_count; i++) {
            const VoodooInputTransducer* transducer = &multitouch_event.transducers[i];

            if (!transducer || !transducer->isValid)
                continue;

            if (transducer->type == VoodooInputTransducerType::STYLUS) {
                continue;
            }

            UInt16 touch_id = transducer->secondaryId % 15;
            input_active |= transducer->isTransducerActive;

            MAGIC_TRACKPAD_INPUT_REPORT_FINGER& finger_data = input_report->FINGERS[finger_count++];

            IOFixed scaled_x = scaleCoordinate(transducer->currentCoordinates.x, logical_max_x, MT2_MAX_X);
            IOFixed scaled_y = scaleCoordinate(transducer->currentCoordinates.y, logical_max_y, MT2_MAX_Y);

            if (scaled_x < 1 && scaled_y >= MT2_MAX_Y) {
                is_error_input_active = true;
            }

            if (transform) {
                if (transform & kIOFBSwapAxes) {
                    scaled_x = scaleCoordinate(transducer->currentCoordinates.y, logical_max_y, MT2_MAX_X);
                    scaled_y = scaleCoordinate(transducer->currentCoordinates.x, logical_max_x, MT2_MAX_Y);
                }

                if (transform & kIOFBInvertX) {
                    scaled_x = MT2_MAX_X - scaled_x;
                }
                if (transform & kIOFBInvertY) {
                    scaled_y = MT2_MAX_Y - scaled_y;
                }
            }

            finger_data.State = touch_active[touch_id] ? kTouchStateActive : kTouchStateStart;
            touch_active[touch_id] = transducer->isTransducerActive || transducer->isPhysicalButtonDown;

            finger_data.Finger = transducer->fingerType;

            if (transducer->supportsPressure) {
                finger_data.Pressure = transducer->currentCoordinates.pressure;
                finger_data.Size = transducer->currentCoordinates.width;
                finger_data.Touch_Major = transducer->currentCoordinates.width;
                finger_data.Touch_Minor = transducer->currentCoordinates.width;
            } else {
                finger_data.Pressure = 5;
                finger_data.Size = 10;
                finger_data.Touch_Major = 20;
                finger_data.Touch_Minor = 20;
            }

            if (input_report->Button) {
                finger_data.Pressure = 120;
            }

            if (!transducer->isTransducerActive && !transducer->isPhysicalButtonDown) {
                finger_data.State = kTouchStateStop;
                finger_data.Size = 0x0;
                finger_data.Pressure = 0x0;
                finger_data.Touch_Minor = 0;
                finger_data.Touch_Major = 0;
            }

            finger_data.X = (SInt16)(scaled_x - (MT2_MAX_X / 2));
            finger_data.Y = (SInt16)(scaled_y - (MT2_MAX_Y / 2)) * -1;

            finger_data.Angle = 0x4; // pi/2
            finger_data.Identifier = touch_id + 1;
        }

        if (input_active)
            input_report->TouchActive = 0x3;
        else
            input_report->TouchActive = 0x2;

        vm_size_t total_report_len = sizeof(MAGIC_TRACKPAD_INPUT_REPORT) +
            sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) * finger_count;

        if (!is_error_input_active) {
            buffer_length = total_report_len; // FAKE: input_report_buffer->setLength()
            sendReport();
        } else {
            memcpy(touch_active, previous_active, sizeof(previous_active));
        }

        if (!input_active) {
            memset(touch_active, false, sizeof(touch_active));

            input_report->FINGERS[0].Size = 0x0;
            input_report->FINGERS[0].Pressure = 0x0;
            input_report->FINGERS[0].Touch_Major = 0x0;
            input_report->FINGERS[0].Touch_Minor = 0x0;

            milli_timestamp += 10;

            writeTimestamp(input_report, milli_timestamp);
            buffer_length = total_report_len;
            sendReport();

            input_report->FINGERS[0].Finger = 0; // kMT2FingerTypeUndefined
            input_report->FINGERS[0].State = kTouchStateInactive;
            buffer_length = total_report_len;
            sendReport();

            milli_timestamp += 10;

            writeTimestamp(input_report, milli_timestamp);
            buffer_length = sizeof(MAGIC_TRACKPAD_INPUT_REPORT);
            sendReport();
        }

        memset(input_report, 0, total_report_len);
    }

    // ---- feature replies ----
    static size_t appendSurfaceDescription(UInt8* out, UInt32 width, UInt32 height) {
        const UInt8 description[] = {0xD9, (UInt8)(width & 0xff), (UInt8)((width >> 8) & 0xff), 0x00, 0x00,
            (UInt8)(height & 0xff), (UInt8)((height >> 8) & 0xff), 0x00, 0x00,
            0x44, 0xE3, 0x52, 0xFF, 0xBD, 0x1E, 0xE4, 0x26};
        memcpy(out, description, sizeof(description));
        return sizeof(description);
    }

#define APPEND(...) do { \
        const UInt8 bytes[] = {__VA_ARGS__}; \
        memcpy(out + length, bytes, sizeof(bytes)); \
        length += sizeof(bytes); \
    } while (0)

    static constexpr size_t kFeatureReplyCapacity = 96;

    size_t buildFeatureReply(UInt8 report_id, UInt8* out, size_t capacity) const {
        if (capacity < kFeatureReplyCapacity)
            return 0;
        size_t length = 0;
        const UInt32 width = engine->getPhysicalMaxX();
        const UInt32 height = engine->getPhysicalMaxY();

        switch (report_id) {
            case 0x0:
                APPEND(0x0, 0x01);
                break;
            case 0x1: {
                const UInt16 request = feature_request; // FAKE: no atomics needed
                switch (request & 0xFF) {
                    case 0xDB: APPEND(0x1, 0xDB, 0x00, 0x49, 0x00); break;
                    case 0xD1: APPEND(0x1, 0xD1, 0x00, 0x01, 0x00); break;
                    case 0xD3: APPEND(0x1, 0xD3, 0x00, 0x0C, 0x00); break;
                    case 0xD0: APPEND(0x1, 0xD0, 0x00, 0x0F, 0x00); break;
                    case 0xA1: APPEND(0x1, 0xA1, 0x00, 0x06, 0x00); break;
                    case 0xD9:
                        length += appendSurfaceDescription(out + length, width, height);
                        break;
                    case 0x7F: APPEND(0x1, 0x7F, 0x00, 0x04, 0x00); break;
                    case 0xC8: APPEND(0x1, 0xC8, 0x00, 0x01, 0x00); break;
                }
                break;
            }
            case 0xD1:
                APPEND(0xD1, 0x81);
                break;
            case 0xD3:
                APPEND(0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00);
                break;
            case 0xD0:
                APPEND(0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00);
                break;
            case 0xA1:
                APPEND(0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01);
                break;
            case 0xD9:
                length += appendSurfaceDescription(out + length, width, height);
                break;
            case 0x7F:
                APPEND(0x7F, 0x00, 0x00, 0x00, 0x00);
                break;
            case 0xC8:
                APPEND(0xC8, 0x08);
                break;
            case 0x2:
                APPEND(0x02, 0x01);
                break;
            case 0xDB:
                APPEND(0xDB, 0x01, 0x02, 0x00);
                APPEND(0xD1, 0x81);
                APPEND(0x0D, 0x00);
                APPEND(0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00);
                APPEND(0x10, 0x00);
                APPEND(0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00);
                APPEND(0x07, 0x00);
                APPEND(0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01);
                APPEND(0x11, 0x00);
                length += appendSurfaceDescription(out + length, width, height);
                APPEND(0x7F, 0x00, 0x00, 0x00, 0x00);
                break;
        }
        return length;
    }
#undef APPEND
};

// ---- trackpoint ----
#define MIDDLE_MOUSE_MASK 0x4
static inline SInt64 absValue(SInt64 value) { return value < 0 ? -value : value; }
static inline SInt32 applyDeadzone(SInt32 value, int deadzone) {
    if (deadzone <= 0)
        return value;
    if (absValue(value) <= deadzone)
        return 0;
    return value > 0 ? value - deadzone : value + deadzone;
}
static inline short clampShort(SInt64 value) {
    if (value > SHRT_MAX)
        return SHRT_MAX;
    if (value < SHRT_MIN)
        return SHRT_MIN;
    return (short)value;
}

struct RefTrackpoint {
    enum MiddlePressedState { NOT_PRESSED, PRESSED, SCROLLED };
    int trackpointMultX {1}, trackpointMultY {1}, trackpointDivX {1}, trackpointDivY {1};
    short trackpointScrollMultX {1}, trackpointScrollMultY {1}, trackpointScrollDivX {1}, trackpointScrollDivY {1};
    int trackpointDeadzone {1};
    MiddlePressedState middleBtnState {NOT_PRESSED};

    struct Event { bool scroll; int a, b, c; uint64_t ts; bool operator==(const Event& o) const { return scroll == o.scroll && a == o.a && b == o.b && c == o.c && ts == o.ts; } };
    std::vector<Event> events; // FAKE
    void dispatchRelativePointerEvent(int dx, int dy, int buttons, uint64_t ts) { events.push_back({false, dx, dy, buttons, ts}); }
    void dispatchScrollWheelEvent(short a1, short a2, short a3, uint64_t ts) { events.push_back({true, a1, a2, a3, ts}); }

    void reportPacket(TrackpointReport &report) {
        SInt32 dx = report.dx;
        SInt32 dy = report.dy;
        UInt32 buttons = report.buttons;
        AbsoluteTime timestamp = report.timestamp;

        dx = applyDeadzone(dx, trackpointDeadzone);
        dy = applyDeadzone(dy, trackpointDeadzone);

        bool middleBtnNotPressed = (buttons & MIDDLE_MOUSE_MASK) == 0;

        switch (middleBtnState) {
            case NOT_PRESSED:
                if (middleBtnNotPressed) {
                    break;
                }

                middleBtnState = PRESSED;
                /* fallthrough */
            case PRESSED:
                if (middleBtnNotPressed) {
                    dispatchRelativePointerEvent(0, 0, buttons | MIDDLE_MOUSE_MASK, timestamp);
                    middleBtnState = NOT_PRESSED;
                } else if (dx || dy) {
                    middleBtnState = SCROLLED;
                }
                break;
            case SCROLLED:
                if (middleBtnNotPressed) {
                    middleBtnState = NOT_PRESSED;
                }
                break;
        }

        buttons &= ~MIDDLE_MOUSE_MASK;

        if (middleBtnState == SCROLLED) {
            short scrollY = clampShort((SInt64)dy * trackpointScrollMultY / trackpointScrollDivY);
            short scrollX = clampShort((SInt64)dx * trackpointScrollMultX / trackpointScrollDivX);

            dispatchScrollWheelEvent(scrollY, scrollX, 0, timestamp);
        } else {
            int mulDx = (int)((SInt64)dx * trackpointMultX / trackpointDivX);
            int mulDy = (int)((SInt64)dy * trackpointMultY / trackpointDivY);

            dispatchRelativePointerEvent(mulDx, mulDy, buttons, timestamp);
        }
    }
};

#endif
