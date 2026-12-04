CC ?= gcc
CFLAGS += -std=c17 -Wall -Wextra -pedantic -Wdeclaration-after-statement -MMD -ggdb

BUILD_DIR = build
SRC_DIR = src

TARGETS = $(BUILD_DIR)/f3write $(BUILD_DIR)/f3read
EXTRA_TARGETS = $(BUILD_DIR)/f3probe $(BUILD_DIR)/f3brew $(BUILD_DIR)/f3fix

PREFIX = /usr/local
INSTALL = install
LN = ln
UNLINK = unlink

ifndef OS
	OS = $(shell uname -s)
endif

# Native Windows build with MinGW-w64 (e.g. from MSYS2).
ifneq ($(findstring mingw,$(shell $(CC) -dumpmachine)),)
	MINGW = yes
endif

ifeq ($(MINGW), yes)
	# Replacements for <err.h>, <argp.h>, and <parted/parted.h>.
	CFLAGS += -I$(SRC_DIR)/win/include
	# The programs need a stack larger than the default of Windows.
	LDFLAGS += -static -Wl,--stack,4000000
	COMPAT_OBJS = $(BUILD_DIR)/win/compat.o $(BUILD_DIR)/win/argp.o
	BLOCKDEV_OBJS = $(BUILD_DIR)/win/blockdev.o $(BUILD_DIR)/win/windisk.o \
		$(BUILD_DIR)/win/replug.o
	PARTED_OBJS = $(BUILD_DIR)/win/parted.o $(BUILD_DIR)/win/windisk.o
	TIME_LIBS = -lpthread
	STOP_OBJS = $(BUILD_DIR)/win/stop.o
	FILEIO_OBJS = $(BUILD_DIR)/win/fileio.o $(BUILD_DIR)/win/fsinfo.o
	SPEEDIO_OBJS = $(BUILD_DIR)/win/speedio.o $(BUILD_DIR)/win/fsinfo.o
	# Manifest: UTF-8 code page, Windows 10/11, no elevation.
	TOOL_RES = $(BUILD_DIR)/win/tool.res.o
	WINDRES ?= windres
	BLOCKDEV_LIBS = -lsetupapi -lcfgmgr32
	PARTED_LIBS = -lsetupapi -lcfgmgr32 -lole32
else
	FILEIO_OBJS = $(BUILD_DIR)/libfileio.o
	SPEEDIO_OBJS = $(BUILD_DIR)/speedio_posix.o
	BLOCKDEV_LIBS = -ludev
	PARTED_LIBS = -lparted
	ifneq ($(OS), Linux)
		ARGP = /usr/local
		ifeq ($(OS), Darwin)
			ifneq ($(shell command -v brew),)
				ARGP = $(shell brew --prefix)
			endif
		endif
		CFLAGS += -I$(ARGP)/include
		LDFLAGS += -L$(ARGP)/lib -largp
	endif
endif

# f3speed needs unbuffered I/O: O_DIRECT on Linux, or Windows.
ifneq ($(MINGW)$(filter Linux,$(OS)),)
	EXTRA_TARGETS += $(BUILD_DIR)/f3speed
endif

# Progress lines and safe stop, shared by every tool.
MR_OBJS = $(BUILD_DIR)/libmr.o $(BUILD_DIR)/libstop.o $(STOP_OBJS)
THREAD_LIBS = -lpthread

ifeq ($(MINGW), yes)
# On Windows, `make' builds every tool.
all: $(TARGETS) extra
else
all: $(TARGETS)
endif
extra: $(EXTRA_TARGETS)

docker:
	docker build -f Dockerfile -t f3:latest .

install: all
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/bin
	$(INSTALL) -m755 $(TARGETS) $(DESTDIR)$(PREFIX)/bin
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/share/man/man1
	$(INSTALL) -m644 man/f3read.1 $(DESTDIR)$(PREFIX)/share/man/man1
	$(LN) -sf f3read.1 $(DESTDIR)$(PREFIX)/share/man/man1/f3write.1

install-extra: extra
	$(INSTALL) -d $(DESTDIR)$(PREFIX)/bin
	$(INSTALL) -m755 $(EXTRA_TARGETS) $(DESTDIR)$(PREFIX)/bin

uninstall: uninstall-extra
	cd $(DESTDIR)$(PREFIX)/bin ; rm $(notdir $(TARGETS))
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/f3read.1
	$(UNLINK) $(DESTDIR)$(PREFIX)/share/man/man1/f3write.1

uninstall-extra:
	cd $(DESTDIR)$(PREFIX)/bin ; rm $(notdir $(EXTRA_TARGETS))

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/win/%.o: $(SRC_DIR)/win/%.c | $(BUILD_DIR)/win
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/win:
	mkdir -p $(BUILD_DIR)/win

$(BUILD_DIR)/win/tool.res.o: $(SRC_DIR)/win/tool.rc $(SRC_DIR)/win/tool.manifest | $(BUILD_DIR)/win
	$(WINDRES) --include-dir=$(SRC_DIR)/win -O coff -o $@ $<

$(BUILD_DIR)/f3write: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libfile.o $(BUILD_DIR)/libflow.o $(BUILD_DIR)/f3write.o $(BUILD_DIR)/libspeed.o $(MR_OBJS) $(FILEIO_OBJS) $(COMPAT_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/f3read: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libfile.o $(BUILD_DIR)/libflow.o $(BUILD_DIR)/f3read.o $(BUILD_DIR)/libspeed.o $(MR_OBJS) $(FILEIO_OBJS) $(COMPAT_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/f3probe: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libflow.o $(BUILD_DIR)/libdevs.o $(BUILD_DIR)/libprobe.o $(BUILD_DIR)/f3probe.o $(BLOCKDEV_OBJS) $(COMPAT_OBJS) $(MR_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(TIME_LIBS) $(BLOCKDEV_LIBS) $(THREAD_LIBS)

$(BUILD_DIR)/f3brew: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libflow.o $(BUILD_DIR)/libdevs.o $(BUILD_DIR)/f3brew.o $(BLOCKDEV_OBJS) $(COMPAT_OBJS) $(MR_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(TIME_LIBS) $(BLOCKDEV_LIBS) $(THREAD_LIBS)

$(BUILD_DIR)/f3fix: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/f3fix.o $(PARTED_OBJS) $(COMPAT_OBJS) $(MR_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) $(PARTED_LIBS) $(THREAD_LIBS)

$(BUILD_DIR)/f3speed: $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libspeed.o $(BUILD_DIR)/f3speed.o $(SPEEDIO_OBJS) $(MR_OBJS) $(COMPAT_OBJS) $(TOOL_RES)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

# Tests: `make check' builds and runs the unit tests in tests/, then
# tests/cli.sh against the tools that were built.
TEST_DIR = tests
TEST_PROGS = $(BUILD_DIR)/tests/test_units $(BUILD_DIR)/tests/test_mr 	$(BUILD_DIR)/tests/test_stop $(BUILD_DIR)/tests/test_speed
TEST_HELPERS = $(BUILD_DIR)/tests/stop_stdin
ifeq ($(MINGW), yes)
TEST_PROGS += $(BUILD_DIR)/tests/test_replug
endif

# The app and its tests, on MinGW.
ifeq ($(MINGW), yes)
include $(SRC_DIR)/gui/gui.mk
endif

$(BUILD_DIR)/tests/%.o: $(TEST_DIR)/%.c | $(BUILD_DIR)/tests
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c $< -o $@

$(BUILD_DIR)/tests:
	mkdir -p $(BUILD_DIR)/tests

$(BUILD_DIR)/tests/test_units: $(BUILD_DIR)/tests/test_units.o $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm

$(BUILD_DIR)/tests/test_mr: $(BUILD_DIR)/tests/test_mr.o $(MR_OBJS) $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/tests/test_stop: $(BUILD_DIR)/tests/test_stop.o $(MR_OBJS) $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/tests/test_speed: $(BUILD_DIR)/tests/test_speed.o $(BUILD_DIR)/libspeed.o $(MR_OBJS) $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/tests/test_replug: $(BUILD_DIR)/tests/test_replug.o $(BUILD_DIR)/win/replug.o $(MR_OBJS) $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/tests/stop_stdin: $(BUILD_DIR)/tests/stop_stdin.o $(MR_OBJS) $(BUILD_DIR)/libutils.o $(COMPAT_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

check: all $(TEST_PROGS) $(TEST_HELPERS) $(GUI_TEST_PROGS)
	@for t in $(TEST_PROGS) $(GUI_TEST_PROGS); do echo "== $$t"; $$t || exit 1; done
	@echo "== tests/cli.sh"; BUILD_DIR=$(BUILD_DIR) sh $(TEST_DIR)/cli.sh
	@for s in $(GUI_TEST_SCRIPTS); do echo "== $$s"; BUILD_DIR=$(BUILD_DIR) sh $$s || exit 1; done

-include $(BUILD_DIR)/*.d $(BUILD_DIR)/win/*.d $(BUILD_DIR)/tests/*.d

.PHONY: check cscope clean uninstall uninstall-extra

cscope:
	cscope -b $(SRC_DIR)/*.c $(SRC_DIR)/*.h

clean:
	rm -rf $(BUILD_DIR) cscope.out
