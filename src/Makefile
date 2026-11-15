#
# Makefile for building rogue 5.3 with gcc or clang, on Linux and on
# FreeBSD, NetBSD and OpenBSD.
#
# CFLAGS may be replaced.  REQUIRED is what the 1983 source needs:
#
#   -std=gnu89 -w	C from before the 1989 standard, and quiet about it
#   -Wno-return-type -Wno-incompatible-function-pointer-types
#			clang makes errors of these in old C; gcc ignores
#			the ones it does not know
#   -fsigned-char	a char is taken to be able to hold a negative number
#   -D_FILE_OFFSET_BITS=64
#			stat() works on any file on a 32-bit system as well
#
# SCOREFILE says where the scores are kept.
# 'make install' makes the score file, empty.  After changing SCOREFILE
# or DEFS, 'make clean' first.
# MAXLOAD (with LOADAV) and MAXUSERS (with UCOUNT) can be given in DEFS,
# and MASTER for a wizard's build, which also needs CRLIB='-lcurses
# -lcrypt' where crypt() is in a library of its own, as on Linux.  A
# wizard's build and a plain one do not take each other's saved games.
#
CC=	cc
CFLAGS=	-O2 -g
SCOREFILE= $(HOME)/.local/games/rogue5.3/scorefile
SF=	-DSCOREFILE='"$(SCOREFILE)"'
REQUIRED= -std=gnu89 -w -Wno-return-type \
	-Wno-incompatible-function-pointer-types -fsigned-char \
	-D_FILE_OFFSET_BITS=64 $(SF) $(DEFS)
CRLIB=	-lcurses
OBJS=	vers.o extern.o armor.o chase.o command.o daemon.o \
	daemons.o fight.o init.o io.o list.o main.o misc.o \
	monsters.o move.o new_level.o options.o pack.o passages.o potions.o \
	rg.o rings.o rip.o rooms.o save.o scrolls.o sticks.o things.o \
	weapons.o wizard.o mach_dep.o

rogue: $(OBJS)
	$(CC) $(CFLAGS) $(REQUIRED) $(LDFLAGS) -o rogue $(OBJS) $(CRLIB)

.c.o:
	$(CC) $(CFLAGS) $(REQUIRED) -c $<

$(OBJS): rogue.h extern.h

.PHONY: install check clean

install:
	(umask 022 && mkdir -p "$$(dirname "$(SCOREFILE)")")
	test -f "$(SCOREFILE)" || (umask 077 && : > "$(SCOREFILE)")

#
# 'make check' builds check/rogue with the address
# sanitizer, which stops it with a report on any use of memory outside
# what it may use.  DUMP keeps rogue from catching the fault signals.
#
check:
	mkdir -p check
	cd check && ln -sf ../*.c ../*.h ../Makefile . && \
	$(MAKE) rogue \
	    DEFS="-DDUMP -fsanitize=address -fno-omit-frame-pointer"

clean:
	rm -f $(OBJS) rogue
	rm -rf check
