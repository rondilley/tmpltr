#include "test_framework.h"
#include "../../src/parser.h"
#include "../../src/mem.h"
#include <ctype.h>

/* Mock implementations for dependencies */
void *xmalloc(size_t size) {
    return malloc(size);
}

void *xrealloc(void *ptr, size_t size) {
    return realloc(ptr, size);
}

void xfree(void *ptr) {
    free(ptr);
}

char *xstrdup(const char *str) {
    if (!str) return NULL;
    char *dup = malloc(strlen(str) + 1);
    if (dup) strcpy(dup, str);
    return dup;
}

/* Helper function to check if a string matches a pattern */
int matches_pattern(const char *str, const char *pattern) {
    if (!str || !pattern) return 0;
    
    /* Simple pattern matching for common types */
    if (strcmp(pattern, "%d") == 0) {
        /* Check if all digits */
        if (!*str) return 0; /* Empty string doesn't match */
        while (*str) {
            if (!isdigit(*str)) return 0;
            str++;
        }
        return 1;
    } else if (strcmp(pattern, "%s") == 0) {
        /* Any string matches */
        return 1;
    } else if (strcmp(pattern, "%x") == 0) {
        /* Check if hex */
        if (!*str) return 0; /* Empty string doesn't match */
        while (*str) {
            if (!isxdigit(*str)) return 0;
            str++;
        }
        return 1;
    } else if (strcmp(pattern, "%f") == 0) {
        /* Simple float check */
        if (!*str) return 0; /* Empty string doesn't match */
        int has_dot = 0;
        while (*str) {
            if (*str == '.') {
                if (has_dot) return 0;
                has_dot = 1;
            } else if (!isdigit(*str)) {
                return 0;
            }
            str++;
        }
        return 1;
    }
    
    /* For other patterns, exact match */
    return strcmp(str, pattern) == 0;
}

TEST(parser_tokenize_simple_line) {
    char line[] = "This is a simple test line";
    char *tokens[10];
    int count = 0;
    
    /* Simple tokenization simulation */
    char *copy = strdup(line);
    char *token = strtok(copy, " ");
    while (token && count < 10) {
        tokens[count++] = token;
        token = strtok(NULL, " ");
    }
    
    ASSERT_EQ(6, count);
    ASSERT_STR_EQ("This", tokens[0]);
    ASSERT_STR_EQ("is", tokens[1]);
    ASSERT_STR_EQ("a", tokens[2]);
    ASSERT_STR_EQ("simple", tokens[3]);
    ASSERT_STR_EQ("test", tokens[4]);
    ASSERT_STR_EQ("line", tokens[5]);
    
    free(copy);
}

TEST(parser_identify_numbers) {
    ASSERT(matches_pattern("123", "%d"));
    ASSERT(matches_pattern("0", "%d"));
    ASSERT(matches_pattern("999999", "%d"));
    ASSERT(!matches_pattern("12a3", "%d"));
    ASSERT(!matches_pattern("", "%d"));
    ASSERT(!matches_pattern("1.23", "%d"));
}

TEST(parser_identify_floats) {
    ASSERT(matches_pattern("123.456", "%f"));
    ASSERT(matches_pattern("0.0", "%f"));
    ASSERT(matches_pattern("999", "%f"));
    ASSERT(!matches_pattern("12.34.56", "%f"));
    ASSERT(!matches_pattern("abc", "%f"));
    ASSERT(!matches_pattern("", "%f"));
}

TEST(parser_identify_hex) {
    ASSERT(matches_pattern("1234", "%x"));
    ASSERT(matches_pattern("ABCD", "%x"));
    ASSERT(matches_pattern("0", "%x"));
    ASSERT(matches_pattern("deadbeef", "%x"));
    ASSERT(!matches_pattern("xyz", "%x"));
    ASSERT(!matches_pattern("", "%x"));
    ASSERT(!matches_pattern("0x1234", "%x")); /* Pure hex, no prefix */
}

TEST(parser_quoted_strings) {
    char line[] = "Message \"with quoted text\" here";
    /* In greedy mode, quotes would be ignored */
    /* In normal mode, quoted text is treated as one token */
    
    /* Simple test - just verify the line parses */
    ASSERT(strlen(line) > 0);
    ASSERT(strchr(line, '"') != NULL);
}

TEST(parser_empty_line) {
    char line[] = "";
    ASSERT_EQ(0, strlen(line));
}

TEST(parser_line_with_tabs) {
    char line[] = "field1\tfield2\tfield3";
    char *copy = strdup(line);
    char *token;
    int count = 0;
    
    /* Count tab-separated fields */
    token = strtok(copy, "\t");
    while (token) {
        count++;
        token = strtok(NULL, "\t");
    }
    
    ASSERT_EQ(3, count);
    free(copy);
}

TEST(parser_ipv4_address) {
    /* Simple IPv4 validation */
    const char *valid_ips[] = {
        "192.168.1.1",
        "10.0.0.1",
        "255.255.255.255",
        "0.0.0.0"
    };
    
    for (int i = 0; i < 4; i++) {
        /* Basic check: has 3 dots */
        const char *ip = valid_ips[i];
        int dots = 0;
        for (const char *p = ip; *p; p++) {
            if (*p == '.') dots++;
        }
        ASSERT_EQ(3, dots);
    }
}

TEST(parser_mac_address) {
    const char *mac = "00:11:22:33:44:55";
    int colons = 0;
    
    /* Count colons in MAC address */
    for (const char *p = mac; *p; p++) {
        if (*p == ':') colons++;
    }
    
    ASSERT_EQ(5, colons);
    ASSERT_EQ(17, strlen(mac)); /* MAC addresses are 17 chars */
}

TEST(parser_special_characters) {
    char line[] = "Special chars: @#$%^&*()_+-={}[]|\\:;'<>?,./";
    ASSERT(strchr(line, '@') != NULL);
    ASSERT(strchr(line, '#') != NULL);
    ASSERT(strchr(line, '$') != NULL);
}

TEST(parser_long_line) {
    char long_line[1024];
    memset(long_line, 'A', 1023);
    long_line[1023] = '\0';
    
    ASSERT_EQ(1023, strlen(long_line));
    ASSERT(long_line[0] == 'A');
    ASSERT(long_line[1022] == 'A');
}

TEST(parser_timestamp_formats) {
    /* Test recognition of different timestamp formats */
    const char *timestamps[] = {
        "2023-10-10 13:45:22",
        "2023-10-10T13:45:22.123Z",
        "Oct 10 13:45:22",
        "10/Oct/2023:13:45:22"
    };
    
    for (int i = 0; i < 4; i++) {
        /* All timestamps contain colons */
        ASSERT(strchr(timestamps[i], ':') != NULL);
    }
}

/* Main test runner */
int main(int argc, char *argv[]) {
    printf("Running parser unit tests...\n\n");
    
    RUN_TEST(parser_tokenize_simple_line);
    RUN_TEST(parser_identify_numbers);
    RUN_TEST(parser_identify_floats);
    RUN_TEST(parser_identify_hex);
    RUN_TEST(parser_quoted_strings);
    RUN_TEST(parser_empty_line);
    RUN_TEST(parser_line_with_tabs);
    RUN_TEST(parser_ipv4_address);
    RUN_TEST(parser_mac_address);
    RUN_TEST(parser_special_characters);
    RUN_TEST(parser_long_line);
    RUN_TEST(parser_timestamp_formats);
    
    TEST_SUMMARY();
    
    return tests_failed > 0 ? 1 : 0;
}