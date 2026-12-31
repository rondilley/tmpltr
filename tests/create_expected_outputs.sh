#!/usr/bin/env bash
#
# Create expected output files for tmpltr tests
# Run this after confirming tmpltr is working correctly
#

TMPLTR="../src/tmpltr"

# Check if tmpltr exists
if [ ! -x "$TMPLTR" ]; then
    echo "Error: tmpltr binary not found at $TMPLTR"
    exit 1
fi

# Generate test data first
echo "Generating test data..."
chmod +x scripts/generate_test_data.sh
scripts/generate_test_data.sh

# Create expected directory
mkdir -p expected

echo "Creating expected output files..."

# Basic functionality
$TMPLTR data/basic.log > expected/basic_template.out
$TMPLTR -c data/basic.log > expected/cluster_default.out
$TMPLTR -c -n 5 data/basic.log > expected/cluster_depth_5.out
# Known answer rather than tmpltr output, so broken matching is caught
grep 'ERROR Failed login attempt' data/basic.log > expected/template_match.out
$TMPLTR -g data/quoted.log > expected/ignore_quotes.out

# Field type detection
$TMPLTR data/integers.log > expected/int_detection.out
$TMPLTR data/floats.log > expected/float_detection.out
$TMPLTR data/hex_values.log > expected/hex_detection.out
$TMPLTR data/mac_addresses.log > expected/mac_detection.out
$TMPLTR data/ip_addresses.log > expected/ip_detection.out
$TMPLTR data/base64.log > expected/base64_detection.out
$TMPLTR data/syslog_dates.log > expected/syslog_date_detection.out
$TMPLTR data/iso_timestamps.log > expected/iso_timestamp_detection.out

# Regression tests
echo 'SGVsbG8gV29ybGQ=' | $TMPLTR - > expected/base64_padding.out
echo 'dGVzdCt0ZXN0L3Rlc3Q=' | $TMPLTR - > expected/base64_special.out
echo '*A****' | $TMPLTR - > expected/asterisk.out
$TMPLTR data/hex_mixed_case.log > expected/hex_case.out
$TMPLTR data/syslog_position.log > expected/syslog_position.out

# Edge cases
$TMPLTR data/empty.log > expected/empty.out
echo 'test line' | $TMPLTR - > expected/single_line.out
$TMPLTR data/long_lines.log > expected/long_lines.out
$TMPLTR data/binary_mixed.log > expected/binary_mixed.out

# Known answers rather than tmpltr output
printf '%12d %s\n' 1 '%s %s||hello world' 2 '||' > expected/blank_lines.out
echo 2 > expected/cut_sample.out
printf '%s\n' '           1 %s %s %s %i||Failed login from 10.0.0.1' '%s %d' '%s %s %s %i' '%s [%s]' \
    '%s %d' '%s [%s]' > expected/saved_with_loaded.out
printf '%12d %s\n' 1 '%c %s:%d %s %s %i = %s||x aa:Bb:01 alert from 10.0.0.1 = yes' \
    1 '%c %s:%d %s %s||x aa:Bb:01 login ok' > expected/mac_mixed_case.out
printf '%12d %s\n' 1 '%s %s %s %i = %s||login ok\x01 from 10.0.0.1 = yes' \
    1 '%s %s||login ok' > expected/nul_hides_text.out
printf '%12d %s\n' 1 '%c %s %c||x 192.168.1 y' 1 '%c %s||x 192.168.1' > expected/short_address.out
printf '%12d %s\n' 1 '%s %I %c||from fe80:0:0:0:202:b3ff:fe1e:8329 x' \
    1 '%s %I %s %d||from ::1 port 22' 1 '%s %I, %s||to 64:ff9b::1, 12:34:56' \
    1 '%s %I: %c||from fe80::1: x' > expected/ipv6_letters.out
printf '%12d %b\n' 1 '%s %s %s||login ok \0303\0251\0303\0251' 1 '%s %s||login ok' > expected/not_ascii.out
printf '0\nexit=1\n1\n2\nexit=1\n1\n2\nexit=1\n1\n2\nexit=0\n0\n' > expected/read_error.out
{
    for options in -C -Z --bad -n "-n 0" "-n 5x" "-n 10001" "-T -1" "-T x" "-S -1" "-S x" "-d 10" "-d x" \
                   "-t data/missing.log" "-M data/missing.log" "-L data/missing.log" \
                   "-w data/missing/x" "-w data/missing/../../x"; do
        echo "$options exit=1 output=0 error=yes"
    done
} > expected/bad_options.out
echo exit=1 > expected/bad_empty_number.out
for words in 2000 4094 4095 5000 100000; do
    echo "$words 2 %s %s %i login ok"
done > expected/long_templates.out
{
    for size in 65533 65534 65535 65536 65537 131071 131072 300001 16777215 16777216; do
        echo "      4 $size 1"
    done
    echo "      4 16777217 2"
    echo $((13 + 5 + 5000001 + 14 + 1))
} > expected/complete_lines.out
for size in 32766 32767 32769 60001; do
    printf '%12d %s\n' 1 '%s %s %s' 1 '%s %s %s %i' 1 '%s %s %s = %s'
done > expected/long_fields.out
{
    printf '%12d %s\n' 1 '%x %s %s %s ||d \xc2\x9b é \xff \x7f' 1 '%x %s %s||e € \xed\xa0\x80'
    printf '%12d %s\t%s\n' 1 '%x ]%d;%s %x%x||a \x1b]0;title\x07 b' c
} | LC_ALL=C sort > expected/control_characters.out
echo 0 >> expected/control_characters.out
{
    R1='           1 %x:||a:'; R2='           1 %x: %x:||b: c:'
    R3='           2 %x: %x: %x:||b: c: d:'; R4='           1 %c:||x:'
    M1='lines have other templates and are not in the result, see options -T and -S'
    M2='templates reached, no more are collected'
    printf '%s\n' "$R4" "$R2" "$R1" "$R3" 'limit 0 exit=0'
    printf '%s\n' "$R2" "$R1" "ERR - 3 $M1" "ERR - Limit of 2 $M2" 'limit 2 exit=1'
    printf '%s\n' "$R2" "$R1" "$R3" "ERR - 1 $M1" "ERR - Limit of 3 $M2" 'limit 3 exit=1'
    printf '%s\n' "$R4" "$R2" "$R1" "$R3" 'limit 4 exit=0'
} > expected/template_limit.out
printf '%s\n' '-S 20 exit=1' 'sum=8192 some=1 1' '-S 20 -c exit=1' 'sum=8192 some=1 1' \
    '-S 0 exit=0' 'sum=8192 some=1 0' > expected/memory_limit.out
printf '3\n0\n' > expected/control_characters_saved.out
printf 'exit=0\n2\nsame=0\n' > expected/quiet_saves_templates.out
echo same=0 > expected/control_characters_match.out
printf '%s\t%s\n%s\n%s\n' 'a \x1b]0;title\x07 b' c 'd \xc2\x9b é \xff \x7f' 'e € \xed\xa0\x80' \
    > expected/control_characters_terminal.out
printf 'exit=1\nold\n' > expected/bad_option_keeps_file.out
printf '1\nexit=0\n15\nexit=0\ndebug 0 exit=0\ndebug 1 exit=0\ndebug 9 exit=0\n' > expected/information_options.out
for depth in 7 8 9 16 17 31 32 33 34 65 100 1000; do
    printf '%12d %s\n' 300 'user %s login from hostA||user u1 login from hostA'
done > expected/cluster_values.out
printf 'ERR - Unable to write output\nexit=1\n' > expected/write_error.out

# Template operations
$TMPLTR -w /tmp/test_templates.txt data/basic.log > /dev/null
wc -l < /tmp/test_templates.txt > expected/template_count.out
rm -f /tmp/test_templates.txt

$TMPLTR -t data/ignore_templates.txt data/basic.log > expected/filtered.out

# Memory test expected
echo "No leaks" > expected/no_leaks.out

echo "Expected output files created!"
echo
echo "Please review the expected outputs to ensure they are correct."
echo "If any outputs look wrong, fix tmpltr and regenerate."