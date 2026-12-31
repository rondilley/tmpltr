AUTOMAKE_OPTIONS = 1.9 gnu no-dependencies
SUBDIRS = src
man_MANS = tmpltr.1 
ACLOCAL_AMFLAGS = -I m4
pkgconfigdir = $(libdir)/pkgconfig
pkgconfig_DATA = libtmpltr.pc
EXTRA_DIST = \
  m4/version.m4 ChangeLog README.md docs/LIBRARY.md \
  include/win32.h src/win32.c CMakeLists.txt docs/GUI.md \
  gui/core/model.c gui/core/model.h gui/core/check_model.c \
  gui/win32/main.c gui/win32/resource.h gui/win32/version.h.in \
  gui/win32/app.rc gui/win32/app.manifest gui/win32/app.ico \
  python/pyproject.toml python/tmpltr.py python/test_tmpltr.py

# Functional tests for the command line tool. "make check" tests the library.
.PHONY: test test-verbose test-perf test-regression test-memory test-fuzz test-generate
test: all
	cd $(srcdir)/tests && CC="$(CC)" ./run_tests.sh

test-verbose: all
	cd $(srcdir)/tests && CC="$(CC)" bash -x ./run_tests.sh

test-perf: all
	cd $(srcdir)/tests && ./run_tests.sh perf

test-regression: all
	cd $(srcdir)/tests && ./run_tests.sh regression

# Builds the program again with checks for memory errors and leaks
test-memory: all
	cd $(srcdir)/tests && CC="$(CC)" ./run_tests.sh memory

# Random data for one minute, needs clang. FUZZ_SECONDS=3600 runs it for longer.
test-fuzz: all
	cd $(srcdir)/tests && ./run_tests.sh fuzz

# Replaces the files in tests/expected with the output of this build
test-generate: all
	cd $(srcdir)/tests && ./create_expected_outputs.sh
