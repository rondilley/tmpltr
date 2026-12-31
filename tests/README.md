# tmpltr Test Suite

Comprehensive test harness for validating all tmpltr functionality.

## Quick Start

After the build, from the top directory of tmpltr:
```bash
make test           # Run all tests
make test-verbose   # Run with verbose output
make test-perf      # Run the performance tests and the system log tests
make test-regression # Run the regression tests
make test-memory    # Run the memory tests
make test-fuzz      # Run the fuzz tests
make test-generate  # Generate expected outputs
```

From the tests directory:
```bash
make test       # Run all tests
make generate   # Generate test data and expected outputs
make verbose    # Run with verbose output
```

`make check` is a different command. It does the tests of the library, the parser, and
`gui/core`. These tests do not open a window, and GTK or AppKit is not
necessary. There are no automatic tests for the windows of the GUI.

The files in `expected/` are only on your computer, because `.gitignore` has the
pattern `*.out`. If they are not there, or if a new version of tmpltr changed the
output, run `make test-generate`. First examine the differences that `make test` shows.

On Windows, CMake builds the tests for the GUI and the library:
```
cmake -G Ninja -B build
cmake --build build
ctest --test-dir build
```

This does not run the tests of the `tmpltr` command. The library test
`check_libtmpltr` runs only if you build with MinGW-w64.

## Test Categories

### 1. Basic Functionality Tests
- Template generation
- Clustering with different depths
- Template matching
- Quote handling

### 2. Field Type Detection Tests
- Integer detection (%d)
- Float detection (%f)
- Hexadecimal detection (%x)
- MAC address detection (%m)
- IP address detection (%i, %I)
- BASE64 detection (%b)
- Syslog date detection (%D)
- ISO timestamp detection (%t)

### 3. Regression Tests
Tests for problems that we corrected:
- BASE64 padding handling
- BASE64 special characters (+, /)
- Asterisk (*) character handling
- Uppercase and lowercase letters in HEX values
- Syslog date position requirements
- Text after a MAC address with mixed case
- Text after a NUL character
- An address with three numbers at the end of a line
- An IPv6 address that starts with a letter, or that has "::"
- Text that is not ASCII
- Error exit code when the program cannot read a file or write its output
- Error exit code when an option or its value is not good
- Cluster fields with many different values
- Control characters in log data
- The limits for the number of templates and for their memory
- Fields that are longer than 32 KB
- Lines that are longer than 64 KB
- Templates that are longer than 8191 characters

### 4. Edge Cases
- Empty files
- Single line inputs
- Very long lines (4KB+)
- Binary data mixed with text

### 5. Template File Operations
- Saving templates to file (-w), also with -q and with -t
- Loading and ignoring templates (-t)
- Template filtering

### 6. Performance Tests
- Non-clustering performance (target: >10M lines/min)
- Clustering performance (target: >1M lines/min)

### 7. System Log Tests
On tars, the tests use the system logs in `/var/log/remote`. The script makes a
sample of a maximum of 64 MB from the newest complete days. It uses these files:
`daemon`, `authpriv`, `auth`, `cron`, `mail`, `user`, and `local0`.

- The template counts must add up to the number of lines in the sample.
- A second run that ignores the saved templates must show no output.
- The performance tests use the same sample.

The sample contains private data. The script writes it to a temporary directory
and deletes it at the end.

On a host that does not have these logs, the script skips the system log tests. The
performance tests then use `data/perf_100k.log`. To use a different log
directory, set `TMPLTR_LOG_DIR`:

```bash
TMPLTR_LOG_DIR=/path/to/logs make test
```

### 8. Memory Tests
The script builds the program and the two library checks again, with the
sanitizers of the compiler. These find memory errors, undefined behavior, and
memory leaks. The program then reads all small data files with different options.

If valgrind is installed, the script does the same with valgrind.
`make test-memory` gives an error if the two tools are not available.

### 9. Fuzz Tests
`make test-fuzz` uses random data and runs for about one minute. It is not a part of
`make test`. It must have clang with libFuzzer. These are the tests:

- `fuzz_parser`: random lines. The template and the fields must keep all text.
- `fuzz_stream`: random files. The file function and the line function must give
  the same templates, and saved templates must hide all lines.
- `check_address`: random IPv6 addresses. Each address must be one `%I` field.
- `check_alloc`: memory allocations that fail. The library must report the error.

You can change these variables:

- `FUZZ_SECONDS`: the time for each fuzz test (default: 50)
- `FUZZ_JOBS`: the number of processes for each fuzz test (default: 4)
- `FUZZ_SEED`: the start value for the random addresses (default: 9)
- `FUZZ_CC`: the compiler (default: clang)

```bash
FUZZ_SECONDS=3600 FUZZ_JOBS=8 make test-fuzz
```

If a fuzz test fails, the input stays in `tests/fuzz_failures`.

## Directory Structure

```
tests/
├── run_tests.sh              # Main test runner
├── create_expected_outputs.sh # Generate expected outputs
├── Makefile                  # Standalone test Makefile
├── README.md                 # This file
├── data/                     # Test input data
│   ├── basic.log
│   ├── base64.log
│   ├── hex_values.log
│   └── ...
├── expected/                 # Expected output files
│   ├── basic_template.out
│   ├── cluster_default.out
│   └── ...
├── fuzz/                     # Source files of the fuzz tests
└── scripts/                  # Test helper scripts
    └── generate_test_data.sh

```

## Adding New Tests

1. Add test data to `data/` directory
2. Add test case to `run_tests.sh`:
   ```bash
   run_test "test_name" \
       "$TMPLTR options data/input.log" \
       "expected/output.out"
   ```
3. Generate expected output:
   ```bash
   ../src/tmpltr options data/input.log > expected/output.out
   ```
4. Do the tests again

## Test Output

The tests show output in color:
- 🟢 **PASSED** - Test succeeded
- 🔴 **FAILED** - The result was incorrect (shows the diff)
- 🟡 **SKIPPED** - Test skipped (missing dependencies)

## Continuous Integration

The test suite can be integrated with CI systems:
```bash
make test || exit 1  # Exits with error code on failure
```

## Troubleshooting

### Test Failures
1. Check the diff output to see what changed
2. Verify if the change is intentional
3. If the change is intentional, make the reference outputs again:
   ```bash
   make test-generate
   ```

### Failures on macOS
Two tests of `make test` fail on macOS. The cause is the test script, not tmpltr:
- `memory_limit`: macOS does not have the memory limit of `ulimit -v`
- `complete_lines`: `uniq -c` on macOS writes a different number of spaces

### Performance Test Failures
- Performance tests can be unsuccessful on slow systems
- Adjust thresholds in `run_tests.sh` if necessary
- Use `make test-perf` to run only the performance tests and the system log tests

### Memory Test Failures
- For the sanitizers, install the libraries of the compiler, for example `libasan`
- valgrind can report incorrect errors with some libraries
- Use suppression files if necessary

## Dependencies

- bash 4.0+
- bc (for performance calculations)
- diff (for output comparison)
- gcc or clang with sanitizers (for memory tests)
- valgrind (optional, for memory tests)
- perl (for test data generation)