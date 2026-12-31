/*
 * Syntax analysis for the editor.  This is a small lexer/parser for the
 * languages MicroEMACS knows how to indent.  It understands comments,
 * quoted strings, nested brackets and the block structure of the major
 * language families, and is used by the automatic indentation code.
 */
#ifndef SYNTAX_H
#define SYNTAX_H

#define SYN_WORD    1
#define SYN_NUMBER  2
#define SYN_STRING  3
#define SYN_PUNCT   4
#define SYN_MAX_TOK 512

typedef struct {
        int     kind;
        int     start;                  /* Byte offset in the line.     */
        int     end;
} SYN_TOKEN;

/*
 * Lexical state carried from one line to the next: inside a block comment
 * or inside a multi-line string.
 */
typedef struct {
        int     comment;                /* 0 none, 1 C block, 2 HTML,   */
                                        /* 3 Lua long comment, 5 Ruby.  */
        int     quote;                  /* Multi-line quote character.  */
        int     qlen;                   /* Quote length: 1 or 3.        */
} SYN_STATE;

extern  void    syntax_state_init();
extern  void    syntax_state_before();
extern  int     syntax_lex_line();
extern  int     syntax_line_tokens();
extern  int     syntax_find_open();
extern  int     syntax_indent_after();
extern  int     syntax_python_branch_indent();
extern  int     syntax_c_branch_indent();
extern  int     syntax_token_is_punct();
extern  int     syntax_token_is_word();

#endif
