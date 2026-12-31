/*
 * The routines in this file provide support for ANSI style terminals
 * over a serial line. The serial I/O services are provided by routines in
 * "termio.c". It compiles into nothing if not an ANSI device.
 */

#if !defined(_WIN32) || defined(__CYGWIN__) || defined(__MSYS__)

#include <stdio.h>
#include <termios.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/time.h>

#undef CTRL
#include "ed.h"

#if     ANSI

#define NROW    23                      /* Screen size.                 */
#define NCOL    77                      /* Edit if you want to.         */
#define BEL     0x07                    /* BEL character.               */
#define ESC     0x1B                    /* ESC character.               */

extern  int     ttopen();               /* Forward references.          */
extern  int     ttgetc();
extern  int     ttputc();
extern  int     ttflush();
extern  int     ttclose();
extern  int     ansimove();
extern  int     ansieeol();
extern  int     ansieeop();
extern  int     ansibeep();
extern  int     ansiopen();
extern  int     vtsync();

struct  termios ostate;

int     t_resized = FALSE;              /* Window changed size.         */

/*
 * Standard terminal interface dispatch table. Most of the fields point into
 * "termio" code.
 */
TERM    term    = {
        NROW-1,
        NCOL,
        &ttopen,
        &ttclose,
        &ttgetc,
        &ttputc,
        &ttflush,
        &ansimove,
        &ansieeol,
        &ansieeop,
        &ansibeep
};

/*
 * Write a character to the display. On VMS, terminal output is buffered, and
 * we just put the characters in the big array, after checking for overflow.
 * On CPM terminal I/O unbuffered, so we just write the byte out. Ditto on
 * MS-DOS (use the very very raw console output routine).
 */
ttputc(c) {
    fputc(c, stdout);
}

ansimove(row, col) {
    fprintf(stdout, "\033[%d;%dH", row + 1, col + 1);
}

ansieeol() {
    fputs("\033[K", stdout);
}

ansieeop() {
    fputs("\033[J", stdout);
}

ansibeep() {
        ttputc(BEL);
        ttflush();
}

/*
 * The window was resized.  A signal handler must not do any real work, so
 * only set a flag; the main loop notices it and rebuilds the screen.
 */
static void ansiwinch(int sig) {
    int     e;

    (void) sig;
    e = errno;
    t_resized = TRUE;
    errno = e;
}

ttopen() {
  struct winsize w;
  struct  termios nstate;

  /* save terminal flags */
  if ((tcgetattr(0, &ostate) < 0)) {
      puts ("Can't read terminal capabilites\n");
      exit (1);
  }
  nstate = ostate;
  cfmakeraw(&nstate);		/* set raw mode */
  nstate.c_cc[VMIN] = 1;
  nstate.c_cc[VTIME] = 0;	/* block indefinitely for a single char */
  if (tcsetattr(0, TCSADRAIN, &nstate) < 0) {
      puts ("Can't set terminal mode\n");
      exit (1);
  }
  /* provide a smaller terminal output buffer so that the type ahead
   * detection works better (more often) */
  /*setbuffer(stdout, &tobuf[0], TBUFSIZ);*/
  signal(SIGTSTP, SIG_DFL);

  /*
   * Use the alternate screen buffer.  When the editor exits the shell
   * prompt comes back exactly where it was, instead of being buried under
   * the editor's last screen image.
   */
  fputs("\033[?1049h\033[2J\033[H\033[?2004h", stdout);
  fflush(stdout);

  if (ioctl(0, TIOCGWINSZ, &w) >= 0) {
      term.t_ncol = w.ws_col;
      term.t_nrow = w.ws_row;
  }

  t_resized = FALSE;
  signal(SIGWINCH, ansiwinch);
  siginterrupt(SIGWINCH, 1);        /* Interrupt read()/select().    */
}

/*
 * Flush terminal buffer. Does real work where the terminal output is buffered
 * up. A no-operation on systems where byte at a time terminal I/O is done.
 */
ttflush() {
    fflush(stdout);
}

/*
 * This function gets called just before we go back home to the command
 * interpreter. On VMS it puts the terminal back in a reasonable state.
 * Another no-operation on CPM.
 */
ttclose() {
  signal(SIGWINCH, SIG_DFL);
  fputs("\033[?2004l\033[?1049l", stdout); /* Normal screen, no paste. */
  ttflush ();
  if (tcsetattr(0, TCSADRAIN, &ostate) < 0) {
      puts ("Can't restore terminal flags");
      exit (1);
  }
}

/*
 * Read a character from the terminal, performing no editing and doing no echo
 * at all. More complex in VMS that almost anyplace else, which figures. Very
 * simple on CPM, because the system can do exactly what you want.
 */
/*
 * One byte of pushback, used to return the character following an ESC
 * prefix without losing it.  This keeps M-x key bindings working while
 * still recognising ANSI cursor key sequences.
 */
static int pushback = -1;

/*
 * Ask the terminal whether its size still matches what the editor thinks.
 * This is used while blocked in read(), where is is not safe to rebuild the
 * screen, so the caller is told to go back to the main loop.
 */
static int ansi_size_changed() {
  struct winsize w;

  if (ioctl(0, TIOCGWINSZ, &w) < 0)
    return FALSE;
  if (w.ws_row <= 0 || w.ws_col <= 0)
    return FALSE;
  return (w.ws_row != term.t_nrow || w.ws_col != term.t_ncol);
}

/*
 * Read one byte, waiting at most "ms" milliseconds.  Used to recognise a
 * bracketed paste marker without making a lone ESC wait forever in a prompt.
 */
static int ansi_read_timeout(int ms, unsigned char *outp) {
  fd_set  fds;
  struct timeval tv;
  unsigned char ch;

  FD_ZERO(&fds);
  FD_SET(STDIN_FILENO, &fds);
  tv.tv_sec = ms / 1000;
  tv.tv_usec = (ms % 1000) * 1000;
  if (select(STDIN_FILENO+1, &fds, NULL, NULL, &tv) != 1)
    return FALSE;
  if (read(STDIN_FILENO, (char *)&ch, 1) != 1)
    return FALSE;
  *outp = ch;
  return TRUE;
}

ttgetc() {
  int nread;
  unsigned char c;
  unsigned char seq[3];

  if (t_resized)                    /* Main loop must rebuild first. */
    return -1;

  if (pushback >= 0) {
    c = (unsigned char) pushback;
    pushback = -1;
    return (int) c;
  }

  for (;;) {
    fd_set  fds;
    struct timeval tv;
    int sr;

    if (t_resized)                      /* Let the main loop resize.     */
      return -1;

    FD_ZERO(&fds);
    FD_SET(STDIN_FILENO, &fds);
    tv.tv_sec = 0;
    tv.tv_usec = 200000;                /* Check resizing while waiting. */
    sr = select(STDIN_FILENO+1, &fds, NULL, NULL, &tv);
    if (sr < 0) {
      if (errno == EINTR)
        continue;
      return -1;
    }
    if (sr == 0) {
      if (ansi_size_changed()) {
        t_resized = TRUE;
        return -1;
      }
      continue;
    }

    nread = read(STDIN_FILENO, (char *)&c, 1);
    if (nread == 1)
      break;
    if (nread == -1 && errno == EINTR)
      continue;
    if (nread == -1 && errno == EAGAIN)
      continue;
    return -1;
  }

  if (c == '\x1b') {
    if (ml_prompt) {
      /*
       * A prompt normally aborts at once on ESC, but bracketed paste
       * markers also start with ESC.  Wait briefly for a following byte;
       * if none arrives, this really was a lone ESC.
       */
      if (!ansi_read_timeout(20, &seq[0]))
        return '\x1b';
    } else {
      if (read(STDIN_FILENO, (char *)&seq[0], 1) != 1) return '\x1b';
    }

    if (seq[0] != '[' && seq[0] != 'O') {
      pushback = seq[0];                /* M- prefix. */
      return '\x1b';
    }

    if (read(STDIN_FILENO, (char *)&seq[1], 1) != 1) return '\x1b';

    if (seq[0] == '[') {
      if (seq[1] >= '0' && seq[1] <= '9') {
        int num;
        int fin;
        unsigned char b;

        num = seq[1] - '0';
        for (;;) {
          if (read(STDIN_FILENO, (char *)&b, 1) != 1)
            return '\x1b';
          if (b >= '0' && b <= '9') {
            if (num < 100000)
              num = num * 10 + (b - '0');
            continue;
          }
          fin = b;
          break;
        }
        if (fin == '~') {
          switch (num) {
            case 1:   return CTRL|'A'; /* HOME_KEY;      */
            case 3:   return CTRL|'D'; /* DEL_KEY;       */
            case 4:   return CTRL|'E'; /* END_KEY;       */
            case 5:   return META|'V'; /* PAGE_UP;       */
            case 6:   return CTRL|'V'; /* PAGE_DOWN;     */
            case 7:   return CTRL|'A'; /* HOME_KEY;      */
            case 8:   return CTRL|'E'; /* END_KEY;       */
            case 200: return KEYPASTE_START;
            case 201: return KEYPASTE_END;
          }
        }
        return '\x1b';
      } else {
        switch (seq[1]) {
          case 'A': return CTRL|'P'; /* ARROW_UP;   */
          case 'B': return CTRL|'N'; /* ARROW_DOWN; */
          case 'C': return CTRL|'F'; /* ARROW_RIGHT;*/
          case 'D': return CTRL|'B'; /* ARROW_LEFT; */
          case 'H': return CTRL|'A'; /* HOME_KEY;   */
          case 'F': return CTRL|'E'; /* END_KEY;    */
        }
      }
    } else {
      switch (seq[1]) {
        case 'H': return CTRL|'A'; /* HOME_KEY;*/
        case 'F': return CTRL|'E'; /* END_KEY; */
      }
    }

    return '\x1b';
  } else {
    return (int) c;
  }
}
#endif
#endif
