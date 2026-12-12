CC ?= clang
CXX ?= clang++
CORE = ../VoodooInput/VoodooInputCore/VoodooInputCore.c
SAN = -fsanitize=address,undefined -fno-sanitize-recover=undefined -g -O1
CFLAGS = -std=c11 -Wall -Wextra -Werror $(SAN)
CXXFLAGS = -std=c++14 -Wall -Wextra -Werror -Wno-gnu-zero-variadic-macro-arguments $(SAN)
BUILD = build

.PHONY: test clean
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

clean:
	rm -rf $(BUILD)
