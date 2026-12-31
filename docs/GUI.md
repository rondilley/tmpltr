# tmpltr for Windows

`tmpltr-gui.exe` is the GUI of tmpltr for Windows 11. It uses the same
library as the `tmpltr` command, and it gives the same templates.

## Build

You must have Visual Studio with the C++ tools. Open "x64 Native Tools Command
Prompt for VS", go to the project directory, and type these commands:

```
cmake -G Ninja -B build
cmake --build build
ctest --test-dir build
```

The result is `build\tmpltr-gui.exe`. This is one file, and an installation is not
necessary. You can also build it with MinGW-w64.

The program has no digital signature. Thus Windows SmartScreen can show a
warning on a different computer.

## Find new templates

1. Select "Open logs", or drop log files on the window.
2. Examine the list. The templates with the smallest number of lines are at the
   top.
3. Select the templates that you know, and push Delete. The program adds them
   to the ignore list.
4. Push Ctrl+S to save the ignore list.

The next time, load the ignore list before you open the logs. Then the program
shows only the templates that are new. The `-t` option of the `tmpltr` command
can use the same file.

## Functions

| Task | Procedure |
|---|---|
| See the lines of a template | Select the template and push Enter |
| Find text | Push Ctrl+F and type the text |
| Change the sequence | Click the top of a column |
| Show the fields that do not change | Select "Cluster" |
| Ignore quotes | Select "Greedy" |
| Undo an ignore step | Push Ctrl+Z in the list |
| Stop the work | Push Esc |
| Save the list | Push Ctrl+E |
| See the field types | Push F1 |

You can save the list as text, as templates, or as CSV. The program saves only
the templates that the list shows. The status bar shows a message if a limit
removed lines from the result.

## Limits

- "Matching lines" keeps the first 100,000 lines or 256 MB. The tab shows the
  full number.
- The list shows the first part of a long text. Select the template to see more
  of it below the list.
- The program does not open a file through a symlink.
- The program does not keep the settings after you close it.
- The program does not have a dark mode.

## Log data that is not safe

Log data can contain text from an attacker. The program shows control
characters, and characters that change the direction of text, as `\xNN`. In a
CSV file, the program puts an apostrophe before text that a spreadsheet could
use as a formula.

## Structure of the source

| Directory | Contents |
|---|---|
| `gui/core` | Jobs, filter, sequence, ignore list, and export. This code has no windows and no threads. |
| `gui/win32` | The windows and the worker thread for Windows |

The programs for Linux and macOS will use `gui/core` without changes. Each one
must have only its own windows and its own worker thread. The test program
`check_model` does the tests of `gui/core`.
