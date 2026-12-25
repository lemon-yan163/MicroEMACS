#if     !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L         /* Expose nanosecond stat times. */
#endif

/*
 * The routines in this file watch files that are open in buffers and notice
 * changes made outside the editor, for example when an AI tool rewrites a
 * file on disk.  The main loop calls "watch_changed" on a timer.  Nothing is
 * ever loaded automatically; the user is asked in the message line and the
 * file is reloaded only if the user answers yes.
 */
#include        <stdio.h>
#include        "ed.h"

#if     V7 || WIN32

#include        <sys/stat.h>
#if     V7
#include        <unistd.h>
#define WSTAT   struct stat
#define wstat   stat
#else
#include        <windows.h>
#define WSTAT   struct _stat64
static int w32stat(fn, st)
char    *fn;
WSTAT   *st;
{
        WCHAR   wfn[NFILEN+1];

        if (MultiByteToWideChar(CP_UTF8, 0, fn, -1, wfn, NFILEN+1) <= 0)
                return (-1);
        return (_wstat64(wfn, st));
}
#define wstat   w32stat
#endif

/*
 * Forget the remembered signature of buffer "bp".  A zero inode means that
 * there is no file to watch for this buffer.
 */
watch_forget(bp)
register BUFFER *bp;
{
        bp->b_mtime = 0;
        bp->b_ctime = 0;
        bp->b_size  = 0;
        bp->b_ino   = 0;
        bp->b_mtim  = 0;
        bp->b_ctim  = 0;
        bp->b_flag &= ~BFEXTCHG;
        return (TRUE);
}

/*
 * Remember the signature of file "fname" for buffer "bp".  If the file is
 * not there (a new file, or a name with no file behind it) there is nothing
 * to watch.
 */
watch_stat(bp, fname)
register BUFFER *bp;
char    *fname;
{
        WSTAT   st;

        if ((bp->b_flag&BFTEMP) != 0 || fname[0] == 0
        ||  wstat(fname, &st) != 0)
                return (watch_forget(bp));
        bp->b_mtime = st.st_mtime;
        bp->b_ctime = st.st_ctime;
        bp->b_size  = (long) st.st_size;
        bp->b_ino   = (long) st.st_ino;
#if     V7
        bp->b_mtim  = (long) st.st_mtim.tv_nsec;
        bp->b_ctim  = (long) st.st_ctim.tv_nsec;
#else
        bp->b_mtim  = 0;
        bp->b_ctim  = 0;
#endif
        bp->b_flag &= ~BFEXTCHG;
        return (TRUE);
}

/*
 * Return TRUE if the file tied to "bp" has changed since we last read or
 * wrote it.  A file that has disappeared is left alone.
 */
static int
watch_differs(bp)
register BUFFER *bp;
{
        WSTAT   st;

        if ((bp->b_flag&BFTEMP) != 0 || bp->b_fname[0] == 0)
                return (FALSE);
#if     V7
        if (bp->b_ino == 0)
                return (FALSE);
#else
        if (bp->b_mtime == 0 && bp->b_size == 0)
                return (FALSE);
#endif
        if (wstat(bp->b_fname, &st) != 0)
                return (FALSE);
        if (st.st_mtime != bp->b_mtime
        ||  st.st_ctime != bp->b_ctime
        ||  (long) st.st_size != bp->b_size
        ||  (long) st.st_ino  != bp->b_ino)
                return (TRUE);
#if     V7
        return ((long) st.st_mtim.tv_nsec != bp->b_mtim
        ||      (long) st.st_ctim.tv_nsec != bp->b_ctim);
#else
        return (FALSE);
#endif
}

/*
 * Replace the text of "bp" with the version now on disk.  The user has
 * already approved the reload, so do not ask about discarded changes.
 */
static int
watch_reload(bp)
register BUFFER *bp;
{
        register int    s;

        s = readin_buffer(bp, bp->b_fname, TRUE, FALSE);
        if (s == TRUE)
                mlwrite("[Reloaded file]");
        else
                mlwrite("[Cannot reload file]");
        return (s);
}

/*
 * Ask whether to load the version of the file now on disk.  The reply is
 * never guessed: "n" and ^G both leave the buffer alone.
 */
static int
watch_ask(bp)
register BUFFER *bp;
{
        register int    s;

        s = mlyesno("File changed on disk. Load modified file?");
        if (s != TRUE) {
                bp->b_flag &= ~BFEXTCHG;        /* Keep what we have.   */
                return (FALSE);
        }
        return (watch_reload(bp));
}

/*
 * Check every open file against its remembered signature.  Buffers that
 * have already been flagged are handled first, one at a time, and only if
 * they are visible in a window.  A flagged buffer that is not on screen
 * waits until the user switches to it.
 */
watch_changed()
{
        register BUFFER *bp;
        register WINDOW *wp;
        register int    visible;

        if (kbdmip == NULL && kbdmop == NULL) { /* No macro in progress. */
                bp = bheadp;
                while (bp != NULL) {
                        if ((bp->b_flag&BFEXTCHG) != 0) {
                                visible = FALSE;
                                for (wp=wheadp; wp!=NULL; wp=wp->w_wndp)
                                        if (wp->w_bufp == bp)
                                                visible = TRUE;
                                if (visible != FALSE) {
                                        (void) watch_ask(bp);
                                        return (TRUE);
                                }
                        }
                        bp = bp->b_bufp;
                }
        }
        bp = bheadp;
        while (bp != NULL) {
                if (watch_differs(bp) != FALSE) {
                        watch_stat(bp, bp->b_fname); /* New version.     */
                        bp->b_flag |= BFEXTCHG;      /* Ask when visible.*/
                        wp = wheadp;                 /* Refresh file bar.*/
                        while (wp != NULL) {
                                if (wp->w_bufp == bp)
                                        wp->w_flag |= WFMODE|WFTITLE;
                                wp = wp->w_wndp;
                        }
                }
                bp = bp->b_bufp;
        }
        return (TRUE);
}

#else

/*
 * File watching needs "stat", which is only available on the V7 side of
 * the editor.  Elsewhere the timer is a harmless no-op.
 */
watch_changed()
{
        return (TRUE);
}

watch_stat(bp, fname)
register BUFFER *bp;
char    *fname;
{
        (void) bp;
        (void) fname;
        return (TRUE);
}

watch_forget(bp)
register BUFFER *bp;
{
        (void) bp;
        return (TRUE);
}

#endif
