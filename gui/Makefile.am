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

EXTRA_DIST = linux/com.uberadmin.tmpltr.desktop linux/com.uberadmin.tmpltr.svg \
  win32/main.c win32/resource.h win32/version.h.in win32/app.rc win32/app.manifest win32/app.ico

AM_CFLAGS = @OPT_CFLAGS@ -Wall -Wextra -Wstrict-prototypes -Wmissing-prototypes -Wshadow
AM_LDFLAGS = @OPT_LDFLAGS@
