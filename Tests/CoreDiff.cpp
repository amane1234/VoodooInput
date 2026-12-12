// Differential test: the C core against the code it replaced (Reference.hpp), on random scenarios.
#include "Reference.hpp"
extern "C" {
#include "../VoodooInput/VoodooInputCore/VoodooInputCore.h"
}
#include <cstdio>
#include <cstdlib>
#include <random>

static_assert(sizeof(VoodooInputTransducer) == sizeof(vi_transducer), "transducer layout");
static_assert(sizeof(VoodooInputEvent) == sizeof(vi_event), "event layout");
static_assert(offsetof(VoodooInputEvent, transducers) == offsetof(vi_event, transducers), "event layout");
static_assert(offsetof(VoodooInputTransducer, isValid) == offsetof(vi_transducer, is_valid), "transducer layout");
static_assert(offsetof(VoodooInputTransducer, currentCoordinates) == offsetof(vi_transducer, current), "transducer layout");
static_assert(offsetof(VoodooInputTransducer, maxPressure) == offsetof(vi_transducer, max_pressure), "transducer layout");
static_assert(sizeof(MAGIC_TRACKPAD_INPUT_REPORT) == sizeof(vi_report), "report layout");
static_assert(sizeof(MAGIC_TRACKPAD_INPUT_REPORT_FINGER) == sizeof(vi_report_finger), "finger layout");
static_assert(sizeof(TrackpointReport) == sizeof(vi_trackpoint_packet), "packet layout");

static std::mt19937_64 rng(0x564f4f444f4f);
static uint64_t rnd(uint64_t n) { return n ? rng() % n : 0; }
static int failures = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; if (failures < 20) { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } } while (0)

struct Sink { std::vector<std::vector<uint8_t>> sent; uint8_t* buffer; };
static void sink_send(void* context, size_t length) {
    Sink* s = static_cast<Sink*>(context);
    s->sent.emplace_back(s->buffer, s->buffer + length);
}

static uint32_t coordinate(uint32_t logical_max) {
    switch (rnd(8)) {
        case 0: return 0;
        case 1: return logical_max;
        case 2: return logical_max ? logical_max - 1 : 0;
        case 3: return (uint32_t)rng();                      // far beyond the surface
        case 4: return logical_max + (uint32_t)rnd(50);
        default: return logical_max ? (uint32_t)rnd(logical_max + 1) : 0;
    }
}

static void randomize(VoodooInputEvent& e, uint32_t lmx, uint32_t lmy, bool allow_large_count) {
    memset(&e, 0, sizeof(e));
    e.contact_count = allow_large_count && rnd(6) == 0 ? (uint8_t)rng() : (uint8_t)rnd(VOODOO_INPUT_MAX_TRANSDUCERS + 1);
    for (auto& t : e.transducers) {
        t.isValid = rnd(10) != 0;
        t.type = rnd(6) == 0 ? STYLUS : FINGER;
        t.secondaryId = rnd(4) == 0 ? (uint32_t)rng() : (uint32_t)rnd(6);
        t.fingerType = (MT2FingerType)rnd(8);
        t.isTransducerActive = rnd(3) != 0;
        t.isPhysicalButtonDown = rnd(8) == 0;
        t.supportsPressure = rnd(2);
        t.currentCoordinates.x = coordinate(lmx);
        t.currentCoordinates.y = coordinate(lmy);
        t.currentCoordinates.pressure = (uint8_t)rng();
        t.currentCoordinates.width = (uint8_t)rng();
    }
}

static void test_reports() {
    const int scenarios = 3000;
    for (int s = 0; s < scenarios; s++) {
        FakeEngine eng;
        eng.logical_max_x = rnd(12) == 0 ? 0 : (uint32_t)(1 + rnd(rnd(3) ? 5000 : 0x7fffffff));
        eng.logical_max_y = rnd(12) == 0 ? 0 : (uint32_t)(1 + rnd(rnd(3) ? 5000 : 0x7fffffff));
        eng.transform = rnd(3) == 0 ? (uint8_t)rnd(256) : (uint8_t)rnd(8);
        RefSimulator ref;
        ref.engine = &eng;
        ref.start_timestamp = rnd(1000000000);

        vi_simulator sim;
        memset(&sim, 0, sizeof(sim));
        // the report buffer is exactly the capacity so ASan sees any write beyond it
        uint8_t* buffer = (uint8_t*)calloc(1, VI_REPORT_CAPACITY);
        Sink sink; sink.buffer = buffer;
        vi_report_ops ops = {&sink, sink_send};

        for (int step = 0; step < 40; step++) {
            VoodooInputEvent e;
            randomize(e, eng.logical_max_x, eng.logical_max_y, true);
            e.timestamp = ref.start_timestamp + (rnd(5) == 0 ? rng() >> rnd(40) : rnd(100000000000ull));
            if (rnd(30) == 0) e.timestamp = ref.start_timestamp - rnd(1000); // before the start: wraps in both
            if (rnd(7) == 0) { eng.transform = (uint8_t)rnd(8); }

            ref.sent.clear(); sink.sent.clear();
            ref.constructReportGated(e);
            vi_surface surface = {eng.transform, eng.logical_max_x, eng.logical_max_y};
            vi_construct_report(&sim, (vi_report*)buffer, (const vi_event*)&e, &surface, e.timestamp - ref.start_timestamp, &ops);

            CHECK(ref.sent == sink.sent, "scenario %d step %d: %zu vs %zu reports", s, step, ref.sent.size(), sink.sent.size());
            CHECK(memcmp(ref.storage, buffer, VI_REPORT_CAPACITY) == 0, "scenario %d step %d: report buffer differs afterwards", s, step);
            for (int k = 0; k < 15; k++) CHECK(ref.touch_active[k] == sim.touch_active[k], "touch slot %d", k);
        }
        free(buffer);
    }
    printf("reports: %d scenarios x 40 events identical\n", scenarios);
}

static void test_feature_replies() {
    int compared = 0;
    const uint32_t sizes[][2] = {{0, 0}, {1560, 1104}, {0xFFFF, 0xFFFF}, {0x12345678, 0x9ABCDEF0}, {1, 65536}};
    for (auto& sz : sizes) {
        FakeEngine eng; eng.physical_max_x = sz[0]; eng.physical_max_y = sz[1];
        for (int request = 0; request < 256; request += (request < 0x100 ? 1 : 1)) {
            RefSimulator ref; ref.engine = &eng; ref.feature_request = (uint16_t)(0x100 | request);
            for (int id = 0; id < 256; id++) {
                for (size_t capacity : {(size_t)0, (size_t)95, (size_t)96, (size_t)200}) {
                    uint8_t a[200], b[200];
                    memset(a, 0xAA, sizeof(a)); memset(b, 0xAA, sizeof(b));
                    size_t la = ref.buildFeatureReply((uint8_t)id, a, capacity);
                    // a heap buffer of exactly the capacity (at least 1) lets ASan see an overrun
                    uint8_t* heap = (uint8_t*)malloc(capacity ? capacity : 1);
                    memset(heap, 0xAA, capacity);
                    size_t lb = vi_build_feature_reply((uint8_t)id, (uint16_t)(0x100 | request), sz[0], sz[1], heap, capacity);
                    memcpy(b, heap, capacity); free(heap);
                    CHECK(la == lb && memcmp(a, b, sizeof(a) < capacity ? sizeof(a) : capacity) == 0, "id %02x request %02x capacity %zu: %zu vs %zu", id, request, capacity, la, lb);
                    CHECK(lb <= VI_FEATURE_REPLY_CAPACITY, "reply too long");
                    compared++;
                }
            }
        }
    }
    printf("feature replies: %d compared identical\n", compared);
}

struct TpSink { std::vector<RefTrackpoint::Event> events; };
static void tp_relative(void* c, int dx, int dy, int buttons, uint64_t ts) { static_cast<TpSink*>(c)->events.push_back({false, dx, dy, buttons, ts}); }
static void tp_scroll(void* c, short a, short b, short d, uint64_t ts) { static_cast<TpSink*>(c)->events.push_back({true, a, b, d, ts}); }

static void test_trackpoint() {
    const int scenarios = 4000;
    for (int s = 0; s < scenarios; s++) {
        RefTrackpoint ref;
        vi_trackpoint_config cfg; vi_trackpoint_defaults(&cfg);
        vi_trackpoint_state st = {VI_MIDDLE_NOT_PRESSED};
        auto nz = [&](int64_t range) { int64_t x = (int64_t)rnd(2 * range + 1) - range; return x ? x : 1; };
        if (rnd(4)) {
            ref.trackpointMultX = (int)nz(40); ref.trackpointMultY = (int)nz(40);
            ref.trackpointDivX = (int)nz(40); ref.trackpointDivY = (int)nz(40);
            ref.trackpointScrollMultX = (short)nz(40); ref.trackpointScrollMultY = (short)nz(40);
            ref.trackpointScrollDivX = (short)nz(40); ref.trackpointScrollDivY = (short)nz(40);
            ref.trackpointDeadzone = (int)((int64_t)rnd(30) - 5);
        }
        cfg.mult_x = ref.trackpointMultX; cfg.mult_y = ref.trackpointMultY; cfg.div_x = ref.trackpointDivX; cfg.div_y = ref.trackpointDivY;
        cfg.scroll_mult_x = ref.trackpointScrollMultX; cfg.scroll_mult_y = ref.trackpointScrollMultY;
        cfg.scroll_div_x = ref.trackpointScrollDivX; cfg.scroll_div_y = ref.trackpointScrollDivY;
        cfg.deadzone = ref.trackpointDeadzone;
        TpSink sink; vi_trackpoint_ops ops = {&sink, tp_relative, tp_scroll};
        for (int step = 0; step < 60; step++) {
            TrackpointReport r;
            r.timestamp = rng();
            int64_t range = rnd(4) == 0 ? 20000 : 60;
            r.dx = (SInt32)((int64_t)rnd(2 * range + 1) - range);
            r.dy = (SInt32)((int64_t)rnd(2 * range + 1) - range);
            r.buttons = rnd(5) == 0 ? (uint32_t)rng() : (uint32_t)rnd(8);
            ref.events.clear(); sink.events.clear();
            ref.reportPacket(r);
            vi_trackpoint_packet p = {r.timestamp, r.dx, r.dy, r.buttons};
            vi_trackpoint_report_packet(&st, &cfg, &p, &ops);
            CHECK(ref.events == sink.events, "scenario %d step %d: %zu vs %zu events", s, step, ref.events.size(), sink.events.size());
            CHECK((int)ref.middleBtnState == (int)st.middle, "middle state");
        }
    }
    printf("trackpoint: %d scenarios x 60 packets identical\n", scenarios);
}

int main() {
    test_reports();
    test_feature_replies();
    test_trackpoint();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
