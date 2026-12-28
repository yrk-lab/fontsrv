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

#define NITEM(x)	((int)(sizeof(x)/sizeof((x)[0])))

enum {
	Nrune = 0x110000,

	/* kinds */
	Other = 0,
	Sans,
	Serif,
	Mono,

	/* styles of the mathematical alphabets */
	Bold = 1,
	Italic = 2,
	Fixed = 4,
};

/*
 * Mathematical letters that are a style of the plain ones, so
 * a family's own faces can draw them.  Script, fraktur and
 * double-struck are designs of their own and aren't here.
 */
static struct {
	FT_ULong	lo;
	int	n;
	int	first;
	int	style;
} alpha[] = {
	{0x1d400, 26, 'A', Bold},
	{0x1d41a, 26, 'a', Bold},
	{0x1d434, 26, 'A', Italic},
	{0x1d44e, 26, 'a', Italic},
	{0x1d468, 26, 'A', Bold|Italic},
	{0x1d482, 26, 'a', Bold|Italic},
	{0x1d5a0, 26, 'A', 0},
	{0x1d5ba, 26, 'a', 0},
	{0x1d5d4, 26, 'A', Bold},
	{0x1d5ee, 26, 'a', Bold},
	{0x1d608, 26, 'A', Italic},
	{0x1d622, 26, 'a', Italic},
	{0x1d63c, 26, 'A', Bold|Italic},
	{0x1d656, 26, 'a', Bold|Italic},
	{0x1d670, 26, 'A', Fixed},
	{0x1d68a, 26, 'a', Fixed},
	{0x1d7ce, 10, '0', Bold},
	{0x1d7e2, 10, '0', 0},
	{0x1d7ec, 10, '0', Bold},
	{0x1d7f6, 10, '0', Fixed},
	{0x210e, 1, 'h', Italic},	/* Planck's constant; 1d455 is not used */
};

static int
has(Mixface *f, FT_ULong r)
{
	FT_UInt32 *b;

	if(r >= Nrune || (b = f->cover[r>>8]) == NULL)
		return 0;
	return b[(r>>5)&7]>>(r&31) & 1;
}

static int
private(FT_ULong r)
{
	return r >= 0xe000 && r < 0xf900 || r >= 0xf0000;
}

static int
ishan(FT_ULong r)
{
	return r >= 0x2e80 && r < 0xa000 || r >= 0xf900 && r < 0xfb00
		|| r >= 0x20000 && r < 0x32000;
}

/* the name says it best; the OS/2 table is often blank and at times wrong */
static int
kindof(FT_Face face, TT_OS2 *o)
{
	char *s;
	int c, p;

	s = face->family_name;
	if(FT_IS_FIXED_WIDTH(face) || ft_strstr(s, "Mono"))
		return Mono;
	if(ft_strstr(s, "Sans"))
		return Sans;
	if(ft_strstr(s, "Serif"))
		return Serif;
	if(o == NULL)
		return Other;
	if(o->panose[0] == 2){	/* Latin text */
		if(o->panose[3] == 9)
			return Mono;
		p = o->panose[1];
		if(p >= 11 && p <= 15)
			return Sans;
		if(p >= 2 && p <= 10)
			return Serif;
	}
	c = o->sFamilyClass>>8;
	if(c == 8)
		return Sans;
	if(c >= 1 && c <= 5 || c == 7)
		return Serif;
	return Other;
}

Mix*
mixopen(void)
{
	Mix *m;

	m = ft_scalloc(1, sizeof *m);
	if(m != NULL)
		m->last = &m->face;
	return m;
}

/*
 * The face can be closed afterwards.  A font earlier in the
 * order of adding wins where there is nothing else to choose by.
 */
Mixface*
mixadd(Mix *m, FT_Face face, void *aux)
{
	Mixface *f;
	TT_OS2 *o;
	FT_UInt32 *b;
	FT_ULong r;
	FT_UInt g;

	f = ft_scalloc(1, sizeof *f);
	if(f == NULL)
		return NULL;
	f->aux = aux;
	if(face->family_name != NULL){
		f->family = ft_smalloc(ft_strlen(face->family_name)+1);
		if(f->family == NULL){
			ft_sfree(f);
			return NULL;
		}
		ft_strcpy(f->family, face->family_name);
	}
	o = FT_Get_Sfnt_Table(face, FT_SFNT_OS2);
	if(o != NULL && o->version == 0xffff)
		o = NULL;

	/*
	 * Type 1 fonts say too little: letters in a TeX font of
	 * symbols are no letters, and nothing tells.
	 */
	f->pool = FT_IS_SFNT(face) && FT_IS_SCALABLE(face) && f->family != NULL;
	if(f->pool)
		f->kind = kindof(face, o);
	f->italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
	f->weight = face->style_flags & FT_STYLE_FLAG_BOLD ? 700 : 400;
	f->colour = FT_HAS_COLOR(face) != 0;
	if(o != NULL){
		if(o->usWeightClass >= 100)
			f->weight = o->usWeightClass;
		f->pixel = o->sFamilyClass == (8<<8|10);
		if(o->version >= 2)
			f->xheight = o->sxHeight;
	}
	if(f->xheight <= 0 && FT_Load_Char(face, 'x', FT_LOAD_NO_SCALE) == 0)
		f->xheight = face->glyph->metrics.horiBearingY;
	if(face->units_per_EM > 0)
		f->xheight /= face->units_per_EM;

	for(r = FT_Get_First_Char(face, &g); g != 0 && r < Nrune; r = FT_Get_Next_Char(face, r, &g)){
		b = f->cover[r>>8];
		if(b == NULL){
			b = ft_scalloc(256/32, sizeof b[0]);
			if(b == NULL)
				break;
			f->cover[r>>8] = b;
		}
		b[(r>>5)&7] |= (FT_UInt32)1<<(r&31);
		if(r >= 0x4e00 && r < 0xa000)
			f->nhan++;
	}
	*m->last = f;
	m->last = &f->next;
	return f;
}

static int
dist(Mixface *f, int weight, int italic)
{
	int d;

	d = f->weight - weight;
	if(d < 0)
		d = -d;
	if(f->italic != italic)
		d += 1000;
	return d;
}

/* the family's face nearest in style that has r */
static Mixface*
kin(Mix *m, Mixface *f, FT_ULong r, int weight, int italic)
{
	Mixface *g, *b;

	b = NULL;
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && ft_strcmp(g->family, f->family) == 0 && has(g, r))
		if(b == NULL || dist(g, weight, italic) < dist(b, weight, italic))
			b = g;
	return b;
}

/* a fixed-pitch companion: Go Mono for Go */
static Mixface*
fixed(Mix *m, Mixface *f, FT_ULong r)
{
	Mixface *g, *b;
	int n;

	b = NULL;
	n = ft_strlen(f->family);
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && g->kind == Mono && has(g, r))
		if(ft_strncmp(g->family, f->family, n) == 0 && (g->family[n] == ' ' || g->family[n] == 0))
		if(b == NULL || dist(g, 400, 0) < dist(b, 400, 0))
			b = g;
	return b;
}

/* r as a plain letter in a style that the family has */
static Mixface*
styled(Mix *m, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g;
	FT_ULong c;
	int i, bold, italic;

	for(i = 0; i < NITEM(alpha); i++)
		if(r >= alpha[i].lo && r < alpha[i].lo+alpha[i].n)
			break;
	if(i == NITEM(alpha))
		return NULL;
	c = alpha[i].first + r-alpha[i].lo;
	if(alpha[i].style & Fixed)
		g = fixed(m, f, c);
	else{
		bold = (alpha[i].style & Bold) != 0;
		italic = (alpha[i].style & Italic) != 0;
		g = kin(m, f, c, bold ? 700 : 400, italic);
		if(g != NULL && (g->italic != italic || (g->weight >= 600) != bold))
			g = NULL;
	}
	if(g != NULL)
		*rr = c;
	return g;
}

static int
nblock(Mixface *f, FT_ULong r)
{
	FT_UInt32 w;
	int i, n;

	n = 0;
	for(i = 0; i < 256/32; i++)
		for(w = f->cover[r>>8][i]; w != 0; w &= w-1)
			n++;
	return n;
}

/* is g a better stranger than b to draw f's r?  The first difference decides. */
static int
better(Mixface *f, Mixface *g, Mixface *b, FT_ULong r)
{
	int d;

	if(b == NULL)
		return 1;
	if(d = b->pixel - g->pixel)
		return d > 0;
	if(d = b->colour - g->colour)
		return d > 0;
	/* all ideographs from one font: Japanese and Chinese ones don't mix */
	if(ishan(r) && (d = g->nhan/256 - b->nhan/256))
		return d > 0;
	if(d = (g->kind == f->kind) - (b->kind == f->kind))
		return d > 0;
	if(d = dist(b, f->weight, f->italic)/200 - dist(g, f->weight, f->italic)/200)
		return d > 0;
	return nblock(g, r) > nblock(b, r);
}

/*
 * The face that draws f's r, and in *rr the rune to draw there;
 * NULL if none does.
 */
Mixface*
mixfind(Mix *m, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g, *b;

	*rr = r;
	if(has(f, r))
		return f;
	if(f->pool){
		if((g = kin(m, f, r, f->weight, f->italic)) != NULL)
			return g;
		if((g = styled(m, f, r, rr)) != NULL)
			return g;
	}
	if(private(r))
		return NULL;
	b = NULL;
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && has(g, r) && better(f, g, b, r))
			b = g;
	return b;
}

/* does anything draw a rune in lo to hi? */
int
mixany(Mix *m, Mixface *f, FT_ULong lo, FT_ULong hi)
{
	Mixface *g;
	FT_ULong r, rr;

	for(r = lo; r <= hi; r++)
		if(has(f, r))
			return 1;
	for(g = m->face; g != NULL; g = g->next){
		if(!g->pool || lo>>8 == hi>>8 && g->cover[lo>>8] == NULL)
			continue;
		for(r = lo; r <= hi; r++)
			if(has(g, r) && (!private(r) || f->pool && ft_strcmp(g->family, f->family) == 0))
				return 1;
	}
	if(f->pool)
		for(r = lo; r <= hi; r++)
			if(styled(m, f, r, &rr) != NULL)
				return 1;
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
	{"sans", Sans},
	{"system-ui", Sans},
	{"arial", Sans},
	{"helvetica", Sans},
	{"verdana", Sans},
	{"monospace", Mono},
	{"mono", Mono},
	{"courier", Mono},
	{"courier new", Mono},
};

static int
samename(char *s, char *t)
{
	int c, d;

	do{
		c = *s++;
		d = *t++;
		if(c >= 'A' && c <= 'Z')
			c += 'a'-'A';
		if(d >= 'A' && d <= 'Z')
			d += 'a'-'A';
		if(c != d)
			return 0;
	}while(c != 0);
	return 1;
}

/* how many styles the face's family has: a font for text has several */
static int
nstyle(Mix *m, Mixface *f)
{
	Mixface *g;
	int n;

	n = 0;
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && ft_strcmp(g->family, f->family) == 0)
			n++;
	return n;
}

/*
 * The face of a family nearest in style.  Common names whose font
 * isn't there and the likes of serif get a family of that kind.
 */
Mixface*
mixfamily(Mix *m, char *name, int weight, int italic)
{
	Mixface *g, *b;
	int i;

	italic = italic != 0;
	b = NULL;
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && samename(g->family, name))
		if(b == NULL || dist(g, weight, italic) < dist(b, weight, italic))
			b = g;
	if(b != NULL)
		return b;
	for(i = 0; i < NITEM(generic); i++)
		if(samename(generic[i].name, name))
			break;
	if(i == NITEM(generic))
		return NULL;
	for(g = m->face; g != NULL; g = g->next)
		if(g->pool && g->kind == generic[i].kind && !g->pixel && !g->colour && has(g, 'a'))
		if(b == NULL || nstyle(m, g) > nstyle(m, b))
			b = g;
	return b != NULL ? kin(m, b, 'a', weight, italic) : NULL;
}

/*
 * How much larger to draw g's r beside f, so that small letters
 * are as tall.  East Asian characters fill the em in any font.
 */
double
mixscale(Mixface *f, Mixface *g, FT_ULong r)
{
	double s;

	if(f == g || ishan(r) || r >= 0xac00 && r < 0xd7b0 || r >= 0xff00 && r < 0xfff0)
		return 1;
	if(f->xheight <= 0 || g->xheight <= 0)
		return 1;
	s = f->xheight / g->xheight;
	if(s < 0.8)
		s = 0.8;
	if(s > 1.25)
		s = 1.25;
	return s;
}
