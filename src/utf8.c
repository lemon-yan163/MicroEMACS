/*
 * UTF-8 aware character handling.
 *
 * The edit buffer holds raw UTF-8 bytes.  All byte offsets stored in the
 * editor (w_doto, b_doto, ...) remain byte offsets, but they are only ever
 * placed on character boundaries.  These routines decode a character,
 * encode a character, and tell how many screen columns a character uses.
 *
 * Display width follows the Unicode East Asian Width property: ideographs,
 * kana, hangul and full width forms are two columns wide, combining marks
 * and other zero width characters use no columns.
 */

#include        <stdio.h>
#include        "ed.h"

/*
 * Number of bytes in a UTF-8 sequence that starts with byte "c".
 * Returns 0 when "c" cannot start a sequence.
 */
int u8_seqlen(c)
int c;
{
        c &= 0xFF;
        if (c < 0x80)
                return (1);
        if (c >= 0xC2 && c <= 0xDF)
                return (2);
        if (c >= 0xE0 && c <= 0xEF)
                return (3);
        if (c >= 0xF0 && c <= 0xF4)
                return (4);
        return (0);
}

/*
 * Decode the UTF-8 character at "s", which has "n" bytes of storage.
 * Store the code point in "*cp" and return the number of bytes consumed.
 * Malformed input is treated as a single Latin-1 byte so that the editor
 * never gets stuck or walks off the end of a line.
 */
int u8_dec(s, n, cp)
char    *s;
int     n;
int     *cp;
{
        unsigned char c;
        int len;
        int i;
        int v;

        if (n <= 0) {
                *cp = -1;
                return (0);
        }
        c = (unsigned char) s[0];
        if (c < 0x80) {
                *cp = c;
                return (1);
        }
        len = u8_seqlen(c);
        if (len == 0 || len > n) {
                *cp = c;
                return (1);
        }
        if (len == 2)
                v = c & 0x1F;
        else if (len == 3)
                v = c & 0x0F;
        else
                v = c & 0x07;
        for (i = 1; i < len; ++i) {
                unsigned char d = (unsigned char) s[i];
                if ((d & 0xC0) != 0x80) {       /* Bad continuation.     */
                        *cp = c;
                        return (1);
                }
                v = (v << 6) | (d & 0x3F);
        }
        /* Reject overlong forms, surrogates and out of range values. */
        if ((len == 2 && v < 0x80)
        ||  (len == 3 && v < 0x800)
        ||  (len == 4 && v < 0x10000)
        ||  (v >= 0xD800 && v <= 0xDFFF)
        ||  v > 0x10FFFF) {
                *cp = c;
                return (1);
        }
        *cp = v;
        return (len);
}

/*
 * Encode code point "cp" as UTF-8 into "s".  Return the byte count.
 */
int u8_enc(cp, s)
int     cp;
char    *s;
{
        if (cp < 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                cp = '?';
        if (cp < 0x80) {
                s[0] = (char) cp;
                return (1);
        }
        if (cp < 0x800) {
                s[0] = (char) (0xC0 | (cp >> 6));
                s[1] = (char) (0x80 | (cp & 0x3F));
                return (2);
        }
        if (cp < 0x10000) {
                s[0] = (char) (0xE0 | (cp >> 12));
                s[1] = (char) (0x80 | ((cp >> 6) & 0x3F));
                s[2] = (char) (0x80 | (cp & 0x3F));
                return (3);
        }
        s[0] = (char) (0xF0 | (cp >> 18));
        s[1] = (char) (0x80 | ((cp >> 12) & 0x3F));
        s[2] = (char) (0x80 | ((cp >> 6) & 0x3F));
        s[3] = (char) (0x80 | (cp & 0x3F));
        return (4);
}

/*
 * Byte offset of the character following the one at "i".
 */
int u8_next(s, i, n)
char    *s;
int     i;
int     n;
{
        int cp;
        int len;

        if (i >= n)
                return (n);
        len = u8_dec(s + i, n - i, &cp);
        if (len <= 0)
                len = 1;
        return (i + len);
}

/*
 * Byte offset of the character preceding the one at "i".
 * "i" must be on a character boundary.
 */
int u8_prev(s, i)
char    *s;
int     i;
{
        if (i <= 0)
                return (0);
        --i;
        while (i > 0 && (((unsigned char) s[i]) & 0xC0) == 0x80)
                --i;
        return (i);
}

/*
 * Ranges of characters that occupy two screen columns.
 */
static int wide[][2] = {
        {0x1100, 0x115F}, {0x2329, 0x232A}, {0x2E80, 0x2E99},
        {0x2E9B, 0x2EF3}, {0x2F00, 0x2FD5}, {0x2FF0, 0x2FFB},
        {0x3000, 0x303E}, {0x3041, 0x3096}, {0x3099, 0x30FF},
        {0x3105, 0x312D}, {0x3131, 0x318E}, {0x3190, 0x31BA},
        {0x31C0, 0x31E3}, {0x31F0, 0x321E}, {0x3220, 0x3247},
        {0x3250, 0x32FE}, {0x3300, 0x4DBF}, {0x4E00, 0x9FFF},
        {0xA000, 0xA48C}, {0xA490, 0xA4C6}, {0xA960, 0xA97C},
        {0xAC00, 0xD7A3}, {0xF900, 0xFAFF}, {0xFE10, 0xFE19},
        {0xFE30, 0xFE52}, {0xFE54, 0xFE66}, {0xFE68, 0xFE6B},
        {0xFF01, 0xFF60}, {0xFFE0, 0xFFE6}, {0x16FE0, 0x16FE4},
        {0x17000, 0x187F7}, {0x18800, 0x18CD5}, {0x1B000, 0x1B11E},
        {0x1B150, 0x1B152}, {0x1B164, 0x1B167}, {0x1B170, 0x1B2FB},
        {0x1F004, 0x1F004}, {0x1F0CF, 0x1F0CF}, {0x1F18E, 0x1F18E},
        {0x1F191, 0x1F19A}, {0x1F200, 0x1F320}, {0x1F32D, 0x1F335},
        {0x1F337, 0x1F37C}, {0x1F37E, 0x1F393}, {0x1F3A0, 0x1F3CA},
        {0x1F3CF, 0x1F3D3}, {0x1F3E0, 0x1F3F0}, {0x1F3F4, 0x1F3F4},
        {0x1F3F8, 0x1F43E}, {0x1F440, 0x1F440}, {0x1F442, 0x1F4FC},
        {0x1F4FF, 0x1F53D}, {0x1F54B, 0x1F54E}, {0x1F550, 0x1F567},
        {0x1F57A, 0x1F57A}, {0x1F595, 0x1F596}, {0x1F5A4, 0x1F5A4},
        {0x1F5FB, 0x1F64F}, {0x1F680, 0x1F6C5}, {0x1F6CC, 0x1F6CC},
        {0x1F6D0, 0x1F6D2}, {0x1F6D5, 0x1F6D7}, {0x1F6EB, 0x1F6EC},
        {0x1F6F4, 0x1F6FC}, {0x1F7E0, 0x1F7EB}, {0x1F90C, 0x1F93A},
        {0x1F93C, 0x1F945}, {0x1F947, 0x1F978}, {0x1F97A, 0x1F9CB},
        {0x1F9CD, 0x1F9FF}, {0x1FA70, 0x1FA74}, {0x1FA78, 0x1FA7A},
        {0x1FA80, 0x1FA86}, {0x1FA90, 0x1FAA8}, {0x1FAB0, 0x1FAB6},
        {0x1FAC0, 0x1FAC2}, {0x1FAD0, 0x1FAD6}, {0x20000, 0x2FFFD},
        {0x30000, 0x3FFFD}
};

/*
 * Ranges of zero width characters (combining marks, joiners,
 * variation selectors) commonly found in real text.
 */
static int zero[][2] = {
        {0x0300, 0x036F}, {0x0483, 0x0489}, {0x0591, 0x05BD},
        {0x05BF, 0x05BF}, {0x05C1, 0x05C2}, {0x05C4, 0x05C5},
        {0x05C7, 0x05C7}, {0x0610, 0x061A}, {0x064B, 0x065F},
        {0x0670, 0x0670}, {0x06D6, 0x06DC}, {0x06DF, 0x06E4},
        {0x06E7, 0x06E8}, {0x06EA, 0x06ED}, {0x0711, 0x0711},
        {0x0730, 0x074A}, {0x07A6, 0x07B0}, {0x07EB, 0x07F3},
        {0x0816, 0x0819}, {0x081B, 0x0823}, {0x0825, 0x0827},
        {0x0829, 0x082D}, {0x0859, 0x085B}, {0x08E3, 0x0902},
        {0x093A, 0x093A}, {0x093C, 0x093C}, {0x0941, 0x0948},
        {0x094D, 0x094D}, {0x0951, 0x0957}, {0x0962, 0x0963},
        {0x0981, 0x0981}, {0x09BC, 0x09BC}, {0x09C1, 0x09C4},
        {0x09CD, 0x09CD}, {0x09E2, 0x09E3}, {0x0A01, 0x0A02},
        {0x0A3C, 0x0A3C}, {0x0A41, 0x0A42}, {0x0A47, 0x0A48},
        {0x0A4B, 0x0A4D}, {0x0A51, 0x0A51}, {0x0A70, 0x0A71},
        {0x0A75, 0x0A75}, {0x0A81, 0x0A82}, {0x0ABC, 0x0ABC},
        {0x0AC1, 0x0AC5}, {0x0AC7, 0x0AC8}, {0x0ACD, 0x0ACD},
        {0x0AE2, 0x0AE3}, {0x0B01, 0x0B01}, {0x0B3C, 0x0B3C},
        {0x0B3F, 0x0B3F}, {0x0B41, 0x0B44}, {0x0B4D, 0x0B4D},
        {0x0B56, 0x0B56}, {0x0B62, 0x0B63}, {0x0B82, 0x0B82},
        {0x0BC0, 0x0BC0}, {0x0BCD, 0x0BCD}, {0x0C00, 0x0C00},
        {0x0C3E, 0x0C40}, {0x0C46, 0x0C48}, {0x0C4A, 0x0C4D},
        {0x0C55, 0x0C56}, {0x0C62, 0x0C63}, {0x0C81, 0x0C81},
        {0x0CBC, 0x0CBC}, {0x0CBF, 0x0CBF}, {0x0CC6, 0x0CC6},
        {0x0CCC, 0x0CCD}, {0x0CE2, 0x0CE3}, {0x0D01, 0x0D01},
        {0x0D41, 0x0D44}, {0x0D4D, 0x0D4D}, {0x0D62, 0x0D63},
        {0x0DCA, 0x0DCA}, {0x0DD2, 0x0DD4}, {0x0DD6, 0x0DD6},
        {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E47, 0x0E4E},
        {0x0EB1, 0x0EB1}, {0x0EB4, 0x0EB9}, {0x0EBB, 0x0EBC},
        {0x0EC8, 0x0ECD}, {0x0F18, 0x0F19}, {0x0F35, 0x0F35},
        {0x0F37, 0x0F37}, {0x0F39, 0x0F39}, {0x0F71, 0x0F7E},
        {0x0F80, 0x0F84}, {0x0F86, 0x0F87}, {0x0F8D, 0x0F97},
        {0x0F99, 0x0FBC}, {0x0FC6, 0x0FC6}, {0x102D, 0x1030},
        {0x1032, 0x1037}, {0x1039, 0x103A}, {0x103D, 0x103E},
        {0x1058, 0x1059}, {0x105E, 0x1060}, {0x1071, 0x1074},
        {0x1082, 0x1082}, {0x1085, 0x1086}, {0x108D, 0x108D},
        {0x109D, 0x109D}, {0x135D, 0x135F}, {0x1712, 0x1714},
        {0x1732, 0x1734}, {0x1752, 0x1753}, {0x1772, 0x1773},
        {0x17B4, 0x17B5}, {0x17B7, 0x17BD}, {0x17C6, 0x17C6},
        {0x17C9, 0x17D3}, {0x17DD, 0x17DD}, {0x180B, 0x180E},
        {0x18A9, 0x18A9}, {0x1920, 0x1922}, {0x1927, 0x1928},
        {0x1932, 0x1932}, {0x1939, 0x193B}, {0x1A17, 0x1A18},
        {0x1A1B, 0x1A1B}, {0x1A56, 0x1A56}, {0x1A58, 0x1A5E},
        {0x1A60, 0x1A60}, {0x1A62, 0x1A62}, {0x1A65, 0x1A6C},
        {0x1A73, 0x1A7C}, {0x1A7F, 0x1A7F}, {0x1AB0, 0x1ABE},
        {0x1B00, 0x1B03}, {0x1B34, 0x1B34}, {0x1B36, 0x1B3A},
        {0x1B3C, 0x1B3C}, {0x1B42, 0x1B42}, {0x1B6B, 0x1B73},
        {0x1B80, 0x1B81}, {0x1BA2, 0x1BA5}, {0x1BA8, 0x1BA9},
        {0x1BAB, 0x1BAD}, {0x1BE6, 0x1BE6}, {0x1BE8, 0x1BE9},
        {0x1BED, 0x1BED}, {0x1BEF, 0x1BF1}, {0x1C2C, 0x1C33},
        {0x1C36, 0x1C37}, {0x1CD0, 0x1CD2}, {0x1CD4, 0x1CE0},
        {0x1CE2, 0x1CE8}, {0x1CED, 0x1CED}, {0x1CF4, 0x1CF4},
        {0x1CF8, 0x1CF9}, {0x1DC0, 0x1DF5}, {0x1DFC, 0x1DFF},
        {0x20D0, 0x20F0}, {0x2CEF, 0x2CF1}, {0x2D7F, 0x2D7F},
        {0x2DE0, 0x2DFF}, {0x302A, 0x302F}, {0x3099, 0x309A},
        {0xA66F, 0xA672}, {0xA674, 0xA67D}, {0xA69E, 0xA69F},
        {0xA6F0, 0xA6F1}, {0xA802, 0xA802}, {0xA806, 0xA806},
        {0xA80B, 0xA80B}, {0xA825, 0xA826}, {0xA8C4, 0xA8C4},
        {0xA8E0, 0xA8F1}, {0xA926, 0xA92D}, {0xA947, 0xA951},
        {0xA980, 0xA982}, {0xA9B3, 0xA9B3}, {0xA9B6, 0xA9B9},
        {0xA9BC, 0xA9BC}, {0xA9E5, 0xA9E5}, {0xAA29, 0xAA2E},
        {0xAA31, 0xAA32}, {0xAA35, 0xAA36}, {0xAA43, 0xAA43},
        {0xAA4C, 0xAA4C}, {0xAA7C, 0xAA7C}, {0xAAB0, 0xAAB0},
        {0xAAB2, 0xAAB4}, {0xAAB7, 0xAAB8}, {0xAABE, 0xAABF},
        {0xAAC1, 0xAAC1}, {0xAAEC, 0xAAED}, {0xAAF6, 0xAAF6},
        {0xABE5, 0xABE5}, {0xABE8, 0xABE8}, {0xABED, 0xABED},
        {0xFB1E, 0xFB1E}, {0xFE00, 0xFE0F}, {0xFE20, 0xFE2F},
        {0xFEFF, 0xFEFF}, {0x101FD, 0x101FD}, {0x102E0, 0x102E0},
        {0x10376, 0x1037A}, {0x10A01, 0x10A03}, {0x10A05, 0x10A06},
        {0x10A0C, 0x10A0F}, {0x10A38, 0x10A3A}, {0x10A3F, 0x10A3F},
        {0x10AE5, 0x10AE6}, {0x11001, 0x11001}, {0x11038, 0x11046},
        {0x1107F, 0x11081}, {0x110B3, 0x110B6}, {0x110B9, 0x110BA},
        {0x11100, 0x11102}, {0x11127, 0x1112B}, {0x1112D, 0x11134},
        {0x11173, 0x11173}, {0x11180, 0x11181}, {0x111B6, 0x111BE},
        {0x111CA, 0x111CC}, {0x1122F, 0x11231}, {0x11234, 0x11234},
        {0x11236, 0x11237}, {0x1123E, 0x1123E}, {0x112DF, 0x112DF},
        {0x112E3, 0x112EA}, {0x11300, 0x11301}, {0x1133C, 0x1133C},
        {0x11340, 0x11340}, {0x11366, 0x1136C}, {0x11370, 0x11374},
        {0x11438, 0x1143F}, {0x11442, 0x11444}, {0x11446, 0x11446},
        {0x114B3, 0x114B8}, {0x114BA, 0x114BA}, {0x114BF, 0x114C0},
        {0x114C2, 0x114C3}, {0x115B2, 0x115B5}, {0x115BC, 0x115BD},
        {0x115BF, 0x115C0}, {0x115DC, 0x115DD}, {0x11633, 0x1163A},
        {0x1163D, 0x1163D}, {0x1163F, 0x11640}, {0x116AB, 0x116AB},
        {0x116AD, 0x116AD}, {0x116B0, 0x116B5}, {0x116B7, 0x116B7},
        {0x1171D, 0x1171F}, {0x11722, 0x11725}, {0x11727, 0x1172B},
        {0x16AF0, 0x16AF4}, {0x16B30, 0x16B36}, {0x16F8F, 0x16F92},
        {0x1BC9D, 0x1BC9E}, {0x1D167, 0x1D169}, {0x1D17B, 0x1D182},
        {0x1D185, 0x1D18B}, {0x1D1AA, 0x1D1AD}, {0x1D242, 0x1D244},
        {0x1DA00, 0x1DA36}, {0x1DA3B, 0x1DA6C}, {0x1DA75, 0x1DA75},
        {0x1DA84, 0x1DA84}, {0x1DA9B, 0x1DA9F}, {0x1DAA1, 0x1DAAF},
        {0x1E8D0, 0x1E8D6}, {0xE0100, 0xE01EF}
};

/*
 * Binary search an array of [lo, hi] ranges.
 */
static int inrange(tab, count, cp)
int     (*tab)[2];
int     count;
int     cp;
{
        int lo;
        int hi;
        int mid;

        lo = 0;
        hi = count - 1;
        while (lo <= hi) {
                mid = (lo + hi) / 2;
                if (cp < tab[mid][0])
                        hi = mid - 1;
                else if (cp > tab[mid][1])
                        lo = mid + 1;
                else
                        return (TRUE);
        }
        return (FALSE);
}

/*
 * True when the code point is a zero width character.
 */
int u8_iszero(cp)
int     cp;
{
        return (inrange(zero, sizeof(zero) / sizeof(zero[0]), cp));
}

/*
 * True when the code point occupies two screen columns.
 */
int u8_iswide(cp)
int     cp;
{
        return (inrange(wide, sizeof(wide) / sizeof(wide[0]), cp));
}

/*
 * Display width, in screen columns, of a code point.  Control characters
 * are reported as one column here; the display code prints them as "^X".
 */
int u8_width(cp)
int     cp;
{
        if (cp < 0)
                return (1);
        if (cp < 0x20 || cp == 0x7F)
                return (1);
        if (u8_iszero(cp))
                return (0);
        if (u8_iswide(cp))
                return (2);
        return (1);
}

/*
 * Advance a screen column by one character.  Used by the cursor column
 * and goal column code so that they agree with the redisplay code.
 */
int u8_coladv(cp, col)
int     cp;
int     col;
{
        if (cp == '\t')
                return ((col | TABMASK) + 1);
        if (cp < 0x20 || cp == 0x7F)
                return (col + 2);
        return (col + u8_width(cp));
}

/*
 * True when the code point is part of a word.  CJK ideographs, kana and
 * hangul are word characters.  CJK punctuation and spaces are not.
 */
int u8_isword(cp)
int     cp;
{
        if (cp < 0x80) {
                if (cp >= 'a' && cp <= 'z')
                        return (TRUE);
                if (cp >= 'A' && cp <= 'Z')
                        return (TRUE);
                if (cp >= '0' && cp <= '9')
                        return (TRUE);
                if (cp == '$' || cp == '_')
                        return (TRUE);
                return (FALSE);
        }
        if (cp == 0x00A0 || cp == 0x3000)
                return (FALSE);
        if (cp >= 0x2000 && cp <= 0x206F)       /* General punctuation.  */
                return (FALSE);
        if (cp >= 0x3001 && cp <= 0x303F)       /* CJK punctuation.      */
                return (FALSE);
        if (cp >= 0xFF01 && cp <= 0xFF20)       /* Full width punct.     */
                return (FALSE);
        if (cp >= 0xFF3B && cp <= 0xFF40)
                return (FALSE);
        if (cp >= 0xFF5B && cp <= 0xFF65)
                return (FALSE);
        return (TRUE);
}

/*
 * Read one character from the terminal, including the UTF-8 continuation
 * bytes, and store its bytes in "buf".  Returns the byte count.
 * Key codes that the terminal layer produces for special keys are passed
 * back as a single byte so that callers can still see control keys.
 */
int u8read(buf)
char    *buf;
{
        int c;
        int len;
        int i;
        int d;

        for (;;) {
                c = (*term.t_getchar)();
                if (c == KEYTICK)       /* Windows timer, not a key.    */
                        return (0);
                if (c < 0)
                        return (0);
                if (c != KEYPASTE_START && c != KEYPASTE_END)
                        break;
        }
        if (c >= 0x100) {                       /* Special key code.     */
                buf[0] = (char) (c & 0xFF);
                return (1);
        }
        buf[0] = (char) c;
        len = u8_seqlen(c);
        if (len <= 1)
                return (1);
        for (i = 1; i < len; ++i) {
                d = (*term.t_getchar)();
                if (d < 0 || d >= 0x100)
                        break;
                buf[i] = (char) d;
        }
        return (i);
}

/*
 * Compose a base letter and a combining mark into a precomposed Latin
 * character when one exists.  This lets decomposed accents display even
 * though the screen uses one code point per cell.
 */
int u8_compose(base, mark)
int     base;
int     mark;
{
        static short grave_a[] = {0x00E0, 0x00E8, 0x00EC, 0x00F2, 0x00F9};
        static short acute_a[] = {0x00E1, 0x00E9, 0x00ED, 0x00F3, 0x00FA, 0x00FD};
        static short circ_a[]  = {0x00E2, 0x00EA, 0x00EE, 0x00F4, 0x00FB};
        static short tilde_a[] = {0x00E3, 0x00F1, 0x00F5};
        static short dia_a[]   = {0x00E4, 0x00EB, 0x00EF, 0x00F6, 0x00FC, 0x00FF};
        static char  *grave_b = "aeiou";
        static char  *acute_b = "aeiouy";
        static char  *circ_b  = "aeiou";
        static char  *tilde_b = "ano";
        static char  *dia_b   = "aeiouy";
        static char  *ring_b  = "a";
        int     i;

        if (base >= 'A' && base <= 'Z')
                base += 'a' - 'A';              /* Compose lower case.  */

        switch (mark) {
        case 0x0300:
                for (i = 0; grave_b[i] != 0; ++i)
                        if (base == grave_b[i])
                                return (grave_a[i]);
                break;
        case 0x0301:
                for (i = 0; acute_b[i] != 0; ++i)
                        if (base == acute_b[i])
                                return (acute_a[i]);
                if (base == 'c')
                        return (0x0107);
                if (base == 'n')
                        return (0x0144);
                if (base == 's')
                        return (0x015B);
                if (base == 'z')
                        return (0x017A);
                break;
        case 0x0302:
                for (i = 0; circ_b[i] != 0; ++i)
                        if (base == circ_b[i])
                                return (circ_a[i]);
                break;
        case 0x0303:
                for (i = 0; tilde_b[i] != 0; ++i)
                        if (base == tilde_b[i])
                                return (tilde_a[i]);
                break;
        case 0x0308:
                for (i = 0; dia_b[i] != 0; ++i)
                        if (base == dia_b[i])
                                return (dia_a[i]);
                break;
        case 0x030A:
                if (base == 'a')
                        return (0x00E5);
                break;
        case 0x0327:                            /* Cedilla.              */
                if (base == 'c')
                        return (0x00E7);
                if (base == 's')
                        return (0x015F);
                if (base == 't')
                        return (0x0163);
                break;
        }
        return (0);
}

/*
 * Fold a code point to lower case for search comparisons.  This covers
 * ASCII, Latin-1 and Latin Extended-A, Greek and Cyrillic; other scripts
 * are compared unchanged.
 */
int u8_fold(cp)
int     cp;
{
        if (cp >= 'A' && cp <= 'Z')
                return (cp + ('a' - 'A'));
        if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7)
                return (cp + 0x20);
        if (cp >= 0x0100 && cp <= 0x017F && (cp & 1) == 0) {
                if (cp == 0x0130)
                        return ('i');
                if (cp == 0x0178)
                        return (0x00FF);
                return (cp + 1);
        }
        if (cp >= 0x0391 && cp <= 0x03AB && cp != 0x03A2)
                return (cp + 0x20);
        if (cp >= 0x0410 && cp <= 0x042F)
                return (cp + 0x20);
        if (cp >= 0x0400 && cp <= 0x040F)
                return (cp + 0x50);
        return (cp);
}
