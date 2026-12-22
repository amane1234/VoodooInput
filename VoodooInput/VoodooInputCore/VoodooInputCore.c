/*
 * VoodooInputCore.c
 *
 * See VoodooInputCore.h. This is the code of VoodooInputSimulatorDevice::constructReportGated(),
 * ::buildFeatureReply() and TrackpointDevice::reportPacket() moved out of the IOKit classes.
 * No allocation, no globals, no kernel calls.
 */

#include "VoodooInputCore.h"

#include <string.h>

int32_t vi_scale_coordinate(uint32_t value, uint32_t logical_max, uint32_t range) {
    uint64_t scaled = (uint64_t)value * range / logical_max;
    return (int32_t)(scaled > range ? range : scaled);
}

static void write_timestamp(vi_report *report, uint64_t milli) {
    report->timestamp_buffer[0] = (uint8_t)((milli << 0x3) | 0x4);
    report->timestamp_buffer[1] = (uint8_t)((milli >> 0x5) & 0xFF);
    report->timestamp_buffer[2] = (uint8_t)((milli >> 0xd) & 0xFF);
}

static void send(const vi_report_ops *ops, size_t length) {
    ops->send(ops->context, length);
}

void vi_construct_report(vi_simulator *sim, vi_report *report, const vi_event *event, const vi_surface *surface,
                         uint64_t relative_ns, const vi_report_ops *ops) {
    report->report_id = 0x02;
    memset(report->unused, 0, sizeof(report->unused));

    /* physical button */
    report->button = event->transducers[0].is_physical_button_down;

    const uint8_t transform = surface->transform;
    const uint32_t logical_max_x = surface->logical_max_x;
    const uint32_t logical_max_y = surface->logical_max_y;
    if (!logical_max_x || !logical_max_y) {
        /* Nothing can be scaled */
        memset(report, 0, sizeof(vi_report));
        return;
    }

    /* contact_count comes from the client: never index past the event's transducers or the report buffer */
    const uint8_t contact_count =
        event->contact_count < VI_MAX_TRANSDUCERS ? event->contact_count : VI_MAX_TRANSDUCERS;

    report->multitouch_report_id = 0x31; /* Magic */

    uint64_t milli = relative_ns / 1000000;
    write_timestamp(report, milli);

    bool input_active = report->button;
    bool is_error_input_active = false;
    /* skipped contacts must not leave empty fingers in the report, so fingers have their own index */
    int finger_count = 0;
    bool previous_active[VI_TOUCH_SLOTS];
    memcpy(previous_active, sim->touch_active, sizeof(previous_active));

    for (int i = 0; i < contact_count; i++) {
        const vi_transducer *transducer = &event->transducers[i];

        if (!transducer->is_valid)
            continue;

        if (transducer->type == VI_TRANSDUCER_STYLUS)
            continue;

        /* in case the obtained id is greater than 14, usually 0~4 for common devices. */
        uint16_t touch_id = transducer->secondary_id % VI_TOUCH_SLOTS;
        input_active |= transducer->is_transducer_active;

        vi_report_finger *finger = &report->fingers[finger_count++];

        int32_t scaled_x = vi_scale_coordinate(transducer->current.x, logical_max_x, VI_MT2_MAX_X);
        int32_t scaled_y = vi_scale_coordinate(transducer->current.y, logical_max_y, VI_MT2_MAX_Y);

        if (scaled_x < 1 && scaled_y >= VI_MT2_MAX_Y)
            is_error_input_active = true;

        if (transform) {
            if (transform & VI_TRANSFORM_SWAP_AXES) {
                scaled_x = vi_scale_coordinate(transducer->current.y, logical_max_y, VI_MT2_MAX_X);
                scaled_y = vi_scale_coordinate(transducer->current.x, logical_max_x, VI_MT2_MAX_Y);
            }
            if (transform & VI_TRANSFORM_INVERT_X)
                scaled_x = VI_MT2_MAX_X - scaled_x;
            if (transform & VI_TRANSFORM_INVERT_Y)
                scaled_y = VI_MT2_MAX_Y - scaled_y;
        }

        finger->state = sim->touch_active[touch_id] ? VI_TOUCH_STATE_ACTIVE : VI_TOUCH_STATE_START;
        sim->touch_active[touch_id] = transducer->is_transducer_active || transducer->is_physical_button_down;

        finger->finger = transducer->finger_type;

        if (transducer->supports_pressure) {
            finger->pressure = transducer->current.pressure;
            finger->size = transducer->current.width;
            finger->touch_major = transducer->current.width;
            finger->touch_minor = transducer->current.width;
        } else {
            finger->pressure = 5;
            finger->size = 10;
            finger->touch_major = 20;
            finger->touch_minor = 20;
        }

        if (report->button)
            finger->pressure = 120;

        if (!transducer->is_transducer_active && !transducer->is_physical_button_down) {
            finger->state = VI_TOUCH_STATE_STOP;
            finger->size = 0;
            finger->pressure = 0;
            finger->touch_minor = 0;
            finger->touch_major = 0;
        }

        finger->x = (int16_t)(scaled_x - (VI_MT2_MAX_X / 2));
        finger->y = (int16_t)((int16_t)(scaled_y - (VI_MT2_MAX_Y / 2)) * -1);

        finger->angle = 0x4; /* pi/2 */
        finger->identifier = (uint8_t)(touch_id + 1);
    }

    report->touch_active = input_active ? 0x3 : 0x2;

    const size_t total_length = sizeof(vi_report) + sizeof(vi_report_finger) * finger_count;

    if (!is_error_input_active)
        send(ops, total_length);
    else
        /* nothing was sent, so no touch has started or ended */
        memcpy(sim->touch_active, previous_active, sizeof(previous_active));

    if (!input_active) {
        memset(sim->touch_active, 0, sizeof(sim->touch_active));

        report->fingers[0].size = 0;
        report->fingers[0].pressure = 0;
        report->fingers[0].touch_major = 0;
        report->fingers[0].touch_minor = 0;

        milli += 10;
        write_timestamp(report, milli);
        send(ops, total_length);

        report->fingers[0].finger = VI_FINGER_UNDEFINED;
        report->fingers[0].state = VI_TOUCH_STATE_INACTIVE;
        send(ops, total_length);

        milli += 10;
        write_timestamp(report, milli);
        send(ops, sizeof(vi_report));
    }

    memset(report, 0, total_length);
}

/* Sensor surface description shared by report 0xD9 and the 0xDB summary; dimensions are in 0.01 mm */
static size_t append_surface_description(uint8_t *out, uint32_t width, uint32_t height) {
    const uint8_t description[] = {0xD9, (uint8_t)(width & 0xff), (uint8_t)((width >> 8) & 0xff), 0x00, 0x00,
        (uint8_t)(height & 0xff), (uint8_t)((height >> 8) & 0xff), 0x00, 0x00,
        0x44, 0xE3, 0x52, 0xFF, 0xBD, 0x1E, 0xE4, 0x26};
    memcpy(out, description, sizeof(description));
    return sizeof(description);
}

#define APPEND(...) do { \
        const uint8_t bytes[] = {__VA_ARGS__}; \
        memcpy(out + length, bytes, sizeof(bytes)); \
        length += sizeof(bytes); \
    } while (0)

size_t vi_build_feature_reply(uint8_t report_id, uint16_t request, uint32_t width, uint32_t height, uint8_t *out,
                              size_t capacity) {
    if (capacity < VI_FEATURE_REPLY_CAPACITY)
        return 0;
    size_t length = 0;

    switch (report_id) {
        case 0x0:
            APPEND(0x0, 0x01);
            break;
        case 0x1:
            /* Reply to the last request made through setReport() */
            switch (request & 0xFF) {
                case 0xDB: APPEND(0x1, 0xDB, 0x00, 0x49, 0x00); break;
                case 0xD1: APPEND(0x1, 0xD1, 0x00, 0x01, 0x00); break;
                case 0xD3: APPEND(0x1, 0xD3, 0x00, 0x0C, 0x00); break;
                case 0xD0: APPEND(0x1, 0xD0, 0x00, 0x0F, 0x00); break;
                case 0xA1: APPEND(0x1, 0xA1, 0x00, 0x06, 0x00); break;
                case 0xD9: length += append_surface_description(out + length, width, height); break;
                case 0x7F: APPEND(0x1, 0x7F, 0x00, 0x04, 0x00); break;
                case 0xC8: APPEND(0x1, 0xC8, 0x00, 0x01, 0x00); break;
                default: break;
            }
            break;
        case 0xD1:
            APPEND(0xD1, 0x81); /* Family ID */
            break;
        case 0xD3:
            APPEND(0xD3, 0x01, 0x16, 0x1E, 0x03, 0x95, 0x00, 0x14, 0x1E, 0x62, 0x05, 0x00, 0x00); /* rows 0x16, columns 0x1e */
            break;
        case 0xD0:
            APPEND(0xD0, 0x02, 0x01, 0x00, 0x14, 0x01, 0x00, 0x1E, 0x00, 0x02, 0x14, 0x02, 0x01, 0x0E, 0x02, 0x00);
            break;
        case 0xA1:
            APPEND(0xA1, 0x00, 0x00, 0x05, 0x00, 0xFC, 0x01);
            break;
        case 0xD9:
            length += append_surface_description(out + length, width, height);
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
            length += append_surface_description(out + length, width, height);
            APPEND(0x7F, 0x00, 0x00, 0x00, 0x00);
            break;
        default:
            break;
    }
    return length;
}

#undef APPEND

/* ---- Trackpoint ---- */

static int64_t abs_value(int64_t value) {
    return value < 0 ? -value : value;
}

/* Pulls a delta towards zero by the dead zone (a negative dead zone is treated as none) */
static int32_t apply_deadzone(int32_t value, int32_t deadzone) {
    if (deadzone <= 0)
        return value;
    if (abs_value(value) <= deadzone)
        return 0;
    return value > 0 ? value - deadzone : value + deadzone;
}

/* A divisor of 0 would trap the kernel; the configuration is validated when it is read, this is the last line of defence */
static int32_t non_zero(int32_t divisor) {
    return divisor ? divisor : 1;
}

static short clamp_short(int64_t value) {
    if (value > INT16_MAX)
        return INT16_MAX;
    if (value < INT16_MIN)
        return INT16_MIN;
    return (short)value;
}

static int clamp_int(int64_t value) {
    if (value > INT32_MAX)
        return INT32_MAX;
    if (value < INT32_MIN)
        return INT32_MIN;
    return (int)value;
}

void vi_trackpoint_defaults(vi_trackpoint_config *config) {
    config->mult_x = config->mult_y = config->div_x = config->div_y = 1;
    config->scroll_mult_x = config->scroll_mult_y = config->scroll_div_x = config->scroll_div_y = 1;
    config->deadzone = 1;
}

void vi_trackpoint_report_packet(vi_trackpoint_state *state, const vi_trackpoint_config *config,
                                 const vi_trackpoint_packet *packet, const vi_trackpoint_ops *ops) {
    int32_t dx = apply_deadzone(packet->dx, config->deadzone);
    int32_t dy = apply_deadzone(packet->dy, config->deadzone);
    uint32_t buttons = packet->buttons;
    const uint64_t timestamp = packet->timestamp;

    const bool middle_not_pressed = (buttons & VI_MIDDLE_MOUSE_MASK) == 0;

    /* Do not tell macOS about the middle button until it's been released.
     * Scrolling with the button down can result in the button being spammed. */
    switch (state->middle) {
        case VI_MIDDLE_NOT_PRESSED:
            if (middle_not_pressed)
                break;
            state->middle = VI_MIDDLE_PRESSED;
            /* fallthrough */
        case VI_MIDDLE_PRESSED:
            if (middle_not_pressed) {
                /* Released without scrolling: a middle click. Two reports are needed; this is the first, the
                 * second one below is sent with the button released. It carries the other buttons and no
                 * movement, which the second report sends (scaled). */
                ops->relative_pointer(ops->context, 0, 0, (int)(buttons | VI_MIDDLE_MOUSE_MASK), timestamp);
                state->middle = VI_MIDDLE_NOT_PRESSED;
            } else if (dx || dy) {
                state->middle = VI_MIDDLE_SCROLLED;
            }
            break;
        case VI_MIDDLE_SCROLLED:
            if (middle_not_pressed)
                state->middle = VI_MIDDLE_NOT_PRESSED;
            break;
    }

    buttons &= ~(uint32_t)VI_MIDDLE_MOUSE_MASK;

    if (state->middle == VI_MIDDLE_SCROLLED) {
        /* The X settings scale horizontal scrolling and the Y settings vertical scrolling */
        short scroll_y = clamp_short((int64_t)dy * config->scroll_mult_y / non_zero(config->scroll_div_y));
        short scroll_x = clamp_short((int64_t)dx * config->scroll_mult_x / non_zero(config->scroll_div_x));

        ops->scroll_wheel(ops->context, scroll_y, scroll_x, 0, timestamp);
    } else {
        int mul_dx = clamp_int((int64_t)dx * config->mult_x / non_zero(config->div_x));
        int mul_dy = clamp_int((int64_t)dy * config->mult_y / non_zero(config->div_y));

        ops->relative_pointer(ops->context, mul_dx, mul_dy, (int)buttons, timestamp);
    }
}
