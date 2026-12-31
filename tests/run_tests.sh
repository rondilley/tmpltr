#!/usr/bin/env bash
#
# tmpltr Test Harness
# Comprehensive testing for all tmpltr functionality
#

# Color codes for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# With "bash -x", keep the trace out of the output that the tests compare
exec 9>&2
BASH_XTRACEFD=9

# Part to run: all, perf, regression, memory or fuzz. "all" is without fuzz.
SECTION="${1:-all}"
case "$SECTION" in
    all|perf|regression|memory|fuzz) ;;
    *) echo "usage: $0 [all|perf|regression|memory|fuzz]"; exit 2 ;;
esac

# TRUE if this part was asked for
want() {
    [ "$SECTION" = "all" ] || [ "$SECTION" = "$1" ]
}

# Test counters
TESTS_RUN=0
TESTS_PASSED=0
TESTS_FAILED=0

# Path to tmpltr binary
TMPLTR="../src/tmpltr"

# Temporary directory for test outputs
TEST_OUTPUT_DIR="test_output_$$"
mkdir -p "$TEST_OUTPUT_DIR"

# Real logs: <dir>/YYYY/MM/DD/<facility>.log, as rsyslog writes them on tars.
# Hosts without this directory use generated data for the performance tests.
REAL_LOG_DIR="${TMPLTR_LOG_DIR:-/var/log/remote}"
# local7 is not here: it mixes firewall and honeypot sensor lines and has
# files of up to 30 GB. syslog is not here: from 2026-11-16 it is mostly one
# repeated rsyslogd disk error.
REAL_LOG_FACILITIES="daemon authpriv auth cron mail user local0"
REAL_LOG_MAX_BYTES=67108864
# The sample contains private log lines, so it stays out of the source tree
REAL_LOG_TMP=""

# Cleanup function
cleanup() {
    rm -rf "$TEST_OUTPUT_DIR"
    [ -n "$REAL_LOG_TMP" ] && rm -rf "$REAL_LOG_TMP"
}
trap cleanup EXIT

# Test execution function
run_test() {
    local test_name="$1"
    local test_cmd="$2"
    local expected_file="$3"
    local output_file="$TEST_OUTPUT_DIR/${test_name}.out"
    
    TESTS_RUN=$((TESTS_RUN + 1))
    
    echo -n "Running test: $test_name ... "
    
    # Execute the test command
    eval "$test_cmd" > "$output_file" 2>&1
    local exit_code=$?
    
    # Check if we have an expected output file
    if [ -f "$expected_file" ]; then
        if diff -q "$expected_file" "$output_file" > /dev/null 2>&1; then
            echo -e "${GREEN}PASSED${NC}"
            TESTS_PASSED=$((TESTS_PASSED + 1))
        else
            echo -e "${RED}FAILED${NC} (output mismatch)"
            echo "  Expected output in: $expected_file"
            echo "  Actual output in: $output_file"
            echo "  Diff:"
            diff "$expected_file" "$output_file" | head -20
            TESTS_FAILED=$((TESTS_FAILED + 1))
        fi
    elif [ -n "$expected_file" ]; then
        echo -e "${RED}FAILED${NC} (no file $expected_file)"
        TESTS_FAILED=$((TESTS_FAILED + 1))
    else
        # Just check exit code
        if [ $exit_code -eq 0 ]; then
            echo -e "${GREEN}PASSED${NC}"
            TESTS_PASSED=$((TESTS_PASSED + 1))
        else
            echo -e "${RED}FAILED${NC} (exit code: $exit_code)"
            TESTS_FAILED=$((TESTS_FAILED + 1))
        fi
    fi
}

# Performance test function
run_perf_test() {
    local test_name="$1"
    local test_cmd="$2"
    local min_lines_per_sec="$3"
    
    TESTS_RUN=$((TESTS_RUN + 1))
    
    echo -n "Running performance test: $test_name ... "
    
    # Run the command and measure time
    local start_time=$(date +%s.%N)
    eval "$test_cmd" > /dev/null 2>&1
    local end_time=$(date +%s.%N)
    
    # Calculate lines per second (check if bc is available)
    if command -v bc > /dev/null 2>&1; then
        local duration=$(echo "$end_time - $start_time" | bc)
        local lines=$(wc -l < "$4")
        local lines_per_sec=$(echo "scale=0; $lines / $duration" | bc)
        
        if [ $(echo "$lines_per_sec >= $min_lines_per_sec" | bc) -eq 1 ]; then
            echo -e "${GREEN}PASSED${NC} (${lines_per_sec} lines/sec)"
            TESTS_PASSED=$((TESTS_PASSED + 1))
        else
            echo -e "${RED}FAILED${NC} (${lines_per_sec} lines/sec, expected >= ${min_lines_per_sec})"
            TESTS_FAILED=$((TESTS_FAILED + 1))
        fi
    else
        # Fallback: use awk if bc is not available
        local duration=$(awk "BEGIN {print $end_time - $start_time}")
        local lines=$(wc -l < "$4")
        local lines_per_sec=$(awk "BEGIN {printf \"%.0f\", $lines / $duration}")
        
        if [ "$lines_per_sec" -ge "$min_lines_per_sec" ]; then
            echo -e "${GREEN}PASSED${NC} (${lines_per_sec} lines/sec)"
            TESTS_PASSED=$((TESTS_PASSED + 1))
        else
            echo -e "${RED}FAILED${NC} (${lines_per_sec} lines/sec, expected >= ${min_lines_per_sec})"
            TESTS_FAILED=$((TESTS_FAILED + 1))
        fi
    fi
}

# Source files of a target, from the Makefile of the library
sources() {
    sed -n "s/^$1_SOURCES = //p" ../src/Makefile.am | tr ' ' '\n' | grep '^[a-z].*\.c$' | sed 's,^,../src/,'
}

# Build with other options, the normal program is not changed
build_test() {
    local output="$1" main="$2" library
    shift 2
    library="$(sources libtmpltr_la)"
    # this one includes parser.c
    [ "$main" = "../src/check_parser.c" ] && library="$(echo "$library" | grep -v '/parser\.c$')"
    # shellcheck disable=SC2086
    ${CC:-cc} -g -O1 -w "$@" -DHAVE_CONFIG_H -DTMPLTR_BUILD -I../include -I../src \
        $main $library -lpthread -o "$output" > "$output.log" 2>&1
}

# Run a command, it must not have an error and must not report a problem
run_check() {
    local test_name="$1"
    local log="$TEST_OUTPUT_DIR/$test_name.log"
    shift

    TESTS_RUN=$((TESTS_RUN + 1))
    echo -n "Running test: $test_name ... "
    if "$@" > "$log" 2>&1; then
        echo -e "${GREEN}PASSED${NC}"
        TESTS_PASSED=$((TESTS_PASSED + 1))
    else
        echo -e "${RED}FAILED${NC}"
        grep -a -A12 'ERROR:\|runtime error\|FAIL' "$log" | head -20
        TESTS_FAILED=$((TESTS_FAILED + 1))
    fi
}

# Copy the newest complete days of real logs into file $1, up to
# REAL_LOG_MAX_BYTES. Today is skipped because its files still grow.
# Returns 1 if there are no readable logs.
build_real_sample() {
    local out="$1" today day facility file i
    local -a days
    today="$REAL_LOG_DIR/$(date +%Y/%m/%d)"
    days=("$REAL_LOG_DIR"/[0-9][0-9][0-9][0-9]/[0-9][0-9]/[0-9][0-9])

    : > "$out"
    for ((i = ${#days[@]} - 1; i >= 0; i--)); do
        day="${days[$i]}"
        [ "$day" = "$today" ] && continue
        for facility in $REAL_LOG_FACILITIES; do
            file="$day/$facility.log"
            [ -r "$file" ] || continue
            cat "$file" >> "$out"
            [ "$(wc -c < "$out")" -ge "$REAL_LOG_MAX_BYTES" ] && break 2
        done
    done

    # Cut to the limit, then drop the last line, which can be incomplete
    head -c "$REAL_LOG_MAX_BYTES" "$out" | sed '$d' > "$out.cut" && mv "$out.cut" "$out"
    [ -s "$out" ]
}

# Real logs have no expected output, so test properties that hold for any
# input. Do not print log lines on failure: the logs are private.
# $1 = test name, $2 = tmpltr options, $3 = log file
run_real_log_test() {
    local name="$1" opts="$2" log="$3"
    local out="$REAL_LOG_TMP/out" templates="$REAL_LOG_TMP/templates"
    local lines counted left error=""

    TESTS_RUN=$((TESTS_RUN + 1))
    echo -n "Running test: $name ... "

    lines=$(wc -l < "$log")
    rm -f "$templates"
    if ! $TMPLTR $opts -w "$templates" "$log" > "$out" 2>/dev/null; then
        error="tmpltr failed on the first run"
    else
        # Each input line must be counted in exactly one template
        counted=$(awk '{ s += $1 } END { printf "%d", s }' "$out")
        if [ "$counted" -ne "$lines" ]; then
            error="templates count $counted lines, the input has $lines"
        # Known templates must hide all of the lines that made them
        elif ! $TMPLTR $opts -t "$templates" "$log" > "$out" 2>/dev/null; then
            error="tmpltr failed with the saved templates"
        else
            left=$(wc -l < "$out")
            [ "$left" -eq 0 ] || error="$left templates left after ignoring all saved templates"
        fi
    fi

    if [ -z "$error" ]; then
        echo -e "${GREEN}PASSED${NC} ($((lines)) lines, $(($(wc -l < "$templates"))) templates)"
        TESTS_PASSED=$((TESTS_PASSED + 1))
    else
        echo -e "${RED}FAILED${NC} ($error)"
        TESTS_FAILED=$((TESTS_FAILED + 1))
    fi
}

echo "================================="
echo "tmpltr Test Harness"
echo "================================="
echo

# Check if tmpltr binary exists
if [ ! -x "$TMPLTR" ]; then
    echo -e "${RED}ERROR: tmpltr binary not found or not executable at $TMPLTR${NC}"
    echo "Please run 'make' first to build tmpltr"
    exit 1
fi

# Generate test data if needed. The generator makes this file last.
if [ ! -f "data/perf_100k.log" ]; then
    scripts/generate_test_data.sh
    echo
fi

# =============================================================================
# BASIC FUNCTIONALITY TESTS
# =============================================================================
if want other; then
echo ">>> Basic Functionality Tests"
echo

# Test 1: Basic template generation
run_test "basic_template" \
    "$TMPLTR data/basic.log" \
    "expected/basic_template.out"

# Test 2: Clustering with default depth
run_test "cluster_default" \
    "$TMPLTR -c data/basic.log" \
    "expected/cluster_default.out"

# Test 3: Clustering with custom depth
run_test "cluster_depth_5" \
    "$TMPLTR -c -n 5 data/basic.log" \
    "expected/cluster_depth_5.out"

# Test 4: Template matching, all four options select the two failed logins
MATCH_LINE='2024-01-15 10:25:33 ERROR Failed login attempt from 192.168.1.102'
run_test "template_match" \
    "$TMPLTR -m '%t %s %s %s %s %s %i' data/basic.log" \
    "expected/template_match.out"
run_test "template_match_file" \
    "$TMPLTR -M data/match_templates.txt data/basic.log" \
    "expected/template_match.out"
run_test "line_match" \
    "$TMPLTR -l '$MATCH_LINE' data/basic.log" \
    "expected/template_match.out"
run_test "line_match_file" \
    "$TMPLTR -L data/match_lines.txt data/basic.log" \
    "expected/template_match.out"
run_test "match_multiple_templates" \
    "$TMPLTR -m '%t %s %s %s %s %s %i' -m '%t %s %s %s %s %s %s %i' data/basic.log" \
    "data/basic.log"
run_test "match_no_hits" \
    "$TMPLTR -m 'no such template' data/basic.log" \
    "data/empty.log"
run_test "match_missing_file" \
    "! $TMPLTR -M data/missing.txt data/basic.log && ! $TMPLTR -L data/missing.txt data/basic.log"

# Test 5: Ignore quotes
run_test "ignore_quotes" \
    "$TMPLTR -g data/quoted.log" \
    "expected/ignore_quotes.out"
fi # basic functionality tests

# =============================================================================
# FIELD TYPE DETECTION TESTS
# =============================================================================
if want other; then
echo
echo ">>> Field Type Detection Tests"
echo

# Test 6: Integer detection
run_test "int_detection" \
    "$TMPLTR data/integers.log" \
    "expected/int_detection.out"

# Test 7: Float detection
run_test "float_detection" \
    "$TMPLTR data/floats.log" \
    "expected/float_detection.out"

# Test 8: Hex detection
run_test "hex_detection" \
    "$TMPLTR data/hex_values.log" \
    "expected/hex_detection.out"

# Test 9: MAC address detection
run_test "mac_detection" \
    "$TMPLTR data/mac_addresses.log" \
    "expected/mac_detection.out"

# Test 10: IP address detection
run_test "ip_detection" \
    "$TMPLTR data/ip_addresses.log" \
    "expected/ip_detection.out"

# Test 11: BASE64 detection
run_test "base64_detection" \
    "$TMPLTR data/base64.log" \
    "expected/base64_detection.out"

# Test 12: Syslog date detection
run_test "syslog_date_detection" \
    "$TMPLTR data/syslog_dates.log" \
    "expected/syslog_date_detection.out"

# Test 13: ISO timestamp detection
run_test "iso_timestamp_detection" \
    "$TMPLTR data/iso_timestamps.log" \
    "expected/iso_timestamp_detection.out"
fi # field type detection tests

# =============================================================================
# REGRESSION TESTS FOR RECENT FIXES
# =============================================================================
if want regression; then
echo
echo ">>> Regression Tests"
echo

# Test 14: BASE64 with padding
run_test "base64_padding" \
    "echo 'SGVsbG8gV29ybGQ=' | $TMPLTR -" \
    "expected/base64_padding.out"

# Test 15: BASE64 with special chars (+/)
run_test "base64_special_chars" \
    "echo 'dGVzdCt0ZXN0L3Rlc3Q=' | $TMPLTR -" \
    "expected/base64_special.out"

# Test 16: Asterisk handling
run_test "asterisk_handling" \
    "echo '*A****' | $TMPLTR -" \
    "expected/asterisk.out"

# Test 17: HEX case consistency
run_test "hex_case_consistency" \
    "$TMPLTR data/hex_mixed_case.log" \
    "expected/hex_case.out"

# Test 18: Syslog at line start only
run_test "syslog_line_start" \
    "$TMPLTR data/syslog_position.log" \
    "expected/syslog_position.out"

# The rest of a line after a MAC address with mixed case was not parsed, so
# different lines had the same template
run_test "mac_mixed_case" \
    "printf 'x aa:Bb:01 login ok\\nx aa:Bb:01 alert from 10.0.0.1 = yes\\n' | $TMPLTR - | LC_ALL=C sort" \
    "expected/mac_mixed_case.out"

# Text after a NUL was not parsed
run_test "nul_hides_text" \
    "printf 'login ok\\nlogin ok\\0 from 10.0.0.1 = yes\\n' | $TMPLTR - | LC_ALL=C sort" \
    "expected/nul_hides_text.out"

# An address with 3 numbers at the end of a line was dropped, in other places
# it was joined with the next word
run_test "short_address" \
    "printf 'x 192.168.1\\nx 192.168.1 y\\n' | $TMPLTR - | LC_ALL=C sort" \
    "expected/short_address.out"

# Addresses that start with a letter, a short group or "::"
run_test "ipv6_letters" \
    "printf 'from fe80::1: x\\nfrom fe80:0:0:0:202:b3ff:fe1e:8329 x\\nfrom ::1 port 22\\nto 64:ff9b::1, 12:34:56\\n' | $TMPLTR - | LC_ALL=C sort" \
    "expected/ipv6_letters.out"

# Text that is not ASCII was ignored
run_test "not_ascii" \
    "printf 'login ok\\nlogin ok \\303\\251\\303\\251\\n' | $TMPLTR - | LC_ALL=C sort" \
    "expected/not_ascii.out"

# An input file that cannot be read must give an error, also if a different
# file is good. The good file is still processed.
run_test "read_error" \
    "for f in data/missing.log 'data/missing.log data/basic.log' 'data/basic.log data' data/basic.log; do $TMPLTR \$f 2> $TEST_OUTPUT_DIR/read_error.err | wc -l | tr -d ' '; $TMPLTR -q \$f > /dev/null 2>&1; echo exit=\$?; grep -c '^ERR - data' $TEST_OUTPUT_DIR/read_error.err; done" \
    "expected/read_error.out"

# Control characters in log data must not get to the terminal. Tabs and UTF-8
# text stay. Bytes that are not UTF-8 are shown as numbers.
CONTROL_LINES='a \033]0;title\007 b\tc\nd \302\233 \303\251 \377 \177\ne \342\202\254 \355\240\200\n'
run_test "control_characters" \
    "printf '$CONTROL_LINES' | $TMPLTR - | LC_ALL=C sort; printf '$CONTROL_LINES' | $TMPLTR -d 3 - 2> /dev/null | tr -d '\\t\\n' | LC_ALL=C grep -ac '[[:cntrl:]]'" \
    "expected/control_characters.out"

# The -w file must have the original templates, so that -t finds the lines
run_test "control_characters_saved" \
    "printf '$CONTROL_LINES' | $TMPLTR -w $TEST_OUTPUT_DIR/control.txt - > /dev/null; wc -l < $TEST_OUTPUT_DIR/control.txt | tr -d ' '; printf '$CONTROL_LINES' | $TMPLTR -t $TEST_OUTPUT_DIR/control.txt - | wc -l | tr -d ' '" \
    "expected/control_characters_saved.out"

# With -q, the -w file must have the same templates and the screen nothing
run_test "quiet_saves_templates" \
    "$TMPLTR -w $TEST_OUTPUT_DIR/loud.txt data/basic.log > /dev/null; $TMPLTR -q -w $TEST_OUTPUT_DIR/quiet.txt data/basic.log 2>&1; echo exit=\$?; wc -l < $TEST_OUTPUT_DIR/quiet.txt | tr -d ' '; cmp $TEST_OUTPUT_DIR/loud.txt $TEST_OUTPUT_DIR/quiet.txt; echo same=\$?" \
    "expected/quiet_saves_templates.out"

# Lines that match go to other programs as they are, but not to a terminal
run_test "control_characters_match" \
    "printf '$CONTROL_LINES' > $TEST_OUTPUT_DIR/control.log; $TMPLTR -L $TEST_OUTPUT_DIR/control.log $TEST_OUTPUT_DIR/control.log | cmp - $TEST_OUTPUT_DIR/control.log; echo same=\$?" \
    "expected/control_characters_match.out"
if script -qec true /dev/null > /dev/null 2>&1; then
    run_test "control_characters_terminal" \
        "script -qec '$TMPLTR -L $TEST_OUTPUT_DIR/control.log $TEST_OUTPUT_DIR/control.log' /dev/null < /dev/null | tr -d '\\r'" \
        "expected/control_characters_terminal.out"
fi

# After the limit the program counts lines with new templates, and gives an error
template_limit() {
    local limit
    for limit in 0 2 3 4; do
        printf 'a:\nb: c:\nb: c: d:\nx:\nb: c: d:\n' | $TMPLTR -T $limit - 2>&1 | LC_ALL=C sort
        echo "limit $limit exit=${PIPESTATUS[1]}"
    done
}
run_test "template_limit" template_limit "expected/template_limit.out"

# Without a limit, these 8192 templates use more than 800 MB with -c. The limit of
# the shell stops the program if it uses much more than -S permits.
memory_limit() {
    local options lines dropped
    awk 'BEGIN { for (i = 0; i < 8192; i++) { s = ""
        for (k = 0; k < 13; k++) s = s "w" i (int(i / 2 ^ k) % 2 ? "=" : ",")
        for (k = 0; k < 700; k++) s = s i "x" k " "
        print s } }' > "$TEST_OUTPUT_DIR/many.log"
    for options in "-S 20" "-S 20 -c" "-S 0"; do
        # shellcheck disable=SC2086
        ( ulimit -v 200000; $TMPLTR $options "$TEST_OUTPUT_DIR/many.log" \
            > "$TEST_OUTPUT_DIR/many.out" 2> "$TEST_OUTPUT_DIR/many.err" )
        echo "$options exit=$?"
        lines=$(wc -l < "$TEST_OUTPUT_DIR/many.out")
        dropped=$(sed -n 's/^ERR - \([0-9]*\) lines .*/\1/p' "$TEST_OUTPUT_DIR/many.err")
        echo "sum=$((lines + ${dropped:-0})) some=$((lines > 100))" \
            "$(grep -c 'bytes reached' "$TEST_OUTPUT_DIR/many.err")"
    done
}
run_test "memory_limit" memory_limit "expected/memory_limit.out"

# Lines with a field of more than 32 KB were not counted, or the text after the
# field was lost
long_fields() {
    local size
    for size in 32766 32767 32769 60001; do
        awk -v n=$size 'BEGIN { s = sprintf("%" n "s", ""); gsub(/ /, "g", s)
            print s " login ok"; print "user " s " from 10.0.0.1"; print "user " s " alert = yes" }' |
            $TMPLTR - 2>&1 | sed 's/||.*//' | LC_ALL=C sort
    done
}
run_test "long_fields" long_fields "expected/long_fields.out"

# Lines of more than 64 KB were split. Now only lines of more than 16 MB are.
# The clustered template must have the full text.
complete_lines() {
    local size ending
    for size in 65533 65534 65535 65536 65537 131071 131072 300001 16777215 16777216 16777217; do
        for ending in '\n' '\r\n' '\r' ''; do
            { head -c $size /dev/zero | tr '\0' '-'; printf "$ending"; } > "$TEST_OUTPUT_DIR/line.log"
            echo "$size $($TMPLTR "$TEST_OUTPUT_DIR/line.log" | awk '{ s += $1 } END { print s }')"
        done
    done | uniq -c
    { printf 'user '; head -c 5000001 /dev/zero | tr '\0' 'g'; printf ' from 10.0.0.1\n'; } |
        $TMPLTR -c - | wc -c
}
run_test "complete_lines" complete_lines "expected/complete_lines.out"

# Templates of more than 8191 characters were cut. The two lines have the same
# start, and the saved template of one must not hide the other.
long_templates() {
    local words saved="$TEST_OUTPUT_DIR/long_templates.txt"
    for words in 2000 4094 4095 5000 100000; do
        awk -v n=$words 'BEGIN { for (i = 0; i < n; i++) s = s "ab, "
            print s "login ok"; print s "alert from 10.0.0.1" }' > "$TEST_OUTPUT_DIR/long.log"
        head -n 1 "$TEST_OUTPUT_DIR/long.log" | $TMPLTR -w "$saved" - > /dev/null
        echo "$words $($TMPLTR "$TEST_OUTPUT_DIR/long.log" | wc -l | tr -d ' ')" \
            "$($TMPLTR -t "$saved" "$TEST_OUTPUT_DIR/long.log" | sed 's/||.*//; s/.*, //')" \
            "$($TMPLTR -M "$saved" "$TEST_OUTPUT_DIR/long.log" | sed 's/.*ab, //')"
    done
}
run_test "long_templates" long_templates "expected/long_templates.out"

# An option that is not good must stop the program with an error
bad_options() {
    local options
    for options in -C -Z --bad -n "-n 0" "-n 5x" "-n 10001" "-T -1" "-T x" "-S -1" "-S x" "-d 10" "-d x" \
                   "-t data/missing.log" "-M data/missing.log" "-L data/missing.log" \
                   "-w data/missing/x" "-w data/missing/../../x"; do
        # shellcheck disable=SC2086
        $TMPLTR $options data/basic.log > "$TEST_OUTPUT_DIR/bad.out" 2> "$TEST_OUTPUT_DIR/bad.err"
        echo "$options exit=$? output=$(wc -c < "$TEST_OUTPUT_DIR/bad.out" | tr -d ' ') error=$(grep -c '^ERR - ' "$TEST_OUTPUT_DIR/bad.err" | sed 's/^[1-9].*/yes/')"
    done
}
run_test "bad_options" bad_options "expected/bad_options.out"

run_test "bad_empty_number" \
    "$TMPLTR -d '' data/basic.log > /dev/null 2>&1; echo exit=\$?" \
    "expected/bad_empty_number.out"

# The file of -w must also have the templates from -t, each one time, and the
# screen only the new ones
saved_with_loaded() {
    local known="$TEST_OUTPUT_DIR/known.txt" all="$TEST_OUTPUT_DIR/all.txt"
    printf '%s\n' '# comment' '' '%s %d' '%s [%s]' > "$known"
    printf 'load 55\nFailed login from 10.0.0.1\n' | $TMPLTR -t "$known" -w "$all" -
    LC_ALL=C sort "$all"
    # also if there is no new template, and if the two files are the same
    printf 'load 55\n' | $TMPLTR -q -t "$known" -w "$known" -
    LC_ALL=C sort "$known"
}
run_test "saved_with_loaded" saved_with_loaded "expected/saved_with_loaded.out"

# The file of -w must keep its contents if a different option is not good
run_test "bad_option_keeps_file" \
    "echo old > $TEST_OUTPUT_DIR/keep.txt; $TMPLTR -w $TEST_OUTPUT_DIR/keep.txt -Z data/basic.log > /dev/null 2>&1; echo exit=\$?; cat $TEST_OUTPUT_DIR/keep.txt" \
    "expected/bad_option_keeps_file.out"

# Options that show information, and debug levels
run_test "information_options" \
    "$TMPLTR -v | grep -c '^tmpltr v[0-9]'; $TMPLTR --version > /dev/null; echo exit=\$?; $TMPLTR -h 2>&1 | grep -c '^ -'; $TMPLTR --help > /dev/null 2>&1; echo exit=\$?; for i in 0 1 9; do $TMPLTR -d \$i data/basic.log > /dev/null 2>&1; echo debug \$i exit=\$?; done" \
    "expected/information_options.out"

# Many different values in a field use other storage. The depth is more than
# the number of values, less than it, and near the changes at 8 and 32 values.
cluster_values() {
    local depth
    for depth in 7 8 9 16 17 31 32 33 34 65 100 1000; do
        awk 'BEGIN { for (r = 0; r < 3; r++) for (i = 1; i <= 100; i++) print "user u" i " login from hostA" }' |
            $TMPLTR -c -n $depth -
    done
}
run_test "cluster_values" cluster_values "expected/cluster_values.out"

# An incomplete result must give an error
if [ -c /dev/full ]; then
    run_test "write_error" \
        "$TMPLTR data/basic.log 2>&1 > /dev/full; echo exit=\$?" \
        "expected/write_error.out"
fi
fi # regression tests for recent fixes

# =============================================================================
# EDGE CASES AND ERROR HANDLING
# =============================================================================
if want other; then
echo
echo ">>> Edge Cases and Error Handling"
echo

# Test 19: Empty file
run_test "empty_file" \
    "$TMPLTR data/empty.log" \
    "expected/empty.out"

# Test 20: Single line
run_test "single_line" \
    "echo 'test line' | $TMPLTR -" \
    "expected/single_line.out"

# Blank lines have an empty template, not the one of the line before them
run_test "blank_lines" \
    "printf 'hello world\\n\\n\\n' | $TMPLTR - | sort" \
    "expected/blank_lines.out"

# A sample that is cut still ends the line
run_test "cut_sample_line_ending" \
    "awk 'BEGIN { for (i = 0; i < 1500; i++) printf \"abc \"; print \"\"; print \"a b\" }' | $TMPLTR - | wc -l | tr -d ' '" \
    "expected/cut_sample.out"

# Test 21: Very long lines
run_test "long_lines" \
    "$TMPLTR data/long_lines.log" \
    "expected/long_lines.out"

# Test 22: Binary data handling
run_test "binary_data" \
    "$TMPLTR data/binary_mixed.log" \
    "expected/binary_mixed.out"

# =============================================================================
# LINE ENDINGS (output must be identical to the LF version of the same data)
# =============================================================================
echo
echo ">>> Line Ending Tests"
echo

for eol in crlf cr mixed_eol; do
    run_test "eol_${eol}" \
        "$TMPLTR data/basic_${eol}.log" \
        "expected/basic_template.out"
    run_test "eol_${eol}_cluster" \
        "$TMPLTR -c data/basic_${eol}.log" \
        "expected/cluster_default.out"
    run_test "eol_${eol}_stdin" \
        "cat data/basic_${eol}.log | $TMPLTR -" \
        "expected/basic_template.out"
done

run_test "eol_missing_at_eof" \
    "printf '%s' \"\$(cat data/basic.log)\" | $TMPLTR -" \
    "expected/basic_template.out"

run_test "eol_crlf_match_template_file" \
    "$TMPLTR -M data/match_templates_crlf.txt data/basic_crlf.log" \
    "expected/template_match.out"

run_test "eol_crlf_match_line_file" \
    "$TMPLTR -L data/match_lines_crlf.txt data/basic_cr.log" \
    "expected/template_match.out"

run_test "eol_crlf_template_file" \
    "$TMPLTR -t data/ignore_templates_crlf.txt data/basic.log" \
    "expected/filtered.out"
fi # edge cases and error handling

# =============================================================================
# TEMPLATE FILE OPERATIONS
# =============================================================================
if want other; then
echo
echo ">>> Template File Operations"
echo

# Test 23: Save templates
run_test "save_templates" \
    "$TMPLTR -w $TEST_OUTPUT_DIR/templates.txt data/basic.log > /dev/null && wc -l < $TEST_OUTPUT_DIR/templates.txt" \
    "expected/template_count.out"

# Test 24: Load and ignore templates
run_test "load_templates" \
    "$TMPLTR -t data/ignore_templates.txt data/basic.log" \
    "expected/filtered.out"
fi # template file operations

# =============================================================================
# REAL LOG TESTS
# =============================================================================
if want perf; then
echo
echo ">>> Real Log Tests"
echo

PERF_LOG="data/perf_100k.log"
if [ ! -d "$REAL_LOG_DIR" ]; then
    echo "Skipping real log tests ($REAL_LOG_DIR not found)"
elif ! REAL_LOG_TMP=$(mktemp -d "${TMPDIR:-/tmp}/tmpltr_test.XXXXXX"); then
    echo "Skipping real log tests (cannot make a temporary directory)"
elif ! build_real_sample "$REAL_LOG_TMP/real.log"; then
    echo "Skipping real log tests (no readable logs in $REAL_LOG_DIR)"
else
    echo "Using logs from $REAL_LOG_DIR"
    PERF_LOG="$REAL_LOG_TMP/real.log"
    run_real_log_test "real_logs" "" "$PERF_LOG"
    run_real_log_test "real_logs_cluster" "-c" "$PERF_LOG"
fi
fi # real log tests

# =============================================================================
# PERFORMANCE TESTS
# =============================================================================
if want perf; then
echo
echo ">>> Performance Tests"
echo

# Test 25: Non-clustering performance (expect >500K lines/min)
run_perf_test "perf_no_cluster" \
    "$TMPLTR $PERF_LOG" \
    "8333" \
    "$PERF_LOG"

# Test 26: Clustering performance (expect >100K lines/min) 
run_perf_test "perf_cluster" \
    "$TMPLTR -c $PERF_LOG" \
    "1666" \
    "$PERF_LOG"
fi # performance tests

# =============================================================================
# MEMORY TESTS
# =============================================================================
if want memory; then
echo
echo ">>> Memory Tests"
echo

MEMORY_TOOLS=0

# All options of a program with all test data. The arguments are the command.
all_options() {
    local file options

    for file in data/*.log; do
        # the large files need too much time here
        case "$file" in data/perf_*) continue ;; esac
        for options in "" "-g" "-c" "-c -n 5" "-w $TEST_OUTPUT_DIR/memory_templates.txt" \
                       "-t $TEST_OUTPUT_DIR/memory_templates.txt" "-c -t data/ignore_templates.txt"; do
            # shellcheck disable=SC2086
            if ! "$@" $options "$file" > /dev/null; then
                echo "FAIL: options [$options] file [$file]"
                return 1
            fi
        done
    done
    "$@" -m '%s %s' data/basic.log > /dev/null && "$@" -l 'test line' data/basic.log > /dev/null
}

# Memory errors, undefined behavior and leaks, with the sanitizers of the compiler
SANITIZE="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
echo 'int main(void) { return 0; }' > "$TEST_OUTPUT_DIR/sanitizer.c"
# shellcheck disable=SC2086
if ${CC:-cc} $SANITIZE "$TEST_OUTPUT_DIR/sanitizer.c" -o "$TEST_OUTPUT_DIR/sanitizer" > /dev/null 2>&1 &&
   "$TEST_OUTPUT_DIR/sanitizer" > /dev/null 2>&1; then
    MEMORY_TOOLS=$((MEMORY_TOOLS + 1))
    # shellcheck disable=SC2086
    build_test "$TEST_OUTPUT_DIR/tmpltr_san" "$(sources tmpltr)" $SANITIZE &
    BUILD_1=$!
    # shellcheck disable=SC2086
    build_test "$TEST_OUTPUT_DIR/library_san" ../src/check_libtmpltr.c $SANITIZE &
    BUILD_2=$!
    # shellcheck disable=SC2086
    build_test "$TEST_OUTPUT_DIR/parser_san" ../src/check_parser.c $SANITIZE &
    BUILD_3=$!
    run_check "sanitizer_build_program" wait $BUILD_1
    run_check "sanitizer_build_library_check" wait $BUILD_2
    run_check "sanitizer_build_parser_check" wait $BUILD_3
    run_check "sanitizer_program" all_options "$TEST_OUTPUT_DIR/tmpltr_san"
    run_check "sanitizer_library_check" "$TEST_OUTPUT_DIR/library_san"
    run_check "sanitizer_parser_check" "$TEST_OUTPUT_DIR/parser_san"
else
    echo "Skipping sanitizer tests (the compiler does not have them)"
fi

# The same with valgrind. The normal program can have instructions of the CPU
# that valgrind does not know, so it is built again.
if ! command -v valgrind > /dev/null 2>&1; then
    echo "Skipping valgrind tests (valgrind not installed)"
elif ! build_test "$TEST_OUTPUT_DIR/tmpltr_plain" "$(sources tmpltr)"; then
    echo "Skipping valgrind tests (unable to build the program)"
elif valgrind "$TEST_OUTPUT_DIR/tmpltr_plain" data/basic.log 2>&1 | grep -q "Fatal error at startup"; then
    echo "Skipping valgrind tests (missing glibc debug symbols)"
    echo "  Hint: Install libc6-dbg (Debian/Ubuntu) or glibc-debuginfo (RHEL/Fedora)"
else
    MEMORY_TOOLS=$((MEMORY_TOOLS + 1))
    run_check "valgrind_program" all_options valgrind -q --leak-check=full --error-exitcode=1 \
        --track-origins=yes "$TEST_OUTPUT_DIR/tmpltr_plain"
fi

# "make test-memory" must not pass if it did not do a test
if [ $MEMORY_TOOLS -eq 0 ] && [ "$SECTION" = "memory" ]; then
    echo -e "${RED}FAILED${NC} (no sanitizers and no valgrind)"
    TESTS_FAILED=$((TESTS_FAILED + 1))
fi
fi # memory tests

# =============================================================================
# FUZZ TESTS, only if you ask for them: they use random data and need a minute
# =============================================================================
if [ "$SECTION" = "fuzz" ]; then
echo
echo ">>> Fuzz Tests"
echo

FUZZ_CC="${FUZZ_CC:-clang}"
FUZZ_SECONDS="${FUZZ_SECONDS:-50}"  # for each fuzz test, they run at the same time
FUZZ_JOBS="${FUZZ_JOBS:-4}"         # processes for each fuzz test
FUZZ_SEED="${FUZZ_SEED:-9}"         # of the random addresses
FUZZ_FAILURES="fuzz_failures"       # stays after the test, with the input that failed
SANITIZE="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"

# $1 = name, $2 = maximum length of the input
run_fuzz() {
    "$TEST_OUTPUT_DIR/$1" -fork="$FUZZ_JOBS" -max_total_time="$FUZZ_SECONDS" -max_len="$2" \
        -dict=fuzz/dictionary.txt -artifact_prefix="$FUZZ_FAILURES/$1-" \
        "$TEST_OUTPUT_DIR/corpus_$1" "$TEST_OUTPUT_DIR/seeds" > "$TEST_OUTPUT_DIR/$1.run" 2>&1
}

# Wait for a test that runs in the background, and show its messages
finish() {
    local result=0
    wait "$1" || result=1
    [ $result -eq 0 ] || cat "$TEST_OUTPUT_DIR/$2.run"
    return $result
}

echo 'int LLVMFuzzerTestOneInput(const unsigned char *d, unsigned long n) { (void)d; (void)n; return 0; }' \
    > "$TEST_OUTPUT_DIR/fuzzer.c"
if ! "$FUZZ_CC" -fsanitize=fuzzer,address,undefined "$TEST_OUTPUT_DIR/fuzzer.c" \
        -o "$TEST_OUTPUT_DIR/fuzzer" > /dev/null 2>&1; then
    echo -e "${RED}FAILED${NC} ($FUZZ_CC with libFuzzer is necessary, set FUZZ_CC)"
    TESTS_RUN=$((TESTS_RUN + 1))
    TESTS_FAILED=$((TESTS_FAILED + 1))
else
    # shellcheck disable=SC2086
    {
        CC="$FUZZ_CC" build_test "$TEST_OUTPUT_DIR/fuzz_parser" fuzz/fuzz_parser.c \
            -fsanitize=fuzzer $SANITIZE &
        BUILD_1=$!
        CC="$FUZZ_CC" build_test "$TEST_OUTPUT_DIR/fuzz_stream" fuzz/fuzz_stream.c \
            -fsanitize=fuzzer $SANITIZE &
        BUILD_2=$!
        CC="$FUZZ_CC" build_test "$TEST_OUTPUT_DIR/check_address" fuzz/check_address.c $SANITIZE &
        BUILD_3=$!
        CC="$FUZZ_CC" build_test "$TEST_OUTPUT_DIR/check_alloc" fuzz/check_alloc.c $SANITIZE \
            -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc &
        BUILD_4=$!
    }
    run_check "fuzz_build_parser" wait $BUILD_1
    run_check "fuzz_build_stream" wait $BUILD_2
    run_check "fuzz_build_address" wait $BUILD_3
    run_check "fuzz_build_alloc" wait $BUILD_4

    # Start with the generated test data: files, and single lines
    mkdir -p "$FUZZ_FAILURES" "$TEST_OUTPUT_DIR/seeds" \
        "$TEST_OUTPUT_DIR/corpus_fuzz_parser" "$TEST_OUTPUT_DIR/corpus_fuzz_stream"
    for file in data/*.log; do
        case "$file" in data/perf_*) continue ;; esac
        cp "$file" "$TEST_OUTPUT_DIR/seeds/"
        head -n 20 "$file" | split -l 1 -a 3 - "$TEST_OUTPUT_DIR/seeds/$(basename "$file")-"
    done

    run_fuzz fuzz_parser 70000 &
    RUN_1=$!
    run_fuzz fuzz_stream 100000 &
    RUN_2=$!
    "$TEST_OUTPUT_DIR/check_address" "$FUZZ_SEED" > "$TEST_OUTPUT_DIR/check_address.run" 2>&1 &
    RUN_3=$!
    "$TEST_OUTPUT_DIR/check_alloc" > "$TEST_OUTPUT_DIR/check_alloc.run" 2>&1 &
    RUN_4=$!
    run_check "address_forms" finish $RUN_3 check_address
    run_check "allocation_failures" finish $RUN_4 check_alloc
    run_check "fuzz_parser" finish $RUN_1 fuzz_parser
    run_check "fuzz_stream" finish $RUN_2 fuzz_stream
    for name in fuzz_parser fuzz_stream; do
        echo "  $name: $(grep -ao '^#[0-9]*: cov: [0-9]*' "$TEST_OUTPUT_DIR/$name.run" | tail -1 | sed 's/^#\([0-9]*\): cov: /\1 inputs, coverage /')"
    done

    # Remove the directory if it is empty
    rmdir "$FUZZ_FAILURES" 2> /dev/null || echo "Inputs that failed: tests/$FUZZ_FAILURES"
fi
fi # fuzz tests

# =============================================================================
# TEST SUMMARY
# =============================================================================
echo
echo "================================="
echo "Test Summary"
echo "================================="
echo "Tests run:    $TESTS_RUN"
echo -e "Tests passed: ${GREEN}$TESTS_PASSED${NC}"
echo -e "Tests failed: ${RED}$TESTS_FAILED${NC}"

if [ $TESTS_FAILED -eq 0 ]; then
    echo -e "${GREEN}All tests passed!${NC}"
    exit 0
else
    echo -e "${RED}Some tests failed!${NC}"
    exit 1
fi