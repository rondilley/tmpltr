# libtmpltr

libtmpltr is a C library that contains the functions of tmpltr. The `tmpltr`
command uses only the public functions of this library. For Python, use the
module in the `python` directory.

## Build and install

You must have autoconf, automake, and libtool.

```
./bootstrap
./configure
make
make check
make install
```

The install step copies these files:

- The shared library and the static library
- The header file `libtmpltr.h`
- The file `libtmpltr.pc` for pkg-config
- The `tmpltr` command
- The `tmpltr-gui` program, if `configure` found GTK 4 and libadwaita. On
  macOS, this is `tmpltr.app`. See [GUI.md](GUI.md).

On Linux, run `ldconfig` after you install the library.

On Windows, use CMake. See [GUI.md](GUI.md). This makes only a static library,
`tmpltr.lib` or `libtmpltr.a`. There is no DLL, thus you cannot use the Python
module with it. A program that uses the library must also use the Windows library `bcrypt`.
All paths must be UTF-8.

The `tmpltr` command contains a copy of the library. Thus you can copy the
command to a different computer without the shared library.

The default build uses `-march=native`. A library from this build is
possibly not compatible with a computer that has an older processor.

## Use the library in C

```c
#include <stdio.h>
#include <libtmpltr.h>

static int show(const tmpltr_template_t *record, void *user)
{
  printf("%lu %s\n", (unsigned long)record->count, record->clustered);
  return 0;
}

int main(void)
{
  tmpltr_t *ctx = tmpltr_new();

  tmpltr_set_cluster(ctx, 1);
  if (tmpltr_process_file(ctx, "system.log") != TMPLTR_OK)
    fprintf(stderr, "%s\n", tmpltr_last_error(ctx));
  tmpltr_foreach(ctx, show, NULL);
  tmpltr_free(ctx);
  return 0;
}
```

```
cc example.c $(pkg-config --cflags --libs libtmpltr)
```

The comments in `libtmpltr.h` give the full description of each function.

| Task | Functions |
|---|---|
| Set options | `tmpltr_set_cluster`, `tmpltr_set_cluster_depth`, `tmpltr_set_greedy` |
| Ignore known templates | `tmpltr_ignore_template`, `tmpltr_ignore_template_file` |
| Find lines | `tmpltr_match_template`, `tmpltr_match_line`, `tmpltr_set_match_callback` |
| Process data | `tmpltr_process_line`, `tmpltr_process_file`, `tmpltr_process_fd` |
| Get results | `tmpltr_foreach`, `tmpltr_foreach_ignored`, `tmpltr_line_count`, `tmpltr_template_count` |
| Parse one line | `tmpltr_parse_line`, `tmpltr_parsed_template`, `tmpltr_parsed_field` |

## Rules

- Set the options before you process the first line.
- Do not use one context in two threads at the same time. Each thread can have
  its own context.
- Do not change a context from its own callback.
- Copy a string if you must keep it. All strings from the library stay the
  property of the library.
- The library does not open a file through a symlink.
- The library does not have the path checks of the `tmpltr` command. The command
  refuses files in `/etc`, `/proc`, `/sys`, `/dev`, and `/root`. A program that
  gets a path from a person who is not trusted must do its own checks.

## Use the library in Python

Python 3.8 or a newer version is necessary. Install the library first.

```
pip install ./python
```

```python
import tmpltr

with tmpltr.Templater(cluster=True) as t:
    t.process_file("system.log")
    for record in t.templates():
        print(record.count, record.clustered)
```

To find lines, give a function for the lines that match:

```python
with tmpltr.Templater(on_match=print) as t:
    t.match_line("Failed login from 10.0.0.1")
    t.process_file("system.log")
```

If Python cannot find the library, set `TMPLTR_LIBRARY` to the full path of the
library file.

To run the Python tests from the build directory on Linux:

```
cd python
TMPLTR_LIBRARY=../src/.libs/libtmpltr.so python3 -m unittest
```

On macOS, the name of the library file is different:

```
cd python
TMPLTR_LIBRARY=../src/.libs/libtmpltr.dylib python3 -m unittest
```

## Use the library in a GUI

Process a file in a worker thread, because the call stops only at the end of
the file. The function `tmpltr_set_progress_callback` gives the number of lines
and bytes at a regular interval. The callback runs in the worker thread. Return
a value that is not zero to stop the work.

The directory `gui/core` contains an example. See [GUI.md](GUI.md).

## Release a new version

1. Change the release number in `m4/version.m4` and in `python/pyproject.toml`.
2. If the library interface changed, change `-version-info` in
   `src/Makefile.am`. The libtool manual gives the rules.
