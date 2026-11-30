UNAME       := $(shell uname -s)
HOST_ARCH   := $(shell uname -m)

BOOT_CC     := x86_64-w64-mingw32-gcc
BOOT_AS     := x86_64-w64-mingw32-gcc
BOOT_LD     := x86_64-w64-mingw32-ld

ifneq ($(findstring _NT,$(UNAME)),)
HOST_EXEEXT := .exe
# Override ELF_TOOL_PREFIX to select another compatible GNU cross toolchain.
ELF_TOOL_PREFIX ?= x86_64-elf
ELF_CC      := $(ELF_TOOL_PREFIX)-gcc
ELF_AS      := $(ELF_TOOL_PREFIX)-gcc
ELF_LD      := $(ELF_TOOL_PREFIX)-ld
ELF_AR      := $(ELF_TOOL_PREFIX)-ar
ELF_OBJCOPY := $(ELF_TOOL_PREFIX)-objcopy
ELF_NM      := $(ELF_TOOL_PREFIX)-nm
ELF_OBJDUMP := $(ELF_TOOL_PREFIX)-objdump
# Use one MinGW installation for the UEFI compiler and linker. Capture that
# directory before adding another GCC's runtime DLLs to the test PATH.
ifeq ($(origin MANGROVE_UEFI_BIN),undefined)
MANGROVE_UEFI_BIN := $(shell path=$$(command -v "$(BOOT_CC)"); if [ -n "$$path" ]; then dirname "$$path"; fi)
endif
export MANGROVE_UEFI_BIN
ifneq ($(strip $(MANGROVE_UEFI_BIN)),)
UEFI_BIN := $(shell cygpath -u "$(MANGROVE_UEFI_BIN)")
BOOT_CC  := $(UEFI_BIN)/x86_64-w64-mingw32-gcc
BOOT_AS  := $(BOOT_CC)
BOOT_LD  := $(UEFI_BIN)/ld
endif
# A direct host-test Make invocation selects native GCC by target and real
# sanitizer capability. Build-only goals need the ordinary UCRT64 host GCC.
ifneq ($(filter test% check-host-sanitizers check-host-windows-heap,$(MAKECMDGOALS)),)
ifeq ($(MANGROVE_SANITIZER_CC_VALIDATED),1)
override HOST_CC := $(MANGROVE_SANITIZER_CC)
else
override HOST_CC := $(shell MANGROVE_SANITIZER_CC="$(MANGROVE_SANITIZER_CC)" python3 tests/toolchain/windows_sanitizer_cc.py)
MANGROVE_SANITIZER_CC := $(HOST_CC)
MANGROVE_SANITIZER_CC_VALIDATED := 1
endif
ifeq ($(strip $(HOST_CC)),)
$(error No compatible Windows GCC was selected. Install a native x86_64 MinGW-w64 GCC with working ASan and UBSan, or set MANGROVE_SANITIZER_CC to a compatible gcc.exe. See documentation/development/windows.md.)
endif
export MANGROVE_SANITIZER_CC MANGROVE_SANITIZER_CC_VALIDATED
# Native MinGW test executables may need the selected GCC distribution's
# sanitizer/runtime DLLs. Keep its bin directory in this Make process tree
# even when the compiler was configured by absolute path outside PATH.
export PATH := $(shell dirname "$$(cygpath -u "$(MANGROVE_SANITIZER_CC)")"):$(PATH)
# Windows host qualification has separate ASan/UBSan and reachability-heap
# profiles. The debugger scan cannot inspect GCC ASan's reserved address space.
ifeq ($(MANGROVE_WINDOWS_TEST_PROFILE),heap)
override MANGROVE_SANITIZER_FLAGS := -fsanitize=undefined -fno-sanitize-recover=all
override MANGROVE_SANITIZER_NAME := undefined
else
override MANGROVE_SANITIZER_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=all
override MANGROVE_SANITIZER_NAME := address,undefined
endif
export MANGROVE_SANITIZER_FLAGS MANGROVE_SANITIZER_NAME
else
HOST_CC     := gcc
endif
HOST_WCHAR_FLAGS := -DMANGROVE_WCHAR_TYPE=int -DMANGROVE_WINT_TYPE=__UINT32_TYPE__
HOST_UNICODE_STRING_LIB :=
HOST_LINE_EDITOR_STRING_LIB :=
HOST_LINE_EDITOR_STUBS := tests/terminal/line_editor_test_stubs.c
HOST_ASSERT_SOURCE := libc/src/assert.c
HOST_LINE_EDITOR_ASSERT_LIB := $(HOST_ASSERT_SOURCE)
HOST_REED_TEST_FLAGS := -Wl,--gc-sections -Wl,--wrap=malloc
HOST_SHOOT_CONFIG_STRING_LIB :=
HOST_THREAD_FLAGS :=
HOST_KERNEL_INCLUDES := -idirafter kernel/include
HOST_LIBC_INCLUDE_FLAGS := -Iinclude -idirafter libc/include
FSSTRESS_HOST_ADAPTER := userspace/fsstress/windows.c
RUN_TEST_PROCESS := python3 tests/shared/windows_test_process.py --
HOST_WINDOWS_TEST_STARTUP_FLAGS := -include tests/shared/windows_test_startup.h
ifeq ($(MANGROVE_WINDOWS_TEST_PROFILE),heap)
HOST_WINDOWS_TEST_STARTUP_FLAGS += -DMANGROVE_WINDOWS_HEAP_LEAK_CHECK
endif
MANGROVE_WINDOWS_TEST_SUPPORT := $(shell cygpath -m "$(CURDIR)/tests/shared")
export PYTHONPATH := $(MANGROVE_WINDOWS_TEST_SUPPORT)$(if $(PYTHONPATH),;$(PYTHONPATH))
# Python's subprocess passes a bare argv[0] through CreateProcess. The Windows
# GCC driver then cannot locate its sibling cc1; give Python an absolute path.
ELF_CC_FOR_PYTHON := $(shell cygpath -m "$$(command -v $(ELF_CC))")
ELF_OBJDUMP_FOR_PYTHON := $(shell cygpath -m "$$(command -v $(ELF_OBJDUMP))")
else ifeq ($(UNAME),Darwin)
ELF_CC      := x86_64-elf-gcc
ELF_AS      := x86_64-elf-gcc
ELF_LD      := x86_64-elf-ld
ELF_AR      := x86_64-elf-ar
ELF_OBJCOPY := x86_64-elf-objcopy
ELF_NM      := x86_64-elf-nm
ELF_OBJDUMP := x86_64-elf-objdump

# Homebrew keeps native GNU GCC versioned so it does not replace Apple's
# compiler.  Host tools run on macOS and therefore use this native compiler;
# kernel and userspace use the x86_64-elf cross compiler above.
HOST_GCC_PREFIX := $(shell brew --prefix gcc 2>/dev/null)
HOST_CC         := $(lastword $(sort $(wildcard $(HOST_GCC_PREFIX)/bin/gcc-[0-9]*)))
HOST_WCHAR_FLAGS :=
HOST_UNICODE_STRING_LIB := libc/src/string.c
HOST_LINE_EDITOR_STRING_LIB := libc/src/string.c
HOST_LINE_EDITOR_STUBS :=
HOST_ASSERT_SOURCE :=
HOST_LINE_EDITOR_ASSERT_LIB := $(HOST_ASSERT_SOURCE)
HOST_REED_TEST_FLAGS := -Wl,-dead_strip -include tests/shared/host_malloc_wrap.h
HOST_SHOOT_CONFIG_STRING_LIB := libc/src/string.c
HOST_THREAD_FLAGS := -pthread
HOST_KERNEL_INCLUDES := -Ikernel/include
HOST_LIBC_INCLUDE_FLAGS := -Ilibc/include -Iinclude
FSSTRESS_HOST_ADAPTER := userspace/fsstress/posix.c
RUN_TEST_PROCESS :=
ELF_CC_FOR_PYTHON := $(ELF_CC)
ELF_OBJDUMP_FOR_PYTHON := $(ELF_OBJDUMP)
else
ELF_CC      := gcc
ELF_AS      := gcc
ELF_LD      := ld.bfd
ELF_AR      := ar
ELF_OBJCOPY := objcopy
ELF_NM      := nm
ELF_OBJDUMP := objdump
HOST_CC     := gcc
HOST_WCHAR_FLAGS :=
HOST_UNICODE_STRING_LIB := libc/src/string.c
HOST_LINE_EDITOR_STRING_LIB := libc/src/string.c
HOST_LINE_EDITOR_STUBS :=
HOST_ASSERT_SOURCE :=
HOST_LINE_EDITOR_ASSERT_LIB := $(HOST_ASSERT_SOURCE)
HOST_REED_TEST_FLAGS := -Wl,--gc-sections -Wl,--wrap=malloc
HOST_SHOOT_CONFIG_STRING_LIB := libc/src/string.c
HOST_THREAD_FLAGS := -pthread
HOST_KERNEL_INCLUDES := -Ikernel/include
HOST_LIBC_INCLUDE_FLAGS := -Ilibc/include -Iinclude
FSSTRESS_HOST_ADAPTER := userspace/fsstress/posix.c
RUN_TEST_PROCESS :=
ELF_CC_FOR_PYTHON := $(ELF_CC)
ELF_OBJDUMP_FOR_PYTHON := $(ELF_OBJDUMP)
endif

export MANGROVE_HOST_CC := $(HOST_CC)

# Production terminal fixtures include host pthread.h. Keep Mangrove's libc
# headers after host headers so libc/include/time.h cannot shadow host time.h.
HOST_TERMINAL_RENDER_INCLUDES := -Ikernel/include -Iinclude -idirafter libc/include
HOST_MANGROVE_STRING_TEST_FLAGS :=
ifneq ($(findstring _NT,$(UNAME)),)
# Keep Mangrove's host-fixture string routines out of the UCRT's standard
# symbol namespace so Windows ASan can initialize and intercept libc calls.
HOST_MANGROVE_STRING_TEST_FLAGS := \
	-Dstrlen=mg_test_strlen -Dstrcmp=mg_test_strcmp \
	-Dstrncmp=mg_test_strncmp -Dstrchr=mg_test_strchr \
	-Dstrrchr=mg_test_strrchr -Dstrstr=mg_test_strstr \
	-Dstrpbrk=mg_test_strpbrk -Dstrspn=mg_test_strspn \
	-Dstrcspn=mg_test_strcspn -Dstrcpy=mg_test_strcpy \
	-Dstrcat=mg_test_strcat -Dstrncpy=mg_test_strncpy \
	-Dstrncat=mg_test_strncat -Dstrcoll=mg_test_strcoll \
	-Dstrxfrm=mg_test_strxfrm -Dmemchr=mg_test_memchr \
	-Dmemset=mg_test_memset -Dmemcpy=mg_test_memcpy \
	-Dmemmove=mg_test_memmove -Dmemcmp=mg_test_memcmp
HOST_REED_TEST_FLAGS += $(HOST_MANGROVE_STRING_TEST_FLAGS)
endif

CC          := $(ELF_CC)
LD_KERNEL   := $(ELF_LD)
AR          := $(ELF_AR)
OBJCOPY     := $(ELF_OBJCOPY)
# Applications are linked directly with GNU ld. Include the compiler's own
# target helper archive explicitly when a runtime facility needs ABI helpers.
USER_LIBGCC := $(shell $(ELF_CC) -print-libgcc-file-name)

QEMU        ?= qemu-system-x86_64
QEMU_SMP    ?= 2

# Linux defaults to KVM and fails preflight when it is unavailable. Windows and
# supported Intel macOS hosts prefer WHPX and HVF, with TCG as the fallback.
NATIVE_GUEST_ACCEL ?= $(word 3,$(shell python3 tests/guest/qemu_accel.py --default --qemu "$(QEMU)"))
QEMU_ACCEL ?= $(NATIVE_GUEST_ACCEL)
QEMU_CPU ?= $(if $(filter tcg,$(QEMU_ACCEL)),max,host)
BOOT_DIAG_ACCEL ?= $(NATIVE_GUEST_ACCEL)
QEMU_ACCEL_PREFLIGHT = python3 tests/guest/qemu_accel.py --qemu "$(QEMU)" --accel

ELF_TOOLS  := $(ELF_CC) $(ELF_LD) $(ELF_AR) $(ELF_OBJCOPY) $(ELF_OBJDUMP)
MISSING_BOOT_TOOLS := $(if $(shell command -v "$(BOOT_CC)" 2>/dev/null),,$(BOOT_CC)) \
	$(if $(shell command -v "$(BOOT_LD)" 2>/dev/null),,$(BOOT_LD))
MISSING_ELF_TOOLS  := $(foreach tool,$(ELF_TOOLS),$(if $(shell command -v $(tool) 2>/dev/null),,$(tool)))
# Keep the raw compiler path for Python test arguments. MSYS shell commands
# use its POSIX spelling, quoted to support configured paths containing spaces.
ifneq ($(findstring _NT,$(UNAME)),)
HOST_CC_EXECUTABLE := $(shell cygpath -u "$(HOST_CC)")
HOST_CC_COMMAND := "$(HOST_CC_EXECUTABLE)"
ifeq ($(MANGROVE_WINDOWS_TEST_PROFILE),heap)
HOST_CC_COMMAND := bash tests/shared/windows_test_cc.sh "$(HOST_CC_EXECUTABLE)"
endif
HOST_CC_COMMAND += $(HOST_WINDOWS_TEST_STARTUP_FLAGS)
else
HOST_CC_EXECUTABLE := $(HOST_CC)
HOST_CC_COMMAND := "$(HOST_CC_EXECUTABLE)"
endif
MISSING_HOST_TOOLS := $(if $(shell command -v "$(HOST_CC_EXECUTABLE)" 2>/dev/null),,$(HOST_CC))
ifneq ($(strip $(MISSING_BOOT_TOOLS)),)
ifneq ($(findstring _NT,$(UNAME)),)
$(error Missing MinGW-w64 UEFI compiler or linker: $(MISSING_BOOT_TOOLS). Install mingw-w64-ucrt-x86_64-gcc and mingw-w64-ucrt-x86_64-binutils in MSYS2 UCRT64.)
else
$(error Missing required MinGW-w64 UEFI toolchain command(s): $(MISSING_BOOT_TOOLS). Install gcc-mingw-w64-x86-64 and binutils-mingw-w64-x86-64 on Linux, or mingw-w64 with Homebrew on macOS.)
endif
endif
ifneq ($(strip $(MISSING_ELF_TOOLS)),)
ifneq ($(findstring _NT,$(UNAME)),)
$(error Missing x86-64 GNU ELF toolchain command(s): $(MISSING_ELF_TOOLS). Install a compatible GCC and GNU Binutils toolchain, set ELF_TOOL_PREFIX, and add its bin directory to PATH.)
else ifeq ($(UNAME),Darwin)
$(error Missing required macOS x86_64-elf GNU toolchain command(s): $(MISSING_ELF_TOOLS). Install with: brew install x86_64-elf-gcc x86_64-elf-binutils)
else
$(error Missing required GNU ELF toolchain command(s): $(MISSING_ELF_TOOLS).)
endif
endif
ifneq ($(strip $(MISSING_HOST_TOOLS)),)
ifeq ($(UNAME),Darwin)
$(error Missing Homebrew GNU host GCC. Install with: brew install gcc)
else
$(error Missing host compiler: $(MISSING_HOST_TOOLS))
endif
endif

ifeq ($(UNAME),Darwin)
    QEMU_PREFIX       ?= $(shell brew --prefix qemu 2>/dev/null)
    QEMU_DISPLAY_ARGS ?= -display cocoa,zoom-to-fit=on
    OVMF_CODE_SOURCE  ?= $(QEMU_PREFIX)/share/qemu/edk2-x86_64-code.fd
    OVMF_VARS_SOURCE  ?= $(QEMU_PREFIX)/share/qemu/edk2-i386-vars.fd
else ifneq ($(findstring _NT,$(UNAME)),)
    OVMF_CODE_SOURCE  ?= $(shell python3 tests/guest/ovmf_firmware.py --kind code)
    OVMF_VARS_SOURCE  ?= $(shell python3 tests/guest/ovmf_firmware.py --kind vars)
    QEMU_DISPLAY_DEVICE_ARGS ?=
else
    OVMF_CODE_SOURCE  ?= $(shell python3 tests/guest/ovmf_firmware.py --kind code)
    OVMF_VARS_SOURCE  ?= $(shell python3 tests/guest/ovmf_firmware.py --kind vars)
endif

ifeq ($(UNAME),Linux)
ifneq ($(filter run run-usb fresh-run diagnose-reed-input,$(MAKECMDGOALS)),)
QEMU_RESOLUTION ?= $(shell python3 scripts/qemu_display.py --resolution)
QEMU_INTERACTIVE_RESOLUTION := $(QEMU_RESOLUTION)
QEMU_DISPLAY_DEVICE_ARGS := $(shell python3 scripts/qemu_display.py --device-args '$(subst ','"'"',$(QEMU_INTERACTIVE_RESOLUTION))' 2>/dev/null || echo invalid)
ifeq ($(QEMU_DISPLAY_DEVICE_ARGS),invalid)
$(error Invalid QEMU_RESOLUTION '$(QEMU_INTERACTIVE_RESOLUTION)'. Use WIDTHxHEIGHT from 100x100 through 8192x8192.)
endif
QEMU_DISPLAY_OVERRIDE_ARGS := -fw_cfg name=opt/mangrove/gop-resolution,string=$(QEMU_INTERACTIVE_RESOLUTION)
endif
endif

QEMU_PLATFORM_ARGS = -accel $(QEMU_ACCEL) -cpu $(QEMU_CPU)

BUILD_DIR    := build
ifneq ($(findstring _NT,$(UNAME)),)
ifeq ($(MANGROVE_WINDOWS_TEST_PROFILE),heap)
# Heap reachability uses UBSan instead of ASan. Keep its persistent Make
# outputs separate so a prior sanitizer profile cannot leave incompatible
# instrumented objects or archives for incremental builds.
BUILD_DIR := build/windows-host-heap
endif
EXFAT_TOOLS_BIN ?= $(if $(MANGROVE_EXFAT_TOOLS_BIN),$(MANGROVE_EXFAT_TOOLS_BIN),build/windows-exfat/bin)
export PATH := $(shell cygpath -au "$(EXFAT_TOOLS_BIN)"):$(PATH)
MANGROVE_WINDOWS_SYMBOL_CACHE ?= $(shell cygpath -m "$(abspath build/windows-symbols)")
MANGROVE_WINDOWS_HEAP_LOG_DIR ?= $(shell cygpath -m "$(abspath $(BUILD_DIR)/windows-heap-runs)")
export MANGROVE_WINDOWS_SYMBOL_CACHE MANGROVE_WINDOWS_HEAP_LOG_DIR
endif
ifeq ($(findstring _NT,$(UNAME)),)
HOST_TEST_DIR ?= $(abspath $(BUILD_DIR))/host-tests
else
# Relative build paths work in both MSYS recipes and native Windows runners.
HOST_TEST_DIR ?= $(BUILD_DIR)/host-tests
endif
# Keep compiler and Python scratch files off a full tmpfs by default. An
# explicitly configured TMPDIR remains authoritative for local workflows.
TMPDIR ?= $(abspath $(BUILD_DIR))/test-tmp
export TMPDIR
MAKE_WORKFLOW_GOALS := $(filter-out clean help,$(MAKECMDGOALS))
ifeq ($(strip $(MAKECMDGOALS)),)
HOST_TMP_SETUP := $(shell python3 -c 'import os,shutil,sys; p=os.environ["TMPDIR"]; os.makedirs(p,exist_ok=True); sys.exit(0 if shutil.disk_usage(p).free >= 64*1024*1024 else 1)' || echo failed)
ifneq ($(HOST_TMP_SETUP),)
$(error Could not prepare TMPDIR=$(TMPDIR): require a writable scratch directory with at least 64 MiB free; select a disk-backed workspace, for example TMPDIR=$(abspath $(BUILD_DIR))/test-tmp)
endif
else ifneq ($(strip $(MAKE_WORKFLOW_GOALS)),)
HOST_TMP_SETUP := $(shell python3 -c 'import os,shutil,sys; p=os.environ["TMPDIR"]; os.makedirs(p,exist_ok=True); sys.exit(0 if shutil.disk_usage(p).free >= 64*1024*1024 else 1)' || echo failed)
ifneq ($(HOST_TMP_SETUP),)
$(error Could not prepare TMPDIR=$(TMPDIR): require a writable scratch directory with at least 64 MiB free; select a disk-backed workspace, for example TMPDIR=$(abspath $(BUILD_DIR))/test-tmp)
endif
endif
ifneq ($(filter test test-%,$(MAKECMDGOALS)),)
HOST_TEST_SETUP := $(shell mkdir -p "$(HOST_TEST_DIR)" || echo failed)
ifneq ($(HOST_TEST_SETUP),)
$(error Could not create host test workspace under HOST_TEST_DIR=$(HOST_TEST_DIR), TMPDIR=$(TMPDIR))
endif
endif
EFI_DIR      := $(BUILD_DIR)/EFI/BOOT
MANGROVE_DIR := $(BUILD_DIR)/Mangrove
STATE_DIR    ?= .mangrove
DEV_IMAGE    := $(STATE_DIR)/MangroveDev.img
DEV_ROOT_IMAGE := $(STATE_DIR)/MangroveDevRoot.img
LEGACY_DEV_IMAGE := $(MANGROVE_DIR)/Mangrove.img
FLASH_ROOT_IMAGE := $(MANGROVE_DIR)/MangroveFlash.img
USB_IMAGE    := $(MANGROVE_DIR)/MangroveUSB.img
# Optional capacity for isolated disk-image tests. Normal USB flashing uses
# the compact default and scripts/flash-usb.sh to relocate GPT on the device.
USB_IMAGE_SECTORS ?= 264225
SPROUT_DIR   := $(BUILD_DIR)/sprout
SPROUT_CMD_DIR := $(BUILD_DIR)/sproutcmd
SESSIOND_DIR := $(BUILD_DIR)/sessiond
LOGIND_DIR   := $(BUILD_DIR)/logind
LOGD_DIR     := $(BUILD_DIR)/logd
NETWORKD_DIR := $(BUILD_DIR)/networkd
DEVICED_DIR  := $(BUILD_DIR)/deviced
VOLUMED_DIR  := $(BUILD_DIR)/volumed
CLIPD_DIR    := $(BUILD_DIR)/clipd
MOUNT_DIR    := $(BUILD_DIR)/mount
UNMOUNT_DIR  := $(BUILD_DIR)/unmount
EJECT_DIR    := $(BUILD_DIR)/eject
LSPCI_DIR    := $(BUILD_DIR)/lspci
LSUSB_DIR    := $(BUILD_DIR)/lsusb
LSDISK_DIR   := $(BUILD_DIR)/lsdsk
DISKUTIL_DIR := $(BUILD_DIR)/diskutil
CREW_DIR     := $(BUILD_DIR)/crew
ABOUT_DIR    := $(BUILD_DIR)/about
VIEW_DIR     := $(BUILD_DIR)/view
INFO_DIR     := $(BUILD_DIR)/info
MEM_DIR      := $(BUILD_DIR)/mem
TIME_DIR     := $(BUILD_DIR)/time
TMON_DIR     := $(BUILD_DIR)/tmon
LOGV_DIR     := $(BUILD_DIR)/logv
HELLO_DIR    := $(BUILD_DIR)/hello
SHOOT_DIR    := $(BUILD_DIR)/shoot
CLEAR_DIR    := $(BUILD_DIR)/clear
COPY_DIR     := $(BUILD_DIR)/copy
LIST_DIR     := $(BUILD_DIR)/list
LOCATE_DIR   := $(BUILD_DIR)/locate
MOVE_DIR     := $(BUILD_DIR)/move
PLANT_DIR    := $(BUILD_DIR)/plant
TYPE_DIR     := $(BUILD_DIR)/type
WAIT_DIR     := $(BUILD_DIR)/wait
REED_DIR     := $(BUILD_DIR)/reed
DEL_DIR      := $(BUILD_DIR)/del
MKDIR_DIR    := $(BUILD_DIR)/mkdir

SAY_DIR      := $(BUILD_DIR)/say
UPTIME_DIR   := $(BUILD_DIR)/uptime
DATE_DIR     := $(BUILD_DIR)/date
VERSION_DIR  := $(BUILD_DIR)/version
WHERE_DIR    := $(BUILD_DIR)/where
FONT_SOURCE  := kernel/assets/font/unscii-16.hex
FONT_CONVERTER := tools/convert_unscii_hex.py
FONT_ASSET   := kernel/assets/font.psf
FSTEST_DIR   := $(BUILD_DIR)/fstest
CASTORETEST_DIR := $(BUILD_DIR)/castoretest
MGTLS_TEST_DIR := $(BUILD_DIR)/mgtlstest
THREADTEST_DIR := $(BUILD_DIR)/threadtest
NETTEST_DIR  := $(BUILD_DIR)/nettest
PING_DIR     := $(BUILD_DIR)/ping
RESOLVE_DIR  := $(BUILD_DIR)/resolve
FETCH_DIR    := $(BUILD_DIR)/fetch
NETINFO_DIR  := $(BUILD_DIR)/netinfo
NETCFG_DIR   := $(BUILD_DIR)/netcfg
POWER_DIR    := $(BUILD_DIR)/power
IDENTITY_DIR := $(BUILD_DIR)/identity
USER_CMD_DIR := $(BUILD_DIR)/user
SHUTDOWN_DIR := $(BUILD_DIR)/shutdown
REBOOT_DIR   := $(BUILD_DIR)/reboot
USER_LIBC_DIR := $(BUILD_DIR)/userspace/libc

EFI          := $(EFI_DIR)/BOOTX64.EFI
PITH         := $(MANGROVE_DIR)/pith.elf
KERNEL_MAP   := $(MANGROVE_DIR)/kernel.map
OVMF_CODE    := $(OVMF_CODE_SOURCE)
OVMF_VARS    ?= $(BUILD_DIR)/OVMF_VARS.fd
MKMGFS       := $(BUILD_DIR)/mkmgfs$(HOST_EXEEXT)
MGFSCK       := $(BUILD_DIR)/mgfsck$(HOST_EXEEXT)
SPROUT       := $(SPROUT_DIR)/sprout.elf
SPROUT_CMD   := $(SPROUT_CMD_DIR)/sprout.elf
SESSIOND     := $(SESSIOND_DIR)/sessiond.elf
LOGIND       := $(LOGIND_DIR)/logind.elf
LOGD         := $(LOGD_DIR)/logd.elf
NETWORKD     := $(NETWORKD_DIR)/networkd.elf
DEVICED      := $(DEVICED_DIR)/deviced.elf
VOLUMED      := $(VOLUMED_DIR)/volumed.elf
CLIPD        := $(CLIPD_DIR)/clipd.elf
MOUNT        := $(MOUNT_DIR)/mount.elf
UNMOUNT      := $(UNMOUNT_DIR)/unmount.elf
EJECT        := $(EJECT_DIR)/eject.elf
LSPCI        := $(LSPCI_DIR)/lspci.elf
LSUSB        := $(LSUSB_DIR)/lsusb.elf
LSDISK       := $(LSDISK_DIR)/lsdsk.elf
DISKUTIL     := $(DISKUTIL_DIR)/diskutil.elf
CREW         := $(CREW_DIR)/crew.elf
ABOUT        := $(ABOUT_DIR)/about.elf
VIEW         := $(VIEW_DIR)/view.elf
INFO         := $(INFO_DIR)/info.elf
MEM          := $(MEM_DIR)/mem.elf
TIME         := $(TIME_DIR)/time.elf
TMON         := $(TMON_DIR)/tmon.elf
LOGV         := $(LOGV_DIR)/logv.elf
HELLO        := $(HELLO_DIR)/hello.elf
SHOOT        := $(SHOOT_DIR)/shoot.elf
CLEAR        := $(CLEAR_DIR)/clear.elf
COPY         := $(COPY_DIR)/copy.elf
LIST         := $(LIST_DIR)/list.elf
LOCATE       := $(LOCATE_DIR)/locate.elf
MOVE         := $(MOVE_DIR)/move.elf
PLANT        := $(PLANT_DIR)/plant.elf
TYPE         := $(TYPE_DIR)/type.elf
WAIT         := $(WAIT_DIR)/wait.elf
REED         := $(REED_DIR)/reed.elf
DEL          := $(DEL_DIR)/del.elf
MKDIR        := $(MKDIR_DIR)/mkdir.elf

SAY          := $(SAY_DIR)/say.elf
UPTIME       := $(UPTIME_DIR)/uptime.elf
DATE         := $(DATE_DIR)/date.elf
VERSION      := $(VERSION_DIR)/version.elf
WHERE        := $(WHERE_DIR)/where.elf
FSTEST       := $(FSTEST_DIR)/fstest.elf
CASTORETEST  := $(CASTORETEST_DIR)/castoretest.elf
MGTLS_TEST   := $(MGTLS_TEST_DIR)/mgtlstest.elf
THREADTEST   := $(THREADTEST_DIR)/threadtest.elf
MGTLS_TRACE  := $(MGTLS_TEST_DIR)/resource_trace.o
NETTEST      := $(NETTEST_DIR)/nettest.elf
PING         := $(PING_DIR)/ping.elf
RESOLVE      := $(RESOLVE_DIR)/resolve.elf
FETCH        := $(FETCH_DIR)/fetch.elf
FETCH_TRANSPORT := $(FETCH_DIR)/fetch_transport.o
FETCH_DISPLAY := $(FETCH_DIR)/fetch_display.o
FETCH_SINK_BUFFER := $(FETCH_DIR)/fetch_sink_buffer.o
NETINFO      := $(NETINFO_DIR)/netinfo.elf
NETCFG       := $(NETCFG_DIR)/netcfg.elf
POWER        := $(POWER_DIR)/power.elf
IDENTITY     := $(IDENTITY_DIR)/identity.elf
USER_CMD     := $(USER_CMD_DIR)/user.elf
SHUTDOWN     := $(SHUTDOWN_DIR)/shutdown.elf
REBOOT       := $(REBOOT_DIR)/reboot.elf
COMMAND_PATH_OBJ := $(BUILD_DIR)/userspace/command_path.o
HELP_OBJ     := $(BUILD_DIR)/userspace/help.o
CLI_OPTIONS_OBJ := $(BUILD_DIR)/userspace/cli_options.o
TEXT_PAGER_OBJ := $(BUILD_DIR)/userspace/text_pager.o
STORAGE_SNAPSHOT_OBJ := $(BUILD_DIR)/userspace/storage_snapshot.o
USER_LIBC    := $(USER_LIBC_DIR)/libc.a
USER_LIBM    := $(BUILD_DIR)/userspace/libm.a
USER_MGTLS   := $(BUILD_DIR)/userspace/libmgtls.a
USER_CRT     := $(BUILD_DIR)/userspace/crt0.o

MGTLS_UPSTREAM := libmgtls/upstream/wolfssl-5.9.4
MGTLS_SSL_SOURCES := internal.c wolfio.c keys.c ssl.c tls.c tls13.c
MGTLS_CRYPT_SOURCES := aes.c asn.c chacha.c chacha20_poly1305.c coding.c \
	curve25519.c ecc.c ed25519.c error.c hmac.c memory.c poly1305.c random.c \
	rsa.c sha256.c sha512.c signature.c tfm.c wc_encrypt.c wolfmath.c \
	fe_operations.c ge_operations.c hash.c kdf.c wc_port.c sp_int.c \
	pwdbased.c
MGTLS_UPSTREAM_SOURCES := $(addprefix $(MGTLS_UPSTREAM)/src/,$(MGTLS_SSL_SOURCES)) \
	$(addprefix $(MGTLS_UPSTREAM)/wolfcrypt/src/,$(MGTLS_CRYPT_SOURCES))
MGTLS_LOCAL_SOURCES := libmgtls/src/mgtls.c libmgtls/src/mgtls_session.c
MGTLS_SOURCES := $(MGTLS_UPSTREAM_SOURCES) $(MGTLS_LOCAL_SOURCES)
HOST_MGTLS_SESSION_SOURCES := $(filter-out $(MGTLS_UPSTREAM)/wolfcrypt/src/wc_port.c,$(MGTLS_SOURCES))
MGTLS_OBJECTS := $(patsubst $(MGTLS_UPSTREAM)/%.c,$(BUILD_DIR)/mgtls/upstream/%.o,$(filter $(MGTLS_UPSTREAM)/%.c,$(MGTLS_SOURCES))) \
	$(patsubst libmgtls/src/%.c,$(BUILD_DIR)/mgtls/%.o,$(filter libmgtls/src/%.c,$(MGTLS_SOURCES)))
MGTLS_HEADERS := libc/include/mg/tls.h libc/include/mangrove_errors.h \
	libmgtls/include/user_settings.h libmgtls/include/mgtls_platform.h \
	$(MGTLS_UPSTREAM)/MG_IMPORT.json \
	$(wildcard $(MGTLS_UPSTREAM)/wolfssl/*.h) \
	$(wildcard $(MGTLS_UPSTREAM)/wolfssl/wolfcrypt/*.h) \
	$(wildcard $(MGTLS_UPSTREAM)/wolfssl/wolfcrypt/port/*.h)
MGTLS_CFLAGS = $(USER_CFLAGS) -DWOLFSSL_USER_SETTINGS \
	-Ilibmgtls/include -I$(MGTLS_UPSTREAM)

DEPFLAGS     := -MMD -MP

BOOT_CFLAGS  := -std=gnu11 -ffreestanding -mno-red-zone -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-stack-protector -Iboot/include -Iinclude $(DEPFLAGS)
BOOT_ASFLAGS :=
BOOT_HANDOFF_CHECKPOINT ?= 0
X250_BOOT_TRACE ?= 0
ifneq ($(filter-out 0 1 2 3 4 5 6 7 8,$(BOOT_HANDOFF_CHECKPOINT)),)
$(error BOOT_HANDOFF_CHECKPOINT must be between 0 and 8)
endif
ifneq ($(filter-out 0 1,$(X250_BOOT_TRACE)),)
$(error X250_BOOT_TRACE must be 0 or 1)
endif
BOOT_CFLAGS += -DBOOT_HANDOFF_CHECKPOINT=$(BOOT_HANDOFF_CHECKPOINT)
BOOT_ASFLAGS += -Wa,--defsym,BOOT_HANDOFF_CHECKPOINT=$(BOOT_HANDOFF_CHECKPOINT)
BOOT_CFLAGS += -DX250_BOOT_TRACE=$(X250_BOOT_TRACE)
BOOT_ASFLAGS += -Wa,--defsym,X250_BOOT_TRACE=$(X250_BOOT_TRACE)
# GNU ld uses numeric subsystem 10 for EFI applications.  Direct linking
# intentionally omits MinGW CRT/startup objects and all default libraries.
BOOT_LDFLAGS := --subsystem 10 --entry efi_main --enable-reloc-section --dynamicbase --disable-auto-import --no-insert-timestamp


# The kernel remains free of compiler-generated FPU/SIMD instructions.  User
# threads own an eager FXSAVE/FXRSTOR context, so userspace may use the normal
# x86-64 floating-point/SSE ABI without exposing that state to kernel C code.
KERNEL_CFLAGS  := -std=gnu11 -ffreestanding -fno-asynchronous-unwind-tables -fno-stack-protector -fno-pic -fno-pie -mcmodel=kernel -Ikernel/include -Ikernel/include/usb -Ikernel/include/pci -Ikernel/include/storage -Iinclude -Ilibc/include -mno-red-zone -mno-sse -mno-sse2 -mno-mmx -msoft-float $(DEPFLAGS)
KERNEL_CFLAGS += -DBOOT_HANDOFF_CHECKPOINT=$(BOOT_HANDOFF_CHECKPOINT)
KERNEL_CFLAGS += -DX250_BOOT_TRACE=$(X250_BOOT_TRACE)
KERNEL_ASFLAGS := -m64 -Wa,--defsym,BOOT_HANDOFF_CHECKPOINT=$(BOOT_HANDOFF_CHECKPOINT)
KERNEL_ASFLAGS += -Wa,--defsym,X250_BOOT_TRACE=$(X250_BOOT_TRACE)
KERNEL_STACK_USAGE ?= 0
KERNEL_STACK_DIAGNOSTICS ?= 0
KERNEL_STACK_OVERFLOW_GUEST_TEST ?= 0
ifeq ($(KERNEL_STACK_USAGE),1)
KERNEL_CFLAGS += -fstack-usage
endif
ifeq ($(KERNEL_STACK_DIAGNOSTICS),1)
KERNEL_CFLAGS += -DKERNEL_STACK_DIAGNOSTICS=1
endif
ifeq ($(KERNEL_STACK_OVERFLOW_GUEST_TEST),1)
KERNEL_CFLAGS += -DKERNEL_STACK_OVERFLOW_GUEST_TEST=1
endif
INPUT_TRACE_DIAGNOSTICS ?= 0
ifeq ($(INPUT_TRACE_DIAGNOSTICS),1)
KERNEL_CFLAGS += -DINPUT_TRACE_DIAGNOSTICS=1
endif
PS2_INPUT_DIAGNOSTICS ?= 0
ifneq ($(filter-out 0 1,$(PS2_INPUT_DIAGNOSTICS)),)
$(error PS2_INPUT_DIAGNOSTICS must be 0 or 1)
endif
KERNEL_CFLAGS += -DPS2_INPUT_DIAGNOSTICS=$(PS2_INPUT_DIAGNOSTICS)
KERNEL_LDFLAGS := -z max-page-size=0x1000 -T kernel/linker.ld -Map=$(KERNEL_MAP)

USER_CFLAGS := -std=gnu17 -ffreestanding -fno-asynchronous-unwind-tables -fno-stack-protector \
               -fno-builtin -fno-pic -fno-pie -ftls-model=local-exec \
               -mno-red-zone -nostdinc \
               -I. -Iuserspace/shoot -Ilibc/include -Iinclude \
               $(DEPFLAGS)
USER_LINKER_SCRIPT := userspace/linker/userspace.ld

# Boot-time subsystem smoke tests are intentionally excluded from the normal
# Mangrove boot path.  Build with DEBUG_BOOT_TESTS=1 to include them.
ifneq ($(DEBUG_BOOT_TESTS),)
KERNEL_CFLAGS += -DPITH_DEBUG_BOOT_TESTS
endif

SCHEDULER_CONTENTION_GUEST_TEST ?= 0
ifneq ($(filter-out 0 1,$(SCHEDULER_CONTENTION_GUEST_TEST)),)
$(error SCHEDULER_CONTENTION_GUEST_TEST must be 0 or 1)
endif
ifeq ($(SCHEDULER_CONTENTION_GUEST_TEST),1)
KERNEL_CFLAGS += -DSCHEDULER_CONTENTION_GUEST_TEST=1
endif

# Low-level kernel bring-up details are excluded from normal production boot.
# Use KERNEL_BOOT_DEBUG=1 when auditing the initialization path.
ifeq ($(KERNEL_BOOT_DEBUG),1)
KERNEL_CFLAGS += -DKERNEL_BOOT_DEBUG=1
endif

# Optional host-side TCP echo smoke test.  It is intentionally off in normal
# images and uses the DHCP-learned gateway at runtime.
ifeq ($(TCP_ECHO_TEST),1)
KERNEL_CFLAGS += -DPITH_TCP_ECHO_TEST=1
endif

# Optional one-shot kernel HTTP validation; disabled for normal images.
ifeq ($(HTTP_GET_TEST),1)
KERNEL_CFLAGS += -DPITH_HTTP_GET_TEST=1
endif

# Detailed USB/xHCI investigation traces are excluded from normal builds.
# Use `make -B XHCI_DEBUG=1` when the low-level controller traces are needed.
ifeq ($(XHCI_DEBUG),1)
KERNEL_CFLAGS += -DXHCI_DEBUG=1
endif

# Opt-in DHCP/boot-network diagnostics. Normal images remain
# silent; the stream is mirrored to QEMU serial output when enabled.
ifeq ($(NETWORK_BOOT_DIAG),1)
KERNEL_CFLAGS += -DNETWORK_BOOT_DIAG=1
endif

# Test-only early-boot clock markers for a bounded QMP pause/resume check.
# Build this in a dedicated BUILD_DIR; it must not become the normal kernel.
ifeq ($(TIMEKEEPING_QMP_TEST),1)
KERNEL_CFLAGS += -DTIMEKEEPING_QMP_TEST=1
endif

# Opt-in detailed ELF loader tracing.  Normal images do not print successful
# per-read or per-segment loader activity.
ifeq ($(ELF_LOADER_DEBUG),1)
KERNEL_CFLAGS += -DELF_LOADER_DEBUG=1
endif

# Opt-in ACPI battery/adapter discovery diagnostics for real-hardware tests.
# Normal images keep AML evaluation failures silent and report only the
# user-facing unavailable state.
ifeq ($(ACPI_POWER_DEBUG),1)
KERNEL_CFLAGS += -DACPI_POWER_DEBUG=1
endif

# Opt-in platform temperature diagnostics for real-hardware sensor tests.
ifeq ($(PLATFORM_THERMAL_DEBUG),1)
KERNEL_CFLAGS += -DPLATFORM_THERMAL_DEBUG=1
endif

# Explicit deployment assertion: the CMOS RTC is configured to contain UTC.
# Default hardware builds leave realtime unavailable. Rebuild when changing it.
RTC_UTC_TRUST ?= 0
ifneq ($(RTC_UTC_TRUST),0)
ifneq ($(RTC_UTC_TRUST),1)
$(error RTC_UTC_TRUST must be 0 or 1)
endif
endif

# Interactive QEMU runs should follow the host UTC clock, including time while
# the host is suspended. Deterministic guest workflows select clock=vm in
# their explicit QEMU arguments.
QEMU_RTC_CLOCK ?= host
ifeq ($(filter $(QEMU_RTC_CLOCK),host rt vm),)
$(error QEMU_RTC_CLOCK must be host, rt, or vm)
endif

# Keep the time-source assertion attached to kernel objects so changing it in
# an incremental build cannot reuse an object compiled under the other policy.
RTC_UTC_TRUST_STAMP := $(BUILD_DIR)/kernel/.rtc-utc-trust
.PHONY: rtc-utc-trust-force
rtc-utc-trust-force:

$(RTC_UTC_TRUST_STAMP): rtc-utc-trust-force
	@mkdir -p $(dir $@)
	@if [ ! -f "$@" ] || [ "$$(cat "$@")" != "$(RTC_UTC_TRUST)" ]; then \
		printf '%s\n' "$(RTC_UTC_TRUST)" > "$@"; \
	fi

# Opt-in CMOS RTC decoding diagnostics.  Normal boots do not expose raw RTC
# registers or mode details on the framebuffer.
ifeq ($(RTC_DEBUG),1)
KERNEL_CFLAGS += -DRTC_DEBUG=1
endif

# Full kernel heap scans are available for corruption investigations.
# Rebuild with `gmake -B HEAP_VERIFY=1` to enable them.
ifeq ($(HEAP_VERIFY),1)
KERNEL_CFLAGS += -DHEAP_VERIFY=1
endif

# Diagnostic allocator profiling exists only in isolated test builds. It adds
# static counters and a private test syscall; normal kernels contain neither.
# The ordinary kernel uses the unified allocator. Set KERNEL_HYBRID_ALLOCATOR=0
# for an indexed-only comparison or recovery build.
KERNEL_HYBRID_ALLOCATOR ?= 1
KERNEL_HYBRID_ALLOCATOR_CUTOFF ?= 256
ifneq ($(filter $(KERNEL_HYBRID_ALLOCATOR_CUTOFF),256 288 320 352 384),$(KERNEL_HYBRID_ALLOCATOR_CUTOFF))
$(error KERNEL_HYBRID_ALLOCATOR_CUTOFF must be one of 256, 288, 320, 352, or 384)
endif
ifneq ($(KERNEL_HYBRID_ALLOCATOR),0)
ifneq ($(KERNEL_HYBRID_ALLOCATOR),1)
$(error KERNEL_HYBRID_ALLOCATOR must be zero or one)
endif
ifeq ($(KERNEL_HYBRID_ALLOCATOR),1)
KERNEL_CFLAGS += -DKERNEL_HYBRID_ALLOCATOR=1 \
	-DKERNEL_HYBRID_ALLOCATOR_CUTOFF=$(KERNEL_HYBRID_ALLOCATOR_CUTOFF)
endif
endif

HEAP_PROFILE_DIAGNOSTICS ?= 0
HYBRID_RUNTIME_DIAGNOSTICS ?= 0
FSTEST_REED_NO_CONFLICT ?= 0
FSTEST_REED_CONFLICT_SYNC ?= 0
REED_GUEST_CONFLICT_SYNC ?= 0
ifneq ($(HEAP_PROFILE_DIAGNOSTICS),0)
ifneq ($(HEAP_PROFILE_DIAGNOSTICS),1)
$(error HEAP_PROFILE_DIAGNOSTICS must be zero or one)
endif
endif
ifneq ($(HYBRID_RUNTIME_DIAGNOSTICS),0)
ifneq ($(HYBRID_RUNTIME_DIAGNOSTICS),1)
$(error HYBRID_RUNTIME_DIAGNOSTICS must be zero or one)
endif
endif
ifneq ($(FSTEST_REED_NO_CONFLICT),0)
ifneq ($(FSTEST_REED_NO_CONFLICT),1)
$(error FSTEST_REED_NO_CONFLICT must be zero or one)
endif
endif
ifneq ($(FSTEST_REED_CONFLICT_SYNC),0)
ifneq ($(FSTEST_REED_CONFLICT_SYNC),1)
$(error FSTEST_REED_CONFLICT_SYNC must be zero or one)
endif
endif
ifneq ($(REED_GUEST_CONFLICT_SYNC),0)
ifneq ($(REED_GUEST_CONFLICT_SYNC),1)
$(error REED_GUEST_CONFLICT_SYNC must be zero or one)
endif
endif
ifeq ($(FSTEST_REED_NO_CONFLICT),1)
ifeq ($(FSTEST_REED_CONFLICT_SYNC),1)
$(error Reed no-conflict and conflict-sync guest modes are mutually exclusive)
endif
endif
ifneq ($(FSTEST_REED_CONFLICT_SYNC),$(REED_GUEST_CONFLICT_SYNC))
$(error fstest and Reed conflict-sync guest modes must be enabled together)
endif
ifeq ($(HYBRID_RUNTIME_DIAGNOSTICS),1)
ifneq ($(KERNEL_HYBRID_ALLOCATOR),1)
$(error HYBRID_RUNTIME_DIAGNOSTICS requires KERNEL_HYBRID_ALLOCATOR=1)
endif
ifneq ($(HEAP_PROFILE_DIAGNOSTICS),0)
$(error use HYBRID_RUNTIME_DIAGNOSTICS instead of HEAP_PROFILE_DIAGNOSTICS with hybrid routing)
endif
KERNEL_CFLAGS += -DHEAP_PROFILE_DIAGNOSTICS=1 \
	-DHEAP_PROFILE_HYBRID_DIAGNOSTICS=1 -Itests/memory
FSTEST_PROFILE_CFLAGS := $(USER_CFLAGS) -DHEAP_PROFILE_GUEST=1 \
	-DHEAP_PROFILE_HYBRID_DIAGNOSTICS=1 -Itests/memory
else ifeq ($(HEAP_PROFILE_DIAGNOSTICS),1)
ifneq ($(KERNEL_HYBRID_ALLOCATOR),0)
$(error HEAP_PROFILE_DIAGNOSTICS requires indexed-only routing; use HYBRID_RUNTIME_DIAGNOSTICS for hybrid profiles)
endif
KERNEL_CFLAGS += -DHEAP_PROFILE_DIAGNOSTICS=1 -Itests/memory
FSTEST_PROFILE_CFLAGS := $(USER_CFLAGS) -DHEAP_PROFILE_GUEST=1 -Itests/memory
else
FSTEST_PROFILE_CFLAGS := $(USER_CFLAGS)
endif
FSTEST_VOLUME_CFLAGS := $(USER_CFLAGS)
ifeq ($(FSTEST_REED_NO_CONFLICT),1)
FSTEST_PROFILE_CFLAGS += -DREED_GUEST_NO_CONFLICT=1
FSTEST_VOLUME_CFLAGS += -DREED_GUEST_NO_CONFLICT=1
endif
ifeq ($(FSTEST_REED_CONFLICT_SYNC),1)
FSTEST_PROFILE_CFLAGS += -DFSTEST_REED_CONFLICT_SYNC=1
FSTEST_VOLUME_CFLAGS += -DFSTEST_REED_CONFLICT_SYNC=1
endif
ifeq ($(REED_GUEST_CONFLICT_SYNC),1)
REED_CFLAGS := $(USER_CFLAGS) -DREED_GUEST_CONFLICT_SYNC=1
else
REED_CFLAGS := $(USER_CFLAGS)
endif

# The indexed-only configuration omits the slab core. Diagnostic core tests
# and the production hybrid configuration link it.
SLAB_CORE_DIAGNOSTICS ?= 0
SLAB_DEEP_VALIDATION ?= 0
SLAB_CORE_GUEST_TEST ?= 0
SLAB_CORE_GUEST_BENCHMARK ?= 0
SLAB_CORE_GUEST_FREE_PROFILE ?= 0
VMM_KERNEL_RANGE_GUEST_TEST ?= 0
ifneq ($(VMM_KERNEL_RANGE_GUEST_TEST),0)
ifneq ($(VMM_KERNEL_RANGE_GUEST_TEST),1)
$(error VMM_KERNEL_RANGE_GUEST_TEST must be zero or one)
endif
endif
ifeq ($(VMM_KERNEL_RANGE_GUEST_TEST),1)
KERNEL_CFLAGS += -DVMM_KERNEL_RANGE_GUEST_TEST=1
endif
ifeq ($(SLAB_CORE_GUEST_BENCHMARK),1)
SLAB_CORE_GUEST_TEST := 1
KERNEL_CFLAGS += -DSLAB_CORE_GUEST_BENCHMARK=1
ifeq ($(SLAB_CORE_GUEST_FREE_PROFILE),1)
KERNEL_CFLAGS += -DKERNEL_BOOT_LOG_CAPACITY=524288U
else
KERNEL_CFLAGS += -DKERNEL_BOOT_LOG_CAPACITY=196608U
endif
endif
ifeq ($(SLAB_CORE_GUEST_FREE_PROFILE),1)
ifneq ($(SLAB_CORE_GUEST_BENCHMARK),1)
$(error SLAB_CORE_GUEST_FREE_PROFILE requires SLAB_CORE_GUEST_BENCHMARK=1)
endif
KERNEL_CFLAGS += -DSLAB_CORE_GUEST_FREE_PROFILE=1
endif
ifeq ($(SLAB_CORE_GUEST_TEST),1)
SLAB_CORE_DIAGNOSTICS := 1
KERNEL_CFLAGS += -DSLAB_CORE_GUEST_TEST=1
endif
ifeq ($(SLAB_CORE_DIAGNOSTICS),1)
ifneq ($(SLAB_DEEP_VALIDATION),0)
ifneq ($(SLAB_DEEP_VALIDATION),1)
$(error SLAB_DEEP_VALIDATION must be zero or one)
endif
endif
KERNEL_CFLAGS += -DSLAB_CORE_DIAGNOSTICS=1 \
	-DSLAB_DEEP_VALIDATION=$(SLAB_DEEP_VALIDATION)
else ifneq ($(SLAB_DEEP_VALIDATION),0)
$(error SLAB_DEEP_VALIDATION requires SLAB_CORE_DIAGNOSTICS=1)
endif
ifeq ($(KERNEL_HYBRID_ALLOCATOR),1)
KERNEL_CFLAGS += -DSLAB_DEEP_VALIDATION=$(SLAB_DEEP_VALIDATION)
endif

# Automatic Source Discovery
BOOT_C_SRCS    := $(shell find boot/src -name '*.c')
BOOT_S_SRCS    := $(shell find boot/src -name '*.s')
KERNEL_C_SRCS  := $(shell find kernel/src -name '*.c')
ifeq ($(HEAP_PROFILE_DIAGNOSTICS)$(HYBRID_RUNTIME_DIAGNOSTICS),00)
KERNEL_C_SRCS := $(filter-out kernel/src/heap_profile.c,$(KERNEL_C_SRCS))
endif
ifeq ($(KERNEL_HYBRID_ALLOCATOR)$(SLAB_CORE_DIAGNOSTICS),00)
KERNEL_C_SRCS := $(filter-out kernel/src/slab.c,$(KERNEL_C_SRCS))
endif
ifneq ($(SLAB_CORE_GUEST_TEST),1)
KERNEL_C_SRCS := $(filter-out kernel/src/slab_guest_test.c,$(KERNEL_C_SRCS))
endif
ifeq ($(VMM_KERNEL_RANGE_GUEST_TEST),0)
KERNEL_C_SRCS := $(filter-out kernel/src/vmm_guest_test.c,$(KERNEL_C_SRCS))
endif
ifneq ($(SLAB_CORE_GUEST_BENCHMARK),1)
KERNEL_C_SRCS := $(filter-out kernel/src/slab_guest_benchmark.c,$(KERNEL_C_SRCS))
endif
KERNEL_S_SRCS  := $(shell find kernel/src -name '*.s')
# Only these freestanding units are shared with the kernel. New userspace
# runtime files must never become kernel objects by default.
LIBC_C_SRCS    := libc/src/string.c libc/src/units.c libc/src/utf8.c

LIBM_C_SRCS := libc/src/math/ieee.c libc/src/math/primitives.c \
               libc/src/math/next.c libc/src/math/sqrt.c \
               libc/src/math/scale_remainder.c libc/src/math/root_hypot.c \
               libc/src/math/exp_log.c libc/src/math/power.c \
               libc/src/math/error_functions.c libc/src/math/gamma.c \
               libc/src/math/hyperbolic.c \
               libc/src/math/inverse_trig.c libc/src/math/integer_conversion.c \
               libc/src/math/sin_cos.c libc/src/math/fma.c \
               libc/src/math/fenv.c
LIBM_C_SRCS += libc/src/math/complex.c
LIBM_OBJS := $(patsubst libc/src/math/%.c,$(BUILD_DIR)/libm/%.o,$(LIBM_C_SRCS))
HOST_LIBM_TEST_DIR := $(BUILD_DIR)/tests/libm-host-sanitized
HOST_LIBM_OBJS := $(patsubst libc/src/math/%.c,$(HOST_LIBM_TEST_DIR)/%.o,$(LIBM_C_SRCS))
HOST_LIBM_TEST := $(HOST_LIBM_TEST_DIR)/libm.a
HOST_LIBM_BASE_CFLAGS := -std=gnu17 -O1 -g -fno-builtin -fno-strict-aliasing \
                         -frounding-math -ftrapping-math \
                         -Ilibc/include -Iinclude
HOST_LIBM_CFLAGS := $(HOST_LIBM_BASE_CFLAGS) \
                    -fsanitize=address,undefined -fno-sanitize-recover=all
ifneq ($(findstring _NT,$(UNAME)),)
# Windows host long is 32-bit. The host test build uses fixed-width adapters
# for Mangrove's LP64 long APIs while normal target builds retain LP64 checks.
HOST_LIBM_CFLAGS += -DMANGROVE_HOST_LP64_TEST
HOST_LIBM_PORTABLE_DIR := $(BUILD_DIR)/tests/libm-host
HOST_LIBM_PORTABLE_OBJS := $(patsubst libc/src/math/%.c,$(HOST_LIBM_PORTABLE_DIR)/%.o,$(LIBM_C_SRCS))
HOST_LIBM_PORTABLE := $(HOST_LIBM_PORTABLE_DIR)/libm.a
HOST_LIBM_PORTABLE_CFLAGS := $(HOST_LIBM_BASE_CFLAGS) -DMANGROVE_HOST_LP64_TEST
HOST_LIBM_TEST_PREREQ := $(HOST_LIBM_PORTABLE) $(HOST_LIBM_TEST)
else ifneq ($(filter x86_64 amd64,$(shell uname -m)),)
HOST_LIBM_TEST_PREREQ := $(HOST_LIBM_TEST)
endif
HOST_AR ?= ar
HOST_MGTLS_TEST := $(BUILD_DIR)/tests/mgtls/mgtls-host-sanitized
HOST_MGTLS_SESSION_TEST := $(BUILD_DIR)/tests/mgtls/mgtls-session-host-sanitized
HOST_MGTLS_WC_PORT_OBJ := $(BUILD_DIR)/tests/mgtls/wc_port.o
HOST_MGTLS_CFLAGS := -std=gnu17 -O1 -g -fno-builtin -fno-omit-frame-pointer \
                     -ffunction-sections -fdata-sections \
                     -fsanitize=address,undefined -fno-sanitize-recover=all \
                     -DWOLFSSL_USER_SETTINGS -Ilibc/include -Iinclude \
                     -Ilibmgtls/include -I$(MGTLS_UPSTREAM)
HOST_MGTLS_CRYPTO_SOURCES := $(addprefix $(MGTLS_UPSTREAM)/wolfcrypt/src/, \
	aes.c memory.c random.c sha256.c curve25519.c fe_operations.c)

# Object Mappings
BOOT_OBJS := $(patsubst boot/src/%.c,$(BUILD_DIR)/boot/%.o,$(BOOT_C_SRCS))
BOOT_OBJS += $(patsubst boot/src/%.s,$(BUILD_DIR)/boot/%.o,$(BOOT_S_SRCS))

KERNEL_OBJS := $(patsubst kernel/src/%.c,$(BUILD_DIR)/kernel/%.o,$(KERNEL_C_SRCS))
KERNEL_OBJS += $(patsubst kernel/src/%.s,$(BUILD_DIR)/kernel/%.o,$(KERNEL_S_SRCS))
KERNEL_OBJS += $(BUILD_DIR)/kernel/font_blob.o
KERNEL_OBJS += $(BUILD_DIR)/kernel/time_convert.o

LIBC_OBJS    := $(patsubst libc/src/%.c,$(BUILD_DIR)/libc/%.o,$(LIBC_C_SRCS))

ALL_KERNEL_OBJS := $(KERNEL_OBJS) $(LIBC_OBJS)

DEPS := $(BOOT_OBJS:.o=.d) $(ALL_KERNEL_OBJS:.o=.d)

.PHONY: all help make fresh run fresh-run usb clean test exfat-upcase \
        binaries font sprout sessiond logind logd networkd deviced volumed clipd mount unmount eject lspci lsusb lsdsk diskutil crew about view info mem time tmon logv hello shoot clear copy list locate move mkdir plant type wait reed del say shutdown reboot uptime date version where fstest nettest ping resolve fetch netinfo netcfg power identity user \
        image fresh-image usb-image run-usb mkmgfs mgfsck test-time test-terminal test-mgfs-version test-mgfs-reconcile test-reed test-math test-kernel-stack test-http-wire kernel-stack-usage test-guest-kernel-stack \
        check-image-deps check-usb-deps check-qemu-deps qemu-warning dev-image fresh-dev-image flash-image test-launch test-password test-random test-vmm test-heap test-history test-copy test-move test-del test-mfqs test-sync test-spinlock-context test-storage test-dev-tools test-font test-unicode test-shoot test-shoot-help test-pager test-view test-info test-help test-list test-cli-options test-fetch test-fetch-transport test-tcp test-startup-presentation test-power-presentation test-rtc-build-policy test-say test-ovmf-discovery test-qemu-display

# Everyday targets
all: image

.PHONY: check-host-sanitizers check-host-windows-heap
check-host-sanitizers:
ifneq ($(findstring _NT,$(UNAME)),)
	python3 tests/toolchain/windows_sanitizer_probe_test.py "$(HOST_CC)"
else
	@:
endif

check-host-windows-heap:
ifneq ($(findstring _NT,$(UNAME)),)
	python3 tests/toolchain/windows_heap_leak_probe_test.py "$(HOST_CC)"
else
	@:
endif

exfat-upcase:
	python3 tools/generate_exfat_upcase.py
	python3 tools/generate_exfat_upcase.py --check

help:
	@echo "Everyday commands:"
	@echo "  make             Build/update the persistent development image"
	@echo "  make run         Build and boot the persistent USB/xHCI development image"
	@echo "  make fresh       Reset the persistent development image"
	@echo "  make fresh-run   Reset the development image and boot it"
	@echo "  make usb         Build compact $(USB_IMAGE); flash with scripts/flash-usb.sh"
	@echo "  make clean       Remove disposable build artifacts; preserve .mangrove/"
	@echo "  make test        Run the available host-side test suites"
	@echo "  make test-guest  MTS standard guest qualification (27 boots; not a quick test)"
	@echo "  make test-all    MTS comprehensive serial host and guest qualification"
	@echo "  Linux guest tests use KVM; select TCG explicitly with the target's *_ACCEL=tcg option"
	@echo
	@echo "Specialist targets: binaries image fresh-image usb-image mkmgfs mgfsck"
	@echo "                    test-time test-terminal test-font test-help test-guest-shutdown test-guest-logout test-guest-reed"
	@echo "                    test-random test-guest-random test-guest-threads test-say and individual programs"

make: image

fresh: fresh-dev-image

usb: flash-image

# MTS changes organization/reporting; individual test recipes remain usable.
# Empty output selects an automatically cleaned temporary workspace.
MTS_OUTPUT ?=
MTS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
MTS_COMPREHENSIVE ?= 0
MTS_RETAIN_ARTIFACTS ?= 0
MTS_WINDOWS_HEAP ?= 0
ifneq ($(findstring _NT,$(UNAME)),)
ifneq ($(filter 1 yes true,$(MTS_WINDOWS_HEAP)),)
MTS_WINDOWS_HEAP_CHECK := check-host-windows-heap
MTS_WINDOWS_HEAP_ARG := --windows-heap
endif
endif
MTS_ARGS = --make "$(MAKE)" --qemu "$(QEMU)" $(if $(MTS_OUTPUT),--output "$(MTS_OUTPUT)") $(if $(filter 1 yes true,$(MTS_RETAIN_ARTIFACTS)),--retain-artifacts) --accel "$(MTS_ACCEL)" --ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
.PHONY: test test-guest test-all test-mts
test: check-host-sanitizers $(MTS_WINDOWS_HEAP_CHECK)
	python3 tests/guest/mts.py host $(MTS_ARGS) $(MTS_WINDOWS_HEAP_ARG)

test-guest:
	$(QEMU_ACCEL_PREFLIGHT) "$(MTS_ACCEL)"
	$(if $(filter 1 yes true,$(MTS_COMPREHENSIVE)),python3 tools/check_qemu_trace.py --qemu "$(QEMU)")
	python3 tests/guest/mts.py guest $(MTS_ARGS) $(if $(filter 1 yes true,$(MTS_COMPREHENSIVE)),--comprehensive)

test-all: check-host-sanitizers $(MTS_WINDOWS_HEAP_CHECK)
	$(QEMU_ACCEL_PREFLIGHT) "$(MTS_ACCEL)"
	python3 tools/check_qemu_trace.py --qemu "$(QEMU)"
	python3 tests/guest/mts.py all $(MTS_ARGS) $(MTS_WINDOWS_HEAP_ARG)

test-mts:
	python3 tests/guest/mts_test.py

.PHONY: test-mgtls
test-mgtls: $(USER_MGTLS) $(HOST_MGTLS_WC_PORT_OBJ)
	@mkdir -p $(dir $(HOST_MGTLS_TEST))
	$(HOST_CC_COMMAND) $(HOST_MGTLS_CFLAGS) tests/security/mgtls_crypto_test.c \
		libmgtls/src/mgtls.c $(HOST_MGTLS_CRYPTO_SOURCES) \
		-Wl,--gc-sections -o $(HOST_MGTLS_TEST)
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_MGTLS_TEST)
	$(HOST_CC_COMMAND) $(HOST_MGTLS_CFLAGS) \
		tests/security/mgtls_session_host_test.c $(HOST_MGTLS_SESSION_SOURCES) \
		$(HOST_MGTLS_WC_PORT_OBJ) -Wl,--gc-sections -o $(HOST_MGTLS_SESSION_TEST)
	python3 tests/security/mgtls_tls_fixture_test.py \
		--client $(HOST_MGTLS_SESSION_TEST)
	$(CC) $(MGTLS_CFLAGS) -c tests/security/mgtls_tls13_api_compile.c \
		-o $(BUILD_DIR)/mgtls/tls13-api-probe.o
	nm $(USER_MGTLS) | grep -q 'wolfTLSv1_3_client_method'
	! nm $(USER_MGTLS) | grep -q 'wolfTLSv1_2_client_method'

$(HOST_MGTLS_WC_PORT_OBJ): $(MGTLS_UPSTREAM)/wolfcrypt/src/wc_port.c $(MGTLS_HEADERS)
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) $(HOST_MGTLS_CFLAGS) -U__unix__ -U__unix -c $< -o $@

binaries: $(EFI) $(PITH) $(USER_LIBM) $(USER_MGTLS) $(SPROUT) $(SPROUT_CMD) $(SESSIOND) $(LOGIND) $(LOGD) $(NETWORKD) $(DEVICED) $(VOLUMED) $(CLIPD) $(MOUNT) $(UNMOUNT) $(EJECT) $(LSPCI) $(LSUSB) $(LSDISK) $(DISKUTIL) $(CREW) $(ABOUT) $(VIEW) $(INFO) $(MEM) $(TIME) $(TMON) $(LOGV) $(SHOOT) $(CLEAR) $(COPY) $(LIST) $(LOCATE) $(MOVE) $(MKDIR) $(PLANT) $(TYPE) $(WAIT) $(REED) $(DEL) $(SAY) $(SHUTDOWN) $(REBOOT) $(UPTIME) $(DATE) $(VERSION) $(WHERE) $(PING) $(RESOLVE) $(FETCH) $(NETINFO) $(NETCFG) $(POWER) $(IDENTITY) $(USER_CMD)

.PHONY: mgtls
mgtls: $(USER_MGTLS)

$(BUILD_DIR)/mgtls/upstream/%.o: $(MGTLS_UPSTREAM)/%.c $(MGTLS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(MGTLS_CFLAGS) -c $< -o $@

# Mangrove is not a Unix target. Suppress wolfSSL's optional POSIX descriptor
# helper block in this generic port unit; the SINGLE_THREADED mutex primitives
# and wolfCrypt lifecycle code above that block remain compiled.
$(BUILD_DIR)/mgtls/upstream/wolfcrypt/src/wc_port.o: $(MGTLS_UPSTREAM)/wolfcrypt/src/wc_port.c $(MGTLS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(MGTLS_CFLAGS) -U__unix__ -U__unix -c $< -o $@

$(BUILD_DIR)/mgtls/%.o: libmgtls/src/%.c $(MGTLS_HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(MGTLS_CFLAGS) -c $< -o $@

$(USER_MGTLS): $(MGTLS_OBJECTS)
	@mkdir -p $(dir $@)
	rm -f $@
	$(AR) rcs $@ $^

.PHONY: mgtlstest
mgtlstest: $(MGTLS_TEST)

$(MGTLS_TEST_DIR)/main.o: userspace/mgtlstest/main.c $(USER_LIBC) $(USER_MGTLS)
	@mkdir -p $(dir $@)
	$(CC) $(MGTLS_CFLAGS) -c $< -o $@

$(MGTLS_TRACE): userspace/mgtlstest/resource_trace.c userspace/mgtlstest/resource_trace.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(MGTLS_TEST): $(MGTLS_TEST_DIR)/main.o $(MGTLS_TRACE) $(USER_CRT) $(USER_MGTLS) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		--wrap=malloc --wrap=calloc --wrap=realloc --wrap=free \
		$(USER_CRT) $(MGTLS_TEST_DIR)/main.o $(MGTLS_TRACE) $(USER_MGTLS) $(USER_LIBC)

shoot: $(SHOOT)

clear: $(CLEAR)

copy: $(COPY)

list: $(LIST)
locate: $(LOCATE)
move: $(MOVE)
mkdir: $(MKDIR)
plant: $(PLANT)
type: $(TYPE)
wait: $(WAIT)
reed: $(REED)
del: $(DEL)

say: $(SAY)

shutdown: $(SHUTDOWN)

reboot: $(REBOOT)

uptime: $(UPTIME)

date: $(DATE)

version: $(VERSION)
where: $(WHERE)

sprout: $(SPROUT)

sessiond: $(SESSIOND)

logind: $(LOGIND)

logd: $(LOGD)

networkd: $(NETWORKD)

deviced: $(DEVICED)

mount: $(MOUNT)

unmount: $(UNMOUNT)

eject: $(EJECT)

volumed: $(VOLUMED)

lspci: $(LSPCI)

lsusb: $(LSUSB)

lsdsk: $(LSDISK)

diskutil: $(DISKUTIL)

crew: $(CREW)

about: $(ABOUT)

view: $(VIEW)

info: $(INFO)

mem: $(MEM)

time: $(TIME)

tmon: $(TMON)

logv: $(LOGV)

hello: $(HELLO)

fstest: $(FSTEST)

.PHONY: castoretest
castoretest: $(CASTORETEST)

$(CASTORETEST_DIR)/main.o: userspace/castoretest/main.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(CASTORETEST): $(CASTORETEST_DIR)/main.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(CASTORETEST_DIR)/main.o $(USER_LIBC)

.PHONY: fsstress
fsstress: $(BUILD_DIR)/fsstress/fsstress.elf

FSSTRESS_OBJS := $(addprefix $(BUILD_DIR)/FsStress/,model.o engine.o main.o native.o)
$(BUILD_DIR)/FsStress/%.o: userspace/fsstress/%.c userspace/fsstress/fsstress.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -std=c17 -c $< -o $@

$(BUILD_DIR)/fsstress/fsstress.elf: $(FSSTRESS_OBJS) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $(FSSTRESS_OBJS) $(USER_LIBC)
nettest: $(NETTEST)
ping: $(PING)
resolve: $(RESOLVE)
fetch: $(FETCH)
netinfo: $(NETINFO)

netcfg: $(NETCFG)

power: $(POWER)

identity: $(IDENTITY)

user: $(USER_CMD)

mkmgfs: $(MKMGFS)

mgfsck: $(MGFSCK)

test-ovmf-discovery:
	python3 tests/guest/ovmf_firmware_test.py

test-startup-presentation:
	python3 tests/kernel/startup_presentation_test.py "$(HOST_CC)"
	python3 tests/kernel/init_trace_test.py "$(HOST_CC)"
	python3 tests/kernel/boot_log_persistence_test.py "$(HOST_CC)"

test-boot-log-capture:
	python3 tests/kernel/boot_log_diagnostic_capture_test.py "$(HOST_CC)"
	@mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Ikernel/include -Ikernel/include/usb -Iinclude \
		tests/kernel/boot_log_diagnostic_footer_test.c \
		-o $(HOST_TEST_DIR)/mangrove-boot-log-diagnostic-footer-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-boot-log-diagnostic-footer-test
	python3 tests/development/extract_boot_diagnostics_test.py

test-guest-boot-diagnostics:
	python3 tests/guest/guest_boot_diagnostics_test.py \
		--image "$(BUILD_DIR)/Mangrove/MangroveUSB.img" \
		--build-dir "$(BUILD_DIR)" --accel "$(BOOT_DIAG_ACCEL)"

.PHONY: test-qemu-display
test-qemu-display:
	PYTHONPATH=scripts python3 tests/development/qemu_display_test.py "$(MAKE)"
	@mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-variable \
		-fsanitize=address,undefined -fno-sanitize-recover=all \
		-Iboot/include -Iinclude tests/boot/fwcfg_display_test.c \
		boot/src/fwcfg_display.c -o $(HOST_TEST_DIR)/mangrove-fwcfg-display-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fwcfg-display-test

.PHONY: test-gop-modes
test-gop-modes:
	@mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-variable \
		-fsanitize=address,undefined \
		-DMANGROVE_HOST_TEST -DX250_BOOT_TRACE=1 -Iboot/include -Iinclude \
		tests/boot/gop_modes_test.c boot/src/gop_modes.c \
		-o $(HOST_TEST_DIR)/mangrove-gop-modes-trace-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-gop-modes-trace-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-variable \
		-fsanitize=address,undefined \
		-DMANGROVE_HOST_TEST -DX250_BOOT_TRACE=0 -Iboot/include -Iinclude \
		tests/boot/gop_modes_test.c boot/src/gop_modes.c \
		-o $(HOST_TEST_DIR)/mangrove-gop-modes-normal-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-gop-modes-normal-test

test-x250-boot-trace:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-function \
		-ffunction-sections \
		-fdata-sections -Wl,--gc-sections -Ikernel/include -Ikernel/include/usb -Iinclude \
		-idirafter libc/include tests/kernel/x250_boot_trace_test.c \
		-o $(HOST_TEST_DIR)/mangrove-x250-boot-trace-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-x250-boot-trace-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Ikernel/include -Ikernel/include/usb -Iinclude \
		tests/storage/xhci_storage_trace_test.c \
		-o $(HOST_TEST_DIR)/mangrove-xhci-storage-trace-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-xhci-storage-trace-test

test-rtc-build-policy:
	python3 tests/kernel/rtc_build_policy_test.py

test-power-presentation:
	python3 tests/userspace/power_presentation_test.py "$(HOST_CC)"

test-time:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror $(HOST_THREAD_FLAGS) -Itests/shared \
		-fsanitize=address,undefined -fno-builtin \
		$(HOST_KERNEL_INCLUDES) -Iinclude -idirafter libc/include \
		tests/kernel/clocksource_test.c -o $(HOST_TEST_DIR)/mangrove-clocksource-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-clocksource-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror $(HOST_THREAD_FLAGS) -Itests/shared \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Wl,--gc-sections -fno-builtin $(HOST_KERNEL_INCLUDES) \
		-Ikernel/include/usb -Ikernel/include/pci -Ikernel/include/storage \
		-Itests/shared -Iinclude -idirafter libc/include \
		tests/kernel/clocksource_timer_test.c kernel/src/clocksource.c \
		-o $(HOST_TEST_DIR)/mangrove-clocksource-timer-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-clocksource-timer-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/kernel/timekeeping_test.c \
		libc/src/time_convert.c -o $(HOST_TEST_DIR)/mangrove-timekeeping-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-timekeeping-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		$(HOST_LIBC_INCLUDE_FLAGS) tests/userspace/time_status_api_test.c \
		-o $(HOST_TEST_DIR)/mangrove-time-status-api-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-time-status-api-test
	python3 tests/userspace/time_libc_test.py "$(HOST_CC)"
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-Ikernel/include -Iinclude tests/kernel/rtc_decode_test.c \
		kernel/src/rtc_decode.c -o $(HOST_TEST_DIR)/mangrove-rtc-decode-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-rtc-decode-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror $(HOST_THREAD_FLAGS) \
		-fsanitize=address,undefined -fno-builtin \
		-Itests/shared $(HOST_KERNEL_INCLUDES) -Iinclude -idirafter libc/include \
		tests/kernel/system_clock_test.c kernel/src/rtc_decode.c \
		libc/src/time_convert.c -o $(HOST_TEST_DIR)/mangrove-system-clock-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-system-clock-test
	@echo timekeeping tests passed

TIME_QMP_BUILD_DIR ?= $(BUILD_DIR)/time-qmp
TIME_QMP_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-time-pause
test-guest-time-pause: $(EFI) $(MKMGFS) $(MGFSCK)
	$(MAKE) -j4 BUILD_DIR=$(TIME_QMP_BUILD_DIR) RTC_UTC_TRUST=1 \
		NETWORK_BOOT_DIAG=1 TIMEKEEPING_QMP_TEST=1 \
		$(TIME_QMP_BUILD_DIR)/Mangrove/pith.elf
	python3 tests/guest/guest_time_pause_test.py \
		--build-dir "$(BUILD_DIR)" \
		--test-kernel "$(TIME_QMP_BUILD_DIR)/Mangrove/pith.elf" \
		--mgfsck "$(MGFSCK)" --ovmf-code "$(OVMF_CODE_SOURCE)" \
		--ovmf-vars "$(OVMF_VARS_SOURCE)" --qemu "$(QEMU)" \
		--accel "$(TIME_QMP_ACCEL)"

.PHONY: test-ca-store
test-ca-store: $(MKMGFS) $(MGFSCK)
	python3 tests/userspace/ca_store_test.py "$(MKMGFS)" "$(MGFSCK)"

.PHONY: test-guest-mgtls test-guest-mgtls-tls test-guest-fetch-https
GUEST_MGTLS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/mgtls
GUEST_MGTLS_OUTPUT ?=
GUEST_MGTLS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
GUEST_FETCH_HTTPS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/fetch-https
GUEST_FETCH_HTTPS_OUTPUT ?=
GUEST_FETCH_HTTPS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
test-guest-mgtls:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_MGTLS_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_MGTLS_BUILD)" RTC_UTC_TRUST=1 binaries mgtlstest mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_MGTLS_BUILD)" $(if $(GUEST_MGTLS_OUTPUT),--output "$(GUEST_MGTLS_OUTPUT)") --accel "$(GUEST_MGTLS_ACCEL)" --cpus 2 --mgtls-smoke

test-guest-mgtls-tls:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_MGTLS_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_MGTLS_BUILD)" RTC_UTC_TRUST=1 binaries mgtlstest mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_MGTLS_BUILD)" $(if $(GUEST_MGTLS_OUTPUT),--output "$(GUEST_MGTLS_OUTPUT)") --accel "$(GUEST_MGTLS_ACCEL)" --cpus 2 --mgtls-tls-smoke

test-guest-fetch-https:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_FETCH_HTTPS_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_FETCH_HTTPS_BUILD)" RTC_UTC_TRUST=1 binaries mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_FETCH_HTTPS_BUILD)" $(if $(GUEST_FETCH_HTTPS_OUTPUT),--output "$(GUEST_FETCH_HTTPS_OUTPUT)") --accel "$(GUEST_FETCH_HTTPS_ACCEL)" --cpus 2 --fetch-https-smoke

.PHONY: test-terminal-api
test-terminal-api:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_LIBC_INCLUDE_FLAGS) tests/terminal/terminal_stream_api_test.c \
		libc/src/mangrove_syscall.c libc/src/line_editor.c libc/src/utf8.c \
		-Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-terminal-stream-api-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-terminal-stream-api-test

.PHONY: test-ps2-keyboard
test-ps2-keyboard:
	python3 tests/terminal/ps2_keyboard_test.py "$(HOST_CC)"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_TERMINAL_RENDER_INCLUDES) tests/kernel/acpi_i8042_test.c \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-acpi-i8042-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-acpi-i8042-test

.PHONY: test-terminal
test-terminal: test-terminal-api test-table-literal-output test-ps2-keyboard
	python3 tests/terminal/framebuffer_rect_test.py "$(HOST_CC)"
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Dmain=say_main -I. -Iinclude -Iuserspace/common \
		-idirafter libc/include -c userspace/say/main.c \
		-o $(HOST_TEST_DIR)/mangrove-say-main-render-test.o
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-Ikernel/include -Iinclude tests/terminal/utf8_decode_test.c \
		kernel/src/utf8.c libc/src/utf8.c -o $(HOST_TEST_DIR)/mangrove-utf8-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-utf8-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-function \
		$(HOST_THREAD_FLAGS) -fno-builtin -fsanitize=address,undefined -ffunction-sections \
		-fdata-sections $(HOST_TERMINAL_RENDER_INCLUDES) \
		$(HOST_MANGROVE_STRING_TEST_FLAGS) \
		tests/terminal/terminal_render_test.c kernel/src/utf8.c libc/src/utf8.c \
		libc/src/line_editor.c libc/src/string.c userspace/say/escape.c \
		userspace/common/cli_options.c $(HOST_TEST_DIR)/mangrove-say-main-render-test.o \
		-Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-terminal-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-terminal-render-test
	python3 tests/terminal/terminal_overlay_test.py "$(HOST_CC)"
	python3 tests/terminal/terminal_write_owner_test.py "$(HOST_CC)"
	python3 tests/terminal/console_input_smp_test.py "$(HOST_CC)"
	python3 tests/terminal/keyboard_repeat_smp_test.py "$(HOST_CC)"
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_MANGROVE_STRING_TEST_FLAGS) $(HOST_LIBC_INCLUDE_FLAGS) \
		tests/terminal/line_editor_prompt_render_test.c \
		libc/src/utf8.c libc/src/string.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-line-editor-prompt-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-line-editor-prompt-render-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_MANGROVE_STRING_TEST_FLAGS) $(HOST_LIBC_INCLUDE_FLAGS) \
		tests/terminal/line_editor_key_event_test.c \
		libc/src/utf8.c libc/src/string.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-line-editor-key-event-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-line-editor-key-event-test
	@echo terminal renderer, ESC parser, UTF-8, overlay, input synchronization and ownership tests passed

.PHONY: test-say
test-say:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Iinclude \
		-idirafter libc/include tests/userspace/say_escape_test.c \
		userspace/say/escape.c -o $(HOST_TEST_DIR)/mangrove-say-escape-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-say-escape-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Dmain=say_main -I. -Iinclude -Iuserspace/common \
		-idirafter libc/include \
		-c userspace/say/main.c -o $(HOST_TEST_DIR)/mangrove-say-main-test.o
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iinclude -Iuserspace/common -idirafter libc/include \
		userspace/say/escape.c userspace/common/cli_options.c \
		$(HOST_TEST_DIR)/mangrove-say-main-test.o tests/userspace/say_cli_test.c \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-say-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-say-test

.PHONY: test-font
test-font: $(FONT_ASSET) $(BUILD_DIR)/tests/terminal/font_asset_blob.o
	python3 tests/terminal/font_asset_test.py \
		--source "$(FONT_SOURCE)" --asset "$(FONT_ASSET)" \
		--converter "$(FONT_CONVERTER)"
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Ikernel/include -Iinclude \
		-idirafter libc/include tests/terminal/font_render_test.c \
		kernel/src/font.c libc/src/utf8.c \
		$(BUILD_DIR)/tests/terminal/font_asset_blob.o \
		-o $(HOST_TEST_DIR)/mangrove-font-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-font-render-test
	@echo production UNSCII native-size font tests passed

$(BUILD_DIR)/tests/terminal/font_asset_blob.o: tests/terminal/font_asset_blob.S \
		$(FONT_ASSET)
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -c $< -o $@

.PHONY: test-unicode
test-unicode:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_WCHAR_FLAGS) -Ilibc/include -Iinclude \
		tests/terminal/unicode_conversion_test.c libc/src/utf8.c libc/src/wchar.c \
		$(HOST_UNICODE_STRING_LIB) libc/src/errno.c -o $(HOST_TEST_DIR)/mangrove-unicode-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-unicode-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ilibc/include -Iinclude tests/terminal/line_editor_unicode_test.c \
		libc/src/line_editor.c libc/src/utf8.c $(HOST_LINE_EDITOR_STRING_LIB) \
		$(HOST_LINE_EDITOR_STUBS) \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-line-editor-unicode-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-line-editor-unicode-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ilibc/include -Iinclude tests/terminal/line_editor_history_test.c \
		libc/src/line_editor.c libc/src/utf8.c $(HOST_LINE_EDITOR_STRING_LIB) \
		$(HOST_LINE_EDITOR_STUBS) $(HOST_LINE_EDITOR_ASSERT_LIB) \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-line-editor-history-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-line-editor-history-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-unused-function \
		-Wno-unused-variable \
		-fno-builtin -fsanitize=address,undefined -ffunction-sections \
		-fdata-sections -Ilibc/include -Iinclude \
		tests/terminal/text_metrics_test.c libc/src/utf8.c \
		$(HOST_LINE_EDITOR_STUBS) \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-text-metrics-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-text-metrics-test

test-password:
	python3 tests/userspace/password_test.py "$(HOST_CC)"

test-random:
	$(HOST_CC_COMMAND) -std=gnu11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all $(HOST_THREAD_FLAGS) \
		-Itests/shared -Itests/kernel/random_host -Ikernel/include -Iinclude \
		-idirafter libc/include tests/kernel/random_test.c \
		kernel/src/crypto/sha256.c kernel/src/crypto/hmac_drbg_sha256.c \
		kernel/src/entropy.c kernel/src/csprng.c \
		-o $(HOST_TEST_DIR)/mangrove-random-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-random-test
	$(HOST_CC_COMMAND) -std=gnu11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all \
		-Itests/kernel/random_host \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/kernel/random_syscall_test.c kernel/src/random_syscall.c \
		-o $(HOST_TEST_DIR)/mangrove-random-syscall-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-random-syscall-test
	$(HOST_CC_COMMAND) -std=gnu11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all \
		$(HOST_LIBC_INCLUDE_FLAGS) \
		tests/userspace/random_api_test.c libc/src/random.c \
		-o $(HOST_TEST_DIR)/mangrove-random-api-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-random-api-test

test-reed:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin -fsanitize=address,undefined \
		$(HOST_LIBC_INCLUDE_FLAGS) tests/userspace/command_path_test.c userspace/common/path.c -o $(HOST_TEST_DIR)/mangrove-command-path-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-command-path-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_MANGROVE_STRING_TEST_FLAGS) $(HOST_LIBC_INCLUDE_FLAGS) \
		-Iuserspace/reed -Iuserspace/common \
		tests/userspace/reed_keymap_test.c userspace/reed/buffer.c \
		userspace/reed/config.c libc/src/utf8.c libc/src/string.c \
		tests/userspace/reed_keymap_host_stubs.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-reed-keymap-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-keymap-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-Wno-unused-variable -fno-builtin -fsanitize=address,undefined \
		-ffunction-sections -fdata-sections \
		$(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/reed -Iuserspace/common \
		tests/userspace/reed_interaction_test.c libc/src/clipboard.c userspace/clipd/clipboard.c userspace/reed/buffer.c \
		userspace/reed/config.c libc/src/string.c libc/src/utf8.c \
		tests/userspace/reed_large_document_host_stubs.c \
		$(HOST_REED_TEST_FLAGS) \
		-o $(HOST_TEST_DIR)/mangrove-reed-interaction-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-interaction-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-fno-builtin -fsanitize=address,undefined -ffunction-sections \
		-fdata-sections -DTEST_REED_RENDER $(HOST_MANGROVE_STRING_TEST_FLAGS) \
		$(HOST_TERMINAL_RENDER_INCLUDES) \
		tests/terminal/fullscreen_render_test.c libc/src/clipboard.c userspace/clipd/clipboard.c userspace/reed/buffer.c \
		userspace/reed/config.c kernel/src/utf8.c libc/src/utf8.c \
		libc/src/line_editor.c libc/src/string.c \
		tests/terminal/fullscreen_render_host_stubs.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-reed-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-render-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		$(HOST_MANGROVE_STRING_TEST_FLAGS) $(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/reed \
		tests/userspace/reed_config_test.c userspace/reed/config.c \
		userspace/common/app_directory.c libc/src/string.c -Wl,--gc-sections \
		-Wl,--wrap=realloc \
		-o $(HOST_TEST_DIR)/mangrove-reed-config-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-config-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_MANGROVE_STRING_TEST_FLAGS) \
		$(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/reed \
		tests/userspace/reed_buffer_test.c userspace/reed/buffer.c libc/src/string.c \
		libc/src/utf8.c \
		-o $(HOST_TEST_DIR)/mangrove-reed-buffer-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-buffer-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-ffunction-sections -fdata-sections \
		$(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/reed \
		tests/userspace/reed_safe_save_test.c userspace/reed/buffer.c libc/src/string.c \
		libc/src/utf8.c userspace/common/path.c \
		tests/userspace/reed_safe_save_host_stubs.c \
		$(HOST_REED_TEST_FLAGS) \
		-o $(HOST_TEST_DIR)/mangrove-reed-safe-save-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-safe-save-test
	@echo Reed buffer and safe-save tests passed

.PHONY: test-shoot test-shoot-config
test-shoot: test-shoot-config

test-shoot-config:
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Iuserspace/shoot -Iinclude \
		-idirafter libc/include -Dmalloc=shoot_config_migration_malloc \
		-c userspace/shoot/config.c \
		-o $(HOST_TEST_DIR)/mangrove-shoot-config-migration-config.o
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Iuserspace/shoot -Iinclude \
		-idirafter libc/include tests/userspace/shoot_config_migration_test.c \
		$(HOST_TEST_DIR)/mangrove-shoot-config-migration-config.o \
		userspace/common/app_directory.c \
		userspace/common/path.c $(HOST_SHOOT_CONFIG_STRING_LIB) \
		-o $(HOST_TEST_DIR)/mangrove-shoot-config-migration-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-shoot-config-migration-test

test-shoot:
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Iuserspace/shoot -Iinclude \
		-idirafter libc/include tests/userspace/shoot_exit_test.c \
		userspace/shoot/commands/exit.c -o $(HOST_TEST_DIR)/mangrove-shoot-exit-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-shoot-exit-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iuserspace/shoot -Iinclude -idirafter libc/include \
		-Dmalloc=shoot_glob_test_malloc -Dfree=shoot_glob_test_free \
		-c userspace/shoot/glob.c -o $(HOST_TEST_DIR)/mangrove-shoot-glob-test.o
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iinclude -Iuserspace/common -idirafter libc/include \
		-Dmain=del_command_main -c userspace/del/main.c \
		-o $(HOST_TEST_DIR)/mangrove-shoot-del-test.o
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iuserspace/shoot -Iinclude -idirafter libc/include \
		-Dmalloc=shoot_language_test_malloc \
		-Drealloc=shoot_language_test_realloc \
		-c userspace/shoot/language.c -o $(HOST_TEST_DIR)/mangrove-shoot-language-test.o
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iuserspace/shoot -Iinclude -idirafter libc/include \
		-Dmalloc=shoot_language_test_malloc \
		-Drealloc=shoot_language_test_realloc \
		-c userspace/shoot/script.c -o $(HOST_TEST_DIR)/mangrove-shoot-script-test.o
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iuserspace/shoot -Iinclude -idirafter libc/include \
		tests/userspace/shoot_language_test.c \
		$(HOST_TEST_DIR)/mangrove-shoot-language-test.o \
		$(HOST_TEST_DIR)/mangrove-shoot-script-test.o userspace/shoot/shell.c \
		userspace/shoot/builtin.c userspace/shoot/completion.c userspace/common/path.c \
		userspace/common/cli_options.c \
		userspace/say/escape.c \
		libc/src/utf8.c \
		$(HOST_TEST_DIR)/mangrove-shoot-glob-test.o $(HOST_TEST_DIR)/mangrove-shoot-del-test.o \
		-Wl,--gc-sections -o $(HOST_TEST_DIR)/mangrove-shoot-language-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-shoot-language-test

test-launch: test-vmm test-heap test-history

.PHONY: test-x86-cache test-framebuffer-mapping
test-x86-cache:
	python3 tests/memory/x86_cache_test.py "$(HOST_CC)"

test-framebuffer-mapping:
	python3 tests/memory/framebuffer_mapping_test.py "$(HOST_CC)"

test-vmm: test-x86-cache test-framebuffer-mapping
	python3 tests/memory/vmm_test.py "$(HOST_CC)"
	python3 tests/memory/vmm_address_space_lifetime_test.py "$(HOST_CC)"

.PHONY: test-pmm
test-pmm:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin $(HOST_THREAD_FLAGS) \
		-fsanitize=address,undefined -Ikernel/include -Iinclude \
		-Itests/shared -idirafter libc/include tests/memory/pmm_test.c \
		-o $(HOST_TEST_DIR)/mangrove-pmm-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-pmm-test

.PHONY: test-preemption-accounting
test-preemption-accounting:
	python3 tests/kernel/preemption_accounting_test.py "$(HOST_CC)"

.PHONY: test-irq-lifecycle
test-irq-lifecycle:
	python3 tests/kernel/irq_lifecycle_test.py "$(HOST_CC)"

.PHONY: test-idt
test-idt:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/kernel/idt_ist_test.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/idt-ist-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/idt-ist-test

.PHONY: test-kernel-stack test-http-wire
test-kernel-stack: test-http-wire
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -DKERNEL_STACK_DIAGNOSTICS=1 \
		-Ikernel/include -Iinclude \
		-idirafter libc/include tests/kernel/kernel_stack_test.c \
		-o $(BUILD_DIR)/tests/kernel-stack-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/kernel-stack-test

test-http-wire:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/network/http_wire_init_test.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/http-wire-init-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/http-wire-init-test

KERNEL_STACK_USAGE_BUILD ?= $(abspath $(BUILD_DIR))/stack-usage
.PHONY: kernel-stack-usage
kernel-stack-usage:
	$(MAKE) -B -j4 BUILD_DIR="$(KERNEL_STACK_USAGE_BUILD)" \
		KERNEL_STACK_USAGE=1 \
		"$(KERNEL_STACK_USAGE_BUILD)/Mangrove/pith.elf"
	python3 tools/kernel_stack_usage_report.py \
		"$(KERNEL_STACK_USAGE_BUILD)/kernel" \
		"$(KERNEL_STACK_USAGE_BUILD)/libc"
	python3 tests/kernel/kernel_stack_usage_test.py \
		"$(KERNEL_STACK_USAGE_BUILD)/kernel"

.PHONY: test-e1000
test-e1000: $(BUILD_DIR)/tests/e1000-context-test \
		$(BUILD_DIR)/tests/e1000-tx-concurrency-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/e1000-context-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/e1000-tx-concurrency-test

$(BUILD_DIR)/tests/e1000-context-test: tests/network/e1000_context_test.c \
						 kernel/src/net/e1000.c
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-DE1000_HOST_TEST \
		-Ikernel/include -Ikernel/include/pci -Iinclude \
		-idirafter libc/include $< \
		-Wl,--gc-sections -o $@

$(BUILD_DIR)/tests/e1000-tx-concurrency-test: \
			tests/network/e1000_tx_concurrency_test.c kernel/src/net/e1000.c
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin $(HOST_THREAD_FLAGS) \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-DE1000_HOST_TEST \
		-Ikernel/include -Ikernel/include/pci -Iinclude \
		-idirafter libc/include $< -Wl,--gc-sections -o $@

.PHONY: test-tcp
test-tcp:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/network/tcp_stream_test.c kernel/src/net/tcp.c \
		kernel/src/net/tcp_wire.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-tcp-stream-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-tcp-stream-test

.PHONY: test-net
test-net: test-fetch test-e1000 test-tcp
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Iinclude -Iuserspace/common -idirafter libc/include tests/network/ping_destination_test.c \
		userspace/ping/ping_args.c userspace/common/cli_options.c \
		libc/src/net.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-ping-destination-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-ping-destination-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_THREAD_FLAGS) -ffunction-sections -fdata-sections \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/network/ipv4_arp_test.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-ipv4-arp-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-ipv4-arp-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_THREAD_FLAGS) -Ikernel/include -Iinclude \
		-idirafter libc/include tests/network/udp_concurrency_test.c \
		-o $(HOST_TEST_DIR)/mangrove-udp-concurrency-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-udp-concurrency-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_THREAD_FLAGS) -Ikernel/include -Iinclude \
		-idirafter libc/include tests/network/icmp_state_test.c \
		-o $(HOST_TEST_DIR)/mangrove-icmp-state-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-icmp-state-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_THREAD_FLAGS) -ffunction-sections -fdata-sections \
		-Ikernel/include -Iinclude -idirafter libc/include \
		tests/network/net_user_table_test.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-net-user-table-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-net-user-table-test

.PHONY: test-fetch
test-fetch: test-fetch-http test-fetch-args test-fetch-transport test-fetch-sink
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-idirafter libc/include tests/userspace/fetch_url_test.c \
		userspace/fetch/fetch_url.c -o $(HOST_TEST_DIR)/mangrove-fetch-url-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-url-test
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-idirafter libc/include tests/userspace/fetch_display_test.c \
		userspace/fetch/fetch_display.c -o $(HOST_TEST_DIR)/mangrove-fetch-display-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-display-test

.PHONY: test-fetch-sink
test-fetch-sink:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wframe-larger-than=8192 \
		-Iinclude -Iuserspace/fetch -idirafter libc/include \
		-c userspace/fetch/fetch_sink_buffer.c \
		-o $(HOST_TEST_DIR)/mangrove-fetch-sink-stack.o
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-idirafter libc/include tests/userspace/fetch_sink_buffer_test.c \
		userspace/fetch/fetch_sink_buffer.c -o $(HOST_TEST_DIR)/mangrove-fetch-sink-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-sink-test

.PHONY: test-fetch-args
test-fetch-args:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-Iuserspace/common -idirafter libc/include \
		tests/userspace/fetch_args_test.c userspace/fetch/fetch_args.c \
		userspace/common/cli_options.c -o $(HOST_TEST_DIR)/mangrove-fetch-args-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-args-test

.PHONY: test-fetch-http
test-fetch-http:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-idirafter libc/include tests/userspace/fetch_http_test.c \
		userspace/fetch/http_response.c -o $(HOST_TEST_DIR)/mangrove-fetch-http-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-http-test

.PHONY: test-fetch-transport
test-fetch-transport:
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -Iinclude -Iuserspace/fetch \
		-idirafter libc/include tests/userspace/fetch_transport_test.c \
		userspace/fetch/fetch_transport.c -o $(HOST_TEST_DIR)/mangrove-fetch-transport-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-fetch-transport-test

.PHONY: test-libc
test-libc: test-unicode test-libc-link test-math test-user-tls test-atomics
	python3 tests/userspace/libc_string_test.py "$(HOST_CC)"
	python3 tests/userspace/runtime_foundations_test.py "$(HOST_CC)" "$(ELF_CC_FOR_PYTHON)"
	python3 tests/userspace/runtime_stdio_test.py "$(HOST_CC)"

.PHONY: test-atomics
test-atomics: test-atomic-orders $(USER_CRT) $(USER_LIBC) $(USER_LIBGCC)
	@mkdir -p "$(BUILD_DIR)/tests"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -O1 -g -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all $(HOST_THREAD_FLAGS) \
		-Itests/shared tests/userspace/stdatomic_test.c -o "$(BUILD_DIR)/tests/stdatomic-test"
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) "$(BUILD_DIR)/tests/stdatomic-test"
	$(CC) $(USER_CFLAGS) -c tests/userspace/stdatomic_native_probe.c \
		-o "$(BUILD_DIR)/tests/stdatomic-native-probe.o"
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) \
		-o "$(BUILD_DIR)/tests/stdatomic-native-probe.elf" $(USER_CRT) \
		"$(BUILD_DIR)/tests/stdatomic-native-probe.o" $(USER_LIBC) $(USER_LIBGCC)
	@if $(ELF_NM) -u "$(BUILD_DIR)/tests/stdatomic-native-probe.o" | \
		grep -Eq '__atomic_|__sync_'; then \
		echo "atomic probe unexpectedly requires an atomic runtime" >&2; exit 1; \
	fi
	@echo "C17 atomic host and native-link probes: PASS"

.PHONY: test-atomic-orders
test-atomic-orders:
	@mkdir -p "$(BUILD_DIR)/tests"
	@for level in 0 1 2; do \
		$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Winit-self \
			-Wuninitialized -O$$level -fsanitize=address,undefined \
			tests/userspace/stdatomic_order_test.c \
			-o "$(BUILD_DIR)/tests/atomic-order-$$level" && \
		ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) "$(BUILD_DIR)/tests/atomic-order-$$level" || exit $$?; \
	done

.PHONY: test-user-sync
test-user-sync:
	@mkdir -p "$(BUILD_DIR)/tests/user-sync-host"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -O1 -g -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all \
		-Ilibc/include -Iinclude -c libc/src/sync.c -o \
		"$(BUILD_DIR)/tests/user-sync-host/loam-sync.o"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -O1 -g -fno-builtin \
		-fsanitize=address,undefined -fno-sanitize-recover=all $(HOST_THREAD_FLAGS) \
		-Itests/kernel/user_sync_stubs -Iinclude \
		-idirafter libc/include tests/kernel/user_sync_test.c \
		kernel/src/user_sync.c \
		"$(BUILD_DIR)/tests/user-sync-host/loam-sync.o" -o \
		"$(BUILD_DIR)/tests/user-sync-host/user-sync-test"
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) "$(BUILD_DIR)/tests/user-sync-host/user-sync-test"

RUNTIME_API_LINK_OBJ := $(BUILD_DIR)/tests/runtime-api-link-probe.o
RUNTIME_API_LINK_ELF := $(BUILD_DIR)/tests/runtime-api-link-probe.elf

.PHONY: test-libc-link
test-libc-link: $(RUNTIME_API_LINK_ELF)
	@echo "Native standard-library declaration/link probe: PASS ($(RUNTIME_API_LINK_ELF))"

$(RUNTIME_API_LINK_OBJ): tests/userspace/runtime_api_link_probe.c $(wildcard libc/include/*.h libc/include/mg/*.h) $(USER_LIBC) $(USER_LIBM)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(RUNTIME_API_LINK_ELF): $(RUNTIME_API_LINK_OBJ) $(USER_CRT) $(USER_LIBM) $(USER_LIBC) $(USER_LIBGCC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(RUNTIME_API_LINK_OBJ) $(USER_LIBM) $(USER_LIBC) $(USER_LIBGCC)

.PHONY: test-math
ifneq ($(findstring _NT,$(UNAME)),)
test-math: $(USER_LIBM) $(HOST_LIBM_TEST_PREREQ)
	python3 tests/userspace/libm_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_PORTABLE)"
	python3 tests/userspace/libm_complex_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_PORTABLE)"
	python3 tests/userspace/libm_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_TEST)" --sanitized
	python3 tests/userspace/libm_complex_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_TEST)" --sanitized

$(HOST_LIBM_PORTABLE_DIR)/%.o: libc/src/math/%.c libc/src/math/math_private.h \
                               libc/include/math.h libc/include/fenv.h \
                               libc/include/complex.h
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) $(HOST_LIBM_PORTABLE_CFLAGS) -c $< -o $@

$(HOST_LIBM_PORTABLE): $(HOST_LIBM_PORTABLE_OBJS)
	@mkdir -p $(dir $@)
	rm -f $@
	$(HOST_AR) rcs $@ $^
else
test-math: $(USER_LIBM) $(HOST_LIBM_TEST_PREREQ)
	python3 tests/userspace/libm_accuracy_test.py "$(HOST_CC)" "$(USER_LIBM)"
	python3 tests/userspace/libm_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_TEST)" --sanitized
	python3 tests/userspace/libm_complex_accuracy_test.py "$(HOST_CC)" "$(USER_LIBM)"
	python3 tests/userspace/libm_complex_accuracy_test.py "$(HOST_CC)" "$(HOST_LIBM_TEST)" --sanitized
endif

$(HOST_LIBM_TEST_DIR)/%.o: libc/src/math/%.c libc/src/math/math_private.h \
                           libc/include/math.h libc/include/fenv.h \
                           libc/include/complex.h
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) $(HOST_LIBM_CFLAGS) -c $< -o $@

$(HOST_LIBM_TEST): $(HOST_LIBM_OBJS)
	@mkdir -p $(dir $@)
	rm -f $@
	$(HOST_AR) rcs $@ $^

test-heap:
	python3 tests/memory/heap_test.py "$(HOST_CC)"

.PHONY: test-slab test-slab-benchmark
test-slab:
	python3 tests/memory/slab_test.py "$(HOST_CC)"
	python3 tests/guest/guest_slab_evidence_test.py

SLAB_GUEST_BUILD ?= $(abspath $(BUILD_DIR))/slab-guest-build
SLAB_GUEST_OUTPUT ?=
SLAB_GUEST_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-slab-guest
test-slab-guest: test-slab
	$(QEMU_ACCEL_PREFLIGHT) "$(SLAB_GUEST_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(SLAB_GUEST_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=0 SLAB_CORE_GUEST_TEST=1 \
		VMM_KERNEL_RANGE_GUEST_TEST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_GUEST_BUILD)" \
		$(if $(SLAB_GUEST_OUTPUT),--output "$(SLAB_GUEST_OUTPUT)-1vcpu") --cpus 1 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_GUEST_BUILD)" \
		$(if $(SLAB_GUEST_OUTPUT),--output "$(SLAB_GUEST_OUTPUT)-2vcpu") --cpus 2 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_GUEST_BUILD)" \
		$(if $(SLAB_GUEST_OUTPUT),--output "$(SLAB_GUEST_OUTPUT)-4vcpu") --cpus 4 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"

HYBRID_GUEST_BUILD ?= $(abspath $(BUILD_DIR))/hybrid-guest-build
HYBRID_GUEST_OUTPUT ?=
.PHONY: test-hybrid-guest
test-hybrid-guest: test-slab
	$(QEMU_ACCEL_PREFLIGHT) "$(SLAB_GUEST_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(HYBRID_GUEST_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=1 SLAB_CORE_DIAGNOSTICS=1 \
		SLAB_CORE_GUEST_TEST=1 SLAB_DEEP_VALIDATION="$(SLAB_DEEP_VALIDATION)" \
		VMM_KERNEL_RANGE_GUEST_TEST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_slab_test.py --build-dir "$(HYBRID_GUEST_BUILD)" \
		$(if $(HYBRID_GUEST_OUTPUT),--output "$(HYBRID_GUEST_OUTPUT)-1vcpu") --cpus 1 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)" --hybrid-routing \
		--hybrid-cutoff "$(KERNEL_HYBRID_ALLOCATOR_CUTOFF)"
	python3 tests/guest/guest_slab_test.py --build-dir "$(HYBRID_GUEST_BUILD)" \
		$(if $(HYBRID_GUEST_OUTPUT),--output "$(HYBRID_GUEST_OUTPUT)-2vcpu") --cpus 2 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)" --hybrid-routing \
		--hybrid-cutoff "$(KERNEL_HYBRID_ALLOCATOR_CUTOFF)"
	python3 tests/guest/guest_slab_test.py --build-dir "$(HYBRID_GUEST_BUILD)" \
		$(if $(HYBRID_GUEST_OUTPUT),--output "$(HYBRID_GUEST_OUTPUT)-4vcpu") --cpus 4 \
		--accel "$(SLAB_GUEST_ACCEL)" \
		--deep-validation "$(SLAB_DEEP_VALIDATION)" --hybrid-routing \
		--hybrid-cutoff "$(KERNEL_HYBRID_ALLOCATOR_CUTOFF)"

VMM_RANGE_GUEST_BUILD ?= $(abspath $(BUILD_DIR))/vmm-range-guest-build
VMM_RANGE_GUEST_OUTPUT ?=
VMM_RANGE_GUEST_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-vmm-range-evidence test-vmm-range-guest
test-vmm-range-evidence:
	python3 tests/guest/guest_vmm_range_evidence_test.py

test-vmm-range-guest: test-vmm-range-evidence
	$(QEMU_ACCEL_PREFLIGHT) "$(VMM_RANGE_GUEST_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(VMM_RANGE_GUEST_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR="$(KERNEL_HYBRID_ALLOCATOR)" \
		VMM_KERNEL_RANGE_GUEST_TEST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_vmm_range_test.py --build-dir "$(VMM_RANGE_GUEST_BUILD)" \
		$(if $(VMM_RANGE_GUEST_OUTPUT),--output "$(VMM_RANGE_GUEST_OUTPUT)-1vcpu") --cpus 1 \
		--accel "$(VMM_RANGE_GUEST_ACCEL)" \
		--hybrid-routing "$(KERNEL_HYBRID_ALLOCATOR)"
	python3 tests/guest/guest_vmm_range_test.py --build-dir "$(VMM_RANGE_GUEST_BUILD)" \
		$(if $(VMM_RANGE_GUEST_OUTPUT),--output "$(VMM_RANGE_GUEST_OUTPUT)-2vcpu") --cpus 2 \
		--accel "$(VMM_RANGE_GUEST_ACCEL)" \
		--hybrid-routing "$(KERNEL_HYBRID_ALLOCATOR)"
	python3 tests/guest/guest_vmm_range_test.py --build-dir "$(VMM_RANGE_GUEST_BUILD)" \
		$(if $(VMM_RANGE_GUEST_OUTPUT),--output "$(VMM_RANGE_GUEST_OUTPUT)-4vcpu") --cpus 4 \
		--accel "$(VMM_RANGE_GUEST_ACCEL)" \
		--hybrid-routing "$(KERNEL_HYBRID_ALLOCATOR)"

.PHONY: test-hybrid-public-benchmark
test-hybrid-public-benchmark:
	python3 tests/memory/hybrid_public_benchmark.py --self-test

ALLOCATOR_ROUTING_OUTPUT ?= $(abspath $(BUILD_DIR))/allocator-routing-api.json
.PHONY: test-allocator-routing
test-allocator-routing:
	python3 tests/memory/hybrid_public_benchmark.py --api-check-only \
		--output "$(ALLOCATOR_ROUTING_OUTPUT)"

SLAB_NATIVE_BENCH_BUILD ?= $(abspath $(BUILD_DIR))/slab-native-bench-build
SLAB_NATIVE_BENCH_OUTPUT ?=
SLAB_NATIVE_BENCH_ACCEL ?= $(NATIVE_GUEST_ACCEL)
SLAB_NATIVE_PROFILE_BUILD ?= $(abspath $(BUILD_DIR))/slab-native-profile-build
SLAB_NATIVE_PROFILE_OUTPUT ?=
.PHONY: test-slab-native-benchmark
test-slab-native-benchmark:
	$(QEMU_ACCEL_PREFLIGHT) "$(SLAB_NATIVE_BENCH_ACCEL)"
	python3 tests/guest/guest_slab_benchmark_evidence_test.py
	$(MAKE) -B -j4 BUILD_DIR="$(SLAB_NATIVE_BENCH_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=0 SLAB_CORE_GUEST_BENCHMARK=1 \
		SLAB_CORE_GUEST_FREE_PROFILE=0 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_NATIVE_BENCH_BUILD)" \
		$(if $(SLAB_NATIVE_BENCH_OUTPUT),--output "$(SLAB_NATIVE_BENCH_OUTPUT)-1vcpu") --cpus 1 \
		--accel "$(SLAB_NATIVE_BENCH_ACCEL)" --benchmark \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_NATIVE_BENCH_BUILD)" \
		$(if $(SLAB_NATIVE_BENCH_OUTPUT),--output "$(SLAB_NATIVE_BENCH_OUTPUT)-2vcpu") --cpus 2 \
		--accel "$(SLAB_NATIVE_BENCH_ACCEL)" --benchmark \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"
	$(MAKE) -B -j4 BUILD_DIR="$(SLAB_NATIVE_PROFILE_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=0 SLAB_CORE_GUEST_BENCHMARK=1 \
		SLAB_CORE_GUEST_FREE_PROFILE=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_slab_test.py --build-dir "$(SLAB_NATIVE_PROFILE_BUILD)" \
		$(if $(SLAB_NATIVE_PROFILE_OUTPUT),--output "$(SLAB_NATIVE_PROFILE_OUTPUT)-1vcpu") --cpus 1 \
		--accel "$(SLAB_NATIVE_BENCH_ACCEL)" --benchmark --free-profile \
		--deep-validation "$(SLAB_DEEP_VALIDATION)"

test-slab-benchmark:
	python3 tests/memory/slab_benchmark.py "$(HOST_CC)"

test-mfqs:
	python3 tests/filesystems/mfqs/artifact_lifecycle_test.py
	python3 tests/filesystems/mfqs/mfqs_test.py "$(HOST_CC)"

.PHONY: test-heap-profile
test-heap-profile:
	python3 tests/memory/heap_profile_test.py "$(HOST_CC)"
	python3 tests/memory/heap_profile_analyze_test.py

HYBRID_RUNTIME_PROFILE_BUILD ?= $(abspath $(BUILD_DIR))/hybrid-runtime-profile-build
HYBRID_RUNTIME_PROFILE_OUTPUT ?=
HYBRID_RUNTIME_PROFILE_CUTOFF ?= 384
.PHONY: test-hybrid-runtime-profile-guest
test-hybrid-runtime-profile-guest: test-heap-profile
	$(QEMU_ACCEL_PREFLIGHT) "$(HEAP_PROFILE_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(HYBRID_RUNTIME_PROFILE_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=1 \
		KERNEL_HYBRID_ALLOCATOR_CUTOFF="$(HYBRID_RUNTIME_PROFILE_CUTOFF)" \
		HYBRID_RUNTIME_DIAGNOSTICS=1 RTC_UTC_TRUST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_safe_test.py --build-dir "$(HYBRID_RUNTIME_PROFILE_BUILD)" \
		$(if $(HYBRID_RUNTIME_PROFILE_OUTPUT),--output "$(HYBRID_RUNTIME_PROFILE_OUTPUT)-1vcpu") --accel "$(HEAP_PROFILE_ACCEL)" \
		--backend mgfs --repetitions 1 --readonly --negative-control \
		--heap-profile --cpus 1
	python3 tests/guest/guest_safe_test.py --build-dir "$(HYBRID_RUNTIME_PROFILE_BUILD)" \
		$(if $(HYBRID_RUNTIME_PROFILE_OUTPUT),--output "$(HYBRID_RUNTIME_PROFILE_OUTPUT)-2vcpu") --accel "$(HEAP_PROFILE_ACCEL)" \
		--backend mgfs --repetitions 1 --readonly --heap-profile --cpus 2

HEAP_PROFILE_BUILD ?= $(abspath $(BUILD_DIR))/heap-profile-build
HEAP_PROFILE_OUTPUT ?=
HEAP_PROFILE_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-heap-profile-guest
test-heap-profile-guest: test-heap-profile
	$(QEMU_ACCEL_PREFLIGHT) "$(HEAP_PROFILE_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(HEAP_PROFILE_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=0 HEAP_PROFILE_DIAGNOSTICS=1 \
		RTC_UTC_TRUST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_safe_test.py --build-dir "$(HEAP_PROFILE_BUILD)" $(if $(HEAP_PROFILE_OUTPUT),--output "$(HEAP_PROFILE_OUTPUT)-1vcpu") --accel "$(HEAP_PROFILE_ACCEL)" --backend mgfs --repetitions 1 --readonly --negative-control --heap-profile --cpus 1
	python3 tests/guest/guest_safe_test.py --build-dir "$(HEAP_PROFILE_BUILD)" $(if $(HEAP_PROFILE_OUTPUT),--output "$(HEAP_PROFILE_OUTPUT)-2vcpu") --accel "$(HEAP_PROFILE_ACCEL)" --backend mgfs --repetitions 1 --readonly --heap-profile --cpus 2

.PHONY: test-fsstress
test-fsstress:
	python3 tests/filesystems/stress/fsstress_test.py "$(HOST_CC)"
	python3 tests/guest/guest_stress_evidence_test.py

.PHONY: fsstress-host
fsstress-host: $(BUILD_DIR)/fsstress/fsstress-host

$(BUILD_DIR)/fsstress/fsstress-host: $(addprefix userspace/fsstress/,model.c engine.c main.c fsstress.h) $(FSSTRESS_HOST_ADAPTER)
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -std=c17 -O2 -Wall -Wextra -Werror -Wno-misleading-indentation $(if $(findstring _NT,$(UNAME)),-DFSSTRESS_WINDOWS_HOST=1) $(filter %.c,$^) -o $@

test-history:
	python3 tests/filesystems/mgfs/mgfs_write_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_positional_write_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_directory_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_directory_allocation_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_record_lifecycle_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_mutation_failure_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_ownership_preflight_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_mount_ownership_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_stage_cancel_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/history_fs_test.py "$(HOST_CC)"
	python3 tests/userspace/history_test.py "$(HOST_CC)"

.PHONY: test-app-directory
test-app-directory:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/app_directory_test.c \
		userspace/common/app_directory.c -o $(BUILD_DIR)/tests/app-directory-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/app-directory-test

.PHONY: test-plant
test-plant:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/plant_test.c \
		userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/plant-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/plant-test

.PHONY: test-mkdir
test-mkdir:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/mkdir_test.c \
		userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/mkdir-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/mkdir-test

.PHONY: test-del
test-del:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/del_test.c \
		userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/del-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/del-test

.PHONY: test-copy
test-copy:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/copy_test.c \
		userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/copy-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/copy-test

.PHONY: test-move
test-move:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude tests/userspace/move_test.c \
		userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/move-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/move-test

.PHONY: test-list
test-list: test-cli-options
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-fno-builtin -fsanitize=address,undefined -ffunction-sections \
		-fdata-sections \
		$(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/common \
		tests/userspace/list_render_test.c libc/src/utf8.c \
		userspace/common/cli_options.c userspace/common/path.c \
		-Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/list-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/list-render-test

.PHONY: test-cli-options
test-cli-options:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined $(HOST_LIBC_INCLUDE_FLAGS) -Iuserspace/common \
		tests/userspace/cli_options_test.c userspace/common/cli_options.c \
		-o $(BUILD_DIR)/tests/cli-options-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/cli-options-test

.PHONY: test-shoot-help
test-shoot-help:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=c17 -Wall -Wextra -Werror -fno-builtin \
		-Ilibc/include -Iinclude -Iuserspace/shoot \
		tests/userspace/shoot_help_test.c -o $(BUILD_DIR)/tests/shoot-help-test
	$(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/shoot-help-test

.PHONY: test-pager
test-pager:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-Wno-unused-variable -fno-builtin -fsanitize=address,undefined \
		-ffunction-sections -fdata-sections -Ilibc/include -Iinclude \
		tests/userspace/text_pager_test.c libc/src/utf8.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/tests/text-pager-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/text-pager-test
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-fno-builtin -fsanitize=address,undefined -ffunction-sections \
		-fdata-sections $(HOST_TERMINAL_RENDER_INCLUDES) \
		tests/terminal/fullscreen_render_test.c kernel/src/utf8.c libc/src/utf8.c \
		libc/src/line_editor.c libc/src/string.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/pager-render-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/pager-render-test

.PHONY: test-about
test-about:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ilibc/include -Iinclude -Iuserspace/common \
		tests/userspace/about_test.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/about-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/about-test

.PHONY: test-view
test-view:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ilibc/include -Iinclude tests/userspace/view_command_test.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/tests/view-command-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/view-command-test

.PHONY: test-table-literal-output
test-table-literal-output:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-Wno-unused-function -fsanitize=address,undefined \
		-Iinclude -idirafter libc/include \
		tests/userspace/table_literal_output_test.c libc/src/utf8.c \
		-o $(BUILD_DIR)/tests/table-literal-output-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/table-literal-output-test

.PHONY: test-info
test-info:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Ilibc/include -Iinclude tests/userspace/info_command_test.c \
		userspace/common/path.c \
		-Wl,--gc-sections -o $(BUILD_DIR)/tests/info-command-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/info-command-test

.PHONY: test-help
test-help:
	@mkdir -p $(BUILD_DIR)/tests
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-Iinclude -idirafter libc/include tests/userspace/help_record_test.c \
		libc/src/utf8.c -Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/help-record-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/help-record-test share/help
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-I. -Iinclude -idirafter libc/include \
		tests/userspace/help_literal_output_test.c libc/src/utf8.c \
		-Wl,--gc-sections \
		-o $(BUILD_DIR)/tests/help-literal-output-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(BUILD_DIR)/tests/help-literal-output-test
	python3 tests/userspace/help_records_test.py
	python3 tests/userspace/info_manuals_test.py

.PHONY: test-qmp-client
test-qmp-client:
	python3 tests/guest/qmp_client_test.py

.PHONY: test-artifact-lifecycle
test-artifact-lifecycle:
	python3 tests/guest/artifact_lifecycle_test.py
	python3 tests/kernel/host_fixture_test.py

.PHONY: test-windows-process
ifneq ($(findstring _NT,$(UNAME)),)
test-windows-process:
	python3 tests/toolchain/windows_process_test.py
else
test-windows-process:
	@:
endif

test-dev-tools: test-qmp-client test-artifact-lifecycle test-windows-process
	python3 tests/guest/guest_reed_watchdog_test.py
	python3 tests/guest/qemu_accel_test.py
	python3 tests/guest/reed_input_diagnostic_test.py
	python3 tests/guest/guest_mgfs_evidence_test.py
	python3 tests/guest/guest_secondary_evidence_test.py
	python3 tests/guest/guest_lifetime_evidence_test.py
	python3 tests/guest/guest_safe_evidence_test.py
	python3 tests/guest/dev_image_guard_test.py

test-spinlock-context:
	python3 tests/kernel/spinlock_context_test.py "$(HOST_CC)"

.PHONY: test-thread-reclaim-observer
test-thread-reclaim-observer:
	python3 tests/userspace/thread_reclaim_observer_test.py "$(HOST_CC)"
test-sync: test-thread-reclaim-observer

.PHONY: test-session-lifecycle test-session-reply
test-session-lifecycle:
	python3 tests/kernel/session_lifecycle_test.py "$(HOST_CC)"
test-session-reply:
	python3 tests/userspace/session_reply_test.py "$(HOST_CC)"
test-sync: test-session-reply

.PHONY: test-process-orphan-collection
test-process-orphan-collection:
	python3 tests/kernel/process_orphan_collection_test.py "$(HOST_CC)"

.PHONY: test-process-autonomous-reap test-syscall-marker
test-process-autonomous-reap:
	python3 tests/kernel/process_autonomous_reap_test.py "$(HOST_CC)"
test-syscall-marker:
	python3 tests/kernel/syscall_marker_test.py "$(HOST_CC)"
test-sync: test-process-orphan-collection test-process-autonomous-reap test-syscall-marker

.PHONY: test-ipc-waiters
test-ipc-waiters:
	python3 tests/kernel/ipc_waiter_test.py "$(HOST_CC)"

.PHONY: test-ipc-capacity
test-ipc-capacity:
	mkdir -p "$(BUILD_DIR)/tests"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -Wno-unused-function \
		-Wno-unused-variable -fno-builtin -fsanitize=address,undefined \
		-ffunction-sections -fdata-sections -Ikernel/include \
		$(HOST_LIBC_INCLUDE_FLAGS) tests/kernel/ipc_capacity_test.c -Wl,--gc-sections \
		-o "$(BUILD_DIR)/tests/ipc_capacity_test"
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) "$(BUILD_DIR)/tests/ipc_capacity_test"

test-sync: test-spinlock-context test-ipc-capacity test-ipc-waiters test-preemption-accounting \
		test-irq-lifecycle test-atomics test-user-sync test-storage-authorization \
		test-process-launch-publication
	python3 tests/filesystems/mgfs/mgfs_handoff_test.py "$(HOST_CC)"
	python3 tests/filesystems/fat32/fat_handoff_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_location_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_checked_read_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_lookup_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_lookup_callers_test.py "$(HOST_CC)"
	python3 tests/kernel/elf_checked_read_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/recovery_inspection_test.py "$(HOST_CC)"
	python3 tests/storage/init_storage_test.py "$(HOST_CC)"
	python3 tests/storage/device_snapshot_test.py "$(HOST_CC)"
	python3 tests/userspace/directory_enumeration_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/file_create_contents_syscall_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/file_replace_syscall_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_create_contents_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_unlink_pin_test.py "$(HOST_CC)"
	python3 tests/kernel/path_move_syscall_test.py "$(HOST_CC)"
	python3 tests/kernel/path_remove_syscall_test.py "$(HOST_CC)"
	python3 tests/kernel/pathname_copy_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_write_pin_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_read_only_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_create_pin_test.py "$(HOST_CC)"
	python3 tests/kernel/termination_lifecycle_test.py "$(HOST_CC)"
	python3 tests/kernel/process_reap_test.py "$(HOST_CC)"
	python3 tests/kernel/shutdown_lifecycle_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_admission_lifetime_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_file_facts_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_recovery_pin_test.py "$(HOST_CC)"
	python3 tests/kernel/scheduler_handoff_test.py
	python3 tests/kernel/scheduler_current_test.py "$(HOST_CC)" \
		--elf-cc "$(ELF_CC_FOR_PYTHON)" --elf-objdump "$(ELF_OBJDUMP_FOR_PYTHON)"
	python3 tests/kernel/mutex_test.py
	python3 tests/storage/block_gate_test.py

.PHONY: test-xhci-pci
test-xhci-pci:
	@mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror \
		-Ikernel/include/usb -Ikernel/include/pci -Iinclude \
		tests/storage/xhci_pci_routing_test.c kernel/src/usb/xhci_pci.c \
		-o $(HOST_TEST_DIR)/mangrove-xhci-pci-routing-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-xhci-pci-routing-test
	python3 tests/storage/xhci_legacy_handoff_test.py "$(HOST_CC)"

.PHONY: test-pci-config
test-pci-config:
	@mkdir -p $(HOST_TEST_DIR)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror $(HOST_THREAD_FLAGS) -fno-builtin \
		-fsanitize=address,undefined -ffunction-sections -fdata-sections \
		-DMANGROVE_HOST_TEST -Ikernel/include/pci -Ikernel/include -Iinclude \
		-idirafter libc/include tests/kernel/pci_config_serialization_test.c \
		kernel/src/pci/pci.c -Wl,--gc-sections \
		-o $(HOST_TEST_DIR)/mangrove-pci-config-serialization-test
	ASAN_OPTIONS=detect_leaks=0 \
		$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-pci-config-serialization-test

.PHONY: test-xhci-boot
test-xhci-boot:
	python3 tests/storage/xhci_port_admission_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_boot_ack_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_usb_support_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_descriptor_probe_test.py "$(HOST_CC)"
	python3 tests/storage/init_storage_test.py "$(HOST_CC)"
	python3 tests/storage/init_root_discovery_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_boot_drain_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_port_samples_test.py "$(HOST_CC)"

.PHONY: test-storage-authorization
test-storage-authorization:
	python3 tests/kernel/storage_authorization_test.py "$(HOST_CC)"

.PHONY: test-usb-image-capacity test-gpt-image
test-usb-image-capacity:
	python3 tests/storage/usb_image_capacity_test.py

.PHONY: test-usb-flash
test-usb-flash: $(MKMGFS) $(MGFSCK)
	python3 tests/storage/flash_usb_test.py --mkmgfs "$(MKMGFS)" --mgfsck "$(MGFSCK)"
	python3 tests/storage/flash_usb_tty_test.py --mkmgfs "$(MKMGFS)" --mgfsck "$(MGFSCK)"

.PHONY: test-physical-qualification test-boot-log-capture \
	test-guest-boot-diagnostics
test-physical-qualification:
	python3 tests/development/physical_qualification_test.py

GPT_TEST_IMAGE ?= $(USB_IMAGE)
test-gpt-image:
	@test -f "$(GPT_TEST_IMAGE)" || { echo "Build a USB image or set GPT_TEST_IMAGE first" >&2; exit 1; }
	python3 tests/storage/storage_coherency_test.py "$(HOST_CC)" --gpt-image="$(GPT_TEST_IMAGE)"

test-storage: test-storage-authorization test-xhci-pci test-pci-config test-xhci-boot test-usb-image-capacity test-usb-flash
	python3 tests/toolchain/gpt_image_test.py
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Werror=address-of-packed-member \
		-Ikernel/include -Ikernel/include/usb -Iinclude \
		tests/storage/xhci_regs_layout_test.c \
		-o $(HOST_TEST_DIR)/mangrove-xhci-regs-layout-test
	$(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-xhci-regs-layout-test
	python3 tests/storage/xhci_mmio_map_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_pci_admission_test.py "$(HOST_CC)"
	python3 tests/storage/ahci_signature_test.py "$(HOST_CC)"
	python3 tests/storage/storage_coherency_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/storage_format_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_label_test.py "$(HOST_CC)"
	python3 tests/filesystems/fat32/fat32_mutation_boundary_test.py "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_device_identity_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/fat_exfat_mount_identity_test.py "$(HOST_CC)"
	python3 tests/filesystems/fat32/fat32_replace_flush_test.py "$(HOST_CC)"
	python3 tests/filesystems/fat32/fat32_snapshot_stream_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_names_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_snapshot_stream_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_system_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_create_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_extension_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_delete_identity_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_zero_directory_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_label_test.py "$(HOST_CC)"
	python3 tests/filesystems/fat32/fat32_label_test.py "$(HOST_CC)"
	python3 tests/filesystems/exfat/exfat_metadata_test.py "$(HOST_CC)"
	python3 tests/filesystems/vfs/vfs_node_registration_test.py "$(HOST_CC)"
	python3 tests/storage/usb_teardown_test.py "$(HOST_CC)"
	python3 tests/storage/storage_lifecycle_race_test.py
	python3 tests/storage/storage_lifecycle_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_lifecycle_test.py "$(HOST_CC)"
	python3 tests/storage/xhci_admission_test.py "$(HOST_CC)"
	python3 tests/storage/usb_bot_test.py "$(HOST_CC)"
	python3 tests/storage/ahci_test.py "$(HOST_CC)"
	python3 tests/storage/storage_read_test.py "$(HOST_CC)"
	python3 tests/storage/usb_storage_test.py "$(HOST_CC)"

test-mgfs-version: $(MKMGFS) $(MGFSCK)
	python3 tests/filesystems/mgfs/mgfs_version_test.py $(MKMGFS) $(MGFSCK) "$(HOST_CC)"
	python3 tests/filesystems/mgfs/mgfs_checker_records_test.py "$(HOST_CC)"

test-mgfs-reconcile: $(MKMGFS) $(MGFSCK)
	python3 tests/filesystems/mgfs/mgfs_update_record_reconcile_test.py $(MKMGFS) $(MGFSCK)

check-image-deps:
	@missing=""; \
	for tool in mkfs.fat mmd mcopy python3; do \
		command -v "$$tool" >/dev/null 2>&1 || missing="$$missing $$tool"; \
	done; \
	if [ -n "$$missing" ]; then \
		echo "Missing image-build tools:$$missing" >&2; \
		if [ "$(UNAME)" = Darwin ]; then \
			echo "Install them with: brew install dosfstools mtools" >&2; \
		elif echo "$(UNAME)" | grep -q '_NT'; then \
			echo "Install with: pacman -S --needed dosfstools mingw-w64-ucrt-x86_64-mtools mingw-w64-ucrt-x86_64-python" >&2; \
		elif command -v dnf >/dev/null 2>&1 || command -v dnf5 >/dev/null 2>&1; then \
			echo "On Fedora, install them with: sudo dnf install dosfstools mtools python3" >&2; \
		else \
			echo "On Debian/Ubuntu, install them with: sudo apt-get install dosfstools mtools python3" >&2; \
		fi; \
		exit 1; \
	fi; \
	if [ ! -f "$(OVMF_VARS_SOURCE)" ]; then \
		echo "Missing UEFI firmware: $(OVMF_VARS_SOURCE)" >&2; \
		if [ "$(UNAME)" = Darwin ]; then \
			echo "Install it with: brew install qemu" >&2; \
		elif echo "$(UNAME)" | grep -q '_NT'; then \
			echo "Set OVMF_CODE_SOURCE and OVMF_VARS_SOURCE or install firmware under build/firmware" >&2; \
		elif command -v dnf >/dev/null 2>&1 || command -v dnf5 >/dev/null 2>&1; then \
			echo "On Fedora, install it with: sudo dnf install edk2-ovmf" >&2; \
		else \
			echo "On Debian/Ubuntu, install it with: sudo apt-get install ovmf" >&2; \
		fi; \
		exit 1; \
	fi

check-usb-deps: check-image-deps
	@if [ "$(UNAME)" != Darwin ] && [ "$(UNAME)" != Linux ] && ! echo "$(UNAME)" | grep -q '_NT'; then \
		echo "Unsupported host OS for usb-image: $(UNAME)" >&2; \
		exit 1; \
	fi

check-qemu-deps:
	@if ! command -v "$(QEMU)" >/dev/null 2>&1; then \
		echo "Missing QEMU executable: $(QEMU)" >&2; \
		if [ "$(UNAME)" = Darwin ]; then \
			echo "Install it with: brew install qemu" >&2; \
		elif command -v dnf >/dev/null 2>&1 || command -v dnf5 >/dev/null 2>&1; then \
			echo "On Fedora, install it with: sudo dnf install qemu-kvm qemu-system-x86 edk2-ovmf" >&2; \
		else \
			echo "On Debian/Ubuntu, install it with: sudo apt-get install qemu-system-x86 ovmf" >&2; \
		fi; \
		exit 1; \
	fi; \
	if ! "$(QEMU)" -accel help 2>/dev/null | grep -q "^[[:space:]]*$(QEMU_ACCEL)[[:space:]]*$$"; then \
		echo "$(QEMU) does not provide the required $(QEMU_ACCEL) accelerator on $(UNAME)." >&2; \
		echo "Available accelerators:" >&2; \
		"$(QEMU)" -accel help >&2; \
		exit 1; \
	fi; \
	if [ ! -f "$(OVMF_CODE_SOURCE)" ]; then \
		echo "Missing UEFI firmware: $(OVMF_CODE_SOURCE)" >&2; \
		exit 1; \
	fi
	$(QEMU_ACCEL_PREFLIGHT) "$(QEMU_ACCEL)"

qemu-warning:
	@if [ "$(UNAME)" = Darwin ] && [ "$(HOST_ARCH)" = arm64 ] && [ "$(QEMU_ACCEL)" = tcg ]; then \
		echo "Warning: Running x86_64 Mangrove under TCG software emulation on Apple Silicon; performance will be slower." >&2; \
	fi

.PHONY: check-qemu-trace-deps
check-qemu-trace-deps:
	python3 tools/check_qemu_trace.py --qemu "$(QEMU)"

dev-image: check-usb-deps binaries $(MKMGFS) $(OVMF_VARS)
	@mkdir -p $(STATE_DIR)
	./scripts/update_dev_image.sh --build-dir "$(BUILD_DIR)" --disk "$(DEV_IMAGE)" --root "$(DEV_ROOT_IMAGE)"

fresh-dev-image: check-usb-deps binaries $(MKMGFS) $(OVMF_VARS)
	@mkdir -p $(STATE_DIR)
	@echo "[FRESH] Factory-resetting persistent development image $(DEV_IMAGE)"
	./scripts/update_dev_image.sh --build-dir "$(BUILD_DIR)" --fresh --disk "$(DEV_IMAGE)" --root "$(DEV_ROOT_IMAGE)"

# The standard QEMU development environment explicitly sets its RTC to UTC.
# This assertion flows to binaries and the kernel objects needed by the image.
dev-image fresh-dev-image: override RTC_UTC_TRUST = 1

flash-image: check-usb-deps binaries $(MKMGFS) $(OVMF_VARS)
	./scripts/make_image.sh --build-dir "$(BUILD_DIR)" --fresh --root "$(FLASH_ROOT_IMAGE)" --autologin developer
	@mkdir -p $(MANGROVE_DIR)
	@python3 tools/create_usb_image_file.py --sectors "$(USB_IMAGE_SECTORS)" "$(USB_IMAGE)"
	@dd if=$(MANGROVE_DIR)/Boot.img of=$(USB_IMAGE) bs=512 seek=2048 conv=notrunc 2>/dev/null
	@dd if=$(FLASH_ROOT_IMAGE) of=$(USB_IMAGE) bs=512 seek=133120 conv=notrunc 2>/dev/null
	@echo "Created $(USB_IMAGE) ($(USB_IMAGE_SECTORS) sectors)"

# Specialist compatibility names.
image: dev-image
fresh-image: fresh-dev-image
usb-image: flash-image

QEMU_EXTRA_ARGS ?=
# Keep the old escape hatch usable without emitting two -smp options.  CPU
# topology is otherwise selected through QEMU_SMP.
QEMU_SMP_ARGS = $(if $(filter -smp -smp=%,$(QEMU_EXTRA_ARGS)),,-smp $(QEMU_SMP))

QEMU_RUN_ARGS = \
	-machine q35 \
	$(QEMU_PLATFORM_ARGS) \
	$(QEMU_DISPLAY_ARGS) \
	$(QEMU_DISPLAY_DEVICE_ARGS) \
	$(QEMU_DISPLAY_OVERRIDE_ARGS) \
	$(QEMU_SMP_ARGS) \
	-m 512M \
	-rtc base=utc,clock=$(QEMU_RTC_CLOCK) \
	-drive if=pflash,format=raw,readonly=on,file=$(OVMF_CODE) \
	-drive if=pflash,format=raw,file=$(OVMF_VARS) \
	-drive id=usb,file=$(DEV_IMAGE),format=raw,if=none \
	-netdev user,id=net0 \
	-device e1000,netdev=net0,mac=52:54:00:18:01:01 \
	-device qemu-xhci,id=xhci \
	-device usb-storage,id=boot-storage,bus=xhci.0,port=2,drive=usb,bootindex=1 \
	-device usb-kbd,id=boot-kbd,bus=xhci.0,port=1 \
	$(QEMU_EXTRA_ARGS)

run: check-qemu-deps qemu-warning dev-image
	"$(QEMU)" $(QEMU_RUN_ARGS)

# Uses run's exact platform/device arguments with private generated media.
.PHONY: diagnose-reed-input
diagnose-reed-input:
	python3 scripts/diagnose_reed_input.py --qemu "$(QEMU)" $(if $(REED_INPUT_REPLAY),--replay "$(REED_INPUT_REPLAY)") -- $(QEMU_RUN_ARGS)

run-usb: run

fresh-run: check-qemu-deps qemu-warning fresh-dev-image
	"$(QEMU)" $(QEMU_RUN_ARGS)

clean:
ifneq ($(findstring _NT,$(UNAME)),)
	@for keep in windows.local.psd1 toolchains windows-exfat firmware; do \
		if [ -e "$(BUILD_DIR)/$$keep" ]; then \
			echo "Refusing to clean $(BUILD_DIR): it contains local Windows setup ($$keep). Use a separate BUILD_DIR for build outputs." >&2; \
			exit 1; \
		fi; \
	done
endif
	@mkdir -p $(STATE_DIR)
	@if [ ! -f "$(DEV_IMAGE)" ] && [ ! -f "$(DEV_ROOT_IMAGE)" ] && [ -f "$(LEGACY_DEV_IMAGE)" ]; then \
		echo "[CLEAN] Preserving legacy MGFS state as $(DEV_ROOT_IMAGE)"; \
		cp "$(LEGACY_DEV_IMAGE)" "$(DEV_ROOT_IMAGE)"; \
	fi
	rm -rf -- "$(BUILD_DIR)"
	@echo "[CLEAN] Removed $(BUILD_DIR); preserved $(STATE_DIR)/"

# OVMF Variable
$(OVMF_VARS):
	@mkdir -p $(dir $@)
	cp $(OVMF_VARS_SOURCE) $@

# Bootloader Link
$(EFI): $(BOOT_OBJS)
	@mkdir -p $(dir $@)
	"$(BOOT_LD)" $(BOOT_LDFLAGS) -o $@ $^

# Kernel Link
$(PITH): $(ALL_KERNEL_OBJS) kernel/linker.ld
	@mkdir -p $(dir $@)
	$(LD_KERNEL) $(KERNEL_LDFLAGS) -o $@ $(ALL_KERNEL_OBJS)

$(MKMGFS): tools/mkmgfs.c libc/src/utf8.c include/mg/utf8.h include/types.h
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -O2 -Iinclude \
		tools/mkmgfs.c libc/src/utf8.c -o $@

SHOOT_C_SRCS := userspace/shoot/main.c \
                userspace/shoot/shell.c \
                userspace/shoot/builtin.c \
                userspace/shoot/config.c \
                userspace/shoot/history.c \
                userspace/shoot/completion.c \
                userspace/shoot/help.c \
                userspace/shoot/commands/exit.c \
                userspace/shoot/commands/help.c \
                userspace/shoot/commands/jump.c \
                userspace/shoot/commands/reload.c \
                userspace/shoot/commands/history.c \
                userspace/shoot/language.c \
                userspace/shoot/glob.c \
                userspace/shoot/script.c

SHOOT_OBJS := $(patsubst userspace/shoot/%.c,$(SHOOT_DIR)/%.o,$(SHOOT_C_SRCS))

USER_C_OBJS := $(SPROUT_DIR)/sprout.o \
               $(SPROUT_CMD_DIR)/sprout.o \
               $(SESSIOND_DIR)/sessiond.o \
               $(LOGIND_DIR)/main.o \
               $(LOGD_DIR)/main.o \
               $(NETWORKD_DIR)/networkd.o \
               $(DEVICED_DIR)/main.o \
               $(VOLUMED_DIR)/main.o \
               $(CLIPD_DIR)/main.o $(CLIPD_DIR)/clipboard.o \
               $(BUILD_DIR)/cliptest/main.o \
               $(BUILD_DIR)/terminal-owner-probe/main.o \
               $(MOUNT_DIR)/main.o \
               $(UNMOUNT_DIR)/main.o \
               $(EJECT_DIR)/main.o \
               $(BUILD_DIR)/userspace/volume_client.o \
               $(LSPCI_DIR)/main.o \
               $(LSUSB_DIR)/main.o \
               $(BUILD_DIR)/userspace/device_query.o \
               $(BUILD_DIR)/userspace/hardware_ids.o \
               $(LSDISK_DIR)/main.o \
               $(BUILD_DIR)/userspace/network_client.o \
               $(DISKUTIL_DIR)/main.o \
               $(STORAGE_SNAPSHOT_OBJ) \
               $(CREW_DIR)/main.o \
               $(ABOUT_DIR)/main.o \
               $(VIEW_DIR)/main.o \
               $(INFO_DIR)/main.o \
               $(MEM_DIR)/main.o \
               $(TIME_DIR)/main.o \
               $(TMON_DIR)/main.o \
               $(LOGV_DIR)/main.o \
               $(CLEAR_DIR)/clear.o \
               $(COPY_DIR)/main.o \
               $(LIST_DIR)/main.o \
               $(LOCATE_DIR)/locate.o \
               $(MOVE_DIR)/main.o \
               $(MKDIR_DIR)/main.o \
               $(PLANT_DIR)/plant.o \
               $(TYPE_DIR)/type.o \
               $(WAIT_DIR)/wait.o \
               $(DEL_DIR)/main.o \
               $(SAY_DIR)/say.o \
               $(SHUTDOWN_DIR)/shutdown.o \
               $(REBOOT_DIR)/reboot.o \
               $(UPTIME_DIR)/uptime.o \
               $(DATE_DIR)/date.o \
               $(VERSION_DIR)/version.o \
               $(WHERE_DIR)/where.o \
               $(PING_DIR)/main.o \
               $(PING_DIR)/ping_args.o \
               $(RESOLVE_DIR)/main.o \
               $(FETCH_DIR)/main.o \
               $(FETCH_DIR)/fetch_args.o \
               $(FETCH_DIR)/fetch_url.o \
               $(FETCH_DIR)/http_response.o \
               $(NETINFO_DIR)/main.o \
               $(NETCFG_DIR)/main.o \
               $(POWER_DIR)/power.o \
               $(IDENTITY_DIR)/identity.o \
               $(USER_CMD_DIR)/user.o \
               $(USER_LIBC_DIR)/syscall_c.o \
               $(USER_LIBC_DIR)/random.o \
               $(USER_LIBC_DIR)/sync.o \
               $(USER_LIBC_DIR)/string.o \
               $(USER_LIBC_DIR)/allocator.o \
               $(USER_LIBC_DIR)/clipboard.o \
               $(USER_LIBC_DIR)/stdio.o \
               $(USER_LIBC_DIR)/native.o \
               $(USER_LIBC_DIR)/line_editor.o \
               $(USER_LIBC_DIR)/net.o \
               $(USER_LIBC_DIR)/time.o \
               $(USER_LIBC_DIR)/time_convert.o \
               $(COMMAND_PATH_OBJ) \
               $(HELP_OBJ) \
               $(CLI_OPTIONS_OBJ) \
               $(TEXT_PAGER_OBJ) \
               $(BUILD_DIR)/userspace/secret_input.o \
               $(SHOOT_OBJS)
USER_DEPS := $(USER_C_OBJS:.o=.d) $(MGTLS_OBJECTS:.o=.d)

$(SPROUT_DIR)/sprout.o: userspace/sprout/main.c \
                              libc/include/mg/service.h \
                              $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/sprout -c $< -o $@

$(SPROUT_CMD_DIR)/sprout.o: userspace/sproutctl/main.c \
                             libc/include/mg/service.h \
                             userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/sproutctl -Iuserspace/common -c $< -o $@

$(BUILD_DIR)/userspace/secret_input.o: userspace/common/secret_input.c \
                                      userspace/common/secret_input.h \
                                      $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(HELP_OBJ): userspace/common/help.c userspace/common/help.h \
             libc/include/mg/filesystem.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(CLI_OPTIONS_OBJ): userspace/common/cli_options.c \
                    userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(TEXT_PAGER_OBJ): userspace/common/text_pager.c \
                   userspace/common/text_pager.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(SPROUT): $(SPROUT_DIR)/sprout.o $(USER_CRT) $(USER_LIBC) \
           $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SPROUT_DIR)/sprout.o \
		$(USER_LIBC)

$(SPROUT_CMD): $(SPROUT_CMD_DIR)/sprout.o $(HELP_OBJ) $(USER_CRT) \
               $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SPROUT_CMD_DIR)/sprout.o $(HELP_OBJ) $(USER_LIBC)

$(SESSIOND_DIR)/sessiond.o: userspace/sessiond/main.c \
                                  libc/include/mg/session.h \
                                  libc/include/mg/session_service.h \
                                  include/mangrove_version.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/sessiond -Iuserspace/common -c $< -o $@

$(SESSIOND): $(SESSIOND_DIR)/sessiond.o $(USER_CRT) $(USER_LIBC) \
            $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SESSIOND_DIR)/sessiond.o \
		$(USER_LIBC)

$(LOGIND_DIR)/main.o: userspace/logind/main.c \
                      userspace/common/secret_input.h \
                      libc/include/mg/pass.h \
                      libc/include/mg/session.h \
                      libc/include/mg/session_service.h \
                      include/mangrove_version.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/logind -Iuserspace/common -c $< -o $@

$(LOGIND): $(LOGIND_DIR)/main.o $(BUILD_DIR)/userspace/secret_input.o \
           $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LOGIND_DIR)/main.o \
		$(BUILD_DIR)/userspace/secret_input.o $(USER_LIBC)

$(NETWORKD_DIR)/networkd.o: userspace/networkd/main.c \
                           libc/include/mg/network_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/networkd -c $< -o $@

$(NETWORKD): $(NETWORKD_DIR)/networkd.o $(USER_CRT) $(USER_LIBC) \
            $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(NETWORKD_DIR)/networkd.o $(USER_LIBC)

$(DEVICED_DIR)/main.o: userspace/deviced/main.c \
                       libc/include/mg/device_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/deviced -c $< -o $@

$(DEVICED): $(DEVICED_DIR)/main.o $(USER_CRT) $(USER_LIBC) \
            $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(DEVICED_DIR)/main.o $(USER_LIBC)

$(VOLUMED_DIR)/main.o: userspace/volumed/main.c include/mg/utf8.h \
                       libc/include/mg/device_service.h \
                       libc/include/mg/volume_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/volumed -c $< -o $@

$(VOLUMED): $(VOLUMED_DIR)/main.o $(USER_CRT) $(USER_LIBC) \
            $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(VOLUMED_DIR)/main.o $(USER_LIBC)

$(BUILD_DIR)/userspace/volume_client.o: userspace/common/volume_client.c \
                                       userspace/common/volume_client.h \
                                       libc/include/mg/volume_service.h \
                                       $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(MOUNT_DIR)/main.o: userspace/mount/main.c userspace/common/help.h \
                     userspace/common/volume_client.h \
                     libc/include/mg/volume_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/mount -Iuserspace/common -c $< -o $@

$(MOUNT): $(MOUNT_DIR)/main.o $(BUILD_DIR)/userspace/volume_client.o \
          $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(MOUNT_DIR)/main.o \
		$(BUILD_DIR)/userspace/volume_client.o $(HELP_OBJ) $(USER_LIBC)

$(UNMOUNT_DIR)/main.o: userspace/unmount/main.c userspace/common/help.h \
                       userspace/common/volume_client.h \
                       libc/include/mg/volume_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/unmount -Iuserspace/common -c $< -o $@

$(UNMOUNT): $(UNMOUNT_DIR)/main.o $(BUILD_DIR)/userspace/volume_client.o \
            $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(UNMOUNT_DIR)/main.o \
		$(BUILD_DIR)/userspace/volume_client.o $(HELP_OBJ) $(USER_LIBC)

$(EJECT_DIR)/main.o: userspace/eject/main.c userspace/common/help.h \
                     userspace/common/volume_client.h \
                     libc/include/mg/volume_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/eject -Iuserspace/common -c $< -o $@

$(EJECT): $(EJECT_DIR)/main.o $(BUILD_DIR)/userspace/volume_client.o \
          $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(EJECT_DIR)/main.o \
		$(BUILD_DIR)/userspace/volume_client.o $(HELP_OBJ) $(USER_LIBC)

$(BUILD_DIR)/userspace/device_query.o: userspace/common/device_query.c \
                                       userspace/common/device_query.h \
                                       libc/include/mg/device_service.h \
                                       $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(STORAGE_SNAPSHOT_OBJ): userspace/common/storage_snapshot.c \
                         userspace/common/storage_snapshot.h \
                         libc/include/mg/device_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(BUILD_DIR)/userspace/hardware_ids.o: userspace/common/hardware_ids.c \
                                      userspace/common/hardware_ids.h \
                                      libc/include/mg/device_service.h \
                                      libc/include/mg/object.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(LSPCI_DIR)/main.o: userspace/lspci/main.c \
                     userspace/common/device_query.h \
                     userspace/common/hardware_ids.h \
                     userspace/common/help.h userspace/common/cli_options.h \
                     userspace/common/table.h \
                     libc/include/mg/device_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/lspci -Iuserspace/common -c $< -o $@

$(LSPCI): $(LSPCI_DIR)/main.o $(CLI_OPTIONS_OBJ) $(BUILD_DIR)/userspace/device_query.o \
          $(BUILD_DIR)/userspace/hardware_ids.o $(HELP_OBJ) $(USER_CRT) \
          $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LSPCI_DIR)/main.o \
		$(BUILD_DIR)/userspace/device_query.o \
		$(BUILD_DIR)/userspace/hardware_ids.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(USER_LIBC)

$(LSUSB_DIR)/main.o: userspace/lsusb/main.c \
                     userspace/common/device_query.h \
                     userspace/common/hardware_ids.h \
                     userspace/common/help.h userspace/common/cli_options.h \
                     userspace/common/table.h \
                     libc/include/mg/device_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/lsusb -Iuserspace/common -c $< -o $@

$(LSUSB): $(LSUSB_DIR)/main.o $(CLI_OPTIONS_OBJ) $(BUILD_DIR)/userspace/device_query.o \
          $(BUILD_DIR)/userspace/hardware_ids.o $(HELP_OBJ) $(USER_CRT) \
          $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LSUSB_DIR)/main.o \
		$(BUILD_DIR)/userspace/device_query.o \
		$(BUILD_DIR)/userspace/hardware_ids.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(USER_LIBC)

$(LSDISK_DIR)/main.o: userspace/lsdsk/main.c \
                     userspace/common/help.h userspace/common/cli_options.h \
                     userspace/common/storage_snapshot.h \
                     userspace/common/table.h \
                     libc/include/mg/device_service.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/lsdsk -Iuserspace/common -c $< -o $@

$(LSDISK): $(LSDISK_DIR)/main.o $(STORAGE_SNAPSHOT_OBJ) $(HELP_OBJ) $(CLI_OPTIONS_OBJ) \
          $(USER_CRT) $(USER_LIBC) \
          $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LSDISK_DIR)/main.o $(STORAGE_SNAPSHOT_OBJ) \
		$(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(USER_LIBC)

$(BUILD_DIR)/userspace/network_client.o: userspace/common/network_client.c \
                                         userspace/common/network_client.h \
                                         userspace/common/help.h \
                                         userspace/common/table.h \
                                         libc/include/mg/network_service.h \
                                         $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(DISKUTIL_DIR)/main.o: userspace/diskutil/main.c \
                        userspace/common/help.h \
                        userspace/common/storage_snapshot.h \
                        userspace/common/table.h \
                        libc/include/mg/device_service.h \
                        libc/include/mg/line_editor.h \
                        libc/include/mg/storage.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/diskutil -Iuserspace/common -c $< -o $@

$(DISKUTIL): $(DISKUTIL_DIR)/main.o $(STORAGE_SNAPSHOT_OBJ) $(HELP_OBJ) \
            $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(DISKUTIL_DIR)/main.o $(STORAGE_SNAPSHOT_OBJ) \
		$(HELP_OBJ) $(USER_LIBC)

$(CREW_DIR)/main.o: userspace/crew/main.c userspace/common/help.h \
                    userspace/common/process_format.h \
                    userspace/common/table.h libc/include/mg/inspection.h \
                    libc/include/mg/process.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/crew -Iuserspace/common -c $< -o $@

$(CREW): $(CREW_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) \
          $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(CREW_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(ABOUT_DIR)/main.o: userspace/about/main.c userspace/common/help.h \
                    include/mangrove_version.h libc/include/mg/inspection.h \
                    libc/include/mg/identity.h libc/include/mg/terminal.h \
                    $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/about -Iuserspace/common -c $< -o $@

$(ABOUT): $(ABOUT_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) \
         $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(ABOUT_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(VIEW_DIR)/main.o: userspace/view/main.c userspace/common/help.h \
                    userspace/common/text_pager.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/view -Iuserspace/common -c $< -o $@

$(VIEW): $(VIEW_DIR)/main.o $(TEXT_PAGER_OBJ) $(HELP_OBJ) $(USER_CRT) \
         $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(VIEW_DIR)/main.o $(TEXT_PAGER_OBJ) $(HELP_OBJ) \
		$(USER_LIBC)

$(INFO_DIR)/main.o: userspace/info/main.c userspace/common/help.h \
                    userspace/common/path.h userspace/common/text_pager.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/info -Iuserspace/common -c $< -o $@

$(INFO): $(INFO_DIR)/main.o $(TEXT_PAGER_OBJ) $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) \
         $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(INFO_DIR)/main.o $(TEXT_PAGER_OBJ) $(HELP_OBJ) $(COMMAND_PATH_OBJ) \
		$(USER_LIBC)

$(MEM_DIR)/main.o: userspace/mem/main.c userspace/common/help.h \
                      userspace/common/table.h \
                      libc/include/mg/inspection.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/mem -Iuserspace/common -c $< -o $@

$(MEM): $(MEM_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) \
           $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(MEM_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(TIME_DIR)/main.o: userspace/time/main.c userspace/common/help.h \
                    userspace/common/path.h libc/include/mg/process.h \
                    libc/include/mg/time.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/time -Iuserspace/common -c $< -o $@

$(TIME): $(TIME_DIR)/main.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) \
         $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(TIME_DIR)/main.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) \
		$(USER_LIBC)

$(TMON_DIR)/main.o: userspace/tmon/main.c userspace/common/help.h \
                    userspace/common/process_format.h \
                    userspace/common/table.h libc/include/mg/inspection.h \
                    libc/include/mg/memory.h libc/include/mg/terminal.h \
                    libc/include/mg/time.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/tmon -Iuserspace/common -c $< -o $@

$(TMON): $(TMON_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) \
         $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(TMON_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(LOGD_DIR)/main.o: userspace/logd/main.c libc/include/mg/log_service.h \
                    libc/include/mg/object.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/logd -c $< -o $@

$(LOGD): $(LOGD_DIR)/main.o $(USER_CRT) $(USER_LIBC) \
         $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LOGD_DIR)/main.o $(USER_LIBC)

$(LOGV_DIR)/main.o: userspace/logv/main.c userspace/common/help.h \
                    libc/include/mg/log_service.h libc/include/mg/terminal.h \
                    $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/logv -Iuserspace/common -c $< -o $@

$(LOGV): $(LOGV_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) \
         $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LOGV_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(COMMAND_PATH_OBJ): userspace/common/path.c userspace/common/path.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(CLEAR_DIR)/clear.o: userspace/clear/main.c userspace/common/help.h \
		libc/include/mg/terminal.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(CLEAR): $(CLEAR_DIR)/clear.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(CLEAR_DIR)/clear.o $(HELP_OBJ) $(USER_LIBC)

$(COPY_DIR)/main.o: userspace/copy/main.c userspace/common/help.h \
                    userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(COPY): $(COPY_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(COPY_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(LIST_DIR)/main.o: userspace/list/main.c userspace/common/path.h \
                  userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(LIST): $(LIST_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LIST_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(LOCATE_DIR)/locate.o: userspace/locate/main.c userspace/common/path.h \
                        userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(LOCATE): $(LOCATE_DIR)/locate.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(LOCATE_DIR)/locate.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(MOVE_DIR)/main.o: userspace/move/main.c userspace/common/path.h \
                  userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(MOVE): $(MOVE_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(MOVE_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(MKDIR_DIR)/main.o: userspace/mkdir/main.c userspace/common/path.h \
                     userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(MKDIR): $(MKDIR_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(MKDIR_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(PLANT_DIR)/plant.o: userspace/plant/main.c userspace/common/path.h \
                      userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(PLANT): $(PLANT_DIR)/plant.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(PLANT_DIR)/plant.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(TYPE_DIR)/type.o: userspace/type/main.c userspace/common/path.h \
                    userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(TYPE): $(TYPE_DIR)/type.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(TYPE_DIR)/type.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(WAIT_DIR)/wait.o: userspace/wait/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/wait -Iuserspace/common -c $< -o $@

$(WAIT): $(WAIT_DIR)/wait.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(WAIT_DIR)/wait.o $(HELP_OBJ) $(USER_LIBC)

$(REED_DIR)/%.o: userspace/reed/%.c userspace/reed/buffer.h \
                 userspace/reed/editor.h userspace/reed/config.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(REED_CFLAGS) -Iuserspace/reed -Iuserspace/common -c $< -o $@

$(BUILD_DIR)/userspace/app_directory.o: userspace/common/app_directory.c \
                                        userspace/common/app_directory.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(REED): $(REED_DIR)/main.o $(REED_DIR)/editor.o $(REED_DIR)/buffer.o \
         $(REED_DIR)/config.o \
         $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(BUILD_DIR)/userspace/app_directory.o \
         $(USER_CRT) $(USER_LIBC) \
         $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(REED_DIR)/main.o $(REED_DIR)/editor.o \
		$(REED_DIR)/buffer.o $(REED_DIR)/config.o $(HELP_OBJ) \
		$(COMMAND_PATH_OBJ) $(BUILD_DIR)/userspace/app_directory.o $(USER_LIBC)

$(DEL_DIR)/main.o: userspace/del/main.c userspace/common/path.h \
                   userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(DEL): $(DEL_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(DEL_DIR)/main.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(SAY_DIR)/say.o: userspace/say/main.c userspace/say/escape.h \
		userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/common -c $< -o $@

$(SAY_DIR)/escape.o: userspace/say/escape.c userspace/say/escape.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(SAY): $(SAY_DIR)/say.o $(SAY_DIR)/escape.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SAY_DIR)/say.o $(SAY_DIR)/escape.o $(HELP_OBJ) $(CLI_OPTIONS_OBJ) $(USER_LIBC)

$(SHUTDOWN_DIR)/shutdown.o: userspace/shutdown/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(SHUTDOWN): $(SHUTDOWN_DIR)/shutdown.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SHUTDOWN_DIR)/shutdown.o $(HELP_OBJ) $(USER_LIBC)

$(REBOOT_DIR)/reboot.o: userspace/reboot/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(REBOOT): $(REBOOT_DIR)/reboot.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(REBOOT_DIR)/reboot.o $(HELP_OBJ) $(USER_LIBC)

$(POWER_DIR)/power.o: userspace/power/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(POWER): $(POWER_DIR)/power.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(POWER_DIR)/power.o $(HELP_OBJ) $(USER_LIBC)

$(IDENTITY_DIR)/identity.o: userspace/identity/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(IDENTITY): $(IDENTITY_DIR)/identity.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(IDENTITY_DIR)/identity.o $(HELP_OBJ) $(USER_LIBC)

$(USER_CMD_DIR)/user.o: userspace/user/main.c userspace/common/help.h \
                        userspace/common/table.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_CMD): $(USER_CMD_DIR)/user.o $(BUILD_DIR)/userspace/secret_input.o \
             $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(USER_CMD_DIR)/user.o \
		$(BUILD_DIR)/userspace/secret_input.o $(HELP_OBJ) $(USER_LIBC)

$(UPTIME_DIR)/uptime.o: userspace/uptime/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(UPTIME): $(UPTIME_DIR)/uptime.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(UPTIME_DIR)/uptime.o $(HELP_OBJ) $(USER_LIBC)

$(DATE_DIR)/date.o: userspace/date/main.c userspace/common/help.h \
                    libc/include/mg/time.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(DATE): $(DATE_DIR)/date.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(DATE_DIR)/date.o $(HELP_OBJ) $(USER_LIBC)

$(VERSION_DIR)/version.o: userspace/version/main.c include/mangrove_version.h userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -I. -c $< -o $@

$(VERSION): $(VERSION_DIR)/version.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(VERSION_DIR)/version.o $(HELP_OBJ) $(USER_LIBC)

$(WHERE_DIR)/where.o: userspace/where/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(WHERE): $(WHERE_DIR)/where.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(WHERE_DIR)/where.o $(HELP_OBJ) $(COMMAND_PATH_OBJ) $(USER_LIBC)

$(BUILD_DIR)/Hello/hello.o: userspace/hello/main.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(HELLO): $(BUILD_DIR)/Hello/hello.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(BUILD_DIR)/Hello/hello.o $(USER_LIBC)

$(BUILD_DIR)/FsTest/fstest.o: userspace/fstest/main.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(FSTEST_PROFILE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/volume.o: userspace/fstest/volume.c userspace/common/volume_client.h userspace/common/storage_snapshot.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(FSTEST_VOLUME_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/safe.o: userspace/fstest/safe.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(FSTEST_PROFILE_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/stress.o: userspace/fstest/stress.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/stdio.o: userspace/fstest/stdio.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/time.o: userspace/fstest/time.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/device_smp.o: userspace/fstest/device_smp.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD_DIR)/FsTest/math.o: userspace/fstest/math.c $(USER_LIBM) $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -frounding-math -c $< -o $@

FSTEST_VOLUME_OBJS := $(BUILD_DIR)/FsTest/stress.o $(BUILD_DIR)/FsTest/safe.o $(BUILD_DIR)/FsTest/volume.o $(BUILD_DIR)/FsTest/stdio.o $(BUILD_DIR)/FsTest/time.o $(BUILD_DIR)/FsTest/device_smp.o $(BUILD_DIR)/FsTest/math.o $(BUILD_DIR)/userspace/volume_client.o $(BUILD_DIR)/userspace/storage_snapshot.o

$(FSTEST): $(BUILD_DIR)/FsTest/fstest.o $(FSTEST_VOLUME_OBJS) $(USER_CRT) $(USER_LIBM) $(USER_LIBC) $(USER_LIBGCC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(BUILD_DIR)/FsTest/fstest.o $(FSTEST_VOLUME_OBJS) $(USER_LIBM) $(USER_LIBC) $(USER_LIBGCC)

$(NETTEST_DIR)/nettest.o: userspace/nettest/main.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(NETTEST): $(NETTEST_DIR)/nettest.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(NETTEST_DIR)/nettest.o $(USER_LIBC)

$(PING_DIR)/main.o: userspace/ping/main.c userspace/ping/ping_args.h \
                    userspace/common/help.h userspace/common/cli_options.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/ping -c $< -o $@

$(PING_DIR)/ping_args.o: userspace/ping/ping_args.c userspace/ping/ping_args.h \
                         userspace/common/cli_options.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/ping -Iuserspace/common -c $< -o $@

$(PING): $(PING_DIR)/main.o $(PING_DIR)/ping_args.o $(CLI_OPTIONS_OBJ) $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(PING_DIR)/main.o $(PING_DIR)/ping_args.o $(CLI_OPTIONS_OBJ) $(HELP_OBJ) $(USER_LIBC)

$(RESOLVE_DIR)/main.o: userspace/resolve/main.c userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(RESOLVE): $(RESOLVE_DIR)/main.o $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(RESOLVE_DIR)/main.o $(HELP_OBJ) $(USER_LIBC)

$(FETCH_DIR)/main.o: userspace/fetch/main.c userspace/fetch/fetch_args.h \
                    userspace/fetch/fetch_url.h \
                    userspace/fetch/fetch_transport.h \
                    userspace/fetch/fetch_display.h \
                    userspace/fetch/fetch_sink_buffer.h \
                    userspace/fetch/http_response.h \
                    userspace/common/help.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -Wframe-larger-than=16384 -Werror -c $< -o $@

$(FETCH_DIR)/fetch_url.o: userspace/fetch/fetch_url.c userspace/fetch/fetch_url.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -c $< -o $@

$(FETCH_DIR)/http_response.o: userspace/fetch/http_response.c userspace/fetch/http_response.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -c $< -o $@

$(FETCH_DISPLAY): userspace/fetch/fetch_display.c \
		userspace/fetch/fetch_display.h userspace/fetch/fetch_url.h \
		userspace/fetch/http_response.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -c $< -o $@

$(FETCH_SINK_BUFFER): userspace/fetch/fetch_sink_buffer.c \
		userspace/fetch/fetch_sink_buffer.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -c $< -o $@

$(FETCH_TRANSPORT): userspace/fetch/fetch_transport.c \
		userspace/fetch/fetch_transport.h userspace/fetch/fetch_url.h \
		libc/include/mg/tls.h $(USER_MGTLS) $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -c $< -o $@

$(FETCH_DIR)/fetch_args.o: userspace/fetch/fetch_args.c userspace/fetch/fetch_args.h userspace/common/cli_options.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/fetch -Iuserspace/common -c $< -o $@

$(FETCH): $(FETCH_DIR)/main.o $(FETCH_DIR)/fetch_args.o $(FETCH_DIR)/fetch_url.o $(FETCH_DIR)/http_response.o $(FETCH_TRANSPORT) $(FETCH_DISPLAY) $(FETCH_SINK_BUFFER) $(CLI_OPTIONS_OBJ) $(HELP_OBJ) $(USER_CRT) $(USER_MGTLS) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(FETCH_DIR)/main.o $(FETCH_DIR)/fetch_args.o \
		$(FETCH_DIR)/fetch_url.o $(CLI_OPTIONS_OBJ) \
		$(FETCH_DIR)/http_response.o $(FETCH_TRANSPORT) $(FETCH_DISPLAY) \
		$(FETCH_SINK_BUFFER) \
		$(USER_MGTLS) \
		$(HELP_OBJ) $(USER_LIBC)


$(NETINFO_DIR)/main.o: userspace/netinfo/main.c \
                       userspace/common/network_client.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/netinfo -Iuserspace/common -c $< -o $@


$(NETCFG_DIR)/main.o: userspace/netcfg/main.c \
                      userspace/common/network_client.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -Iuserspace/netcfg -Iuserspace/common -c $< -o $@

$(NETINFO): $(NETINFO_DIR)/main.o $(BUILD_DIR)/userspace/network_client.o \
            $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(NETINFO_DIR)/main.o \
		$(BUILD_DIR)/userspace/network_client.o $(HELP_OBJ) $(USER_LIBC)

$(NETCFG): $(NETCFG_DIR)/main.o $(BUILD_DIR)/userspace/network_client.o \
           $(HELP_OBJ) $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(NETCFG_DIR)/main.o \
		$(BUILD_DIR)/userspace/network_client.o $(HELP_OBJ) $(USER_LIBC)

$(USER_LIBC_DIR)/syscall.o: libc/src/mangrove_syscall.s
	@mkdir -p $(dir $@)
	$(ELF_AS) -m64 -mno-red-zone -c $< -o $@

$(BUILD_DIR)/libm/%.o: libc/src/math/%.c libc/src/math/math_private.h \
                       libc/include/math.h libc/include/fenv.h \
                       libc/include/complex.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -O2 -frounding-math -c $< -o $@

$(USER_LIBM): $(LIBM_OBJS)
	@mkdir -p $(dir $@)
	rm -f $@
	$(AR) rcs $@ $^

$(USER_LIBC_DIR)/syscall_c.o: libc/src/mangrove_syscall.c libc/include/mangrove.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/random.o: libc/src/random.c libc/include/mg/random.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/sync.o: libc/src/sync.c libc/include/mg/sync.h \
		libc/include/stdatomic.h libc/include/mg/process.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/string.o: libc/src/string.c libc/include/string.h libc/include/stdint.h libc/include/stddef.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/strtok.o: libc/src/strtok.c libc/include/string.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/utf8.o: libc/src/utf8.c include/mg/utf8.h include/types.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/wchar.o: libc/src/wchar.c libc/include/wchar.h libc/include/stdlib.h \
		libc/include/errno.h libc/include/limits.h libc/include/stdio.h \
		libc/include/stdint.h libc/include/string.h include/mg/utf8.h include/types.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC): $(USER_LIBC_DIR)/syscall.o $(USER_LIBC_DIR)/syscall_c.o $(USER_LIBC_DIR)/random.o $(USER_LIBC_DIR)/sync.o $(USER_LIBC_DIR)/string.o $(USER_LIBC_DIR)/strtok.o $(USER_LIBC_DIR)/utf8.o $(USER_LIBC_DIR)/wchar.o $(USER_LIBC_DIR)/allocator.o $(USER_LIBC_DIR)/clipboard.o $(USER_LIBC_DIR)/stdio.o $(USER_LIBC_DIR)/stdio_stream.o $(USER_LIBC_DIR)/floatconv.o $(USER_LIBC_DIR)/scanf.o $(USER_LIBC_DIR)/native.o $(USER_LIBC_DIR)/line_editor.o $(USER_LIBC_DIR)/net.o $(USER_LIBC_DIR)/time.o $(USER_LIBC_DIR)/time_convert.o $(USER_LIBC_DIR)/time_standard.o $(USER_LIBC_DIR)/log.o $(USER_LIBC_DIR)/ctype.o $(USER_LIBC_DIR)/errno.o $(USER_LIBC_DIR)/error.o $(USER_LIBC_DIR)/exit.o $(USER_LIBC_DIR)/stdlib.o $(USER_LIBC_DIR)/assert.o
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^


$(USER_LIBC_DIR)/ctype.o: libc/src/ctype.c libc/include/ctype.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/errno.o: libc/src/errno.c libc/include/errno.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/error.o: libc/src/error.c libc/include/errno.h libc/include/mg/error.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/exit.o: libc/src/exit.c libc/include/stdlib.h libc/include/mg/process.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/stdlib.o: libc/src/stdlib.c libc/include/stdlib.h libc/include/ctype.h libc/include/errno.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/assert.o: libc/src/assert.c libc/include/assert.h libc/include/stdio.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/allocator.o: libc/src/allocator.c libc/include/stdlib.h libc/include/mangrove.h libc/include/string.h libc/include/errno.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/stdio.o: libc/src/stdio.c libc/src/floatconv.h libc/include/stdio.h libc/include/mangrove.h libc/include/string.h libc/include/errno.h libc/include/limits.h libc/include/stdint.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/stdio_stream.o: libc/src/stdio_stream.c libc/include/stdio.h libc/include/mangrove.h libc/include/mg/filesystem.h libc/include/mg/object.h libc/include/errno.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/floatconv.o: libc/src/floatconv.c libc/src/floatconv.h libc/include/float.h libc/include/limits.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/scanf.o: libc/src/scanf.c libc/include/stdio.h libc/include/stdlib.h libc/include/ctype.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/native.o: libc/src/native.c libc/include/mangrove.h libc/include/string.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/line_editor.o: libc/src/line_editor.c libc/include/mg/line_editor.h libc/include/mg/object.h libc/include/mg/terminal.h libc/include/string.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/net.o: libc/src/net.c libc/include/mg/net.h libc/include/mangrove_errors.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/log.o: libc/src/log.c libc/include/mg/log_service.h libc/include/mangrove.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/time.o: libc/src/time.c libc/include/mg/time.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/time_convert.o: libc/src/time_convert.c libc/include/mg/time.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_LIBC_DIR)/time_standard.o: libc/src/time_standard.c libc/include/time.h libc/include/mg/time.h libc/include/mg/error.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(USER_CRT): libc/crt/crt0.s
	@mkdir -p $(dir $@)
	$(ELF_AS) -m64 -mno-red-zone -c $< -o $@

$(SHOOT_DIR)/%.o: userspace/shoot/%.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(SHOOT): $(SHOOT_OBJS) $(HELP_OBJ) $(COMMAND_PATH_OBJ) \
          $(BUILD_DIR)/userspace/app_directory.o $(USER_CRT) $(USER_LIBC) \
          $(USER_LINKER_SCRIPT)
	@mkdir -p $(dir $@)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(SHOOT_OBJS) $(HELP_OBJ) $(COMMAND_PATH_OBJ) \
		$(BUILD_DIR)/userspace/app_directory.o $(USER_LIBC)


$(MGFSCK): tools/mgfsck.c
	@mkdir -p $(dir $@)
	$(HOST_CC_COMMAND) -std=c11 -Wall -Wextra -Werror -Wno-parentheses -Wno-unused-parameter -O2 $< -o $@

# Bootloader Compilation
$(BUILD_DIR)/boot/%.o: boot/src/%.c
	@mkdir -p $(dir $@)
	"$(BOOT_CC)" $(BOOT_CFLAGS) -c $< -o $@

$(BUILD_DIR)/boot/%.o: boot/src/%.s
	@mkdir -p $(dir $@)
	"$(BOOT_AS)" $(BOOT_ASFLAGS) -c $< -o $@

# Kernel Compilation
$(BUILD_DIR)/kernel/time_convert.o: libc/src/time_convert.c libc/include/mg/time.h
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

# PBKDF2 and the shared SHA-256 DRBG path are CPU intensive; optimize only
# these crypto units while keeping the kernel's freestanding/register rules.
$(BUILD_DIR)/kernel/password.o: private KERNEL_CFLAGS += -O2
$(BUILD_DIR)/kernel/crypto/sha256.o: private KERNEL_CFLAGS += -O2
$(BUILD_DIR)/kernel/crypto/hmac_drbg_sha256.o: private KERNEL_CFLAGS += -O2
$(BUILD_DIR)/kernel/csprng.o: private KERNEL_CFLAGS += -O2

$(BUILD_DIR)/kernel/%.o: kernel/src/%.c $(RTC_UTC_TRUST_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) $(if $(filter 1,$(RTC_UTC_TRUST)),-DRTC_UTC_TRUST=1,) -c $< -o $@

$(BUILD_DIR)/kernel/%.o: kernel/src/%.s
	@mkdir -p $(dir $@)
	$(ELF_AS) $(KERNEL_ASFLAGS) -c $< -o $@

# Upstream UNSCII conversion and font blob compilation
font: $(FONT_ASSET)

$(FONT_ASSET): $(FONT_SOURCE) $(FONT_CONVERTER)
	python3 $(FONT_CONVERTER) --source $(FONT_SOURCE) --output $@

$(BUILD_DIR)/kernel/font_blob.o: $(FONT_ASSET)
	@mkdir -p $(dir $@)
	$(OBJCOPY) -I binary -O elf64-x86-64 -B i386 $< $@

# Libc Compilation
$(BUILD_DIR)/libc/%.o: libc/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

-include $(DEPS) $(USER_DEPS)

# Explicitly opt in: isolated UTC-trusted QEMU build, firmware variables and
# media. No canonical image target is invoked and fstest is absent from normal
# payloads.
GUEST_MGFS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/mgfs
GUEST_MGFS_OUTPUT ?=
GUEST_MGFS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-mgfs
test-guest-mgfs:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_MGFS_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_MGFS_BUILD)" RTC_UTC_TRUST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_MGFS_BUILD)" $(if $(GUEST_MGFS_OUTPUT),--output "$(GUEST_MGFS_OUTPUT)") --accel "$(GUEST_MGFS_ACCEL)" --repetitions 2 --negative-control

# Build a diagnostic-only kernel that deliberately overflows one ordinary
# guarded stack, then require the two-vCPU guest to fail-stop on the guard.
GUEST_KERNEL_STACK_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/kernel-stack-overflow
GUEST_KERNEL_STACK_OUTPUT ?=
GUEST_KERNEL_STACK_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-kernel-stack
test-guest-kernel-stack:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_KERNEL_STACK_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_KERNEL_STACK_BUILD)" RTC_UTC_TRUST=1 \
		NETWORK_BOOT_DIAG=1 KERNEL_BOOT_DEBUG=1 KERNEL_STACK_DIAGNOSTICS=1 \
		KERNEL_STACK_OVERFLOW_GUEST_TEST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_kernel_stack_test.py \
		--build-dir "$(GUEST_KERNEL_STACK_BUILD)" \
		$(if $(GUEST_KERNEL_STACK_OUTPUT),--output "$(GUEST_KERNEL_STACK_OUTPUT)") \
		--accel "$(GUEST_KERNEL_STACK_ACCEL)" --repetitions 2

# Verify the system-managed Mozilla-derived CA store in a disposable image,
# including read-only access and exact contents after a native reboot.
GUEST_CA_STORE_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/ca-store
GUEST_CA_STORE_OUTPUT ?=
GUEST_CA_STORE_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-ca-store
test-guest-ca-store:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_CA_STORE_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_CA_STORE_BUILD)" RTC_UTC_TRUST=1 binaries castoretest mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_CA_STORE_BUILD)" $(if $(GUEST_CA_STORE_OUTPUT),--output "$(GUEST_CA_STORE_OUTPUT)") --accel "$(GUEST_CA_STORE_ACCEL)" --cpus 2 --ca-store-smoke

# Bounded shutdown/reboot/readback guest lifecycle for active Shoot history.
GUEST_SHUTDOWN_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/shutdown
GUEST_SHUTDOWN_OUTPUT ?=
GUEST_SHUTDOWN_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-shutdown
test-guest-shutdown:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_SHUTDOWN_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_SHUTDOWN_BUILD)" RTC_UTC_TRUST=1 binaries mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_SHUTDOWN_BUILD)" $(if $(GUEST_SHUTDOWN_OUTPUT),--output "$(GUEST_SHUTDOWN_OUTPUT)") --accel "$(GUEST_SHUTDOWN_ACCEL)" --cpus 2 --power-history-smoke

# Exercise manual login and repeated session exits on isolated two-vCPU media.
GUEST_LOGOUT_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/logout
GUEST_LOGOUT_OUTPUT ?=
GUEST_LOGOUT_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-logout
test-guest-logout:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_LOGOUT_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_LOGOUT_BUILD)" RTC_UTC_TRUST=1 binaries mkmgfs mgfsck
	python3 tests/guest/guest_logout_test.py --build-dir "$(GUEST_LOGOUT_BUILD)" $(if $(GUEST_LOGOUT_OUTPUT),--output "$(GUEST_LOGOUT_OUTPUT)") --accel "$(GUEST_LOGOUT_ACCEL)" --cpus 2

# Disposable secondary USB volumes; explicit UTC trust applies only to these guests.
GUEST_SECONDARY_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/secondary
GUEST_SECONDARY_OUTPUT ?=
GUEST_SECONDARY_ACCEL ?= $(NATIVE_GUEST_ACCEL)
GUEST_SECONDARY_REPETITIONS ?= 2
.PHONY: test-guest-secondary
test-guest-secondary:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_SECONDARY_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_SECONDARY_BUILD)" RTC_UTC_TRUST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_secondary_test.py --build-dir "$(GUEST_SECONDARY_BUILD)" $(if $(GUEST_SECONDARY_OUTPUT),--output "$(GUEST_SECONDARY_OUTPUT)") --accel "$(GUEST_SECONDARY_ACCEL)" --repetitions "$(GUEST_SECONDARY_REPETITIONS)"

# Idle physical unplug/reattach, with explicit deferred-lifetime exclusions.
GUEST_HOTPLUG_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/hotplug
GUEST_HOTPLUG_OUTPUT ?=
.PHONY: test-guest-hotplug
test-guest-hotplug:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_SECONDARY_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_HOTPLUG_BUILD)" RTC_UTC_TRUST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_secondary_test.py --hotplug --hotplug-negative-control --backend mgfs --repetitions 2 --build-dir "$(GUEST_HOTPLUG_BUILD)" $(if $(GUEST_HOTPLUG_OUTPUT),--output "$(GUEST_HOTPLUG_OUTPUT)/idle") --accel "$(GUEST_SECONDARY_ACCEL)"
	python3 tests/guest/guest_secondary_test.py --hotplug --hotplug-handles --backend mgfs --repetitions 2 --build-dir "$(GUEST_HOTPLUG_BUILD)" $(if $(GUEST_HOTPLUG_OUTPUT),--output "$(GUEST_HOTPLUG_OUTPUT)/references") --accel "$(GUEST_SECONDARY_ACCEL)"

# Actual native safe-file/Reed/Shoot paths on isolated disposable USB volumes.
GUEST_SAFE_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/safe
GUEST_SAFE_OUTPUT ?=
.PHONY: test-guest-safe
test-guest-safe:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_SECONDARY_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_SAFE_BUILD)" RTC_UTC_TRUST=1 binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_safe_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/applications") --accel "$(GUEST_SECONDARY_ACCEL)" --repetitions 2 --readonly --negative-control --faults
	python3 tests/guest/guest_lifetime_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/stage-write") --accel "$(GUEST_SECONDARY_ACCEL)" --mutation replace --kind write
	python3 tests/guest/guest_lifetime_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/stage-flush") --accel "$(GUEST_SECONDARY_ACCEL)" --mutation replace --kind flush
	python3 tests/guest/guest_lifetime_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/publication") --accel "$(GUEST_SECONDARY_ACCEL)" --mutation replace --kind write --replacement-phase publication
	python3 tests/guest/guest_lifetime_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/cleanup") --accel "$(GUEST_SECONDARY_ACCEL)" --mutation replace --kind write --replacement-phase cleanup
	python3 tests/guest/guest_lifetime_test.py --build-dir "$(GUEST_SAFE_BUILD)" $(if $(GUEST_SAFE_OUTPUT),--output "$(GUEST_SAFE_OUTPUT)/missing-fault") --accel "$(GUEST_SECONDARY_ACCEL)" --mutation replace --kind write --negative-control

# Native Reed edit/save/restore without the host UDP rendezvous used only by
# the separate stale-save conflict workflow.
GUEST_REED_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/reed
GUEST_REED_ACCEL ?= $(NATIVE_GUEST_ACCEL)
# The native Reed workflow includes MGFS preparation plus several hundred
# state-verified USB keyboard actions and framebuffer captures. The controller
# also has a per-stage no-progress watchdog for unexpected guest transitions.
GUEST_REED_TIMEOUT ?= 300
.PHONY: test-guest-reed
test-guest-reed:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_REED_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_REED_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=1 FSTEST_REED_NO_CONFLICT=1 RTC_UTC_TRUST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_safe_test.py --build-dir "$(GUEST_REED_BUILD)" \
		--backend mgfs --repetitions 1 --readonly --reed-no-conflict --keyboard-repeat \
		--cpus 2 --timeout "$(GUEST_REED_TIMEOUT)" --accel "$(GUEST_REED_ACCEL)"

# Native stale-save qualification uses a bounded guest-side file rendezvous:
# fstest replaces the opened file through VFS before Reed enters its screen.
GUEST_REED_CONFLICT_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/reed-conflict
.PHONY: test-guest-reed-conflict
test-guest-reed-conflict:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_REED_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_REED_CONFLICT_BUILD)" \
		KERNEL_HYBRID_ALLOCATOR=1 FSTEST_REED_CONFLICT_SYNC=1 \
		REED_GUEST_CONFLICT_SYNC=1 RTC_UTC_TRUST=1 \
		binaries fstest mkmgfs mgfsck
	python3 tests/guest/guest_safe_test.py --build-dir "$(GUEST_REED_CONFLICT_BUILD)" \
		--backend mgfs --repetitions 1 --cpus 2 --timeout "$(GUEST_REED_TIMEOUT)" \
		--accel "$(GUEST_REED_ACCEL)" --reed-guest-conflict-sync

# Standalone Ring 3 model-based workloads; test binaries remain opt-in.
GUEST_STRESS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/stress
GUEST_STRESS_OUTPUT ?=
.PHONY: test-guest-stress
test-guest-stress:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_SECONDARY_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(GUEST_STRESS_BUILD)" RTC_UTC_TRUST=1 binaries fstest fsstress mkmgfs mgfsck
	$(MAKE) BUILD_DIR="$(GUEST_STRESS_BUILD)" fsstress-host
	python3 tests/guest/guest_stress_test.py --build-dir "$(GUEST_STRESS_BUILD)" --host "$(GUEST_STRESS_BUILD)/fsstress/fsstress-host" $(if $(GUEST_STRESS_OUTPUT),--output "$(GUEST_STRESS_OUTPUT)") --accel "$(GUEST_SECONDARY_ACCEL)" --controls --extra-controls

.PHONY: clipd
clipd: $(CLIPD)

$(CLIPD_DIR)/%.o: userspace/clipd/%.c userspace/clipd/clipboard.h libc/include/mg/clipboard.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(CLIPD): $(CLIPD_DIR)/main.o $(CLIPD_DIR)/clipboard.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $(CLIPD_DIR)/main.o $(CLIPD_DIR)/clipboard.o $(USER_LIBC)

$(USER_LIBC_DIR)/clipboard.o: libc/src/clipboard.c libc/include/mg/clipboard.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

.PHONY: test-clipboard
test-clipboard: $(MKMGFS) $(MGFSCK)
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin -fsanitize=address,undefined \
		-ffunction-sections -fdata-sections -Iinclude -idirafter libc/include tests/userspace/clipboard_test.c \
		userspace/clipd/clipboard.c libc/src/clipboard.c libc/src/utf8.c \
		libc/src/string.c \
		$(HOST_REED_TEST_FLAGS) -o $(HOST_TEST_DIR)/mangrove-clipboard-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-clipboard-test
	python3 tests/userspace/clipboard_image_test.py $(MKMGFS) $(MGFSCK)

.PHONY: cliptest
cliptest: $(BUILD_DIR)/cliptest/cliptest.elf
$(BUILD_DIR)/cliptest/main.o: userspace/cliptest/main.c libc/include/mg/clipboard.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@
$(BUILD_DIR)/cliptest/cliptest.elf: $(BUILD_DIR)/cliptest/main.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $(BUILD_DIR)/cliptest/main.o $(USER_LIBC)

.PHONY: terminal-owner-probe
terminal-owner-probe: $(BUILD_DIR)/terminal-owner-probe/terminal-owner-probe.elf
$(BUILD_DIR)/terminal-owner-probe/main.o: tests/guest/terminal_owner_probe.c libc/include/mg/terminal.h $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD_DIR)/terminal-owner-probe/terminal-owner-probe.elf: $(BUILD_DIR)/terminal-owner-probe/main.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $< $(USER_LIBC)

.PHONY: test-reed-range-edit
test-reed: test-reed-range-edit
test-reed-range-edit:
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin -fsanitize=address,undefined \
		-Iinclude -idirafter libc/include tests/userspace/reed_range_edit_test.c \
		libc/src/utf8.c -o $(HOST_TEST_DIR)/mangrove-reed-range-edit-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-reed-range-edit-test

GUEST_CLIPBOARD_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/clipboard
GUEST_CLIPBOARD_OUTPUT ?=
GUEST_CLIPBOARD_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-clipboard
test-guest-clipboard:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_CLIPBOARD_ACCEL)"
	$(MAKE) -j4 BUILD_DIR="$(GUEST_CLIPBOARD_BUILD)" RTC_UTC_TRUST=1 binaries cliptest mkmgfs mgfsck
	python3 tests/guest/guest_clipboard_test.py --build-dir "$(GUEST_CLIPBOARD_BUILD)" \
		$(if $(GUEST_CLIPBOARD_OUTPUT),--output "$(GUEST_CLIPBOARD_OUTPUT)") --accel "$(GUEST_CLIPBOARD_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

.PHONY: test-large-safe-files test-reed-large
test-large-safe-files:
	python3 tests/filesystems/large_safe_file_test.py "$(HOST_CC)"
test-reed-large:
	ASAN_OPTIONS=detect_leaks=0 python3 tests/userspace/reed_large_document_test.py "$(HOST_CC)"

test-sync: test-large-safe-files
test-reed: test-reed-large

.PHONY: test-process-arguments argvtest test-guest-arguments randomtest test-guest-random
test-process-arguments:
	python3 tests/kernel/process_arguments_test.py "$(HOST_CC)"
	$(HOST_CC_COMMAND) -std=gnu17 -Wall -Wextra -Werror -fno-builtin \
		-fsanitize=address,undefined -I. -Iinclude -idirafter libc/include \
		tests/userspace/time_arguments_test.c -o $(HOST_TEST_DIR)/mangrove-time-arguments-test
	ASAN_OPTIONS=detect_leaks=0 $(RUN_TEST_PROCESS) $(HOST_TEST_DIR)/mangrove-time-arguments-test

.PHONY: test-process-handles
test-process-handles:
	python3 tests/kernel/process_handles_test.py "$(HOST_CC)"

.PHONY: test-process-wait
test-process-wait:
	python3 tests/kernel/process_wait_event_test.py "$(HOST_CC)"

.PHONY: test-process-launch-publication
test-process-launch-publication:
	python3 tests/kernel/process_launch_publication_test.py "$(HOST_CC)"

.PHONY: test-syscall-user-memory
test-syscall-user-memory:
	python3 tests/kernel/syscall_user_memory_test.py "$(HOST_CC)"

.PHONY: test-syscall-entry
test-syscall-entry:
	python3 tests/kernel/syscall_entry_test.py

.PHONY: test-process-memory-unmap
test-process-memory-unmap:
	python3 tests/kernel/process_memory_unmap_test.py "$(HOST_CC)"

.PHONY: test-process-interrupt
test-process-interrupt:
	python3 tests/kernel/process_interrupt_test.py "$(HOST_CC)"

# Explicit test payload; never installed in a normal development image.
argvtest: $(BUILD_DIR)/argvtest/argvtest.elf
$(BUILD_DIR)/argvtest/argvtest.o: tests/userspace/process_arguments_guest.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@
$(BUILD_DIR)/argvtest/argvtest.elf: $(BUILD_DIR)/argvtest/argvtest.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $< $(USER_LIBC)

GUEST_ARGUMENTS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/arguments
GUEST_ARGUMENTS_OUTPUT ?=
GUEST_ARGUMENTS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
test-guest-arguments:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_ARGUMENTS_ACCEL)"
	$(MAKE) -j4 BUILD_DIR="$(GUEST_ARGUMENTS_BUILD)" binaries argvtest mkmgfs mgfsck RTC_UTC_TRUST=1
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_ARGUMENTS_BUILD)" \
		$(if $(GUEST_ARGUMENTS_OUTPUT),--output "$(GUEST_ARGUMENTS_OUTPUT)") \
		--arguments-smoke --cpus 2 --no-nic --accel "$(GUEST_ARGUMENTS_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

# Explicit native userspace-thread acceptance payload; never installed in a
# normal developer image. Requires KVM for real two-vCPU qualification.
threadtest: $(THREADTEST)
$(THREADTEST_DIR)/main.o: tests/userspace/thread_lifecycle_guest.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -std=c17 -c $< -o $@
$(THREADTEST_DIR)/syscall_entry_probe.o: tests/userspace/syscall_entry_probe.s
	@mkdir -p $(dir $@)
	$(ELF_AS) $(KERNEL_ASFLAGS) -c $< -o $@
$(THREADTEST): $(THREADTEST_DIR)/main.o \
		$(THREADTEST_DIR)/syscall_entry_probe.o \
		$(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ \
		$(USER_CRT) $(THREADTEST_DIR)/main.o \
		$(THREADTEST_DIR)/syscall_entry_probe.o $(USER_LIBC)

GUEST_THREADS_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/threads
GUEST_THREADS_OUTPUT ?=
GUEST_THREADS_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-guest-threads
test-guest-threads:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_THREADS_ACCEL)"
	$(MAKE) -j4 BUILD_DIR="$(GUEST_THREADS_BUILD)" binaries threadtest mkmgfs mgfsck RTC_UTC_TRUST=1
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_THREADS_BUILD)" \
		$(if $(GUEST_THREADS_OUTPUT),--output "$(GUEST_THREADS_OUTPUT)") \
		--thread-smoke --cpus 2 --no-nic --repetitions 3 \
		--accel "$(GUEST_THREADS_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_THREADS_BUILD)" \
		$(if $(GUEST_THREADS_OUTPUT),--output "$(GUEST_THREADS_OUTPUT)-4vcpu") \
		--thread-smoke --cpus 4 --no-nic --repetitions 1 \
		--accel "$(GUEST_THREADS_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

SMP_SCHEDULER_GUEST_BUILD ?= $(abspath $(BUILD_DIR))/smp-scheduler-guest-build
SMP_SCHEDULER_GUEST_OUTPUT ?= $(abspath $(BUILD_DIR))/smp-scheduler-guest-$(shell date -u +%Y%m%dT%H%M%SZ)
SMP_SCHEDULER_GUEST_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-scheduler-smp-evidence test-guest-scheduler-smp
test-scheduler-smp-evidence:
	python3 tests/guest/guest_scheduler_smp_evidence_test.py
	python3 tests/guest/guest_scheduler_contention_evidence_test.py

test-guest-scheduler-smp: test-scheduler-smp-evidence
	$(QEMU_ACCEL_PREFLIGHT) "$(SMP_SCHEDULER_GUEST_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(SMP_SCHEDULER_GUEST_BUILD)" \
		SCHEDULER_CONTENTION_GUEST_TEST=1 \
		binaries threadtest mkmgfs mgfsck RTC_UTC_TRUST=1
	python3 tests/guest/guest_scheduler_smp_test.py \
		--build-dir "$(SMP_SCHEDULER_GUEST_BUILD)" \
		--output "$(SMP_SCHEDULER_GUEST_OUTPUT)-1vcpu" --cpus 1 \
		--require-contention \
		--accel "$(SMP_SCHEDULER_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_scheduler_smp_test.py \
		--build-dir "$(SMP_SCHEDULER_GUEST_BUILD)" \
		--output "$(SMP_SCHEDULER_GUEST_OUTPUT)-2vcpu" --cpus 2 \
		--require-contention \
		--accel "$(SMP_SCHEDULER_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_scheduler_smp_test.py \
		--build-dir "$(SMP_SCHEDULER_GUEST_BUILD)" \
		--output "$(SMP_SCHEDULER_GUEST_OUTPUT)-4vcpu" --cpus 4 \
		--require-contention \
		--accel "$(SMP_SCHEDULER_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

SMP_DEVICE_GUEST_BUILD ?= $(abspath $(BUILD_DIR))/smp-device-guest-build
SMP_DEVICE_GUEST_OUTPUT ?= $(abspath $(BUILD_DIR))/smp-device-guest-$(shell date -u +%Y%m%dT%H%M%SZ)
SMP_DEVICE_GUEST_ACCEL ?= $(NATIVE_GUEST_ACCEL)
.PHONY: test-device-smp-evidence test-guest-device-smp
test-device-smp-evidence:
	python3 tests/guest/guest_device_smp_evidence_test.py

test-guest-device-smp: test-device-smp-evidence
	$(QEMU_ACCEL_PREFLIGHT) "$(SMP_DEVICE_GUEST_ACCEL)"
	$(MAKE) -B -j4 BUILD_DIR="$(SMP_DEVICE_GUEST_BUILD)" \
		binaries fstest mkmgfs mgfsck RTC_UTC_TRUST=1
	python3 tests/guest/guest_device_smp_test.py \
		--build-dir "$(SMP_DEVICE_GUEST_BUILD)" --mode storage --cpus 2 \
		--output "$(SMP_DEVICE_GUEST_OUTPUT)-storage-2vcpu" \
		--accel "$(SMP_DEVICE_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_device_smp_test.py \
		--build-dir "$(SMP_DEVICE_GUEST_BUILD)" --mode storage --cpus 4 \
		--output "$(SMP_DEVICE_GUEST_OUTPUT)-storage-4vcpu" \
		--accel "$(SMP_DEVICE_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_device_smp_test.py \
		--build-dir "$(SMP_DEVICE_GUEST_BUILD)" --mode network --cpus 2 \
		--output "$(SMP_DEVICE_GUEST_OUTPUT)-network-2vcpu" \
		--accel "$(SMP_DEVICE_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"
	python3 tests/guest/guest_device_smp_test.py \
		--build-dir "$(SMP_DEVICE_GUEST_BUILD)" --mode network --cpus 4 \
		--output "$(SMP_DEVICE_GUEST_OUTPUT)-network-4vcpu" \
		--accel "$(SMP_DEVICE_GUEST_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

randomtest: $(BUILD_DIR)/randomtest/randomtest.elf
$(BUILD_DIR)/randomtest/randomtest.o: tests/userspace/random_guest.c $(USER_LIBC)
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@
$(BUILD_DIR)/randomtest/randomtest.elf: $(BUILD_DIR)/randomtest/randomtest.o $(USER_CRT) $(USER_LIBC) $(USER_LINKER_SCRIPT)
	$(LD_KERNEL) -z max-page-size=0x1000 -T $(USER_LINKER_SCRIPT) -o $@ $(USER_CRT) $< $(USER_LIBC)

GUEST_RANDOM_BUILD ?= $(abspath $(BUILD_DIR))/guest-builds/random
GUEST_RANDOM_OUTPUT ?=
GUEST_RANDOM_ACCEL ?= $(NATIVE_GUEST_ACCEL)
test-guest-random:
	$(QEMU_ACCEL_PREFLIGHT) "$(GUEST_RANDOM_ACCEL)"
	$(MAKE) -j4 BUILD_DIR="$(GUEST_RANDOM_BUILD)" RTC_UTC_TRUST=1 binaries randomtest mkmgfs mgfsck
	python3 tests/guest/guest_mgfs_test.py --build-dir "$(GUEST_RANDOM_BUILD)" \
		$(if $(GUEST_RANDOM_OUTPUT),--output "$(GUEST_RANDOM_OUTPUT)") \
		--random-smoke --cpus 2 --no-nic --accel "$(GUEST_RANDOM_ACCEL)" \
		--ovmf-code "$(OVMF_CODE_SOURCE)" --ovmf-vars "$(OVMF_VARS_SOURCE)"

test-sync: test-process-arguments
test-sync: test-process-wait
test-sync: test-process-handles
test-sync: test-syscall-user-memory
test-sync: test-process-memory-unmap
test-sync: test-process-interrupt
test-sync: test-process-thread-lifecycle test-process-thread-termination \
		test-process-thread-api test-scheduler-process-cpu \
		test-scheduler-handoff-lifetime test-scheduler-deferred-release
test-sync: test-user-context
test-sync: test-user-tls

.PHONY: test-user-context
test-user-context:
	python3 tests/kernel/user_context_test.py "$(HOST_CC)" \
		"$(ELF_CC_FOR_PYTHON)" "$(ELF_OBJDUMP_FOR_PYTHON)"
	python3 tests/kernel/user_regions_test.py "$(HOST_CC)"

.PHONY: test-user-tls
test-user-tls: test-libc-link $(PING)
	python3 tests/userspace/tls_model_test.py "$(HOST_CC)" \
		"$(RUNTIME_API_LINK_OBJ)" "$(RUNTIME_API_LINK_ELF)" "$(PING)"

.PHONY: test-process-thread-lifecycle test-process-thread-termination \
	test-process-thread-api test-scheduler-process-cpu \
	test-scheduler-handoff-lifetime test-scheduler-deferred-release
test-process-thread-lifecycle:
	python3 tests/kernel/process_thread_lifecycle_test.py "$(HOST_CC)"

test-process-thread-termination:
	python3 tests/kernel/process_thread_termination_test.py "$(HOST_CC)"

test-process-thread-api:
	python3 tests/kernel/process_thread_api_test.py "$(HOST_CC)"

test-scheduler-process-cpu:
	python3 tests/kernel/scheduler_process_cpu_snapshot_test.py "$(HOST_CC)"

test-scheduler-handoff-lifetime:
	python3 tests/kernel/scheduler_handoff_lifetime_test.py "$(HOST_CC)"

test-scheduler-deferred-release:
	python3 tests/kernel/scheduler_deferred_release_test.py "$(HOST_CC)"
