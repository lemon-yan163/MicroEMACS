#include <stdlib.h>
#include <string.h>

/*
 * This file is the general header file for all parts of the MicroEMACS
 * display editor. It contains definitions used by everyone, and it contains
 * the stuff you have to edit to create a version of the editor for a specific
 * operating system and terminal.
 */

#define AMIGA   0                       /* AmigaDOS, Lattice            */
#define ST520   0                       /* ST520, TOS                   */
#define MWC86   0
#define VMS     0                       /* VAX/VMS                      */
#define CPM     0                       /* CP/M-86                      */

#define VT52    0                       /* VT52 terminal (Zenith).      */
#define VT100   0                       /* Handle VT100 style keypad.   */
#define LK201   0                       /* Handle LK201 style keypad.   */
#define RAINBOW 0                       /* Use Rainbow fast video.      */
#define TERMCAP 0                       /* Use TERMCAP                  */

#if defined(__CYGWIN__) || defined(__MSYS__) || defined(__linux__)
    #define ANSI    1
    #define V7      1
    #define MSDOS   0
    #define WIN32   0
#elif defined(_WIN32) || defined(_WIN64)
    #define MSDOS   1
    #define ANSI    0
    #define V7      0
    #define WIN32   1
#else
    error "unknown system"
#endif
#define CVMVAS  1                       /* C-V, M-V arg. in screens.    */

#define NFILEN  1024                    /* # of bytes, file name        */
#define NBUFN   64                      /* # of bytes, buffer name      */
#define NLINE   256                     /* # of bytes, line             */
#define NKBDM   256                     /* # of strokes, keyboard macro */
#define NPAT    256                     /* # of bytes, pattern          */
#define HUGE    1000                    /* Huge number                  */

#define AGRAVE  0x60                    /* M- prefix,   Grave (LK201)   */
#define METACH  0x1B                    /* M- prefix,   Control-[, ESC  */
#define CTMECH  0x1C                    /* C-M- prefix, Control-\       */
#define EXITCH  0x1D                    /* Exit level,  Control-]       */
#define CTRLCH  0x1E                    /* C- prefix,   Control-^       */
#define HELPCH  0x1F                    /* Help key,    Control-_       */

#define CTRL    0x0100                  /* Control flag, or'ed in       */
#define META    0x0200                  /* Meta flag, or'ed in          */
#define CTLX    0x0400                  /* ^X flag, or'ed in            */
#define UNICODE 0x2000000               /* Unicode code point, or'ed in */
#define KEYTICK 0x08000000              /* Timer tick, not a key        */
#define KEYPASTE_START 0x10000000       /* Start of a bracketed paste   */
#define KEYPASTE_END   0x20000000       /* End of a bracketed paste     */
#define WATCHTICK 500                   /* Milliseconds between checks  */

#if     V7
#include <sys/stat.h>
#include <time.h>
#endif

#define FALSE   0                       /* False, no, bad, etc.         */
#define TRUE    1                       /* True, yes, good, etc.        */
#define ABORT   2                       /* Death, ^G, abort, etc.       */

#define FIOSUC  0                       /* File I/O, success.           */
#define FIOFNF  1                       /* File I/O, file not found.    */
#define FIOEOF  2                       /* File I/O, end of file.       */
#define FIOERR  3                       /* File I/O, error.             */

#define CFCPCN  0x0001                  /* Last command was C-P, C-N    */
#define CFKILL  0x0002                  /* Last command was a kill      */

/*
 * There is a window structure allocated for every active display window. The
 * windows are kept in a big list, in top to bottom screen order, with the
 * listhead at "wheadp". Each window contains its own values of dot and mark.
 * The flag field contains some bits that are set by commands to guide
 * redisplay; although this is a bit of a compromise in terms of decoupling,
 * the full blown redisplay is just too expensive to run for every input
 * character.
 */
typedef struct  WINDOW {
        struct  WINDOW *w_wndp;         /* Next window                  */
        struct  BUFFER *w_bufp;         /* Buffer displayed in window   */
        struct  LINE *w_linep;          /* Top line in the window       */
        struct  LINE *w_dotp;           /* Line containing "."          */
        int     w_doto;                 /* Byte offset for "."          */
        struct  LINE *w_markp;          /* Line containing "mark"       */
        int     w_marko;                /* Byte offset for "mark"       */
        int     w_toprow;               /* Origin 0 top row of window   */
        int     w_ntrows;               /* # of rows of text in window  */
        int     w_topo;                 /* Byte offset of top visual row */
        int     w_force;                /* If NZ, forcing row.          */
        int     w_flag;                 /* Flags.                       */
}       WINDOW;

#define WFFORCE 0x01                    /* Window needs forced reframe  */
#define WFMOVE  0x02                    /* Movement from line to line   */
#define WFEDIT  0x04                    /* Editing within a line        */
#define WFHARD  0x08                    /* Better to a full display     */
#define WFMODE  0x10                    /* Update mode line.            */
#define WFTITLE 0x20                    /* Update the file bar.         */

/*
 * Text is kept in buffers. A buffer header, described below, exists for every
 * buffer in the system. The buffers are kept in a big list, so that commands
 * that search for a buffer by name can find the buffer header. There is a
 * safe store for the dot and mark in the header, but this is only valid if
 * the buffer is not being displayed (that is, if "b_nwnd" is 0). The text for
 * the buffer is kept in a circularly linked list of lines, with a pointer to
 * the header line in "b_linep".
 */
typedef struct  BUFFER {
        struct  BUFFER *b_bufp;         /* Link to next BUFFER          */
        struct  LINE *b_dotp;           /* Link to "." LINE structure   */
        int     b_doto;                 /* Offset of "." in above LINE  */
        struct  LINE *b_markp;          /* The same as the above two,   */
        int     b_marko;                /* but for the "mark"           */
        struct  LINE *b_linep;          /* Link to the header LINE      */
        char    b_nwnd;                 /* Count of windows on buffer   */
        char    b_flag;                 /* Flags                        */
        char    b_imode;                /* Automatic indentation mode   */
        int     b_nlines;               /* Cached line count, -1 unknown */
        char    b_fname[NFILEN];        /* File name                    */
        char    b_bname[NBUFN];         /* Buffer name                  */
#if     V7 || WIN32
        time_t  b_mtime;                /* File time at last read/write */
        time_t  b_ctime;                /* File status change time      */
        long    b_size;                 /* File size at last read/write */
        long    b_ino;                  /* File inode at last read/write*/
        long    b_mtim;                 /* Nanoseconds of file mtime    */
        long    b_ctim;                 /* Nanoseconds of file ctime    */
#endif
}       BUFFER;

#define BFTEMP  0x01                    /* Internal temporary buffer    */
#define BFCHG   0x02                    /* Changed since last write     */
#define BFEXTCHG 0x08                   /* Changed outside the editor    */

/*
 * Automatic indentation modes.  The mode is chosen from the file name and
 * kept in BUFFER.b_imode.  IM_C covers C and the many languages with the
 * same brace based layout.
 */
#define IM_NONE 0                       /* Plain newline behaviour      */
#define IM_C    1                       /* C, C++, Java, JS, Go, Rust   */
#define IM_PYTHON 2                     /* Python style colon blocks    */
#define IM_MARKUP 3                     /* HTML and XML elements        */
#define IM_SHELL 4                      /* Bourne style shell scripts   */
#define IM_RUBY 5                       /* Ruby keyword/end blocks      */
#define IM_LUA  6                       /* Lua keyword/end blocks       */
#define IM_YAML 7                       /* YAML key/list indentation    */

/*
 * The starting position of a region, and the size of the region in
 * characters, is kept in a region structure.  Used by the region commands.
 */
typedef struct  {
        struct  LINE *r_linep;          /* Origin LINE address.         */
        int     r_offset;               /* Origin LINE offset.          */
        int     r_size;                 /* Length in characters.        */
}       REGION;

/*
 * All text is kept in circularly linked lists of "LINE" structures. These
 * begin at the header line (which is the blank line beyond the end of the
 * buffer). This line is pointed to by the "BUFFER". Each line contains a the
 * number of bytes in the line (the "used" size), the size of the text array,
 * and the text. The end of line is not stored as a byte; it's implied. Future
 * additions will include update hints, and a list of marks into the line.
 */
typedef struct  LINE {
        struct  LINE *l_fp;             /* Link to the next line        */
        struct  LINE *l_bp;             /* Link to the previous line    */
        int     l_size;                 /* Allocated size               */
        int     l_used;                 /* Used size                    */
        char    l_text[1];              /* A bunch of characters.       */
}       LINE;

#define lforw(lp)       ((lp)->l_fp)
#define lback(lp)       ((lp)->l_bp)
#define lgetc(lp, n)    ((lp)->l_text[(n)]&0xFF)
#define lputc(lp, n, c) ((lp)->l_text[(n)]=(c))
#define llength(lp)     ((lp)->l_used)

/*
 * UTF-8 support.  Buffer offsets stay byte offsets; these helpers decode
 * a full character, step between character boundaries and compute display
 * widths.
 */
extern  int     u8_seqlen();
extern  int     u8_dec();
extern  int     u8_enc();
extern  int     u8_next();
extern  int     u8_prev();
extern  int     u8_width();
extern  int     u8_iswide();
extern  int     u8_iszero();
extern  int     u8_isword();
extern  int     u8_coladv();
extern  int     u8_compose();
extern  int     u8_fold();
extern  int     u8read();
extern  int     lbytes();               /* Bytes spanned by n characters */

/*
 * The editor communicates with the display using a high level interface. A
 * "TERM" structure holds useful variables, and indirect pointers to routines
 * that do useful operations. The low level get and put routines are here too.
 * This lets a terminal, in addition to having non standard commands, have
 * funny get and put character code too. The calls might get changed to
 * "termp->t_field" style in the future, to make it possible to run more than
 * one terminal type.
 */
typedef struct  {
        short   t_nrow;                 /* Number of rows.              */
        short   t_ncol;                 /* Number of columns.           */
        int     (*t_open)();            /* Open terminal at the start.  */
        int     (*t_close)();           /* Close terminal at end.       */
        int     (*t_getchar)();         /* Get character from keyboard. */
        int     (*t_putchar)();         /* Put character to display.    */
        int     (*t_flush)();           /* Flush output buffers.        */
        int     (*t_move)();            /* Move the cursor, origin 0.   */
        int     (*t_eeol)();            /* Erase to end of line.        */
        int     (*t_eeop)();            /* Erase to end of page.        */
        int     (*t_beep)();            /* Beep.                        */
}       TERM;

extern  int     fillcol;                /* Fill column                  */
extern  int     currow;                 /* Cursor row                   */
extern  int     curcol;                 /* Cursor column                */
extern  int     thisflag;               /* Flags, this command          */
extern  int     lastflag;               /* Flags, last command          */
extern  int     curgoal;                /* Goal for C-P, C-N            */
extern  int     mpresf;                 /* Stuff in message line        */
extern  int     sgarbf;                 /* State of screen unknown      */
extern  int     ml_prompt;              /* Reading a prompt: ESC aborts  */
extern  int     tabsize;                /* Tab stop width, 0 = real tabs */
extern  int     t_resized;              /* Window size changed          */

#define TABW    (tabsize > 0 ? tabsize : 8)
#define TABMASK (TABW - 1)
extern  WINDOW  *curwp;                 /* Current window               */
extern  BUFFER  *curbp;                 /* Current buffer               */
extern  WINDOW  *wheadp;                /* Head of list of windows      */
extern  BUFFER  *bheadp;                /* Head of list of buffers      */
extern  BUFFER  *blistp;                /* Buffer for C-X C-B           */
extern  int     kbdm[];                 /* Holds keyboard macro data    */
extern  int     *kbdmip;                /* Input pointer for above      */
extern  int     *kbdmop;                /* Output pointer for above     */
extern  char    pat[];                  /* Search pattern               */
extern  TERM    term;                   /*(Terminal information.        */

extern  BUFFER  *bfind();               /* Lookup a buffer by name      */
extern  WINDOW  *wpopup();              /* Pop up window creation       */
extern  LINE    *lalloc();              /* Allocate a line              */
extern  int     bclear();               /* Empty a buffer               */
extern  int     mlyesno();              /* Ask a yes or no question     */
extern  int     readin_buffer();        /* Read a file into a buffer    */
extern  int     vtsync();               /* Rebuild a resized screen     */
extern  int     page_window();          /* Scroll window by screen rows */

/*
 * Watch files that are open in buffers for changes made outside the editor.
 * The main loop calls "watch_changed" on a timer; nothing is ever reloaded
 * without the user saying so.
 */
extern  int     watch_changed();        /* Check open files for changes */
extern  int     watch_stat();           /* Remember a file's signature  */
extern  int     watch_forget();         /* Forget a file's signature    */

/*
 * Automatic indentation, adapted from the uEmacs C implementation.
 */
extern  int     indent_mode_name();     /* Indent mode for a file name  */
extern  int     autoindent();           /* Newline with indentation     */
extern  int     autoinsert();           /* Insert with mode rules       */
extern  int     paste_insert();         /* Insert pasted text verbatim  */

void mlwrite(char *fmt, ...);
