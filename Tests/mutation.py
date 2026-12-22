#!/usr/bin/env python3
"""Mutation check: every change below to VoodooInputCore.c must make "make test" fail.
A mutation that survives means the tests do not pin that behaviour down.  Run from Tests/:  python3 -I mutation.py"""
import os, shutil, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
core_dir = os.path.join(here, "..", "VoodooInput", "VoodooInputCore")
source = open(os.path.join(core_dir, "VoodooInputCore.c")).read()

# Not listed: changes that cannot alter any result (for example > to >= where both sides give the same value)
MUTATIONS = [
    ("scaled > range ? range : scaled", "scaled > range ? scaled : range"),
    ("0x31; /* Magic */", "0x32; /* Magic */"),
    ("relative_ns / 1000000", "relative_ns / 100000"),
    ("event->contact_count : VI_MAX_TRANSDUCERS;", "event->contact_count : VI_MAX_TRANSDUCERS + 1;"),
    ("if (!transducer->is_valid)", "if (transducer->is_valid)"),
    ("transducer->secondary_id % VI_TOUCH_SLOTS", "transducer->secondary_id % (VI_TOUCH_SLOTS - 1)"),
    ("scaled_x < 1 && scaled_y >= VI_MT2_MAX_Y", "scaled_x < 1 || scaled_y >= VI_MT2_MAX_Y"),
    ("scaled_x = VI_MT2_MAX_X - scaled_x", "scaled_x = VI_MT2_MAX_X - scaled_x - 1"),
    ("scaled_y = VI_MT2_MAX_Y - scaled_y", "scaled_y = scaled_y - VI_MT2_MAX_Y"),
    ("sim->touch_active[touch_id] ? VI_TOUCH_STATE_ACTIVE : VI_TOUCH_STATE_START", "sim->touch_active[touch_id] ? VI_TOUCH_STATE_START : VI_TOUCH_STATE_ACTIVE"),
    ("transducer->is_transducer_active || transducer->is_physical_button_down;", "transducer->is_transducer_active;"),
    ("finger->pressure = 5;", "finger->pressure = 6;"),
    ("finger->pressure = 120;", "finger->pressure = 121;"),
    ("finger->angle = 0x4;", "finger->angle = 0x3;"),
    ("touch_id + 1", "touch_id"),
    ("report->touch_active = input_active ? 0x3 : 0x2;", "report->touch_active = input_active ? 0x2 : 0x3;"),
    ("milli += 10;", "milli += 11;"),
    ("send(ops, sizeof(vi_report));", "send(ops, total_length);"),
    ("memset(sim->touch_active, 0, sizeof(sim->touch_active));", ";"),
    ("memset(report, 0, total_length);", ";"),
    ("report->fingers[finger_count++]", "report->fingers[(finger_count++, i)]"),
    ("memcpy(sim->touch_active, previous_active, sizeof(previous_active));", ";"),
    ("if (!is_error_input_active)", "if (is_error_input_active)"),
    ("capacity < VI_FEATURE_REPLY_CAPACITY", "capacity <= VI_FEATURE_REPLY_CAPACITY"),
    ("APPEND(0xD1, 0x81); /* Family ID */", "APPEND(0xD1, 0x82);"),
    ("case 0xDB: APPEND(0x1, 0xDB, 0x00, 0x49, 0x00)", "case 0xDB: APPEND(0x1, 0xDB, 0x00, 0x48, 0x00)"),
    ("(uint8_t)((height >> 8) & 0xff)", "(uint8_t)((height >> 7) & 0xff)"),
    ("APPEND(0x10, 0x00);", "APPEND(0x11, 0x00);"),
    ("APPEND(0xC8, 0x08);", "APPEND(0xC8, 0x09);"),
    ("value > 0 ? value - deadzone : value + deadzone", "value > 0 ? value + deadzone : value - deadzone"),
    ("value > INT32_MAX", "value >= INT32_MAX - 1"),
    ("(int64_t)dy * config->scroll_mult_y", "(int64_t)dy * config->scroll_mult_x"),
    ("scroll_wheel(ops->context, scroll_y, scroll_x, 0, timestamp)", "scroll_wheel(ops->context, scroll_x, scroll_y, 0, timestamp)"),
    ("(int)(buttons | VI_MIDDLE_MOUSE_MASK), timestamp", "(int)buttons, timestamp"),
    ("} else if (dx || dy) {", "} else if (dx) {"),
    ("buttons &= ~(uint32_t)VI_MIDDLE_MOUSE_MASK;", ";"),
    ("config->deadzone = 1;", "config->deadzone = 0;"),
]

survived = 0
with tempfile.TemporaryDirectory() as work:
    shutil.copy(os.path.join(core_dir, "VoodooInputCore.h"), work)
    for number, (old, new) in enumerate(MUTATIONS, 1):
        if source.count(old) < 1:
            print("mutation %d: pattern not found: %s" % (number, old)); survived += 1; continue
        path = os.path.join(work, "VoodooInputCore.c")
        with open(path, "w") as f:
            f.write(source.replace(old, new, 1))
        result = subprocess.run(["make", "-C", here, "-s", "test", "CORE=" + path, "BUILD=" + os.path.join(work, "b%d" % number),
                                 "CC=" + os.environ.get("CC", "clang"), "CXX=" + os.environ.get("CXX", "clang++")],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if result.returncode == 0:
            print("SURVIVED %d: %s  ->  %s" % (number, old, new)); survived += 1
print("%d mutations, %d survived" % (len(MUTATIONS), survived))
sys.exit(1 if survived else 0)
