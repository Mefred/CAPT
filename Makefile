CXX ?= g++
CXXFLAGS ?= -O3 -g -std=c++20 -Wall -Wextra -Wpedantic -ffp-contract=off -fno-math-errno
CPPFLAGS += -Iinclude
HEADERS := $(wildcard include/capt/*.hpp)
all: build/capt build/libcapt.so
build:
	mkdir -p build
build/capt: src/main.cpp src/device.hpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ -ldl -pthread
build/libcapt.so: src/calibration.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fPIC -shared $< -o $@
build/tests: tests/tests.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ -pthread
test: all build/tests
	build/tests
	OPENBLAS_NUM_THREADS=1 python3 tests/integration.py
	OPENBLAS_NUM_THREADS=1 python3 -m unittest discover -s tests -p quality.py
atlas: build/capt
	build/capt atlas build/full.atlas 32768
.PHONY: all test atlas
build/stress: tools/stress.cpp $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ -pthread

demo: all
	python3 tools/drive.py examples/trajectory.json build/trajectory.capt
	build/capt render build/trajectory.capt build/trajectory.wav
	python3 tools/drive.py examples/held.json build/held.capt
	build/capt render build/held.capt build/held.wav
	cp examples/enrollment.json build/enrollment.json
	OPENBLAS_NUM_THREADS=1 python3 tools/enroll.py build/enrollment.json build/demo.voice
	python3 tools/drive.py examples/trajectory.json build/trajectory.capt --factorial build/demo.voice
	build/capt analyze build/trajectory.wav build/demo.capt --trace build/demo.private.csv
	build/capt render build/demo.capt build/demo.wav --profile build/demo.voice
	python3 tools/evaluate.py compare build/trajectory.wav build/demo.wav
	build/capt convert build/held.wav build/held-demo.wav --profile build/demo.voice
	python3 tools/evaluate.py compare build/held.wav build/held-demo.wav
.PHONY: demo

player:
	python3 tools/player.py
.PHONY: player
