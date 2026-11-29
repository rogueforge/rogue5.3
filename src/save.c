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

extern char version[], encstr[], *strerror();

static char Frob;

static STAT Sbuf;

/*
 * save_it:
 *	Ask where to save the game, and save it
 */
save_it()
{
    register FILE *savef;
    register int c;
    char buf[PATH_MAX], oname[PATH_MAX];

    /*
     * get file name
     */
    Mpos = 0;
over:
    if (File_name[0] != '\0')
    {
	for (;;)
	{
	    if ((c = strlen(File_name)) <= NUMCOLS - 24)
		msg("save file (%s)? ", File_name);
	    else			/* what fits on the top line */
		msg("save file (...%s)? ", &File_name[c - (NUMCOLS - 27)]);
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
	if (buf[0] == '~' && strlen(Home) + strlen(buf) < sizeof buf)
	{
	    strcpy(Prbuf, buf[1] == '/' ? buf + 2 : buf + 1);
	    strcpy(buf, Home);		/* a file in the home directory */
	    strcat(buf, Prbuf);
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
    if (rg_playing())		/* a file being played back is cut short */
	rg_refuse("Sorry, saved game was not played back.");
    if (sig != 0 || Pstats.s_hpt <= 0)	/* only the end of the input saves */
	File_name[0] = '\0';
    if (stat(File_name, &Sbuf) >= 0 && (Sbuf.st_mode & S_IFMT) == S_IFREG)
	unlink(File_name);
    if (File_name[0] != '\0'
	&& (i = open(File_name, O_WRONLY|O_CREAT|O_EXCL, 0400)) >= 0
	&& (savef = fdopen(i, "w")) != NULL
	&& !save_file(savef))
	    unlink(File_name);
    endwin();
    exit(rg_fresh() ? 1 : 0);
}

/*
 * save_file:
 *	Write the saved game on the file
 */
save_file(savef)
register FILE *savef;
{
    register int y;
    extern int (*tstp_handler)();

    mvcur(0, COLS - 1, LINES - 1, 0);
    if (tigetstr("el") == NULL)
	putchar('\n');
    else
	putp(tigetstr("el"));
    endwin();
#ifdef SIGTSTP
    signal(SIGTSTP, tstp_handler == (int (*)()) SIG_IGN ? SIG_IGN : SIG_DFL);
#endif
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

    if (!rg_save(savef))
    {
	fclose(savef);
	return FALSE;
    }
    y = ferror(savef);
    if (fclose(savef) == EOF || y)
	return FALSE;
    exit(rg_fresh() ? 1 : 0);	/* 0 is not for a file that was only read */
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
    register int (*savesig)();
    char fb;
    extern char **environ;
    char buf[MAXSTR], name[PATH_MAX];
    STAT sbuf2;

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

    fflush(stdout);
    read(inf, &Frob, sizeof Frob);
    fb = Frob;
    if (encread(buf, (unsigned) strlen(version) + 1, inf) != strlen(version) + 1
	|| strcmp(buf, version) != 0)
    {
	printf("Sorry, saved game is out of date.\n");
	return FALSE;
    }

    sbuf2.st_size -= sizeof Frob;
    lseek(inf, (long) sizeof Frob, 0);
    Frob = fb;
    if (!rg_load(inf, (long) sbuf2.st_size))
	return FALSE;
    Frob = 0;			/* as it was in the game that was saved */
    /*
     * we do not close the file so that we will have a hold of the
     * inode for as long as possible
     */

#ifdef notdef
#ifdef MASTER
    if (!Wizard)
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

    /*
     * defeat multiple restarting from the same place
     */
#ifdef MASTER
    if (!Wizard)
#endif
	if ((sbuf2.st_nlink != 1 || syml) && !rg_checking())
	{
	    printf("Cannot restore from a linked file\n");
	    return FALSE;
	}

#ifdef SIGTSTP
    signal(SIGTSTP, savesig);
#endif

    environ = envp;
    strncpy(File_name, file, PATH_MAX - 1);
    File_name[PATH_MAX - 1] = '\0';
    srand(getpid());
    return rg_play(File_name, inf, sbuf2.st_mtime);
}

/*
 * encwrite:
 *	Perform an encrypted write
 */
encwrite(start, size, outf)
register char *start;
unsigned int size;
FILE *outf;
{
    register char *e1, *e2;
    register int temp;
    char fb;
    extern char statlist[];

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
encread(start, size, inf)
register char *start;
unsigned int size;
int inf;
{
    register char *e1, *e2;
    register int temp;
    register int read_size, got = 0;
    char fb;
    extern char statlist[];

    fb = Frob;

    for (read_size = 0; read_size < size; read_size += got)
	if ((got = read(inf, start + read_size, size - read_size)) <= 0)
	    break;
    if (got < 0 || read_size == 0)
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
