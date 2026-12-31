# MicroEmacs

This is Dave Conroy's venerable/ubiquitous December 1985 version of
microemacs/uemacs, with updates to let it compile and run on modern Linux,
Cygwin, MSYS2 and Windows consoles.  It is still a small, full-screen,
keyboard-driven editor with no external dependencies.

[简体中文](readme.zh-CN.md)

Run `me [file]` or `em [file]` to start the editor.

## Building

The makefile is in `src/`.  From the top of the repository:

```sh
make -C src
```

or:

```sh
cd src
make
```

The result is `src/me` on Linux and POSIX terminals, and usually
`src/me.exe` on native Windows builds.  GNU make and a C89 compiler (gcc by
default) are needed.  There are no curses or termcap dependencies.

The makefile and `ed.h` currently recognise Linux, Cygwin/MSYS2 and Windows.
Other systems need a port.

## Installing

To install `me`, `em` and the manual page:

```sh
sudo make -C src install
```

The default prefix is `/usr/local`, so the binaries go to
`/usr/local/bin/me` and `/usr/local/bin/em`, and the manual page to
`/usr/local/share/man/man1/em.1`.  Use `PREFIX=/usr` or another prefix to
install elsewhere.  An existing `em` in the target directory is removed and
replaced, even when it is a symbolic link.

`make -C src uninstall` removes the installed files.

For a per-user install without root, if `~/.local/bin` is in `PATH`:

```sh
mkdir -p ~/.local/bin
install -m 755 src/me ~/.local/bin/me
ln -sf me ~/.local/bin/em
```

The install target uses POSIX `install` and `ln`; on native Windows, copy
`me.exe` to a directory in `PATH` instead.

The command reference is installed as a manual page.  The current `src/em.1`
is written in Traditional Chinese:

```sh
man em
```

or `man me`.

## Screenshots

Running on Ubuntu 20.4 under WSL:
![WSL-Ubuntu20.4](images/WSL-Ubuntu20.4.png)

Running on Windows 10:
![Windows10](images/me-win10.png)

## UTF-8 support

Text is stored and saved as UTF-8.  Simplified Chinese, Traditional Chinese,
Japanese, Korean and other Unicode text can be opened, edited and displayed.
East Asian characters are treated as two screen columns, and cursor motion,
deletion, word motion, searching and the kill buffer operate on whole
characters instead of individual bytes.

Files are assumed to be UTF-8.  There is no encoding conversion, and a UTF-8
BOM is not stripped.  Malformed UTF-8 is treated as single Latin-1 bytes so
that the editor never gets stuck or walks off the end of a line.

File names and paths are kept in UTF-8 too, including long Chinese paths,
and the top file bar displays them directly.  On Windows, file names are
converted to wide characters before opening, so UTF-8 paths work with the
native console build.

## Automatic indentation

Source files get automatic indentation chosen from the file name.  Four
columns are used by default (`C-U 0 C-I` switches to real tabs; `C-U n C-I`
with `n` greater than 1 changes the tab width):

- C and the brace based languages (`.c`, `.h`, `.cc`, `.cpp`, `.java`,
  `.js`, `.jsx`, `.ts`, `.tsx`, `.go`, `.rs`, `.cs`, `.kt`, `.swift`,
  `.php`, `.css`, `.json`, `.r`, `.pl`, `.zig`, ...) use the uEmacs C
  rules: `Enter` and `C-J` copy the indentation of the current line; a
  line ending in `{`, an unclosed `(`/`[`, a continuation operator, or a
  type/control header ending in `)` indents one more level; a closing
  `}`, `)` or `]` is aligned with the line that opened it; a `{` typed on
  an auto-indented line moves back to the header's column; `else`, `case`
  and similar branches align with their block; and a `#` typed after
  indentation moves to column zero.
- Python (`.py`, `.pyw`, `.pyi`, ...) copies the current indentation and
  adds one level after a line ending in `:` or inside open brackets or a
  backslash continuation.  Closing brackets align with the line that
  opened them, and typing the colon of an `else`, `elif`, `except`,
  `finally` or `case` line moves that line one level back.
- HTML and XML (`.html`, `.htm`, `.xml`, `.svg`, `.vue`, `.svelte`, ...)
  indent inside an unclosed element, do not indent after void or
  self-closing elements, and align a `</...>` closing tag with its opening
  element.
- Shell scripts (`.sh`, `.bash`, `.zsh`, `.bashrc`, ...) indent after
  `then`, `do`, `else`, `{`, `(` and `case` patterns, return to the
  pattern level after `;;`, and align `fi`, `done`, `esac` and `}` with
  the matching block.
- Ruby (`.rb`, `.rake`, `Rakefile`, ...) and Lua (`.lua`) indent keyword
  blocks and move `end`/`until`/`else`-like lines back to their block
  level.
- YAML (`.yaml`, `.yml`) indents after keys ending in ``:`` and open flow
  collections.

Indentation is driven by the lexer/parser in `src/syntax.c`, which understands
line and block comments, quoted strings, Python triple-quoted strings, Lua
long comments and HTML comments, and matches brackets across lines.  Keywords
or brackets inside comments and strings do not trigger indentation, and
closing a multi-line bracket returns to the correct level.

Pasting uses bracketed paste when the terminal supports it, so pasted code
is inserted with its original indentation instead of triggering automatic
indentation on every newline.  The mode is recognised from the file name
alone.  Other files keep the plain newline behaviour; `C-J` still copies
indentation there.

## Top bar

The top screen row is a file bar of the form `----FILE:name------` filled to
the right edge with `-`.  A `*` before the name marks unsaved changes, and a
`!` marks a file that changed on disk.  There is no mode line at the bottom;
the bottom screen line is left for messages.

`C-C` prompts for a line number and jumps to that line.  Control-Z is not
bound to anything and is ignored while editing and at prompts, so it can
never suspend the editor.  Control-C is also ignored while a prompt is
active.

Press ESC (or C-G) at any prompt to cancel it; nothing is changed.

## Files changed on disk

Open files are checked about twice a second.  If another program changes a
file, the buffer is marked with `!` in the file bar.  When that buffer is
visible, the editor asks:

    File changed on disk. Load modified file? [y/n]?

Answering `y` replaces the buffer with the version on disk and discards
unsaved edits in that buffer.  Answering `n` or pressing C-G keeps the current
contents.  Nothing is reloaded automatically, and a buffer that is not visible
is asked about when it is next displayed.

## Windows

A native MinGW build uses the Windows console backend (`src/ntterm.c`).  It
reads and writes Unicode through the wide console API, so UTF-8 text
(including CJK), Unicode keyboard input and UTF-8 file names work.  Console
resizes are noticed, and files changed on disk by another program are
detected.  The normal `make` target builds `me.exe` under MinGW/MSYS2.

For a POSIX terminal environment, Cygwin/MSYS2 also work and use the ANSI
backend with all of the features above.

## Line numbers and scrolling

A line number gutter is shown on the left by default.  Its width follows the
number of lines in the buffer, and `C-X L` toggles it on and off.

Long lines wrap in the window instead of scrolling sideways.  English text
breaks at spaces where possible, and Chinese can break between characters.
UTF-8 sequences, wide characters and combining marks are never split.
Closing punctuation such as `，。、！？` stays off the start of a row, and
opening punctuation such as `（《「『` stays off the end.

`C-V` and `M-V` scroll by screen rows, two thirds of a window at a time.
When the cursor moves just past the top or bottom edge only one row is
scrolled; after a bigger jump its row is centered in the window.  Terminal
resizes are noticed and the screen is rebuilt.

## Searching

`C-S` searches forward and `C-R` searches backward; pressing `Enter` repeats
the last search.  Matching works on whole UTF-8 characters and ignores case.
At the end or start of the buffer the search wraps around and shows
`Search wrapped`.

## Keys

The command set is the original MicroEMACS one.  The notable additions and
changes are `C-X L` for the line number gutter, `C-C` for jumping to a line
number, and ignoring `C-Z`.  The full command list is in `man em` (or
`man me`).

## History

The original December 1985 Usenet posting is in `1985-original/`, and
`changes.txt` records the earlier changes made to compile the code on modern
systems.

## License

MicroEMACS was written by Dave G. Conroy in 1985.  See `LICENSE` for the
repository license; `src/` also contains its own `LICENSE`.
