/*
 * File for the fun ends
 * Death or a total win
 *
 * @(#)rip.c	X.XX (Berkeley) XX/XX/XX
 */

#include <curses.h>
#include <time.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <pwd.h>
#include <ctype.h>
#include <term.h>
#include "rogue.h"

#include <fcntl.h>
#include <errno.h>

static char *Rip[] = {
"                       __________\n",
"                      /          \\\n",
"                     /    REST    \\\n",
"                    /      IN      \\\n",
"                   /     PEACE      \\\n",
"                  /                  \\\n",
"                  |                  |\n",
"                  |                  |\n",
"                  |   killed by a    |\n",
"                  |                  |\n",
"                  |       1980       |\n",
"                 *|     *  *  *      | *\n",
"         ________)/\\\\_//(\\/(/\\)/\\//\\/|_)_______\n",
    0
};

/*
 * get_reply:
 *	Read a line from the terminal into Prbuf while still in curses,
 *	showing what is typed.  The end of the input ends the line.
 */
static
get_reply()
{
    register int n = 0;
    int y, x;
    char c;

    for (;;)
    {
	refresh();
	errno = 0;
	if (read(0, &c, 1) != 1)
	{
	    if (errno == EINTR)
		continue;
	    break;
	}
	if (c == '\n' || c == '\r')
	    break;
	if (c == erasechar() || c == '\b' || c == 0177)
	{
	    if (n > 0)
	    {
		n--;
		getyx(stdscr, y, x);
		mvaddch(y, x - 1, ' ');
		move(y, x - 1);
	    }
	}
	else if (c >= ' ' && c <= '~' && n < MAXSTR - 1)
	{
	    Prbuf[n++] = c;
	    addch(c);
	}
    }
    Prbuf[n] = '\0';
}

/*
 * leave_screen:
 *	Wait for return under the last screen of the game, and leave
 *	curses for the list of scores.
 */
static
leave_screen(norec)
bool norec;
{
    extern int (*tstp_handler)();
    register int (*oint)();

    /*
     * A terminal that keeps a screen of its own for curses takes it
     * back at endwin(), so the last screen is read before then
     */
    if (norec)
    {
	move(LINES - 1, 0);
	clrtoeol();
	addstr("Sorry, no record of this game could be written.  ");
    }
    addstr("[Press return to continue]");
    oint = signal(SIGINT, leave);	/* the default would leave curses up */
    get_reply();
    endwin();
    signal(SIGINT, oint);
#ifdef SIGTSTP
    signal(SIGTSTP,
	tstp_handler == (int (*)()) SIG_IGN ? SIG_IGN : SIG_DFL);
#endif
    signal(SIGQUIT, leave);		/* endit() would draw on the windows */
#ifdef TIOCGLTC
    Ltc.t_dsuspc = Orig_dsusp;
    ioctl(1, TIOCSLTC, &Ltc);
#endif
    /*
     * free up space to "guarantee" there is space for the top_ten
     */
    delwin(stdscr);
    delwin(curscr);
    if (Hw != NULL)
	delwin(Hw);
}

/*
 * score:
 *	Figure score and post it.
 */
/* VARARGS2 */
score(amount, flags, monst)
int amount;
int flags;
char monst;
{
    register SCORE *scp;
    register int i;
    register SCORE *sc2;
    register SCORE *top_ten, *endp;
    register FILE *outf;
    int (*oquit)();
    sigset_t set, oset;
#ifdef MASTER
    int prflags = 0;
#endif
    int uid;
    bool norec, inscr;
    bool locked = TRUE;
    static char *reason[] = {
	"killed",
	"quit",
	"A total winner",
	"killed with Amulet"
    };

    norec = !rg_result(amount, flags, monst);
    start_score();

    inscr = (flags >= 0);		/* the last screen is still up */
#ifdef MASTER
    if (inscr && Wizard)		/* the reply says what to do */
    {
	leave_screen(norec);
	inscr = FALSE;
    }
#endif

    if (Fd < 0 || (outf = fdopen(Fd, "w")) == NULL)
    {
	if (inscr)
	    leave_screen(norec);
	return;
    }

    if ((top_ten = (SCORE *) malloc(numscores * sizeof (SCORE))) == NULL)
    {
	fclose(outf);
	if (inscr)
	    leave_screen(norec);
	return;
    }
    memset((char *) top_ten, 0, numscores * sizeof (SCORE));
    endp = &top_ten[numscores];
    for (scp = top_ten; scp < endp; scp++)
    {
	scp->sc_score = 0;
	for (i = 0; i < MAXSTR; i++)
	    scp->sc_name[i] = rnd(255);
	scp->sc_flags = RN;
	scp->sc_level = RN;
	scp->sc_monster = RN;
	scp->sc_uid = RN;
    }

    if (flags >= 0)		/* neither may lose the score of a game */
    {
	signal(SIGINT, SIG_IGN);
	oquit = signal(SIGQUIT, SIG_IGN);
	sigemptyset(&set);	/* and these wait until it is written */
	sigaddset(&set, SIGHUP);
	sigaddset(&set, SIGTERM);
	sigprocmask(SIG_BLOCK, &set, &oset);
    }
    else
	signal(SIGINT, SIG_DFL);
#ifdef SIGWINCH
    signal(SIGWINCH, SIG_IGN);
#endif
#ifdef MASTER
    if (flags < 0 && Wizard)	/* a list of scores is not in curses */
    {
	printf("[Press return to continue]");
	fflush(stdout);
	if (fgets(Prbuf, MAXSTR, stdin) == NULL)
	    Prbuf[0] = '\0';
	Prbuf[strcspn(Prbuf, "\n")] = '\0';
    }
#endif
#ifdef MASTER
    if (Wizard)
	if (strcmp(Prbuf, "names") == 0)
	    prflags = 1;
	else if (strcmp(Prbuf, "edit") == 0)
	    prflags = 2;
    if (prflags == 2)		/* an edit writes the table as well */
	locked = lock_score();
#endif
    if (!Noscore)
	locked = lock_score();	/* closing the file lets it go */
    i = rd_score(top_ten, Fd);
    for (scp = sc2 = top_ten; scp < endp; scp++)
	if ((char *) (scp + 1) - (char *) top_ten <= i && scp->sc_score != 0
	    && scp->sc_flags <= 3)
		*sc2++ = *scp;
    while (sc2 < endp)
	sc2++->sc_score = 0;
    /*
     * Insert her in list if need be
     */
    sc2 = NULL;
    if (amount > (unsigned short) ~0)	/* all that sc_score holds */
	amount = (unsigned short) ~0;
    if (!Noscore && i >= 0 && locked)
    {
	uid = getuid();
	for (scp = top_ten; scp < endp; scp++)
	    if (amount > scp->sc_score)
		break;
	    else if (!Allscore &&	/* only one score per nowin uid */
		flags != 2 && scp->sc_uid == uid && scp->sc_flags != 2)
		    scp = endp;
	if (scp < endp)
	{
	    if (flags != 2 && !Allscore)
	    {
		for (sc2 = scp; sc2 < endp; sc2++)
		{
		    if (sc2->sc_uid == uid && sc2->sc_flags != 2)
			break;
		}
		if (sc2 >= endp)
		    sc2 = endp - 1;
	    }
	    else
		sc2 = endp - 1;
	    while (sc2 > scp)
	    {
		*sc2 = sc2[-1];
		sc2--;
	    }
	    scp->sc_score = amount;
	    strncpy(scp->sc_name, Whoami, MAXSTR);
	    scp->sc_flags = flags;
	    if (flags == 2)
		scp->sc_level = Max_level;
	    else
		scp->sc_level = Level;
	    scp->sc_monster = monst;
	    scp->sc_uid = uid;
	    sc2 = scp;
	}
    }
#ifdef MASTER
    if (prflags != 2)
#endif
	put_scores(top_ten, outf, sc2 != NULL);
    if (flags >= 0)		/* it is written: they may end the rest */
    {
	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, oquit);
	sigprocmask(SIG_SETMASK, &oset, (sigset_t *) NULL);
    }
    if (inscr)
	leave_screen(norec);
    /*
     * Print the list
     */
    if (flags != -1)
	putchar('\n');
    if (i < 0)
	printf("The score file could not be read%s.\n",
	    Noscore ? "" : ", and this score is not in it");
    else
    {
	if (!locked)
	    printf("The score file was kept locked, and %s.\n",
		Noscore ? "is left as it is" : "this score is not in it");
	printf("Top %s %s:\n", Numname, Allscore ? "Scores" : "Rogueists");
	printf("Rank\tScore\tName\n");
    }
    for (scp = top_ten; scp < endp; scp++)
    {
	if (scp->sc_score) {
	    scp->sc_name[MAXSTR - 1] = '\0';
	    for (i = 0; scp->sc_name[i] != '\0'; i++)
		if (scp->sc_name[i] < ' ' || scp->sc_name[i] > '~')
		    scp->sc_name[i] = '?';
	    if (sc2 == scp && tigetstr("smso") != NULL)
		putp(tigetstr("smso"));
	    printf("%d\t%d\t%s: %s on level %d", (int) (scp - top_ten) + 1,
		scp->sc_score, scp->sc_name, reason[scp->sc_flags],
		scp->sc_level);
	    if (scp->sc_flags == 0 || scp->sc_flags == 3)
		printf(" by %s", killname((char) scp->sc_monster, TRUE));
#ifdef MASTER
	    if (prflags == 1)
	    {
		struct passwd *pp, *getpwuid();

		if ((pp = getpwuid(scp->sc_uid)) == NULL)
		    printf(" (%d)", scp->sc_uid);
		else
		    printf(" (%s)", pp->pw_name);
		putchar('\n');
	    }
	    else if (prflags == 2)
	    {
		fflush(stdout);
		if (fgets(Prbuf, 10, stdin) == NULL)
		    Prbuf[0] = '\0';
		else if (Prbuf[strcspn(Prbuf, "\n")] == '\0')
		    while ((i = getchar()) != '\n' && i != EOF)
			continue;
		if (Prbuf[0] == 'd')
		{
		    for (sc2 = scp; sc2 < endp - 1; sc2++)
			*sc2 = *(sc2 + 1);
		    sc2 = endp - 1;
		    sc2->sc_score = 0;
		    for (i = 0; i < MAXSTR; i++)
			sc2->sc_name[i] = rnd(255);
		    sc2->sc_flags = RN;
		    sc2->sc_level = RN;
		    sc2->sc_monster = RN;
		    scp--;
		}
	    }
	    else
#endif
		printf(".\n");
	    if (sc2 == scp && tigetstr("rmso") != NULL)
		putp(tigetstr("rmso"));
	}
	else
	    break;
    }
#ifdef MASTER
    if (prflags == 2)
	put_scores(top_ten, outf, sc2 != NULL && locked);
#endif
    free((char *) top_ten);
}

/*
 * lock_score:
 *	Lock the score file, waiting up to LOCKWAIT seconds for a game
 *	that has it locked, and return TRUE if it is locked now.  A game
 *	that is stopped keeps its lock for as long as it is stopped, and
 *	a lock cannot be taken from it.  The table is not written without
 *	the lock: score() leaves the score out, and says so.
 *
 *	lockf() gives the lock to the games that wait for it one at a
 *	time, in turn, and an alarm ends the wait.  Games that looked for
 *	the lock now and again would give up together and write over each
 *	other's scores.  The alarm goes off again every second after the
 *	first, in case that came before the wait had begun.
 */
#define LOCKWAIT	10

static
lock_late(sig)
int sig;
{
}

lock_score()
{
    struct sigaction sa, osa;
    struct itimerval it;
    sigset_t set;
    bool locked;

    sa.sa_handler = lock_late;		/* which does not start lockf() again */
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGALRM, &sa, &osa);
    sigemptyset(&set);			/* the game may have been started */
    sigaddset(&set, SIGALRM);		/* with the alarm held back */
    sigprocmask(SIG_UNBLOCK, &set, (sigset_t *) NULL);
    it.it_value.tv_sec = LOCKWAIT;
    it.it_interval.tv_sec = 1;
    it.it_value.tv_usec = it.it_interval.tv_usec = 0;
    setitimer(ITIMER_REAL, &it, (struct itimerval *) NULL);
    locked = lockf(Fd, F_LOCK, 0L) == 0;
    it.it_value.tv_sec = it.it_interval.tv_sec = 0;
    setitimer(ITIMER_REAL, &it, (struct itimerval *) NULL);
    sigaction(SIGALRM, &osa, (struct sigaction *) NULL);
    return locked;
}

/*
 * put_scores:
 *	Update the list file: write the table back over the score file
 *	if it has changed, and close it, which unlocks it.
 */
put_scores(top_ten, outf, changed)
SCORE *top_ten;
FILE *outf;
int changed;
{
    register int (*fp)();
    sigset_t set, oset;
    struct rlimit lim;

    if (getrlimit(RLIMIT_FSIZE, &lim) == 0
	&& lim.rlim_cur < numscores * sizeof (SCORE))
	    changed = FALSE;
    if (changed)
    {
	fseek(outf, 0L, 0);
	fp = signal(SIGINT, SIG_IGN);
	sigfillset(&set);		/* a signal now would leave part */
	sigprocmask(SIG_BLOCK, &set, &oset);
	wr_score(top_ten, outf);
	fflush(outf);
	sigprocmask(SIG_SETMASK, &oset, (sigset_t *) NULL);
	signal(SIGINT, fp);
    }
    fclose(outf);
}

/*
 * death:
 *	Do something really fun when he dies
 */
death(monst)
char monst;
{
    register char **dp, *killer;
    register struct tm *lt;
    static time_t date;
    struct tm *localtime();

    signal(SIGINT, SIG_IGN);
    Purse -= Purse / 10;
    signal(SIGINT, leave);
    clear();
    killer = killname(monst, FALSE);
    if (!Tombstone)
    {
	mvprintw(LINES - 2, 0, "Killed by ");
	killer = killname(monst, FALSE);
	if (monst != 's' && monst != 'h')
	    printw("a%s ", vowelstr(killer));
	printw("%s with %d gold", killer, Purse);
    }
    else
    {
	time(&date);
	lt = localtime(&date);
	move(8, 0);
	dp = Rip;
	while (*dp)
	    addstr(*dp++);
	mvaddstr(17, center(killer), killer);
	if (monst == 's' || monst == 'h')
	    mvaddch(16, 32, ' ');
	else
	    mvaddstr(16, 33, vowelstr(killer));
	mvaddstr(14, center(Whoami), Whoami);
	sprintf(Prbuf, "%d Au", Purse);
	move(15, center(Prbuf));
	addstr(Prbuf);
	sprintf(Prbuf, "%4d", 1900 + lt->tm_year);
	mvaddstr(18, 26, Prbuf);
    }
    move(LINES - 1, 0);
    refresh();
    score(Purse, Amulet ? 3 : 0, monst);
    my_exit(0);
}

/*
 * center:
 *	Return the index to center the given string
 */
int
center(str)
char *str;
{
    return 28 - ((strlen(str) + 1) / 2);
}

/*
 * total_winner:
 *	Code for a winner
 */
int Endsig;

static void
endwait(sig)
int sig;
{
    Endsig = sig;
}

total_winner()
{
    register THING *obj;
    register struct obj_info *op;
    register int worth;
    register int oldpurse;
    struct sigaction sa, ohup, oterm;

    signal(SIGQUIT, SIG_IGN);	/* endit() would not score the win */
    clear();
    standout();
    addstr("                                                               \n");
    addstr("  @   @               @   @           @          @@@  @     @  \n");
    addstr("  @   @               @@ @@           @           @   @     @  \n");
    addstr("  @   @  @@@  @   @   @ @ @  @@@   @@@@  @@@      @  @@@    @  \n");
    addstr("   @@@@ @   @ @   @   @   @     @ @   @ @   @     @   @     @  \n");
    addstr("      @ @   @ @   @   @   @  @@@@ @   @ @@@@@     @   @     @  \n");
    addstr("  @   @ @   @ @  @@   @   @ @   @ @   @ @         @   @  @     \n");
    addstr("   @@@   @@@   @@ @   @   @  @@@@  @@@@  @@@     @@@   @@   @  \n");
    addstr("                                                               \n");
    addstr("     Congratulations, you have made it to the light of day!    \n");
    standend();
    addstr("\nYou have joined the elite ranks of those who have escaped the\n");
    addstr("Dungeons of Doom alive.  You journey home and sell all your loot at\n");
    addstr("a great profit and are admitted to the Fighters' Guild.\n");
    mvaddstr(LINES - 1, 0, "--Press space to continue--");
    refresh();
    sa.sa_handler = endwait;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGHUP, &sa, &ohup);
    sigaction(SIGTERM, &sa, &oterm);
    rg_space();
    sigaction(SIGHUP, &ohup, NULL);
    sigaction(SIGTERM, &oterm, NULL);
    if (Endsig != 0)
    {
	close(0);
	open("/dev/null", O_RDONLY);
    }
    clear();
    mvaddstr(0, 0, "   Worth  Item\n");
    oldpurse = Purse;
    for (obj = Pack; obj != NULL; obj = next(obj))
    {
	worth = 0;
	switch (obj->o_type)
	{
	    when FOOD:
		worth = 2 * obj->o_count;
	    when WEAPON:
		worth = Weap_info[obj->o_which].oi_worth;
		worth *= 3 * (obj->o_hplus + obj->o_dplus) + obj->o_count;
		obj->o_flags |= ISKNOW;
	    when ARMOR:
		worth = Arm_info[obj->o_which].oi_worth;
		worth += (9 - obj->o_arm) * 100;
		worth += (10 * (A_class[obj->o_which] - obj->o_arm));
		obj->o_flags |= ISKNOW;
	    when SCROLL:
		worth = Scr_info[obj->o_which].oi_worth;
		worth *= obj->o_count;
		op = &Scr_info[obj->o_which];
		if (!op->oi_know)
		    worth /= 2;
		op->oi_know = TRUE;
	    when POTION:
		worth = Pot_info[obj->o_which].oi_worth;
		worth *= obj->o_count;
		op = &Pot_info[obj->o_which];
		if (!op->oi_know)
		    worth /= 2;
		op->oi_know = TRUE;
	    when RING:
		op = &Ring_info[obj->o_which];
		worth = op->oi_worth;
		if (obj->o_which == R_ADDSTR || obj->o_which == R_ADDDAM ||
		    obj->o_which == R_PROTECT || obj->o_which == R_ADDHIT)
			if (obj->o_arm > 0)
			    worth += obj->o_arm * 100;
			else
			    worth = 10;
		if (!(obj->o_flags & ISKNOW))
		    worth /= 2;
		obj->o_flags |= ISKNOW;
		op->oi_know = TRUE;
	    when STICK:
		op = &Ws_info[obj->o_which];
		worth = op->oi_worth;
		worth += 20 * obj->o_charges;
		if (!(obj->o_flags & ISKNOW))
		    worth /= 2;
		obj->o_flags |= ISKNOW;
		op->oi_know = TRUE;
	    when AMULET:
		worth = 1000;
	}
	if (worth < 0)
	    worth = 0;
	printw("%c) %5d  %s\n", obj->o_packch, worth, inv_name(obj, FALSE));
	Purse += worth;
    }
    printw("   %5d  Gold Pieces          ", oldpurse);
    refresh();
    score(Purse, 2, 0);
    my_exit(Endsig == SIGTERM ? 1 : 0);	/* stopped, though scored */
}

/*
 * killname:
 *	Convert a code to a monster name
 */
char *
killname(monst, doart)
char monst;
bool doart;
{
    register struct h_list *hp;
    register char *sp;
    bool article;
    static struct h_list nlist[] = {
	'a',	"arrow",		TRUE,
	'b',	"bolt",			TRUE,
	'd',	"dart",			TRUE,
	'h',	"hypothermia",		FALSE,
	's',	"starvation",		FALSE,
	'\0'
    };

    if (isupper((unsigned char) monst))
    {
	sp = Monsters[monst-'A'].m_name;
	article = TRUE;
    }
    else
    {
	sp = "Wally the Wonder Badger";
	article = FALSE;
	for (hp = nlist; hp->h_ch; hp++)
	    if (hp->h_ch == monst)
	    {
		sp = hp->h_desc;
		article = hp->h_print;
		break;
	    }
    }
    if (doart && article)
	sprintf(Prbuf, "a%s ", vowelstr(sp));
    else
	Prbuf[0] = '\0';
    strcat(Prbuf, sp);
    return Prbuf;
}

/*
 * death_monst:
 *	Return a monster appropriate for a random death.
 */
char
death_monst()
{
    static char poss[] =
    {
	'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L',
	'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
	'Y', 'Z', 'a', 'b', 'h', 'd', 's',
	' '	/* This is provided to generate the "Wally the Wonder Badger"
		 * message for killer */
    };

    return poss[rnd(sizeof poss / sizeof (char))];
}
