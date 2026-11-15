/*
 * Version number.  Whenever a new version number is desired, use sccs
 * to get vers.c.  encstr is declared here to force it to be loaded
 * before the version number, and therefore not to be written in saved
 * games.
 */

char *Release = "5.3";
char encstr[] = "\300k||`\251Y.'\305\321\201+\277~r\"]\238_\223=1\341)\222\212\241t;\t$\270\314/<#\201\254";
char statlist[] = "\355kl{+\204\255\313idJ\361\214=4:\311\271\341wK<\312\0319\213,,7\271/Rk%\b\312\f\246";
#ifdef MASTER
char version[] = "rogue (Berkeley) 2/21/83 wizard";	/* + asks for a password */
#else
char version[] = "rogue (Berkeley) 2/21/83";
#endif
