/*
 * font fallback for FreeType programs: which face draws a rune
 * when the chosen one can't, going by what the fonts say of
 * themselves.  Nothing to configure.
 *
 * To use it, copy fontmix.c and fontmix.h.  The original is in
 * https://github.com/yrk-lab/fontsrv; fix it there.
 */
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include FT_CONFIG_STANDARD_LIBRARY_H
#include "fontmix.h"

enum {
	/* kinds; Sans if a font doesn't tell */
	Sans,
	Serif,
	Mono,

	/* styles */
	Bold = 1,
	Italic = 2,
	Fixed = 4,
	Drawn = 8,	/* a design of its own: script, fraktur, double-struck */
};

/* the styles of the mathematical A-Za-z from 1d400, Greek from 1d6a8 and 0-9 from 1d7ce */
static int letters[] = {
	Bold, Italic, Bold|Italic, Drawn, Drawn, Drawn, Drawn, Drawn,
	0, Bold, Italic, Bold|Italic, Fixed,
};
static int greeks[] = {Bold, Italic, Bold|Italic, Bold, Bold|Italic};
static int digits[] = {Bold, Drawn, 0, Bold, Fixed};

/* each of those styles of Greek */
static FT_ULong greek[] = {
	0x391, 0x392, 0x393, 0x394, 0x395, 0x396, 0x397, 0x398, 0x399, 0x39a,
	0x39b, 0x39c, 0x39d, 0x39e, 0x39f, 0x3a0, 0x3a1, 0x3f4, 0x3a3, 0x3a4,
	0x3a5, 0x3a6, 0x3a7, 0x3a8, 0x3a9, 0x2207,
	0x3b1, 0x3b2, 0x3b3, 0x3b4, 0x3b5, 0x3b6, 0x3b7, 0x3b8, 0x3b9, 0x3ba,
	0x3bb, 0x3bc, 0x3bd, 0x3be, 0x3bf, 0x3c0, 0x3c1, 0x3c2, 0x3c3, 0x3c4,
	0x3c5, 0x3c6, 0x3c7, 0x3c8, 0x3c9,
	0x2202, 0x3f5, 0x3d1, 0x3f0, 0x3d5, 0x3f1, 0x3d6,
};

/*
 * Type 1 fonts that lend glyphs.  Those whose plain letters are
 * script, fraktur or double-struck, which nothing in them tells,
 * have a bit for each 26 letters from 1d400 that they draw.
 */
enum { All = 1<<30 };	/* lends what it has, as TrueType fonts do */
static struct {
	char	*name;
	int	runs;
} type1[] = {
	{"Dingbats", All},
	{"URWChanceryL-MediItal", 3<<6},
	{"Z003-MediumItalic", 3<<6},	/* its newer name */
	{"EUSB7", 1<<8},
	{"CMFI10", 1<<9},
	{"EUFM7", 3<<10},
	{"MSBM7", 1<<12},
	{"EUFB7", 3<<14},
	{NULL, 0},
};

/* the letters missing there, as Unicode had them already */
static FT_ULong early[][2] = {
	{0x2102, 0x1d53a}, {0x210d, 0x1d53f}, {0x2115, 0x1d545},
	{0x2119, 0x1d547}, {0x211a, 0x1d548}, {0x211d, 0x1d549},
	{0x2124, 0x1d551}, {0x210a, 0x1d4bc}, {0x210b, 0x1d4a3}, {0x210c, 0x1d50b},
	{0x210e, 0x1d455}, {0x2110, 0x1d4a4}, {0x2111, 0x1d50c},
	{0x2112, 0x1d4a7}, {0x2113, 0x1d4c1}, {0x211b, 0x1d4ad},
	{0x211c, 0x1d515}, {0x2128, 0x1d51d}, {0x212c, 0x1d49d},
	{0x212d, 0x1d506}, {0x212f, 0x1d4ba}, {0x2130, 0x1d4a0},
	{0x2131, 0x1d4a1}, {0x2133, 0x1d4a8}, {0x2134, 0x1d4c4},
	{0, 0},
};

static int
has(Mixface *f, FT_ULong r)
{
	return r < 0x110000 && f->cover[r>>8] != NULL
		&& f->cover[r>>8][r>>5&7]>>(r&31) & 1;
}

static int
kindof(FT_Face face, TT_OS2 *o)
{
	int p;

	if(FT_IS_FIXED_WIDTH(face) || ft_strstr(face->family_name, "Mono"))
		return Mono;
	p = o != NULL && o->panose[0] == 2 ? o->panose[1] : 0;
	return p > 1 && p <= 10 ? Serif : Sans;
}

static void
cover(Mixface *f, FT_ULong r)
{
	FT_UInt32 **b;

	b = &f->cover[r>>8];
	if(*b == NULL && (*b = ft_scalloc(256/32, sizeof **b)) == NULL)
		return;
	(*b)[r>>5&7] |= (FT_UInt32)1<<(r&31);
	f->ncover++;
}

/*
 * Lucida Sans Unicode, Type 1 in many files, names its glyphs
 * by bare numbers, as 0401, which FreeType doesn't know.
 */
static int
numbered(FT_Face face)
{
	return face->family_name != NULL && ft_strcmp(face->family_name, "LucidaSansUnicode") == 0;
}

/* the glyph for r, 0 if none */
FT_UInt
mixglyph(FT_Face face, FT_ULong r)
{
	char s[20];

	if(!numbered(face))
		return FT_Get_Char_Index(face, r);
	ft_snprintf(s, sizeof s, "%04lx", r);
	return FT_Get_Name_Index(face, s);
}

/* not 0 if the Type 1 font of this PostScript name lends glyphs */
int
mixtype1(const char *name)
{
	int i;

	for(i = 0; type1[i].name != NULL; i++)
		if(name != NULL && ft_strcmp(type1[i].name, name) == 0)
			return type1[i].runs;
	return 0;
}

/*
 * Add a face to the end of the list.  It can be closed afterwards.
 * Of Type 1 fonts only the numbered one and those in type1 lend
 * glyphs: the letters of a TeX font of symbols are no letters, and
 * nothing in it tells.
 */
Mixface*
mixadd(Mixface **list, FT_Face face, void *aux)
{
	Mixface *f;
	TT_OS2 *o;
	FT_ULong r;
	FT_UInt g;
	int caps;
	char s[6];

	f = ft_scalloc(1, sizeof *f);
	if(f == NULL)
		return NULL;
	f->aux = aux;
	o = FT_Get_Sfnt_Table(face, FT_SFNT_OS2);
	f->weight = o != NULL ? o->usWeightClass : 400;
	f->italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
	f->drawn = FT_IS_SFNT(face) ? 0 : mixtype1(FT_Get_Postscript_Name(face));
	f->pixel = o != NULL && o->sFamilyClass == (8<<8|10);
	if(numbered(face)){
		for(g = 1; g < face->num_glyphs; g++)
			if(FT_Get_Glyph_Name(face, g, s, sizeof s) == 0 && mixglyph(face, r = ft_strtol(s, NULL, 16)) == g)
				cover(f, r);
	}else
		for(r = FT_Get_First_Char(face, &g); g != 0 && r < 0x110000; r = FT_Get_Next_Char(face, r, &g))
			cover(f, r);
	if((FT_IS_SFNT(face) || numbered(face) || f->drawn == All) && FT_IS_SCALABLE(face) && face->family_name != NULL){
		f->kind = kindof(face, o);
		f->family = ft_smalloc(ft_strlen(face->family_name)+1);
		if(f->family != NULL)
			ft_strcpy(f->family, face->family_name);
	}
	/*
	 * Script has a small x or none: where it has capitals (the
	 * even runs), go by those, 1.37 times as high in most fonts.
	 */
	caps = f->drawn & 0x5555;
	f->xheight = 0.53;
	if(FT_IS_SCALABLE(face) && (g = mixglyph(face, caps ? 'H' : 'x')) != 0
	&& FT_Load_Glyph(face, g, FT_LOAD_NO_SCALE) == 0 && face->glyph->metrics.horiBearingY > 0)
		f->xheight = (double)face->glyph->metrics.horiBearingY / face->units_per_EM / (caps ? 1.37 : 1);

	while(*list != NULL)
		list = &(*list)->next;
	*list = f;
	return f;
}

static int
lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static int
samename(char *s, char *t)
{
	for(; *s != 0 && lower(*s) == lower(*t); s++)
		t++;
	return lower(*s) == lower(*t);
}

static int
dist(Mixface *f, int weight, int italic)
{
	int d;

	d = f->weight - weight;
	return (d < 0 ? -d : d) + (f->italic != italic)*1000;
}

/* the family's face nearest in style that has r */
static Mixface*
kin(Mixface *g, char *family, int weight, int italic, FT_ULong r)
{
	Mixface *b;

	b = NULL;
	for(; g != NULL; g = g->next)
		if(g->family != NULL && has(g, r) && samename(g->family, family)
		&& (b == NULL || dist(g, weight, italic) < dist(b, weight, italic)))
			b = g;
	return b;
}

/*
 * The plain letter for a mathematical one, if the family has that
 * style, or a Type 1 font that draws it.
 */
static Mixface*
styled(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g;
	char *family, mono[100];
	int i, s, bold, italic;

	for(i = 0; early[i][0] != 0; i++)
		if(r == early[i][0])
			r = early[i][1];
	if(r >= 0x1d400 && r < 0x1d6a4){
		r -= 0x1d400;
		s = letters[r/52];
		i = r/26;
		r = r%52 < 26 ? 'A' + r%52 : 'a' + r%52-26;
		if(s == Drawn)
			for(g = list; g != NULL; g = g->next)
				if(g->drawn>>i & 1 && has(g, r)){
					*rr = r;
					return g;
				}
	}else if(r >= 0x1d6a8 && r < 0x1d7ca){
		r -= 0x1d6a8;
		s = greeks[r/58];
		r = greek[r%58];
	}else if(r >= 0x1d7ce && r < 0x1d800){
		r -= 0x1d7ce;
		s = digits[r/10];
		r = '0' + r%10;
	}else
		return NULL;
	family = f->family;
	if(s == Drawn || family == NULL)
		return NULL;
	if(s == Fixed && f->kind != Mono){
		ft_snprintf(mono, sizeof mono, "%s Mono", family);
		family = mono;
	}
	bold = (s & Bold) != 0;
	italic = (s & Italic) != 0;
	g = kin(list, family, bold ? 700 : 400, italic, r);
	if(g == NULL || g->italic != italic || (g->weight >= 600) != bold)
		return NULL;
	*rr = r;
	return g;
}

/*
 * Is g better than b at lending r to f?  Ideographs all come
 * from the largest font: Japanese and Chinese ones don't mix.
 */
static int
better(Mixface *f, Mixface *g, Mixface *b, FT_ULong r)
{
	int d;

	if(g->pixel != b->pixel)
		return b->pixel;
	if((r >= 0x2e80 && r < 0xa000 || r >= 0x20000) && g->ncover != b->ncover)
		return g->ncover > b->ncover;
	if((g->kind == f->kind) != (b->kind == f->kind))
		return g->kind == f->kind;
	d = dist(g, f->weight, f->italic) - dist(b, f->weight, f->italic);
	if(d != 0)
		return d < 0;
	return g->ncover > b->ncover;
}

/*
 * The face that draws f's r, and in *rr the rune to draw there;
 * NULL if none does.
 */
Mixface*
mixfind(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g, *b;

	*rr = r;
	if(has(f, r))
		return f;
	if(f->family != NULL && (g = kin(list, f->family, f->weight, f->italic, r)) != NULL)
		return g;
	if((g = styled(list, f, r, rr)) != NULL)
		return g;
	if(r >= 0xe000 && r < 0xf900 || r >= 0xf0000)	/* private use */
		return NULL;
	b = NULL;
	for(g = list; g != NULL; g = g->next)
		if(g->family != NULL && has(g, r) && (b == NULL || better(f, g, b, r)))
			b = g;
	return b;
}

/*
 * A quick look before asking mixfind for each of the 32 runes
 * around r: 0 if none of them can be drawn.
 */
int
mixany(Mixface *list, Mixface *f, FT_ULong r)
{
	Mixface *g;
	FT_UInt32 *b;

	if(r >= 0x1d400 && r < 0x1d800 || r >= 0x2100 && r < 0x2140)	/* styled may */
		return 1;
	for(g = list; g != NULL; g = g->next){
		b = g->cover[r>>8];
		if((g == f || g->family != NULL) && b != NULL && b[r>>5&7] != 0)
			return 1;
	}
	return 0;
}

/* names that programs and web pages ask for */
static struct {
	char	*name;
	int	kind;
} generic[] = {
	{"serif", Serif},
	{"times", Serif},
	{"times new roman", Serif},
	{"georgia", Serif},
	{"sans-serif", Sans},
	{"system-ui", Sans},
	{"arial", Sans},
	{"helvetica", Sans},
	{"verdana", Sans},
	{"monospace", Mono},
	{"courier", Mono},
	{"courier new", Mono},
	{NULL, 0},
};

/*
 * The face of a family nearest in style.  If the family isn't
 * there, common names get the first one of their kind.
 */
Mixface*
mixfamily(Mixface *list, char *name, int weight, int italic)
{
	Mixface *g;
	int i;

	if((g = kin(list, name, weight, italic, 'a')) != NULL)
		return g;
	for(i = 0; generic[i].name != NULL; i++)
		if(samename(generic[i].name, name))
			for(g = list; g != NULL; g = g->next)
				if(g->family != NULL && g->kind == generic[i].kind && !g->pixel && has(g, 'a'))
					return kin(list, g->family, weight, italic, 'a');
	return NULL;
}
