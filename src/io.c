/*
 * Various input/output functions
 *
 * @(#)io.c	X.XX (Berkeley) XX/XX/XX
 */

#include <curses.h>
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include "rogue.h"

/*
 * msg:
 *	Display a message at the top of the screen.
 */
#define MAXMSG	(NUMCOLS - sizeof "--More--")

static char Msgbuf[MAXMSG+1];
static int Newpos = 0;

/* VARARGS1 */
msg(char *fmt, ...)
{
    va_list ap;

    /*
     * if the string is "", just clear the line
     */
    if (*fmt == '\0')
    {
	move(0, 0);
	clrtoeol();
	Mpos = 0;
	return ~ESCAPE;
    }
    /*
     * otherwise add to the message and flush it out
     */
    va_start(ap, fmt);
    doadd(fmt, ap);
    va_end(ap);
    return endmsg();
}

/*
 * addmsg:
 *	Add things to the current message
 */
/* VARARGS1 */
addmsg(char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    doadd(fmt, ap);
    va_end(ap);
}

/*
 * endmsg:
 *	Display a new msg (giving him a chance to see the previous one
 *	if it is up there with the --More--)
 */
endmsg()
{
    register char ch;
    register char *sp;

    for (sp = Msgbuf; *sp != '\0'; sp++)
	if (*sp < ' ' || *sp > '~')
	    *sp = '?';
    if (Save_msg)
	strcpy(Huh, Msgbuf);
    if (Mpos)
    {
	look(FALSE);
	mvaddstr(0, Mpos > COLS - 8 ? COLS - 8 : Mpos, "--More--");
	refresh();
	if (!Msg_esc)
	    wait_for(' ');
	else
	{
	    while ((ch = readchar()) != ' ')
		if (ch == ESCAPE)
		{
		    Msgbuf[0] = '\0';
		    Mpos = 0;
		    Newpos = 0;
		    Msgbuf[0] = '\0';
		    return ESCAPE;
		}
	}
    }
    /*
     * All messages should start with uppercase, except ones that
     * start with a pack addressing character
     */
    if (islower(Msgbuf[0]) && !Lower_msg && Msgbuf[1] != ')')
	Msgbuf[0] = toupper(Msgbuf[0]);
    mvaddstr(0, 0, Msgbuf);
    clrtoeol();
    Mpos = Newpos;
    Newpos = 0;
    Msgbuf[0] = '\0';
    refresh();
    return ~ESCAPE;
}

/*
 * doadd:
 *	Perform an add onto the message buffer
 */
doadd(fmt, args)
char *fmt;
va_list args;
{
    static char buf[MAXSTR];

    /*
     * Do the printf into buf
     */
    vsnprintf(buf, sizeof buf, fmt, args);
    if (strlen(buf) + Newpos < MAXMSG)
    {
	strcat(Msgbuf, buf);
	Newpos = strlen(Msgbuf);
    }
}

/*
 * step_ok:
 *	Returns true if it is ok to step on ch
 */
step_ok(ch)
register char ch;
{
    switch (ch)
    {
	case ' ':
	case '|':
	case '-':
	    return FALSE;
	default:
	    return (!isalpha(ch));
    }
}

/*
 * readchar:
 *	Reads and returns a character, checking for gross input errors
 */
readchar()
{
    register int cnt;
    static char c;
    extern int (*tstp_handler)();

    if (rg_replay(&c))
	return c;
    cnt = 0;
#ifdef SIGTSTP
    signal(SIGTSTP, tstp_handler);
#endif
    keep_scr();
    errno = 0;
    while (read(0, &c, 1) <= 0)
	if (errno == EINTR)
	{
	    errno = 0;
	    keep_scr();
	}
	else if (cnt++ > 100)	/* if we are getting infinite EOFs */
	    auto_save(0);	/* end the game */
	else if (errno == EAGAIN)
	    fcntl(0, F_SETFL, fcntl(0, F_GETFL, 0) & ~O_NONBLOCK);
    rg_key(c);
    return c;
}

#ifdef notdef
/*
 * unctrl:
 *	Print a readable version of a certain character
 */
char *
unctrl(ch)
register char ch;
{
    extern char *_unctrl[];		/* Defined in curses library */

    return _unctrl[ch&0177];
}
#endif

/*
 * status:
 *	Display the important stats line.  Keep the cursor where it was.
 */
status()
{
    register int oy, ox, temp;
    char buf[2*MAXSTR];
    static int hpwidth = 0;
    static int s_hungry;
    static int s_lvl;
    static int s_pur = -1;
    static int s_hp;
    static int s_arm;
    static str_t s_str;
    static long s_exp = 0;
    static char *state_name[] =
    {
	"", "Hungry", "Weak", "Faint"
    };

    /*
     * If nothing has changed since the last status, don't
     * bother.
     */
    temp = (Cur_armor != NULL ? Cur_armor->o_arm : Pstats.s_arm);
    if (s_hp == Pstats.s_hpt && s_exp == Pstats.s_exp && s_pur == Purse
	&& s_arm == temp && s_str == Pstats.s_str && s_lvl == Level
	&& s_hungry == Hungry_state
	&& !Stat_msg
	)
	    return;

    s_arm = temp;

    getyx(stdscr, oy, ox);
    if (s_hp != Max_hp)
    {
	temp = Max_hp;
	s_hp = Max_hp;
	for (hpwidth = 0; temp; hpwidth++)
	    temp /= 10;
    }

    /*
     * Save current status
     */
    s_lvl = Level;
    s_pur = Purse;
    s_hp = Pstats.s_hpt;
    s_str = Pstats.s_str;
    s_exp = Pstats.s_exp;
    s_hungry = Hungry_state;

    if (Stat_msg)
    {
	move(0, 0);
	msg("Level: %d  Gold: %-5d  Hp: %*d(%*d)  Str: %2d(%d)  Arm: %-2d  Exp: %d/%ld  %s",
	    Level, Purse, hpwidth, Pstats.s_hpt, hpwidth, Max_hp, Pstats.s_str,
	    Max_stats.s_str, 10 - s_arm, Pstats.s_lvl, Pstats.s_exp,
	    state_name[Hungry_state]);
    }
    else
    {
	move(STATLINE, 0);
	snprintf(buf, sizeof buf, "Level: %d  Gold: %-5d  Hp: %*d(%*d)  Str: %2d(%d)  Arm: %-2d  Exp: %d/%ld  %s",
	    Level, Purse, hpwidth, Pstats.s_hpt, hpwidth, Max_hp, Pstats.s_str,
	    Max_stats.s_str, 10 - s_arm, Pstats.s_lvl, Pstats.s_exp,
	    state_name[Hungry_state]);
	printw("%.*s", COLS, buf);
    }

    clrtoeol();
    move(oy, ox);
}

/*
 * wait_for
 *	Sit around until the guy types the right key
 */
wait_for(ch)
register char ch;
{
    register char c;

    if (ch == '\n')
	while ((c = readchar()) != '\n' && c != '\r')
	    continue;
    else
	while (readchar() != ch)
	    continue;
}

/*
 * show_win:
 *	Function used to display a window and wait before returning
 */
show_win(message)
char *message;
{
    register WINDOW *win;

    win = Hw;
    wmove(win, 0, 0);
    waddstr(win, message);
    touchwin(win);
    wmove(win, Hero.y, Hero.x);
    wrefresh(win);
    wait_for(' ');
    clearok(curscr, TRUE);
    touchwin(stdscr);
}

/*
 * keep_scr:
 *	A curses that goes by the window is left with a screen of the
 *	wrong size when the window changes, and makes it over, empty,
 *	when the game comes back from a shell or from being stopped.
 *	Keep the library's screen the size of the window, but no
 *	smaller than the game's, keep a copy of what is on it, and put
 *	that back whenever the screen has been made over.  ncurses
 *	keeps what is on its screen when it changes its size, and
 *	there this does nothing.  LINES and COLS are the library's
 *	own from here on.
 */
#undef LINES
#undef COLS

keep_scr()
{
    static int ky, kx;
    register int y, x;

#ifdef NCURSES_VERSION
    return;
#endif
    if (Kw == NULL)
    {
	Kw = newwin(rg_lines, rg_cols, 0, 0);
	getmaxyx(stdscr, ky, kx);
    }
    if (LINES < rg_lines)
	LINES = rg_lines;
    if (COLS < rg_cols)
	COLS = rg_cols;
    getmaxyx(curscr, y, x);
    if (y != LINES || x != COLS)
    {
	wresize(curscr, LINES, COLS);
	wresize(stdscr, LINES, COLS);
	ky = 0;
    }
    getmaxyx(stdscr, y, x);
    if (y == ky && x == kx)
	overwrite(stdscr, Kw);
    else
    {
	overwrite(Kw, stdscr);
	clearok(curscr, TRUE);
	refresh();
	ky = y;
	kx = x;
    }
}
