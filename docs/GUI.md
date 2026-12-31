# The GUI of tmpltr

`tmpltr-gui` is the GUI of tmpltr for Linux and for Windows 11. On macOS, the GUI is
the application `tmpltr.app`. They use the same library as the `tmpltr` command, and
they give the same templates.

## Build on Linux

You must have GTK 4 and a minimum of libadwaita 1.5, with their development files.
Use the command for your system:

```
sudo apt install libgtk-4-dev libadwaita-1-dev pkg-config
sudo dnf install gtk4-devel libadwaita-devel pkgconf
```

Then build tmpltr:

```
./bootstrap
./configure --enable-gui
make
make check
sudo make install
```

The result is `gui/tmpltr-gui`. You can start it from this directory before the
installation. The installation also adds tmpltr to the applications menu.

Without `--enable-gui`, `configure` includes the GUI only if it finds libadwaita.
Use `--disable-gui` to build only the command and the library.

You can also give the log files on the command line:

```
tmpltr-gui /var/log/syslog /var/log/auth.log
```

### Problems

- If `configure` shows `GUI (tmpltr-gui) : no`, the development files are not
  installed, or libadwaita is older than version 1.5. The libraries alone are not
  sufficient. After you install the packages, run `./configure` again.
- If you connect with SSH and there is no display, install the `xvfb` package. This
  command makes sure that the program starts:

```
timeout 10 xvfb-run -a ./gui/tmpltr-gui tests/data/basic.log
```

Exit code 124 is correct. It shows that the program operated until the time limit.

## Build on macOS

You must have macOS 11 or a newer version, and Xcode or its command line tools. You
must also have autoconf, automake, and libtool. GTK is not necessary. For example,
with Homebrew:

```
xcode-select --install
brew install autoconf automake libtool
```

Then build tmpltr:

```
./bootstrap
./configure
make
make check
sudo make install
```

The result is `gui/tmpltr.app`. To start it before the installation:

```
open gui/tmpltr.app
```

The installation copies it to `/Applications`. If you use `--prefix`, it goes to the
`Applications` directory below the prefix. To use a different directory, give
`APPSDIR` to `configure`:

```
./configure APPSDIR="$HOME/Applications"
```

`configure` includes the GUI if it finds AppKit. Use `--disable-gui` to build only the
command and the library.

You can open log files from the Finder with "Open With", or drop them on the Dock
icon. You can also use the command line:

```
open -a tmpltr /var/log/system.log
```

If the program is open, this command uses its window. To start one more program with
its own window, run the file in the application:

```
/Applications/tmpltr.app/Contents/MacOS/tmpltr-gui system.log &
```

The signature of the program is only for your computer. Thus macOS can refuse to
start the program on a different computer. The default build is also only for the
processor of your computer. To give the program to other persons, you must sign it
with a Developer ID from Apple.

### Problems on macOS

- If `configure` shows `GUI (tmpltr-gui) : no`, it did not find AppKit. Run
  `xcode-select --install`, and then run `./configure` again.
- If `./bootstrap` does not find `autoreconf`, install autoconf, automake, and
  libtool.
- If the program cannot read a log file, examine the permissions of the file. Only
  an administrator can read some of the files in `/var/log`.

## Build on Windows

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

On macOS, push Command, not Ctrl, for all the keys in this document.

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
| Start the work again | Push F5, or Command+R on macOS |
| Close the program on Linux and macOS | Push Ctrl+Q |
| Change the settings on macOS | Push Command+, |
| See the field types | Push F1 |

You can save the list as text, as templates, or as CSV. The program saves only
the templates that the list shows. On Linux and macOS, Ctrl+E saves text, and the
menu has the other types. If the file name ends in `.csv`, the file is always
CSV.

The status bar shows a message if a limit removed lines from the result.

## Limits

- "Matching lines" keeps the first 100,000 lines or 256 MB. The tab shows the
  full number.
- The list shows the first part of a long text. Select the template to see more
  of it below the list.
- The program does not open a file through a symlink.
- The program does not keep the settings after you close it.
- On Windows, the program does not have a dark mode. On Linux and macOS, it uses the
  mode of the desktop.
- On Linux and macOS, the program opens only regular files, not pipes or devices.
- On macOS, the program does not open an alias from the Finder. Select the original
  file.
- On macOS, the program has only one window. If you open files from the Finder during the
  work, the program opens them after the work.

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
| `gui/linux` | The windows and the worker thread for Linux, with GTK 4 and libadwaita |
| `gui/macos` | The windows and the worker thread for macOS, with AppKit |

The three programs use the same `gui/core`. Each program has only its own windows and
its own worker thread. The test program `check_model` does the tests of `gui/core`.
