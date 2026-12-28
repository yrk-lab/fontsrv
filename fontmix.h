/*
 * font fallback for FreeType programs; see fontmix.c.
 * The program includes ft2build.h and FT_FREETYPE_H first.
 */
typedef struct Mix Mix;
typedef struct Mixface Mixface;

struct Mixface
{
	void	*aux;	/* the program's */

	/* the rest is fontmix.c's */
	char	*family;
	int	pool;	/* other fonts may borrow from it */
	int	kind;	/* sans, serif, mono */
	int	weight;
	int	italic;
	int	pixel;	/* outlines of a bitmap font */
	int	colour;
	int	nhan;	/* ideographs in it */
	double	xheight;	/* in ems; 0 unknown */
	FT_UInt32	*cover[0x110000/256];	/* a bit per rune, NULL for none */
	Mixface	*next;
};

struct Mix
{
	Mixface	*face;
	Mixface	**last;
};

Mix*	mixopen(void);
Mixface*	mixadd(Mix*, FT_Face, void *aux);
Mixface*	mixfind(Mix*, Mixface*, FT_ULong r, FT_ULong *rr);
int	mixany(Mix*, Mixface*, FT_ULong lo, FT_ULong hi);
Mixface*	mixfamily(Mix*, char *name, int weight, int italic);
double	mixscale(Mixface *f, Mixface *g, FT_ULong r);
