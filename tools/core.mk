# Compile the generated banks and the matching portable runtime into one
# archive. The DS platform builds the adapter and links this archive last.
CC := arm-none-eabi-gcc
CXX := arm-none-eabi-g++
AR := arm-none-eabi-gcc-ar
RT := $(SNESDS_RUNTIME)
OUT := build/core
RUNTIME := $(addprefix $(RT)/,$(shell cat $(SNESDS_ROOT)/runtime-sources.txt))
SOURCES := $(RUNTIME) $(wildcard build/gen/*.c)
OBJECTS := $(addprefix $(OUT)/,$(patsubst %.cpp,%.o,$(SOURCES:.c=.o)))
ISA := -mthumb -Os
HOT := src/core/cpu_state.c src/core/call_boundary.c src/core/common_cpu_infra.c \
       src/core/return_boundary.c src/core/paired_tail.c src/runner/runner_ppu_services.c \
       src/snes/ppu.c src/snes/snes.c
$(addprefix $(OUT)/$(RT)/,$(HOT:.c=.o)): ISA := -marm -O2
$(OUT)/build/gen/compact_v2.o: ISA := -mthumb -O2
$(OUT)/build/gen/compact_v2.o: ATTR := -include port/compact_attributes.h
FLAGS = $(ATTR) $(ISA) -mcpu=arm946e-s+nofp -specs=$(BLOCKSDS)/sys/crts/ds_arm9.specs \
        -ffunction-sections -fdata-sections -MMD -MP $(SNESDS_RUNTIME_DEFS) \
        -DSNESRECOMP_ROM_PAGING=1 -Ibuild/gen -I$(SNESDS_ROOT)/include \
        -I$(RT)/include -I$(RT)/src -I$(RT)/src/core -I$(RT)/src/runner \
        -I$(RT)/src/snes -I$(RT)/src/support -I$(RT)/src/snes/accuracy/include

.DEFAULT_GOAL := $(SNESDS_CORE_LIB)
$(SNESDS_CORE_LIB): $(OBJECTS) $(SNESDS_ROOT)/runtime-sources.txt
	@rm -f $@
	@$(AR) rcs $@ $(OBJECTS)

$(OUT)/%.o: %.c tools/core.mk tools/env.sh
	@mkdir -p $(@D)
	@$(CC) $(FLAGS) -std=gnu11 -c $< -o $@

$(OUT)/%.o: %.cpp tools/core.mk tools/env.sh
	@mkdir -p $(@D)
	@$(CXX) $(FLAGS) -std=gnu++20 -fno-exceptions -fno-rtti -c $< -o $@

-include $(OBJECTS:.o=.d)
