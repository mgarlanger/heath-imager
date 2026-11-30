# Test suite for the heath-imager libraries.
#
#   make -C src/test                 build output/h17_tests
#   make -C src/test check           build and run (unit tests; sample tests skip)
#   make -C src/test check SAMPLES=/path/to/disks
#                                    also run the sample-image tests
#   make -C src/test check SAMPLES=... SAMPLE_LIMIT=0
#                                    use every sample image (slow)
#   make -C src/test check SAMPLES=... SAMPLE_TIMEOUT=60
#                                    seconds per image before it is killed as hung (0 = none)
#
# The tests only link h17disk.a and the hardware-free objects of fc5025lib.a,
# so libusb, GTK and the FC5025 are not needed.

CXX        = g++

OUTPUT_DIR  = ../../output/test/
OUTPUT_PROG = ../../output/
LIB_DIR     = $(OUTPUT_PROG)libs/

TEST_PROG  = $(OUTPUT_PROG)h17_tests

CXXFLAGS   = -I../libs -Wall -Werror -O0 -g -std=c++17 -DTEST_SOURCE_DIR=\"$(abspath .)\"
DEPFLAGS   = -MMD -MP

FC5025_A   = $(LIB_DIR)fc5025lib.a
H17DISK_A  = $(LIB_DIR)h17disk.a

SRCS       = test_main.cpp test_util.cpp \
             test_disk_util.cpp test_decode.cpp test_sector_decode.cpp \
             test_h17disk_format.cpp test_samples.cpp
OBJS       = $(addprefix $(OUTPUT_DIR), $(SRCS:.cpp=.o))
DEPS       = $(OBJS:.o=.d)

SAMPLE_LIMIT ?= 12
SAMPLE_TIMEOUT ?= 30

dummy_build_folder := $(shell mkdir -p $(OUTPUT_DIR))

.PHONY: all check clean libs

all: $(TEST_PROG)

libs:
	$(MAKE) -C ../libs

$(FC5025_A) $(H17DISK_A): libs

# fc5025lib.a before h17disk.a: heath_hs_decode/decode reference disk_util in h17disk.a
$(TEST_PROG): $(OBJS) $(FC5025_A) $(H17DISK_A)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(FC5025_A) $(H17DISK_A)

$(OUTPUT_DIR)%.o: %.cpp
	$(CXX) $(DEPFLAGS) $(CXXFLAGS) -c $< -o $@

check: $(TEST_PROG)
	H17_SAMPLES="$(SAMPLES)" H17_SAMPLE_LIMIT="$(SAMPLE_LIMIT)" H17_SAMPLE_TIMEOUT="$(SAMPLE_TIMEOUT)" $(TEST_PROG) $(TESTS)

clean:
	rm -f $(OBJS) $(DEPS) $(TEST_PROG)

-include $(DEPS)
