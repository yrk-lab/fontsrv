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
	/* kinds */
	Other,
	Sans,
	Serif,
	Mono,

	/* styles */
	Bold = 1,
	Italic = 2,
	Fixed = 4,
	Drawn = 8,	/* a design of its own: script, fraktur, double-struck */
};

/* the styles of the mathematical A-Za-z from 1d400 and 0-9 from 1d7ce */
static int letters[] = {
	Bold, Italic, Bold|Italic, Drawn, Drawn, Drawn, Drawn, Drawn,
	0, Bold, Italic, Bold|Italic, Fixed,
};
static int digits[] = {Bold, Drawn, 0, Bold, Fixed};

static int
has(Mixface *f, FT_ULong r)
{
	return r < 0x110000 && f->cover[r>>8] != NULL
		&& f->cover[r>>8][r>>5&7]>>(r&31) & 1;
}

static int
kindof(FT_Face face, TT_OS2 *o)
{
	char *s;
	int p;

	s = face->family_name;
	if(FT_IS_FIXED_WIDTH(face) || ft_strstr(s, "Mono"))
		return Mono;
	if(ft_strstr(s, "Sans"))
		return Sans;
	if(ft_strstr(s, "Serif"))
		return Serif;
	p = o != NULL && o->panose[0] == 2 ? o->panose[1] : 0;
	return p > 10 ? Sans : p > 1 ? Serif : Other;
}

/*
 * Add a face to the end of the list.  It can be closed afterwards.
 * Only TrueType and OpenType fonts lend glyphs: the letters of a
 * TeX font of symbols are no letters, and nothing in Type 1 tells.
 */
Mixface*
mixadd(Mixface **list, FT_Face face, void *aux)
{
	Mixface *f;
	TT_OS2 *o;
	FT_UInt32 **b;
	FT_ULong r;
	FT_UInt g;

	f = ft_scalloc(1, sizeof *f);
	if(f == NULL)
		return NULL;
	f->aux = aux;
	f->weight = 400;
	f->italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
	o = FT_Get_Sfnt_Table(face, FT_SFNT_OS2);
	if(o != NULL){
		f->weight = o->usWeightClass;
		f->pixel = o->sFamilyClass == (8<<8|10);
	}
	if(FT_IS_SFNT(face) && FT_IS_SCALABLE(face) && face->family_name != NULL){
		f->kind = kindof(face, o);
		f->family = ft_smalloc(ft_strlen(face->family_name)+1);
		if(f->family != NULL)
			ft_strcpy(f->family, face->family_name);
	}
	f->xheight = 0.5;
	if(FT_Get_Char_Index(face, 'x') != 0 && FT_Load_Char(face, 'x', FT_LOAD_NO_SCALE) == 0)
		f->xheight = (double)face->glyph->metrics.horiBearingY / face->units_per_EM;

	for(r = FT_Get_First_Char(face, &g); g != 0 && r < 0x110000; r = FT_Get_Next_Char(face, r, &g)){
		b = &f->cover[r>>8];
		if(*b == NULL && (*b = ft_scalloc(256/32, sizeof **b)) == NULL)
			break;
		(*b)[r>>5&7] |= (FT_UInt32)1<<(r&31);
		if(r >= 0x4e00 && r < 0xa000)
			f->nhan++;
	}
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
		if(g->family != NULL && has(g, r) && samename(g->family, family))
		if(b == NULL || dist(g, weight, italic) < dist(b, weight, italic))
			b = g;
	return b;
}

/* r as a plain letter of the family, if it has the style */
static Mixface*
styled(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g;
	char *family, mono[100];
	int s, bold, italic;

	if(r == 0x210e){	/* Planck's constant, missing from the italics */
		s = Italic;
		r = 'h';
	}else if(r >= 0x1d400 && r < 0x1d6a4){
		r -= 0x1d400;
		s = letters[r/52];
		r = r%52 < 26 ? 'A' + r%52 : 'a' + r%52-26;
	}else if(r >= 0x1d7ce && r < 0x1d800){
		r -= 0x1d7ce;
		s = digits[r/10];
		r = '0' + r%10;
	}else
		return NULL;
	if(s == Drawn)
		return NULL;
	family = f->family;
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
 * How well g lends r to f; the first difference decides.
 * Ideographs all come from one font: Japanese and Chinese don't mix.
 */
static int
score(Mixface *f, Mixface *g, FT_ULong r)
{
	FT_UInt32 w;
	int han, i, n, s;

	han = r >= 0x2e80 && r < 0xa000 || r >= 0x20000;
	n = 0;	/* runes near r */
	for(i = 0; i < 256/32; i++)
		for(w = g->cover[r>>8][i]; w != 0; w &= w-1)
			n++;
	s = !g->pixel;
	s = s*256 + (han ? g->nhan/256 : 0);
	s = s*2 + (g->kind == f->kind);
	s = s*16 + 15 - dist(g, f->weight, f->italic)/200;
	return s*512 + (han ? 1 : n);
}

/*
 * The face that draws f's r, and in *rr the rune to draw there;
 * NULL if none does.
 */
Mixface*
mixfind(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g, *b;
	int s, max;

	*rr = r;
	if(has(f, r))
		return f;
	if(f->family != NULL){
		if((g = kin(list, f->family, f->weight, f->italic, r)) != NULL)
			return g;
		if((g = styled(list, f, r, rr)) != NULL)
			return g;
	}
	if(r >= 0xe000 && r < 0xf900 || r >= 0xf0000)	/* private use */
		return NULL;
	b = NULL;
	max = 0;
	for(g = list; g != NULL; g = g->next)
		if(g->family != NULL && has(g, r) && (s = score(f, g, r)) > max){
			max = s;
			b = g;
		}
	return b;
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
