/*
 * The routines in this file read and write ASCII files from the disk. All of
 * the knowledge about files are here. A better message writing scheme should
 * be used.
 */
#include        <stdio.h>
#include        "ed.h"

#if     WIN32
#include        <windows.h>
#endif

FILE    *ffp;                           /* File pointer, all functions. */

/*
 * Open a file for reading.
 */
#if     WIN32
/*
 * Open a file whose name is UTF-8, which is what the editor stores.
 * The ANSI fopen() would use the current code page instead.
 */
static FILE *w32fopen(fn, mode)
char    *fn;
char    *mode;
{
        WCHAR   wfn[NFILEN+1];
        WCHAR   wmode[8];

        if (MultiByteToWideChar(CP_UTF8, 0, fn, -1, wfn, NFILEN+1) <= 0)
                return (NULL);
        if (MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 8) <= 0)
                return (NULL);
        return (_wfopen(wfn, wmode));
}
#define ffopen(fn, mode)        w32fopen(fn, mode)
#else
#define ffopen(fn, mode)        fopen(fn, mode)
#endif

ffropen(fn)
char    *fn;
{
        if ((ffp=ffopen(fn, "r")) == NULL)
                return (FIOFNF);
        setvbuf(ffp, NULL, _IOFBF, 1024 * 1024);
        return (FIOSUC);
}

/*
 * Open a file for writing. Return TRUE if all is well, and FALSE on error
 * (cannot create).
 */
ffwopen(fn)
char    *fn;
{
#if     VMS
        register int    fd;

        if ((fd=creat(fn, 0666, "rfm=var", "rat=cr")) < 0
        || (ffp=fdopen(fd, "w")) == NULL) {
#else
        if ((ffp=ffopen(fn, "w")) == NULL) {
#endif
                mlwrite("Cannot open file for writing");
                return (FIOERR);
        }
        return (FIOSUC);
}

/*
 * Close a file. Should look at the status in all systems.
 */
ffclose()
{
#if     V7
        if (fclose(ffp) != FALSE) {
                mlwrite("Error closing file");
                return(FIOERR);
        }
        return(FIOSUC);
#endif
        fclose(ffp);
        return (FIOSUC);
}

/*
 * Write a line to the already opened file. The "buf" points to the buffer,
 * and the "nbuf" is its length, less the free newline. Return the status.
 * Check only at the newline.
 */
ffputline(buf, nbuf)
char    buf[];
{
        register int    i;

        for (i = 0; i < nbuf; ++i)
                fputc(buf[i]&0xFF, ffp);

        fputc('\n', ffp);

        if (ferror(ffp)) {
                mlwrite("Write I/O error");
                return (FIOERR);
        }

        return (FIOSUC);
}

/*
 * Read a line from a file, and store the bytes in the supplied buffer. The
 * "nbuf" is the length of the buffer. Complain about long lines and lines
 * at the end of the file that don't have a newline present. Check for I/O
 * errors too. Return status.
 */
ffgetline(buf, nbuf)
register char   buf[];
int             nbuf;
{
        register int    c;
        register int    i;

        i = 0;

        while ((c = fgetc(ffp)) != EOF && c != '\n') {
                if (i >= nbuf-1) {
                        mlwrite("File has long line");
                        return (FIOERR);
                }
                buf[i++] = c;
        }

        if (c == EOF) {
                if (ferror(ffp)) {
                        mlwrite("File read error");
                        return (FIOERR);
                }

                if (i == 0)                     /* Really at EOF.       */
                        return (FIOEOF);

                buf[i] = 0;                     /* Last line, no NL.    */
                return (FIOSUC);
        }

        buf[i] = 0;
        return (FIOSUC);
}
