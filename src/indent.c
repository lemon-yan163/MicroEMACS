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
#include        "syntax.h"

extern  int     tabsize;
extern  int     getccol();
extern  int     backchar();
extern  int     backdel();
extern  int     tab();
extern  int     linsert();
extern  int     ldelete();
extern  int     lnewline();

/*
 * Tokenize one line using the shared syntax analyser, with the lexical state
 * carried in from all preceding lines (so block comments and multi-line
 * strings are handled correctly).
 */
static int line_tokens(lp, off, toks, ntok)
register LINE   *lp;
int             off;
SYN_TOKEN       *toks;
int             *ntok;
{
        return (syntax_line_tokens(curbp, curbp->b_imode, lp, off,
                    toks, SYN_MAX_TOK, ntok));
}

static int toks_net_open(text, toks, ntok)
char            *text;
SYN_TOKEN       *toks;
int             ntok;
{
        int     i;
        int     ch;
        int     depth;

        depth = 0;
        for (i = 0; i < ntok; ++i) {
                if (toks[i].kind != SYN_PUNCT)
                        continue;
                ch = (unsigned char) text[toks[i].start];
                if (ch == '(' || ch == '[' || ch == '{')
                        ++depth;
                else if (ch == ')' || ch == ']' || ch == '}')
                        if (depth > 0)
                                --depth;
        }
        return (depth);
}

static int tok_last_is(text, toks, ntok, c)
char            *text;
SYN_TOKEN       *toks;
int             ntok;
int             c;
{
        return (ntok > 0
             && syntax_token_is_punct(&toks[ntok - 1], text, c));
}

static int toks_first_is(text, toks, ntok, word)
char            *text;
SYN_TOKEN       *toks;
int             ntok;
char            *word;
{
        return (ntok > 0 && syntax_token_is_word(&toks[0], text, word));
}

static int toks_has(text, toks, ntok, word)
char            *text;
SYN_TOKEN       *toks;
int             ntok;
char            *word;
{
        int     i;

        for (i = 0; i < ntok; ++i)
                if (syntax_token_is_word(&toks[i], text, word))
                        return (TRUE);
        return (FALSE);
}

static int toks_last_is_word(text, toks, ntok, word)
char            *text;
SYN_TOKEN       *toks;
int             ntok;
char            *word;
{
        return (ntok > 0
             && syntax_token_is_word(&toks[ntok - 1], text, word));
}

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
 * Net number of unclosed brackets in text[0..end), ignoring quoted strings
 * and line or block comments.  This is used to keep continuation lines
 * indented for C-like languages, Python, YAML and Lua.
 */
static int net_open(text, end)
char    *text;
int     end;
{
        int     i;
        int     c;
        int     depth;
        int     quote;

        depth = 0;
        quote = 0;
        for (i = 0; i < end; ++i) {
                c = (unsigned char) text[i];
                if (quote != 0) {
                        if (c == '\\' && i + 1 < end) {
                                ++i;
                                continue;
                        }
                        if (c == quote)
                                quote = 0;
                        continue;
                }
                if (c == '"' || c == '\'' || c == '`') {
                        quote = c;
                        continue;
                }
                if (c == '/' && i + 1 < end && text[i + 1] == '/')
                        break;
                if (c == '/' && i + 1 < end && text[i + 1] == '*') {
                        i += 2;
                        while (i + 1 < end
                        &&  !(text[i] == '*' && text[i + 1] == '/'))
                                ++i;
                        ++i;
                        continue;
                }
                if (c == '(' || c == '[' || c == '{')
                        ++depth;
                else if (c == ')' || c == ']' || c == '}') {
                        if (depth > 0)
                                --depth;
                }
        }
        return (depth);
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
 * Does the text contain the word "word" as a whole word?
 */
static int has_word(text, end, word)
char    *text;
int     end;
char    *word;
{
        int     i;
        int     n;

        n = strlen(word);
        for (i = 0; i + n <= end; ++i) {
                if ((i == 0 || !word_char(text[i - 1]))
                &&  strncmp(text + i, word, n) == 0
                &&  (i + n == end || !word_char(text[i + n])))
                        return (TRUE);
        }
        return (FALSE);
}

/*
 * Does the line end with a word that opens a block without braces,
 * such as "else" or "do"?
 */
static int keyword_opens(text, end)
char    *text;
int     end;
{
        static char *words[] = {
                "else", "do", "try", "finally", "repeat", "loop", "then",
                NULL
        };
        int     i;

        for (i = 0; words[i] != NULL; ++i)
                if (ends_with_word(text, end, words[i]) == TRUE)
                        return (TRUE);
        return (FALSE);
}

/*
 * Does this line look like the header of a type or control block: a type
 * or control word followed by a parenthesised condition?
 */
static int header_line_tok(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        static char *heads[] = {
                "auto", "bool", "char", "const", "double", "enum",
                "extern", "float", "for", "foreach", "if", "inline", "int",
                "long", "register", "restrict", "short", "signed",
                "static", "struct", "switch", "typedef", "union",
                "unsigned", "void", "volatile", "while", "else", "do",
                "size_t", "ssize_t", "catch", "try", "finally",
                "public", "private", "protected", "abstract", "final",
                "virtual", "override", "class", "interface", "record",
                "function", "func", "fn", "def", "lambda", "async",
                "await", "namespace", "module", "impl", "trait", "match",
                "package", "using", "import", "export", "pub", "unsafe",
                "where", "with", "synchronized", "loop", "unless", "until",
                "defer"
        };
        int     i;
        int     n;
        int     len;

        if (ntok < 2 || toks[0].kind != SYN_WORD)
                return (FALSE);
        if (!syntax_token_is_punct(&toks[ntok - 1], text, ')'))
                return (FALSE);
        len = toks[0].end - toks[0].start;
        n = sizeof(heads) / sizeof(heads[0]);
        for (i = 0; i < n; ++i)
                if ((int) strlen(heads[i]) == len
                &&  strncmp(text + toks[0].start, heads[i], len) == 0)
                        return (TRUE);
        return (FALSE);
}

/*
 * Is this line a switch case label ending in ':'?  The statements below a
 * case label are indented one more level.
 */
static int c_case_label(text, end)
char    *text;
int     end;
{
        int     p;

        p = end;
        while (p > 0 && (text[p - 1] == ' ' || text[p - 1] == '\t'))
                --p;
        if (p == 0 || text[p - 1] != ':')
                return (FALSE);
        return (first_word_is(text, p, "case")
        ||      first_word_is(text, p, "default"));
}

/*
 * Should the current C-like line be moved one level to the left because it
 * starts with a closing or continuation keyword?  This is done when Enter
 * is pressed, so typing an ordinary word that merely begins with those
 * letters never moves the line prematurely.
 */
static int c_dedent_line(lp, text, end)
register LINE   *lp;
char    *text;
int     end;
{
        register LINE   *prev;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             col;
        int             prevcol;
        int             hit;

        line_tokens(lp, end, toks, &ntok);
        if (ntok < 1 || toks[0].kind != SYN_WORD)
                return (FALSE);
        hit = (syntax_token_is_word(&toks[0], text, "else")
            || syntax_token_is_word(&toks[0], text, "catch")
            || syntax_token_is_word(&toks[0], text, "finally")
            || syntax_token_is_word(&toks[0], text, "case")
            || syntax_token_is_word(&toks[0], text, "default"));
        if (!hit)
                return (FALSE);
        col = line_white_col(lp);
        if (col < indwidth())
                return (FALSE);
        prev = lback(lp);
        while (prev != curbp->b_linep && line_indent(prev) < 0)
                prev = lback(prev);
        if (prev == curbp->b_linep)
                return (FALSE);
        prevcol = line_indent(prev);
        return (prevcol >= col);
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
        int             contf;          /* Unclosed bracket or operator. */
        int             keywordf;       /* Else/do/try without braces.  */
        int             colonf;         /* Switch case label.           */
        int             pair;           /* Between an empty "{}".       */
        int             over;
        int             ts;
        char            ichar[NLINE];   /* Saved indentation, in spaces */
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        cptr = &curwp->w_dotp->l_text[0];
        end  = curwp->w_doto;

        if (c_dedent_line(curwp->w_dotp, cptr, end)) {
                col = line_white_col(curwp->w_dotp);
                if (col >= indwidth())
                        reindent(col - indwidth());
                cptr = &curwp->w_dotp->l_text[0];
                end  = curwp->w_doto;
        }

        line_tokens(curwp->w_dotp, end, toks, &ntok);
        p = end;
        while (p > 0 && (cptr[p - 1] == ' ' || cptr[p - 1] == '\t'))
                --p;
        bracef = tok_last_is(cptr, toks, ntok, '{');
        parenf = header_line_tok(cptr, toks, ntok);
        contf = (bracef == FALSE && parenf == FALSE
              && (toks_net_open(cptr, toks, ntok) > 0
              ||  (ntok > 0 && toks[ntok - 1].kind == SYN_PUNCT
              &&  (cptr[toks[ntok - 1].start] == '='
                || cptr[toks[ntok - 1].start] == '+'
                || cptr[toks[ntok - 1].start] == '-'
                || cptr[toks[ntok - 1].start] == '&'
                || cptr[toks[ntok - 1].start] == '|'
                || cptr[toks[ntok - 1].start] == '?'))));
        keywordf = FALSE;
        if (bracef == FALSE && parenf == FALSE && ntok > 0
        &&  toks[ntok - 1].kind == SYN_WORD) {
                static char *kws[] = {
                        "else", "do", "try", "finally", "repeat", "loop",
                        "then", NULL
                };
                int     kw;
                int     wl;

                wl = toks[ntok - 1].end - toks[ntok - 1].start;
                for (kw = 0; kws[kw] != NULL; ++kw)
                        if ((int) strlen(kws[kw]) == wl
                        &&  strncmp(cptr + toks[ntok - 1].start,
                                    kws[kw], wl) == 0)
                                keywordf = TRUE;
        }
        colonf = (ntok >= 2 && toks[0].kind == SYN_WORD
               && (syntax_token_is_word(&toks[0], cptr, "case")
               ||  syntax_token_is_word(&toks[0], cptr, "default"))
               && tok_last_is(cptr, toks, ntok, ':'));
        pair   = bracef && end < llength(curwp->w_dotp)
              && lgetc(curwp->w_dotp, end) == '}';

        /*
         * If this line closes a bracket opened on an earlier line, the
         * syntax parser knows the exact indentation to return to.
         */
        over = -1;
        if (!bracef && !parenf && !keywordf && !colonf)
                over = syntax_indent_after(curbp, curbp->b_imode,
                                           curwp->w_dotp, end);
        if (over >= 0) {
                if (lnewline() == FALSE)
                        return (FALSE);
                return (insert_indent(over));
        }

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
        if ((bracef || parenf || contf || keywordf || colonf) && !pair)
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
        LINE            *matchlp;
        register int    oldoff;
        int             matchoff;
        register int    ch;
        register int    i;
        register int    target;
        register int    need;

        if (curwp->w_doto != 0) {
                for (i = curwp->w_doto - 1; i >= 0; --i) {
                        ch = lgetc(curwp->w_dotp, i);
                        if (ch != ' ' && ch != '\t')
                                return (linsert(n, c));
                }
        }

        if (c != '}' && c != ']' && c != ')')
                return (FALSE);

        oldlp = curwp->w_dotp;
        oldoff = curwp->w_doto;
        matchlp = NULL;
        matchoff = 0;
        if (syntax_find_open(curbp, curbp->b_imode, oldlp, oldoff,
                             c, &matchlp, &matchoff) == FALSE
        ||  matchlp == NULL)
                return (linsert(n, c));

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
 * Scan the significant part of a Python line, ignoring comments and quoted
 * strings.  Store the last non-blank character and the bracket depth.
 */
static void py_line_info(text, end, lastp, depthp)
char    *text;
int     end;
int     *lastp;
int     *depthp;
{
        int     i;
        int     c;
        int     quote;
        int     last;
        int     depth;

        quote = 0;
        last = 0;
        depth = 0;
        for (i = 0; i < end; ++i) {
                c = (unsigned char) text[i];
                if (quote != 0) {
                        if (c == '\\' && i + 1 < end) {
                                ++i;
                                continue;
                        }
                        if (c == quote)
                                quote = 0;
                        continue;
                }
                if (c == '#')
                        break;
                if (c == '"' || c == '\'' || c == '`') {
                        quote = c;
                        continue;
                }
                if (c == ' ' || c == '\t' || c == '\r')
                        continue;
                last = c;
                if (c == '(' || c == '[' || c == '{')
                        ++depth;
                else if (c == ')' || c == ']' || c == '}') {
                        if (depth > 0)
                                --depth;
                }
        }
        *lastp = last;
        *depthp = depth;
}

/*
 * Does the line, up to "end", end in a colon and therefore open a new
 * Python block?  Comment-only lines and colons inside brackets are ignored.
 */
static int py_header_line(text, end)
char    *text;
int     end;
{
        int     last;
        int     depth;

        py_line_info(text, end, &last, &depth);
        return (last == ':' && depth == 0);
}

/*
 * Newline with Python indentation: copy the current indentation and add
 * one level after a block header or inside an open bracket continuation.
 */
static int pyinsert()
{
        register char   *cptr;
        int             end;
        int             col;
        int             over;
        int             depth;
        int             header;
        int             cont;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        cptr = &curwp->w_dotp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(curwp->w_dotp);
        line_tokens(curwp->w_dotp, end, toks, &ntok);
        depth = toks_net_open(cptr, toks, ntok);
        header = (ntok > 0 && depth == 0
                && tok_last_is(cptr, toks, ntok, ':'));
        cont = (depth > 0
             ||  (ntok > 0 && toks[ntok - 1].kind == SYN_PUNCT
             &&   cptr[toks[ntok - 1].start] == '\\'));

        if (!header && !cont) {
                over = syntax_indent_after(curbp, curbp->b_imode,
                                           curwp->w_dotp, end);
                if (over >= 0)
                        return (newline_indent(over));
        }
        if (header || cont)
                col += indwidth();
        return (newline_indent(col));
}

/*
 * A colon was just typed.  Lines that continue a block (else, elif,
 * except, finally, case) should line up with the block they continue.
 */
static void pydedent()
{
        static char *words[] = {
                "else", "elif", "except", "finally", "case", NULL
        };
        register LINE   *lp;
        register char   *text;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             i;
        int             col;
        int             target;
        int             n;

        lp = curwp->w_dotp;
        text = &lp->l_text[0];
        line_tokens(lp, curwp->w_doto, toks, &ntok);
        if (ntok < 2 || toks[0].kind != SYN_WORD
        ||  !tok_last_is(text, toks, ntok, ':'))
                return;

        n = toks[0].end - toks[0].start;
        for (i = 0; words[i] != NULL; ++i)
                if ((int) strlen(words[i]) == n
                &&  strncmp(text + toks[0].start, words[i], n) == 0)
                        break;
        if (words[i] == NULL)
                return;

        target = syntax_python_branch_indent(curbp, lp, words[i]);
        if (target < 0) {
                col = line_indent(lp);
                if (col < indwidth())
                        return;
                target = col - indwidth();
        }
        reindent(target);
}

/*
 * Ruby block indentation.  Lines beginning with end/else/elsif/when/rescue/
 * ensure are moved back one level before the newline is opened; else-like
 * keywords then start a new indented branch.
 */
static int rb_dedent_word(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        return (toks_first_is(text, toks, ntok, "end")
        ||      toks_first_is(text, toks, ntok, "else")
        ||      toks_first_is(text, toks, ntok, "elsif")
        ||      toks_first_is(text, toks, ntok, "when")
        ||      toks_first_is(text, toks, ntok, "rescue")
        ||      toks_first_is(text, toks, ntok, "ensure"));
}

static int rb_opens(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        static char *words[] = {
                "def", "class", "module", "if", "unless", "while",
                "until", "for", "case", "begin", NULL
        };
        int     i;

        if (toks_has(text, toks, ntok, "end"))
                return (FALSE);
        for (i = 0; words[i] != NULL; ++i)
                if (toks_first_is(text, toks, ntok, words[i]))
                        return (TRUE);
        if (toks_has(text, toks, ntok, "do"))
                return (TRUE);
        return (FALSE);
}

static int rbinsert()
{
        register LINE   *lp;
        register char   *text;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             end;
        int             col;
        int             ded;
        int             reopen;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);
        lp = curwp->w_dotp;
        text = &lp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(lp);
        line_tokens(lp, end, toks, &ntok);
        ded = rb_dedent_word(text, toks, ntok);
        reopen = ded && !toks_first_is(text, toks, ntok, "end");
        if (ded && col >= indwidth()) {
                col -= indwidth();
                reindent(col);
                if (reopen)
                        col += indwidth();
        } else if (!ded && rb_opens(text, toks, ntok))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * Lua block indentation (function/if/for/while/do/repeat ... end/until).
 */
static int lua_dedent_word(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        return (toks_first_is(text, toks, ntok, "end")
        ||      toks_first_is(text, toks, ntok, "else")
        ||      toks_first_is(text, toks, ntok, "elseif")
        ||      toks_first_is(text, toks, ntok, "until"));
}

static int lua_opens(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        static char *words[] = {
                "function", "if", "for", "while", "do", "repeat", NULL
        };
        int     i;

        for (i = 0; words[i] != NULL; ++i)
                if (toks_first_is(text, toks, ntok, words[i]))
                        return (TRUE);
        if (toks_has(text, toks, ntok, "function"))
                return (TRUE);
        if (toks_last_is_word(text, toks, ntok, "then")
        ||  toks_last_is_word(text, toks, ntok, "do")
        ||  toks_last_is_word(text, toks, ntok, "repeat")
        ||  toks_last_is_word(text, toks, ntok, "else"))
                return (TRUE);
        return (FALSE);
}

static int luainsert()
{
        register LINE   *lp;
        register char   *text;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             end;
        int             col;
        int             ded;
        int             reopen;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);
        lp = curwp->w_dotp;
        text = &lp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(lp);
        line_tokens(lp, end, toks, &ntok);
        ded = lua_dedent_word(text, toks, ntok);
        reopen = ded && !toks_first_is(text, toks, ntok, "end")
                    && !toks_first_is(text, toks, ntok, "until");
        if (ded && col >= indwidth()) {
                col -= indwidth();
                reindent(col);
                if (reopen)
                        col += indwidth();
        } else if (!ded && lua_opens(text, toks, ntok))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * YAML indentation: keys ending in ':' (and open flow collections) add one
 * level, and ordinary list items keep the current indentation.
 */
/*
 * YAML indentation: keys ending in ':' (and open flow collections) add one
 * level, and ordinary list items keep the current indentation.
 */
static int yamlinsert()
{
        int             col;
        int             depth;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);
        col = line_white_col(curwp->w_dotp);
        line_tokens(curwp->w_dotp, curwp->w_doto, toks, &ntok);
        depth = toks_net_open(&curwp->w_dotp->l_text[0], toks, ntok);
        if (tok_last_is(&curwp->w_dotp->l_text[0], toks, ntok, ':')
        ||  depth > 0)
                col += indwidth();
        return (newline_indent(col));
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
static int markup_opens(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        int     lt;
        int     gt;
        int     namei;
        int     n;
        char    name[32];

        if (ntok < 3)
                return (FALSE);
        gt = ntok - 1;
        if (!syntax_token_is_punct(&toks[gt], text, '>'))
                return (FALSE);
        lt = gt - 1;
        while (lt >= 0 && !syntax_token_is_punct(&toks[lt], text, '<'))
                --lt;
        if (lt < 0)
                return (FALSE);
        if (lt + 1 < gt
        &&  (syntax_token_is_punct(&toks[lt + 1], text, '/')
        ||   syntax_token_is_punct(&toks[lt + 1], text, '!')
        ||   syntax_token_is_punct(&toks[lt + 1], text, '?')))
                return (FALSE);
        if (gt - 1 > lt
        &&  syntax_token_is_punct(&toks[gt - 1], text, '/'))
                return (FALSE);
        namei = lt + 1;
        if (namei >= gt || toks[namei].kind != SYN_WORD)
                return (FALSE);
        n = toks[namei].end - toks[namei].start;
        if (n >= (int) sizeof(name))
                n = sizeof(name) - 1;
        memmove(name, text + toks[namei].start, n);
        name[n] = 0;
        return (!void_tag(name));
}

/*
 * Newline with HTML/XML indentation: add one level inside an unclosed
 * element.
 */
static int markupinsert()
{
        int             col;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        col = line_white_col(curwp->w_dotp);
        line_tokens(curwp->w_dotp, curwp->w_doto, toks, &ntok);
        if (markup_opens(&curwp->w_dotp->l_text[0], toks, ntok))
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
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             col;

        if (linsert(1, '>') == FALSE)
                return (FALSE);

        lp = curwp->w_dotp;
        line_tokens(lp, curwp->w_doto, toks, &ntok);
        if (ntok < 2
        ||  !syntax_token_is_punct(&toks[0], &lp->l_text[0], '<')
        ||  !syntax_token_is_punct(&toks[1], &lp->l_text[0], '/'))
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
static int sh_opens(text, toks, ntok)
char    *text;
SYN_TOKEN       *toks;
int     ntok;
{
        int     i;
        int     ch;

        if (ntok == 0)
                return (FALSE);
        if (toks[ntok - 1].kind == SYN_PUNCT) {
                ch = (unsigned char) text[toks[ntok - 1].start];
                if (ch == '{' || ch == '(')
                        return (TRUE);
                if (ch == ')') {
                        /*
                         * A case pattern ends in ')'; a command substitution
                         * or function call has a matching '(' and does not
                         * open a block.
                         */
                        for (i = 0; i < ntok; ++i)
                                if (syntax_token_is_punct(&toks[i], text, '('))
                                        return (FALSE);
                        return (TRUE);
                }
        }
        if (toks_last_is_word(text, toks, ntok, "then")
        ||  toks_last_is_word(text, toks, ntok, "do")
        ||  toks_last_is_word(text, toks, ntok, "else"))
                return (TRUE);
        if (toks_last_is_word(text, toks, ntok, "in"))
                return (toks_first_is(text, toks, ntok, "for")
                ||      toks_first_is(text, toks, ntok, "case")
                ||      toks_first_is(text, toks, ntok, "select"));
        return (FALSE);
}

/*
 * Newline with shell indentation.
 */
static int shinsert()
{
        register char   *text;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;
        int             end;
        int             col;

        if (curwp->w_dotp == curbp->b_linep)
                return (FALSE);

        text = &curwp->w_dotp->l_text[0];
        end = curwp->w_doto;
        col = line_white_col(curwp->w_dotp);
        line_tokens(curwp->w_dotp, end, toks, &ntok);

        /*
         * A ";;" ends one branch of a case statement; the next pattern
         * goes back to the indentation of the branch labels.
         */
        if (ntok >= 2
        &&  syntax_token_is_punct(&toks[ntok - 1], text, ';')
        &&  syntax_token_is_punct(&toks[ntok - 2], text, ';')
        &&  col >= indwidth())
                col -= indwidth();
        else if (sh_opens(text, toks, ntok))
                col += indwidth();
        return (newline_indent(col));
}

/*
 * Does the line begin with one of the words that closes a shell block?
 */
static int sh_closes_word(lp)
register LINE   *lp;
{
        register char   *text;
        SYN_TOKEN       toks[SYN_MAX_TOK];
        int             ntok;

        text = &lp->l_text[0];
        line_tokens(lp, llength(lp), toks, &ntok);
        if (ntok < 1 || toks[0].kind != SYN_WORD)
                return (FALSE);
        return (syntax_token_is_word(&toks[0], text, "fi")
        ||      syntax_token_is_word(&toks[0], text, "done")
        ||      syntax_token_is_word(&toks[0], text, "esac")
        ||      syntax_token_is_word(&toks[0], text, "else")
        ||      syntax_token_is_word(&toks[0], text, "elif"));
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
 * Insert text received as a bracketed paste verbatim.  Newlines still split
 * lines, but the editor's own indentation rules and bracket handling are not
 * applied, so pasted code keeps its original layout instead of accumulating
 * extra indentation on every line.
 */
int paste_insert()
{
        int     c;
        int     s;
        int     lastcr;

        lastcr = FALSE;
        for (;;) {
                c = (*term.t_getchar)();
                if (c == KEYPASTE_END)
                        break;
                if (c == KEYTICK)
                        continue;
                if (c < 0) {
                        if (t_resized != FALSE)
                                break;
                        continue;
                }
                if (c == KEYPASTE_START)
                        continue;
                if (c == '\r' || c == '\n') {
                        if (c == '\n' && lastcr) {
                                lastcr = FALSE;
                                continue;
                        }
                        lastcr = (c == '\r');
                        if (lnewline() == FALSE)
                                return (FALSE);
                        continue;
                }
                lastcr = FALSE;
                if (c == 0)
                        continue;
                if (c == '\t' || (c >= 0x20 && c <= 0xFF)) {
                        s = linsert(1, c);
                        if (s == FALSE)
                                return (FALSE);
                }
        }
        return (TRUE);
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
        case IM_RUBY:
                return (rbinsert());
        case IM_LUA:
                return (luainsert());
        case IM_YAML:
                return (yamlinsert());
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
                if (c == '}' || c == ')' || c == ']')
                        return (insbrace(1, c));
                if (c == '{')
                        return (insopenbrace(1, c));
                if (c == '#')
                        return (inspound());
                break;
        case IM_PYTHON:
                if (c == '}' || c == ')' || c == ']')
                        return (insbrace(1, c));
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
        case IM_RUBY:
        case IM_LUA:
                if (c == '}' || c == ')' || c == ']')
                        return (insbrace(1, c));
                break;
        }
        return (linsert(n, c));
}
