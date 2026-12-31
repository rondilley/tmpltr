AUTOMAKE_OPTIONS = subdir-objects

# the work without a window, this test needs no GTK
check_PROGRAMS = check_model
TESTS = check_model
check_model_SOURCES = core/check_model.c core/model.c core/model.h
check_model_LDADD = ../src/libtmpltr.la

if BUILD_GUI
bin_PROGRAMS = tmpltr-gui
desktopdir = $(datadir)/applications
desktop_DATA = linux/com.uberadmin.tmpltr.desktop
icondir = $(datadir)/icons/hicolor/scalable/apps
icon_DATA = linux/com.uberadmin.tmpltr.svg
endif

# The library is static here, so the program does not need libtmpltr.so. GTK is
# always shared.
tmpltr_gui_SOURCES = linux/main.c core/model.c core/model.h
tmpltr_gui_CFLAGS = $(AM_CFLAGS) @GUI_CFLAGS@
tmpltr_gui_LDADD = ../src/libtmpltr.la @GUI_LIBS@
tmpltr_gui_LDFLAGS = $(AM_LDFLAGS) -static @PIE_LDFLAGS@

# The program for macOS is a directory with a fixed structure. The Finder and the
# Dock need it. codesign without an identity makes a signature for this computer.
if BUILD_MACOS_GUI
noinst_PROGRAMS = tmpltr-mac
all-local: tmpltr.app

tmpltr.app: tmpltr-mac$(EXEEXT) macos/Info.plist $(srcdir)/macos/app.icns
	rm -rf $@ $@.tmp
	$(MKDIR_P) $@.tmp/Contents/MacOS $@.tmp/Contents/Resources
	cp tmpltr-mac$(EXEEXT) $@.tmp/Contents/MacOS/tmpltr-gui
	cp macos/Info.plist $@.tmp/Contents/Info.plist
	cp $(srcdir)/macos/app.icns $@.tmp/Contents/Resources/app.icns
	codesign --force --sign - $@.tmp
	mv $@.tmp $@

install-exec-local: tmpltr.app
	$(MKDIR_P) "$(DESTDIR)$(APPSDIR)"
	rm -rf "$(DESTDIR)$(APPSDIR)/tmpltr.app"
	cp -R tmpltr.app "$(DESTDIR)$(APPSDIR)/tmpltr.app"

uninstall-local:
	rm -rf "$(DESTDIR)$(APPSDIR)/tmpltr.app"
endif

tmpltr_mac_SOURCES = macos/main.m core/model.c core/model.h
# not OPT_CFLAGS, which configure examined only with the C compiler
tmpltr_mac_OBJCFLAGS = -fobjc-arc -Wall -Wextra -Wstrict-prototypes -Wmissing-prototypes -Wshadow
tmpltr_mac_LDADD = ../src/libtmpltr.la
tmpltr_mac_LDFLAGS = $(AM_LDFLAGS) -static -framework Cocoa

clean-local:
	rm -rf tmpltr.app tmpltr.app.tmp

EXTRA_DIST = macos/app.icns linux/com.uberadmin.tmpltr.desktop linux/com.uberadmin.tmpltr.svg \
  win32/main.c win32/resource.h win32/version.h.in win32/app.rc win32/app.manifest win32/app.ico

AM_CFLAGS = @OPT_CFLAGS@ -Wall -Wextra -Wstrict-prototypes -Wmissing-prototypes -Wshadow
AM_LDFLAGS = @OPT_LDFLAGS@
