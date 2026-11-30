

ifeq ($(OS), Linux)
	ARFLAGS = crf
	CXXFLAGS   = -Wall -Werror -Wno-format-truncation -O0 -std=c++17 -g
else
	# Mac OS X
	ARFLAGS = rcs
	USB_HEADER_DIR = /opt/homebrew/Cellar/libusb-compat/0.1.8/include/
	CXXFLAGS   = -Wall -Werror -O0 -I$(USB_HEADER_DIR) -std=c++17 -g -DGDK_DISABLE_DEPRECATED -DGTK_DISABLE_DEPRECATED -DGSEAL_ENABLE
endif

CXX        = g++

OUTPUT_DIR = ../../output/libs/
DEPFLAGS   = -MMD -MP
_FC5025LIB = fc5025lib.a
FC5025LIB  = $(OUTPUT_DIR)$(_FC5025LIB)
_H17LIB    = h17disk.a
H17LIB     = $(OUTPUT_DIR)$(_H17LIB)
FC5025SRCS = decode.cpp heath_hs_decode.cpp disk.cpp drive.cpp heath_hs.cpp fc5025.cpp 
_FC5025OBJS = $(FC5025SRCS:.cpp=.o)
FC5025OBJS = $(addprefix $(OUTPUT_DIR),$(_FC5025OBJS))
FC5025DEPS = $(FC5025OBJS:.o=.d)
H17SRCS    = h17disk.cpp h17v2disk.cpp h17block.cpp h17v2block.cpp raw_track.cpp raw_sector.cpp sector.cpp track.cpp disk_util.cpp dump.cpp hdos.cpp cpm.cpp
_H17OBJS   = $(H17SRCS:.cpp=.o)
H17OBJS    = $(addprefix $(OUTPUT_DIR),$(_H17OBJS))
H17DEPS    = $(H17OBJS:.o=.d)

dummy_build_folder := $(shell mkdir -p $(OUTPUT_DIR))

.PHONY: clean all docs

all: $(FC5025LIB) $(H17LIB)

$(FC5025LIB): $(FC5025OBJS) 
	$(AR) $(ARFLAGS) $@ $^

$(H17LIB): $(H17OBJS) 
	$(AR) $(ARFLAGS) $@ $^

$(OUTPUT_DIR)%.o: %.cpp $(OUTPUT_DIR)%.d
	$(CXX) $(DEPFLAGS) $(CXXFLAGS) -c $< -o $@

docs: $(FC5025SRCS) $(H17SRCS) 
	doxygen doxy.conf

clean: 
	rm -f $(FC5025OBJS) $(FC5025DEPS) $(FC5025LIB) $(H17OBJS) $(H17DEPS) $(H17LIB)

$(OUTPUT_DIR)%.d: ;

$(FC5025DEPS):

$(H17DEPS):

include $(wildcard $(FC5025DEPS))
include $(wildcard $(H17DEPS))
