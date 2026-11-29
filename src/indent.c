/*
 * C style automatic indentation, adapted from the uEmacs implementation.
 *
 * When a buffer is in C mode (BFCMODE) a newline copies the indentation of
 * the current line and adds one level after an opening brace or after a
 * control/type header ending in ")".  A closing brace is aligned with the
 * line that opened it, an opening brace typed on an auto-indented line
 * moves back to the header column, and a '#' typed after indentation is
 * moved to column zero.
 */

#include        <stdio.h>
#include        "ed.h"

extern  int     tabsize;
extern  int     getccol();
extern  int     backchar();
extern  int     backdel();
extern  int     tab();
extern  int     linsert();
extern  int     ldelete();
extern  int     lnewline();

/*
 * The number of columns one extra indentation level adds.  This mirrors
 * the tab command: real tabs use eight columns, and a non-zero tabsize
 * (four by default) means spaces up to the next multiple of that size.
 */
static int indwidth()
{
        return (TABW);
}

/*
 * The indentation column of a line, or -1 if the line is blank.
 */
static int line_indent(lp)
register LINE   *lp;
{
        register int    col;
        register int    i;
        register int    c;

        col = 0;
        for (i = 0; i < llength(lp); ++i) {
                c = lgetc(lp, i);
                if (c == ' ')
                        ++col;
                else if (c == '\t')
                        col = (col | TABMASK) + 1;
                else
                        return (col);
        }
        return (-1);
}

/*
 * The last non-blank character of a line, or '\n' if there is none.
 */
static int line_last_char(lp)
register LINE   *lp;
{
        register int    i;
        register int    c;

        i = llength(lp);
        while (i > 0) {
                c = lgetc(lp, --i);
                if (c != ' ' && c != '\t')
                        return (c);
        }
        return ('\n');
}

/*
 * Does this line look like the header of a type or control block: a type
 * or control word followed by parentheses?
 */
static int header_line(text, end)
char    *text;
int     end;
{
        static char *heads[] = {
                "auto", "bool", "char", "const", "double", "enum",
                "extern", "float", "for", "if", "inline", "int",
                "long", "register", "restrict", "short", "signed",
                "static", "struct", "switch", "typedef", "union",
                "unsigned", "void", "volatile", "while", "else",
                "size_t", "ssize_t", "catch"
        };
        int     s;
        int     e;
        int     p;
        int     i;
        int     n;

        s = 0;
        while (s < end && (text[s] == ' ' || text[s] == '\t'))
                ++s;
        e = s;
        while (e < end && (text[e] == '_'
        ||  (text[e] >= 'a' && text[e] <= 'z')
        ||  (text[e] >= 'A' && text[e] <= 'Z')
        ||  (text[e] >= '0' && text[e] <= '9')))
                ++e;
        if (e == s)
                return (FALSE);

        n = sizeof(heads) / sizeof(heads[0]);
        for (i = 0; i < n; ++i)
                if ((int) strlen(heads[i]) == e - s
                &&  strncmp(text + s, heads[i], e - s) == 0)
                        break;
        if (i == n)
                return (FALSE);

        p = end;
        while (p > s && (text[p - 1] == ' ' || text[p - 1] == '\t'))
                --p;
        return (p > s && text[p - 1] == ')');
}

/*
 * Delete the white space at the beginning of the current line.
 */
static void del_indent()
{
        register int    c;

        curwp->w_doto = 0;
        while (curwp->w_doto < llength(curwp->w_dotp)) {
                c = lgetc(curwp->w_dotp, curwp->w_doto);
                if (c != ' ' && c != '\t')
                        break;
                if (ldelete(1, FALSE) == FALSE)
                        break;
        }
}

/*
 * Insert a newline and the indentation appropriate for C.  This is the
 * "newline and indent" used by both C-M and C-J in C mode.
 */
int cinsert()
{
        register char   *cptr;
        register int    end;
        register int    p;
        register int    i;
        register int    col;
        register int    dst;
        register int    src;
        int             bracef;         /* Line ends in '{'.            */
        int             parenf;         /* Header ends in ')'.          */
        int             pair;           /* Between an empty "{}".       */
        int             ts;
        char            ichar[NLINE];   /* Saved indentation, in spaces */

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        cptr = &curwp->w_dotp->l_text[0];
        end  = curwp->w_doto;

        p = end;
        while (p > 0 && (cptr[p - 1] == ' ' || cptr[p - 1] == '\t'))
                --p;
        bracef = (p > 0 && cptr[p - 1] == '{');
        parenf = header_line(cptr, end);
        pair   = bracef && end < llength(curwp->w_dotp)
              && lgetc(curwp->w_dotp, end) == '}';

        /*
         * Save the indentation of the previous line as spaces, so that a
         * later change of tab size cannot change the meaning of the text.
         */
        ts  = indwidth();
        col = 0;
        dst = 0;
        src = 0;
        while (src < end && dst < NLINE - 1
        &&  (cptr[src] == ' ' || cptr[src] == '\t')) {
                if (cptr[src] == ' ') {
                        ichar[dst++] = ' ';
                        ++col;
                } else {
                        do {
                                ichar[dst++] = ' ';
                                ++col;
                        } while ((col % ts) != 0 && dst < NLINE - 1);
                }
                ++src;
        }
        ichar[dst] = 0;

        if (lnewline() == FALSE)
                return (FALSE);

        for (i = 0; i < dst; ++i)
                if (linsert(1, (unsigned char) ichar[i]) == FALSE)
                        return (FALSE);

        /*
         * One more level for a brace or a control header, except between
         * an empty pair.  There the closing brace stays at the current
         * indentation and the user can press Enter at the opening brace
         * to indent the body.
         */
        if ((bracef || parenf) && !pair)
                if (tab(FALSE, 1) == FALSE)
                        return (FALSE);

        return (TRUE);
}

/*
 * Insert a '{' typed on a line that only has indentation.  If the
 * indentation was just added for a block header, put the brace back at
 * the header's own column.
 */
int insopenbrace(n, c)
int     n;
int     c;
{
        register LINE   *prev;
        register int    cur;
        register int    prevcol;
        register int    i;
        register int    ch;

        for (i = 0; i < llength(curwp->w_dotp); ++i) {
                ch = lgetc(curwp->w_dotp, i);
                if (ch != ' ' && ch != '\t')
                        return (linsert(n, c));
        }

        cur = getccol(FALSE);
        prev = lback(curwp->w_dotp);
        while (prev != curbp->b_linep && line_indent(prev) < 0)
                prev = lback(prev);
        if (prev == curbp->b_linep)
                return (linsert(n, c));

        prevcol = line_indent(prev);
        if (line_last_char(prev) == '{'
        ||  cur != prevcol + indwidth())
                return (linsert(n, c));

        del_indent();
        if (prevcol > 0 && linsert(prevcol, ' ') == FALSE)
                return (FALSE);
        return (linsert(n, c));
}

/*
 * Insert a closing brace, aligned with the line holding the matching
 * opening brace.
 */
int insbrace(n, c)
int     n;
int     c;
{
        register LINE   *oldlp;
        register LINE   *matchlp;
        register int    oldoff;
        register int    ch;
        register int    oc;
        register int    i;
        register int    count;
        register int    target;
        register int    need;

        if (curwp->w_doto != 0) {
                for (i = curwp->w_doto - 1; i >= 0; --i) {
                        ch = lgetc(curwp->w_dotp, i);
                        if (ch != ' ' && ch != '\t')
                                return (linsert(n, c));
                }
        }

        if (c == '}')
                oc = '{';
        else if (c == ']')
                oc = '[';
        else if (c == ')')
                oc = '(';
        else
                return (FALSE);

        oldlp = curwp->w_dotp;
        oldoff = curwp->w_doto;
        matchlp = NULL;

        count = 1;
        backchar(FALSE, 1);
        while (count > 0) {
                if (curwp->w_doto == llength(curwp->w_dotp))
                        ch = '\n';
                else
                        ch = lgetc(curwp->w_dotp, curwp->w_doto);

                if (ch == c)
                        ++count;
                if (ch == oc) {
                        --count;
                        if (count == 0) {
                                matchlp = curwp->w_dotp;
                                break;
                        }
                }
                if (backchar(FALSE, 1) == FALSE)
                        break;
        }

        if (count != 0 || matchlp == NULL) {   /* No match.            */
                curwp->w_dotp = oldlp;
                curwp->w_doto = oldoff;
                return (linsert(n, c));
        }

        target = line_indent(matchlp);
        if (target < 0)
                target = 0;

        curwp->w_dotp = oldlp;
        curwp->w_doto = oldoff;

        while (getccol(FALSE) > target)
                if (backdel(FALSE, 1) == FALSE)
                        break;

        while (getccol(FALSE) < target) {
                need = target - getccol(FALSE);
                if (need >= TABW) {
                        if (linsert(1, '\t') == FALSE)
                                return (FALSE);
                } else {
                        if (linsert(need, ' ') == FALSE)
                                return (FALSE);
                }
        }

        return (linsert(n, c));
}

/*
 * Insert a '#' at column zero.  A preprocessor directive typed after
 * automatic indentation should not carry that indentation.
 */
int inspound()
{
        register int    i;
        register int    ch;
        register int    len;

        if (curwp->w_doto == 0)
                return (linsert(1, '#'));

        for (i = curwp->w_doto - 1; i >= 0; --i) {
                ch = lgetc(curwp->w_dotp, i);
                if (ch != ' ' && ch != '\t')
                        return (linsert(1, '#'));
        }

        len = curwp->w_doto;
        curwp->w_doto = 0;
        if (ldelete(len, FALSE) == FALSE)
                return (FALSE);
        return (linsert(1, '#'));
}
