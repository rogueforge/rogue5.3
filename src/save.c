/*
 * save and restore routines
 *
 * @(#)save.c	X.XX (Berkeley) XX/XX/XX
 */

#include <curses.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <term.h>

#include "rogue.h"
#define NSIG 32

typedef struct stat STAT;

extern char version[], *strerror();
extern const char encstr[];

extern char __executable_start[], _end[];
extern char rg_bss[], *const rg_edata, *const rg_ebss, *const rg_estr, *Release;
extern int playit(), rg_restored();

long save_stamp[3];			/* tell one build from another */
chtype save_scr[MAXLINES][MAXCOLS];	/* what was on the screen */
int save_lines, save_cols;		/* and how big it was */

#ifdef __SANITIZE_ADDRESS__
#define NOCHECK	__attribute__((no_sanitize_address))
#define read	rg_read
#else
#define NOCHECK
#endif

/*
 * Where the file's change time is kept in a saved game, among the
 * variables without an initial value
 */
#define CTIME_POS	((long) (sizeof Frob + (rg_edata - version) \
			    + ((char *) &Sbuf.st_ctime - rg_bss)))

static char Frob;

static STAT Sbuf;

/*
 * save_ok:
 *	A saved game is the game's variables from version to rg_edata
 *	and from rg_bss to rg_ebss.  See that they are where that takes
 *	them to be, by one variable of each kind.
 */
save_ok()
{
    return ((char *) &Level >= version && (char *) &Level < rg_edata
	&& (char *) &Sbuf >= rg_bss && (char *) (&Sbuf + 1) <= rg_ebss);
}

/*
 * save_game:
 *	Implement the "save game" command
 */
save_game()
{
    register FILE *savef;
    register int c;
    char buf[MAXPATH], oname[MAXPATH];

    if (!save_ok())
    {
	msg("this rogue cannot save a game");
	return;
    }
    /*
     * get file name
     */
    Mpos = 0;
over:
    if (File_name[0] != '\0')
    {
	for (;;)
	{
	    msg("save file (%s)? ", File_name);
	    c = readchar();
	    Mpos = 0;
	    if (c == ESCAPE)
	    {
		msg("");
		return;
	    }
	    else if (c == 'n' || c == 'N' || c == 'y' || c == 'Y')
		break;
	    else
		msg("please answer Y or N");
	}
	if (c == 'y' || c == 'Y')
	{
	    addstr("Yes\n");
	    refresh();
	    strcpy(buf, File_name);
	    goto gotfile;
	}
    }

    do
    {
	Mpos = 0;
	msg("file name: ");
	buf[0] = '\0';
	if (get_str(buf, stdscr) == QUIT)
	{
quit_it:
	    msg("");
	    return;
	}
	Mpos = 0;
gotfile:
	/*
	 * test to see if the file exists
	 */
	if (stat(buf, &Sbuf) >= 0)
	{
	    for (;;)
	    {
		msg("File exists.  Do you wish to overwrite it?");
		Mpos = 0;
		if ((c = readchar()) == ESCAPE)
		    goto quit_it;
		if (c == 'y' || c == 'Y')
		    break;
		else if (c == 'n' || c == 'N')
		    goto over;
		else
		    msg("Please answer Y or N");
	    }
	    msg("file name: %s", buf);
	    if ((Sbuf.st_mode & S_IFMT) == S_IFREG)
		unlink(buf);
	}
	c = open(buf, O_WRONLY|O_CREAT|O_EXCL, 0400);
	if ((savef = c < 0 ? NULL : fdopen(c, "w")) == NULL)
	    msg(strerror(errno));
	else if (fstat(fileno(savef), &Sbuf) == 0
	    && (Sbuf.st_uid != getuid() || (Sbuf.st_mode & 022) != 0))
	{
	    fclose(savef);
	    unlink(buf);
	    savef = NULL;
	    msg("a game saved there could not be restored");
	    addstr("--More--");
	    refresh();
	    wait_for(' ');
	}
    } while (savef == NULL);

    strcpy(oname, File_name);
    strcpy(File_name, buf);
    save_file(savef);
    c = errno;
    unlink(File_name);
    strcpy(File_name, oname);
    touchwin(stdscr);
    msg(strerror(c));
}

/*
 * auto_save:
 *	Automatically save a file.  This is used if a HUP signal is
 *	recieved
 */
auto_save(sig)
int sig;
{
    register FILE *savef;
    register int i;

    for (i = 0; i < NSIG; i++)
	signal(i, SIG_IGN);
#ifdef notdef
    if (Pstats.s_hpt <= 0)
#endif
	File_name[0] = '\0';
    if (!save_ok())
    {
	endwin();
	exit(1);
    }
    if (stat(File_name, &Sbuf) >= 0 && (Sbuf.st_mode & S_IFMT) == S_IFREG)
	unlink(File_name);
    if (File_name[0] != '\0'
	&& (i = open(File_name, O_WRONLY|O_CREAT|O_EXCL, 0400)) >= 0
	&& (savef = fdopen(i, "w")) != NULL
	&& !save_file(savef))
	    unlink(File_name);
    exit(0);
}

/*
 * save_file:
 *	Write the saved game on the file
 */
save_file(savef)
register FILE *savef;
{
    register int y, x;

    save_lines = LINES;
    save_cols = COLS;
    for (y = 0; y < LINES && y < MAXLINES; y++)
	for (x = 0; x < COLS && x < MAXCOLS; x++)
	    save_scr[y][x] = mvinch(y, x);
    mvcur(0, COLS - 1, LINES - 1, 0);
    if (tigetstr("el") == NULL)
	putchar('\n');
    else
	putp(tigetstr("el"));
    endwin();
#ifdef TIOCGLTC
    Ltc.t_dsuspc = Orig_dsusp;
    ioctl(1, TIOCSLTC, &Ltc);
#endif
    chmod(File_name, 0400);
    /*
     * DO NOT DELETE.  This forces stdio to allocate the output buffer
     * so that malloc doesn't get confused on restart
     */
    Frob = 0;
    fwrite(&Frob, sizeof Frob, 1, savef);

    fstat(fileno(savef), &Sbuf);
    save_stamp[0] = (long) playit - (long) version;
    save_stamp[1] = (long) rg_restored - (long) __executable_start;
    save_stamp[2] = (long) rg_estr - (long) Release;
    encwrite(version, rg_edata - version, savef);
    encwrite(rg_bss, rg_ebss - rg_bss, savef);
    fseek(savef, CTIME_POS, 0);
    fflush(savef);
    fstat(fileno(savef), &Sbuf);
    fwrite(&Sbuf.st_ctime, sizeof Sbuf.st_ctime, 1, savef);
    y = ferror(savef);
    if (fclose(savef) == EOF || y)
	return FALSE;
    exit(0);
}

/*
 * use_up:
 *	Empty a saved game and remove it, so that it cannot be restored
 *	a second time under another name.  Return TRUE if it is gone.
 */
use_up(file, inf)
char *file;
int inf;
{
    register int outf;
    register char *sp;
    STAT sb1, sb2;
    char dir[MAXPATH];

    strncpy(dir, file, MAXPATH - 1);
    dir[MAXPATH - 1] = '\0';
    if ((sp = strrchr(dir, '/')) == NULL)
	strcpy(dir, ".");
    else if (sp == dir)
	dir[1] = '\0';
    else
	*sp = '\0';
    if (access(dir, W_OK) < 0 || fstat(inf, &sb1) < 0 || fchmod(inf, 0600) < 0)
	return FALSE;
    if ((outf = open(file, O_WRONLY|O_NONBLOCK)) < 0 || fstat(outf, &sb2) < 0
	|| sb2.st_dev != sb1.st_dev || sb2.st_ino != sb1.st_ino
	|| unlink(file) < 0)
    {
	if (outf >= 0)
	    close(outf);
	fchmod(inf, sb1.st_mode & 07777);
	return FALSE;
    }
    ftruncate(outf, 0L);
    close(outf);
    return TRUE;
}

/*
 * restore:
 *	Restore a saved game from a file with elaborate checks for file
 *	integrity from cheaters
 */
restore(file, envp)
register char *file;
char **envp;
{
    register int inf;
    register bool syml;
    register char *sp;
    register int (*savesig)();
    char fb;
    extern char **environ;
    char buf[MAXSTR], name[MAXPATH];
    STAT sbuf2;
    int ofd, owiz, y, x;
    sigset_t set, oset;
    long sstamp;

    if (strcmp(file, "-r") == 0)
	file = strcpy(name, File_name);

#ifdef SIGTSTP
    /*
     * If a process can be suspended, this code wouldn't work
     */
    savesig = signal(SIGTSTP, SIG_IGN);
#endif

    if ((inf = open(file, O_RDONLY|O_NONBLOCK)) < 0
	|| fstat(inf, &sbuf2) < 0)
    {
	perror(file);
	return FALSE;
    }
    syml = is_symlink(file);
    if (sbuf2.st_uid != getuid())
    {
	printf("Sorry, saved game is not yours.\n");
	return FALSE;
    }
    if ((sbuf2.st_mode & 022) != 0)
    {
	printf("Sorry, saved game can be written by others.\n");
	return FALSE;
    }

    fflush(stdout);
    read(inf, &Frob, sizeof Frob);
    fb = Frob;
    if (encread(buf, (unsigned) strlen(version) + 1, inf) != strlen(version) + 1
	|| strcmp(buf, version) != 0)
    {
	printf("Sorry, saved game is out of date.\n");
	return FALSE;
    }

    if (sbuf2.st_size != sizeof Frob + (rg_edata - version) + (rg_ebss - rg_bss))
    {
	printf("Sorry, saved game is out of date.\n");
	return FALSE;
    }
    lseek(inf, (long) sizeof Frob, 0);
    Frob = fb;
    ofd = Fd;
#ifdef MASTER
    owiz = Wizard;
#endif
    sstamp = (long) rg_estr - (long) Release;
    if (encread(version, (unsigned int) (rg_edata - version), inf)
	    != rg_edata - version
	|| encread(rg_bss, (unsigned int) (rg_ebss - rg_bss), inf)
	    != rg_ebss - rg_bss
	|| lseek(inf, CTIME_POS, 0) != CTIME_POS
	|| read(inf, &Sbuf.st_ctime, sizeof Sbuf.st_ctime)
	    != sizeof Sbuf.st_ctime)
    {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    if (save_stamp[0] != (long) playit - (long) version
	|| save_stamp[1] != (long) rg_restored - (long) __executable_start
	|| save_stamp[2] != sstamp)
    {
	printf("Sorry, saved game is out of date.\n");
	return FALSE;
    }
    rg_rebase(__executable_start, _end, version, rg_edata, rg_bss, rg_ebss);
    if (!rg_restored())
    {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    Fd = ofd;
    reset_sc();
#ifdef MASTER
    if ((Wizard = owiz) != FALSE)
	Noscore = TRUE;
#endif
    /*
     * we do not close the file so that we will have a hold of the
     * inode for as long as possible
     */

#ifdef notdef
#ifdef MASTER
    if (!owiz)
#endif
	if (sbuf2.st_ino != Sbuf.st_ino || sbuf2.st_dev != Sbuf.st_dev)
	{
	    printf("Sorry, saved game is not in the same file.\n");
	    return FALSE;
	}
	else if (sbuf2.st_ctime - Sbuf.st_ctime > 15)
	{
	    printf("Sorry, file has been touched, so this score won't be recorded\n");
	    Noscore = TRUE;
	}
#endif
#ifdef SIGTSTP
    signal(SIGTSTP, savesig);
#endif
    initscr();
    getmaxyx(stdscr, y, x);
    if (y < save_lines || x < save_cols)
    {
	endwin();
	printf("Sorry, this saved game needs a terminal with %d lines and %d columns.\n", save_lines, save_cols);
	return FALSE;
    }
    LINES = save_lines;
    COLS = save_cols;
    Hw = newwin(LINES, COLS, 0, 0);
    Kw = NULL;
    for (y = 0; y < LINES && y < MAXLINES; y++)
	for (x = 0; x < COLS && x < MAXCOLS; x++)
	    mvaddch(y, x, save_scr[y][x]);
    Mpos = 0;
    for (x = 0; x < COLS - 28 && x < MAXSTR - 1 && file[x] != '\0'; x++)
	buf[x] = file[x] < ' ' || file[x] > '~' ? '?' : file[x];
    buf[x] = '\0';
    mvprintw(0, 0, "%s: %s", buf, ctime(&sbuf2.st_mtime));

    /*
     * defeat multiple restarting from the same place
     */
#ifdef MASTER
    if (!owiz)
#endif
	if (sbuf2.st_nlink != 1 || syml)
	{
	    endwin();
	    printf("Cannot restore from a linked file\n");
	    return FALSE;
	}

    if (Pstats.s_hpt <= 0)
    {
	endwin();
	printf("\"He's dead, Jim\"\n");
	return FALSE;
    }
    sigemptyset(&set);
    sigaddset(&set, SIGHUP);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGINT);
    sigprocmask(SIG_BLOCK, &set, &oset);
    if (
#ifdef MASTER
	!owiz &&
#endif
	!use_up(file, inf))
    {
	endwin();
	printf("Cannot unlink file\n");
	return FALSE;
    }

    environ = envp;
    strncpy(File_name, file, MAXPATH - 1);
    File_name[MAXPATH - 1] = '\0';
    setup();
#ifdef CHECKTIME
    sigdelset(&oset, SIGALRM);
#endif
    sigprocmask(SIG_SETMASK, &oset, (sigset_t *) NULL);
    clearok(curscr, TRUE);
    srand(getpid());
    msg("file name: %s", file);
    playit();
    /*NOTREACHED*/
}

/*
 * encwrite:
 *	Perform an encrypted write
 */
NOCHECK
encwrite(start, size, outf)
register char *start;
unsigned int size;
FILE *outf;
{
    register char *e1, *e2;
    register int temp;
    char fb;
    extern const char statlist[];

    e1 = encstr;
    e2 = statlist;
    fb = Frob;

    while (size--)
    {
	putc(*start++ ^ *e1 ^ *e2 ^ fb, outf);
	temp = *e1++;
	fb += temp * *e2++;
	if (*e1 == '\0')
	    e1 = encstr;
	if (*e2 == '\0')
	    e2 = statlist;
    }
}

/*
 * encread:
 *	Perform an encrypted read
 */
NOCHECK
encread(start, size, inf)
register char *start;
unsigned int size;
int inf;
{
    register char *e1, *e2;
    register int temp;
    register int read_size, got = 0;
    char fb;
    extern const char statlist[];

    fb = Frob;

    for (read_size = 0; read_size < size; read_size += got)
	if ((got = read(inf, start + read_size, size - read_size)) <= 0)
	    break;
    if (read_size == 0)
	return got;

    e1 = encstr;
    e2 = statlist;

    while (size--)
    {
	*start++ ^= *e1 ^ *e2 ^ fb;
	temp = *e1++;
	fb += temp * *e2++;
	if (*e1 == '\0')
	    e1 = encstr;
	if (*e2 == '\0')
	    e2 = statlist;
    }
    return read_size;
}

/*
 * read_scrore
 *	Read in the score file
 */
rd_score(top_ten, fd)
SCORE *top_ten;
int fd;
{
    return encread((char *) top_ten, numscores * sizeof (SCORE), fd);
}

/*
 * write_scrore
 *	Read in the score file
 */
wr_score(top_ten, outf)
SCORE *top_ten;
FILE *outf;
{
    encwrite((char *) top_ten, numscores * sizeof (SCORE), outf);
}
