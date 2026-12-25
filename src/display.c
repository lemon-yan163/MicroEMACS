/*
 * The functions in this file handle redisplay. There are two halves, the
 * ones that update the virtual display screen, and the ones that make the
 * physical display screen the same as the virtual display screen. These
 * functions use hints that are left in the windows by the commands.
 *
 * REVISION HISTORY:
 *
 * ?    Steve Wilhite, 1-Dec-85
 *      - massive cleanup on code.
 */

#include        <stdio.h>
#include        <stdarg.h>
#include        "ed.h"

#if     V7
#include        <sys/ioctl.h>
#undef  CTRL                            /* <sys/ioctl.h> has its own    */
#endif

#if     WIN32
extern  int     ntwinsize();
extern  void    ntsyncsize();
#endif

#define WFDEBUG 0                       /* Window flag debug. */

typedef struct  VIDEO {
        short   v_flag;                 /* Flags */
        int     v_text[1];              /* Screen data, one code point per cell */
}       VIDEO;

#define VFCHG   0x0001                  /* Changed. */
#define VWIDE   (-1)                    /* Second cell of a wide char. */

int     sgarbf  = TRUE;                 /* TRUE if screen is garbage */
int     mpresf  = FALSE;                /* TRUE if message in last line */
int     vtrow   = 0;                    /* Row location of SW cursor */
int     vtcol   = 0;                    /* Column location of SW cursor */
int     ttrow   = HUGE;                 /* Row location of HW cursor */
int     ttcol   = HUGE;                 /* Column location of HW cursor */

int     line_numbers = TRUE;            /* Show the line number gutter */
int     left_column = 0;                /* First text column shown      */
int     scroll_lines = 1;               /* Lines to scroll at the edge  */
int     ml_prompt = FALSE;               /* True while mlreply is reading */

VIDEO   **vscreen;                      /* Virtual screen. */
VIDEO   **pscreen;                      /* Physical screen. */

static int vtrows();                    /* New terminal size. */
static int vtcols();
static void layout();
static void validate_top();

/*
 * Initialize the data structures used by the display code. The edge vectors
 * used to access the screens are set up. The operating system's terminal I/O
 * channel is set up. All the other things get initialized at compile time.
 * The original window has "WFCHG" set, so that it will get completely
 * redrawn on the first call to "update".
 *
 * "term" knows how many rows the terminal has.  Here it is reduced by one:
 * every other part of the editor works with the rows that belong to the
 * editor, the top file bar and the bottom message line included, and the
 * last physical row is left entirely alone so that the prompt that started
 * the editor is still visible there.
 */
vtinit()
{
    register int i;
    register VIDEO *vp;

    (*term.t_open)();
    vscreen = (VIDEO **) malloc(term.t_nrow*sizeof(VIDEO *));

    if (vscreen == NULL)
        exit(1);

    pscreen = (VIDEO **) malloc(term.t_nrow*sizeof(VIDEO *));

    if (pscreen == NULL)
        exit(1);

    for (i = 0; i < term.t_nrow; ++i)
        {
        vp = (VIDEO *) malloc(sizeof(VIDEO)+term.t_ncol*sizeof(int));

        if (vp == NULL)
            exit(1);

        vscreen[i] = vp;
        vp = (VIDEO *) malloc(sizeof(VIDEO)+term.t_ncol*sizeof(int));

        if (vp == NULL)
            exit(1);

        pscreen[i] = vp;
        }

    /*
     * An empty text area means "blank".  Left at zero, a garbage-screen
     * repaint would write NUL bytes for the columns that hold no text.
     */
    for (i = 0; i < term.t_nrow; ++i)
        {
        register int j;

        for (j = 0; j < term.t_ncol; ++j)
            {
            vscreen[i]->v_text[j] = ' ';
            pscreen[i]->v_text[j] = ' ';
            }
        }
}

/*
 * Clean up the virtual terminal system, in anticipation for a return to the
 * operating system. Move down to the last line and clear it out (the next
 * system prompt will be written in the line). Shut down the channel to the
 * terminal.
 */
vttidy()
{
    (*term.t_close)();
}

/*
 * The terminal window has been resized. Ask the terminal for its new size,
 * rebuild the virtual and physical screens to match, and reframe every
 * window. The whole screen is repainted on the next "update".
 */
vtsync()
{
    register int    i;
    register int    j;
    register int    nrow;
    register int    ncol;
    register VIDEO *vp;
    register VIDEO **vv;

    nrow = vtrows();
    ncol = vtcols();
    if (nrow == term.t_nrow && ncol == term.t_ncol)
        return (TRUE);                  /* Nothing changed.      */

    if (nrow > term.t_nrow)
        {
        vv = (VIDEO **) realloc(vscreen, nrow*sizeof(VIDEO *));
        if (vv == NULL)
            return (FALSE);
        vscreen = vv;
        vv = (VIDEO **) realloc(pscreen, nrow*sizeof(VIDEO *));
        if (vv == NULL)
            return (FALSE);
        pscreen = vv;

        for (i = term.t_nrow; i < nrow; ++i)
            {
            vscreen[i] = NULL;
            pscreen[i] = NULL;
            }
        }

    for (i = 0; i < nrow; ++i)
        {
        if (ncol != term.t_ncol || vscreen[i] == NULL)
            {
            vp = (VIDEO *) realloc(vscreen[i],
                    sizeof(VIDEO)+ncol*sizeof(int));
            if (vp == NULL)
                return (FALSE);
            vscreen[i] = vp;
            vp = (VIDEO *) realloc(pscreen[i],
                    sizeof(VIDEO)+ncol*sizeof(int));
            if (vp == NULL)
                return (FALSE);
            pscreen[i] = vp;
            }

        vscreen[i]->v_flag = VFCHG;
        for (j = 0; j < ncol; ++j)
            {
            vscreen[i]->v_text[j] = ' ';
            pscreen[i]->v_text[j] = ' ';
            }
        }

    for (; i < term.t_nrow; ++i)
        {
        free((char *) vscreen[i]);
        free((char *) pscreen[i]);
        vscreen[i] = NULL;
        pscreen[i] = NULL;
        }

    term.t_nrow = nrow;
    term.t_ncol = ncol;
#if     WIN32
    ntsyncsize(nrow, ncol);
#endif

    layout();

    left_column = 0;
    ttrow = HUGE;                       /* The cursor is lost.    */
    ttcol = HUGE;
    sgarbf = TRUE;
    return (TRUE);
}

/*
 * Set the virtual cursor to the specified row and column on the virtual
 * screen. There is no checking for nonsense values; this might be a good
 * idea during the early stages.
 */
vtmove(row, col)
{
    vtrow = row;
    vtcol = col;
}

/*
 * Is this virtual row part of the text area?  The top row holds the file
 * bar and the bottom row is only used for messages and prompts, so they
 * are never drawn as part of the text.
 */
static vtkeep(row)
int row;
{
    return (row > 0 && row < term.t_nrow - 1);
}

/*
 * Mark a line that is too long for the screen by putting a "$" in the last
 * column.  If the last column holds the tail of a double width character,
 * blank the character instead of leaving half of it on screen.
 */
static vtmark()
{
    register VIDEO *vp;

    if (term.t_ncol <= 0)
        return;
    vp = vscreen[vtrow];
    if (term.t_ncol >= 2 && vp->v_text[term.t_ncol-2] != VWIDE
    &&  u8_width(vp->v_text[term.t_ncol-2]) >= 2)
        vp->v_text[term.t_ncol-2] = ' ';
    vp->v_text[term.t_ncol-1] = '$';
}

vtputc(c)
    int c;
{
    register VIDEO      *vp;
    register int        w;

    if (vtrow < 0 || vtrow >= term.t_nrow)
        return;
    if (term.t_nrow > 1 && vtrow == term.t_nrow - 1)
        {
        vtcol = term.t_ncol;
        return;
        }

    vp = vscreen[vtrow];

    if (vtcol >= term.t_ncol)
        vtmark();
    else if (c == '\t')
        {
        do
            {
            vtputc(' ');
            }
        while ((vtcol&TABMASK) != 0 && vtcol < term.t_ncol);
        }
    else if (c < 0x20 || c == 0x7F)
        {
        vtputc('^');
        vtputc(c ^ 0x40);
        }
    else
        {
        w = u8_width(c);
        if (w == 0)                     /* Combining mark: no column. */
            return;
        if (w >= 2)
            {
            if (vtcol + 1 >= term.t_ncol)
                {
                vtmark();
                vtcol = term.t_ncol;
                return;
                }
            vp->v_text[vtcol++] = c;
            vp->v_text[vtcol++] = VWIDE;
            }
        else
            vp->v_text[vtcol++] = c;
        }
}

/*
 * Erase from the end of the software cursor to the end of the line on which
 * the software cursor is located.
 */
vteeol()
{
    register VIDEO      *vp;

    if (vtrow < 0 || vtrow >= term.t_nrow)
        return;
    vp = vscreen[vtrow];
    while (vtcol < term.t_ncol)
        vp->v_text[vtcol++] = ' ';
}

/*
 * Number of rows there is room for.  The last physical row is left alone;
 * the original window size is used when the terminal cannot tell.
 */
static int vtrows()
{
#if     V7
    static int  rows = 0;
    struct  winsize w;

    if (ioctl(0, TIOCGWINSZ, &w) < 0)
        return (term.t_nrow);
    if (w.ws_row > 0)                   /* Remember the last size. */
        rows = w.ws_row;
    return (rows > 0 ? rows : term.t_nrow);
#elif   WIN32
    int     rows, cols;

    if (ntwinsize(&rows, &cols))
        return (rows);
    return (term.t_nrow);
#else
    return (term.t_nrow);
#endif
}

/*
 * Number of columns there is room for.
 */
static int vtcols()
{
#if     V7
    static int  cols = 0;
    struct  winsize w;

    if (ioctl(0, TIOCGWINSZ, &w) < 0)
        return (term.t_ncol);
    if (w.ws_col > 0)
        cols = w.ws_col;
    return (cols > 0 ? cols : term.t_ncol);
#elif   WIN32
    int     rows, cols;

    if (ntwinsize(&rows, &cols))
        return (cols);
    return (term.t_ncol);
#else
    return (term.t_ncol);
#endif
}

/*
 * Make the current window the only one on the screen, framing it below the
 * file bar and leaving the message line at the bottom.
 */
static void onewindow(wp)
WINDOW  *wp;
{
    register WINDOW *wp1;
    register LINE   *lp;
    register int    i;

    while (wheadp != wp)
        {
        wp1 = wheadp;
        wheadp = wp1->w_wndp;
        if (--wp1->w_bufp->b_nwnd == 0)
            {
            wp1->w_bufp->b_dotp  = wp1->w_dotp;
            wp1->w_bufp->b_doto  = wp1->w_doto;
            wp1->w_bufp->b_markp = wp1->w_markp;
            wp1->w_bufp->b_marko = wp1->w_marko;
            }
        free((char *) wp1);
        }
    while (wp->w_wndp != NULL)
        {
        wp1 = wp->w_wndp;
        wp->w_wndp = wp1->w_wndp;
        if (--wp1->w_bufp->b_nwnd == 0)
            {
            wp1->w_bufp->b_dotp  = wp1->w_dotp;
            wp1->w_bufp->b_doto  = wp1->w_doto;
            wp1->w_bufp->b_markp = wp1->w_markp;
            wp1->w_bufp->b_marko = wp1->w_marko;
            }
        free((char *) wp1);
        }
    lp = wp->w_linep;
    i  = wp->w_toprow;
    while (i > 0 && lback(lp) != wp->w_bufp->b_linep)
        {
        --i;
        lp = lback(lp);
        }
    wp->w_toprow = 1;                   /* Below the file bar.   */
    wp->w_ntrows = term.t_nrow-2;       /* Bar and message line. */
    wp->w_linep  = lp;
    wp->w_topo   = 0;
    wp->w_flag  |= WFMODE|WFTITLE|WFHARD;
}

/*
 * Distribute the rows that are available between the windows.  The top row
 * is the file bar and the bottom row is the message line, so the windows
 * share "term.t_nrow - 2" rows.  A window that cannot get even one row is
 * dropped by making the current window the only one.
 */
static void layout()
{
    register WINDOW *wp;
    register int    total;
    register int    nw;
    register int    i;
    register int    top;
    register int    share;

    total = term.t_nrow - 2;
    if (total < 1)
        total = 1;

    nw = 0;
    for (wp = wheadp; wp != NULL; wp = wp->w_wndp)
        ++nw;
    if (nw == 0)
        return;
    if (total < nw)
        {
        onewindow(curwp);
        return;
        }

    top = 1;
    i = 0;
    for (wp = wheadp; wp != NULL; wp = wp->w_wndp, ++i)
        {
        share = total / nw;
        if (i < total % nw)
            ++share;

        wp->w_toprow = top;
        wp->w_ntrows = share;
        wp->w_force = 0;
        wp->w_flag |= WFMODE|WFTITLE|WFHARD;
        top += share;
        }
}

/*
 * Number of lines in a buffer.  The count is cached in the buffer and kept
 * up to date by the line insertion and deletion routines.
 */
static int buffer_line_count(bp)
BUFFER  *bp;
{
    register LINE   *lp;
    register int    n;

    if (bp->b_nlines >= 0)
        return (bp->b_nlines);
    n = 0;
    for (lp = lforw(bp->b_linep); lp != bp->b_linep; lp = lforw(lp))
        ++n;
    bp->b_nlines = n;
    return (n);
}

/*
 * The one based line number of "target", or zero for the header line.
 */
static int line_number_of(bp, target)
BUFFER  *bp;
LINE    *target;
{
    register LINE   *lp;
    register int    n;

    if (target == bp->b_linep)
        return (0);
    n = 1;
    for (lp = lforw(bp->b_linep); lp != bp->b_linep; lp = lforw(lp), ++n)
        if (lp == target)
            return (n);
    return (0);
}

/*
 * Width of the line number gutter, or zero when line numbers are off or
 * the terminal is too narrow to spare the room.  The number is right
 * aligned in the first columns and followed by one space.
 */
static int line_number_gutter(bp)
BUFFER  *bp;
{
    register int    lines;
    register int    digits;

    if (!line_numbers)
        return (0);
    lines = buffer_line_count(bp);
    digits = 1;
    while (lines >= 10) {
        lines /= 10;
        ++digits;
    }
    if (digits < 2)
        digits = 2;
    if (term.t_ncol <= digits + 1)
        return (0);
    return (digits + 1);
}

/*
 * Write "n" blanks to the virtual screen.
 */
static void vtspaces(n)
int     n;
{
    while (n-- > 0)
        vtputc(' ');
}

/*
 * Paint a line number in the gutter, right aligned and followed by one
 * blank.  A number that does not fit is shown as a row of '#'.
 */
static void vtlineno(num, gutter)
int     num;
int     gutter;
{
    char    buf[32];
    int     len;
    int     i;

    if (num <= 0) {
        vtspaces(gutter);
        return;
    }
    len = 0;
    do {
        buf[len++] = (char) ('0' + num % 10);
        num /= 10;
    } while (num > 0 && len < (int) sizeof(buf));

    if (len > gutter - 1) {
        for (i = 0; i < gutter - 1; ++i)
            vtputc('#');
        vtputc(' ');
        return;
    }
    vtspaces(gutter - 1 - len);
    for (i = len - 1; i >= 0; --i)
        vtputc(buf[i]);
    vtputc(' ');
}

/*
 * Width of the text area of a window, excluding the line number gutter.
 */
static int text_width(wp)
WINDOW  *wp;
{
        int     g;
        int     w;

        g = line_number_gutter(wp->w_bufp);
        w = term.t_ncol - g;
        if (w < 1)
                w = 1;
        return (w);
}

/*
 * Display column occupied by the first "off" bytes of a line.
 */
static int line_col_to(lp, off)
LINE    *lp;
int     off;
{
        int     i;
        int     len;
        int     col;
        int     cp;
        int     step;

        col = 0;
        i = 0;
        len = llength(lp);
        if (off > len)
                off = len;
        while (i < off) {
                step = u8_dec(&lp->l_text[i], len - i, &cp);
                if (step <= 0)
                        step = 1;
                col = u8_coladv(cp, col);
                i += step;
        }
        return (col);
}

/*
 * Punctuation that should not begin a wrapped row: closing brackets and
 * sentence punctuation, so a break is never placed before them.
 */
static int no_break_before(cp)
int     cp;
{
        switch (cp) {
        case ')': case ']': case '}': case ',': case '.': case ';':
        case ':': case '!': case '?':
        case 0x2014: case 0x2019: case 0x201D: case 0x2026:
        case 0x3001: case 0x3002: case 0x3009: case 0x300B:
        case 0x300D: case 0x300F: case 0x3011: case 0x3015:
        case 0x3017: case 0x3019: case 0x301B: case 0x301E:
        case 0x301F: case 0xFF01: case 0xFF09: case 0xFF0C:
        case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F:
        case 0xFF3D: case 0xFF5D: case 0xFF60: case 0xFF63:
                return (TRUE);
        }
        return (FALSE);
}

/*
 * Punctuation that should not end a wrapped row: opening brackets and
 * quotes.
 */
static int no_break_after(cp)
int     cp;
{
        switch (cp) {
        case '(': case '[': case '{':
        case 0x2018: case 0x201C:
        case 0x3008: case 0x300A: case 0x300C: case 0x300E:
        case 0x3010: case 0x3014: case 0x3016: case 0x3018:
        case 0x301A: case 0x301D: case 0xFF08: case 0xFF3B:
        case 0xFF5B: case 0xFF5F: case 0xFF62:
                return (TRUE);
        }
        return (FALSE);
}

/*
 * Find where a wrapped screen row ends.  Prefer spaces and breaks between
 * wide characters, but never split UTF-8 or combining characters.  Closing
 * punctuation stays off the next row and opening punctuation stays off the
 * end of this one.
 */
static void row_segment(bp, lp, start, startcol, width, endp, endcolp)
BUFFER  *bp;
LINE    *lp;
int     start;
int     startcol;
int     width;
int     *endp;
int     *endcolp;
{
        int     len;
        int     i;
        int     col;
        int     cp;
        int     prevcp;
        int     step;
        int     newcol;
        int     lastbreak;
        int     lastbreakcol;
        int     any;
        int     seen;
        int     haveprev;
        int     brk;
        int     prevstart;
        int     prevstartcol;
        int     curstart;
        int     curstartcol;

        if (lp == NULL || lp == bp->b_linep || start < 0) {
                *endp = start;
                *endcolp = startcol;
                return;
        }
        len = llength(lp);
        if (start >= len) {
                *endp = start;
                *endcolp = startcol;
                return;
        }

        i = start;
        col = startcol;
        lastbreak = -1;
        lastbreakcol = 0;
        any = 0;
        seen = 0;
        haveprev = 0;
        prevcp = 0;
        prevstart = start;
        prevstartcol = startcol;
        while (i < len) {
                curstart = i;
                curstartcol = col;
                step = u8_dec(&lp->l_text[i], len - i, &cp);
                if (step <= 0)
                        step = 1;

                if (haveprev) {
                        brk = FALSE;
                        if (prevcp == ' ' || prevcp == '\t') {
                                if (seen)
                                        brk = TRUE;
                        } else if (u8_width(cp) != 0
                        &&     !no_break_before(cp)
                        &&     !no_break_after(prevcp)
                        &&     (u8_width(prevcp) >= 2
                        ||      u8_width(cp) >= 2)) {
                                brk = TRUE;
                        }
                        if (brk) {
                                lastbreak = i;
                                lastbreakcol = col;
                        }
                }

                newcol = u8_coladv(cp, col);
                if (any && newcol - startcol > width) {
                        if (lastbreak > start) {
                                *endp = lastbreak;
                                *endcolp = lastbreakcol;
                                return;
                        }
                        /*
                         * No word boundary is available (a very long
                         * token).  Still keep closing punctuation off the
                         * next row and opening punctuation off this row by
                         * moving the preceding character down with it,
                         * provided that leaves at least one character.
                         */
                        if (haveprev
                        &&  prevstart > start
                        &&  (no_break_before(cp)
                        ||   no_break_after(prevcp))) {
                                *endp = prevstart;
                                *endcolp = prevstartcol;
                                return;
                        }
                        *endp = i;
                        *endcolp = col;
                        return;
                }
                i += step;
                col = newcol;
                any = 1;
                if (cp != ' ' && cp != '\t')
                        seen = 1;
                prevstart = curstart;
                prevstartcol = curstartcol;
                prevcp = cp;
                haveprev = 1;
        }
        *endp = i;
        *endcolp = col;
}

/*
 * Advance to the next screen row after "lp, off".  A line that fills the
 * width exactly gets one empty row so that the end-of-line cursor has
 * somewhere to sit; the header line is a single empty row.
 */
static void row_next(bp, lp, off, col, end, endcol, width, nlp, noff, ncol)
BUFFER  *bp;
LINE    *lp;
int     off;
int     col;
int     end;
int     endcol;
int     width;
LINE    **nlp;
int     *noff;
int     *ncol;
{
        int     len;
        int     rowcols;

        if (lp == NULL || lp == bp->b_linep) {
                *nlp = NULL;
                *noff = 0;
                *ncol = 0;
                return;
        }
        len = llength(lp);
        if (off >= len) {               /* Empty line or synthetic row. */
                *nlp = lforw(lp);
                *noff = 0;
                *ncol = 0;
                return;
        }
        rowcols = endcol - col;
        if (end < len) {
                *nlp = lp;
                *noff = end;
                *ncol = endcol;
                return;
        }
        if (end == len && rowcols >= width) {
                *nlp = lp;
                *noff = len;
                *ncol = endcol;
                return;
        }
        *nlp = lforw(lp);
        *noff = 0;
        *ncol = 0;
}

/* Find the screen row and its start offset/column for byte offset off. */
static void locate_cursor(bp, lp, off, width, rowstart, rowstartcol, rowidx)
BUFFER  *bp;
LINE    *lp;
int     off;
int     width;
int     *rowstart;
int     *rowstartcol;
int     *rowidx;
{
        int     len;
        int     start;
        int     scol;
        int     end;
        int     endcol;
        int     idx;
        int     rowcols;

        if (lp == NULL || lp == bp->b_linep) {
                *rowstart = 0;
                *rowstartcol = 0;
                *rowidx = 0;
                return;
        }
        len = llength(lp);
        start = 0;
        scol = 0;
        idx = 0;
        if (len == 0) {
                *rowstart = 0;
                *rowstartcol = 0;
                *rowidx = 0;
                return;
        }
        for (;;) {
                if (start >= len) {
                        *rowstart = start;
                        *rowstartcol = scol;
                        *rowidx = idx;
                        return;
                }
                row_segment(bp, lp, start, scol, width, &end, &endcol);
                rowcols = endcol - scol;
                if (off < end) {
                        *rowstart = start;
                        *rowstartcol = scol;
                        *rowidx = idx;
                        return;
                }
                if (off == end) {
                        if (end == len) {
                                if (rowcols >= width) {
                                        start = end;
                                        scol = endcol;
                                        ++idx;
                                        *rowstart = start;
                                        *rowstartcol = scol;
                                        *rowidx = idx;
                                        return;
                                }
                                *rowstart = start;
                                *rowstartcol = scol;
                                *rowidx = idx;
                                return;
                        }
                        start = end;
                        scol = endcol;
                        ++idx;
                        continue;
                }
                start = end;
                scol = endcol;
                ++idx;
        }
}

/*
 * Return the last visual row of the logical line "lp".
 */
static void last_row_of(bp, lp, width, rstart, rcol)
BUFFER  *bp;
LINE    *lp;
int     width;
int     *rstart;
int     *rcol;
{
        int     len;
        int     start;
        int     scol;
        int     end;
        int     endcol;
        int     rowcols;

        if (lp == NULL || lp == bp->b_linep) {
                *rstart = 0;
                *rcol = 0;
                return;
        }
        len = llength(lp);
        start = 0;
        scol = 0;
        if (len == 0) {
                *rstart = 0;
                *rcol = 0;
                return;
        }
        for (;;) {
                row_segment(bp, lp, start, scol, width, &end, &endcol);
                rowcols = endcol - scol;
                if (end < len) {
                        start = end;
                        scol = endcol;
                        continue;
                }
                if (end == len && rowcols >= width) {
                        *rstart = len;
                        *rcol = endcol;
                        return;
                }
                *rstart = start;
                *rcol = scol;
                return;
        }
}

/*
 * Find the screen row before "lp, off".  Returns FALSE at the first row.
 */
static int prev_row_state(bp, lp, off, width, plp, poff, pcol)
BUFFER  *bp;
LINE    *lp;
int     off;
int     width;
LINE    **plp;
int     *poff;
int     *pcol;
{
        LINE    *prev;
        int     len;
        int     start;
        int     scol;
        int     end;
        int     endcol;
        int     rowcols;
        int     prevstart;
        int     prevcol;
        int     haveprev;

        if (lp == NULL)
                return (FALSE);
        if (lp == bp->b_linep) {
                prev = lback(lp);
                if (prev == bp->b_linep)
                        return (FALSE);
                last_row_of(bp, prev, width, poff, pcol);
                *plp = prev;
                return (TRUE);
        }
        if (off <= 0) {
                prev = lback(lp);
                if (prev == bp->b_linep)
                        return (FALSE);
                last_row_of(bp, prev, width, poff, pcol);
                *plp = prev;
                return (TRUE);
        }

        len = llength(lp);
        start = 0;
        scol = 0;
        haveprev = FALSE;
        prevstart = 0;
        prevcol = 0;
        for (;;) {
                if (start == off) {
                        if (haveprev) {
                                *plp = lp;
                                *poff = prevstart;
                                *pcol = prevcol;
                                return (TRUE);
                        }
                        break;
                }
                if (start > off || start >= len)
                        break;
                row_segment(bp, lp, start, scol, width, &end, &endcol);
                rowcols = endcol - scol;
                /* off may be the end of the line or its empty row. */
                if (end == off && end == len) {
                        *plp = lp;
                        *poff = start;
                        *pcol = scol;
                        return (TRUE);
                }
                haveprev = TRUE;
                prevstart = start;
                prevcol = scol;
                if (end < len) {
                        start = end;
                        scol = endcol;
                        continue;
                }
                if (end == len && rowcols >= width) {
                        start = len;
                        scol = endcol;
                        continue;
                }
                break;
        }
        /* "off" should be a segment start; fall back to previous line. */
        prev = lback(lp);
        if (prev == bp->b_linep)
                return (FALSE);
        last_row_of(bp, prev, width, poff, pcol);
        *plp = prev;
        return (TRUE);
}

/*
 * Advance a visual row state by one screen row.  A NULL result means there
 * are no more rows below (the header line is the empty row at EOF).
 */
static void step_forward(bp, lp, off, width, nlp, noff)
BUFFER  *bp;
LINE    *lp;
int     off;
int     width;
LINE    **nlp;
int     *noff;
{
        int     col;
        int     end;
        int     endcol;
        int     ncol;

        if (lp == NULL) {
                *nlp = NULL;
                *noff = 0;
                return;
        }
        if (lp == bp->b_linep) {
                *nlp = NULL;
                *noff = 0;
                return;
        }
        col = line_col_to(lp, off);
        row_segment(bp, lp, off, col, width, &end, &endcol);
        row_next(bp, lp, off, col, end, endcol, width, nlp, noff, &ncol);
}

/*
 * Scroll window "wp" by "n" screen rows and put dot on the new top row.
 * Don't scroll past the end if that would leave less than a full window.
 */
int page_window(wp, n)
WINDOW  *wp;
int     n;
{
        BUFFER  *bp;
        LINE    *lp;
        LINE    *nlp;
        LINE    *plp;
        int     width;
        int     off;
        int     noff;
        int     poff;
        int     pcol;
        int     k;
        int     count;
        int     deficit;

        bp = wp->w_bufp;
        width = text_width(wp);
        validate_top(wp, width);
        lp = wp->w_linep;
        off = wp->w_topo;
        if (lp == NULL) {
                lp = bp->b_linep;
                off = 0;
        }

        if (n > 0) {
                for (k = 0; k < n; ++k) {
                        step_forward(bp, lp, off, width, &nlp, &noff);
                        if (nlp == NULL)
                                break;
                        lp = nlp;
                        off = noff;
                }
                if (n > 0) {
                        count = 0;
                        nlp = lp;
                        noff = off;
                        while (nlp != NULL && count < wp->w_ntrows) {
                                ++count;
                                step_forward(bp, nlp, noff, width,
                                             &plp, &poff);
                                nlp = plp;
                                noff = poff;
                        }
                        deficit = wp->w_ntrows - count;
                        while (deficit-- > 0) {
                                if (prev_row_state(bp, lp, off, width,
                                                   &plp, &poff, &pcol)
                                == FALSE)
                                        break;
                                lp = plp;
                                off = poff;
                        }
                }
        } else if (n < 0) {
                for (k = 0; k < -n; ++k) {
                        if (prev_row_state(bp, lp, off, width,
                                           &plp, &poff, &pcol) == FALSE)
                                break;
                        lp = plp;
                        off = poff;
                }
        }

        wp->w_linep = lp;
        wp->w_topo = off;
        wp->w_dotp = lp;
        wp->w_doto = off;
        wp->w_flag |= WFHARD;
        return (TRUE);
}

/* Fix up w_topo after edits or wrapping changes and align it to a row start. */
static void validate_top(wp, width)
WINDOW  *wp;
int     width;
{
        BUFFER  *bp;
        int     len;
        int     off;
        int     rstart;
        int     rcol;
        int     ridx;

        bp = wp->w_bufp;
        if (wp->w_linep == NULL)
                wp->w_linep = bp->b_linep;
        if (wp->w_linep == bp->b_linep) {
                wp->w_topo = 0;
                return;
        }
        len = llength(wp->w_linep);
        off = wp->w_topo;
        if (off < 0 || off > len)
                off = 0;
        while (off > 0 && off < len
        &&     (((unsigned char) wp->w_linep->l_text[off]) & 0xC0) == 0x80)
                --off;
        if (off > 0 && off < len) {
                int cp;
                int step;

                step = u8_dec(&wp->w_linep->l_text[off], len - off, &cp);
                if (step <= 0)
                        off = 0;
        }
        locate_cursor(bp, wp->w_linep, off, width, &rstart, &rcol, &ridx);
        wp->w_topo = rstart;
}

/* Draw bytes start..end of lp.  startcol keeps tab stops consistent. */
static void render_segment(lp, start, end, startcol, gutter)
LINE    *lp;
int     start;
int     end;
int     startcol;
int     gutter;
{
        int     i;
        int     col;
        int     cp;
        int     step;
        int     w;
        int     base;
        int     composed;
        int     nextcol;

        i = start;
        col = startcol;
        while (i < end) {
                step = u8_dec(&lp->l_text[i], end - i, &cp);
                if (step <= 0)
                        step = 1;
                if (cp == '\t') {
                        nextcol = (col | TABMASK) + 1;
                        vtspaces(nextcol - col);
                        col = nextcol;
                } else if (cp < 0x20 || cp == 0x7F) {
                        vtputc('^');
                        vtputc(cp ^ 0x40);
                        col += 2;
                } else {
                        w = u8_width(cp);
                        if (w == 0) {
                                if (vtcol > gutter) {
                                        base = vscreen[vtrow]->v_text[vtcol-1];
                                        composed = u8_compose(base, cp);
                                        if (composed != 0)
                                                vscreen[vtrow]->v_text[vtcol-1] = composed;
                                }
                                i += step;
                                continue;
                        }
                        vtputc(cp);
                        col = u8_coladv(cp, col);
                }
                i += step;
        }
}

/*
 * Paint one wrapped visual row: gutter number (zero means continuation)
 * followed by a byte slice of a logical line.
 */
static void paint_segment_row(row, lp, start, end, startcol, num, gutter)
int     row;
LINE    *lp;
int     start;
int     end;
int     startcol;
int     num;
int     gutter;
{
        if (row < 0 || row >= term.t_nrow)
                return;
        vscreen[row]->v_flag |= VFCHG;
        vtmove(row, 0);
        if (gutter > 0) {
                if (num > 0)
                        vtlineno(num, gutter);
                else
                        vtspaces(gutter);
                vtmove(row, gutter);
        }
        if (lp != NULL)
                render_segment(lp, start, end, startcol, gutter);
        vteeol();
}

/*
 * Paint an empty continuation row (past end of buffer, or after the header
 * line).  It only blanks the gutter and text area.
 */
static void paint_blank_row(row, gutter)
int     row;
int     gutter;
{
        paint_segment_row(row, NULL, 0, 0, 0, 0, gutter);
}

/*
 * Turn the line number gutter on or off.  Bound to "C-X L".
 */
togglelinenumbers(f, n)
{
    register WINDOW *wp;

    line_numbers = !line_numbers;
    wp = wheadp;
    while (wp != NULL) {
        wp->w_flag |= WFHARD | WFMODE;
        wp = wp->w_wndp;
    }
    return (TRUE);
}

/*
 * Make sure that the display is right.  The window is first framed so that
 * the cursor's visual row is visible (logical lines may occupy several
 * screen rows because long lines are soft wrapped), then the visible rows
 * are painted and the hardware cursor is placed.
 */
update()
{
    register WINDOW *wp;
    register VIDEO *vp1;
    register VIDEO *vp2;
    register int i;
    register int j;
    int gutter;
    int width;
    int topnum;
    int lineno;
    int row;
    int num;
    int empty;
    LINE *slp;
    LINE *nlp;
    LINE *dlp;
    int soff;
    int scol;
    int send;
    int sendcol;
    int rowcols;
    int tstart;
    int tstartcol;
    int tidx;
    int topidx;
    int found;
    int above;
    int steps;
    int hwcol;
    int curscol;
    int wasempty;
    int next_off;
    int next_col;

    /*
     * Reframe any window whose cursor is off screen.  Do this even when
     * w_flag is zero: moving inside a wrapped line can cross rows without
     * changing w_dotp.
     */
    wp = wheadp;
    while (wp != NULL)
        {
        width = text_width(wp);
        validate_top(wp, width);
            locate_cursor(wp->w_bufp, wp->w_dotp, wp->w_doto, width,
                          &tstart, &tstartcol, &tidx);

            slp = wp->w_linep;
            soff = wp->w_topo;
            scol = (slp == wp->w_bufp->b_linep || slp == NULL)
                    ? 0 : line_col_to(slp, soff);
            found = -1;
            for (j = 0; j < wp->w_ntrows && slp != NULL; ++j)
                {
                if (slp == wp->w_dotp && soff == tstart)
                    {
                    found = j;
                    break;
                    }
                row_segment(wp->w_bufp, slp, soff, scol, width, &send, &sendcol);
                row_next(wp->w_bufp, slp, soff, scol, send, sendcol, width,
                         &nlp, &next_off, &next_col);
                slp = nlp;
                soff = next_off;
                scol = next_col;
                }

            if ((wp->w_flag & WFFORCE) != 0)
                {
                /* Explicit reposition: center or put dot on requested row. */
                if (wp->w_force > 0)
                    steps = wp->w_force - 1;
                else if (wp->w_force < 0)
                    {
                    steps = wp->w_ntrows + wp->w_force;
                    if (steps < 0)
                        steps = 0;
                    }
                else
                    steps = wp->w_ntrows / 2;
                if (steps >= wp->w_ntrows)
                    steps = wp->w_ntrows - 1;
                if (steps < 0)
                    steps = 0;
                slp = wp->w_dotp;
                soff = tstart;
                scol = tstartcol;
                while (steps-- > 0)
                    {
                    if (prev_row_state(wp->w_bufp, slp, soff, width,
                                       &nlp, &next_off, &next_col) == FALSE)
                        break;
                    slp = nlp;
                    soff = next_off;
                    scol = next_col;
                    }
                wp->w_linep = slp;
                wp->w_topo = soff;
                wp->w_flag |= WFHARD;
                }
            else if (found < 0)
                {
                /* Work out whether dot is above or below the window. */
                if (wp->w_linep == wp->w_dotp)
                    {
                    locate_cursor(wp->w_bufp, wp->w_linep, wp->w_topo, width,
                                  &send, &sendcol, &topidx);
                    above = (topidx > tidx);
                    }
                else if (wp->w_linep == wp->w_bufp->b_linep)
                    {
                    /* The header line is last: everything else is above. */
                    above = TRUE;
                    }
                else if (wp->w_dotp == wp->w_bufp->b_linep)
                    {
                    above = FALSE;
                    }
                else
                    {
                    above = TRUE;
                    for (dlp = lforw(wp->w_linep);
                         dlp != wp->w_bufp->b_linep;
                         dlp = lforw(dlp))
                        if (dlp == wp->w_dotp)
                            {
                            above = FALSE;
                            break;
                            }
                    }

                if (above)
                    {
                    /* One row above the top: scroll by a single row. */
                    if (prev_row_state(wp->w_bufp, wp->w_linep, wp->w_topo,
                                       width, &nlp, &next_off, &next_col)
                    &&  nlp == wp->w_dotp && next_off == tstart)
                        {
                        wp->w_linep = nlp;
                        wp->w_topo = next_off;
                        }
                    else
                        {
                        slp = wp->w_dotp;
                        soff = tstart;
                        scol = tstartcol;
                        steps = wp->w_ntrows / 2;
                        while (steps-- > 0)
                            if (prev_row_state(wp->w_bufp, slp, soff, width,
                                               &nlp, &next_off, &next_col)
                            == FALSE)
                                break;
                            else
                                {
                                slp = nlp;
                                soff = next_off;
                                }
                        wp->w_linep = slp;
                        wp->w_topo = soff;
                        }
                    }
                else
                    {
                    /* If dot is just below the window roll one row, else center. */
                    slp = wp->w_linep;
                    soff = wp->w_topo;
                    scol = (slp == wp->w_bufp->b_linep || slp == NULL)
                            ? 0 : line_col_to(slp, soff);
                    for (j = 0; j < wp->w_ntrows && slp != NULL; ++j)
                        {
                        row_segment(wp->w_bufp, slp, soff, scol, width,
                                    &send, &sendcol);
                        row_next(wp->w_bufp, slp, soff, scol, send, sendcol,
                                 width, &nlp, &next_off, &next_col);
                        slp = nlp;
                        soff = next_off;
                        scol = next_col;
                        }
                    if (slp != NULL && slp == wp->w_dotp && soff == tstart)
                        {
                        /* Move top forward by one visual row. */
                        slp = wp->w_linep;
                        soff = wp->w_topo;
                        scol = (slp == wp->w_bufp->b_linep || slp == NULL)
                                ? 0 : line_col_to(slp, soff);
                        row_segment(wp->w_bufp, slp, soff, scol, width,
                                    &send, &sendcol);
                        row_next(wp->w_bufp, slp, soff, scol, send, sendcol,
                                 width, &nlp, &next_off, &next_col);
                        wp->w_linep = nlp;
                        wp->w_topo = next_off;
                        }
                    else
                        {
                        slp = wp->w_dotp;
                        soff = tstart;
                        steps = wp->w_ntrows / 2;
                        while (steps-- > 0)
                            if (prev_row_state(wp->w_bufp, slp, soff, width,
                                               &nlp, &next_off, &next_col)
                            == FALSE)
                                break;
                            else
                                {
                                slp = nlp;
                                soff = next_off;
                                }
                        wp->w_linep = slp;
                        wp->w_topo = soff;
                        }
                    }
                wp->w_flag |= WFHARD;
                }
        wp = wp->w_wndp;
        }

    /* Work out the cursor row and column in the current window. */
    width = text_width(curwp);
    validate_top(curwp, width);
    locate_cursor(curwp->w_bufp, curwp->w_dotp, curwp->w_doto, width,
                  &tstart, &tstartcol, &tidx);
    slp = curwp->w_linep;
    soff = curwp->w_topo;
    scol = (slp == curwp->w_bufp->b_linep || slp == NULL)
            ? 0 : line_col_to(slp, soff);
    currow = curwp->w_toprow;
    found = 0;
    for (j = 0; j < curwp->w_ntrows && slp != NULL; ++j)
        {
        if (slp == curwp->w_dotp && soff == tstart)
            {
            currow = curwp->w_toprow + j;
            found = 1;
            break;
            }
        row_segment(curwp->w_bufp, slp, soff, scol, width, &send, &sendcol);
        row_next(curwp->w_bufp, slp, soff, scol, send, sendcol, width,
                 &nlp, &next_off, &next_col);
        slp = nlp;
        soff = next_off;
        scol = next_col;
        }
    (void) found;

    if (curwp->w_dotp == curwp->w_bufp->b_linep)
        curcol = 0;
    else
        curcol = line_col_to(curwp->w_dotp, curwp->w_doto);
    curscol = curcol - tstartcol;
    if (curscol < 0)
        curscol = 0;
    left_column = 0;

    gutter = line_number_gutter(curwp->w_bufp);
    i = gutter + curscol;
    if (term.t_ncol <= 0)
        i = 0;
    else if (i >= term.t_ncol)
        i = term.t_ncol - 1;
    hwcol = i;

    /* Special hacking if the screen is garbage. */
    if (sgarbf != FALSE)
        {
        for (i = 0; i < term.t_nrow; ++i)
            {
            vscreen[i]->v_flag |= VFCHG;
            vp1 = pscreen[i];
            for (j = 0; j < term.t_ncol; ++j)
                vp1->v_text[j] = ' ';
            }

        movecursor(0, 1);               /* Erase the screen. */
        (*term.t_eeop)();
        sgarbf = FALSE;                 /* Erase-page clears */
        mpresf = FALSE;                 /* the message area. */
        }

    /* Second pass: paint all visible rows of every dirty window. */
    wp = wheadp;
    while (wp != NULL)
        {
        if (wp->w_flag != 0)
            {
            if (wp->w_toprow < 0
            ||  wp->w_toprow + wp->w_ntrows >= term.t_nrow)
                {
                wp->w_flag = 0;
                wp->w_force = 0;
                wp = wp->w_wndp;
                continue;
                }
            width = text_width(wp);
            gutter = line_number_gutter(wp->w_bufp);
            empty = (buffer_line_count(wp->w_bufp) == 0);
            topnum = line_number_of(wp->w_bufp, wp->w_linep);
            lineno = topnum;
            slp = wp->w_linep;
            soff = wp->w_topo;
            scol = (slp == wp->w_bufp->b_linep || slp == NULL)
                    ? 0 : line_col_to(slp, soff);
            row = wp->w_toprow;
            for (j = 0; j < wp->w_ntrows; ++j, ++row)
                {
                if (slp == NULL)
                    {
                    paint_blank_row(row, gutter);
                    continue;
                    }
                if (slp == wp->w_bufp->b_linep)
                    {
                    num = (empty && j == 0) ? 1 : 0;
                    paint_segment_row(row, NULL, 0, 0, 0, num, gutter);
                    slp = NULL;
                    soff = 0;
                    scol = 0;
                    continue;
                    }
                row_segment(wp->w_bufp, slp, soff, scol, width,
                            &send, &sendcol);
                rowcols = sendcol - scol;
                wasempty = (soff >= llength(slp));
                num = (soff == 0) ? lineno : 0;
                paint_segment_row(row, slp, soff, send, scol, num, gutter);
                if (wasempty) {
                        slp = lforw(slp);
                        soff = 0;
                        scol = 0;
                        ++lineno;
                } else if (send < llength(slp)) {
                        soff = send;
                        scol = sendcol;
                } else if (rowcols >= width) {
                        soff = llength(slp);
                        scol = sendcol;
                } else {
                        slp = lforw(slp);
                        soff = 0;
                        scol = 0;
                        ++lineno;
                }
                }
            if ((wp->w_flag & (WFMODE | WFTITLE)) != 0)
                filebar(wp);
            wp->w_flag = 0;
            wp->w_force = 0;
            }
        wp = wp->w_wndp;
        }

    /* Make sure that the physical and virtual displays agree. */
    for (i = 0; i < term.t_nrow; ++i)
        {
        vp1 = vscreen[i];

        if ((vp1->v_flag&VFCHG) != 0)
            {
            vp1->v_flag &= ~VFCHG;
            vp2 = pscreen[i];
            if (i == 0 || i == term.t_nrow - 1)
                {
                /*
                 * Top row is the file bar, bottom row the message line.
                 * Write whole UTF-8 characters and skip the second cell of
                 * wide ones.
                 */
                int k;
                int tx;
                int nb;
                char buf[8];

                tx = 0;
                for (k = 0; k < term.t_ncol; ++k)
                    if (vp1->v_text[k] != ' ')
                        tx = k + 1;
                movecursor(i, 0);
                ttcol = 0;
                for (k = 0; k < tx; ++k)
                    {
                    if (vp1->v_text[k] == VWIDE)
                        {
                        vp2->v_text[k] = vp1->v_text[k];
                        continue;
                        }
                    nb = u8_enc(vp1->v_text[k], buf);
                    for (j = 0; j < nb; ++j)
                        (*term.t_putchar)((unsigned char) buf[j]);
                    vp2->v_text[k] = vp1->v_text[k];
                    ttcol += u8_width(vp1->v_text[k]);
                    }
                while (k < term.t_ncol)
                    {
                    vp2->v_text[k] = ' ';
                    ++k;
                    }
                }
            else
                updateline(i, &vp1->v_text[0], &vp2->v_text[0]);
            }
        }

    /* Finally, update the hardware cursor and flush out buffers. */
    movecursor(currow, hwcol);
    (*term.t_flush)();

}

/*
 * Update a single line. This does not know how to use insert or delete
 * character sequences; we are using VT52 functionality. Update the physical
 * row and column variables. It does try an exploit erase to end of line. The
 * RAINBOW version of this routine uses fast video.
 */
updateline(row, vline, pline)
    int vline[];
    int pline[];
{
    register int *cp1;
    register int *cp2;
    register int *cp3;
    register int *cp4;
    register int *cp5;
    register int nbflag;
    register int k;
    register int nb;
    char buf[8];

    cp1 = &vline[0];                    /* Compute left match.  */
    cp2 = &pline[0];

    while (cp1!=&vline[term.t_ncol] && cp1[0]==cp2[0])
        {
        ++cp1;
        ++cp2;
        }

    /* This can still happen, even though we only call this routine on changed
     * lines. A hard update is always done when a line splits, a massive
     * change is done, or a buffer is displayed twice. This optimizes out most
     * of the excess updating. A lot of computes are used, but these tend to
     * be hard operations that do a lot of update, so I don't really care.
     */
    if (cp1 == &vline[term.t_ncol])             /* All equal. */
        return;

    nbflag = FALSE;
    cp3 = &vline[term.t_ncol];          /* Compute right match. */
    cp4 = &pline[term.t_ncol];

    while (cp3[-1] == cp4[-1])
        {
        --cp3;
        --cp4;
        if (cp3[0] != ' ')              /* Note if any nonblank */
            nbflag = TRUE;              /* in right match. */
        }

    cp5 = cp3;

    if (nbflag == FALSE)                /* Erase to EOL ? */
        {
        while (cp5!=cp1 && cp5[-1]==' ')
            --cp5;

        if (cp3-cp5 <= 3)               /* Use only if erase is */
            cp5 = cp3;                  /* fewer characters. */
        }

    movecursor(row, cp1-&vline[0]);     /* Go to start of line. */

    while (cp1 != cp5)                  /* Ordinary. */
        {
        if (*cp1 != VWIDE)              /* Skip wide char tail. */
            {
            nb = u8_enc(*cp1, buf);
            for (k = 0; k < nb; ++k)
                (*term.t_putchar)(buf[k]);
            ttcol += u8_width(*cp1);
            }
        *cp2++ = *cp1++;
        }

    if (cp5 != cp3)                     /* Erase. */
        {
        (*term.t_eeol)();
        while (cp1 != cp3)
            *cp2++ = *cp1++;
        }
}

/*
 * Redisplay the mode line for the window pointed to by the "wp". This is the
 * only routine that has any idea of how the modeline is formatted. You can
 * change the modeline format by hacking at this routine. Called by "update"
 * any time there is a dirty window.
 */
/*
 * Put a UTF-8 string on the top file bar, one character per call to
 * "vtputc" so that wide and combining characters lay out like the text.
 */
static barputs(s)
    char *s;
{
    int cp;
    register int step;
    register int left;

    left = strlen(s);
    while (left > 0)
        {
        step = u8_dec(s, left, &cp);
        if (step <= 0)
            step = 1;
        vtputc(cp);
        s += step;
        left -= step;
        }
}

/*
 * Draw the file bar on the top row: "---- FILE: name ------" followed by
 * a solid fill of "-" to the right edge.  This is the only status line;
 * the bottom of the screen is left for messages and prompts.
 */
filebar(wp)
    WINDOW *wp;
{
    register BUFFER *bp;
    register char   *cp;

    bp = wp->w_bufp;
    vscreen[0]->v_flag |= VFCHG;
    vtmove(0, 0);

    barputs("----FILE:");

    if ((bp->b_flag&BFCHG) != 0)                /* "*" if changed. */
        vtputc('*');
    if ((bp->b_flag&BFEXTCHG) != 0)             /* "!" if changed out- */
        vtputc('!');                            /* side the editor.     */

    cp = (bp->b_fname[0] != 0) ? &bp->b_fname[0] : &bp->b_bname[0];
    barputs(cp);

    while (vtcol < term.t_ncol)         /* Pad to full width. */
        vtputc('-');
}

/*
 * The bottom row of the text area is painted as part of the window; the
 * screen row below it belongs to the message line, which is only filled
 * when a prompt or message is shown.
 */
modeline(wp)
    WINDOW *wp;
{
    (void) wp;
}

/*
 * Send a command to the terminal to move the hardware cursor to row "row"
 * and column "col". The row and column arguments are origin 0. Optimize out
 * random calls. Update "ttrow" and "ttcol".
 */
movecursor(row, col)
    {
    if (row!=ttrow || col!=ttcol)
        {
        ttrow = row;
        ttcol = col;
        (*term.t_move)(row, col);
        }
    }

/*
 * Erase the message line. This is a special routine because the message line
 * is not considered to be part of the virtual screen. It always works
 * immediately; the terminal buffer is flushed via a call to the flusher.
 */
mlerase()
    {
    register int j;

    movecursor(term.t_nrow - 1, 0);
    (*term.t_eeol)();
    (*term.t_flush)();
    mpresf = FALSE;

    if (vscreen != NULL && term.t_nrow > 0)
        {
        vtrow = term.t_nrow - 1;
        vtcol = 0;
        vteeol();
        if (pscreen != NULL)
            for (j = 0; j < term.t_ncol; ++j)
                pscreen[vtrow]->v_text[j] = ' ';
        }
    }

/*
 * Ask a yes or no question in the message line. Return either TRUE, FALSE, or
 * ABORT. The ABORT status is returned if the user bumps out of the question
 * with a ^G. Used any time a confirmation is required.
 */
mlyesno(prompt)
    char *prompt;
    {
    register int s;
    char buf[64];

    for (;;)
        {
        strcpy(buf, prompt);
        strcat(buf, " [y/n]? ");
        s = mlreply(buf, buf, sizeof(buf));

        if (s == ABORT)
            return (ABORT);

        if (s != FALSE)
            {
            if (buf[0]=='y' || buf[0]=='Y')
                return (TRUE);

            if (buf[0]=='n' || buf[0]=='N')
                return (FALSE);
            }
        }
    }

/*
 * Write a prompt into the message line, then read back a response. Keep
 * track of the physical position of the cursor. If we are in a keyboard
 * macro throw the prompt away, and return the remembered response. This
 * lets macros run at full speed. The reply is always terminated by a carriage
 * return. Handle erase, kill, and abort keys.
 */
mlreply(prompt, buf, nbuf)
    char *prompt;
    char *buf;
    {
    int cpos;
    register int i;
    register int c;
    register int nb;
    int cp;
    register int w;
    register int start;
    char ch[8];

    cpos = 0;

    if (kbdmop != NULL)
        {
        while ((c = *kbdmop++) != '\0')
            if (cpos < nbuf - 1)
                buf[cpos++] = c;

        buf[cpos] = 0;

        if (buf[0] == 0)
            return (FALSE);

        return (TRUE);
        }

    ml_prompt = TRUE;
    mlwrite(prompt);

    for (;;)
        {
        nb = u8read(ch);
        if (nb <= 0)
            {
            if (t_resized != FALSE)
                {
                t_resized = FALSE;
                vtsync();
                update();
                mlwrite(prompt);
                }
            continue;
            }
        c = (unsigned char) ch[0];

        /*
         * Drop Control-C and Control-Z while reading a prompt instead of
         * echoing them or letting them interrupt the prompt.
         */
        if (nb == 1 && (c == 0x03 || c == 0x1A))
            continue;

        if (nb == 1 && (c == 0x0D || c == 0x0A))  /* Return, end of line */
            {
            buf[cpos++] = 0;

            if (kbdmip != NULL)
                {
                if (kbdmip+cpos > &kbdm[NKBDM-3])
                    {
                    ctrlg(FALSE, 0);
                    (*term.t_flush)();
                    ml_prompt = FALSE;
                    return (ABORT);
                    }

                for (i=0; i<cpos; ++i)
                    *kbdmip++ = buf[i];
                }

            (*term.t_putchar)('\r');
            ttcol = 0;
            (*term.t_flush)();

            if (buf[0] == 0)
                {
                ml_prompt = FALSE;
                return (FALSE);
                }

            ml_prompt = FALSE;
            return (TRUE);
            }

        if (nb == 1 && c == 0x1B)       /* ESC, abort the prompt */
            {
            (*term.t_putchar)('^');
            (*term.t_putchar)('[');
            ttcol += 2;
            ctrlg(FALSE, 0);
            (*term.t_flush)();
            ml_prompt = FALSE;
            return (ABORT);
            }

        if (nb == 1 && c == 0x07)       /* Bell, abort */
            {
            (*term.t_putchar)('^');
            (*term.t_putchar)('G');
            ttcol += 2;
            ctrlg(FALSE, 0);
            (*term.t_flush)();
            ml_prompt = FALSE;
            return (ABORT);
            }

        if (nb == 1 && (c == 0x7F || c == 0x08))        /* Erase */
            {
            if (cpos != 0)
                {
                start = cpos - 1;
                while (start > 0
                && (((unsigned char) buf[start]) & 0xC0) == 0x80)
                    --start;
                u8_dec(buf + start, cpos - start, &cp);
                w = u8_width(cp);
                if (w == 0)
                    w = 1;
                if (cpos - start == 1 && ((unsigned char) buf[start]) < 0x20)
                    w = 2;

                for (i = 0; i < w; ++i)
                    {
                    (*term.t_putchar)('\b');
                    (*term.t_putchar)(' ');
                    (*term.t_putchar)('\b');
                    }

                ttcol -= w;
                cpos = start;
                (*term.t_flush)();
                }

            continue;
            }

        if (nb == 1 && c == 0x15)       /* C-U, kill */
            {
            while (cpos != 0)
                {
                start = cpos - 1;
                while (start > 0
                && (((unsigned char) buf[start]) & 0xC0) == 0x80)
                    --start;
                u8_dec(buf + start, cpos - start, &cp);
                w = u8_width(cp);
                if (w == 0)
                    w = 1;
                if (cpos - start == 1 && ((unsigned char) buf[start]) < 0x20)
                    w = 2;

                for (i = 0; i < w; ++i)
                    {
                    (*term.t_putchar)('\b');
                    (*term.t_putchar)(' ');
                    (*term.t_putchar)('\b');
                    }

                ttcol -= w;
                cpos = start;
                }

            (*term.t_flush)();
            continue;
            }

        if (cpos + nb < nbuf)
            {
            for (i = 0; i < nb; ++i)
                buf[cpos++] = ch[i];

            if (nb == 1 && c < ' ')
                {
                (*term.t_putchar)('^');
                ++ttcol;
                c ^= 0x40;
                (*term.t_putchar)(c);
                ++ttcol;
                }
            else
                {
                u8_dec(ch, nb, &cp);
                w = u8_width(cp);
                if (w == 0)
                    w = 1;
                for (i = 0; i < nb; ++i)
                    (*term.t_putchar)(ch[i]);
                ttcol += w;
                }

            (*term.t_flush)();
            }
        }
    }

/*
 * Write a message into the message line. Keep track of the physical cursor
 * position. A small class of printf like format items is handled. Assumes the
 * stack grows down; this assumption is made by the "++" in the argument scan
 * loop. Set the "message line" flag TRUE.
 */
void mlwrite(char *fmt, ...) {
    va_list val;
    register int c;

    va_start(val, fmt);

    movecursor(term.t_nrow - 1, 0);

    while ((c = *fmt++) != 0) {
        if (c != '%') {
            (*term.t_putchar)(c);
            ++ttcol;
            }
        else
            {
            c = *fmt++;
            switch (c) {
                case 'd':
                    mlputi(va_arg(val, int), 10);
                    break;

                case 'o':
                    mlputi(va_arg(val, int),  8);
                    break;

                case 'x':
                    mlputi(va_arg(val, int), 16);
                    break;

                case 'D':
                    mlputli(va_arg(val, long), 10);
                    break;

                case 's':
                    mlputs(va_arg(val, char *));
                    break;

                default:
                    (*term.t_putchar)(c);
                    ++ttcol;
                }
            }
        }
    (*term.t_eeol)();
    (*term.t_flush)();
    mpresf = TRUE;
    }

/*
 * Write out a string. Update the physical cursor position. This assumes that
 * the characters in the string all have width "1"; if this is not the case
 * things will get screwed up a little.
 */
mlputs(s)
    char *s;
    {
    int cp;
    register int nb;
    register int w;
    register int k;
    register int left;

    left = strlen(s);
    while (left > 0)
        {
        nb = u8_dec(s, left, &cp);
        if (nb <= 0)
            nb = 1;
        if (cp < 0x20 || cp == 0x7F)
            {
            (*term.t_putchar)('^');
            (*term.t_putchar)(cp ^ 0x40);
            ttcol += 2;
            }
        else
            {
            w = u8_width(cp);
            for (k = 0; k < nb; ++k)
                (*term.t_putchar)((unsigned char) s[k]);
            ttcol += w;
            }
        s += nb;
        left -= nb;
        }
    }

/*
 * Write out an integer, in the specified radix. Update the physical cursor
 * position. This will not handle any negative numbers; maybe it should.
 */
mlputi(i, r)
    {
    register int q;
    static char hexdigits[] = "0123456789ABCDEF";

    if (i < 0)
        {
        i = -i;
        (*term.t_putchar)('-');
        }

    q = i/r;

    if (q != 0)
        mlputi(q, r);

    (*term.t_putchar)(hexdigits[i%r]);
    ++ttcol;
    }

/*
 * do the same except as a long integer.
 */
mlputli(l, r)
    long l;
    {
    register long q;

    if (l < 0)
        {
        l = -l;
        (*term.t_putchar)('-');
        }

    q = l/r;

    if (q != 0)
        mlputli(q, r);

    (*term.t_putchar)((int)(l%r)+'0');
    ++ttcol;
    }

#if RAINBOW

putline(row, col, buf)
    int row, col;
    char buf[];
    {
    int n;

    n = strlen(buf);
    if (col + n - 1 > term.t_ncol)
        n = term.t_ncol - col + 1;
    Put_Data(row, col, n, buf);
    }
#endif
