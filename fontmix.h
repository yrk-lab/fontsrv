/*
 * font fallback for FreeType programs; see fontmix.c.
 * The program includes ft2build.h and FT_FREETYPE_H first.
 */
typedef struct Mixface Mixface;

struct Mixface
{
	void	*aux;	/* the program's */
	double	xheight;	/* in ems */

	/* the rest is fontmix.c's */
	char	*family;	/* NULL if it lends no glyphs */
	int	kind;	/* sans, serif, mono */
	int	weight;
	int	italic;
	int	drawn;	/* mathematical letters its plain ones are */
	int	pixel;	/* outlines of a bitmap font */
	int	ncover;	/* runes in it */
	FT_UInt32	*cover[0x110000/256];	/* a bit per rune, NULL for none */
	Mixface	*next;
};

Mixface*	mixadd(Mixface **list, FT_Face, void *aux);
Mixface*	mixfind(Mixface *list, Mixface*, FT_ULong r, FT_ULong *rr);
FT_UInt	mixglyph(FT_Face, FT_ULong r);
int	mixtype1(const char *name);
int	mixany(Mixface *list, Mixface*, FT_ULong r);
Mixface*	mixfamily(Mixface *list, char *name, int weight, int italic);
