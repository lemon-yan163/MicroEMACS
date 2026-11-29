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
 * Paint the text of a line starting at display column "offset".  Tabs are
 * expanded relative to the text area, not to the gutter, and a wide
 * character or tab cut by a horizontal scroll contributes its visible
 * blanks only.
 */
static void render_text(lp, offset)
LINE    *lp;
int     offset;
{
    register int    len;
    register int    i;
    register int    col;
    register int    end;
    int             cp;
    register int    step;
    register int    w;

    len = llength(lp);
    i = 0;
    col = 0;
    while (i < len) {
        step = u8_dec(&lp->l_text[i], len - i, &cp);
        if (step <= 0)
            step = 1;

        if (cp == '\t')
            end = (col | TABMASK) + 1;
        else if (cp < 0x20 || cp == 0x7F)
            end = col + 2;
        else {
            w = u8_width(cp);
            if (w == 0) {                   /* Combining mark.      */
                int base;
                int composed;

                if (vtcol > 0) {
                    base = vscreen[vtrow]->v_text[vtcol-1];
                    composed = u8_compose(base, cp);
                    if (composed != 0)
                        vscreen[vtrow]->v_text[vtcol-1] = composed;
                }
                i += step;
                continue;
            }
            end = col + w;
        }

        if (end <= offset) {                /* Entirely to the left. */
            col = end;
            i += step;
            continue;
        }
        if (col < offset) {                 /* Cut by the left edge. */
            vtspaces(end - offset);
            col = end;
            i += step;
            continue;
        }

        if (cp == '\t')
            vtspaces(end - col);
        else if (cp < 0x20 || cp == 0x7F) {
            vtputc('^');
            vtputc(cp ^ 0x40);
        } else
            vtputc(cp);
        col = end;
        i += step;
    }
}

/*
 * Paint one row of the screen: the line number gutter and then the text.
 * A NULL line means there is no text on this row.
 */
static void paint_row(row, lp, num, gutter, offset)
int     row;
LINE    *lp;
int     num;
int     gutter;
int     offset;
{
    if (row < 0 || row >= term.t_nrow)
        return;
    vscreen[row]->v_flag |= VFCHG;
    vtmove(row, 0);
    if (gutter > 0) {
        vtlineno(num, gutter);
        vtmove(row, gutter);
    }
    if (lp != NULL)
        render_text(lp, offset);
    vteeol();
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
 * Make sure that the display is right. This is a three part process. First,
 * scan through all of the windows looking for dirty ones. Check the framing,
 * and refresh the screen. Second, make sure that "currow" and "curcol" are
 * correct for the current window. Third, make the virtual and physical
 * screens the same.
 */
update()
{
    register LINE *lp;
    register LINE *lp0;
    register WINDOW *wp;
    register VIDEO *vp1;
    register VIDEO *vp2;
    register int i;
    register int j;
    int cp;
    register int step;
    int gutter;
    int topnum;
    int lineno;
    int row;
    int num;
    int empty;
    int tw;
    int margin;
    int in_view;
    int oldleft;

    /* First pass: reframe any window whose dot has left the screen. */
    wp = wheadp;
    while (wp != NULL)
        {
        if (wp->w_flag != 0)
            {
            in_view = FALSE;
            i = 0;

            if ((wp->w_flag & WFFORCE) == 0)
                {
                lp = wp->w_linep;
                lp0 = lback(lp);
                if (lp0 == wp->w_bufp->b_linep)
                    i = 0;
                else
                    {
                    i = -1;
                    lp = lp0;
                    }
                for (; i <= wp->w_ntrows; ++i)
                    {
                    if (lp == wp->w_dotp)
                        {
                        if (i < 0 || i == wp->w_ntrows)
                            break;          /* Just outside: gentle. */
                        in_view = TRUE;
                        break;
                        }
                    if (lp == wp->w_bufp->b_linep)
                        break;
                    lp = lforw(lp);
                    }
                }

            if (!in_view)
                {
                if (i == -1)
                    i = scroll_lines;
                else if (i == wp->w_ntrows)
                    i = -scroll_lines;
                else
                    i = wp->w_force;

                if (i > 0)
                    {
                    --i;
                    if (i >= wp->w_ntrows)
                        i = wp->w_ntrows - 1;
                    }
                else if (i < 0)
                    {
                    i += wp->w_ntrows;
                    if (i < 0)
                        i = 0;
                    }
                else
                    i = wp->w_ntrows / 2;

                lp = wp->w_dotp;
                while (i != 0 && lback(lp) != wp->w_bufp->b_linep)
                    {
                    --i;
                    lp = lback(lp);
                    }
                wp->w_linep = lp;
                wp->w_flag |= WFHARD;
                }
            }
        wp = wp->w_wndp;
        }

    /* Work out the cursor row, column and horizontal scroll position. */
    lp = curwp->w_linep;
    currow = curwp->w_toprow;
    while (lp != curwp->w_dotp)
        {
        ++currow;
        lp = lforw(lp);
        }

    curcol = 0;
    i = 0;
    while (i < curwp->w_doto)
        {
        step = u8_dec(&lp->l_text[i], llength(lp) - i, &cp);
        if (step <= 0)
            step = 1;
        curcol = u8_coladv(cp, curcol);
        i += step;
        }

    gutter = line_number_gutter(curbp);
    tw = term.t_ncol - gutter;
    margin = 1;
    if (tw < 1)
        tw = 1;
    if (margin >= tw)
        margin = tw / 4;
    if (margin < 1)
        margin = 1;
    oldleft = left_column;
    if (curcol < left_column)
        left_column = curcol - margin;
    else if (curcol - left_column >= tw)
        left_column = curcol - tw + margin + 1;
    if (left_column < 0)
        left_column = 0;
    if (left_column != oldleft)
        curwp->w_flag |= WFEDIT;

    /* Special hacking if the screen is garbage. Clear the hardware screen,
     * and update your copy to agree with it. Set all the virtual screen
     * change bits, to force a full update.
     */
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

    /* Second pass: paint the rows and the mode line. */
    wp = wheadp;
    while (wp != NULL)
        {
        if (wp->w_flag != 0)
            {
            if (wp->w_toprow < 0 || wp->w_toprow + wp->w_ntrows >= term.t_nrow) {
                    wp->w_flag = 0;
                    wp->w_force = 0;
                    wp = wp->w_wndp;
                    continue;
                    }
            gutter = line_number_gutter(wp->w_bufp);
            topnum = line_number_of(wp->w_bufp, wp->w_linep);
            empty = (buffer_line_count(wp->w_bufp) == 0);

            if ((wp->w_flag & ~WFMODE) == WFEDIT)
                {
                row = wp->w_toprow;
                lp = wp->w_linep;
                while (lp != wp->w_dotp)
                    {
                    ++row;
                    lp = lforw(lp);
                    }
                if (wp->w_dotp == wp->w_bufp->b_linep)
                    num = (empty && row == wp->w_toprow) ? 1 : 0;
                else
                    num = topnum + (row - wp->w_toprow);
                paint_row(row,
                          wp->w_dotp == wp->w_bufp->b_linep
                              ? NULL : wp->w_dotp,
                          num, gutter,
                          (wp == curwp && row == currow) ? left_column : 0);
                }
            else if ((wp->w_flag & (WFEDIT | WFHARD)) != 0)
                {
                lp = wp->w_linep;
                row = wp->w_toprow;
                lineno = topnum;
                while (row < wp->w_toprow + wp->w_ntrows)
                    {
                    if (lp == wp->w_bufp->b_linep)
                        num = (empty && row == wp->w_toprow) ? 1 : 0;
                    else
                        num = lineno;
                    paint_row(row,
                              lp == wp->w_bufp->b_linep ? NULL : lp,
                              num, gutter,
                              (wp == curwp && row == currow) ? left_column : 0);
                    if (lp != wp->w_bufp->b_linep)
                        {
                        lp = lforw(lp);
                        ++lineno;
                        }
                    ++row;
                    }
                }

            if ((wp->w_flag & (WFMODE | WFTITLE)) != 0)
                {
                filebar(wp);
                modeline(wp);
                }
            wp->w_flag = 0;
            wp->w_force = 0;
            }
        wp = wp->w_wndp;
        }

    /* Make sure that the physical and virtual displays agree. Unlike before,
     * the "updateline" code is only called with a line that has been updated
     * for sure.
     */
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
                 * The top row is the file bar and the bottom row is the
                 * message line; both share the virtual screen so that a
                 * wide character is never cut in half.  Exactly the used
                 * columns are written, so a short prompt leaves no trail
                 * of blanks.
                 */
                int k;
                int tx;

                tx = 0;
                for (k = 0; k < term.t_ncol; ++k)
                    if (vp1->v_text[k] != ' ')
                        tx = k + 1;
                movecursor(i, 0);
                ttcol = 0;
                for (k = 0; k < tx; ++k)
                    {
                    (*term.t_putchar)((unsigned char) vp1->v_text[k]);
                    vp2->v_text[k] = vp1->v_text[k];
                    ++ttcol;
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
    gutter = line_number_gutter(curwp->w_bufp);
    i = gutter + curcol - left_column;
    if (i < gutter)
        i = gutter;
    if (term.t_ncol <= 0)
        i = 0;
    else if (i >= term.t_ncol)
        i = term.t_ncol - 1;
    movecursor(currow, i);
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
         * A whole Control-C or Control-Z is not a key any binding wants, so
         * it is dropped here instead of being echoed into a prompt.  This
         * is what keeps Control-C from ever reaching a sub-shell.
         *
         * With a ^X prefix the other self-inserting control keys are
         * dropped too, so "C-X C-C" followed by a stray Control-C or
         * Control-Z still reaches the quit command.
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
