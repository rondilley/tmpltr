# Standalone Makefile for tmpltr tests
# Can be used independently of the main build system

TMPLTR = ../src/tmpltr
SHELL = /bin/sh

.PHONY: all test clean generate verbose perf regression memory fuzz

# Default target runs all tests
all: test

# Run all tests
test:
	@chmod +x run_tests.sh
	@./run_tests.sh

# Generate test data and expected outputs
generate:
	@chmod +x create_expected_outputs.sh scripts/generate_test_data.sh
	@./create_expected_outputs.sh

# Run tests with verbose output
verbose:
	@chmod +x run_tests.sh
	@bash -x ./run_tests.sh

# Run only performance tests
perf:
	@chmod +x run_tests.sh
	@./run_tests.sh perf

# Run only regression tests
regression:
	@chmod +x run_tests.sh
	@./run_tests.sh regression

# Run only memory tests
memory:
	@chmod +x run_tests.sh
	@./run_tests.sh memory

# Run only fuzz tests
fuzz:
	@chmod +x run_tests.sh
	@./run_tests.sh fuzz

# Clean up test artifacts
clean:
	@rm -rf test_output_* data/perf_*.log
	@echo "Test artifacts cleaned"

# Help target
help:
	@echo "tmpltr Test Suite"
	@echo "================="
	@echo "Available targets:"
	@echo "  make test       - Run all tests"
	@echo "  make generate   - Generate test data and expected outputs"
	@echo "  make verbose    - Run tests with verbose output"
	@echo "  make perf       - Run only performance tests"
	@echo "  make regression - Run only regression tests"
	@echo "  make memory     - Run only memory tests"
	@echo "  make fuzz       - Run only fuzz tests (one minute, needs clang)"
	@echo "  make clean      - Remove test artifacts"
	@echo "  make help       - Show this help message"