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
    int     left;
    int     cp;
    int     step;
    int     n;

    p = pat;
    left = (int) strlen(pat);
    n = 0;
    while (left > 0 && n < NPAT) {
        step = u8_dec(p, left, &cp);
        if (step <= 0)
            step = 1;
        pcp[n++] = u8_fold(cp);
        p += step;
        left -= step;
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

/* See if pattern pc matches at lp, off; return the position after it. */
static int match_at(lp, off, pc, np, endp, endo)
LINE    *lp;
int     off;
int     *pc;
int     np;
LINE    **endp;
int     *endo;
{
    LINE    *tlp;
    int     tbo;
    int     c;
    int     k;

    tlp = lp;
    tbo = off;
    if (nextch(&tlp, &tbo, &c) == FALSE || u8_fold(c) != pc[0])
        return (FALSE);
    for (k = 1; k < np; ++k) {
        if (nextch(&tlp, &tbo, &c) == FALSE || u8_fold(c) != pc[k])
            return (FALSE);
    }
    *endp = tlp;
    *endo = tbo;
    return (TRUE);
}

/*
 * Search forward from startp, starto.  With use_limit, stop at limitp, limito.
 */
static int forw_pass(startp, starto, limitp, limito, use_limit, pc, np,
                     endp, endo)
LINE    *startp;
int     starto;
LINE    *limitp;
int     limito;
int     use_limit;
int     *pc;
int     np;
LINE    **endp;
int     *endo;
{
    LINE    *clp;
    int     cbo;
    int     c;

    clp = startp;
    cbo = starto;
    for (;;) {
        if (clp == curbp->b_linep)
            return (FALSE);
        if (use_limit && clp == limitp && cbo >= limito)
            return (FALSE);
        if (match_at(clp, cbo, pc, np, endp, endo))
            return (TRUE);
        if (nextch(&clp, &cbo, &c) == FALSE)
            return (FALSE);
    }
}

/* Remember the last match in the range; reverse search needs its start. */
static int back_pass(startp, starto, limitp, limito, use_limit, pc, np,
                     matchp, matcho)
LINE    *startp;
int     starto;
LINE    *limitp;
int     limito;
int     use_limit;
int     *pc;
int     np;
LINE    **matchp;
int     *matcho;
{
    LINE    *clp;
    LINE    *mlp;
    LINE    *elp;
    int     cbo;
    int     mo;
    int     elo;
    int     len;

    clp = startp;
    cbo = starto;
    mlp = NULL;
    mo = 0;
    for (;;) {
        if (clp == curbp->b_linep)
            break;
        if (use_limit && clp == limitp && cbo >= limito)
            break;
        len = llength(clp);
        if (cbo >= len) {
            clp = lforw(clp);
            cbo = 0;
            continue;
        }
        if (match_at(clp, cbo, pc, np, &elp, &elo)) {
            mlp = clp;
            mo = cbo;
        }
        cbo = u8_next(&clp->l_text[0], cbo, len);
    }
    if (mlp != NULL) {
        *matchp = mlp;
        *matcho = mo;
        return (TRUE);
    }
    return (FALSE);
}

/*
 * Search forward. Get a search string from the user, and search, beginning at
 * ".", for the string. If found, reset the "." to be just after the match
 * string, and [perhaps] repaint the display. Bound to "C-S".
 */
forwsearch(f, n)
    {
    register LINE *origp;
    LINE *elp;
    int origo;
    int elo;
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

    origp = curwp->w_dotp;
    origo = curwp->w_doto;

    if (forw_pass(origp, origo, NULL, 0, FALSE, pc, np, &elp, &elo))
        {
        curwp->w_dotp  = elp;
        curwp->w_doto  = elo;
        curwp->w_flag |= WFMOVE;
        return (TRUE);
        }

    /* Wrap around and search from the top up to where we started. */
    if (forw_pass(lforw(curbp->b_linep), 0, origp, origo, TRUE,
                  pc, np, &elp, &elo))
        {
        curwp->w_dotp  = elp;
        curwp->w_doto  = elo;
        curwp->w_flag |= WFMOVE;
        mlwrite("Search wrapped");
        return (TRUE);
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
    register LINE *origp;
    LINE *matchp;
    int origo;
    int matcho;
    register int np;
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

    origp = curwp->w_dotp;
    origo = curwp->w_doto;

    if (back_pass(lforw(curbp->b_linep), 0, origp, origo, TRUE,
                  pc, np, &matchp, &matcho))
        {
        curwp->w_dotp  = matchp;
        curwp->w_doto  = matcho;
        curwp->w_flag |= WFMOVE;
        return (TRUE);
        }

    /* No earlier match: wrap and take the last match after the start. */
    if (back_pass(origp, origo, NULL, 0, FALSE,
                  pc, np, &matchp, &matcho))
        {
        curwp->w_dotp  = matchp;
        curwp->w_doto  = matcho;
        curwp->w_flag |= WFMOVE;
        mlwrite("Search wrapped");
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
