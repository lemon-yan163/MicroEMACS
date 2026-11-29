/*
 * Native Windows console backend.
 *
 * The screen is kept as one Unicode code point per column.  Text arrives
 * from the editor as UTF-8 bytes, is decoded here, and is written to the
 * console with the wide character API, so Chinese, Japanese, Korean and
 * other Unicode text display correctly.  Keyboard input is read with
 * ReadConsoleInputW and converted back to UTF-8 for the editor.
 */
#include "ed.h"

#if WIN32

#include <windows.h>
#include <conio.h>

int     t_resized = FALSE;              /* Console window changed size. */

extern nteeop();
extern nteeol();
extern ntmove(int y, int x);
extern ntputc(int ch);
extern ntflush();
extern ntopen();
extern ntclose();
extern int ntgetc();
extern ntbeep();

#define NTWIDE  (-1)                    /* Second half of a wide char.  */

static int LINES, COLS;                 /* number of screen lines/cols  */

static HANDLE con_out, old_con_out, con_in;
static DWORD save_con_out_mode, save_con_in_mode;
static CONSOLE_CURSOR_INFO orig_cursor_info;
static int text_attr = 7;
static int *screen;                     /* one code point per column    */
static unsigned char *flags;            /* row needs repainting         */
static int line, col;                   /* current cursor position      */
static WCHAR *wbuf;                     /* wide string for one row      */
static int wbufcap;
static int ntline, ntcol;               /* console size last seen       */

/* UTF-8 input for ntputc(). */
static unsigned char u8buf[4];
static int u8len, u8need;

/* UTF-8 output queue for ntgetc(). */
static unsigned char keybuf[8];
static int keylen, keypos;
static WCHAR high_surrogate;

#if !defined(ENABLE_EXTENDED_FLAGS)
    #define ENABLE_EXTENDED_FLAGS 0x0080
#endif

TERM    term    = {
        0,
        0,
        ntopen,
        ntclose,
        ntgetc,
        ntputc,
        ntflush,
        ntmove,
        nteeol,
        nteeop,
        &ntbeep,
};

/*
 * Ask the console how large it is now.
 */
int ntwinsize(int *rows, int *cols) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;

    if (con_out == NULL || con_out == INVALID_HANDLE_VALUE)
        return FALSE;
    if (!GetConsoleScreenBufferInfo(con_out, &csbi))
        return FALSE;
    *cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    *rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    return (*rows > 0 && *cols > 0) ? TRUE : FALSE;
}

/*
 * Resize the local screen image.  Called from vtsync() after the editor
 * has decided on the new dimensions.
 */
void ntsyncsize(int rows, int cols) {
    int i, n;

    if (rows < 1)
        rows = 1;
    if (cols < 1)
        cols = 1;
    LINES = rows;
    COLS = cols;
    ntline = rows;
    ntcol = cols;

    n = LINES * COLS;
    screen = (int *) realloc(screen, n * sizeof(int));
    flags  = (unsigned char *) realloc(flags, LINES);
    if (screen == NULL || flags == NULL)
        exit(1);
    for (i = 0; i < n; ++i)
        screen[i] = ' ';
    memset(flags, 1, LINES);

    if (wbufcap < COLS + 2) {
        wbuf = (WCHAR *) realloc(wbuf, (COLS + 2) * sizeof(WCHAR));
        if (wbuf == NULL)
            exit(1);
        wbufcap = COLS + 2;
    }

    term.t_nrow = LINES;
    term.t_ncol = COLS;
}

static void get_term_size0(void) {
    int rows, cols;

    if (ntwinsize(&rows, &cols))
        ntsyncsize(rows, cols);
    else
        ntsyncsize(term.t_nrow > 0 ? term.t_nrow : 24,
                   term.t_ncol > 0 ? term.t_ncol : 80);
}

nteeop() {
    int i, j;

    if (LINES <= 0 || COLS <= 0 || line < 0 || line >= LINES)
        return;
    for (i = line; i < LINES; ++i) {
        for (j = (i == line ? col : 0); j < COLS; ++j)
            screen[i * COLS + j] = ' ';
        flags[i] = 1;
    }
}

nteeol() {
    int j;

    if (line < 0 || line >= LINES || col < 0 || col >= COLS)
        return;
    for (j = col; j < COLS; ++j)
        screen[line * COLS + j] = ' ';
    flags[line] = 1;
}

ntmove(int y, int x) {
    line = y;
    col  = x;
}

clear() {
    line = 0;
    col  = 0;
    if (LINES > 0)
        nteeop();
}

/*
 * Put one code point in the screen image.  Wide characters occupy two
 * columns, and the second column is marked so that the flush code knows
 * to skip it.
 */
static void storecp(int cp) {
    int w;

    if (line < 0 || line >= LINES || col < 0)
        return;
    if (col >= COLS) {
        col = 0;
        ++line;
        if (line >= LINES)
            return;
    }
    if (cp < 0 || cp == 0x7F)
        cp = '?';
    if (cp < 0x20)
        cp = ' ';

    w = u8_width(cp);
    if (w <= 0)                         /* Combining mark: no column.   */
        return;
    if (w >= 2) {
        if (col + 1 >= COLS) {
            screen[line * COLS + col] = '?';
            ++col;
        } else {
            screen[line * COLS + col] = cp;
            screen[line * COLS + col + 1] = NTWIDE;
            col += 2;
        }
    } else {
        screen[line * COLS + col] = cp;
        ++col;
    }
    flags[line] = 1;
    if (col >= COLS) {
        col = 0;
        ++line;
    }
}

/*
 * Decode the UTF-8 stream produced by the editor and place characters in
 * the screen image.
 */
ntputc(int ch) {
    unsigned char b;
    int cp;
    int n;

    b = (unsigned char) ch;

    if (b < 0x80) {
        if (u8need != 0) {              /* Broken sequence.             */
            u8need = 0;
            u8len = 0;
            storecp(0xFFFD);
        }
        switch (b) {
        case '\t':
            n = 8 - (col & 7);
            while (n-- > 0)
                storecp(' ');
            break;
        case '\r':
            col = 0;
            break;
        case '\n':
            nteeol();
            col = 0;
            ++line;
            break;
        case '\b':
            if (col > 0)
                --col;
            else if (line > 0) {
                --line;
                col = COLS - 1;
            }
            break;
        default:
            storecp(b);
            break;
        }
        return;
    }

    if (u8need == 0) {
        if ((b & 0xE0) == 0xC0) u8need = 2;
        else if ((b & 0xF0) == 0xE0) u8need = 3;
        else if ((b & 0xF8) == 0xF0) u8need = 4;
        else {
            storecp(0xFFFD);
            return;
        }
        u8buf[0] = b;
        u8len = 1;
        return;
    }

    u8buf[u8len++] = b;
    if (u8len < u8need)
        return;

    if (u8_dec((char *) u8buf, u8len, &cp) != u8len) {
        storecp(0xFFFD);
    } else {
        storecp(cp);
    }
    u8need = 0;
    u8len = 0;
}

/*
 * Repaint the rows that changed.  Wide characters are written with the
 * Wide API, so the console itself handles their two column width.
 */
ntflush() {
    int i, j, k, n, cc, cp, w, rows, cols;
    COORD c;
    DWORD written;

    if (ntwinsize(&rows, &cols)
    &&  (rows != ntline || cols != ntcol)) {
        t_resized = TRUE;               /* Main loop will resync.       */
        return;
    }
    if (LINES <= 0 || COLS <= 0)
        return;

    for (i = 0; i < LINES; ++i) {
        if (!flags[i])
            continue;
        n = 0;
        cc = 0;
        for (j = 0; j < COLS && cc < COLS; ) {
            cp = screen[i * COLS + j];
            if (cp == NTWIDE) {
                ++j;
                continue;
            }
            if (cp < 0x20)
                cp = ' ';
            if (cp > 0xFFFF) {
                cp -= 0x10000;
                wbuf[n++] = (WCHAR) (0xD800 + (cp >> 10));
                wbuf[n++] = (WCHAR) (0xDC00 + (cp & 0x3FF));
                cc += 2;
                j += 2;
            } else {
                wbuf[n++] = (WCHAR) cp;
                w = u8_width(cp);
                if (w < 1)
                    w = 1;
                cc += w;
                j += w;
            }
        }
        while (cc < COLS) {
            wbuf[n++] = L' ';
            ++cc;
        }
        c.X = 0;
        c.Y = (SHORT) i;
        WriteConsoleOutputCharacterW(con_out, wbuf, (DWORD) n, c, &written);
        FillConsoleOutputAttribute(con_out, text_attr, (DWORD) COLS, c, &written);
        flags[i] = 0;
    }

    c.X = (SHORT) (col < 0 ? 0 : (col >= COLS ? COLS - 1 : col));
    c.Y = (SHORT) (line < 0 ? 0 : (line >= LINES ? LINES - 1 : line));
    SetConsoleCursorPosition(con_out, c);
}

BOOL WINAPI nthandler(DWORD ctrl_type) {
    switch (ctrl_type) {
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            break;
    }
    return TRUE;
}

ntopen() {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    CONSOLE_CURSOR_INFO ci;

    old_con_out = GetStdHandle(STD_OUTPUT_HANDLE);

    con_out = CreateConsoleScreenBuffer(GENERIC_READ|GENERIC_WRITE, 0, NULL,
                                        CONSOLE_TEXTMODE_BUFFER, NULL);
    if (con_out == INVALID_HANDLE_VALUE) {
        con_out = old_con_out;
    } else {
        SetConsoleActiveScreenBuffer(con_out);
    }

    GetConsoleScreenBufferInfo(con_out, &csbi);
    GetConsoleMode(con_out, &save_con_out_mode);
    SetConsoleMode(con_out, 0);
    text_attr = csbi.wAttributes;
    get_term_size0();
    clear();

    ci.dwSize = 25;
    ci.bVisible = TRUE;
    SetConsoleCursorInfo(con_out, &ci);
    GetConsoleCursorInfo(con_out, &orig_cursor_info);

    con_in = CreateFileA("CONIN$", GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, 0, NULL);
    GetConsoleMode(con_in, &save_con_in_mode);
    SetConsoleMode(con_in, ENABLE_WINDOW_INPUT | ENABLE_EXTENDED_FLAGS
                         | ENABLE_MOUSE_INPUT);
    SetConsoleCtrlHandler(nthandler, TRUE);
}

ntclose() {
    if (con_out != NULL && con_out != INVALID_HANDLE_VALUE
    &&  con_out != old_con_out) {
        SetConsoleMode(con_out, save_con_out_mode);
        SetConsoleActiveScreenBuffer(old_con_out);
        CloseHandle(con_out);
    }
    con_out = NULL;
    old_con_out = NULL;
    SetConsoleCtrlHandler(nthandler, FALSE);
}

/*
 * Read one key.  Unicode keys are converted to UTF-8 and queued; the
 * editor reads the bytes one at a time.  A timeout returns KEYTICK so the
 * main loop can look for files changed on disk.
 */
int ntgetc() {
    INPUT_RECORD rec;
    KEY_EVENT_RECORD *kp;
    DWORD n;
    WCHAR wc;
    int cp, i, r, c;
    int alt, ctrl;
    char tmp[8];

    if (t_resized)
        return -1;

    if (keypos < keylen)
        return keybuf[keypos++];

    for (;;) {
        if (ntwinsize(&r, &c) && (r != ntline || c != ntcol)) {
            t_resized = TRUE;
            return -1;
        }

        switch (WaitForSingleObject(con_in, 250)) {
        case WAIT_TIMEOUT:
            return KEYTICK;
        case WAIT_FAILED:
            return -1;
        }

        if (!ReadConsoleInputW(con_in, &rec, 1, &n))
            return -1;
        if (rec.EventType == WINDOW_BUFFER_SIZE_EVENT) {
            t_resized = TRUE;
            return -1;
        }
        if (rec.EventType != KEY_EVENT)
            continue;

        kp = &rec.Event.KeyEvent;
        if (!kp->bKeyDown)
            continue;

        alt = (kp->dwControlKeyState & (LEFT_ALT_PRESSED|RIGHT_ALT_PRESSED)) != 0;
        ctrl = (kp->dwControlKeyState & (LEFT_CTRL_PRESSED|RIGHT_CTRL_PRESSED)) != 0;

        wc = kp->uChar.UnicodeChar;

        switch (kp->wVirtualKeyCode) {
        case VK_UP:     return CTRL | 'P';
        case VK_DOWN:   return CTRL | 'N';
        case VK_LEFT:   return CTRL | 'B';
        case VK_RIGHT:  return CTRL | 'F';
        case VK_HOME:   return CTRL | 'A';
        case VK_END:    return CTRL | 'E';
        case VK_PRIOR:  return META | 'V';
        case VK_NEXT:   return CTRL | 'V';
        case VK_DELETE: return CTRL | 'D';
        }

        if (wc == 0) {
            if (ctrl && kp->wVirtualKeyCode >= 'A' && kp->wVirtualKeyCode <= 'Z')
                wc = (WCHAR) (kp->wVirtualKeyCode - 'A' + 1);
            else if (kp->wVirtualKeyCode >= 'A' && kp->wVirtualKeyCode <= 'Z')
                wc = (WCHAR) kp->wVirtualKeyCode;
            else
                continue;
        }

        if (wc >= 0xD800 && wc <= 0xDBFF) {
            high_surrogate = wc;
            continue;
        }
        if (wc >= 0xDC00 && wc <= 0xDFFF) {
            if (high_surrogate != 0) {
                cp = 0x10000 + (((int) high_surrogate - 0xD800) << 10)
                   + ((int) wc - 0xDC00);
                high_surrogate = 0;
            } else
                cp = 0xFFFD;
        } else {
            high_surrogate = 0;
            cp = wc;
        }

        if (alt && cp >= 0x20 && cp < 0x80) {
            keybuf[0] = (unsigned char) cp;
            keylen = 1;
            keypos = 0;
            return 0x1B;                /* ESC, then getctl reads the key */
        }

        if (cp < 0x80) {
            keybuf[0] = (unsigned char) cp;
            keylen = 1;
        } else {
            keylen = u8_enc(cp, tmp);
            for (i = 0; i < keylen; ++i)
                keybuf[i] = (unsigned char) tmp[i];
        }
        keypos = 1;
        return keybuf[0];
    }
}

ntbeep() {
    MessageBeep(0xffffffff);
}
#endif
