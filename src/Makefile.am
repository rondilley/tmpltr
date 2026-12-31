lib_LTLIBRARIES = libtmpltr.la
bin_PROGRAMS = tmpltr
check_PROGRAMS = check_libtmpltr check_parser
TESTS = check_libtmpltr check_parser
include_HEADERS = ../include/libtmpltr.h

# Everything except the command line. Only names marked TMPLTR_API are exported.
libtmpltr_la_SOURCES = libtmpltr.c context.h tmpltr.c tmpltr.h parser.c parser.h parser_interface.c parser_interface.h match.c match.h io.c io.h mem.c mem.h hash.c hash.h char_class.c string_intern.c string_intern.h ../include/sysdep.h ../include/common.h
libtmpltr_la_CPPFLAGS = -DTMPLTR_BUILD
libtmpltr_la_CFLAGS = $(AM_CFLAGS) @LIB_CFLAGS@
# current:revision:age, see "Updating library version information" in the
# libtool manual. Do not use the release number here.
libtmpltr_la_LDFLAGS = $(AM_LDFLAGS) -no-undefined -version-info 0:0:0

# The tool only uses libtmpltr.h. It is linked with the static library, so the
# binary can be copied to another host without libtmpltr.so.
tmpltr_SOURCES = main.c main.h util.c util.h ../include/sysdep.h ../include/common.h
tmpltr_LDADD = libtmpltr.la
tmpltr_LDFLAGS = $(AM_LDFLAGS) -static @PIE_LDFLAGS@

# uses the shared library, so it also finds functions that are not exported
check_libtmpltr_SOURCES = check_libtmpltr.c
check_libtmpltr_LDADD = libtmpltr.la -lpthread

# includes parser.c to count how many times it reads each byte
check_parser_SOURCES = check_parser.c libtmpltr.c tmpltr.c parser_interface.c match.c io.c mem.c hash.c char_class.c string_intern.c
check_parser_CPPFLAGS = -DTMPLTR_BUILD
EXTRA_check_parser_SOURCES = parser.c

# High-performance compiler flags (configure keeps the ones the compiler supports)
AM_CFLAGS = @OPT_CFLAGS@
# Note: -fomit-frame-pointer conflicts with -pg (gprof), so it's conditionally added
AM_CFLAGS += -Wall -Wextra -Wstrict-prototypes -Wmissing-prototypes
AM_CFLAGS += -Wshadow -Wpointer-arith -Wcast-qual -Wcast-align -Wwrite-strings
AM_CFLAGS += -Wmissing-declarations -Wredundant-decls -Wnested-externs
AM_CFLAGS += -Wno-long-long -Wundef

# Performance-focused linker flags
AM_LDFLAGS = @OPT_LDFLAGS@

# Static Analysis targets
.PHONY: static-analysis cppcheck scan-build splint-check

# Run all static analysis tools
static-analysis: cppcheck scan-build splint-check

# Cppcheck static analysis
cppcheck:
	@echo "Running cppcheck static analysis..."
	@if command -v cppcheck >/dev/null 2>&1; then \
		cppcheck --enable=all --std=c11 --platform=unix64 \
		         --suppress=missingIncludeSystem \
		         --suppress=unusedFunction \
		         --inline-suppr \
		         --xml --xml-version=2 \
		         --output-file=cppcheck-results.xml \
		         $(tmpltr_SOURCES) $(libtmpltr_la_SOURCES) 2>&1 && \
		echo "Cppcheck results saved to cppcheck-results.xml"; \
	else \
		echo "cppcheck not found. Install with: sudo apt-get install cppcheck"; \
	fi

# Clang Static Analyzer
scan-build:
	@echo "Running Clang Static Analyzer..."
	@if command -v scan-build >/dev/null 2>&1; then \
		$(MAKE) clean && \
		scan-build -o scan-build-results \
		           --html-title="tmpltr Static Analysis" \
		           --keep-cc \
		           -disable-checker deadcode.DeadStores \
		           $(MAKE) && \
		echo "Scan-build results in scan-build-results/"; \
	else \
		echo "scan-build not found. Install with: sudo apt-get install clang-tools"; \
	fi

# Splint static checker
splint-check:
	@echo "Running splint static analysis..."
	@if command -v splint >/dev/null 2>&1; then \
		splint -weak -I../include $(tmpltr_SOURCES) $(libtmpltr_la_SOURCES) \
		       +posixlib +unixlib \
		       -nullpass -nullret -nullstate \
		       -compdef -usereleased \
		       -temptrans -kepttrans \
		       > splint-results.txt 2>&1 && \
		echo "Splint results saved to splint-results.txt"; \
	else \
		echo "splint not found. Install with: sudo apt-get install splint"; \
	fi

# Clean static analysis results
clean-static:
	@echo "Cleaning static analysis results..."
	@rm -rf scan-build-results/ cppcheck-results.xml splint-results.txt

clean-local: clean-static
