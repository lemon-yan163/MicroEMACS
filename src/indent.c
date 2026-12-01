/*
 * Automatic indentation for several kinds of source files.
 *
 * The indentation mode is chosen from the file name (see indent_mode_name
 * in file.c) and kept in BUFFER.b_imode.  C and the brace based languages
 * use the uEmacs C rules: a newline copies the indentation of the current
 * line and adds one level after an opening brace or a control header.
 * Python indents after a line ending in ':', HTML/XML indents inside an
 * unclosed element, and shell scripts indent after then/do/else/{/( and
 * align closing braces and keywords.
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
 * The column of the leading white space of a line.  Unlike line_indent
 * this also returns a useful value when the line is entirely blank, so
 * that pressing Enter on an indented empty line keeps its indentation.
 */
static int line_white_col(lp)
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
                        break;
        }
        return (col);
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
 * Offset of the first non-blank character, or -1 if the line is blank.
 */
static int line_first_nonblank(lp)
register LINE   *lp;
{
        register int    i;
        register int    c;

        for (i = 0; i < llength(lp); ++i) {
                c = lgetc(lp, i);
                if (c != ' ' && c != '\t')
                        return (i);
        }
        return (-1);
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
 * Replace the indentation of the current line with "col" columns.  Real
 * tabs are used only when the user has selected them; the default is
 * spaces, which keeps Python and markup files free of mixed tabs.
 */
static int insert_indent(col)
int     col;
{
        if (col < 0)
                col = 0;

        del_indent();
        if (tabsize == 0) {
                while (col >= 8) {
                        if (linsert(1, '\t') == FALSE)
                                return (FALSE);
                        col -= 8;
                }
        }
        while (col-- > 0)
                if (linsert(1, ' ') == FALSE)
                        return (FALSE);
        return (TRUE);
}

/*
 * Change the indentation of the current line, keeping the text after the
 * indentation and the cursor in the same logical place.
 */
static int reindent(col)
int     col;
{
        register LINE   *lp;
        register int    tail;

        lp = curwp->w_dotp;
        tail = llength(lp) - curwp->w_doto;
        if (tail < 0)
                tail = 0;
        if (insert_indent(col) == FALSE)
                return (FALSE);
        curwp->w_doto = llength(lp) - tail;
        if (curwp->w_doto < 0)
                curwp->w_doto = 0;
        if (curwp->w_doto > llength(lp))
                curwp->w_doto = llength(lp);
        return (TRUE);
}

/*
 * Insert a newline and then the requested indentation.
 */
static int newline_indent(col)
int     col;
{
        if (lnewline() == FALSE)
                return (FALSE);
        return (insert_indent(col));
}

/*
 * Is this a character that can appear in a keyword or identifier?
 */
static int word_char(c)
int     c;
{
        return ((c >= 'a' && c <= 'z')
        ||      (c >= 'A' && c <= 'Z')
        ||      (c >= '0' && c <= '9')
        ||      c == '_');
}

/*
 * Does the text end in the given word?  Trailing blanks and semicolons are
 * ignored, so "if x; then" ends in "then".
 */
static int ends_with_word(text, end, word)
char    *text;
int     end;
char    *word;
{
        int     b;
        int     e;
        int     n;

        e = end;
        while (e > 0 && (text[e - 1] == ' '
        ||               text[e - 1] == '\t'
        ||               text[e - 1] == ';'))
                --e;
        b = e;
        while (b > 0 && word_char(text[b - 1]))
                --b;
        n = e - b;
        if (n <= 0 || n != (int) strlen(word))
                return (FALSE);
        return (strncmp(text + b, word, n) == 0);
}

/*
 * Is the first word of the text the given word?
 */
static int first_word_is(text, end, word)
char    *text;
int     end;
char    *word;
{
        int     i;
        int     n;

        i = 0;
        while (i < end && (text[i] == ' ' || text[i] == '\t'))
                ++i;
        n = strlen(word);
        if (i + n > end)
                return (FALSE);
        if (strncmp(text + i, word, n) != 0)
                return (FALSE);
        return (i + n == end || !word_char(text[i + n]));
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
                "size_t", "ssize_t", "catch", "try",
                "public", "private", "protected", "abstract", "final",
                "virtual", "override", "class", "interface", "record",
                "function", "func", "fn", "def", "lambda", "async",
                "await", "namespace", "module", "impl", "trait", "match",
                "package", "using", "import", "export"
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
 * Insert a newline and the indentation appropriate for C.  This is the
 * "newline and indent" used by both C-M and C-J in C mode.
 */
static int cinsert()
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
static int insopenbrace(n, c)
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
static int insbrace(n, c)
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
static int inspound()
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

/*
 * Does the line, up to "end", end in a colon and therefore open a new
 * Python block?  Comment-only lines are ignored.
 */
static int py_header_line(text, end)
char    *text;
int     end;
{
        int     p;
        int     s;

        p = end;
        while (p > 0 && (text[p - 1] == ' ' || text[p - 1] == '\t'))
                --p;
        if (p == 0 || text[p - 1] != ':')
                return (FALSE);
        s = 0;
        while (s < end && (text[s] == ' ' || text[s] == '\t'))
                ++s;
        return (s >= end || text[s] != '#');
}

/*
 * Newline with Python indentation: copy the current indentation and add
 * one level after a block header.
 */
static int pyinsert()
{
        register char   *cptr;
        int             end;
        int             col;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        cptr = &curwp->w_dotp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(curwp->w_dotp);
        if (py_header_line(cptr, end))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * A colon was just typed.  Lines that continue a block (else, elif,
 * except, finally, case) should line up one level to the left.
 */
static void pydedent()
{
        static char *words[] = {
                "else", "elif", "except", "finally", "case", NULL
        };
        register LINE   *lp;
        register char   *text;
        int             first;
        int             e;
        int             n;
        int             i;
        int             col;

        lp = curwp->w_dotp;
        text = &lp->l_text[0];
        first = line_first_nonblank(lp);
        if (first < 0)
                return;

        e = first;
        while (e < llength(lp) && word_char(text[e]))
                ++e;
        n = e - first;
        if (n <= 0)
                return;

        for (i = 0; words[i] != NULL; ++i)
                if ((int) strlen(words[i]) == n
                &&  strncmp(text + first, words[i], n) == 0)
                        break;
        if (words[i] == NULL)
                return;

        while (e < llength(lp)) {
                if (text[e] == '#')
                        return;
                if (text[e] == ':')
                        break;
                ++e;
        }
        if (e >= llength(lp))
                return;

        col = line_indent(lp);
        if (col >= indwidth())
                reindent(col - indwidth());
}

/*
 * Is "name" one of the HTML elements that never has a closing tag?
 */
static int void_tag(name)
char    *name;
{
        static char *tags[] = {
                "area", "base", "br", "col", "command", "embed", "hr",
                "img", "input", "keygen", "link", "meta", "param",
                "source", "track", "wbr", NULL
        };
        int     i;
        int     ca;
        int     cb;
        char    *a;
        char    *b;

        for (i = 0; tags[i] != NULL; ++i) {
                a = name;
                b = tags[i];
                while (*a != 0 && *b != 0) {
                        ca = (unsigned char) *a++;
                        cb = (unsigned char) *b++;
                        if (ca >= 'A' && ca <= 'Z')
                                ca += 'a' - 'A';
                        if (ca != cb)
                                break;
                }
                if (*a == 0 && *b == 0)
                        return (TRUE);
        }
        return (FALSE);
}

/*
 * Does the line, up to "end", end with an opening HTML/XML element that
 * has not been closed on the same line?
 */
static int markup_opens(text, end)
char    *text;
int     end;
{
        int     p;
        int     q;
        int     r;
        int     s;
        int     n;
        char    name[32];

        p = end;
        while (p > 0 && (text[p - 1] == ' ' || text[p - 1] == '\t'))
                --p;
        if (p < 2 || text[p - 1] != '>')
                return (FALSE);

        q = p - 2;
        while (q >= 0 && text[q] != '<')
                --q;
        if (q < 0)
                return (FALSE);

        r = q + 1;
        while (r < p - 1 && (text[r] == ' ' || text[r] == '\t'))
                ++r;
        if (r >= p - 1)
                return (FALSE);
        if (text[r] == '/' || text[r] == '!' || text[r] == '?')
                return (FALSE);

        s = p - 2;
        while (s > r && (text[s] == ' ' || text[s] == '\t'))
                --s;
        if (text[s] == '/')
                return (FALSE);

        n = 0;
        while (r < p - 1 && n < (int) sizeof(name) - 1
        &&  (word_char(text[r])
        ||  text[r] == '-'
        ||  text[r] == ':'
        ||  text[r] == '.'))
                name[n++] = text[r++];
        name[n] = 0;
        if (n == 0)
                return (FALSE);

        return (!void_tag(name));
}

/*
 * Newline with HTML/XML indentation: add one level inside an unclosed
 * element.
 */
static int markupinsert()
{
        int     col;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        col = line_white_col(curwp->w_dotp);
        if (markup_opens(&curwp->w_dotp->l_text[0], curwp->w_doto))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * A '>' was typed.  A line beginning with a closing tag moves back one
 * level, so "</div>" lines up with the opening element.
 */
static int markupgt()
{
        register LINE   *lp;
        int             first;
        int             col;

        if (linsert(1, '>') == FALSE)
                return (FALSE);

        lp = curwp->w_dotp;
        first = line_first_nonblank(lp);
        if (first < 0 || first + 1 >= llength(lp))
                return (TRUE);
        if (lgetc(lp, first) != '<' || lgetc(lp, first + 1) != '/')
                return (TRUE);

        col = line_indent(lp);
        if (col >= indwidth())
                return (reindent(col - indwidth()));
        return (TRUE);
}

/*
 * Does the line, up to "end", open a shell block?  This covers "then",
 * "do", "else", "case ... in", a case branch ending in ')', a function
 * body "{" and a plain "(".
 */
static int sh_opens(text, end)
char    *text;
int     end;
{
        int     i;
        int     p;

        p = end;
        while (p > 0 && (text[p - 1] == ' ' || text[p - 1] == '\t'))
                --p;
        if (p == 0)
                return (FALSE);
        if (text[p - 1] == '{' || text[p - 1] == '(')
                return (TRUE);
        if (text[p - 1] == ')') {
                /*
                 * A case pattern ends in ')'; a command substitution or
                 * function call has a matching '(' and does not open a
                 * block.
                 */
                for (i = 0; i < p; ++i)
                        if (text[i] == '(')
                                return (FALSE);
                return (TRUE);
        }
        if (ends_with_word(text, p, "then")
        ||  ends_with_word(text, p, "do")
        ||  ends_with_word(text, p, "else"))
                return (TRUE);
        if (ends_with_word(text, p, "in"))
                return (first_word_is(text, p, "for")
                ||      first_word_is(text, p, "case")
                ||      first_word_is(text, p, "select"));
        return (FALSE);
}

/*
 * Newline with shell indentation.
 */
static int shinsert()
{
        register char   *text;
        int             end;
        int             col;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        text = &curwp->w_dotp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(curwp->w_dotp);

        /*
         * A ";;" ends one branch of a case statement; the next pattern
         * goes back to the indentation of the branch labels.
         */
        if (end >= 2 && text[end - 1] == ';' && text[end - 2] == ';'
        &&  col >= indwidth())
                col -= indwidth();
        else if (sh_opens(text, end))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * Is the whole line just one of the words that closes a shell block?
 */
static int sh_closes_word(lp)
register LINE   *lp;
{
        register char   *text;
        int             first;
        int             e;
        int             i;
        int             n;

        text = &lp->l_text[0];
        first = line_first_nonblank(lp);
        if (first < 0)
                return (FALSE);

        e = llength(lp);
        while (e > first && (text[e - 1] == ' ' || text[e - 1] == '\t'))
                --e;
        for (i = first; i < e; ++i)
                if (!word_char(text[i]))
                        return (FALSE);

        n = e - first;
        if (n == 2 && strncmp(text + first, "fi", 2) == 0)
                return (TRUE);
        if (n == 4 && strncmp(text + first, "done", 4) == 0)
                return (TRUE);
        if (n == 4 && strncmp(text + first, "esac", 4) == 0)
                return (TRUE);
        if (n == 4 && strncmp(text + first, "else", 4) == 0)
                return (TRUE);
        if (n == 4 && strncmp(text + first, "elif", 4) == 0)
                return (TRUE);
        return (FALSE);
}

/*
 * The user just typed a letter.  If the line has become "fi", "done",
 * "esac", "else" or "elif", move it one level to the left.
 */
static void shfixword()
{
        register LINE   *lp;
        int             col;

        lp = curwp->w_dotp;
        if (sh_closes_word(lp) == FALSE)
                return;
        col = line_indent(lp);
        if (col >= indwidth())
                reindent(col - indwidth());
}

/*
 * Insert a newline with the indentation rules of the current mode.
 */
int autoindent()
{
        switch (curbp->b_imode) {
        case IM_C:
                return (cinsert());
        case IM_PYTHON:
                return (pyinsert());
        case IM_MARKUP:
                return (markupinsert());
        case IM_SHELL:
                return (shinsert());
        }
        return (FALSE);
}

/*
 * Insert a self-inserting character, applying the special rules of the
 * current mode.  This is the hook used by the main loop.
 */
int autoinsert(c, n)
int     c;
int     n;
{
        int     s;

        if (n <= 0)
                return (n < 0 ? FALSE : TRUE);
        if (n != 1)
                return (linsert(n, c));

        switch (curbp->b_imode) {
        case IM_C:
                if (c == '}')
                        return (insbrace(1, c));
                if (c == '{')
                        return (insopenbrace(1, c));
                if (c == '#')
                        return (inspound());
                break;
        case IM_PYTHON:
                if (c == ':') {
                        s = linsert(1, c);
                        if (s != FALSE)
                                pydedent();
                        return (s);
                }
                break;
        case IM_MARKUP:
                if (c == '>')
                        return (markupgt());
                break;
        case IM_SHELL:
                if (c == '}' || c == ')')
                        return (insbrace(1, c));
                if (word_char(c)) {
                        s = linsert(1, c);
                        if (s != FALSE)
                                shfixword();
                        return (s);
                }
                break;
        }
        return (linsert(n, c));
}
