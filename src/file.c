/*
 * The routines in this file
 * handle the reading and writing of
 * disk files. All of details about the
 * reading and writing of the disk are
 * in "fileio.c".
 */
#include        <stdio.h>
#include        "ed.h"

/*
 * Compare two strings, folding ASCII case.
 */
static int ext_eq(a, b)
char    *a;
char    *b;
{
        int     ca;
        int     cb;

        while (*a != 0 && *b != 0) {
                ca = (unsigned char) *a++;
                cb = (unsigned char) *b++;
                if (ca >= 'A' && ca <= 'Z')
                        ca += 'a' - 'A';
                if (cb >= 'A' && cb <= 'Z')
                        cb += 'a' - 'A';
                if (ca != cb)
                        return (FALSE);
        }
        return (*a == 0 && *b == 0);
}

/*
 * Does this file name ask for C mode?  This is the same set of suffixes
 * that the uEmacs highlighter treats as C and its relatives.
 */
int cmode_name(fn)
char    *fn;
{
        char    *cp;
        char    *dot;
        char    *slash;

        if (fn == NULL || *fn == 0)
                return (FALSE);

        dot = NULL;
        slash = NULL;
        for (cp = fn; *cp != 0; ++cp) {
                if (*cp == '/') {
                        slash = cp;
                        dot = NULL;
                } else if (*cp == '.')
                        dot = cp;
        }
        if (dot == NULL || (slash != NULL && dot < slash))
                return (FALSE);

        return (ext_eq(dot, ".c")
        ||      ext_eq(dot, ".h")
        ||      ext_eq(dot, ".cc")
        ||      ext_eq(dot, ".cpp")
        ||      ext_eq(dot, ".cxx")
        ||      ext_eq(dot, ".hpp")
        ||      ext_eq(dot, ".hh")
        ||      ext_eq(dot, ".hxx"));
}

/*
 * Read a file into the current
 * buffer. This is really easy; all you do it
 * find the name of the file, and call the standard
 * "read a file into the current buffer" code.
 * Bound to "C-X C-R".
 */
fileread(f, n)
{
        register int    s;
        char            fname[NFILEN];

        if ((s=mlreply("Read file: ", fname, NFILEN)) != TRUE)
                return (s);
        return (readin(fname));
}

/*
 * Select a file for editing.
 * Look around to see if you can find the
 * fine in another buffer; if you can find it
 * just switch to the buffer. If you cannot find
 * the file, create a new buffer, read in the
 * text, and switch to the new buffer.
 * Bound to C-X C-V.
 */
filevisit(f, n)
{
        register BUFFER *bp;
        register WINDOW *wp;
        register LINE   *lp;
        register int    i;
        register int    s;
        char            bname[NBUFN];
        char            fname[NFILEN];

        if ((s=mlreply("Visit file: ", fname, NFILEN)) != TRUE)
                return (s);
        for (bp=bheadp; bp!=NULL; bp=bp->b_bufp) {
                if ((bp->b_flag&BFTEMP)==0 && strcmp(bp->b_fname, fname)==0) {
                        if (--curbp->b_nwnd == 0) {
                                curbp->b_dotp  = curwp->w_dotp;
                                curbp->b_doto  = curwp->w_doto;
                                curbp->b_markp = curwp->w_markp;
                                curbp->b_marko = curwp->w_marko;
                        }
                        curbp = bp;
                        curwp->w_bufp  = bp;
                        if (bp->b_nwnd++ == 0) {
                                curwp->w_dotp  = bp->b_dotp;
                                curwp->w_doto  = bp->b_doto;
                                curwp->w_markp = bp->b_markp;
                                curwp->w_marko = bp->b_marko;
                        } else {
                                wp = wheadp;
                                while (wp != NULL) {
                                        if (wp!=curwp && wp->w_bufp==bp) {
                                                curwp->w_dotp  = wp->w_dotp;
                                                curwp->w_doto  = wp->w_doto;
                                                curwp->w_markp = wp->w_markp;
                                                curwp->w_marko = wp->w_marko;
                                                break;
                                        }
                                        wp = wp->w_wndp;
                                }
                        }
                        lp = curwp->w_dotp;
                        i = curwp->w_ntrows/2;
                        while (i-- && lback(lp)!=curbp->b_linep)
                                lp = lback(lp);
                        curwp->w_linep = lp;
                        curwp->w_flag |= WFMODE|WFTITLE|WFHARD;
                        mlwrite("[Old buffer]");
                        return (TRUE);
                }
        }
        makename(bname, fname);                 /* New buffer name.     */
        while ((bp=bfind(bname, FALSE, 0)) != NULL) {
                s = mlreply("Buffer name: ", bname, NBUFN);
                if (s == ABORT)                 /* ^G to just quit      */
                        return (s);
                if (s == FALSE) {               /* CR to clobber it     */
                        makename(bname, fname);
                        break;
                }
        }
        if (bp==NULL && (bp=bfind(bname, TRUE, 0))==NULL) {
                mlwrite("Cannot create buffer");
                return (FALSE);
        }
        if (--curbp->b_nwnd == 0) {             /* Undisplay.           */
                curbp->b_dotp = curwp->w_dotp;
                curbp->b_doto = curwp->w_doto;
                curbp->b_markp = curwp->w_markp;
                curbp->b_marko = curwp->w_marko;
        }
        curbp = bp;                             /* Switch to it.        */
        curwp->w_bufp = bp;
        curbp->b_nwnd++;
        return (readin(fname));                 /* Read it in.          */
}

/*
 * The one based line number of "lp" in "bp", or zero for the header line.
 */
static int
buf_line(bp, lp)
register BUFFER *bp;
register LINE   *lp;
{
        register LINE   *lp1;
        register int    n;

        if (lp == bp->b_linep)
                return (0);
        n = 1;
        for (lp1=lforw(bp->b_linep); lp1!=bp->b_linep; lp1=lforw(lp1), ++n)
                if (lp1 == lp)
                        return (n);
        return (0);
}

/*
 * Return line "n" of "bp", clamped to the last real line.
 */
static LINE    *
buf_lineptr(bp, n)
register BUFFER *bp;
register int    n;
{
        register LINE   *lp;

        lp = lforw(bp->b_linep);
        while (n-- > 0 && lforw(lp) != bp->b_linep)
                lp = lforw(lp);
        return (lp);
}

/*
 * Read file "fname" into buffer "bp", blowing away any text found there.
 * If "preserve" is TRUE, save the dot and mark by line number and put them
 * back afterwards; if "confirm" is TRUE, ask before discarding changes.
 * Return the final status of the read.
 */
readin_buffer(bp, fname, preserve, confirm)
register BUFFER *bp;
char    fname[];
int     preserve;
int     confirm;
{
        register LINE   *lp1;
        register LINE   *lp2;
        register int    i;
        register WINDOW *wp;
        register int    s;
        register int    nbytes;
        register int    nline;
        register int    dotline;
        register int    markline;
        register int    dotoff;
        register int    markoff;
        register int    havemark;
        static char     line[1024*1024];

        dotline = 0;                            /* Saved dot line.      */
        markline = 0;                           /* Saved mark line.     */
        dotoff = 0;                             /* Saved dot offset.    */
        markoff = 0;                            /* Saved mark offset.   */
        havemark = FALSE;
        if (preserve != FALSE) {                /* Keep the position.   */
                lp1 = (curwp->w_bufp == bp) ? curwp->w_dotp : bp->b_dotp;
                dotline = buf_line(bp, lp1);
                dotoff = (curwp->w_bufp == bp) ? curwp->w_doto : bp->b_doto;
                lp1 = (curwp->w_bufp == bp) ? curwp->w_markp : bp->b_markp;
                if (lp1 != NULL) {
                        markline = buf_line(bp, lp1);
                        markoff = (curwp->w_bufp == bp)
                                ? curwp->w_marko : bp->b_marko;
                        havemark = TRUE;
                }
        }
        if ((s=bclear(bp, confirm)) != TRUE)    /* Might be old.        */
                return (s);
        bp->b_flag &= ~(BFTEMP|BFCHG|BFCMODE);
        strcpy(bp->b_fname, fname);
        watch_forget(bp);                       /* Drop the old name.   */
        if (cmode_name(fname))
                bp->b_flag |= BFCMODE;
        if ((s=ffropen(fname)) == FIOERR)       /* Hard file open.      */
                goto out;
        if (s == FIOFNF) {                      /* File not found.      */
                mlwrite("[New file]");
                goto out;
        }
        mlwrite("[Reading file]");
        nline = 0;
        while ((s=ffgetline(line, (int)sizeof(line))) == FIOSUC) {
                nbytes = strlen(line);
                if ((lp1=lalloc(nbytes)) == NULL) {
                        s = FIOERR;             /* Keep message on the  */
                        break;                  /* display.             */
                }
                lp2 = lback(bp->b_linep);
                lp2->l_fp = lp1;
                lp1->l_fp = bp->b_linep;
                lp1->l_bp = lp2;
                bp->b_linep->l_bp = lp1;
                for (i=0; i<nbytes; ++i)
                        lputc(lp1, i, line[i]);
                ++nline;
                if (nline % 10000000 == 0)
                    mlwrite("[Read %d lines]", nline);
        }
        bp->b_nlines = nline;
        ffclose();                              /* Ignore errors.       */
        if (s == FIOEOF) {                      /* Don't zap message!   */
                if (nline == 1)
                        mlwrite("[Read 1 line]");
                else
                        mlwrite("[Read %d lines]", nline);
        }
out:
        watch_stat(bp, fname);                  /* Note disk signature. */
        for (wp=wheadp; wp!=NULL; wp=wp->w_wndp) {
                if (wp->w_bufp == bp) {
                        wp->w_linep = lforw(bp->b_linep);
                        wp->w_dotp  = lforw(bp->b_linep);
                        wp->w_doto  = 0;
                        wp->w_markp = NULL;
                        wp->w_marko = 0;
                        wp->w_flag |= WFMODE|WFTITLE|WFHARD;
                }
        }
        if (preserve != FALSE && s != FIOERR) { /* Put dot and mark back. */
                lp1 = buf_lineptr(bp, dotline);
                if (dotoff > llength(lp1))
                        dotoff = llength(lp1);
                bp->b_dotp = lp1;
                bp->b_doto = dotoff;
                if (havemark != FALSE) {
                        lp1 = buf_lineptr(bp, markline);
                        if (markoff > llength(lp1))
                                markoff = llength(lp1);
                        bp->b_markp = lp1;
                        bp->b_marko = markoff;
                }
                for (wp=wheadp; wp!=NULL; wp=wp->w_wndp)
                        if (wp->w_bufp == bp) {
                                wp->w_dotp  = bp->b_dotp;
                                wp->w_doto  = bp->b_doto;
                                wp->w_markp = bp->b_markp;
                                wp->w_marko = bp->b_marko;
                        }
        }
        if (s == FIOERR)                        /* False if error.      */
                return (FALSE);
        return (TRUE);
}

/*
 * Read file "fname" into the current buffer. Called by both the read and
 * visit commands, and by the mainline for a file named on the command line.
 */
readin(fname)
char    fname[];
{
        return (readin_buffer(curbp, fname, FALSE, TRUE));
}

/*
 * Take a file name, and from it
 * fabricate a buffer name. This routine knows
 * about the syntax of file names on the target system.
 * I suppose that this information could be put in
 * a better place than a line of code.
 */
makename(bname, fname)
char    bname[];
char    fname[];
{
        register char   *cp1;
        register char   *cp2;

        cp1 = &fname[0];
        while (*cp1 != 0)
                ++cp1;

#if     AMIGA
        while (cp1!=&fname[0] && cp1[-1]!=':' && cp1[-1]!='/')
                --cp1;
#endif
#if     VMS
        while (cp1!=&fname[0] && cp1[-1]!=':' && cp1[-1]!=']')
                --cp1;
#endif
#if     CPM
        while (cp1!=&fname[0] && cp1[-1]!=':')
                --cp1;
#endif
#if     MSDOS || WIN32
        while (cp1!=&fname[0] && cp1[-1]!=':' && cp1[-1]!='\\')
                --cp1;
#endif
#if     V7 || LINUX
        while (cp1!=&fname[0] && cp1[-1]!='/')
                --cp1;
#endif
        cp2 = &bname[0];
        while (cp2!=&bname[NBUFN-1] && *cp1!=0 && *cp1!=';')
                *cp2++ = *cp1++;
        *cp2 = 0;
}

/*
 * Ask for a file name, and write the
 * contents of the current buffer to that file.
 * Update the remembered file name and clear the
 * buffer changed flag. This handling of file names
 * is different from the earlier versions, and
 * is more compatable with Gosling EMACS than
 * with ITS EMACS. Bound to "C-X C-W".
 */
filewrite(f, n)
{
        register WINDOW *wp;
        register int    s;
        char            fname[NFILEN];

        if ((s=mlreply("Write file: ", fname, NFILEN)) != TRUE)
                return (s);
        if ((s=writeout(fname)) == TRUE) {
                strcpy(curbp->b_fname, fname);
                curbp->b_flag &= ~(BFCHG|BFCMODE);
                if (cmode_name(fname))
                        curbp->b_flag |= BFCMODE;
                wp = wheadp;                    /* Update mode lines.   */
                while (wp != NULL) {
                        if (wp->w_bufp == curbp)
                                wp->w_flag |= WFMODE|WFTITLE;
                        wp = wp->w_wndp;
                }
        }
        return (s);
}

/*
 * Save the contents of the current
 * buffer in its associatd file. No nothing
 * if nothing has changed (this may be a bug, not a
 * feature). Error if there is no remembered file
 * name for the buffer. Bound to "C-X C-S". May
 * get called by "C-Z".
 */
filesave(f, n)
{
        register WINDOW *wp;
        register int    s;

        if ((curbp->b_flag&BFCHG) == 0)         /* Return, no changes.  */
                return (TRUE);
        if (curbp->b_fname[0] == 0) {           /* Must have a name.    */
                mlwrite("No file name");
                return (FALSE);
        }
        if ((s=writeout(curbp->b_fname)) == TRUE) {
                curbp->b_flag &= ~BFCHG;
                wp = wheadp;                    /* Update mode lines.   */
                while (wp != NULL) {
                        if (wp->w_bufp == curbp)
                                wp->w_flag |= WFMODE|WFTITLE;
                        wp = wp->w_wndp;
                }
        }
        return (s);
}

/*
 * This function performs the details of file
 * writing. Uses the file management routines in the
 * "fileio.c" package. The number of lines written is
 * displayed. Sadly, it looks inside a LINE; provide
 * a macro for this. Most of the grief is error
 * checking of some sort.
 */
writeout(fn)
char    *fn;
{
        register int    s;
        register LINE   *lp;
        register int    nline;

        if ((s=ffwopen(fn)) != FIOSUC)          /* Open writes message. */
                return (FALSE);
        lp = lforw(curbp->b_linep);             /* First line.          */
        nline = 0;                              /* Number of lines.     */
        while (lp != curbp->b_linep) {
                if ((s=ffputline(&lp->l_text[0], llength(lp))) != FIOSUC)
                        break;
                ++nline;
                lp = lforw(lp);
        }
        if (s == FIOSUC) {                      /* No write error.      */
                s = ffclose();
                if (s == FIOSUC) {              /* No close error.      */
                        if (nline == 1)
                                mlwrite("[Wrote 1 line]");
                        else
                                mlwrite("[Wrote %d lines]", nline);
                }
        } else                                  /* Ignore close error   */
                ffclose();                      /* if a write error.    */
        if (s != FIOSUC)                        /* Some sort of error.  */
                return (FALSE);
        watch_stat(curbp, fn);                  /* Not an outside change. */
        return (TRUE);
}

/*
 * The command allows the user
 * to modify the file name associated with
 * the current buffer. It is like the "f" command
 * in UNIX "ed". The operation is simple; just zap
 * the name in the BUFFER structure, and mark the windows
 * as needing an update. You can type a blank line at the
 * prompt if you wish.
 */
filename(f, n)
{
        register WINDOW *wp;
        register int    s;
        char            fname[NFILEN];

        if ((s=mlreply("Name: ", fname, NFILEN)) == ABORT)
                return (s);
        if (s == FALSE)
                strcpy(curbp->b_fname, "");
        else
                strcpy(curbp->b_fname, fname);
        curbp->b_flag &= ~BFCMODE;
        if (cmode_name(curbp->b_fname))
                curbp->b_flag |= BFCMODE;
        watch_stat(curbp, curbp->b_fname);       /* Watch the new name.  */
        wp = wheadp;                            /* Update mode lines.   */
        while (wp != NULL) {
                if (wp->w_bufp == curbp)
                        wp->w_flag |= WFMODE|WFTITLE;
                wp = wp->w_wndp;
        }
        return (TRUE);
}
