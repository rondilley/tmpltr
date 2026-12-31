# tmpltr Architecture Document

## Overview

This document describes the architecture of tmpltr: a C library (`libtmpltr`), a CLI tool, a GUI for
Linux, macOS, and Windows, and a Python module. [LIBRARY.md](LIBRARY.md) tells how to use the library.

---

## Current Architecture

### High-Level Structure

```mermaid
graph TD
    subgraph Apps["Applications"]
        A1[main.c, util.c<br/>tmpltr command line tool<br/>options, output, SIGALRM]
        A2[python/tmpltr.py<br/>Python module, ctypes]
        A3[Other C programs]
        A4[gui/linux/main.c<br/>GTK 4 and libadwaita<br/>windows, worker thread]
        A5[gui/win32/main.c<br/>Windows<br/>windows, worker thread]
        A7[gui/macos/main.m<br/>macOS, AppKit<br/>windows, worker thread]
        A6[gui/core/model.c<br/>jobs, filter, ignore list, export]
        A4 --> A6
        A5 --> A6
        A7 --> A6
    end

    subgraph API["include/libtmpltr.h - public interface"]
        B1[libtmpltr.c<br/>context, options, callbacks<br/>processLine, tmpltr_foreach]
    end

    subgraph Core["Internal modules"]
        C1[io.c<br/>Line reader]
        C2[parser_interface.c, parser.c<br/>State machine, IPv6 tracker]
        C3[hash.c<br/>Templates, SipHash index]
        C4[tmpltr.c<br/>Field values, clusterTemplate]
        C5[match.c<br/>Match list]
        C6[string_intern.c<br/>One copy of each string]
    end

    subgraph Utils["Utilities"]
        D1[mem.c<br/>XMALLOC, XFREE]
        D2[char_class.c<br/>Character tables]
    end

    Apps --> API
    B1 --> C1
    B1 --> C2
    B1 --> C3
    B1 --> C4
    B1 --> C5
    C4 --> C6
    C5 --> C3
    Core --> Utils
```

### Module Dependencies

An arrow shows which header a file includes. The diagram does not show `sysdep.h` and
`common.h`, because almost all files include them.

```mermaid
graph LR
    subgraph CLI
        main.c
        main.h
        util.c
        util.h
    end

    subgraph Public
        libtmpltr.h
    end

    subgraph Library
        libtmpltr.c
        context.h
        parser_interface.c
        parser_interface.h
        parser.c
        parser.h
        tmpltr.c
        tmpltr.h
        match.c
        match.h
        hash.c
        hash.h
        io.c
        io.h
        string_intern.c
        string_intern.h
        mem.c
        mem.h
    end

    main.c --> main.h
    main.h --> libtmpltr.h
    main.h --> util.h
    util.c --> util.h

    libtmpltr.c --> libtmpltr.h
    libtmpltr.c --> context.h
    libtmpltr.c --> hash.h
    libtmpltr.c --> io.h
    libtmpltr.c --> match.h
    libtmpltr.c --> mem.h
    libtmpltr.c --> parser.h
    libtmpltr.c --> parser_interface.h
    libtmpltr.c --> tmpltr.h

    context.h --> libtmpltr.h
    context.h --> string_intern.h

    parser_interface.c --> parser_interface.h
    parser_interface.c --> parser.h
    parser_interface.h --> context.h
    parser.c --> parser.h
    parser.h --> context.h
    parser.h --> mem.h

    tmpltr.c --> tmpltr.h
    tmpltr.h --> context.h
    tmpltr.h --> hash.h
    tmpltr.h --> mem.h
    tmpltr.h --> string_intern.h

    match.c --> match.h
    match.h --> context.h
    match.h --> hash.h
    match.h --> mem.h

    hash.c --> hash.h
    hash.c --> mem.h
    hash.h --> context.h
    hash.h --> mem.h

    io.c --> io.h
    io.h --> context.h

    string_intern.c --> string_intern.h
    string_intern.c --> hash.h
    string_intern.c --> mem.h
    mem.c --> mem.h
```

### File Inventory

| File | Lines | Purpose | In the library |
|------|-------|---------|----------------|
| `src/libtmpltr.c` | 953 | Public functions of the library | YES |
| `src/tmpltr.c` | 596 | Field values, cluster templates | YES |
| `src/parser.c` | 1263 | State machine parser, field detection | YES |
| `src/parser_interface.c` | 67 | Selection of the parser | YES |
| `src/hash.c` | 528 | Hash table with memory pools, index with a random key | YES |
| `src/string_intern.c` | 349 | One copy of each string | YES |
| `src/match.c` | 98 | Template lists for `-m`, `-M`, `-l`, `-L` | YES |
| `src/io.c` | 234 | Line reader for files | YES |
| `src/mem.c` | 360 | Memory allocation functions | YES |
| `src/char_class.c` | 189 | Tables for fast character tests | YES |
| `src/win32.c` | 128 | File functions for Windows | YES, Windows only |
| `src/context.h` | 147 | Internal data of a library context | YES |
| `include/libtmpltr.h` | 186 | Public interface of the library | YES |
| `src/main.c` | 796 | Command line tool: arguments and output | NO, CLI only |
| `src/util.c` | 150 | Messages to the screen or syslog | NO, CLI only |
| `include/common.h` | 140 | Shared definitions, Config_t | The two |
| `gui/core/model.c` | 634 | Work of the GUI, without windows and threads | NO, GUI only |
| `gui/linux/main.c` | 1979 | GUI for Linux | NO, GUI only |
| `gui/macos/main.m` | 1937 | GUI for macOS | NO, GUI only |
| `gui/win32/main.c` | 1902 | GUI for Windows | NO, GUI only |
| `src/check_libtmpltr.c` | 619 | Tests of the library (`make check`) | NO, test only |
| `src/check_parser.c` | 251 | Tests of the parser (`make check`) | NO, test only |
| `gui/core/check_model.c` | 286 | Tests of `gui/core` (`make check`) | NO, test only |

### GUI

The three GUIs use only the public functions of the library. `gui/core` does the work
and has no windows, no threads, and no global variables. Each GUI adds its windows and
one worker thread. [GUI.md](GUI.md) tells how to build and use them.

```mermaid
sequenceDiagram
    participant W as Window thread
    participant T as Worker thread
    participant L as libtmpltr
    W->>T: startJob() gives a copy of the files, options, and ignore list
    T->>L: jobRun(), tmpltr_process_file() for each file
    L-->>T: progress callback, each 256 lines
    T-->>W: atomic numbers: lines and bytes
    W-->>T: atomic flag: stop
    T->>W: jobDone() gives the results back
    W->>W: jobApplyIgnore(), viewUpdate()
```

- The worker thread does not wait for the window. While it operates, only that thread uses the job.
- The list asks for the text of a row only when the row is on the screen. Thus 100,000 rows
  use a small quantity of memory in the toolkit.
- All log data and file names go through `safeText()` before the toolkit gets them. The Linux
  GUI does not use markup for this text.
- The autotools build makes the Linux GUI if `configure` finds libadwaita 1.5 or a
  subsequent version. On macOS, it makes `tmpltr.app` if `configure` finds AppKit. CMake makes
  the Windows GUI.

### Current Data Flow

```mermaid
flowchart TD
    A[Input file or stdin] --> B[tmpltr_process_file<br/>tmpltr_process_fd]
    B --> C[readLine<br/>finds LF, CR and CR LF<br/>lines of up to 16 MB]
    A2[Line from the application] --> C2[tmpltr_process_line<br/>normalizeLine]

    C --> D[processLine]
    C2 --> D
    D --> D1[parseLine<br/>state machine, reads each byte one time]
    D1 --> D2[Template, and the position of each field:<br/>%s %d %f %x %i %I %m %t %D %b %c]

    D2 --> E{Match mode?}
    E -->|Yes| F[templateMatches]
    F -->|On the list| F1[Match callback]

    E -->|No| G[getHashRecord<br/>SipHash index with a random key]
    G -->|On the ignore list| H[Line ignored]
    G -->|Known| I[Add 1 to the count]
    G -->|New, limit reached| H2[Line only counted]
    G -->|New| J[addUniqueHashRec<br/>stores metaData_t with the first line]

    I --> K{Clustering, and count<br/>not more than the depth?}
    J --> K2{Clustering?}
    K -->|Yes| L[trackFields, trackFieldValue<br/>inline, array or hash set]
    K2 -->|Yes| L

    M[tmpltr_foreach] --> N[traverseHash<br/>sequence of the FNV-1a buckets]
    N --> O{Clustering?}
    O -->|Yes| P[clusterTemplate<br/>puts in the values that do not change]
    O -->|No| Q[Template callback]
    P --> Q
    Q --> R[main.c: show_template<br/>stdout, and the file of -w]
```

`main.c` uses `tmpltr_foreach()` after the last file. The library does not
write results. It gives them to the callbacks of the application.

### Data Structures

```mermaid
classDiagram
    class tmpltr_s {
        +int debug
        +int greedy
        +int cluster
        +int cluster_depth
        +int match
        +uint64_t max_templates
        +uint64_t max_memory
        +hash_s* templates
        +hash_s* match_list
        +string_intern_t* intern
        +parser_t parser
        +uint64_t lines
        +uint64_t matches
        +uint64_t template_count
        +uint64_t template_memory
        +uint64_t dropped
        +char* line_buf
        +char* cluster_buf
        +char error[512]
        +callbacks log, match, progress
    }

    class parser_t {
        +char* template
        +int template_len
        +const char* line
        +int count
        +fieldRef_t* refs
        +char* field_buf
    }

    class fieldRef_t {
        +int start
        +int len
        +char type
    }

    class hash_s {
        +uint32_t size
        +uint32_t totalRecords
        +hashRec_s** buckets
        +hashIndex_s* index
        +size_t indexSize
        +uint64_t key[2]
        +hashRecPool_s* pools
    }

    class hashIndex_s {
        +uint64_t hash
        +hashRec_s* record
    }

    class hashRec_s {
        +char* keyString
        +int keyLen
        +uint32_t hashValue
        +void* data
        +hashRec_s* next
    }

    class metaData_t {
        +size_t count
        +Fields_s* head
        +uint8_t all_fields_stopped_tracking
        +uint8_t template_complete
        +char lBuf[]
    }

    class Fields_s {
        +uint32_t count
        +uint8_t storage_type
        +uint8_t is_variable
        +uint8_t tracking_enabled
        +union storage
        +Fields_s* next
    }

    class string_intern_t {
        +interned_string_t** hash_table
        +uint32_t hash_size
        +uint64_t key[2]
        +string_pool_t* pools
        +uint32_t total_strings
        +size_t total_memory
    }

    tmpltr_s "1" --> "2" hash_s : templates, match_list
    tmpltr_s "1" --> "1" string_intern_t : intern
    tmpltr_s "1" --> "1" parser_t : parser
    parser_t "1" --> "*" fieldRef_t : refs
    hash_s "1" --> "*" hashRec_s : buckets
    hash_s "1" --> "*" hashIndex_s : index
    hashIndex_s "1" --> "1" hashRec_s : record
    hashRec_s "1" --> "0..1" metaData_t : data
    metaData_t "1" --> "*" Fields_s : head (linked list)
    Fields_s "*" --> "*" string_intern_t : values
```

- `tmpltr_s` is the library context. Applications know it as `tmpltr_t`.
- The parser records only the position of each field. `getParsedFieldPtr()` makes the
  string when it is necessary.
- `hash_s` has two structures. The buckets use FNV-1a and give a constant output
  sequence. The index uses SipHash-1-3 with a random key and finds the records. Log
  data thus cannot make the lookup slow.
- A record without `metaData_t` is a template to ignore.
- `lBuf` has the size of the first line of the template, with a limit of
  `LINEBUF_SIZE`.

### Global State

The library has no global variables that change, unless it has `--enable-memdebug`. All data is in
the context, and each thread can use its own context.

| Variable | Location | Scope | Function |
|----------|----------|-------|----------|
| `config` | `src/main.c` | CLI only | Options of the program, also used in `util.c` |
| `reload` | `src/main.c` | CLI only | The SIGALRM handler sets it to show the progress |
| `head`, `tail`, `mem_lock` | `src/mem.c` | `--enable-memdebug` only | List of all allocations, with a mutex |

The library context replaced these global variables:

| Global variable before | Location in the context |
|--------------|--------------|
| `config->cluster`, `config->clusterDepth`, `config->greedy` | `cluster`, `cluster_depth`, `greedy` in `tmpltr_s` |
| `templateHash` | `templates` in `tmpltr_s` |
| `global_intern` | `intern` in `tmpltr_s` |
| `matchTemplates` | `match_list` in `tmpltr_s` |

### Tight Couplings

The library corrected the four couplings that this document showed before:

1. **Config_t:** the library does not use `config`. Functions get the context.
2. **File input:** `io.c` reads the files. `processLine()` gets one line and does not
   know its source.
3. **Output:** `tmpltr_foreach()` gives each template to a callback. `main.c` writes it.
4. **secure_fopen():** it is only in `main.c`, for the file of `-w`. The library opens
   its input with `openForRead()` in `io.c`. The two functions do not open a file through a symlink.

One coupling stays: `Config_t` is in `include/common.h`. The library files include this
header, but they do not use the structure.
