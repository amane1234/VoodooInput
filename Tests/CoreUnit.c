/* Unit tests of the C core with hand-checked expectations. */
#include "../VoodooInput/VoodooInputCore/VoodooInputCore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

typedef struct { uint8_t* buffer; size_t count; size_t lengths[8]; uint8_t copy[8][VI_REPORT_CAPACITY]; } sink_t;
static void send_cb(void* context, size_t length) {
    sink_t* s = context;
    s->lengths[s->count] = length;
    memcpy(s->copy[s->count], s->buffer, length);
    s->count++;
}

static vi_event finger_event(uint32_t x, uint32_t y, bool active) {
    vi_event e;
    memset(&e, 0, sizeof(e));
    e.contact_count = 1;
    e.transducers[0].is_valid = true;
    e.transducers[0].type = VI_TRANSDUCER_FINGER;
    e.transducers[0].finger_type = 2;
    e.transducers[0].is_transducer_active = active;
    e.transducers[0].supports_pressure = true;
    e.transducers[0].current.x = x;
    e.transducers[0].current.y = y;
    e.transducers[0].current.pressure = 30;
    e.transducers[0].current.width = 12;
    return e;
}

static void test_layout(void) {
    CHECK(sizeof(vi_report) == 12);
    CHECK(sizeof(vi_report_finger) == 9);
    CHECK(offsetof(vi_report, timestamp_buffer) == 9);
    CHECK(VI_REPORT_CAPACITY == 12 + 9 * 10);
    vi_report_finger f;
    memset(&f, 0, sizeof(f));
    f.x = -4067; f.y = 2603; f.finger = 5; f.state = 7; f.identifier = 15; f.angle = 4;
    const uint8_t* b = (const uint8_t*)&f;
    /* x in bits 0..12, y in bits 13..25, finger 26..28, state 29..31, ... identifier byte 8 low nibble, angle high 3 bits */
    uint32_t word = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    CHECK((word & 0x1FFF) == (uint32_t)(-4067 & 0x1FFF));
    CHECK(((word >> 13) & 0x1FFF) == 2603);
    CHECK(((word >> 26) & 7) == 5);
    CHECK(((word >> 29) & 7) == 7);
    CHECK(b[8] == (0x0F | (4 << 5)));
}

static void test_scale(void) {
    CHECK(vi_scale_coordinate(0, 1000, 8134) == 0);
    CHECK(vi_scale_coordinate(1000, 1000, 8134) == 8134);
    CHECK(vi_scale_coordinate(500, 1000, 8134) == 4067);
    CHECK(vi_scale_coordinate(5000, 1000, 8134) == 8134);              /* beyond the surface is clamped */
    CHECK(vi_scale_coordinate(UINT32_MAX, 1, 8134) == 8134);           /* no overflow */
    CHECK(vi_scale_coordinate(UINT32_MAX, UINT32_MAX, 8134) == 8134);
    CHECK(vi_scale_coordinate(1, UINT32_MAX, 8134) == 0);
}

static void test_one_finger(void) {
    uint8_t* buffer = calloc(1, VI_REPORT_CAPACITY);
    vi_simulator sim; memset(&sim, 0, sizeof(sim));
    sink_t* sink = calloc(1, sizeof(*sink)); sink->buffer = buffer;
    vi_report_ops ops = {sink, send_cb};
    vi_surface surface = {0, 1000, 1000};

    vi_event e = finger_event(500, 500, true);
    vi_construct_report(&sim, (vi_report*)buffer, &e, &surface, 5000000, &ops);
    CHECK(sink->count == 1 && sink->lengths[0] == 21);
    const uint8_t expected_start[21] = {0x02, 0x00, 0, 0, 0, 0, 0, 0x03, 0x31, 0x2C, 0x00, 0x00,
        /* x=0, y=0, finger 2, state START(3) */ 0x00, 0x00, 0x00, (uint8_t)((2 << 2) | (3 << 5)) , 12, 12, 12, 30, 0x01 | (4 << 5)};
    /* byte 15 packs finger (bits 26-28 -> byte 3 bits 2-4) and state (bits 29-31 -> byte 3 bits 5-7) */
    CHECK(memcmp(sink->copy[0], expected_start, 21) == 0);
    CHECK(sim.touch_active[0]);
    for (size_t i = 0; i < VI_REPORT_CAPACITY; i++) CHECK(buffer[i] == 0);   /* buffer cleared again */

    /* second report of the same touch: state ACTIVE, timestamp 6 ms */
    sink->count = 0;
    vi_construct_report(&sim, (vi_report*)buffer, &e, &surface, 6000000, &ops);
    CHECK(sink->count == 1);
    CHECK((sink->copy[0][15] >> 5) == VI_TOUCH_STATE_ACTIVE);
    CHECK(sink->copy[0][9] == ((6 << 3) | 4));

    /* lift: state STOP, then the three closing reports */
    sink->count = 0;
    vi_event up = finger_event(500, 500, false);
    vi_construct_report(&sim, (vi_report*)buffer, &up, &surface, 7000000, &ops);
    CHECK(sink->count == 4);
    CHECK(sink->lengths[0] == 21 && sink->lengths[1] == 21 && sink->lengths[2] == 21 && sink->lengths[3] == 12);
    CHECK((sink->copy[0][15] >> 5) == VI_TOUCH_STATE_STOP);
    CHECK(sink->copy[0][7] == 0x02);                                          /* nothing touching */
    CHECK(sink->copy[1][9] == (uint8_t)(((7 + 10) << 3) | 4));                /* +10 ms */
    CHECK((sink->copy[2][15] >> 5) == VI_TOUCH_STATE_INACTIVE);
    CHECK(sink->copy[3][9] == (uint8_t)(((7 + 20) << 3) | 4));                /* +20 ms */
    CHECK(!sim.touch_active[0]);
    free(buffer); free(sink);
}

static void test_edge_cases(void) {
    uint8_t* buffer = calloc(1, VI_REPORT_CAPACITY);
    vi_simulator sim; memset(&sim, 0, sizeof(sim));
    sink_t* sink = calloc(1, sizeof(*sink)); sink->buffer = buffer;
    vi_report_ops ops = {sink, send_cb};

    /* a surface of size 0 sends nothing and leaves a cleared header */
    vi_surface zero = {0, 0, 1000};
    vi_event e = finger_event(10, 10, true);
    vi_construct_report(&sim, (vi_report*)buffer, &e, &zero, 0, &ops);
    CHECK(sink->count == 0);
    for (size_t i = 0; i < sizeof(vi_report); i++) CHECK(buffer[i] == 0);

    /* a contact count beyond the transducers is limited */
    vi_surface surface = {0, 1000, 1000};
    e.contact_count = 255;
    for (int i = 0; i < VI_MAX_TRANSDUCERS; i++) { e.transducers[i] = e.transducers[0]; e.transducers[i].secondary_id = i; }
    vi_construct_report(&sim, (vi_report*)buffer, &e, &surface, 0, &ops);
    CHECK(sink->count == 1 && sink->lengths[0] == VI_REPORT_CAPACITY);

    /* styluses and invalid transducers take no room in the report */
    sink->count = 0;
    memset(&sim, 0, sizeof(sim));
    e.contact_count = 3;
    e.transducers[0].type = VI_TRANSDUCER_STYLUS;
    e.transducers[1].is_valid = false;
    vi_construct_report(&sim, (vi_report*)buffer, &e, &surface, 0, &ops);
    CHECK(sink->count == 1 && sink->lengths[0] == 12 + 9);
    CHECK((sink->copy[0][12 + 3] >> 5) == VI_TOUCH_STATE_START);
    CHECK((sink->copy[0][12 + 8] & 0x0F) == 3);                       /* the third contact, id 2 */

    /* a touch at the top left corner of the sensor reading (x 0, y max) is a glitch and is not sent while touching */
    sink->count = 0;
    memset(&sim, 0, sizeof(sim));
    vi_event glitch = finger_event(0, 1000, true);
    vi_construct_report(&sim, (vi_report*)buffer, &glitch, &surface, 0, &ops);
    CHECK(sink->count == 0);
    CHECK(!sim.touch_active[0]);                                      /* the dropped touch has not started */

    /* rotation: 90 degrees swaps the axes and inverts x */
    sink->count = 0;
    memset(&sim, 0, sizeof(sim));
    vi_surface rotated = {VI_TRANSFORM_SWAP_AXES | VI_TRANSFORM_INVERT_X, 1000, 2000};
    vi_event r = finger_event(0, 500, true);
    vi_construct_report(&sim, (vi_report*)buffer, &r, &rotated, 0, &ops);
    CHECK(sink->count == 1);
    /* x = 8134 - scale(y 500 of 2000 -> 8134) = 8134 - 2033 = 6101 -> 6101-4067 = 2034 */
    vi_report_finger f; memcpy(&f, sink->copy[0] + 12, sizeof(f));
    CHECK(f.x == 6101 - 4067);
    CHECK(f.y == -(0 - 2603));
    free(buffer); free(sink);
}

static void test_feature_replies(void) {
    uint8_t out[VI_FEATURE_REPLY_CAPACITY];
    CHECK(vi_build_feature_reply(0xD1, 0, 0, 0, out, 95) == 0);        /* too small a buffer */
    CHECK(vi_build_feature_reply(0xD1, 0, 0, 0, out, sizeof(out)) == 2 && out[0] == 0xD1 && out[1] == 0x81);
    CHECK(vi_build_feature_reply(0x42, 0, 0, 0, out, sizeof(out)) == 0);
    CHECK(vi_build_feature_reply(0xD9, 0, 1560, 1104, out, sizeof(out)) == 17);
    CHECK(out[1] == 0x18 && out[2] == 0x06 && out[5] == 0x50 && out[6] == 0x04);
    CHECK(vi_build_feature_reply(0x1, 0x1D1, 0, 0, out, sizeof(out)) == 5 && out[1] == 0xD1);
    CHECK(vi_build_feature_reply(0x1, 0x1EE, 0, 0, out, sizeof(out)) == 0);     /* unknown request */
    CHECK(vi_build_feature_reply(0xDB, 0, 1, 2, out, sizeof(out)) == 4 + 2 + 2 + 13 + 2 + 16 + 2 + 7 + 2 + 17 + 5);
    CHECK(VI_FEATURE_REPLY_CAPACITY >= 4 + 2 + 2 + 13 + 2 + 16 + 2 + 7 + 2 + 17 + 5);
}

typedef struct { int n; int dx[8], dy[8], buttons[8]; int scroll[8]; short a[8], b[8]; } tp_sink;
static void tp_rel(void* c, int dx, int dy, int buttons, uint64_t ts) { (void)ts; tp_sink* s = c; s->scroll[s->n] = 0; s->dx[s->n] = dx; s->dy[s->n] = dy; s->buttons[s->n++] = buttons; }
static void tp_scr(void* c, short a, short b, short d, uint64_t ts) { (void)d; (void)ts; tp_sink* s = c; s->scroll[s->n] = 1; s->a[s->n] = a; s->b[s->n++] = b; }

static void test_trackpoint(void) {
    vi_trackpoint_config cfg; vi_trackpoint_defaults(&cfg);
    CHECK(cfg.mult_x == 1 && cfg.div_y == 1 && cfg.scroll_div_x == 1 && cfg.deadzone == 1);
    vi_trackpoint_state st = {VI_MIDDLE_NOT_PRESSED};
    tp_sink s; memset(&s, 0, sizeof(s));
    vi_trackpoint_ops ops = {&s, tp_rel, tp_scr};

    vi_trackpoint_packet move = {1, 5, -7, 1};
    vi_trackpoint_report_packet(&st, &cfg, &move, &ops);
    CHECK(s.n == 1 && !s.scroll[0] && s.dx[0] == 4 && s.dy[0] == -6 && s.buttons[0] == 1);   /* dead zone 1 */

    /* middle click: a press is held back, the release sends the click and then the movement report */
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet press = {2, 0, 0, 4}, release = {3, 0, 0, 0};
    vi_trackpoint_report_packet(&st, &cfg, &press, &ops);
    CHECK(s.n == 1 && s.buttons[0] == 0);
    vi_trackpoint_report_packet(&st, &cfg, &release, &ops);
    CHECK(s.n == 3 && s.buttons[1] == 4 && s.buttons[2] == 0);
    CHECK(st.middle == VI_MIDDLE_NOT_PRESSED);

    /* middle button plus movement scrolls; vertical movement is axis 1 */
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet scroll = {4, 3, 9, 4};
    vi_trackpoint_report_packet(&st, &cfg, &scroll, &ops);
    CHECK(s.n == 1 && s.scroll[0] && s.a[0] == 8 && s.b[0] == 2);
    CHECK(st.middle == VI_MIDDLE_SCROLLED);
    vi_trackpoint_report_packet(&st, &cfg, &release, &ops);
    CHECK(st.middle == VI_MIDDLE_NOT_PRESSED);

    /* huge multipliers saturate instead of wrapping */
    vi_trackpoint_config big = cfg; big.mult_x = INT32_MAX; big.scroll_mult_y = INT16_MAX; big.deadzone = 0;
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet fast = {5, INT32_MAX, INT32_MIN, 0};
    vi_trackpoint_report_packet(&st, &big, &fast, &ops);
    CHECK(s.dx[0] == INT32_MAX && s.dy[0] == INT32_MIN);
    st.middle = VI_MIDDLE_SCROLLED;
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet fast_scroll = {6, 1000, -1000, 4};
    vi_trackpoint_report_packet(&st, &big, &fast_scroll, &ops);
    CHECK(s.scroll[0] && s.a[0] == INT16_MIN && s.b[0] == 1000);

    /* the largest value that still fits is not clamped */
    big.mult_x = 1; big.deadzone = 0;
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet fits = {8, INT32_MAX - 1, 0, 0};
    st.middle = VI_MIDDLE_NOT_PRESSED;
    vi_trackpoint_report_packet(&st, &big, &fits, &ops);
    CHECK(s.dx[0] == INT32_MAX - 1);

    /* a negative dead zone does nothing, INT32_MIN input is fine */
    big.deadzone = -5; st.middle = VI_MIDDLE_NOT_PRESSED;
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet edge = {7, INT32_MIN, 0, 0};
    vi_trackpoint_report_packet(&st, &cfg, &edge, &ops);
    CHECK(s.dx[0] == INT32_MIN + 1);
    vi_trackpoint_report_packet(&st, &big, &edge, &ops);
    CHECK(s.n == 2);

    /* a divisor of 0 behaves like 1 instead of trapping */
    vi_trackpoint_config zero = cfg;
    zero.div_x = zero.div_y = 0; zero.scroll_div_x = zero.scroll_div_y = 0; zero.deadzone = 0;
    st.middle = VI_MIDDLE_NOT_PRESSED;
    memset(&s, 0, sizeof(s));
    vi_trackpoint_packet plain = {9, 5, -7, 0};
    vi_trackpoint_report_packet(&st, &zero, &plain, &ops);
    CHECK(s.n == 1 && s.dx[0] == 5 && s.dy[0] == -7);
    vi_trackpoint_packet hold = {10, 0, 0, 4}, wheel = {11, 3, 9, 4};
    vi_trackpoint_report_packet(&st, &zero, &hold, &ops);
    vi_trackpoint_report_packet(&st, &zero, &wheel, &ops);
    CHECK(s.n == 3 && s.scroll[2] == 1 && s.a[2] == 9 && s.b[2] == 3);
}

int main(void) {
    test_layout();
    test_scale();
    test_one_finger();
    test_edge_cases();
    test_feature_replies();
    test_trackpoint();
    printf("core unit: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
