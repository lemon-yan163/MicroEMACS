/*
 * The functions in this file implement commands that search in the forward
 * and backward directions. There are no special characters in the search
 * strings. Probably should have a regular expression search, or something
 * like that.
 *
 * REVISION HISTORY:
 *
 * ?    Steve Wilhite, 1-Dec-85
 *      - massive cleanup on code.
 */

#include        <stdio.h>
#include        "ed.h"

/*
 * Decode the search pattern into folded code points.  Returns the number
 * of characters in the pattern.
 */
static int getpat(pcp)
int     pcp[];
{
    register char *p;
    int     cp;
    int     step;
    int     n;

    p = pat;
    n = 0;
    while (*p != 0 && n < NPAT) {
        step = u8_dec(p, (int) strlen(p), &cp);
        if (step <= 0)
            step = 1;
        pcp[n++] = u8_fold(cp);
        p += step;
    }
    return (n);
}

/*
 * Fetch the next character from the buffer, crossing line boundaries (a
 * newline is returned as '\n').  Returns FALSE at the end of the buffer.
 */
static int nextch(lpp, offp, cpp)
LINE    **lpp;
int     *offp;
int     *cpp;
{
    int     step;

    if (*lpp == curbp->b_linep)
        return (FALSE);
    if (*offp == llength(*lpp)) {
        *lpp = lforw(*lpp);
        *offp = 0;
        if (*lpp == curbp->b_linep)
            return (FALSE);
        *cpp = '\n';
        return (TRUE);
    }
    step = u8_dec(&(*lpp)->l_text[*offp], llength(*lpp) - *offp, cpp);
    if (step <= 0)
        step = 1;
    *offp += step;
    return (TRUE);
}

/*
 * Search forward. Get a search string from the user, and search, beginning at
 * ".", for the string. If found, reset the "." to be just after the match
 * string, and [perhaps] repaint the display. Bound to "C-S".
 */
forwsearch(f, n)
    {
    LINE *clp;
    LINE *tlp;
    int cbo;
    int tbo;
    int c;
    int c2;
    register int k;
    register int np;
    int pc[NPAT];
    register int s;

    if ((s = readpattern("Search")) != TRUE)
        return (s);

    np = getpat(pc);
    if (np == 0)
        {
        mlwrite("Not found");
        return (FALSE);
        }

    clp = curwp->w_dotp;
    cbo = curwp->w_doto;

    while (nextch(&clp, &cbo, &c))
        {
        if (u8_fold(c) != pc[0])
            continue;

        tlp = clp;
        tbo = cbo;
        for (k = 1; k < np; ++k)
            {
            if (nextch(&tlp, &tbo, &c2) == FALSE
            ||  u8_fold(c2) != pc[k])
                goto fail;
            }

        curwp->w_dotp  = tlp;
        curwp->w_doto  = tbo;
        curwp->w_flag |= WFMOVE;
        return (TRUE);
fail:;
        }

    mlwrite("Not found");
    return (FALSE);
    }

/*
 * Reverse search. Get a search string from the user, and search, starting at
 * "." and proceeding toward the front of the buffer. If found "." is left
 * pointing at the first character of the pattern. Bound to "C-R".
 */
backsearch(f, n)
    {
    LINE *clp;
    LINE *tlp;
    register LINE *matchp;
    int cbo;
    int tbo;
    register int matcho;
    int c;
    int c2;
    register int k;
    register int np;
    register int good;
    register int step;
    int pc[NPAT];
    register int s;

    if ((s = readpattern("Reverse search")) != TRUE)
        return (s);

    np = getpat(pc);
    if (np == 0)
        {
        mlwrite("Not found");
        return (FALSE);
        }

    matchp = NULL;
    matcho = 0;
    clp = lforw(curbp->b_linep);
    cbo = 0;

    for (;;)
        {
        if (curwp->w_dotp == curbp->b_linep) {
            if (clp == curbp->b_linep)
                break;
        } else if (clp == curwp->w_dotp) {
            if (cbo >= curwp->w_doto)
                break;
        } else if (clp == curbp->b_linep)
            break;

        if (cbo == llength(clp)) {
            clp = lforw(clp);
            cbo = 0;
            if (clp == curbp->b_linep)
                break;
            continue;
        }

        step = u8_dec(&clp->l_text[cbo], llength(clp) - cbo, &c);
        if (step <= 0)
            step = 1;

        if (u8_fold(c) == pc[0])
            {
            tlp = clp;
            tbo = cbo;
            c2 = c;
            step = u8_dec(&tlp->l_text[tbo], llength(tlp) - tbo, &c2);
            if (step <= 0)
                step = 1;
            tbo += step;

            good = TRUE;
            for (k = 1; k < np; ++k)
                {
                if (nextch(&tlp, &tbo, &c2) == FALSE
                ||  u8_fold(c2) != pc[k])
                    {
                    good = FALSE;
                    break;
                    }
                }
            if (good)
                {
                matchp = clp;
                matcho = cbo;
                }
            }

        step = u8_dec(&clp->l_text[cbo], llength(clp) - cbo, &c);
        if (step <= 0)
            step = 1;
        cbo += step;
        }

    if (matchp != NULL)
        {
        curwp->w_dotp  = matchp;
        curwp->w_doto  = matcho;
        curwp->w_flag |= WFMOVE;
        return (TRUE);
        }

    mlwrite("Not found");
    return (FALSE);
    }

/*
 * Read a pattern. Stash it in the external variable "pat". The "pat" is not
 * updated if the user types in an empty line. If the user typed an empty line,
 * and there is no old pattern, it is an error. Display the old pattern, in the
 * style of Jeff Lomicka. There is some do-it-yourself control expansion.
 */
readpattern(prompt)
    char *prompt;
    {
    register char *cp1;
    register char *cp2;
    int c;
    register int s;
    char tpat[NPAT+20];

    cp1 = &tpat[0];                     /* Copy prompt */
    cp2 = prompt;

    while ((c = *cp2++) != '\0')
        *cp1++ = c;

    if (pat[0] != '\0')                 /* Old pattern */
        {
        *cp1++ = ' ';
        *cp1++ = '[';
        cp2 = &pat[0];

        while ((c = (*cp2++) & 0xFF) != 0)
            {
            if (cp1 < &tpat[NPAT+20-6]) /* "??]: \0" */
                {
                if (c<0x20 || c==0x7F) {
                    *cp1++ = '^';
                    c ^= 0x40;
                    }
                else if (c == '%')      /* Map "%" to */
                    *cp1++ = c;         /* "%%". */

                *cp1++ = c;
                }
            }

        *cp1++ = ']';
        }

    *cp1++ = ':';                       /* Finish prompt */
    *cp1++ = ' ';
    *cp1++ = '\0';
    s = mlreply(tpat, tpat, NPAT);      /* Read pattern */

    if (s == TRUE)                      /* Specified */
        strcpy(pat, tpat);
    else if (s == FALSE && pat[0] != 0)         /* CR, but old one */
        s = TRUE;

    return (s);
    }
