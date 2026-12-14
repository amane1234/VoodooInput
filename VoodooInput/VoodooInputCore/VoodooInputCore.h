/*
 * VoodooInputCore.h
 *
 * The parts of VoodooInput that are plain computation, in C11 and free of IOKit:
 *   - the multitouch event to Magic Trackpad report conversion,
 *   - the replies to feature report requests,
 *   - the trackpoint packet to pointer/scroll conversion.
 * The IOKit classes call into this through the small ops structs below, which is also
 * what lets the host tests run the code against fakes (see Tests/).
 *
 * The kext links the Rust implementation of these functions (VoodooInputCoreRust, same ABI); VoodooInputCore.c is the
 * reference the host tests compare it with. Change both together.
 */

#ifndef VOODOO_INPUT_CORE_H
#define VOODOO_INPUT_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#define VI_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define VI_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

#define VI_MT2_MAX_X 8134
#define VI_MT2_MAX_Y 5206
#define VI_MAX_TRANSDUCERS 10
#define VI_TOUCH_SLOTS 15

#define VI_TOUCH_STATE_INACTIVE 0x0
#define VI_TOUCH_STATE_START    0x3
#define VI_TOUCH_STATE_ACTIVE   0x4
#define VI_TOUCH_STATE_STOP     0x7

#define VI_FINGER_UNDEFINED 0

#define VI_TRANSFORM_SWAP_AXES 0x1
#define VI_TRANSFORM_INVERT_X  0x2
#define VI_TRANSFORM_INVERT_Y  0x4

#define VI_TRANSDUCER_STYLUS 0
#define VI_TRANSDUCER_FINGER 1

/* Mirrors of VoodooInputTransducer / VoodooInputEvent. The C++ side static_asserts the layout. */
typedef struct {
    uint32_t x;
    uint32_t y;
    uint8_t pressure;
    uint8_t width;
} vi_coordinates;

typedef struct {
    uint64_t timestamp;
    uint32_t finger_type;
    uint32_t secondary_id;
    uint32_t type;
    bool is_valid;
    bool is_physical_button_down;
    bool is_transducer_active;
    bool supports_pressure;
    vi_coordinates current;
    vi_coordinates previous;
    uint32_t max_pressure;
} vi_transducer;

typedef struct {
    uint8_t contact_count;
    uint64_t timestamp;
    vi_transducer transducers[VI_MAX_TRANSDUCERS];
} vi_event;

/* Magic Trackpad input report, see the layout drawing in VoodooInputSimulatorDevice.hpp */
typedef struct __attribute__((packed)) {
    int16_t x : 13;
    int16_t y : 13;
    uint8_t finger : 3;
    uint8_t state : 3;
    uint8_t touch_major;
    uint8_t touch_minor;
    uint8_t size;
    uint8_t pressure;
    uint8_t identifier : 4;
    uint8_t : 1;
    uint8_t angle : 3;
} vi_report_finger;

typedef struct __attribute__((packed)) {
    uint8_t report_id;
    uint8_t button;
    uint8_t unused[5];
    uint8_t touch_active;
    uint8_t multitouch_report_id;
    uint8_t timestamp_buffer[3];
    vi_report_finger fingers[];
} vi_report;

VI_STATIC_ASSERT(sizeof(vi_report) == 12, "unexpected report size");
VI_STATIC_ASSERT(sizeof(vi_report_finger) == 9, "unexpected finger size");

#define VI_REPORT_CAPACITY (sizeof(vi_report) + sizeof(vi_report_finger) * VI_MAX_TRANSDUCERS)

typedef struct {
    void *context;
    /* Sends the first `length` bytes of the report buffer to the HID system */
    void (*send)(void *context, size_t length);
} vi_report_ops;

typedef struct {
    bool touch_active[VI_TOUCH_SLOTS];
} vi_simulator;

/* Dimensions and rotation of the touch surface at the time of the event */
typedef struct {
    uint8_t transform;
    uint32_t logical_max_x;
    uint32_t logical_max_y;
} vi_surface;

/* Scales value in [0, logical_max] to [0, range]; values beyond logical_max are clamped. logical_max must not be 0. */
int32_t vi_scale_coordinate(uint32_t value, uint32_t logical_max, uint32_t range);

/*
 * Turns an event into Magic Trackpad reports in `report` (VI_REPORT_CAPACITY bytes) and sends them through ops.
 * relative_ns: nanoseconds since the simulator started, for the report timestamps.
 * The report buffer is cleared again before returning.
 */
void vi_construct_report(vi_simulator *sim, vi_report *report, const vi_event *event, const vi_surface *surface,
                         uint64_t relative_ns, const vi_report_ops *ops);

/* Capacity vi_build_feature_reply() needs in `out` */
#define VI_FEATURE_REPLY_CAPACITY 96

/*
 * The reply to a getReport() for feature report `report_id`. `request` is what setReport() stored last
 * (0x100 | request id); it only matters for report 0x1. Returns the length, 0 for unknown reports.
 * width and height are the physical dimensions in 0.01 mm.
 */
size_t vi_build_feature_reply(uint8_t report_id, uint16_t request, uint32_t width, uint32_t height, uint8_t *out,
                              size_t capacity);

/* Trackpoint */
#define VI_MIDDLE_MOUSE_MASK 0x4

typedef enum { VI_MIDDLE_NOT_PRESSED, VI_MIDDLE_PRESSED, VI_MIDDLE_SCROLLED } vi_middle_state;

typedef struct {
    int32_t mult_x, mult_y, div_x, div_y;
    int16_t scroll_mult_x, scroll_mult_y, scroll_div_x, scroll_div_y;
    int32_t deadzone;
} vi_trackpoint_config;

typedef struct {
    vi_middle_state middle;
} vi_trackpoint_state;

typedef struct {
    uint64_t timestamp;
    int32_t dx, dy;
    uint32_t buttons;
} vi_trackpoint_packet;

typedef struct {
    void *context;
    void (*relative_pointer)(void *context, int dx, int dy, int buttons, uint64_t timestamp);
    void (*scroll_wheel)(void *context, short axis1, short axis2, short axis3, uint64_t timestamp);
} vi_trackpoint_ops;

/* The defaults of a TrackpointDevice before its properties were read */
void vi_trackpoint_defaults(vi_trackpoint_config *config);
void vi_trackpoint_report_packet(vi_trackpoint_state *state, const vi_trackpoint_config *config,
                                 const vi_trackpoint_packet *packet, const vi_trackpoint_ops *ops);

#ifdef __cplusplus
}
#endif

#endif /* VOODOO_INPUT_CORE_H */
