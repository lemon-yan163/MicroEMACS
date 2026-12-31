/*
 * A lightweight but complete syntax analyser for the editor's languages.
 *
 * The lexer knows about line and block comments, quoted strings, Python
 * triple-quoted strings, Lua long comments and HTML comments.  The parser
 * above it matches brackets across lines and reconstructs Python and
 * C-like block structure so automatic indentation does not have to rely on
 * looking at a single line of raw text.
 */
#include <stdio.h>
#include <stdlib.h>
#include "ed.h"
#include "syntax.h"

extern  int     tabsize;

/*
 * Is this an identifier character?
 */
static int syn_word_char(c)
int     c;
{
        return ((c >= 'a' && c <= 'z')
        ||      (c >= 'A' && c <= 'Z')
        ||      (c >= '0' && c <= '9')
        ||      c == '_');
}

/*
 * Display column of leading white space, matching indent.c.
 */
static int syn_indent_of_line(lp)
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

void syntax_state_init(st)
SYN_STATE       *st;
{
        st->comment = 0;
        st->quote = 0;
        st->qlen = 0;
}

/*
 * Skip a quoted string starting at "i" (which points at the quote) and
 * return the index just past it.  If the string continues on the next
 * line, record that in the state.
 */
static int syn_string(text, len, i, st, mode, tok_start, toks, max, ntok)
char    *text;
int     len;
int     i;
SYN_STATE       *st;
int     mode;
int     tok_start;
SYN_TOKEN       *toks;
int     max;
int     *ntok;
{
        int     c;
        int     q;
        int     triple;

        q = (unsigned char) text[i];
        triple = (mode == IM_PYTHON
               && i + 2 < len
               && text[i + 1] == q && text[i + 2] == q);
        if (triple) {
                i += 3;
                while (i < len) {
                        if (text[i] == '\\' && i + 1 < len) {
                                i += 2;
                                continue;
                        }
                        if (text[i] == q && i + 2 < len
                        &&  text[i + 1] == q && text[i + 2] == q) {
                                i += 3;
                                if (*ntok < max) {
                                        toks[*ntok].kind = SYN_STRING;
                                        toks[*ntok].start = tok_start;
                                        toks[*ntok].end = i;
                                        ++(*ntok);
                                }
                                return (i);
                        }
                        ++i;
                }
                st->quote = q;
                st->qlen = 3;
                if (*ntok < max) {
                        toks[*ntok].kind = SYN_STRING;
                        toks[*ntok].start = tok_start;
                        toks[*ntok].end = len;
                        ++(*ntok);
                }
                return (len);
        }

        ++i;
        while (i < len) {
                c = (unsigned char) text[i];
                if (c == '\\' && i + 1 < len) {
                        i += 2;
                        continue;
                }
                if (c == q) {
                        ++i;
                        if (*ntok < max) {
                                toks[*ntok].kind = SYN_STRING;
                                toks[*ntok].start = tok_start;
                                toks[*ntok].end = i;
                                ++(*ntok);
                        }
                        return (i);
                }
                ++i;
        }
        /*
         * Backtick strings in JavaScript/Go and shell quotes may span
         * lines; ordinary quoted strings are ended by the newline.
         */
        if ((mode == IM_C && q == '`')
        ||  mode == IM_SHELL || mode == IM_RUBY) {
                st->quote = q;
                st->qlen = 1;
        }
        if (*ntok < max) {
                toks[*ntok].kind = SYN_STRING;
                toks[*ntok].start = tok_start;
                toks[*ntok].end = len;
                ++(*ntok);
        }
        return (len);
}

/*
 * Skip the continuation of a multi-line string or block comment at the
 * beginning of a line.  Return the index where normal lexing can resume,
 * or "len" if the whole line is still inside it.
 */
static int syn_skip_continuation(text, len, st, mode)
char    *text;
int     len;
SYN_STATE       *st;
int     mode;
{
        int     i;
        int     c;
        int     q;
        int     n;
        int     matched;

        if (st->quote != 0) {
                i = 0;
                q = st->quote;
                n = (st->qlen > 0 ? st->qlen : 1);
                while (i < len) {
                        if (text[i] == '\\' && i + 1 < len) {
                                i += 2;
                                continue;
                        }
                        if (text[i] == q) {
                                matched = TRUE;
                                if (n > 1) {
                                        int     k;
                                        matched = (i + n <= len);
                                        for (k = 1; k < n && matched; ++k)
                                                if (text[i + k] != q)
                                                        matched = FALSE;
                                }
                                if (matched) {
                                        i += n;
                                        st->quote = 0;
                                        st->qlen = 0;
                                        return (i);
                                }
                        }
                        ++i;
                }
                return (len);
        }

        if (st->comment != 0) {
                static char *ends[] = {
                        "", "*/", "-->", "]]", "", "=end"
                };
                int     ci;
                char    *end;
                int     elen;

                if (st->comment == 5 && mode == IM_RUBY) {
                        /* =begin ... =end: only at line start. */
                        for (i = 0; i < len && (text[i] == ' ' || text[i] == '\t'); ++i)
                                ;
                        if (i + 4 <= len && strncmp(text + i, "=end", 4) == 0
                        &&  (i + 4 == len || !syn_word_char(text[i + 4]))) {
                                st->comment = 0;
                                return (len);
                        }
                        return (len);
                }
                ci = st->comment;
                if (ci < 1 || ci > 5)
                        ci = 1;
                end = ends[ci];
                elen = strlen(end);
                if (elen == 0)
                        return (len);
                for (i = 0; i + elen <= len; ++i) {
                        if (strncmp(text + i, end, elen) == 0) {
                                st->comment = 0;
                                return (i + elen);
                        }
                }
                return (len);
        }
        return (0);
}

/*
 * Lex one line of source text.  Comments are skipped; words, numbers,
 * strings and single-character punctuation are returned in "toks".  The
 * state is updated so the caller can carry block comments and multi-line
 * strings to the next line.
 */
int syntax_lex_line(mode, text, len, st, toks, max, ntok)
int     mode;
char    *text;
int     len;
SYN_STATE       *st;
SYN_TOKEN       *toks;
int     max;
int     *ntok;
{
        int     i;
        int     c;
        int     j;
        int     nc;
        int     in_tag;

        *ntok = 0;
        in_tag = FALSE;
        i = syn_skip_continuation(text, len, st, mode);
        if (i >= len)
                return (TRUE);

        while (i < len) {
                c = (unsigned char) text[i];
                if (c == ' ' || c == '\t' || c == '\r') {
                        ++i;
                        continue;
                }

                if (mode == IM_MARKUP) {
                        /* HTML/XML comments. */
                        if (c == '<' && i + 3 < len
                        &&  text[i + 1] == '!' && text[i + 2] == '-'
                        &&  text[i + 3] == '-') {
                                i += 4;
                                while (i + 2 < len
                                &&  !(text[i] == '-' && text[i + 1] == '-'
                                &&    text[i + 2] == '>'))
                                        ++i;
                                if (i + 2 < len) {
                                        i += 3;
                                        continue;
                                }
                                st->comment = 2;
                                return (TRUE);
                        }
                        if (c == '<') {
                                if (*ntok < max) {
                                        toks[*ntok].kind = SYN_PUNCT;
                                        toks[*ntok].start = i;
                                        toks[*ntok].end = i + 1;
                                        ++(*ntok);
                                }
                                in_tag = TRUE;
                                ++i;
                                if (i < len && (text[i] == '/' || text[i] == '!'
                                || text[i] == '?')) {
                                        if (*ntok < max) {
                                                toks[*ntok].kind = SYN_PUNCT;
                                                toks[*ntok].start = i;
                                                toks[*ntok].end = i + 1;
                                                ++(*ntok);
                                        }
                                        ++i;
                                }
                                continue;
                        }
                        if (c == '>') {
                                if (*ntok < max) {
                                        toks[*ntok].kind = SYN_PUNCT;
                                        toks[*ntok].start = i;
                                        toks[*ntok].end = i + 1;
                                        ++(*ntok);
                                }
                                in_tag = FALSE;
                                ++i;
                                continue;
                        }
                        if (!in_tag) {
                                ++i;
                                continue;
                        }
                        if (c == '"' || c == '\'') {
                                i = syn_string(text, len, i, st, mode, i,
                                               toks, max, ntok);
                                continue;
                        }
                }

                /* Line comments and block comment delimiters. */
                if (mode == IM_PYTHON || mode == IM_RUBY) {
                        if (c == '#')
                                break;
                        if (mode == IM_RUBY && (i == 0 || text[i - 1] == '\n')
                        &&  i + 6 <= len
                        &&  strncmp(text + i, "=begin", 6) == 0) {
                                st->comment = 5;
                                return (TRUE);
                        }
                } else if (mode == IM_SHELL) {
                        if (c == '#' && (i == 0 || text[i - 1] == ' '
                        ||            text[i - 1] == '\t'
                        ||            text[i - 1] == ';'))
                                break;
                } else if (mode == IM_LUA) {
                        if (c == '-' && i + 1 < len && text[i + 1] == '-') {
                                if (i + 3 < len && text[i + 2] == '['
                                &&  text[i + 3] == '[') {
                                        i += 4;
                                        while (i + 1 < len
                                        &&  !(text[i] == ']' && text[i + 1] == ']'))
                                                ++i;
                                        if (i + 1 < len) {
                                                i += 2;
                                                continue;
                                        }
                                        st->comment = 3;
                                        return (TRUE);
                                }
                                break;
                        }
                } else if (mode == IM_C || mode == IM_YAML) {
                        if (c == '/' && i + 1 < len && text[i + 1] == '/')
                                break;
                        if (c == '/' && i + 1 < len && text[i + 1] == '*') {
                                i += 2;
                                while (i + 1 < len
                                &&  !(text[i] == '*' && text[i + 1] == '/'))
                                        ++i;
                                if (i + 1 < len) {
                                        i += 2;
                                        continue;
                                }
                                st->comment = 1;
                                return (TRUE);
                        }
                }

                if (c == '"' || c == '\'' || (c == '`' && mode == IM_C)) {
                        i = syn_string(text, len, i, st, mode, i,
                                       toks, max, ntok);
                        continue;
                }

                if (syn_word_char(c)) {
                        j = i + 1;
                        while (j < len && syn_word_char((unsigned char) text[j]))
                                ++j;
                        if (*ntok < max) {
                                toks[*ntok].kind = SYN_WORD;
                                toks[*ntok].start = i;
                                toks[*ntok].end = j;
                                ++(*ntok);
                        }
                        i = j;
                        continue;
                }
                if (c >= '0' && c <= '9') {
                        j = i + 1;
                        while (j < len) {
                                nc = (unsigned char) text[j];
                                if (syn_word_char(nc) || nc == '.'
                                ||  nc == '\'' )
                                        ++j;
                                else
                                        break;
                        }
                        if (*ntok < max) {
                                toks[*ntok].kind = SYN_NUMBER;
                                toks[*ntok].start = i;
                                toks[*ntok].end = j;
                                ++(*ntok);
                        }
                        i = j;
                        continue;
                }

                if (*ntok < max) {
                        toks[*ntok].kind = SYN_PUNCT;
                        toks[*ntok].start = i;
                        toks[*ntok].end = i + 1;
                        ++(*ntok);
                }
                ++i;
        }
        return (TRUE);
}

int syntax_token_is_punct(tok, text, c)
SYN_TOKEN       *tok;
char    *text;
int     c;
{
        return (tok->kind == SYN_PUNCT && (unsigned char) text[tok->start] == c);
}

int syntax_token_is_word(tok, text, word)
SYN_TOKEN       *tok;
char    *text;
char    *word;
{
        int     n;

        if (tok->kind != SYN_WORD)
                return (FALSE);
        n = tok->end - tok->start;
        if (n != (int) strlen(word))
                return (FALSE);
        return (strncmp(text + tok->start, word, n) == 0);
}

/*
 * State at the beginning of "target" (not including target itself).
 */
void syntax_state_before(bp, mode, target, out)
BUFFER  *bp;
int     mode;
LINE    *target;
SYN_STATE       *out;
{
        register LINE   *lp;
        SYN_STATE       st;
        SYN_TOKEN       tmp[64];
        int             n;

        syntax_state_init(&st);
        for (lp = lforw(bp->b_linep);
             lp != bp->b_linep && lp != target;
             lp = lforw(lp))
                syntax_lex_line(mode, &lp->l_text[0], llength(lp), &st,
                                tmp, (int)(sizeof(tmp) / sizeof(tmp[0])), &n);
        *out = st;
}

int syntax_line_tokens(bp, mode, lp, off, toks, max, ntok)
BUFFER  *bp;
int     mode;
LINE    *lp;
int     off;
SYN_TOKEN       *toks;
int     max;
int     *ntok;
{
        SYN_STATE       st;

        if (lp == bp->b_linep)
                return (FALSE);
        syntax_state_before(bp, mode, lp, &st);
        syntax_lex_line(mode, &lp->l_text[0], off, &st, toks, max, ntok);
        return (TRUE);
}

/*
 * Find the opening bracket matching the closing character "close" at the
 * current position.  The scan starts at the beginning of the buffer so
 * brackets inside comments and strings are ignored, and brackets spanning
 * several lines are matched properly.
 */
int syntax_find_open(bp, mode, cur, off, close, matchlp, matchoff)
BUFFER  *bp;
int     mode;
LINE    *cur;
int     off;
int     close;
LINE    **matchlp;
int     *matchoff;
{
        typedef struct {
                int     ch;
                LINE    *lp;
                int     off;
        } OPEN_FRAME;
        register LINE   *lp;
        SYN_STATE       st;
        SYN_TOKEN       *toks;
        int             max;
        int             n;
        int             i;
        int             len;
        int             ch;
        int             opench;
        OPEN_FRAME      *stack;
        int             depth;
        int             cap;
        int             found;

        if (close == '}')
                opench = '{';
        else if (close == ']')
                opench = '[';
        else if (close == ')')
                opench = '(';
        else
                return (FALSE);

        max = 256;
        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
        cap = 64;
        stack = (OPEN_FRAME *) malloc(cap * sizeof(OPEN_FRAME));
        if (toks == NULL || stack == NULL) {
                if (toks != NULL)
                        free((char *) toks);
                if (stack != NULL)
                        free((char *) stack);
                return (FALSE);
        }
        depth = 0;
        found = FALSE;
        *matchlp = NULL;
        *matchoff = 0;
        syntax_state_init(&st);

        for (lp = lforw(bp->b_linep);
             lp != bp->b_linep;
             lp = lforw(lp)) {
                len = llength(lp);
                if (lp == cur)
                        len = off;
                if (len < 0)
                        len = 0;
                if (len + 2 > max) {
                        free((char *) toks);
                        max = len + 2;
                        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
                        if (toks == NULL) {
                                free((char *) stack);
                                return (FALSE);
                        }
                }
                syntax_lex_line(mode, &lp->l_text[0], len, &st,
                                toks, max, &n);
                for (i = 0; i < n; ++i) {
                        if (toks[i].kind != SYN_PUNCT)
                                continue;
                        ch = lgetc(lp, toks[i].start);
                        if (ch == '(' || ch == '[' || ch == '{') {
                                if (depth >= cap) {
                                        cap *= 2;
                                        stack = (OPEN_FRAME *)
                                                realloc((char *) stack,
                                                    cap * sizeof(OPEN_FRAME));
                                        if (stack == NULL) {
                                                free((char *) toks);
                                                return (FALSE);
                                        }
                                }
                                stack[depth].ch = ch;
                                stack[depth].lp = lp;
                                stack[depth].off = toks[i].start;
                                ++depth;
                        } else if (ch == ')' || ch == ']' || ch == '}') {
                                if (depth > 0) {
                                        if ((stack[depth - 1].ch == '(' && ch == ')')
                                        ||  (stack[depth - 1].ch == '[' && ch == ']')
                                        ||  (stack[depth - 1].ch == '{' && ch == '}'))
                                                --depth;
                                }
                        }
                }
                if (lp == cur)
                        break;
        }

        if (depth > 0 && stack[depth - 1].ch == opench) {
                *matchlp = stack[depth - 1].lp;
                *matchoff = stack[depth - 1].off;
                found = TRUE;
        }
        free((char *) toks);
        free((char *) stack);
        return (found);
}

/*
 * Suggested indentation for the line after "lp" up to byte "off", using
 * the cross-line bracket stack.  Returns -1 when the ordinary mode rules
 * should handle the line instead.
 */
int syntax_indent_after(bp, mode, lp, off)
BUFFER  *bp;
int     mode;
LINE    *lp;
int     off;
{
        typedef struct {
                int     ch;
                int     indent;
                int     line;
        } FRAME;
        register LINE   *cur;
        SYN_STATE       st;
        SYN_TOKEN       *toks;
        int             max;
        int             n;
        int             i;
        int             ch;
        int             line_no;
        int             target_line;
        int             cur_indent;
        int             before_depth;
        int             closed_from_before;
        int             last_closed_indent;
        FRAME           *stack;
        int             depth;
        int             cap;
        int             result;
        int             opened_after_close;

        if (mode != IM_C && mode != IM_PYTHON)
                return (-1);

        max = 512;
        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
        cap = 64;
        stack = (FRAME *) malloc(cap * sizeof(FRAME));
        if (toks == NULL || stack == NULL) {
                if (toks != NULL)
                        free((char *) toks);
                if (stack != NULL)
                        free((char *) stack);
                return (-1);
        }
        syntax_state_init(&st);
        depth = 0;
        line_no = 0;
        target_line = -1;
        cur_indent = 0;
        before_depth = 0;
        closed_from_before = FALSE;
        last_closed_indent = 0;
        opened_after_close = FALSE;
        result = -1;

        for (cur = lforw(bp->b_linep);
             cur != bp->b_linep;
             cur = lforw(cur), ++line_no) {
                int     len;
                int     line_ind;

                len = llength(cur);
                if (cur == lp)
                        len = off;
                if (len < 0)
                        len = 0;
                line_ind = syn_indent_of_line(cur);
                if (len > max - 2) {
                        free((char *) toks);
                        max = len + 2;
                        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
                        if (toks == NULL) {
                                free((char *) stack);
                                return (-1);
                        }
                }
                syntax_lex_line(mode, &cur->l_text[0], len, &st,
                                toks, max, &n);

                if (cur == lp) {
                        target_line = line_no;
                        cur_indent = line_ind;
                        before_depth = depth;
                        for (i = 0; i < n; ++i) {
                                if (toks[i].kind != SYN_PUNCT)
                                        continue;
                                ch = lgetc(cur, toks[i].start);
                                if (ch == '(' || ch == '[' || ch == '{') {
                                        if (depth >= cap) {
                                                cap *= 2;
                                                stack = (FRAME *) realloc(
                                                    (char *) stack,
                                                    cap * sizeof(FRAME));
                                                if (stack == NULL) {
                                                        free((char *) toks);
                                                        return (-1);
                                                }
                                        }
                                        stack[depth].ch = ch;
                                        stack[depth].indent = line_ind;
                                        stack[depth].line = line_no;
                                        ++depth;
                                        if (closed_from_before)
                                                opened_after_close = TRUE;
                                } else if (ch == ')' || ch == ']' || ch == '}') {
                                        if (depth > 0) {
                                                FRAME   f;
                                                f = stack[depth - 1];
                                                if ((f.ch == '(' && ch == ')')
                                                ||  (f.ch == '[' && ch == ']')
                                                ||  (f.ch == '{' && ch == '}')) {
                                                        --depth;
                                                        if (f.line < line_no) {
                                                                closed_from_before = TRUE;
                                                                last_closed_indent = f.indent;
                                                        }
                                                }
                                        }
                                }
                        }
                        break;
                }

                for (i = 0; i < n; ++i) {
                        if (toks[i].kind != SYN_PUNCT)
                                continue;
                        ch = lgetc(cur, toks[i].start);
                        if (ch == '(' || ch == '[' || ch == '{') {
                                if (depth >= cap) {
                                        cap *= 2;
                                        stack = (FRAME *) realloc(
                                            (char *) stack,
                                            cap * sizeof(FRAME));
                                        if (stack == NULL) {
                                                free((char *) toks);
                                                return (-1);
                                        }
                                }
                                stack[depth].ch = ch;
                                stack[depth].indent = line_ind;
                                stack[depth].line = line_no;
                                ++depth;
                        } else if (ch == ')' || ch == ']' || ch == '}') {
                                if (depth > 0) {
                                        FRAME   f;
                                        f = stack[depth - 1];
                                        if ((f.ch == '(' && ch == ')')
                                        ||  (f.ch == '[' && ch == ']')
                                        ||  (f.ch == '{' && ch == '}'))
                                                --depth;
                                }
                        }
                }
        }

        if (target_line >= 0 && closed_from_before && !opened_after_close) {
                if (depth > 0)
                        result = stack[depth - 1].indent + TABW;
                else
                        result = last_closed_indent;
        }

        free((char *) toks);
        free((char *) stack);
        return (result);
}

/*
 * Find the indentation a Python branch keyword (else, elif, except,
 * finally, case) should use, by parsing the active block headers above
 * the current line.  Returns -1 if no matching block is found.
 */
int syntax_python_branch_indent(bp, cur, keyword)
BUFFER  *bp;
LINE    *cur;
char    *keyword;
{
        typedef struct {
                char    word[16];
                int     indent;
        } BLOCK;
        register LINE   *lp;
        SYN_STATE       st;
        SYN_TOKEN       *toks;
        BLOCK           *stack;
        int             max;
        int             n;
        int             i;
        int             depth;
        int             nblocks;
        int             cap;
        int             col;
        int             len;
        int             wanted;

        max = 512;
        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
        cap = 64;
        stack = (BLOCK *) malloc(cap * sizeof(BLOCK));
        if (toks == NULL || stack == NULL) {
                if (toks != NULL)
                        free((char *) toks);
                if (stack != NULL)
                        free((char *) stack);
                return (-1);
        }
        syntax_state_init(&st);
        depth = 0;
        nblocks = 0;

        for (lp = lforw(bp->b_linep);
             lp != bp->b_linep && lp != cur;
             lp = lforw(lp)) {
                len = llength(lp);
                if (len > max - 2) {
                        free((char *) toks);
                        max = len + 2;
                        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
                        if (toks == NULL) {
                                free((char *) stack);
                                return (-1);
                        }
                }
                syntax_lex_line(IM_PYTHON, &lp->l_text[0], len, &st,
                                toks, max, &n);
                if (n == 0)
                        continue;
                col = syn_indent_of_line(lp);

                /* Drop headers at this indentation level or deeper. */
                while (nblocks > 0 && stack[nblocks - 1].indent >= col)
                        --nblocks;

                /* Update bracket depth for this line. */
                for (i = 0; i < n; ++i) {
                        if (toks[i].kind != SYN_PUNCT)
                                continue;
                        if (syntax_token_is_punct(&toks[i],
                            &lp->l_text[0], '(')
                        ||  syntax_token_is_punct(&toks[i],
                            &lp->l_text[0], '[')
                        ||  syntax_token_is_punct(&toks[i],
                            &lp->l_text[0], '{'))
                                ++depth;
                        else if (depth > 0
                             && (syntax_token_is_punct(&toks[i],
                                 &lp->l_text[0], ')')
                             ||  syntax_token_is_punct(&toks[i],
                                 &lp->l_text[0], ']')
                             ||  syntax_token_is_punct(&toks[i],
                                 &lp->l_text[0], '}')))
                                --depth;
                }

                /* A block header ends in ':' outside brackets. */
                if (depth == 0 && n > 0
                &&  syntax_token_is_punct(&toks[n - 1],
                        &lp->l_text[0], ':')) {
                        if (nblocks >= cap) {
                                cap *= 2;
                                stack = (BLOCK *) realloc((char *) stack,
                                                cap * sizeof(BLOCK));
                                if (stack == NULL) {
                                        free((char *) toks);
                                        return (-1);
                                }
                        }
                        memset(stack[nblocks].word, 0,
                               sizeof(stack[nblocks].word));
                        if (toks[0].kind == SYN_WORD) {
                                int wn = toks[0].end - toks[0].start;
                                if (wn > (int) sizeof(stack[nblocks].word) - 1)
                                        wn = sizeof(stack[nblocks].word) - 1;
                                strncpy(stack[nblocks].word,
                                        &lp->l_text[0] + toks[0].start, wn);
                                stack[nblocks].word[wn] = 0;
                        }
                        stack[nblocks].indent = col;
                        ++nblocks;
                }
        }

        wanted = -1;
        for (i = nblocks - 1; i >= 0; --i) {
                if (strcmp(keyword, "case") == 0) {
                        if (strcmp(stack[i].word, "match") == 0) {
                                wanted = stack[i].indent + TABW;
                                break;
                        }
                } else if (strcmp(keyword, "elif") == 0) {
                        if (strcmp(stack[i].word, "if") == 0
                        ||  strcmp(stack[i].word, "elif") == 0) {
                                wanted = stack[i].indent;
                                break;
                        }
                } else if (strcmp(keyword, "else") == 0) {
                        if (strcmp(stack[i].word, "if") == 0
                        ||  strcmp(stack[i].word, "elif") == 0
                        ||  strcmp(stack[i].word, "for") == 0
                        ||  strcmp(stack[i].word, "while") == 0
                        ||  strcmp(stack[i].word, "try") == 0
                        ||  strcmp(stack[i].word, "except") == 0) {
                                wanted = stack[i].indent;
                                break;
                        }
                } else {
                        /* except / finally */
                        if (strcmp(stack[i].word, "try") == 0
                        ||  strcmp(stack[i].word, "except") == 0) {
                                wanted = stack[i].indent;
                                break;
                        }
                }
        }

        free((char *) toks);
        free((char *) stack);
        return (wanted);
}

/*
 * Find the indentation for a C-like continuation keyword (else, catch,
 * finally, case, default).  The scan walks backwards over the real token
 * stream, tracking curly brace depth, so comments, strings and nested
 * braces do not confuse the match.
 */
int syntax_c_branch_indent(bp, cur, keyword)
BUFFER  *bp;
LINE    *cur;
char    *keyword;
{
        SYN_STATE       *states;
        SYN_TOKEN       *toks;
        SYN_STATE       st;
        SYN_STATE       ls;
        register LINE   *lp;
        int             nlines;
        int             cap;
        int             i;
        int             k;
        int             len;
        int             max;
        int             n;
        int             depth;
        int             target_depth;
        int             result;
        int             wi;
        int             nwi;
        char            *text;

        if (strcmp(keyword, "case") == 0 || strcmp(keyword, "default") == 0)
                target_depth = -1;
        else
                target_depth = 0;

        cap = 64;
        states = (SYN_STATE *) malloc(cap * sizeof(SYN_STATE));
        max = 256;
        toks = (SYN_TOKEN *) malloc(max * sizeof(SYN_TOKEN));
        if (states == NULL || toks == NULL) {
                if (states != NULL)
                        free((char *) states);
                if (toks != NULL)
                        free((char *) toks);
                return (-1);
        }
        syntax_state_init(&st);
        nlines = 0;
        for (lp = lforw(bp->b_linep);
             lp != bp->b_linep && lp != cur;
             lp = lforw(lp)) {
                if (nlines >= cap) {
                        cap *= 2;
                        states = (SYN_STATE *) realloc((char *) states,
                                                cap * sizeof(SYN_STATE));
                        if (states == NULL) {
                                free((char *) toks);
                                return (-1);
                        }
                }
                states[nlines++] = st;
                syntax_lex_line(IM_C, &lp->l_text[0], llength(lp), &st,
                                toks, max, &n);
        }

        depth = 0;
        result = -1;
        lp = lback(cur);
        for (i = nlines - 1; i >= 0; --i, lp = lback(lp)) {
                len = llength(lp);
                if (len + 2 > max) {
                        max = len + 2;
                        toks = (SYN_TOKEN *) realloc((char *) toks,
                                                max * sizeof(SYN_TOKEN));
                        if (toks == NULL) {
                                free((char *) states);
                                return (-1);
                        }
                }
                ls = states[i];
                text = &lp->l_text[0];
                syntax_lex_line(IM_C, text, len, &ls, toks, max, &n);

                /* Update curly depth walking through this line backwards. */
                for (k = n - 1; k >= 0; --k) {
                        if (toks[k].kind != SYN_PUNCT)
                                continue;
                        if (text[toks[k].start] == '}')
                                ++depth;
                        else if (text[toks[k].start] == '{')
                                --depth;
                }
                if (depth < target_depth)
                        break;
                if (depth != target_depth || n == 0)
                        continue;

                wi = -1;
                for (k = 0; k < n; ++k)
                        if (toks[k].kind == SYN_WORD) {
                                wi = k;
                                break;
                        }
                if (wi < 0)
                        continue;

                if (strcmp(keyword, "case") == 0
                ||  strcmp(keyword, "default") == 0) {
                        if (syntax_token_is_word(&toks[wi], text, "switch")) {
                                result = syn_indent_of_line(lp) + TABW;
                                break;
                        }
                } else if (strcmp(keyword, "else") == 0) {
                        if (syntax_token_is_word(&toks[wi], text, "if")) {
                                result = syn_indent_of_line(lp);
                                break;
                        }
                        if (syntax_token_is_word(&toks[wi], text, "else")) {
                                nwi = wi + 1;
                                while (nwi < n && toks[nwi].kind != SYN_WORD)
                                        ++nwi;
                                if (nwi < n
                                &&  syntax_token_is_word(&toks[nwi],
                                                         text, "if")) {
                                        result = syn_indent_of_line(lp);
                                        break;
                                }
                        }
                } else {
                        if (syntax_token_is_word(&toks[wi], text, "try")
                        ||  syntax_token_is_word(&toks[wi], text, "catch")
                        ||  syntax_token_is_word(&toks[wi], text, "finally")) {
                                result = syn_indent_of_line(lp);
                                break;
                        }
                }
        }
        free((char *) states);
        free((char *) toks);
        return (result);
}
