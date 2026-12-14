CC ?= clang
CXX ?= clang++
CORE = ../VoodooInput/VoodooInputCore/VoodooInputCore.c
SAN = -fsanitize=address,undefined -fno-sanitize-recover=undefined -g -O1
CFLAGS = -std=c11 -Wall -Wextra -Werror $(SAN)
CXXFLAGS = -std=c++14 -Wall -Wextra -Werror -Wno-gnu-zero-variadic-macro-arguments $(SAN)
BUILD = build

RUST_DIR = ../VoodooInputCoreRust
RUST_LIB = $(RUST_DIR)/target/obj/voodoo_input_core.o
RBUILD = build-rust

.PHONY: test test-rust clean
test: $(BUILD)/core_unit $(BUILD)/core_diff $(BUILD)/fuzz_replay
	$(BUILD)/core_unit
	$(BUILD)/core_diff
	$(BUILD)/fuzz_replay

$(BUILD)/core.o: $(CORE) ../VoodooInput/VoodooInputCore/VoodooInputCore.h | $(BUILD)
	$(CC) $(CFLAGS) -c $(CORE) -o $@

$(BUILD)/core_unit: CoreUnit.c $(BUILD)/core.o
	$(CC) $(CFLAGS) CoreUnit.c $(BUILD)/core.o -o $@

$(BUILD)/core_diff: CoreDiff.cpp Reference.hpp $(BUILD)/core.o
	$(CXX) $(CXXFLAGS) CoreDiff.cpp $(BUILD)/core.o -o $@

$(BUILD)/fuzz_replay: Fuzz.c $(BUILD)/core.o
	$(CC) $(CFLAGS) -DFUZZ_REPLAY_ONLY Fuzz.c $(BUILD)/core.o -o $@

$(BUILD):
	mkdir -p $(BUILD)

# The same three tests against the Rust core (VoodooInputCoreRust) instead of VoodooInputCore.c
test-rust: $(RBUILD)/core_unit $(RBUILD)/core_diff $(RBUILD)/fuzz_replay
	$(RBUILD)/core_unit
	$(RBUILD)/core_diff
	$(RBUILD)/fuzz_replay

.PHONY: rust-lib
rust-lib:
	$(RUST_DIR)/build-object.sh

$(RBUILD)/core_unit: CoreUnit.c rust-lib | $(RBUILD)
	$(CC) $(CFLAGS) CoreUnit.c $(RUST_LIB) -o $@

$(RBUILD)/core_diff: CoreDiff.cpp Reference.hpp rust-lib | $(RBUILD)
	$(CXX) $(CXXFLAGS) CoreDiff.cpp $(RUST_LIB) -o $@

$(RBUILD)/fuzz_replay: Fuzz.c rust-lib | $(RBUILD)
	$(CC) $(CFLAGS) -DFUZZ_REPLAY_ONLY Fuzz.c $(RUST_LIB) -o $@

$(RBUILD):
	mkdir -p $(RBUILD)

clean:
	rm -rf $(BUILD) $(RBUILD)
