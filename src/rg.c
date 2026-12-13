/*
 * rg.c, Rogue 5.3: saved games, and records of games that have ended
 *
 * The settings come first, whose names start with G: the screen and
 * its windows, the files, how a game starts and ends, and the random
 * numbers.  Then comes what the check of a game is worked out from,
 * where the rest of the game comes here, and then what the file is
 * for and how it works.  GFORMAT,
 * GSAVESCREEN, GBOPTS, GOPT, GNAMES and all of rg_state() are part of
 * the form of a saved game: changing one makes the saved games and
 * records there already are useless.
 */

#include <curses.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <limits.h>
#include "rogue.h"

/* The screen, and the windows the map and the messages are in */
#define GLINES		LINES		/* the size the game plays on */
#define GCOLS		COLS
#define GMINLINES	NUMLINES	/* the sizes it can be */
#define GMAXLINES	SCRLINES
#define GMINCOLS	NUMCOLS
#define GMAXCOLS	NUMCOLS
#define GSAVESCREEN	1		/* a file says which size it was */
#define GMAPWIN		stdscr
#define GMSGWIN		stdscr
#define GMPOS		Mpos		/* where the message ends */
#define GHUH		Huh		/* the last message */
#define GMORE		"--More--"

/* Files */
#define GFORMAT		3		/* the version of the format */
#define GOUTFD		0		/* encwrite() is given a descriptor */
#define GSTARTFILE(f)	putc(0, f)	/* Frob, before encwrite() */
#define GFILES		File_name
#ifdef SCOREFILE
#define GSCORENAME	SCOREFILE	/* the score file, if there is one, */
#endif
#define GSCOREFD	Fd		/* and as main() opened it */

/* How a game starts */
#define GDNUM		Dnum		/* the dungeon number */
#define GDNUMTYPE	long
#define GSETDNUM(n)	(Dnum = Seed = (n))
#define GBOPTS		&Terse, &Fight_flush, &Jump, &See_floor, &Passgo, \
			&Tombstone
#define GOPT		Inv_type	/* the option that is a number */
#define GMINOPT		INV_OVER
#define GMAXOPT		INV_CLEAR
#define GNAMES		Whoami, Fruit
#define GMAXNAME	50		/* the longest a name can be */

/* The wizard, in a game built with MASTER */
#ifdef MASTER
#define GMASTER
#define GWIZARD		Wizard
#define GSETWIZARD(w)	((Wizard = (w)) ? (Player.t_flags |= SEEMONST) \
				: (Player.t_flags &= ~SEEMONST))
#else
#define GWIZARD		FALSE
#define GSETWIZARD(w)
#endif

/* How it ends */
#define GLEVEL		Level
#define GAMOUNT		int		/* what score() is given */
#define GFAULT(m)	FALSE		/* a fault in the game */
#define GDEAD		(Pstats.s_hpt <= 0)	/* not to be given back */
extern int Endsig;			/* a signal ended the winner's wait */
#define GSPACEDONE	(Endsig != 0)

/* The random numbers: where they have got to */
typedef long GRAND;
#define GGETRAND(r)	((r) = Seed)
#define GSETRAND(r)	(Seed = (r))

/*
 * The daemons and fuses, as daemon.c keeps them: it has no header to
 * take this from.  rg_state() goes by what each slot holds and how long
 * it has to go, not by its function, which is somewhere else in memory
 * in each run of the game.
 */
#define NDAEMONS	20		/* MAXDAEMONS in daemon.c */
extern struct delayed_action {
    int d_type;
    int (*d_func)();
    int d_arg;
    int d_time;
} d_list[];

/*
 * rg_state:
 *	Work out a number from what the game is like now, to tell it
 *	from a game that went another way.  It is the check kept in a
 *	file: worked out when the game is saved or ends, and again when
 *	the file has been played back, where it has to come out the
 *	same.
 *
 *	It takes in the seed, which every chance taken has changed; where
 *	the hero is and what he is like; what he carries, and which kinds
 *	of things he knows or has named; the monsters and the objects on
 *	the level; the daemons and fuses waiting; and with map, the map
 *	of the level as he has seen it, which the game keeps on the
 *	screen and nowhere else.  Addresses are left out, as they differ
 *	from run to run, and so are the top line and the status line,
 *	which can change between a key being read and its being acted on.
 *
 *	A game that has ended is worked out without the map.  Its last
 *	screen is not the map, and a tombstone has the year on it, which
 *	will not be the same when the game is checked.
 */
unsigned long
rg_state(map)
bool map;
{
    register unsigned long h = 5381;
    register THING *tp;
    register struct obj_info *op;
    register char *sp;
    register int i, y, x;
    int oy, ox;
    static struct {
	struct obj_info *k_info;
	int k_n;
    } kinds[] = {
	{ Arm_info, MAXARMORS }, { Pot_info, MAXPOTIONS },
	{ Ring_info, MAXRINGS }, { Scr_info, MAXSCROLLS },
	{ Ws_info, MAXSTICKS }, { Weap_info, MAXWEAPONS },
    };

#define MIX(v)	(h = (h * 33) ^ (unsigned long) (v))
#define MIXS(s)	for (sp = (s); sp != NULL && *sp != '\0'; sp++) MIX(*sp)
    MIX(Seed); MIX(Hero.y); MIX(Hero.x); MIX(Level); MIX(Max_level);
    MIX(Purse); MIX(Food_left); MIX(Inpack); MIX(Player.t_flags);
    MIX(No_command); MIX(Ntraps);
    MIX(Pstats.s_hpt); MIX(Pstats.s_maxhp); MIX(Pstats.s_exp);
    MIX(Pstats.s_lvl); MIX(Pstats.s_str); MIX(Pstats.s_arm);
    for (tp = Mlist; tp != NULL; tp = next(tp))
    {
	MIX(tp->t_type); MIX(tp->t_pos.y); MIX(tp->t_pos.x);
	MIX(tp->t_stats.s_hpt); MIX(tp->t_flags);
    }
    for (tp = Lvl_obj; tp != NULL; tp = next(tp))
    {
	MIX(tp->o_type); MIX(tp->o_which); MIX(tp->o_pos.y);
	MIX(tp->o_pos.x); MIX(tp->o_count);
    }
    for (tp = Pack; tp != NULL; tp = next(tp))
    {
	MIX(tp->o_type); MIX(tp->o_which); MIX(tp->o_count);
	MIX(tp->o_flags); MIX(tp->o_packch); MIXS(tp->o_label);
    }
    for (i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
	for (op = kinds[i].k_info; op < kinds[i].k_info + kinds[i].k_n; op++)
	{
	    MIX(op->oi_know);
	    MIXS(op->oi_guess);
	}
    for (i = 0; i < NDAEMONS; i++)
    {
	MIX(d_list[i].d_type); MIX(d_list[i].d_arg); MIX(d_list[i].d_time);
    }
    if (map)
    {
	getyx(stdscr, oy, ox);
	for (y = 1; y < NUMLINES - 1; y++)
	    for (x = 0; x < NUMCOLS; x++)
		MIX(mvwinch(stdscr, y, x) & A_CHARTEXT);
	wmove(stdscr, oy, ox);
    }
    return h & 0xffffffffUL;
}

/*
 * rg_ending:
 *	Say how a game that was checked ended
 */
static
rg_ending(flags, amount, monst, lev)
int flags, monst, lev;
unsigned long amount;
{
    static char *how[] = {
	"killed by", "quit", "a total winner", "killed with the Amulet by"
    };
    char *killname();

    if (flags >= 0 && flags < 4)
	printf("%s", how[flags]);
    if (flags == 0 || flags == 3)
	printf(" %s", killname((char) monst, TRUE));
    printf(" on level %d with %lu gold.\n", lev, amount);
}

/*
 * How the rest of the game comes here:
 *
 *	readchar()	asks rg_replay() for a key being played back, and
 *			gives rg_key() each key it reads from the player
 *	command()	tells rg_safe() when it is about to read a
 *			command; S is save_game(), and + asks
 *			rg_passwd()
 *	save.c		save_file() writes a game with rg_save() and
 *			asks rg_fresh() whether the player has typed
 *			anything since the game was given back, and
 *			restore() reads one with rg_load(), asks
 *			rg_checking() whether it is a record, and starts
 *			it with rg_play()
 *	score()		tells rg_result() how the game ended
 *	total_winner()	waits with rg_space() once the game is over
 *	extern.h	sends refresh() and wrefresh() to rg_wrefresh(),
 *			and erasechar() and killchar() to rg_erasechar()
 *			and rg_killchar()
 *	shell()		asks rg_playing() whether to leave the world
 *			alone
 *	auto_save(), my_exit()
 *			ask it too, and have rg_refuse() give up on a
 *			file whose playing back they are cutting short
 */

/*
 * Saved games, and records of games that have ended.
 *
 * In the original a saved game was a copy of the game's memory.  That
 * can no longer be read back, so a game is saved here as what makes it:
 * how it started, and every key it was played with.  Rogue takes all its
 * chances from one seed, the dungeon number, and nothing in it moves
 * but when a key is read, so the same start and the same keys always
 * make the same game.  Restoring a game starts it again and plays its
 * keys back to it, with nothing drawn, until it stands where it was
 * saved.
 *
 * What this file is to do:
 *
 *  - Give back exactly the game that was saved.  A number worked out
 *    from the game as it is saved, by rg_state(), goes in the file as
 *    its check.  The game played back has to come to the same number,
 *    or it is refused as out of date: that is what a rogue whose game
 *    has changed comes to, or a file whose keys have been altered.
 *
 *  - Save a game only as it stood when it last waited for a command,
 *    whether an S saves it or anything else does.  A game that
 *    is given back is then always waiting for a command, and never in
 *    the middle of one, at a question that is no longer on the screen.
 *
 *  - Keep a saved game from being used twice, as the original did.  The
 *    file is removed once it has been played back and found good.
 *
 *  - Trust nothing in a file.  Anyone can write one, so everything in
 *    its head is checked before it is used, and while its keys are
 *    played back the game starts no shell, writes no file and records
 *    no score.
 *
 *  - Refuse a file that is not as it was written.  A sum of all its
 *    bytes goes in the file, and one in which any byte has been
 *    changed, in its head, its names or its keys, comes to another.
 *
 *  - Keep out of a file what does not belong in one.  The wizard's
 *    password is never written, only whether it was right.
 *
 *  - Let someone else check a score.  When ROGUE_RECORD in the
 *    environment names a file, a game that score() is about to record
 *    is written there first, in the form of a saved game, with a line
 *    that says how it ended.  Restoring that file plays the game again
 *    and says whether it ends as the file says, and exits: with 0 if it
 *    does, 1 if it does not, and 2 for a wizard's game, which is not
 *    played at all.  A server of scores can go by that: a saved game
 *    given to it in place of a record is handed to a player who is not
 *    there, and exits with 1 at the end of its input.  A game that
 *    ends without being scored, as on a signal or at the end of its
 *    input, is not recorded, nor is one that a fault ends.
 *
 * A restore, from start to finish:
 *
 *  1. restore() opens the file and reads the version; rg_load() reads
 *     the rest and checks it.
 *  2. rg_play() sets the dungeon number, the options, the names and the
 *     size of the screen as they were, and restore() returns to main().
 *  3. main() goes on as for a new game and makes the same dungeon.  The
 *     game starts to read keys, and rg_replay() gives it the saved ones.
 *  4. When they are gone, rg_replay() sees that the game has come to the
 *     check in the file, uses the file up, draws the screen, and lets
 *     readchar() read from the player.
 *
 * Checking a record goes the same way as far as score(), or the end of
 * its keys, where rg_verdict() says how it came out and exits.
 */

extern char version[], *realloc();

/*
 * Settings that need not be given
 */
#ifndef GHUHSIZE
#define GHUHSIZE	MAXSTR		/* the room GHUH has */
#endif
#ifndef GOKSIZE				/* can the game use such a screen? */
#define GOKSIZE(l, c)	((l) >= GMINLINES && (l) <= GMAXLINES \
			    && (c) >= GMINCOLS && (c) <= GMAXCOLS)
#endif
#ifndef GSPACEDONE			/* is the wait in rg_space() over? */
#define GSPACEDONE	FALSE
#endif
#ifndef GNOOP				/* the command that does nothing */
#define GNOOP		" "
#endif
#ifndef GPASSOK				/* is it the wizard's password? */
#define GPASSOK(pw)	(((pw) = crypt(pw, PASSWD)) != NULL \
			    && strcmp(PASSWD, pw) == 0)
#endif

#if GOUTFD			/* the game writes its files with write() */
#define OUTFILE		int
#define OUTOPEN(fd)	(fd)
#define OUTBAD(f)	((f) < 0)
#define OUTCLOSE(f)	close(f)
#define OUTWRITE(p, n, f)	(encwrite(p, n, f) == (n))
#else				/* or with stdio */
#define OUTFILE		FILE *
#define OUTOPEN(fd)	fdopen(fd, "w")
#define OUTBAD(f)	((f) == NULL)
#define OUTCLOSE(f)	fclose(f)
#define OUTWRITE(p, n, f)	(encwrite(p, n, f), !ferror(f))
#endif

/*
 * The file.  A saved game and a record have the same form.  All of it
 * is encrypted by encwrite(), in one piece, after whatever GSTARTFILE
 * starts the file with:
 *
 *	the version, and the null that ends it
 *	keys format dungeon lines cols erase kill wizard password
 *	    opt0 opt1 ... opt restores check sum
 *	how flags score monster level
 *	the names, GNAMES, each on a line of its own
 *	the keys, to the end of the file
 *
 * The line that starts with "keys" is how the game started:
 *
 *	format		GFORMAT; a file with any other is refused
 *	dungeon		the dungeon number, which the random numbers
 *			start from
 *	lines cols	the size of the screen the game used, when
 *			GSAVESCREEN has a file hold it
 *	erase kill	the characters get_str() takes to rub out a
 *			character or the line, as the terminal had them
 *	wizard		1 if the game started as the wizard's
 *	password	1 if the wizard's password was given during
 *			the game: the keys hold only a Y or an N for
 *			whether it was right
 *	opt0 opt1 ...	the options in GBOPTS, each 0 or 1
 *	opt		the option that is a number, GOPT, if the game
 *			has one
 *	restores	how many times the game has been restored
 *	check		what rg_state() makes of the game after its last
 *			key, in hex
 *	sum		what rg_sum() makes of every other byte of the
 *			file, in eight hex digits
 *
 * The line after it says whether the game is still to be played, or how
 * it ended:
 *
 *	play 0 0 0 level		a saved game
 *	score flags score monster level	a record: the game was scored,
 *					and this is what score() was
 *					given
 *
 * A game restored from a file with wizard or password set needs the
 * wizard's password again.  The check of a saved game takes in the map;
 * that of a record does not.
 *
 * The encryption is the original's and its key is in the source, so
 * it hides nothing from whoever means to write a file, and the sum is
 * one that anybody can work out again.  The sum turns away a file that
 * has been damaged, or changed by hand: a name in a record, an option,
 * a key.  It is the checking of the head, the playing of the keys and
 * the check they must come to that a file is held to.
 */
#define HEADROOM	1024		/* more than a file's head takes */
#define SUMLEN		8		/* the hex digits of a file's sum */
#define MAXKEYS		(16L * 1024 * 1024)	/* most keys a game may hold */

/*
 * Keys holds every key of the game so far, in order: those of the file
 * it was restored from, if any, and then those read from the player.
 * While a file is being played back, Played of its Nplay keys have been
 * given to the game, and Pfd is the file, still open; Pfd is -1 at any
 * other time.
 */
static char *Keys;			/* every key the game has read */
static long Nkeys, Keyroom;		/* how many, and room for how many:
					   -1 when no more can be kept */
static long Nplay, Played;		/* how many to play back, and played */
static unsigned long Check;		/* the check in the file read */
static char *Pfile;			/* the name of the file played back */
static int Pfd = -1;			/* and the file itself */
static time_t Pmtime;			/* when it was written */
static bool Fresh;			/* the game was given back, and has had
					   no key from the player since */
static long Safe_n = -1;		/* keys it had when it last waited for
					   a command: -1 if it never has */
static unsigned long Safe_check;	/* and the check of the game then */
static long Restores;			/* times the game has been restored */
static bool Verifying;			/* the file is a record to check */
static bool Paused;			/* the keys being read are not kept */
static GRAND Prand;			/* the random numbers as it began */
static char Phuh[GHUHSIZE];		/* and the last message */
static bool Atcmd;			/* the key asked for is a command */
static bool Pass_ok;			/* the wizard's password was given when
					   the file was restored */

/*
 * How the game in the file read ended, when the file is a record: what
 * score() was given, and the level
 */
static struct {
    int e_flags, e_monst, e_level;
    unsigned long e_amount;
} End;

#ifndef O_NOFOLLOW
#define O_NOFOLLOW	0
#endif

/*
 * The options, which a saved game keeps as they were when the game
 * started: the ones that are on or off, and then the one that is a
 * number, GOPT, if there is one
 */
static bool *Bopts[] = { GBOPTS };
#define NBOPTS	(sizeof Bopts / sizeof Bopts[0])

#ifdef GOPT
#define NOPTS	(NBOPTS + 1)
#define GETOPT(i)	((i) < NBOPTS ? (int) *Bopts[i] : GOPT)
#define SETOPT(i, v)	((i) < NBOPTS ? (*Bopts[i] = (v) != 0) \
			    : (GOPT = (v)))
#define OPTBAD(v)	((v) < GMINOPT || (v) > GMAXOPT)
#else				/* the game has no such option */
#define NOPTS	NBOPTS
#define GETOPT(i)	((int) *Bopts[i])
#define SETOPT(i, v)	(*Bopts[i] = (v) != 0)
#define OPTBAD(v)	FALSE
#endif

/*
 * The names a saved game keeps as well
 */
static char *Names[] = { GNAMES };
#define NNAMES	(sizeof Names / sizeof Names[0])

/*
 * The names of files that the options can change.  The keys of a file
 * must not choose what the game writes once it has been given back, so
 * it goes on with the names it had when they began.
 */
static char *Files[] = { GFILES };
#define NFILES	(sizeof Files / sizeof Files[0])
static char *Pnames[NFILES];

/*
 * How the game started: noted by rg_start() in a new game, and read from
 * the file by rg_load() in one restored.  It is written at the head of
 * every file the game makes.
 */
static struct {
    bool s_started;			/* how the game started is noted */
    long s_dnum;
    int s_lines, s_cols, s_erase, s_kill, s_wizard, s_pass;
    int s_opt[NOPTS];
    char s_name[NNAMES][MAXSTR];
} Start;				/* how the game started */

/*
 * The numbers that follow the dungeon number in a file.  The first two
 * are left out unless GSAVESCREEN has a file hold them.
 */
static int *Head[] = {
    &Start.s_lines, &Start.s_cols,
    &Start.s_erase, &Start.s_kill, &Start.s_wizard, &Start.s_pass
};
#define FIRSTHEAD	(GSAVESCREEN ? 0 : 2)
#define NHEAD		(sizeof Head / sizeof Head[0])

static char *rd_int(), *rd_str();
static unsigned long rg_sum();
static rg_put(), rg_verdict(), rg_ok_str(), rg_setopts(), rd_sum();

#undef erasechar			/* the terminal's own */
#undef killchar

/*
 * rg_start:
 *	Note how the game started: the dungeon number, the size of the
 *	screen, the terminal's erase and kill characters, whether it is
 *	the wizard's, the options and the names.  A game played back has
 *	to be started the same way to come out the same, so these go at
 *	the head of every file.  rg_replay() calls this at each key and
 *	it does its work at the first, when ROGUEOPTS and the terminal
 *	have been gone by and nothing has yet been typed.
 */
rg_start()
{
    register int i;

    if (Start.s_started)
	return;
    Start.s_started = TRUE;
    Start.s_dnum = GDNUM;
    Start.s_lines = GLINES;
    Start.s_cols = GCOLS;
    Start.s_erase = (unsigned char) erasechar();
    Start.s_kill = (unsigned char) killchar();
    Start.s_wizard = GWIZARD;
    for (i = 0; i < NOPTS; i++)
	Start.s_opt[i] = GETOPT(i);
    for (i = 0; i < NNAMES; i++)
	strcpy(Start.s_name[i], Names[i]);
}

/*
 * rg_key:
 *	Keep a key that readchar() has read from the player as the next
 *	key of the game.  A key read between rg_pause() and rg_unpause()
 *	is not kept.
 *
 *	The room for keys is doubled as it runs out, up to MAXKEYS.  When
 *	no more is to be had, or the game has MAXKEYS keys, Keyroom
 *	becomes -1: no more keys are kept, and the game can no longer be
 *	saved or recorded.  rg_load() takes no file with more keys than
 *	that.
 */
rg_key(c)
char c;
{
    register char *kp;
    register long room;

    Fresh = FALSE;
    if (Keyroom < 0 || Paused)
	return;
    if (Nkeys >= Keyroom)
    {
	room = Keyroom > 0 ? Keyroom * 2 : 4096;
	if (room > MAXKEYS)
	    room = MAXKEYS;
	if (Nkeys >= MAXKEYS || (kp = realloc(Keys, room)) == NULL)
	{
	    Keyroom = -1;
	    return;
	}
	Keys = kp;
	Keyroom = room;
    }
    Keys[Nkeys++] = c;
}

/*
 * rg_safe:
 *	command() is about to read a command.  That is the one place a
 *	game is saved from, so note how many keys it has had, and work
 *	out its check.
 *
 *	An S saves the game as it was here, without the S or a count
 *	typed before it.  So does whatever else calls rg_save(), wherever
 *	it comes: if that is in the middle of a command, at a question or
 *	a --More--, the keys of the command it cuts short are left out.
 *	A game that is given back is then waiting for a command, with on
 *	the screen what was there when it waited before.
 *
 *	The first time, note again the options that are on or off:
 *	playit() can have changed them since rg_start() noted them.
 *	GOPT is left as it was noted then.
 *
 *	Nothing is noted while a file is played back: rg_replay() notes
 *	where the file ends as it hands the game over, which it does only
 *	for a key asked for from here.
 */
rg_safe()
{
    register int i;

    Atcmd = TRUE;
    if (rg_playing() || Keyroom < 0)
	return;
    if (Safe_n < 0)
	for (i = 0; i < NBOPTS; i++)
	    Start.s_opt[i] = GETOPT(i);
    Safe_n = Nkeys;
    Safe_check = rg_state(TRUE);
}

/*
 * rg_refuse:
 *	Give up on a saved game that is being played back: leave curses,
 *	say why, and exit with 1.  The file is left as it was.
 */
rg_refuse(why)
char *why;
{
    endwin();
    printf("%s\n", why);
    exit(1);
}

/*
 * rg_playing:
 *	Is a file being played back?  It is from rg_play() until
 *	rg_replay() has given the game its last key, found it to be the
 *	game saved, and handed it to the player.  The rest of the game
 *	asks, so as to leave the world alone meanwhile: no shell is
 *	started, save_game() refuses, and rg_wrefresh() draws nothing.
 *	What ends the game asks too, and gives up on a file that a
 *	signal or an exit stops while it is being played back, so that a
 *	record is never taken for good because its check was cut short.
 */
rg_playing()
{
    return Pfd >= 0;
}

/*
 * rg_fresh:
 *	Has the game been given back from a file and had no key from the
 *	player since?  auto_save() can ask at the end of the input and
 *	exit with 1 if so, so that a saved game is not taken for a
 *	record that was checked and found good by whoever goes by the
 *	exit status.
 */
rg_fresh()
{
    return Fresh;
}

/*
 * rg_saveable:
 *	Is there a game to save?  There is once the game has waited for
 *	a command, unless it has had more keys than could be kept or is
 *	still being played back.  rg_save() asks, and writes nothing
 *	when there is none.
 */
rg_saveable()
{
    return !rg_playing() && Keyroom >= 0 && Safe_n >= 0;
}

/*
 * rg_checking:
 *	Is the file that was read a record to check, and not a game to go
 *	on with?  restore() asks.  A saved game is removed as it is given
 *	back, and so may have only one name; a record is kept, and may
 *	have as many names as it likes.
 */
rg_checking()
{
    return Verifying;
}

/*
 * rg_pause, rg_unpause:
 *	Leave the keys read between the two out of the game's keys, and
 *	keep keys in their place.  This is for keys that must not be in a
 *	file, as the wizard's password, or that a game played back cannot
 *	be taken through again, as the questions of a save.  What is kept
 *	in their place has to bring a game played back to where the keys
 *	left out brought this one.
 *
 *	A game played back takes no chances between the two, as it reads
 *	none of those keys, so the random numbers are put back where they
 *	were, and the two games go on with the same chances.  Nor does a
 *	game played back show the questions asked between the two, so the
 *	last message, which can be shown again, is put back as well.
 */
rg_pause()
{
    Paused = TRUE;
    GGETRAND(Prand);
    strcpy(Phuh, GHUH);
}

rg_unpause(keys)
char *keys;
{
    Paused = FALSE;
    GSETRAND(Prand);
    strcpy(GHUH, Phuh);
    while (*keys != '\0')
	rg_key(*keys++);
}

#ifdef GMASTER
/*
 * rg_passwd:
 *	The command that makes a wizard of the player asks for the
 *	wizard's password here, and is told whether it was right.
 *	passwd() reads it as before.  The password must never be in a
 *	file, so the keys it is typed with are left out and a Y or an N
 *	is kept in their place.
 *
 *	A game being played back does not ask: it takes the Y or the N
 *	from its keys.  A Y makes it the wizard's only if the password
 *	was given again when the file was restored, which rg_load() saw
 *	to.  If it was not, the game is refused there, so that a file
 *	cannot make a wizard of whoever restores it.
 */
rg_passwd()
{
    register bool ok;

    if (Played < Nplay)
    {
	if (readchar() != 'Y')
	    return FALSE;
	if (!Pass_ok)
	    rg_refuse("Sorry, saved game needs the wizard's password.");
	return TRUE;
    }
    rg_pause();
    ok = passwd();
    rg_unpause(ok ? "Y" : "N");
    if (ok)
	Start.s_pass = TRUE;
    return ok;
}
#endif

/*
 * rg_erasechar, rg_killchar:
 *	The characters get_str() takes to rub out a character or the
 *	line.  The game's erasechar() and killchar() come here.  They are
 *	the terminal's as the game started, kept in the file, so that
 *	what was typed at a prompt comes out the same when it is played
 *	back on a terminal set otherwise.
 */
rg_erasechar()
{
    return Start.s_started ? (char) Start.s_erase : erasechar();
}

rg_killchar()
{
    return Start.s_started ? (char) Start.s_kill : killchar();
}

/*
 * rg_replay:
 *	readchar() calls this before it reads a key.  While a file is
 *	being played back, put its next key in *cp and return TRUE.
 *	Return FALSE at any other time, for readchar() to read from the
 *	player.
 *
 *	The game asking for a key after the last one is where the file
 *	was written, and where it is settled.  A record was scored before
 *	its keys ran out, where rg_result() gave its verdict: one that
 *	comes here instead does not end as its file says.  A saved game
 *	has to be waiting for a command, as it was when it was saved, and
 *	to have come to the check in its file, or it is refused as out
 *	of date, as it is if GDEAD finds the hero dead.  Then the file
 *	is removed, unless the game is the wizard's, so that it cannot be
 *	restored a second time, as in the original; where its keys end is
 *	noted as the place to save the game from; the names in GFILES,
 *	which the keys can have changed, are put back; the screen is
 *	drawn, for the first time, with the name of the file on the top
 *	line; and the game is the player's.
 */
rg_replay(cp)
char *cp;
{
    register int i, x, y;
    register char *sp;
    char buf[MAXSTR];

    rg_start();
    if (Pfd < 0)
	return FALSE;
    if (Played == 0)		/* playit() may have gone by ROGUEOPTS again */
    {
	rg_setopts();
	for (i = 0; i < NFILES; i++)
	{
	    free(Pnames[i]);
	    if ((Pnames[i] = strdup(Files[i])) == NULL)
		rg_refuse("Sorry, no memory for the saved game.");
	}
    }
    if (Played < Nplay)
    {
	*cp = Keys[Played++];
	Atcmd = FALSE;
	return TRUE;
    }
    if (Verifying)		/* its keys are gone, and it was not scored */
	rg_verdict(FALSE);
    Nplay = Played = 0;
    if (!Atcmd || rg_state(TRUE) != Check)
	rg_refuse("Sorry, saved game is out of date.");
    Fresh = TRUE;
    if (GDEAD)
	rg_refuse("\"He's dead, Jim\"");
    Safe_n = Nkeys;		/* a game saved now is the one in the file */
    Safe_check = Check;
    if (!GWIZARD)
	if (unlink(Pfile) < 0)
	    rg_refuse("Cannot unlink file");
    close(Pfd);
    Pfd = -1;
    for (i = 0; i < NFILES; i++)
	strcpy(Files[i], Pnames[i]);
    if (Restores < 1000000000L)
	Restores++;
    /*
     * Show which file it was on the top line, but not as a message:
     * the game goes on exactly as it was when it was saved, with any
     * message it was showing then still the one it has.  A message
     * window of its own lies over the top of the map, so give it the
     * map as it is now.
     */
    for (x = 0; x < GCOLS - 28 && x < MAXSTR - 1 && Pfile[x] != '\0'; x++)
	buf[x] = Pfile[x] < ' ' || Pfile[x] > '~' ? '?' : Pfile[x];
    buf[x] = '\0';
    getyx(GMSGWIN, y, x);
    if (GMSGWIN != GMAPWIN)
	overwrite(GMAPWIN, GMSGWIN);
    sp = ctime(&Pmtime);
    mvwprintw(GMSGWIN, 0, 0, "%s: %.24s", buf, sp == NULL ? "" : sp);
    wclrtoeol(GMSGWIN);
    wmove(GMSGWIN, y, x);
    clearok(curscr, TRUE);
    touchwin(GMAPWIN);
    wrefresh(GMAPWIN);
    if (GMSGWIN != GMAPWIN)
    {
	wrefresh(GMSGWIN);
	wrefresh(GMAPWIN);		/* leave the cursor on the hero */
    }
    return FALSE;
}

/*
 * save_game:
 *	Implement the "save game" command.  The game to be saved is the
 *	one that last waited for a command, as rg_safe() noted it.  Have
 *	save_it() in save.c ask where to save and write the file.  Return
 *	TRUE if the game was saved, for command() to end it.
 */
bool
save_game()
{
    register int x;
    WINDOW *map;

    /*
     * A saved game never holds a save of its own: its keys stop at the
     * S that saved it.  One that asks for a save was not written by
     * the game.
     */
    if (rg_playing())
	rg_refuse("Sorry, saved game is damaged.");
    if (Keyroom < 0)
    {
	msg("This game has gone on too long to be saved.");
	return FALSE;
    }
    /*
     * The S, a count typed before it and the keys of the save itself
     * are left out of the game.  If no save is made, GNOOP takes
     * their place: the command that does nothing and takes no time, as
     * that S did.
     */
    Nkeys = Safe_n;
    rg_pause();
    map = dupwin(GMAPWIN);
    if (save_it())
	return TRUE;
    if (GMPOS != 0)
    {
	/*
	 * A save that failed has said why on the top line.  Have that
	 * read before the game goes on.  Left there, it would make the
	 * game's next message wait for a space, and a game played back
	 * has no such line and does not wait.
	 */
	x = GCOLS - strlen(GMORE);
	mvwaddstr(GMSGWIN, 0, GMPOS > x ? x : GMPOS, GMORE);
	wrefresh(GMSGWIN);
	wait_for(' ');
	msg("");
    }
    /*
     * A long name typed at a question runs on from the top line over
     * the map, which a game played back never sees.  Put the map back.
     */
    if (map != NULL)
    {
	copywin(map, GMAPWIN, 1, 0, 1, 0, GLINES - 1, GCOLS - 1, FALSE);
	delwin(map);
    }
    rg_unpause(GNOOP);
    return FALSE;
}

/*
 * rg_put:
 *	Write the game to the file f: the version and its null, the line
 *	on how the game started with check and the sum at its end, the
 *	line on how it ended, from how, flags, amount, monst and the
 *	level, the names and the keys.  The sum is worked out last, from
 *	all the rest.  A saved game and a record are both written here.
 *	It all goes out through encwrite() in one piece, so that
 *	encread() can take it back the same way.  Return FALSE if a name
 *	is one that could not be read back, there is no memory to put the
 *	file together in, or it could not all be written.  The caller
 *	closes the file, and has to see whether that worked.
 */
static
rg_put(f, check, how, flags, amount, monst)
OUTFILE f;
int flags, monst;
unsigned long check, amount;
char *how;
{
    register char *rec, *rp;
    register unsigned int len;
    register int i;
    register bool ok;
    char *hole, sum[SUMLEN + 1];

    for (i = 0; i < NNAMES; i++)
	if (!rg_ok_str(Start.s_name[i]))
	    return FALSE;
    if ((rec = malloc((unsigned int) (HEADROOM + Nkeys))) == NULL)
	return FALSE;
#define HEADLEFT	(HEADROOM - (rp - rec))
    strcpy(rec, version);
    rp = rec + strlen(version) + 1;
    snprintf(rp, HEADLEFT, "keys %d %ld", GFORMAT, Start.s_dnum);
    rp += strlen(rp);
    for (i = FIRSTHEAD; i < NHEAD; i++, rp += strlen(rp))
	snprintf(rp, HEADLEFT, " %d", *Head[i]);
    for (i = 0; i < NOPTS; i++, rp += strlen(rp))
	snprintf(rp, HEADLEFT, " %d", Start.s_opt[i]);
    snprintf(rp, HEADLEFT, " %ld %lx ", Restores, check);
    rp += strlen(rp);
    hole = rp;				/* where the sum will go */
    snprintf(rp, HEADLEFT, "%0*d\n%s %d %lu %d %d\n", SUMLEN, 0,
	how, flags, amount, monst, GLEVEL);
    rp += strlen(rp);
    for (i = 0; i < NNAMES; i++, rp += strlen(rp))
	snprintf(rp, HEADLEFT, "%s\n", Start.s_name[i]);
    if (Nkeys > 0)
	memcpy(rp, Keys, Nkeys);
    len = rp + Nkeys - rec;
    sprintf(sum, "%0*lx", SUMLEN, rg_sum(rec, (long) len, hole));
    memcpy(hole, sum, SUMLEN);
    ok = OUTWRITE(rec, len, f);
    free(rec);
    return ok;
}

/*
 * rg_save:
 *	Write the game to the file f as a saved game: the game as it was
 *	when it last waited for a command, with the check rg_safe()
 *	worked out there.  This is called for an S.  Called from the
 *	middle of a command, it drops the keys of that command.  Return
 *	FALSE if there is no game to save, or it could not be written.
 */
rg_save(f)
OUTFILE f;
{
    if (!rg_saveable())
	return FALSE;
    Nkeys = Safe_n;
    return rg_put(f, Safe_check, "play", 0, (unsigned long) 0, 0);
}

/*
 * rg_load:
 *	Read a saved game or a record from inf: size bytes, from the
 *	version on, which restore() has found to be this game's.
 *
 *	Anyone may have written the file, so nothing in it is used until
 *	it has been looked at: how long it is, every number in its head
 *	and the range that number has to lie in, the names, which have
 *	to be ones the game could have had, and the sum, which has to be
 *	what rg_sum() makes of the file as it was read.  A file that
 *	fails is refused as damaged.
 *
 *	The record of a wizard's game is not played: say so, and exit
 *	with 2.  A wizard's saved game needs the wizard's password again,
 *	asked for here unless rogue "" has asked already, and a build
 *	that has no wizard refuses it.  A game saved on a screen bigger
 *	than this terminal is refused, but not a record, as checking one
 *	draws nothing.
 *
 *	When all is well, how the game started is in Start, how it ended
 *	in End, its check in Check and its keys in Keys, for rg_play() to
 *	set going.  Return FALSE, having said why, if the file cannot be
 *	played.
 */
rg_load(inf, size)
int inf;
long size;
{
    register char *data, *keys;
    int form, n;
    long got;
    char *hole = NULL;
    unsigned long sum;
    register int i;
    bool bad;
    char how[MAXSTR], hbuf[MAXSTR];
#ifdef TIOCGWINSZ
    struct winsize ws;
#endif

    if (size > MAXKEYS + 4096 || size < (long) strlen(version) + 1
	|| (data = malloc((unsigned int) size + 1)) == NULL)
    {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    got = encread(data, (unsigned int) size, inf);
    data[got < 0 ? 0 : got] = '\0';
    keys = data + strlen(version) + 1;
    n = -1;
    bad = got != size
	|| sscanf(keys, "keys %9d %18ld%n", &form, &Start.s_dnum, &n) != 2
	|| n < 0 || form != GFORMAT
	|| (GDNUMTYPE) Start.s_dnum != Start.s_dnum;
    if (!bad)
	keys += n;
    Start.s_lines = GLINES;		/* for a file that has no size in it */
    Start.s_cols = GCOLS;
    for (i = FIRSTHEAD; i < NHEAD && !bad; i++)
	bad = (keys = rd_int(keys, Head[i])) == NULL;
    for (i = 0; i < NOPTS && !bad; i++)
	bad = (keys = rd_int(keys, &Start.s_opt[i])) == NULL
	    || (i < NBOPTS && (Start.s_opt[i] & ~1) != 0);
    n = -1;
    bad = bad || sscanf(keys, " %18ld %8lx%n", &Restores, &Check, &n) != 2
	|| n < 0 || !rd_sum(keys + n, &sum);
    if (!bad)
    {
	hole = keys + n + 1;
	n += 1 + SUMLEN;
    }
    bad = bad || sum != rg_sum(data, got, hole)
	|| !GOKSIZE(Start.s_lines, Start.s_cols)
	|| Start.s_erase < 0 || Start.s_erase > 255
	|| Start.s_kill < 0 || Start.s_kill > 255
	|| (Start.s_wizard & ~1) != 0 || (Start.s_pass & ~1) != 0
	|| OPTBAD(Start.s_opt[NOPTS - 1])
	|| Restores < 0 || Restores > 1000000000L
	|| (keys = rd_str(keys + n + 1, data + got, hbuf)) == NULL
	|| sscanf(hbuf, "%79s %9d %18lu %9d %9d", how, &End.e_flags,
	    &End.e_amount, &End.e_monst, &End.e_level) != 5
	|| (strcmp(how, "play") != 0 && strcmp(how, "score") != 0);
    for (i = 0; i < NNAMES && !bad; i++)
	bad = (keys = rd_str(keys, data + got, Start.s_name[i])) == NULL
	    || !rg_ok_str(Start.s_name[i]);
    if (bad || data + got - keys > MAXKEYS)
    {
	printf("Sorry, saved game is damaged.\n");
	free(data);
	return FALSE;
    }
    Verifying = strcmp(how, "score") == 0;
    if (Verifying && (Start.s_wizard || Start.s_pass))
    {
	printf("The game was played by a wizard, and is not checked.\n");
	exit(2);
    }
    if (Start.s_wizard || Start.s_pass)
    {
#ifdef GMASTER
	char *pw, *crypt(), *getpass();

	/* a wizard started with rogue "" has given it already */
	Pass_ok = GWIZARD || ((pw = getpass("Wizard's password: ")) != NULL
	    && GPASSOK(pw));
	if (Start.s_wizard && !Pass_ok)
	{
	    printf("Sorry, saved game needs the wizard's password.\n");
	    free(data);
	    return FALSE;
	}
#else
	printf("Sorry, saved game is a wizard's.\n");
	free(data);
	return FALSE;
#endif
    }
    GSETWIZARD(Start.s_wizard);		/* as the game started */
#ifdef TIOCGWINSZ
    if (!Verifying && isatty(1) && ioctl(1, TIOCGWINSZ, &ws) == 0
	&& ws.ws_row != 0
	&& (ws.ws_row < Start.s_lines || ws.ws_col < Start.s_cols))
    {
	printf("Sorry, this saved game needs %d lines and %d columns.\n",
	    Start.s_lines, Start.s_cols);
	free(data);
	return FALSE;
    }
#endif
    Nplay = data + got - keys;
    memmove(data, keys, Nplay);
    Keys = data;
    Keyroom = Nplay;
    Nkeys = Nplay;
    Played = 0;
    return TRUE;
}

/*
 * rg_play:
 *	Set going the file that rg_load() read.  Give the game the
 *	dungeon number, the options and the names it started with, and
 *	the size of screen, which ncurses takes from LINES and COLUMNS.
 *	Without GSAVESCREEN the size is set only for a record, which is
 *	checked on a terminal of any size.  Note the file, which
 *	rg_replay() will use up and name on the top line.
 *	Then return to restore(), and so to main(), which goes on as for
 *	a new game and makes the same dungeon; from there readchar() gets
 *	its keys from rg_replay().  Return FALSE if there is no memory
 *	for the name of the file.
 */
rg_play(file, inf, mtime)
char *file;
int inf;
time_t mtime;
{
    char buf[32];

    GSETDNUM(Start.s_dnum);
    rg_setopts();
    if (GSAVESCREEN || Verifying)
    {
	sprintf(buf, "%d", Start.s_lines);
	setenv("LINES", buf, 1);
	sprintf(buf, "%d", Start.s_cols);
	setenv("COLUMNS", buf, 1);
    }
    if ((Pfile = strdup(file)) == NULL)
    {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    Pfd = inf;
    Pmtime = mtime;
    Start.s_started = TRUE;
    return TRUE;
}

/*
 * rg_setopts:
 *	Give the game the options and the names it started with.
 *	rg_play() does so before the dungeon is made, and rg_replay()
 *	again at the first key played back, as playit() may have gone by
 *	ROGUEOPTS in between.
 */
static
rg_setopts()
{
    register int i;

    for (i = 0; i < NOPTS; i++)
	SETOPT(i, Start.s_opt[i]);
    for (i = 0; i < NNAMES; i++)
	strcpy(Names[i], Start.s_name[i]);
}

/*
 * rg_ok_str:
 *	Can this name be kept in a file and read back?  It can if it
 *	is no longer than GMAXNAME and has nothing in it that a terminal
 *	would not print, the end of a line least of all, since the name
 *	is a line of the file's head.  A file with anything else was not
 *	written by the game.
 */
static
rg_ok_str(s)
register char *s;
{
    register char *sp;

    for (sp = s; *sp != '\0'; sp++)
	if (*sp < ' ' || *sp > '~')
	    return FALSE;
    return sp - s <= GMAXNAME;
}

/*
 * rd_int:
 *	Read the next number in the head of a file into *ip, and return
 *	where it ends, or NULL if there is none there.
 */
static char *
rd_int(sp, ip)
register char *sp;
int *ip;
{
    int n = -1;

    return sscanf(sp, " %9d%n", ip, &n) == 1 && n >= 0 ? sp + n : NULL;
}

/*
 * rd_str:
 *	Copy the line at p in the head of a file, without its newline,
 *	into buf, which holds MAXSTR.  end is where what was read from
 *	the file ends.  Return where the next line starts, or NULL if
 *	this one has no end or does not fit.
 */
static char *
rd_str(p, end, buf)
register char *p;
char *end, *buf;
{
    register char *bp = buf;

    for (; p < end && *p != '\n'; p++)
	if (bp < buf + MAXSTR - 1)
	    *bp++ = *p;
	else
	    return NULL;
    if (p >= end)
	return NULL;
    *bp = '\0';
    return p + 1;
}

/*
 * rd_sum:
 *	Read the sum of a file at sp in its head: a space, SUMLEN hex
 *	digits, none of them a capital, and the end of the line.  Put it
 *	in *sump.  Return FALSE if that is not what is there.
 */
static
rd_sum(sp, sump)
register char *sp;
unsigned long *sump;
{
    register int i;
    register unsigned long sum = 0;

    if (*sp++ != ' ')
	return FALSE;
    for (i = 0; i < SUMLEN; i++, sp++)
	if (*sp >= '0' && *sp <= '9')
	    sum = sum << 4 | (unsigned long) (*sp - '0');
	else if (*sp >= 'a' && *sp <= 'f')
	    sum = sum << 4 | (unsigned long) (*sp - 'a' + 10);
	else
	    return FALSE;
    *sump = sum;
    return *sp == '\n';
}

/*
 * rg_sum:
 *	Work out the sum of a file from the n bytes of it at data,
 *	leaving out the SUMLEN at hole, where the sum itself is kept.
 *	Each byte is taken in by a step that can be undone, so two files
 *	that differ in one byte never come to the same sum.
 */
static unsigned long
rg_sum(data, n, hole)
char *data, *hole;
long n;
{
    register char *dp, *end = data + n;
    register unsigned long sum = 2166136261UL;

    for (dp = data; dp < end; dp++)
	if (dp < hole || dp >= hole + SUMLEN)
	    sum = ((sum ^ (unsigned char) *dp) * 16777619UL) & 0xffffffffUL;
    return sum;
}

/*
 * rg_verdict:
 *	The game being checked has ended, or its keys have.  Say whether
 *	it ended as its file says, and exit: with 0 if it did, and 1 if
 *	it did not.  That is all that checking a record comes to: the
 *	game scores nothing and records nothing, and the file is kept.
 *
 *	What the file says of how the game ended is printed, for whoever
 *	is checking to go by.  So is how many times it says the game was
 *	restored, which cannot be checked.
 *
 *	The verdict starts a line of its own.  main() has greeted the
 *	player by the name in the file, which can be the words of a
 *	verdict, and has ended no line since.
 */
static
rg_verdict(ok)
bool ok;
{
    endwin();
    printf("\n");
    if (!ok)
    {
	printf("Sorry, the game does not end as its file says.\n");
	exit(1);
    }
    printf("The game ends as its file says: ");
    rg_ending(End.e_flags, End.e_amount, End.e_monst, End.e_level);
    if (Restores != 0)
	printf("The file says it was restored %ld time%s.\n", Restores,
	    Restores == 1 ? "" : "s");
    exit(0);
}

/*
 * rg_result:
 *	score() is about to record a game that ended with a score of
 *	amount in the way flags says, killed by monst.  It comes here too
 *	when it only shows the scores or takes one from another machine,
 *	with flags below 0, and there is nothing to do then.
 *
 *	A record being checked gets its verdict: the game has to end as
 *	its file says, with the same numbers, when all its keys have been
 *	played, on the same level and with the same check.  A saved game
 *	never holds its own end, since a game that is over is not saved.
 *	One that comes here while it is still being played back was not
 *	written by the game, and is refused before anything is scored.
 *
 *	Any other game is written to the file ROGUE_RECORD names, if it
 *	names one, for its score to be checked by restoring that file.
 *	It is written as a saved game is, but says "score", with what
 *	score() was given, where a saved game says "play".  The file is
 *	made for the player alone, and has to be a plain file of the
 *	player's own that is not a link: not a pipe, which would wait for
 *	a reader, nor anything another can have put there, nor a file
 *	with another name as well, which would be written over under
 *	that name too, nor the score file, which it would empty.  One
 *	that cannot be written whole is removed, and so is one that was
 *	made here and then not written.  A game with more keys than
 *	could be kept is not recorded, nor is one that was ended by a
 *	fault, which is scored as killed by a bug: there is no telling
 *	that a fault comes again at the same place.  Return FALSE if a
 *	record was asked for and none was made, for score() to say so.
 */
rg_result(amount, flags, monst)
GAMOUNT amount;
int flags;
short monst;
{
    register char *path;
    register int rfd;
    OUTFILE f;
    bool made;
    struct stat sb, scb;

    if (flags < 0 || !Start.s_started)	/* only showing the scores */
	return TRUE;
    if (Verifying)
	rg_verdict(End.e_flags == flags && End.e_amount == amount
	    && End.e_monst == monst && !GFAULT(monst)
	    && Played == Nplay && End.e_level == GLEVEL
	    && rg_state(FALSE) == Check);
    if (rg_playing())		/* no saved game holds its own end */
	rg_refuse("Sorry, saved game is damaged.");
    if ((path = getenv("ROGUE_RECORD")) == NULL || *path == '\0')
	return TRUE;
    if (Keyroom < 0 || GFAULT(monst))
	return FALSE;
    made = lstat(path, &sb) < 0;	/* there is no such file yet */
    if ((rfd = open(path, O_WRONLY|O_CREAT|O_NONBLOCK|O_NOFOLLOW, 0600)) < 0)
	return FALSE;
    if (fstat(rfd, &sb) < 0 || (sb.st_mode & S_IFMT) != S_IFREG
	|| sb.st_uid != getuid() || sb.st_nlink != 1
#ifdef GSCORENAME		/* the game has a score file */
	|| (stat(GSCORENAME, &scb) == 0 && scb.st_dev == sb.st_dev
	    && scb.st_ino == sb.st_ino)
#endif
	|| (fstat(GSCOREFD, &scb) == 0 && scb.st_dev == sb.st_dev
	    && scb.st_ino == sb.st_ino)
	|| ftruncate(rfd, 0L) < 0 || (f = OUTOPEN(rfd), OUTBAD(f)))
    {
	close(rfd);
	if (made)
	    unlink(path);
	return FALSE;
    }
    GSTARTFILE(f);
    made = rg_put(f, rg_state(FALSE), "score", flags,
	(unsigned long) amount, (int) monst);
    if (OUTCLOSE(f) != 0 || !made)
    {
	unlink(path);
	return FALSE;
    }
    return TRUE;
}

/*
 * rg_space:
 *	Wait for a space once the game is over.  readchar() would have
 *	auto_save() end the game when its input is gone, before score()
 *	had recorded it.  A read that a signal cuts short is made again,
 *	unless GSPACEDONE says the signal was to end the wait.
 *	Here the end of the input ends the wait, as a space does.  The
 *	space is not one of the game's keys, so a game played back does
 *	not wait.
 */
rg_space()
{
    char c;

    do
	errno = 0;
    while (!rg_playing()
	&& (read(0, &c, 1) == 1 ? c != ' ' : errno == EINTR && !GSPACEDONE));
}

/*
 * rg_wrefresh:
 *	Bring a window up to date on the screen, unless a file is being
 *	played back.  The game's refresh() and wrefresh() come here.  A
 *	game played back goes through every screen it went through
 *	before, and none of them is drawn: rg_replay() draws the screen
 *	once, when the game is handed to the player.
 */
#undef wrefresh
rg_wrefresh(win)
WINDOW *win;
{
    return rg_playing() ? OK : wrefresh(win);
}

/*
 * __asan_default_options:
 *	The address sanitizer's settings when nothing else gives them; in
 *	a build without it nothing calls this.  The game never gives back
 *	what it has when it exits, so do not report that as storage lost.
 */
const char *
__asan_default_options()
{
    return "detect_leaks=0";
}
