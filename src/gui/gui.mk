# The app, f3-windows.exe: the window, and the six tools inside for tool
# mode. Included from the Makefile on MinGW.

GUI_DIR = $(SRC_DIR)/gui
GUI_BUILD = $(BUILD_DIR)/gui

GUI_TOOLS = f3write f3read f3probe f3brew f3fix f3speed
GUI_TOOL_OBJS = $(patsubst %,$(GUI_BUILD)/tool-%.o,$(GUI_TOOLS))
GUI_OBJS = $(GUI_BUILD)/main.o $(GUI_BUILD)/toolmode.o $(GUI_BUILD)/store.o \
	$(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o $(GUI_BUILD)/units.o \
	$(GUI_BUILD)/drivelist.o $(GUI_BUILD)/drives.o $(GUI_BUILD)/usbconn.o \
	$(GUI_BUILD)/layout.o $(GUI_BUILD)/cmdline.o $(GUI_BUILD)/runs.o \
	$(GUI_BUILD)/settings_ui.o $(GUI_BUILD)/mrparse.o $(GUI_BUILD)/runner.o \
	$(GUI_BUILD)/replay.o $(GUI_BUILD)/graph.o $(GUI_BUILD)/report.o \
	$(GUI_BUILD)/panel.o $(GUI_BUILD)/logcolor.o $(GUI_BUILD)/output.o \
	$(GUI_BUILD)/postrun.o $(GUI_BUILD)/autoplay.o
# What the tools link, once each.
GUI_LIB_OBJS = $(sort $(BUILD_DIR)/libutils.o $(BUILD_DIR)/libfile.o \
	$(BUILD_DIR)/libflow.o $(BUILD_DIR)/libspeed.o $(BUILD_DIR)/libdevs.o \
	$(BUILD_DIR)/libprobe.o $(MR_OBJS) $(FILEIO_OBJS) $(SPEEDIO_OBJS) \
	$(BLOCKDEV_OBJS) $(PARTED_OBJS) $(COMPAT_OBJS))
# The window's own: common controls, themes and the title bar.
GUI_WIN_LIBS = -lcomctl32 -luxtheme -ldwmapi -lgdi32
GUI_LIBS = -mwindows -lm $(THREAD_LIBS) $(sort $(BLOCKDEV_LIBS) $(PARTED_LIBS)) \
	$(GUI_WIN_LIBS) -lole32 -loleaut32 -luuid -lshell32

all: $(BUILD_DIR)/f3-windows $(BUILD_DIR)/f3-windows-test

# Each tool's main() and argp_program_version get the tool's name.
$(GUI_BUILD)/tool-%.o: $(SRC_DIR)/%.c | $(GUI_BUILD)
	$(CC) $(CFLAGS) -Dmain=$*_main -Dargp_program_version=$*_version \
		-c $< -o $@

$(GUI_BUILD)/%.o: $(GUI_DIR)/%.c | $(GUI_BUILD)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c $< -o $@

$(GUI_BUILD)/app.res.o: $(GUI_DIR)/app.rc $(GUI_DIR)/app.manifest | $(GUI_BUILD)
	$(WINDRES) --include-dir=$(GUI_DIR) -O coff -o $@ $<

$(GUI_BUILD)/test.res.o: $(GUI_DIR)/app.rc $(GUI_DIR)/test.manifest | $(GUI_BUILD)
	$(WINDRES) --include-dir=$(GUI_DIR) -DF3_TEST_MANIFEST -O coff -o $@ $<

$(GUI_BUILD):
	mkdir -p $(GUI_BUILD)

$(BUILD_DIR)/f3-windows: $(GUI_OBJS) $(GUI_TOOL_OBJS) $(GUI_LIB_OBJS) $(GUI_BUILD)/app.res.o
	$(CC) -o $@ $^ $(LDFLAGS) $(GUI_LIBS)

# The same objects with test.manifest, so the tests never ask for admin,
# and main.c with the test switches (--fake-drives).
GUI_TEST_OBJS = $(GUI_BUILD)/main-test.o $(filter-out $(GUI_BUILD)/main.o,$(GUI_OBJS))

$(GUI_BUILD)/main-test.o: $(GUI_DIR)/main.c | $(GUI_BUILD)
	$(CC) $(CFLAGS) -I$(SRC_DIR) -DF3_TEST_SWITCHES -c $< -o $@

$(BUILD_DIR)/f3-windows-test: $(GUI_TEST_OBJS) $(GUI_TOOL_OBJS) $(GUI_LIB_OBJS) $(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) $(GUI_LIBS)

# Run by `make check'.
GUI_TEST_SCRIPTS = $(wildcard $(TEST_DIR)/gui/*.sh)
GUI_TEST_PROGS = $(BUILD_DIR)/tests/gui/test_store \
	$(BUILD_DIR)/tests/gui/test_theme $(BUILD_DIR)/tests/gui/test_units \
	$(BUILD_DIR)/tests/gui/test_conn $(BUILD_DIR)/tests/gui/test_drivelist \
	$(BUILD_DIR)/tests/gui/test_cmdline $(BUILD_DIR)/tests/gui/test_layout \
	$(BUILD_DIR)/tests/gui/test_settings_ui \
	$(BUILD_DIR)/tests/gui/test_mrparse $(BUILD_DIR)/tests/gui/test_runner \
	$(BUILD_DIR)/tests/gui/test_graph $(BUILD_DIR)/tests/gui/test_report \
	$(BUILD_DIR)/tests/gui/test_logcolor $(BUILD_DIR)/tests/gui/test_postrun \
	$(BUILD_DIR)/tests/gui/test_autoplay
# Disks, for the tests that look at them.
GUI_DISK_OBJS = $(BUILD_DIR)/win/windisk.o $(BUILD_DIR)/win/compat.o
GUI_DISK_LIBS = -lsetupapi -lcfgmgr32

$(BUILD_DIR)/tests/gui/%.o: $(TEST_DIR)/gui/%.c | $(BUILD_DIR)/tests/gui
	$(CC) $(CFLAGS) -I$(SRC_DIR) -c $< -o $@

$(BUILD_DIR)/tests/gui:
	mkdir -p $(BUILD_DIR)/tests/gui

$(BUILD_DIR)/tests/gui/test_store: $(BUILD_DIR)/tests/gui/test_store.o $(GUI_BUILD)/store.o
	$(CC) -o $@ $^ $(LDFLAGS)

# With test.manifest, for Common Controls 6 and per-monitor dpi.
$(BUILD_DIR)/tests/gui/test_theme: $(BUILD_DIR)/tests/gui/test_theme.o \
		$(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o $(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS)

$(BUILD_DIR)/tests/gui/test_units: $(BUILD_DIR)/tests/gui/test_units.o \
		$(GUI_BUILD)/units.o
	$(CC) -o $@ $^ $(LDFLAGS)

$(BUILD_DIR)/tests/gui/test_conn: $(BUILD_DIR)/tests/gui/test_conn.o \
		$(GUI_BUILD)/usbconn.o $(GUI_DISK_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) $(GUI_DISK_LIBS)

$(BUILD_DIR)/tests/gui/test_postrun: $(BUILD_DIR)/tests/gui/test_postrun.o \
		$(GUI_BUILD)/postrun.o $(GUI_BUILD)/drives.o $(GUI_BUILD)/drivelist.o \
		$(GUI_BUILD)/usbconn.o $(GUI_BUILD)/units.o $(GUI_BUILD)/store.o \
		$(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o $(GUI_DISK_OBJS) \
		$(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS) $(GUI_DISK_LIBS)

# A task dialog like Explorer's prompt, with Common Controls 6.
$(BUILD_DIR)/tests/gui/test_autoplay: $(BUILD_DIR)/tests/gui/test_autoplay.o \
		$(GUI_BUILD)/autoplay.o $(GUI_BUILD)/drives.o $(GUI_BUILD)/drivelist.o \
		$(GUI_BUILD)/usbconn.o $(GUI_BUILD)/units.o $(GUI_BUILD)/store.o \
		$(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o $(GUI_DISK_OBJS) \
		$(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS) $(GUI_DISK_LIBS) -lole32 \
		-loleaut32 -luuid

$(BUILD_DIR)/tests/gui/test_drivelist: \
		$(BUILD_DIR)/tests/gui/test_drivelist.o $(GUI_BUILD)/drivelist.o \
		$(GUI_BUILD)/drives.o $(GUI_BUILD)/usbconn.o $(GUI_BUILD)/units.o \
		$(GUI_BUILD)/store.o $(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o \
		$(GUI_DISK_OBJS) $(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS) $(GUI_DISK_LIBS)

$(BUILD_DIR)/tests/gui/test_cmdline: $(BUILD_DIR)/tests/gui/test_cmdline.o \
		$(GUI_BUILD)/cmdline.o $(GUI_BUILD)/runs.o $(GUI_BUILD)/store.o \
		$(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS)

$(BUILD_DIR)/tests/gui/test_layout: $(BUILD_DIR)/tests/gui/test_layout.o \
		$(GUI_BUILD)/layout.o $(GUI_BUILD)/ctl.o $(GUI_BUILD)/theme.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS)

$(BUILD_DIR)/tests/gui/test_settings_ui: \
		$(BUILD_DIR)/tests/gui/test_settings_ui.o \
		$(GUI_BUILD)/settings_ui.o $(GUI_BUILD)/cmdline.o \
		$(GUI_BUILD)/store.o $(GUI_BUILD)/ctl.o $(GUI_BUILD)/theme.o \
		$(GUI_BUILD)/test.res.o
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(GUI_WIN_LIBS)

$(BUILD_DIR)/tests/gui/test_mrparse: $(BUILD_DIR)/tests/gui/test_mrparse.o \
		$(GUI_BUILD)/mrparse.o
	$(CC) -o $@ $^ $(LDFLAGS)

# It runs the tools through f3-windows-test.
$(BUILD_DIR)/tests/gui/test_runner: $(BUILD_DIR)/tests/gui/test_runner.o \
		$(GUI_BUILD)/runner.o $(GUI_BUILD)/mrparse.o \
		$(GUI_BUILD)/test.res.o | $(BUILD_DIR)/f3-windows-test
	$(CC) -o $@ $^ $(LDFLAGS)

$(BUILD_DIR)/tests/gui/test_graph: $(BUILD_DIR)/tests/gui/test_graph.o \
		$(GUI_BUILD)/graph.o $(GUI_BUILD)/theme.o $(GUI_BUILD)/ctl.o \
		$(BUILD_DIR)/libspeed.o $(MR_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS) $(GUI_WIN_LIBS)

$(BUILD_DIR)/tests/gui/test_report: $(BUILD_DIR)/tests/gui/test_report.o \
		$(GUI_BUILD)/report.o $(GUI_BUILD)/mrparse.o $(GUI_BUILD)/units.o \
		$(BUILD_DIR)/libspeed.o $(MR_OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) -lm $(THREAD_LIBS)

$(BUILD_DIR)/tests/gui/test_logcolor: 		$(BUILD_DIR)/tests/gui/test_logcolor.o $(GUI_BUILD)/logcolor.o
	$(CC) -o $@ $^ $(LDFLAGS)

-include $(GUI_BUILD)/*.d $(BUILD_DIR)/tests/gui/*.d
