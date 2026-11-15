/*
 * Saved games, and records of games that have ended.
 *
 * In 1983 a saved game was a copy of the game's memory.  That can no
 * longer be read back, so a game is saved here as what makes it: how it
 * started, and every key it was played with.  Rogue takes all its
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
 *    whether an S saves it or the end of its input does.  A game that
 *    is given back is then always waiting for a command, and never in
 *    the middle of one, at a question that is no longer on the screen.
 *
 *  - Keep a saved game from being used twice, as 1983 did.  The file is
 *    removed once it has been played back and found good.
 *
 *  - Trust nothing in a file.  Anyone can write one, so everything in
 *    its head is checked before it is used, and while its keys are
 *    played back the game starts no shell, writes no file and records
 *    no score.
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
 *    input, is not recorded.
 *
 * How the rest of the game comes here:
 *
 *	readchar()	asks rg_replay() for a key being played back, and
 *			gives rg_key() each key it reads from the player
 *	command()	tells rg_safe() when it is about to read a
 *			command; S is save_game(), and + asks rg_passwd()
 *	auto_save(), save_file()
 *			ask rg_fresh() whether the player has typed
 *			anything
 *	save.c		save_file() writes a game with rg_save(), and
 *			restore() reads one with rg_load(), asks
 *			rg_checking() whether it is a record, and starts
 *			it with rg_play()
 *	score()		tells rg_result() how the game ended
 *	extern.h	sends refresh() and wrefresh() to rg_wrefresh(),
 *			and erasechar() and killchar() to rg_erasechar()
 *			and rg_killchar()
 *	shell(), total_winner()
 *			ask rg_playing() whether to leave the world alone
 *	auto_save(), my_exit()
 *			ask it too, and have rg_refuse() give up on a
 *			file whose playing back they are cutting short
 *
 * A restore, from start to finish:
 *
 *  1. restore() opens the file and reads the version; rg_load() reads
 *     the rest and checks it.
 *  2. rg_play() sets the dungeon number, the options and the size of
 *     the screen as they were, and restore() returns to main().
 *  3. main() goes on as for a new game and makes the same dungeon.  The
 *     game starts to read keys, and rg_replay() gives it the saved ones.
 *  4. When they are gone, rg_replay() sees that the game has come to the
 *     check in the file, uses the file up, draws the screen, and lets
 *     readchar() read from the player.
 *
 * Checking a record goes the same way as far as score(), or the end of
 * its keys, where rg_verdict() says how it came out and exits.
 */

#include <curses.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <string.h>
#include <ctype.h>

#include "rogue.h"

extern char version[], *realloc();

/*
 * The file.  A saved game and a record have the same form: one byte
 * that is 0, the Frob byte that encwrite() starts from, and then,
 * encrypted by encwrite() in one piece,
 *
 *	the version, and the null that ends it
 *	keys format dungeon lines cols erase kill wizard password
 *	    opt0 opt1 opt2 opt3 opt4 opt5 opt6 restores check
 *	how a b c level
 *	name
 *	fruit
 *	the keys, to the end of the file
 *
 * The line that starts with "keys" is how the game started:
 *
 *	format		KEYS_FORMAT; a file with any other is refused
 *	dungeon		the dungeon number, which the random numbers
 *			start from
 *	lines cols	the size of the screen
 *	erase kill	the characters get_str() takes to rub out a
 *			character or the line, as the terminal had them
 *	wizard		1 if the game started as the wizard's
 *	password	1 if the wizard's password was given with + in
 *			the game: the keys hold only a Y or an N for
 *			whether it was right
 *	opt0 ... opt5	terse, flush, jump, seefloor, passgo and
 *			tombstone, each 0 or 1
 *	opt6		the inventory style
 *	restores	how many times the game has been restored
 *	check		what rg_state() makes of the game after its last
 *			key, in hex
 *
 * The line after it says whether the game is still to be played, or how
 * it ended:
 *
 *	play 0 0 0 level		a saved game
 *	score flags gold monster level	a record: the game was scored,
 *					and this is what score() was
 *					given
 *
 * A game restored from a file with wizard or password set needs the
 * wizard's password again.  The check of a saved game takes in the map;
 * that of a record does not.
 *
 * The encryption is 1983's and its keys are in the source, so it hides
 * nothing from whoever means to write a file.  It is the checking of
 * the head, the playing of the keys and the check they must come to
 * that a file is held to.
 */
#define KEYS_FORMAT	2		/* the version of the format */
#define HEADROOM	1024		/* more than the head of a file takes */
#define MAXINP		50		/* longest name or fruit: options.c */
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
static char *Pname;			/* the file the game was to save itself
					   in when its keys began */
static long Safe_n = -1;		/* keys it had when it last waited for
					   a command: -1 if it never has */
static unsigned long Safe_check;	/* and the check of the game then */
static long Restores;			/* times the game has been restored */
static bool Verifying;			/* the file read is a record to check */
static bool Paused;			/* the keys being read are not kept */
static long Pseed;			/* the seed when they began */
static bool Atcmd;			/* the key asked for is a command */
static bool Fresh;			/* the game was given back, and has had
					   no key from the player since */
static bool Pass_ok;			/* the wizard's password was given when
					   the file was restored */

/*
 * How the game in the file read ended, when the file is a record: what
 * score() was given, and the level
 */
static struct {
    int e_flags, e_gold, e_monst, e_level;
} End;

#ifndef O_NOFOLLOW
#define O_NOFOLLOW	0
#endif

/*
 * How the game started: noted by rg_start() in a new game, and read from
 * the file by rg_load() in one restored.  It is written at the head of
 * every file the game makes.
 */
static struct {
    bool s_started;			/* how the game started is noted */
    long s_dnum;
    int s_lines, s_cols, s_erase, s_kill, s_wizard, s_pass;
    int s_opt[7];
    char s_name[MAXSTR], s_fruit[MAXSTR];
} Start;				/* how the game started */

/*
 * The options, which a saved game keeps as they were when the game
 * started: the ones that are on or off, and then the inventory style
 */
static bool *Bopts[] = {
    &Terse, &Fight_flush, &Jump, &See_floor, &Passgo, &Tombstone
};
#define NBOPTS	(sizeof Bopts / sizeof Bopts[0])
#define NOPTS	(NBOPTS + 1)
static char *rd_str();
static rg_put(), rg_verdict(), rg_ok_str(), rg_setopts();

#undef erasechar			/* the terminal's own */
#undef killchar

#define GETOPT(i)	((i) < NBOPTS ? (int) *Bopts[i] : Inv_type)
#define SETOPT(i, v)	((i) < NBOPTS ? (*Bopts[i] = (v) != 0) : (Inv_type = (v)))

/*
 * rg_start:
 *	Note how the game started: the dungeon number, the size of the
 *	screen, the terminal's erase and kill characters, whether it is
 *	the wizard's, the options, the name and the fruit.  A game played
 *	back has to be started the same way to come out the same, so
 *	these go at the head of every file.  rg_replay() calls this at
 *	each key and it does its work at the first, when ROGUEOPTS and
 *	the terminal have been gone by and nothing has yet been typed.
 */
rg_start()
{
    register int i;

    if (Start.s_started)
	return;
    Start.s_started = TRUE;
    Start.s_dnum = Dnum;
    Start.s_lines = LINES;
    Start.s_cols = COLS;
    Start.s_erase = (unsigned char) erasechar();
    Start.s_kill = (unsigned char) killchar();
#ifdef MASTER
    Start.s_wizard = Wizard;
#endif
    for (i = 0; i < NOPTS; i++)
	Start.s_opt[i] = GETOPT(i);
    strcpy(Start.s_name, Whoami);
    strcpy(Start.s_fruit, Fruit);
}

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
 *	typed before it.  So does the end of the input, wherever it
 *	comes: if that is in the middle of a command, at a question or a
 *	--More--, the keys of the command it cuts short are left out.  A
 *	game that is given back is then waiting for a command, with on
 *	the screen what was there when it waited before.
 *
 *	Nothing is noted while a file is played back: rg_replay() notes
 *	where the file ends as it hands the game over, which it does only
 *	for a key asked for from here.
 */
rg_safe()
{
    Atcmd = TRUE;
    if (rg_playing() || Keyroom < 0)
	return;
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
 *	asks, so as to leave the world alone meanwhile: shell() starts no
 *	shell, total_winner() does not wait at its banner, save_game()
 *	refuses, and rg_wrefresh() draws nothing.  auto_save() and
 *	my_exit() ask too, and give up on a file that a signal or an exit
 *	stops while it is being played back, so that a record is never
 *	taken for good because its check was cut short.
 */
rg_playing()
{
    return Pfd >= 0;
}

/*
 * rg_fresh:
 *	Has the game been given back from a file and had no key from the
 *	player since?  It is saved again at the end of the input, and
 *	the exit is then with 1, so that a saved game is not taken for a
 *	record that was checked and found good by whoever goes by the
 *	exit status.
 */
rg_fresh()
{
    return Fresh;
}

/*
 * rg_checking:
 *	Is the file that was read a record to check, and not a game to go
 *	on with?  restore() asks.  A saved game is removed as it is given
 *	back, and so may have only one name; a record is kept, and may be
 *	a link or have as many names as it likes.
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
 *	none of those keys.  This one may: a second question of a save
 *	has endmsg() look around the hero, and a monster beside a hero
 *	who is seeing things is drawn as a letter picked at random.  So
 *	the seed is put back as it was, and the two games go on with the
 *	same chances.  Nor does a game played back show the questions
 *	asked between the two, so they are not kept as the last message,
 *	which ^P shows again.
 */
rg_pause()
{
    Paused = TRUE;
    Pseed = Seed;
    Save_msg = FALSE;
}

rg_unpause(keys)
char *keys;
{
    Paused = FALSE;
    Seed = Pseed;
    Save_msg = TRUE;
    while (*keys != '\0')
	rg_key(*keys++);
}

#ifdef MASTER
/*
 * rg_passwd:
 *	The + command asks for the wizard's password here, and is told
 *	whether it was right.  passwd() reads it as before.  The password
 *	must never be in a file, so the keys it is typed with are left
 *	out and a Y or an N is kept in their place.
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
 *	line.  extern.h sends erasechar() and killchar() here.  They are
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
 *	of date, and a dead hero is refused as he was in 1983.  Then
 *	the file is removed, unless the game is the wizard's, so that it
 *	cannot be restored a second time, as in 1983; where its keys end
 *	is noted as the place to save the game from; the name of the
 *	file to save in is put back; the top line says which file this
 *	was; the screen is drawn, for the first time; and the game is the
 *	player's.
 */
rg_replay(cp)
char *cp;
{
    register int x, y;
    register char *sp;
    char buf[MAXSTR];

    rg_start();
    if (Pfd < 0)
	return FALSE;
    if (Played == 0)		/* playit() has gone by ROGUEOPTS again */
    {
	rg_setopts();
	free(Pname);
	Pname = strdup(File_name);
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
    if (Pstats.s_hpt <= 0)
	rg_refuse("\"He's dead, Jim\"");
    Safe_n = Nkeys;		/* a game saved now is the one in the file */
    Safe_check = Check;
#ifdef MASTER
    if (!Wizard)
#endif
	if (unlink(Pfile) < 0)
	    rg_refuse("Cannot unlink file");
    close(Pfd);
    Pfd = -1;
    /*
     * The keys may have named another file to save the game in.  It
     * goes on with the name it had when they began, as restore() gave
     * it one in 1983.
     */
    if (Pname != NULL)
	strcpy(File_name, Pname);
    if (Restores < 1000000000L)
	Restores++;
    /*
     * Show which file it was on the top line, but not as a message:
     * the game goes on exactly as it was when it was saved, with any
     * message it was showing then still the one it has.
     */
    for (x = 0; x < COLS - 28 && x < MAXSTR - 1 && Pfile[x] != '\0'; x++)
	buf[x] = Pfile[x] < ' ' || Pfile[x] > '~' ? '?' : Pfile[x];
    buf[x] = '\0';
    getyx(stdscr, y, x);
    sp = ctime(&Pmtime);
    mvprintw(0, 0, "%s: %.24s", buf, sp == NULL ? "" : sp);
    clrtoeol();
    move(y, x);
    clearok(curscr, TRUE);
    touchwin(stdscr);
    refresh();
    return FALSE;
}

/*
 * save_game:
 *	Implement the "save game" command.  The game to be saved is the
 *	one that last waited for a command, as rg_safe() noted it.  Have
 *	save_it() in save.c ask where to save and write the file; it
 *	comes back only if no save was made.
 */
save_game()
{
    /*
     * A saved game never holds a save of its own: its keys stop at the
     * S that saved it.  One that asks for a save was not written by
     * the game.
     */
    if (rg_playing())
	rg_refuse("Sorry, saved game is damaged.");
    if (Keyroom < 0)
    {
	msg("this game has gone on too long to be saved");
	return;
    }
    /*
     * The S, a count typed before it and the keys of the save itself
     * are left out of the game.  If no save is made, a space takes
     * their place: the command that does nothing and takes no time, as
     * that S did.
     */
    Nkeys = Safe_n;
    rg_pause();
    save_it();
    if (Mpos != 0)
    {
	/*
	 * A save that failed has said why on the top line.  Have that
	 * read before the game goes on.  Left there, it would make the
	 * game's next message wait for a space, and a game played back
	 * has no such line and does not wait.
	 */
	mvaddstr(0, Mpos > COLS - 8 ? COLS - 8 : Mpos, "--More--");
	refresh();
	wait_for(' ');
	msg("");
    }
    rg_unpause(" ");
}

/*
 * rg_put:
 *	Write the game to savef, after the byte that starts a file: the
 *	version and its null, the line on how the game started with check
 *	at its end, the line on how it ended, from how, a, b, c and the
 *	level, the name, the fruit and the keys.  A saved game and a
 *	record are both written here.  It all goes out through encwrite()
 *	in one piece, so that encread() can take it back the same way.
 *	Return FALSE if there is no memory to put it together in.
 */
static
rg_put(savef, check, how, a, b, c)
FILE *savef;
unsigned long check;
char *how;
int a, b, c;
{
    register char *rec, *rp;

    if ((rec = malloc((unsigned int) (HEADROOM + Nkeys))) == NULL)
	return FALSE;
    strcpy(rec, version);
    rp = rec + strlen(version) + 1;
    snprintf(rp, HEADROOM - (rp - rec), "keys %d %ld %d %d %d %d %d %d %d %d %d %d %d %d %d %ld %lx\n%s %d %d %d %d\n%s\n%s\n",
	KEYS_FORMAT, Start.s_dnum, Start.s_lines, Start.s_cols,
	Start.s_erase, Start.s_kill, Start.s_wizard, Start.s_pass,
	Start.s_opt[0], Start.s_opt[1], Start.s_opt[2], Start.s_opt[3],
	Start.s_opt[4], Start.s_opt[5], Start.s_opt[6],
	Restores, check, how, a, b, c, Level,
	Start.s_name, Start.s_fruit);
    rp += strlen(rp);
    if (Nkeys > 0)
	memcpy(rp, Keys, Nkeys);
    encwrite(rec, (unsigned int) (rp + Nkeys - rec), savef);
    free(rec);
    return TRUE;
}

/*
 * rg_save:
 *	Write the game to savef as a saved game: the game as it was when
 *	it last waited for a command, with the check rg_safe() worked out
 *	there.  save_file() has written the byte that starts the file.
 *	This is called for an S, and by auto_save() at the end of the
 *	input, which may have come in the middle of a command: the keys
 *	of that command are dropped.  Return FALSE if the game has never
 *	waited for a command, has more keys than could be kept, or there
 *	is no memory to put the file together in.
 */
rg_save(savef)
FILE *savef;
{
    if (Keyroom < 0 || Safe_n < 0)
	return FALSE;
    Nkeys = Safe_n;
    return rg_put(savef, Safe_check, "play", 0, 0, 0);
}

/*
 * rg_load:
 *	Read a saved game or a record from inf: size bytes, from the
 *	version on, which restore() has found to be this game's.
 *
 *	Anyone may have written the file, so nothing in it is used until
 *	it has been looked at: how long it is, every number in its head
 *	and the range that number has to lie in, and the name and the
 *	fruit, which have to be what the game would have taken.  A file
 *	that fails is refused as damaged.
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
    n = -1;
    keys = data + strlen(version) + 1;
    if (got != size
	|| sscanf(keys, "keys %9d %18ld %9d %9d %9d %9d %9d %9d"
		" %9d %9d %9d %9d %9d %9d %9d %18ld %8lx%n",
	    &form, &Start.s_dnum, &Start.s_lines, &Start.s_cols,
	    &Start.s_erase, &Start.s_kill, &Start.s_wizard, &Start.s_pass,
	    &Start.s_opt[0], &Start.s_opt[1], &Start.s_opt[2],
	    &Start.s_opt[3], &Start.s_opt[4], &Start.s_opt[5],
	    &Start.s_opt[6], &Restores, &Check, &n) != 17
	|| n < 0 || keys[n] != '\n' || form != KEYS_FORMAT
	|| Start.s_lines < NUMLINES || Start.s_cols < NUMCOLS
	|| Start.s_lines > 1000 || Start.s_cols > 1000
	|| Start.s_erase < 0 || Start.s_erase > 255
	|| Start.s_kill < 0 || Start.s_kill > 255
	|| (Start.s_wizard & ~1) != 0 || (Start.s_pass & ~1) != 0
	|| Start.s_opt[NBOPTS] < INV_OVER || Start.s_opt[NBOPTS] > INV_CLEAR
	|| Restores < 0 || Restores > 1000000000L
	|| (keys = rd_str(keys + n + 1, data + got, hbuf)) == NULL
	|| sscanf(hbuf, "%79s %9d %9d %9d %9d", how, &End.e_flags, &End.e_gold,
	    &End.e_monst, &End.e_level) != 5
	|| (strcmp(how, "play") != 0 && strcmp(how, "score") != 0)
	|| (keys = rd_str(keys, data + got, Start.s_name)) == NULL
	|| (keys = rd_str(keys, data + got, Start.s_fruit)) == NULL
	|| !rg_ok_str(Start.s_name) || !rg_ok_str(Start.s_fruit)
	|| data + got - keys > MAXKEYS)
    {
	printf("Sorry, saved game is damaged.\n");
	return FALSE;
    }
    for (bad = FALSE, i = 0; i < NBOPTS; i++)
	if ((Start.s_opt[i] & ~1) != 0)
	    bad = TRUE;
    if (bad)
    {
	printf("Sorry, saved game is damaged.\n");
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
#ifdef MASTER
	char *pw, *crypt(), *getpass();

	/* a wizard started with rogue "" has given it already */
	Pass_ok = Wizard || ((pw = getpass("Wizard's password: ")) != NULL
	    && (pw = crypt(pw, "mT")) != NULL && strcmp(PASSWD, pw) == 0);
	if (Start.s_wizard && !Pass_ok)
	{
	    printf("Sorry, saved game needs the wizard's password.\n");
	    return FALSE;
	}
#else
	printf("Sorry, saved game is a wizard's.\n");
	return FALSE;
#endif
    }
#ifdef MASTER
    Wizard = Start.s_wizard;		/* as the game started */
    if (Wizard)
	Player.t_flags |= SEEMONST;
    else
	Player.t_flags &= ~SEEMONST;
#endif
#ifdef TIOCGWINSZ
    if (!Verifying && isatty(1) && ioctl(1, TIOCGWINSZ, &ws) == 0
	&& ws.ws_row != 0
	&& (ws.ws_row < Start.s_lines || ws.ws_col < Start.s_cols))
    {
	printf("Sorry, this saved game needs a terminal with %d lines and %d columns.\n", Start.s_lines, Start.s_cols);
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
 *	dungeon number, the options, the name, the fruit and the size of
 *	screen it started with, and note the file, which rg_replay() will
 *	use up and name on the top line.  Then return to restore(), and
 *	so to main(), which goes on as for a new game and makes the same
 *	dungeon; from there readchar() gets its keys from rg_replay().
 *	Return FALSE if there is no memory for the name of the file.
 */
rg_play(file, inf, mtime)
char *file;
int inf;
time_t mtime;
{
    char buf[MAXSTR];

    Dnum = Seed = Start.s_dnum;
    rg_setopts();
    sprintf(buf, "%d", Start.s_lines);
    setenv("LINES", buf, 1);
    sprintf(buf, "%d", Start.s_cols);
    setenv("COLUMNS", buf, 1);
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
 *	Give the game the options, the name and the fruit it started
 *	with.  rg_play() does so before the dungeon is made, and
 *	rg_replay() again at the first key played back, as playit() has
 *	gone by ROGUEOPTS in between.
 */
static
rg_setopts()
{
    register int i;

    for (i = 0; i < NOPTS; i++)
	SETOPT(i, Start.s_opt[i]);
    strcpy(Whoami, Start.s_name);
    strcpy(Fruit, Start.s_fruit);
}

/*
 * rg_ok_str:
 *	Could the game have been given this name or fruit?  It takes up
 *	to MAXINP characters that can be printed, from ROGUEOPTS or from
 *	get_str().  A file with anything else was not written by the
 *	game.
 */
static
rg_ok_str(s)
register char *s;
{
    register char *sp;

    for (sp = s; *sp != '\0'; sp++)
	if (!isprint((unsigned char) *sp))
	    return FALSE;
    return sp - s <= MAXINP;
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
    static char *how[] = {
	"killed by", "quit", "a total winner", "killed with the Amulet by"
    };
    char *killname();

    endwin();
    printf("\n");
    if (!ok)
    {
	printf("Sorry, the game does not end as its file says.\n");
	exit(1);
    }
    printf("The game ends as its file says: ");
    if (End.e_flags >= 0 && End.e_flags < 4)
	printf("%s", how[End.e_flags]);
    if (End.e_flags == 0 || End.e_flags == 3)
	printf(" %s", killname((char) End.e_monst, TRUE));
    printf(" on level %d with %d gold.\n", End.e_level, End.e_gold);
    if (Restores != 0)
	printf("The file says it was restored %ld time%s.\n", Restores,
	    Restores == 1 ? "" : "s");
    exit(0);
}

/*
 * rg_result:
 *	score() is about to record a game that ended with amount of gold
 *	in the way flags says, killed by monst.  It comes here too when
 *	it only shows the scores, with flags below 0, and there is
 *	nothing to do then.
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
 *	could be kept is not recorded.  Return FALSE if a record was
 *	asked for and none was made, for score() to say so.
 */
rg_result(amount, flags, monst)
int amount, flags;
char monst;
{
    register char *path;
    register FILE *outf;
    register int fd, ok;
    bool made;
    struct stat sb, scb;

    if (flags < 0 || !Start.s_started)	/* only showing the scores */
	return TRUE;
    if (Verifying)
	rg_verdict(End.e_flags == flags && End.e_gold == amount
	    && End.e_monst == monst && Played == Nplay
	    && End.e_level == Level && rg_state(FALSE) == Check);
    if (rg_playing())		/* no saved game holds its own end */
	rg_refuse("Sorry, saved game is damaged.");
    if ((path = getenv("ROGUE_RECORD")) == NULL || *path == '\0')
	return TRUE;
    if (Keyroom < 0)
	return FALSE;
    made = lstat(path, &sb) < 0;	/* there is no such file yet */
    if ((fd = open(path, O_WRONLY|O_CREAT|O_NONBLOCK|O_NOFOLLOW, 0600)) < 0)
	return FALSE;
    if (fstat(fd, &sb) < 0 || (sb.st_mode & S_IFMT) != S_IFREG
	|| sb.st_uid != getuid() || sb.st_nlink != 1
	|| (fstat(Fd, &scb) == 0 && scb.st_dev == sb.st_dev
	    && scb.st_ino == sb.st_ino)
	|| ftruncate(fd, 0L) < 0
	|| (outf = fdopen(fd, "w")) == NULL)
    {
	close(fd);
	if (made)
	    unlink(path);
	return FALSE;
    }
    putc(0, outf);		/* the byte that starts a file */
    ok = rg_put(outf, rg_state(FALSE), "score", flags, amount, monst)
	&& !ferror(outf);
    if (fclose(outf) == EOF || !ok)
    {
	unlink(path);
	return FALSE;
    }
    return TRUE;
}

/*
 * rg_wrefresh:
 *	Bring a window up to date on the screen, unless a file is being
 *	played back.  extern.h sends refresh() and wrefresh() here.  A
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
