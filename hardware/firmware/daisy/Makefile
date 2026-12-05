# elsewhere on a Daisy Seed. builds and links (2026-12-05: libDaisy 03fa8c5, Arm GNU Toolchain 15.3.rel2);
# it has not yet run on a board.
#
# needs a built libDaisy checkout (`make -C $(LIBDAISY_DIR)`) and the full Arm GNU toolchain on the PATH.
# the Homebrew arm-none-eabi-gcc formula ships without a C library and will not do; here the toolchain
# is unpacked at ~/Developer/arm-gnu-toolchain/15.3.rel2:
#   export PATH=$HOME/Developer/arm-gnu-toolchain/15.3.rel2/bin:$PATH
#
#   make                     build/elsewhere.bin
#   make program-boot        once, through the Seed's micro-USB: put the extdfu bootloader on it (hold BOOT, tap RESET first)
#   make update              send the app through the box's USB-C: run it, THEN switch the box on. it waits for the box to appear.
#                            (the bootloader listens for 2 s after power-on; or switch on with the dub button in and density
#                            fully left, and it listens until it is given something)
#   make program-dfu         the same without the waiting: must be started inside those 2 s
#   make LOG=1               a build that prints its load and render times on the Seed's micro-USB serial port, for the bench
TARGET = elsewhere
LIBDAISY_DIR ?= $(HOME)/Developer/libDaisy

# the generated voices are about 2 MB of code; the STM32H750 has 128 KB of flash of its own and
# BOOT_SRAM holds 480 KB. so the app lives in the Seed's 8 MB QSPI flash and the Daisy bootloader starts it.
APP_TYPE = BOOT_QSPI

# the box is updated through its own USB-C socket, wired to the Seed's second USB port (D29/D30,
# pins 36/37). that needs the bootloader's "extdfu" build; the default one listens on the micro-USB.
# libDaisy's core/Makefile takes the bootloader image from BOOT_BIN. the file name changes with the
# libDaisy version (ls $(LIBDAISY_DIR)/core/dsy_bootloader_*); 2000ms is how long it waits for an update
# after power-on before starting the app.
BOOT_BIN ?= $(LIBDAISY_DIR)/core/dsy_bootloader_v6_4-extdfu-2000ms.bin

CPP_SOURCES = main.cpp ../core/engine.cpp ../core/voices.cpp
C_INCLUDES += -I../core
C_DEFS += -DELS_FASTMATH

# jack sensing on D8 and the speaker voicing, in firmware (PINS.md). on, as the box is wired.
# `make clean && make SPEAKER_SENSE=0` builds without it: D8 untouched, always the stereo mix.
SPEAKER_SENSE ?= 1
C_DEFS += -DSPEAKER_SENSE=$(SPEAKER_SENSE)
LOG ?= 0
C_DEFS += -DELS_LOG=$(LOG)
CPP_STANDARD = -std=gnu++17
OPT = -O2

SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile

# -w: wait for the bootloader to appear on USB, so this can be started before the box is switched on
update: $(BUILD_DIR)/$(TARGET_BIN)
	dfu-util -w -a 0 -s $(QSPI_ADDRESS):leave -D $(BUILD_DIR)/$(TARGET_BIN) -d ,0483:$(DAISY_PID)
.PHONY: update
