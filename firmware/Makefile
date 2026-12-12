TARGET = KaliSmash
CPP_SOURCES = main.cpp
LIBDAISY_DIR ?= $(HOME)/dev/libDaisy
GCC_PATH ?= $(HOME)/dev/toolchains/arm-gnu-toolchain-14.2.rel1-darwin-arm64-arm-none-eabi/bin
OPT = -O2
APP_TYPE ?= BOOT_SRAM
LDSCRIPT = kali_sram.lds
CPPFLAGS += -I../dsp
# make DIAG=1: diagnostic build that reports the chain's internal state over USB serial (not for release)
ifeq ($(DIAG),1)
C_DEFS += -DKS_DEBUG
endif
SYSTEM_FILES_DIR = $(LIBDAISY_DIR)/core
include $(SYSTEM_FILES_DIR)/Makefile
