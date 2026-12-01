# MicroEmacs

This is Dave Conroy's venerable/ubiquitous December 1985 version of microemacs/uemacs, with minimal updates to allow it to compile on Windows 7+, Linux, Cygwin and MSYS2.

To build, simply run make.  It should compile on Linux or Windows.

To install the built editor system wide as both `me` and `em`:

```sh
make
sudo make install
```

The default prefix is `/usr/local`, so the binaries go to
`/usr/local/bin/me` and `/usr/local/bin/em`.  Use
`sudo make install PREFIX=/usr` (or another prefix) to install elsewhere.
If an existing `em` is found in the target directory, it is removed and
replaced, even when it is a symbolic link.
The command reference is installed as a manual page; view it with:

```sh
man em
```

or `man me`.

For a per-user install without root, if `~/.local/bin` is in `PATH`:

```sh
install -m 755 me ~/.local/bin/me
ln -sf me ~/.local/bin/em
```

Compiles to a 30k .exe on 64-bit Windows; 39k executable on 64-bit Linux.

Running on Ubuntu20.4 under WSL:
![WSL-Ubuntu20.4](images/WSL-Ubuntu20.4.png)

Running on Windows10:
![Windows10](images/me-win10.png)

## UTF-8 support

Text is stored and saved as UTF-8.  Simplified Chinese, Traditional Chinese,
Japanese, Korean and other Unicode text can be opened, edited and displayed.
East Asian characters are treated as two screen columns, and cursor motion,
deletion, word motion, searching and the kill buffer operate on whole
characters instead of individual bytes.

## Automatic indentation

Source files get automatic indentation chosen from the file name.  Four
columns are used by default (`C-U 0 C-I` switches to real tabs):

- C and the brace based languages (`.c`, `.h`, `.cc`, `.cpp`, `.java`,
  `.js`, `.jsx`, `.ts`, `.tsx`, `.go`, `.rs`, `.cs`, `.kt`, `.swift`,
  `.php`, `.css`, `.json`, ...) use the uEmacs C rules: `Enter` and `C-J`
  copy the indentation of the current line; a line ending in `{`, or a
  type/control header ending in `)`, indents one more level; a closing
  `}` is aligned with the line that opened it; a `{` typed on an
  auto-indented line moves back to the header's column; and a `#` typed
  after indentation moves to column zero.
- Python (`.py`, `.pyw`, `.pyi`, ...) copies the current indentation and
  adds one level after a line ending in `:`.  Typing the colon of an
  `else`, `elif`, `except`, `finally` or `case` line moves that line one
  level back to the left.
- HTML and XML (`.html`, `.htm`, `.xml`, `.svg`, ...) indent inside an
  unclosed element, do not indent after void or self-closing elements,
  and align a `</...>` closing tag with its opening element.
- Shell scripts (`.sh`, `.bash`, `.zsh`, `.bashrc`, ...) indent after
  `then`, `do`, `else`, `{`, `(` and `case` patterns, return to the
  pattern level after `;;`, and align `fi`, `done`, `esac` and `}` with
  the matching block.

The mode is recognised from the file name alone.  Other files keep the
plain newline behaviour; `C-J` still copies indentation there.

## Top bar

The top screen row is a file bar of the form `----FILE:name------` filled to
the right edge with `-`.  A `*` before the name marks unsaved changes.
There is no mode line at the bottom; the bottom screen line is left for
messages.

Control-C and Control-Z are not bound to anything and are ignored at
prompts, so they can never start a sub-shell or suspend the editor.

Press ESC (or C-G) at any prompt to cancel it; nothing is changed.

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

`C-V` and `M-V` scroll by two thirds of a window.  When the cursor moves just
past the top or bottom edge only one line is scrolled, so the view does not
jump to the middle.  Long lines scroll horizontally to keep the cursor
visible.
