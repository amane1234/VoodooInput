/* Fuzz target for the C core. LLVMFuzzerTestOneInput() works with libFuzzer; the main() below replays files or random
 * inputs, because Apple clang ships no libFuzzer. Build with -DFUZZ_REPLAY_ONLY (the Makefile does). */
#include "../VoodooInput/VoodooInputCore/VoodooInputCore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ignore_send(void* context, size_t length) {
    /* touch every byte that would go out so ASan checks the whole length */
    const uint8_t* p = context;
    volatile uint8_t sum = 0;
    for (size_t i = 0; i < length; i++) sum += p[i];
}
static void ignore_rel(void* c, int a, int b, int d, uint64_t t) { (void)c; (void)a; (void)b; (void)d; (void)t; }
static void ignore_scr(void* c, short a, short b, short d, uint64_t t) { (void)c; (void)a; (void)b; (void)d; (void)t; }

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    /* layout of the input: surface (9 bytes), relative ns (8), the rest is the event, then trackpoint and feature input */
    uint8_t head[17] = {0};
    memcpy(head, data, size < sizeof(head) ? size : sizeof(head));
    vi_surface surface;
    surface.transform = head[0];
    memcpy(&surface.logical_max_x, head + 1, 4);
    memcpy(&surface.logical_max_y, head + 5, 4);
    uint64_t relative_ns;
    memcpy(&relative_ns, head + 9, 8);

    vi_event event;
    memset(&event, 0, sizeof(event));
    if (size > sizeof(head)) {
        size_t n = size - sizeof(head);
        memcpy(&event, data + sizeof(head), n < sizeof(event) ? n : sizeof(event));
    }
    /* bools come from C++ and are always 0 or 1 */
    for (int i = 0; i < VI_MAX_TRANSDUCERS; i++) {
        vi_transducer* t = &event.transducers[i];
        t->is_valid = !!*(uint8_t*)&t->is_valid;
        t->is_physical_button_down = !!*(uint8_t*)&t->is_physical_button_down;
        t->is_transducer_active = !!*(uint8_t*)&t->is_transducer_active;
        t->supports_pressure = !!*(uint8_t*)&t->supports_pressure;
    }

    /* exactly the capacity: any write beyond it is caught */
    uint8_t* report = calloc(1, VI_REPORT_CAPACITY);
    vi_simulator sim;
    memset(&sim, 0, sizeof(sim));
    vi_report_ops ops = {report, ignore_send};
    for (int round = 0; round < 3; round++)
        vi_construct_report(&sim, (vi_report*)report, &event, &surface, relative_ns + round * 7000000, &ops);
    free(report);

    uint8_t* reply = malloc(VI_FEATURE_REPLY_CAPACITY);
    for (int id = 0; id < 256; id++) {
        size_t n = vi_build_feature_reply((uint8_t)id, (uint16_t)(0x100 | head[0]), surface.logical_max_x, surface.logical_max_y, reply, VI_FEATURE_REPLY_CAPACITY);
        if (n > VI_FEATURE_REPLY_CAPACITY) abort();
    }
    free(reply);

    vi_trackpoint_config cfg;
    vi_trackpoint_defaults(&cfg);
    if (size >= 40) {
        memcpy(&cfg, data + size - 40, sizeof(cfg) < 40 ? sizeof(cfg) : 40);
        /* the driver never lets a divisor be 0 */
        if (!cfg.div_x) cfg.div_x = 1;
        if (!cfg.div_y) cfg.div_y = 1;
        if (!cfg.scroll_div_x) cfg.scroll_div_x = 1;
        if (!cfg.scroll_div_y) cfg.scroll_div_y = 1;
    }
    vi_trackpoint_state st = {VI_MIDDLE_NOT_PRESSED};
    vi_trackpoint_ops tops = {NULL, ignore_rel, ignore_scr};
    for (size_t i = 0; i + 12 <= size && i < 120; i += 12) {
        vi_trackpoint_packet p = {i, 0, 0, 0};
        memcpy(&p.dx, data + i, 4); memcpy(&p.dy, data + i + 4, 4); memcpy(&p.buttons, data + i + 8, 4);
        vi_trackpoint_report_packet(&st, &cfg, &p, &tops);
    }
    return 0;
}

#ifdef FUZZ_REPLAY_ONLY
int main(int argc, char** argv) {
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            FILE* f = fopen(argv[i], "rb");
            if (!f) { perror(argv[i]); return 1; }
            static uint8_t buf[1 << 16];
            size_t n = fread(buf, 1, sizeof(buf), f);
            fclose(f);
            LLVMFuzzerTestOneInput(buf, n);
        }
        return 0;
    }
    unsigned long runs = 100000;
    srand(12345);
    static uint8_t buf[1024];
    for (unsigned long r = 0; r < runs; r++) {
        size_t n = (size_t)(rand() % sizeof(buf));
        int mode = rand() % 4;
        for (size_t i = 0; i < n; i++) buf[i] = mode == 0 ? (uint8_t)rand() : mode == 1 ? (uint8_t)(rand() % 3 ? 0 : rand()) : mode == 2 ? (uint8_t)(rand() & 1 ? 0xFF : 0) : (uint8_t)(rand() % 16);
        LLVMFuzzerTestOneInput(buf, n);
    }
    printf("fuzz replay: %lu inputs\n", runs);
    return 0;
}
#endif
