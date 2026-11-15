/*
 * Defines for things used in mach_dep.c
 *
 * @(#)extern.h X.XX (Berkeley) XX/XX/XX
 */

/*
 * Don't change the constants, since they are used for sizes in many
 * places in the program.
 */

#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>

#define MAXSTR		80	/* maximum length of strings */
#define MAXLINES	32	/* maximum number of screen lines used */
#define MAXCOLS		80	/* maximum number of screen columns used */
#define LINES		rg_lines	/* the size of the screen, as */
#define COLS		rg_cols		/* the game was started with */

extern int rg_lines, rg_cols;

#define RN		(((Seed = (long) ((unsigned long) Seed*11109+13849)) >> 16) & 0xffff)
#ifdef CTRL
#undef CTRL
#endif
#define CTRL(c)		(c & 037)

/*
 * While a saved game is played back, nothing is drawn: see save.c
 */
#undef refresh
#define refresh()	rg_wrefresh(stdscr)
#define wrefresh(win)	rg_wrefresh(win)
#undef erasechar
#define erasechar()	rg_erasechar()
#undef killchar
#define killchar()	rg_killchar()
#undef CHECKTIME		/* the load check breaks saved games */

/*
 * Now all the global variables
 */

extern bool	Got_ltc, In_shell, Wizard;

extern char	Fruit[], Orig_dsusp, Prbuf[], Whoami[];

extern int	Fd;

#ifdef TIOCGLTC
extern struct ltchars	Ltc;
#endif

/*
 * Function types
 */

char	*calloc(), *charge_str(), *choose_str(), *ctime(), *getenv(),
	*inv_name(), *killname(), *malloc(), *nothing(), *nullstr(),
	*num(), *pick_color(), *ring_num(), *set_mname(),
	*strcat(), *strcpy(), *type_name(), *vowelstr();

int	msg(char *fmt, ...), addmsg(char *fmt, ...);

int	auto_save(), come_down(), doctor(), endit(), land(), leave(),
	nohaste(), quit(), rollwand(), runners(), sight(), stomach(),
	swander(), tstp(), turn_see(), unconfuse(), unsee(), visuals();

#ifdef CHECKTIME
int	checkout();
#endif
