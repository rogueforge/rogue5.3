/*
 * Exploring the dungeons of doom
 * Copyright (C) 1981 by Michael Toy, Ken Arnold, and Glenn Wichman
 * All rights reserved
 *
 * @(#)main.c	X.XX (Berkeley) XX/XX/XX
 */

#include <curses.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>
#include <pwd.h>
#include <term.h>
#include "rogue.h"

/*
 * main:
 *	The main program, of course
 */
main(argc, argv, envp)
int argc;
char **argv;
char **envp;
{
    register char *env;
    register struct passwd *pw;
    register int lowtime;
    int quit(), exit();
    char *getpass(), *crypt();

    /*
     * Open the score file and give up any set-id privileges first,
     * before anything is read from the environment or the terminal
     */
    open_score();

#ifndef DUMP
    signal(SIGQUIT, exit);
    signal(SIGILL, exit);
    signal(SIGTRAP, exit);
    signal(SIGIOT, exit);
#ifdef SIGEMT
    signal(SIGEMT, exit);
#endif
    signal(SIGFPE, exit);
    signal(SIGBUS, exit);
    signal(SIGSEGV, exit);
    signal(SIGSYS, exit);
#endif

#ifdef MASTER
    /*
     * Check to see if he is a wizard
     */
    if (argc >= 2 && argv[1][0] == '\0')
	if ((env = getpass("Wizard's password: ")) != NULL
	    && (env = crypt(env, "mT")) != NULL
	    && strcmp(PASSWD, env) == 0)
	{
	    Wizard = TRUE;
	    Player.t_flags |= SEEMONST;
	    argv++;
	    argc--;
	}
#endif

    /*
     * get Home and options from environment
     */
    if ((env = getenv("HOME")) != NULL)
	strncpy(Home, env, MAXSTR);
    else if ((pw = getpwuid(getuid())) != NULL)
	strncpy(Home, pw->pw_dir, MAXSTR);
    if (Home[MAXSTR - 2] != '\0')	/* too long to hold with its slash */
	Home[0] = '\0';
    else
	strcat(Home, "/");

    if (strlen(Home) + strlen("rogue.save") < MAXSTR)
	strcpy(File_name, Home);
    strcat(File_name, "rogue.save");

    if ((env = getenv("ROGUEOPTS")) != NULL)
	parse_opts(env);
    if (env == NULL || Whoami[0] == '\0')
	if ((pw = getpwuid(getuid())) == NULL)
	{
	    printf("Say, who the hell are you?\n");
	    exit(1);
	}
	else
	    strucpy(Whoami, pw->pw_name, strlen(pw->pw_name));

    lowtime = (int) time(NULL);
    env = getenv("SEED");

    if (env)
	Seed = atoi(env);
    else
	Seed = 0;

    if (Seed > 0)
	Dnum = Seed;
    else
	Dnum = lowtime + getpid();
    Seed = Dnum;

    /*
     * check for print-score option
     */
    if (argc == 2)
	if (strcmp(argv[1], "-s") == 0)
	{
	    Noscore = TRUE;
	    score(0, -1, 0);
	    exit(0);
	}
	else if (strcmp(argv[1], "-d") == 0)
	{
	    Dnum = rnd(100);	/* throw away some rnd()s to break patterns */
	    while (--Dnum > 0)
		rnd(100);
	    Purse = rnd(100) + 1;
	    Level = rnd(100) + 1;
	    initscr();
	    getmaxyx(stdscr, LINES, COLS);
	    if (LINES > SCRLINES)		/* the game is played on 25 lines */
		LINES = SCRLINES;
	    if (COLS > NUMCOLS)			/* of 80 columns at the most */
		COLS = NUMCOLS;
	    getltchars();
	    death(death_monst());
	    exit(0);
	}

    init_check();			/* check for legal startup */
    if (argc == 2)
	if (!restore(argv[1], envp))	/* Note: restore will now return */
	    my_exit(1);
#ifdef MASTER
    if (Wizard || env)
#else
    if (env)
#endif
	printf("Hello %s, welcome to dungeon #%ld", Whoami, Dnum);
    else
	printf("Hello %s, just a moment while I dig the dungeon...", Whoami);
    fflush(stdout);

    initscr();				/* Start up cursor package */
    getmaxyx(stdscr, LINES, COLS);
    if (LINES > SCRLINES)		/* the game is played on 25 lines */
	LINES = SCRLINES;
    if (COLS > NUMCOLS)			/* of 80 columns at the most */
	COLS = NUMCOLS;
    init_probs();			/* Set up prob tables for objects */
    init_player();			/* Set up initial Player stats */
    init_names();			/* Set up names of scrolls */
    init_colors();			/* Set up colors of potions */
    init_stones();			/* Set up stone settings of rings */
    init_materials();			/* Set up materials of wands */
    setup();

    /*
     * The screen must be at least NUMLINES x NUMCOLS
     */
    if (LINES < NUMLINES || COLS < NUMCOLS)
    {
	endwin();
	printf("\Sorry, the screen must be at least %dx%d\n", NUMLINES, NUMCOLS);
	my_exit(1);
    }

    /*
     * Set up windows
     */
    Hw = newwin(LINES, COLS, 0, 0);
#ifdef MASTER
    Noscore = Wizard;
#endif
    new_level();			/* Draw current level */
    /*
     * Start up daemons and fuses
     */
    start_daemon(runners, 0, AFTER);
    start_daemon(doctor, 0, AFTER);
    fuse(swander, 0, WANDERTIME, AFTER);
    start_daemon(stomach, 0, AFTER);
    playit();
}

/*
 * endit:
 *	Exit the program abnormally.
 */
endit(sig)
int sig;
{
    fatal("Okay, bye bye!\n");
}

/*
 * fatal:
 *	Exit the program, printing a message.
 */
fatal(s)
char *s;
{
    endwin();
    fputs(s, stdout);
    my_exit(0);
}

/*
 * rnd:
 *	Pick a very random number.
 */
rnd(range)
register int range;
{
    return range == 0 ? 0 : abs((int) RN) % range;
}

/*
 * roll:
 *	Roll a number of dice
 */
roll(number, sides)
register int number, sides;
{
    register int dtotal = 0;

    while (number--)
	dtotal += rnd(sides)+1;
    return dtotal;
}

/*
 * playit:
 *	The main loop of the program.  Loop until the game is over,
 *	refreshing things and looking at the proper times.
 */
playit()
{
    register char *opts;

    /*
     * set up defaults for slow terminals
     */

    if (baudrate() <= 1200)
    {
	Terse = TRUE;
	Jump = TRUE;
	See_floor = FALSE;
    }
    if (tigetstr("el") == NULL)
	Inv_type = INV_CLEAR;

    /*
     * parse environment declaration of options
     */
    if ((opts = getenv("ROGUEOPTS")) != NULL)
	parse_opts(opts);

    Oldpos = Hero;
    Oldrp = roomin(&Hero);
    while (Playing)
	command();			/* Command execution */
    endit();
}

/*
 * quit:
 *	Have player make certain, then exit.
 */
quit(sig)
int sig;
{
    register int oy, ox;

    /*
     * Reset the signal in case we got here via an interrupt
     */
    if (!Q_comm)
	Mpos = 0;
    getyx(curscr, oy, ox);
    msg("really quit?");
    if (readchar() == 'y')
    {
	signal(SIGINT, leave);
	clear();
	mvprintw(LINES - 2, 0, "You quit with %d gold pieces", Purse);
	move(LINES - 1, 0);
	refresh();
	score(Purse, 1, 0);
	my_exit(0);
    }
    else
    {
	move(0, 0);
	clrtoeol();
	status();
	move(oy, ox);
	refresh();
	Mpos = 0;
	Count = 0;
	To_death = FALSE;
    }
}

/*
 * leave:
 *	Leave quickly, but curteously
 */
leave(sig)
int sig;
{
    static char buf[BUFSIZ];

    setbuf(stdout, buf);	/* throw away pending output */
    if (!isendwin())
    {
	mvcur(0, COLS - 1, LINES - 1, 0);
	endwin();
    }
    putchar('\n');
    my_exit(0);
}

/*
 * shell:
 *	Let them escape for a while
 */
shell()
{
    register int pid;
    register char *sh;
    extern int (*tstp_handler)();
    int ret_status;

    /*
     * A saved game being played back runs no shell and leaves the
     * terminal alone: it only takes the keys that ended the one it ran
     */
    if (rg_playing())
    {
	After = FALSE;
	wait_for('\n');
	return;
    }
    /*
     * Set the terminal back to original mode
     */
    move(LINES-1, 0);
    refresh();
    endwin();
#ifdef TIOCGLTC
    Ltc.t_dsuspc = Orig_dsusp;
    ioctl(1, TIOCSLTC, &Ltc);
#endif
    putchar('\n');
#ifdef SIGTSTP
    signal(SIGTSTP, tstp_handler == (int (*)()) SIG_IGN ? SIG_IGN : SIG_DFL);
#endif
    In_shell = TRUE;
    After = FALSE;
    sh = getenv("SHELL");
    fflush(stdout);
    /*
     * Fork and do a shell
     */
    if ((pid = fork()) < 0)
	perror("No shelly");
    if (pid == 0)
    {
	close(Fd);
#ifdef SIGXFSZ
	signal(SIGXFSZ, SIG_DFL);
#endif
	signal(SIGINT, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	execl(sh == NULL ? "/bin/sh" : sh, "shell", "-i", (char *) 0);
	perror("No shelly");
	exit(-1);
    }
    else
    {
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	while (pid > 0 && waitpid(pid, &ret_status, 0) != pid
	    && errno != ECHILD)
	    continue;
#ifdef notdef
	signal(SIGINT, quit);
#else
	signal(SIGINT, SIG_IGN);
#endif
	signal(SIGQUIT, endit);
#ifdef SIGTSTP
	signal(SIGTSTP, tstp_handler);
#endif
	printf("\n[Press return to continue]");
	fflush(stdout);
	noecho();
	crmode();
#ifdef TIOCGLTC
	Ltc.t_dsuspc = Ltc.t_suspc;
	ioctl(1, TIOCSLTC, &Ltc);
#endif
	In_shell = FALSE;
	wait_for('\n');
	clearok(stdscr, TRUE);
    }
}

/*
 * my_exit:
 *	Leave the process properly
 */
my_exit(st)
int st;
{
    if (rg_playing())		/* a file being played back is cut short */
	rg_refuse("Sorry, saved game was not played back.");
#ifdef TIOCGLTC
    if (Got_ltc)
    {
	Ltc.t_dsuspc = Orig_dsusp;
	ioctl(1, TIOCSLTC, &Ltc);
    }
#endif
    exit(st);
}
