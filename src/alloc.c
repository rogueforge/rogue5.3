/*
 * The game's own storage allocator.  Everything it hands out, and
 * all of its own bookkeeping, is in the game's data, so that a saved
 * game holds it.
 *
 * A saved game is no more than an image of the game's data, read back
 * over the running game's.  When one has been, rg_rebase() moves its
 * pointers to where this run of the game was loaded, and it and
 * rg_restored() look at what the image holds before the game goes on
 * with it: that the storage adds up, that nothing the game keeps
 * points into it anywhere but into a block in use, and that nothing
 * points into the code but at a function the game keeps a pointer to.
 * A damaged or altered saved game that fails any of these is refused.
 */

#define _GNU_SOURCE			/* for dl_iterate_phdr() on Linux */
#include <link.h>

#ifdef __SANITIZE_ADDRESS__
#include <stdlib.h>
#include <sanitizer/asan_interface.h>
#define NOCHECK	__attribute__((no_sanitize_address))
#define TWICE(cp)	rg_twice(cp)
#else
#define ASAN_POISON_MEMORY_REGION(addr, size)
#define ASAN_UNPOISON_MEMORY_REGION(addr, size)
#define NOCHECK
#define TWICE(cp)
#endif

#define ARENA	(256 * 1024)		/* bytes of storage to hand out */

union header {
    struct {
	union header *h_next;		/* next block on the free list */
	unsigned long h_units;		/* size of block, in headers */
	unsigned long h_size;		/* bytes in use, 0 if free */
    } h;
    long h_align;
};
typedef union header HEADER;

#define NHEADERS	(ARENA / sizeof (HEADER))
#define UNITS(n)	(((n) + sizeof (HEADER) - 1) / sizeof (HEADER) + 1)

/*
 * This file is linked last and these are its only variables, so that
 * they are the last of the game's data: arena of what starts out
 * unset, and heap of what starts out set.
 */
static HEADER arena[NHEADERS];
static struct {
    HEADER *h_top;			/* storage never yet handed out */
    HEADER *h_free;			/* blocks handed back */
    HEADER *volatile h_base;		/* where the game is in memory */
    int h_guarded;			/* the sanitizer guards are set */
    int h_badcode;			/* rg_rebase() found a pointer into
					   the code that it may not hold */
} heap = { arena, 0, arena, 0, 0 };

char *const rg_edata = (char *) (&heap + 1);
char *const rg_ebss = (char *) &arena[NHEADERS];

/*
 * The last of the game's strings, as Release in vers.c is the first.  How
 * far apart they are tells a build whose strings differ from this one.
 */
char *const rg_estr = "the last of rogue's strings";

/*
 * Where the game's code ends, and where its saved data and bss start
 * (both in vers.c, which is linked first).
 */
extern char etext[], version[], rg_bss[];

/*
 * The only functions a saved game may point at.  The one place the
 * game keeps pointers to functions in its variables is d_list, the
 * daemons and fuses, and these are all the functions it is ever
 * given.  The game's other tables of functions, optlist[] and
 * P_actions[], never change and are declared const, so that they are
 * not in the saved data at all.  A function given to d_list must be
 * listed here as well, or no game saved while it is waiting there can
 * be restored.
 */
int	come_down(), doctor(), land(), nohaste(), rollwand(), runners(),
	sight(), stomach(), swander(), turn_see(), unconfuse(), unsee(),
	visuals();
static int (*const rg_code[])() = {
    come_down, doctor, land, nohaste, rollwand, runners, sight,
    stomach, swander, turn_see, unconfuse, unsee, visuals,
};

/*
 * rg_alloc:
 *	Get some storage.  New storage is used while there is any, so
 *	that a block handed back is left alone for as long as possible.
 */
NOCHECK char *
rg_alloc(nbytes)
unsigned int nbytes;
{
    register HEADER *hp, **pp;
    register unsigned long units;

    if (!heap.h_guarded)
    {
	ASAN_POISON_MEMORY_REGION(arena, sizeof arena);
	heap.h_guarded = 1;
    }
    if (nbytes == 0)
	nbytes = 1;
    units = UNITS(nbytes);
    if (heap.h_top + units <= &arena[NHEADERS])
    {
	hp = heap.h_top;
	hp->h.h_units = units;
	heap.h_top += units;
    }
    else
    {
	for (pp = &heap.h_free; (hp = *pp) != 0; pp = &hp->h.h_next)
	    if (hp->h.h_units >= units)
		break;
	if (hp == 0)
	    return 0;
	*pp = hp->h.h_next;
    }
    hp->h.h_size = nbytes;
    ASAN_UNPOISON_MEMORY_REGION(hp + 1, nbytes);
    return (char *) (hp + 1);
}

/*
 * rg_calloc:
 *	Get some storage and clear it
 */
char *
rg_calloc(n, size)
unsigned int n, size;
{
    register char *cp, *p;
    register unsigned int len = n * size;

    if (size != 0 && len / size != n)
	return 0;
    if ((cp = rg_alloc(len)) != 0)
	for (p = cp; len--; )
	    *p++ = 0;
    return cp;
}

/*
 * rg_free:
 *	Hand some storage back.  Handing the same storage back a second
 *	time does nothing.
 */
NOCHECK
rg_free(cp)
char *cp;
{
    register HEADER *hp = (HEADER *) cp - 1;

    if (hp->h.h_size == 0)
	TWICE(cp);
    else
    {
	ASAN_POISON_MEMORY_REGION(cp, hp->h.h_size);
	hp->h.h_size = 0;
	hp->h.h_next = heap.h_free;
	heap.h_free = hp;
    }
}

/*
 * rg_iscode:
 *	Is this one of the functions a saved game may point at?
 */
static
rg_iscode(p)
register long p;
{
    register int i;

    for (i = 0; i < sizeof rg_code / sizeof rg_code[0]; i++)
	if (p == (long) rg_code[i])
	    return 1;
    return 0;
}

/*
 * rg_segment:
 *	Called by dl_iterate_phdr() for each object loaded: find the
 *	segment loaded to be run that holds the function at code[2],
 *	the game's own code, and narrow the range from code[0] to
 *	code[1] to it.  Returning 1 ends the search.
 */
static int
rg_segment(info, size, code)
struct dl_phdr_info *info;
size_t size;
void *code;
{
    register long *cp = code;
    register long lo, hi;
    register int i;

    for (i = 0; i < info->dlpi_phnum; i++)
	if (info->dlpi_phdr[i].p_type == PT_LOAD
	    && (info->dlpi_phdr[i].p_flags & PF_X))
	{
	    lo = info->dlpi_addr + info->dlpi_phdr[i].p_vaddr;
	    hi = lo + info->dlpi_phdr[i].p_memsz;
	    if (cp[2] >= lo && cp[2] < hi)
	    {
		if (lo > cp[0])
		    cp[0] = lo;
		if (hi < cp[1])
		    cp[1] = hi;
		return 1;
	    }
	}
    return 0;
}

/*
 * rg_rebase:
 *	The game has been loaded somewhere other than where it was when
 *	it was saved, so move everything that pointed into it by the
 *	same amount.  The game runs from text to end, and what was
 *	saved from data to edata and from bss to ebss.  end itself
 *	counts: the storage is the last thing in the game, and h_top
 *	is there once all of it has been handed out.  Nothing says
 *	which words are pointers, so a word is taken for one by its
 *	value, and only an address something can really be at counts:
 *	the part of the storage never yet handed out is left out.
 *
 *	Each value moved that then points into the code must be one of
 *	rg_code[].  Any other sets h_badcode, and rg_restored() refuses
 *	the saved game.  The code is what lies both from text to etext
 *	and in the segment that is loaded to be run.  GNU ld puts the
 *	game's constants after etext.  lld, which FreeBSD and OpenBSD
 *	link with, puts them first, between text and the code, where a
 *	pointer to a string would otherwise be taken for one into the
 *	code.
 */
NOCHECK
rg_rebase(text, end, data, edata, bss, ebss)
char *text, *end, *data, *edata, *bss, *ebss;
{
    register long *lp;
    register int i;
    register long delta = (char *) arena - (char *) heap.h_base;
    register long lo = (long) text - delta;
    register long hi = (long) end - delta;
    register long unused = (long) heap.h_top;
    register long limit = (long) &arena[NHEADERS] - delta;
    long code[3];			/* where the code starts and ends,
					   and a function in it */

    code[0] = (long) text;
    code[1] = (long) etext;
    code[2] = (long) rg_rebase;
    dl_iterate_phdr(rg_segment, code);
    heap.h_badcode = 0;
    for (i = 0; i < 2; i++, data = bss, edata = ebss)
    {
	lp = (long *) (((long) data + sizeof (long) - 1) & ~(sizeof (long) - 1));
	for (; (char *) (lp + 1) <= edata; lp++)
	    if (*lp >= lo && *lp <= hi && !(*lp > unused && *lp < limit))
	    {
		*lp += delta;
		if (*lp >= code[0] && *lp < code[1] && !rg_iscode(*lp))
		    heap.h_badcode = 1;
	    }
    }
}

#ifdef __SANITIZE_ADDRESS__
/*
 * rg_read:
 *	Stands in for read() when a saved game is read back.  The
 *	sanitizer checks what read() writes, and there are guards
 *	between the variables being read over, so read into a buffer
 *	and copy from there without being checked.  The copy goes
 *	through a volatile pointer to keep the compiler from making
 *	a memcpy() of it, which is checked as well.
 */
NOCHECK
rg_read(fd, buf, n)
int fd;
char *buf;
unsigned int n;
{
    register char *tmp = malloc(n);
    register volatile char *to = buf;
    register int i, got;

    got = read(fd, tmp, n);
    for (i = 0; i < got; i++)
	to[i] = tmp[i];
    free(tmp);
    return got;
}

/*
 * rg_twice:
 *	Storage has been handed back a second time.  Read it where the
 *	sanitizer is looking, so that it is reported as a use of storage
 *	already handed back.
 */
rg_twice(cp)
volatile char *cp;
{
    return *cp;
}
#endif

/*
 * rg_inuse:
 *	Does p point into the part of a block in use that was asked
 *	for?  Not into a block's header, nor into a block handed back.
 */
NOCHECK
static
rg_inuse(p)
register char *p;
{
    register HEADER *hp;

    for (hp = arena; hp < heap.h_top; hp += hp->h.h_units)
	if (p < (char *) (hp + hp->h.h_units))
	    return hp->h.h_size != 0 && p >= (char *) (hp + 1)
		&& p < (char *) (hp + 1) + hp->h.h_size;
    return 0;
}

/*
 * rg_ptrsok:
 *	Does everything from start to end that points into the storage
 *	point into a block that is in use?  A word points into the
 *	storage, as rg_rebase() decides it, if it lies from the start of
 *	the arena up to h_top.
 */
NOCHECK
static
rg_ptrsok(start, end)
char *start, *end;
{
    register long *lp;

    lp = (long *) (((long) start + sizeof (long) - 1) & ~(sizeof (long) - 1));
    for (; (char *) (lp + 1) <= end; lp++)
	if (*lp >= (long) arena && *lp <= (long) heap.h_top
	    && !rg_inuse((char *) *lp))
		return 0;
    return 1;
}

/*
 * rg_restored:
 *	The storage has just been read back from a saved game.  Go
 *	through it, put the guards back around the blocks in use and
 *	make the free list again from the blocks that are not, so that
 *	the list in the file is never followed.  Returns zero, and the
 *	saved game is refused, if any of these is so:
 *	  - rg_rebase() found a pointer into the code that is not one
 *	    of rg_code[];
 *	  - the blocks do not add up, so that a damaged file cannot
 *	    keep the walk from ending;
 *	  - anything the game keeps, in its own variables or in a block
 *	    in use, points into the storage anywhere but into a block
 *	    in use.  The game would otherwise read and write a block
 *	    handed back, or the storage's own bookkeeping, as a monster
 *	    or an object.
 */
NOCHECK
rg_restored()
{
    register HEADER *hp;
    register unsigned long top;

    top = (char *) heap.h_top - (char *) arena;
    if (heap.h_badcode || top > sizeof arena || top % sizeof (HEADER) != 0)
	return 0;
    ASAN_POISON_MEMORY_REGION(arena, sizeof arena);
    heap.h_free = 0;
    for (hp = arena; hp < heap.h_top; hp += hp->h.h_units)
    {
	if (hp->h.h_units < 2 || hp->h.h_units > heap.h_top - hp
	    || hp->h.h_size > (hp->h.h_units - 1) * sizeof (HEADER))
		return 0;
	if (hp->h.h_size == 0)
	{
	    hp->h.h_next = heap.h_free;
	    heap.h_free = hp;
	}
	else
	    ASAN_UNPOISON_MEMORY_REGION(hp + 1, hp->h.h_size);
    }
    /*
     * The blocks add up, so they can be walked again: look at what
     * each block in use holds, and then at the game's own variables,
     * all of its data up to heap and all of its bss up to arena.
     */
    for (hp = arena; hp < heap.h_top; hp += hp->h.h_units)
	if (hp->h.h_size != 0 && !rg_ptrsok((char *) (hp + 1),
	    (char *) (hp + 1) + hp->h.h_size))
		return 0;
    if (!rg_ptrsok(version, (char *) &heap)
	|| !rg_ptrsok(rg_bss, (char *) arena))
	return 0;
    heap.h_guarded = 1;
    return 1;
}
