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

/*
 * What some Type 1 fonts have, as nothing in them tells: font by
 * PostScript name, runes lo to hi, and the font's glyph for lo.
 */
typedef struct Rule Rule;
struct Rule {
	char	*font;
	FT_ULong	lo, hi, to;
	Mixface	*face;	/* the font, once added */
};
static Rule rules[] = {
	{"URWChanceryL-MediItal", 0x1d49c, 0x1d4b5, 'A'},	/* script */
	{"URWChanceryL-MediItal", 0x1d4b6, 0x1d4cf, 'a'},
	{"EUSB7", 0x1d4d0, 0x1d4e9, 'A'},
	{"CMFI10", 0x1d4ea, 0x1d503, 'a'},
	{"EUFM7", 0x1d504, 0x1d51d, 'A'},	/* fraktur */
	{"EUFM7", 0x1d51e, 0x1d537, 'a'},
	{"EUFB7", 0x1d56c, 0x1d585, 'A'},
	{"EUFB7", 0x1d586, 0x1d59f, 'a'},
	{"MSBM7", 0x1d538, 0x1d551, 'A'},	/* double-struck */
	{"Dingbats", 0x2460, 0x27bf, 0x2460},	/* before an emoji font's */
	{NULL, 0, 0, 0},
};

/* mathematical letters Unicode had before the rest, and their places among these */
static FT_ULong old[][2] = {
	{0x210e, 0x1d455},	/* italic h */
	{0x212c, 0x1d49d}, {0x2130, 0x1d4a0}, {0x2131, 0x1d4a1}, {0x210b, 0x1d4a3},	/* script */
	{0x2110, 0x1d4a4}, {0x2112, 0x1d4a7}, {0x2133, 0x1d4a8}, {0x211b, 0x1d4ad},
	{0x212f, 0x1d4ba}, {0x210a, 0x1d4bc}, {0x2113, 0x1d4c1}, {0x2134, 0x1d4c4},
	{0x212d, 0x1d506}, {0x210c, 0x1d50b}, {0x2111, 0x1d50c}, {0x211c, 0x1d515},	/* fraktur */
	{0x2128, 0x1d51d},
	{0x2102, 0x1d53a}, {0x210d, 0x1d53f}, {0x2115, 0x1d545}, {0x2119, 0x1d547},	/* double-struck */
	{0x211a, 0x1d548}, {0x211d, 0x1d549}, {0x2124, 0x1d551},
	{0, 0},
};

/*
 * Runes that are words: fonts have them squeezed, if at all, so they
 * are spelled in the font's own letters.  A string has those from lo on.
 */
static struct {
	FT_ULong	lo;
	char	*s;
} words[] = {
	{0x2121, "TEL"},
	{0x213b, "FAX"},
	{0x2160, "I II III IV V VI VII VIII IX X XI XII L C D M i ii iii iv v vi "
		"vii viii ix x xi xii l c d m"},
	{0x2474, "(1) (2) (3) (4) (5) (6) (7) (8) (9) (10) (11) (12) (13) (14) "
		"(15) (16) (17) (18) (19) (20) 1. 2. 3. 4. 5. 6. 7. 8. 9. 10. "
		"11. 12. 13. 14. 15. 16. 17. 18. 19. 20. (a) (b) (c) (d) (e) (f) "
		"(g) (h) (i) (j) (k) (l) (m) (n) (o) (p) (q) (r) (s) (t) (u) (v) "
		"(w) (x) (y) (z)"},
	{0x3371, "hPa da AU bar oV pc dm dm² dm³ IU"},
	{0x3380, "pA nA µA mA kA KB MB GB cal kcal pF nF µF µg mg kg Hz kHz MHz "
		"GHz THz µl ml dl kl fm nm µm mm cm km mm² cm² m² km² mm³ cm³ m³ "
		"km³ m/s m/s² Pa kPa MPa GPa rad rad/s rad/s² ps ns µs ms pV nV "
		"µV mV kV MV pW nW µW mW kW MW kΩ MΩ a.m. Bq cc cd C/kg Co. dB "
		"Gy ha HP in KK KM kt lm ln log lx mb mil mol pH p.m. PPM PR sr "
		"Sv Wb V/m A/m"},
	{0x1f100, "0. 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,"},
	{0x1f110, "(A) (B) (C) (D) (E) (F) (G) (H) (I) (J) (K) (L) (M) (N) (O) (P) "
		"(Q) (R) (S) (T) (U) (V) (W) (X) (Y) (Z)"},
	{0, NULL},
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

/* is there a rule for the font? */
int
mixruled(const char *font)
{
	Rule *u;

	for(u = rules; u->font != NULL; u++)
		if(font != NULL && ft_strcmp(u->font, font) == 0)
			return 1;
	return 0;
}

/*
 * Add a face to the end of the list.  It can be closed afterwards.
 * Of Type 1 fonts only the numbered one lends glyphs, and those with
 * rules what these say: the letters of a TeX font of symbols are no
 * letters, and nothing in it tells.
 */
Mixface*
mixadd(Mixface **list, FT_Face face, void *aux)
{
	Mixface *f;
	TT_OS2 *o;
	FT_ULong r;
	FT_UInt g;
	Rule *u;
	const char *name;
	char s[6];
	int caps;

	f = ft_scalloc(1, sizeof *f);
	if(f == NULL)
		return NULL;
	f->aux = aux;
	o = FT_Get_Sfnt_Table(face, FT_SFNT_OS2);
	f->weight = o != NULL ? o->usWeightClass : 400;
	f->italic = (face->style_flags & FT_STYLE_FLAG_ITALIC) != 0;
	f->pixel = o != NULL && o->sFamilyClass == (8<<8|10);
	if(numbered(face)){
		for(g = 1; g < face->num_glyphs; g++)
			if(FT_Get_Glyph_Name(face, g, s, sizeof s) == 0 && mixglyph(face, r = ft_strtol(s, NULL, 16)) == g)
				cover(f, r);
	}else
		for(r = FT_Get_First_Char(face, &g); g != 0 && r < 0x110000; r = FT_Get_Next_Char(face, r, &g))
			cover(f, r);
	if((FT_IS_SFNT(face) || numbered(face)) && FT_IS_SCALABLE(face) && face->family_name != NULL){
		f->kind = kindof(face, o);
		f->family = ft_smalloc(ft_strlen(face->family_name)+1);
		if(f->family != NULL)
			ft_strcpy(f->family, face->family_name);
	}
	name = FT_Get_Postscript_Name(face);
	caps = 0;
	for(u = rules; u->font != NULL; u++)
		if(u->face == NULL && name != NULL && ft_strcmp(u->font, name) == 0){
			u->face = f;
			caps |= u->to == 'A';
		}
	/* script has a small x or none: go by its capitals, 1.37 times as high in most fonts */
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

/* the plain letter for a mathematical one, if the family has that style */
static Mixface*
styled(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g;
	char *family, mono[100];
	int s, bold, italic;

	if(r >= 0x1d400 && r < 0x1d6a4){
		r -= 0x1d400;
		s = letters[r/52];
		r = r%52 < 26 ? 'A' + r%52 : 'a' + r%52-26;
	}else if(r >= 0x1d6a8 && r < 0x1d7ca){
		r -= 0x1d6a8;
		s = greeks[r/58];
		r %= 58;
		if(r == 25 || r > 50)	/* nabla, and variants of letters */
			return NULL;
		r = r < 25 ? 0x391 + r : 0x3b1 + r-26;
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
 * Lines, blocks, small arrowheads and the figure space, the blank
 * of a drawing: they join, so all are to be of one width.
 */
int
mixcell(FT_ULong r)
{
	return r >= 0x2500 && r < 0x25a0
	|| r == 0x25b4 || r == 0x25b8 || r == 0x25be || r == 0x25c2
	|| r == 0x2007;
}

/*
 * Is g better than b at lending r to f?  Ideographs all come
 * from the largest font: Japanese and Chinese ones don't mix.
 */
static int
better(Mixface *f, Mixface *g, Mixface *b, FT_ULong r)
{
	int d, kind;

	if(g->pixel != b->pixel)
		return b->pixel;
	if((r >= 0x2e80 && r < 0xa000 || r >= 0x20000) && g->ncover != b->ncover)
		return g->ncover > b->ncover;
	kind = f->kind;
	if(mixcell(r))
		kind = Mono;
	if((g->kind == kind) != (b->kind == kind))
		return g->kind == kind;
	d = dist(g, f->weight, f->italic) - dist(b, f->weight, f->italic);
	if(d != 0)
		return d < 0;
	return g->ncover > b->ncover;
}

/* the rule for r, if its font is there and has the glyph */
static Rule*
rule(FT_ULong r)
{
	Rule *u;

	for(u = rules; u->font != NULL; u++)
		if(u->face != NULL && r >= u->lo && r <= u->hi && has(u->face, u->to + r-u->lo))
			return u;
	return NULL;
}

/*
 * The face that draws f's r, and in *rr the rune to draw there;
 * NULL if none does.
 */
Mixface*
mixfind(Mixface *list, Mixface *f, FT_ULong r, FT_ULong *rr)
{
	Mixface *g, *b;
	Rule *u;
	FT_ULong m;
	int i;

	*rr = r;
	m = r;
	for(i = 0; old[i][0] != 0; i++)
		if(old[i][0] == r)
			m = old[i][1];
	u = rule(m);
	/* many fonts have only an old letter or two: draw them as the others are */
	if(m == r || u == NULL || f->cover[0x1d4] != NULL){
		if(has(f, r))
			return f;
		if(f->family != NULL){
			if((g = kin(list, f->family, f->weight, f->italic, r)) != NULL)
				return g;
			if((g = styled(list, f, m, rr)) != NULL)
				return g;
		}
	}
	if(u != NULL){
		*rr = u->to + m-u->lo;
		return u->face;
	}
	if(r >= 0xe000 && r < 0xf900 || r >= 0xf0000)	/* private use */
		return NULL;
	b = NULL;
	for(g = list; g != NULL; g = g->next)
		if(g->family != NULL && has(g, r) && (b == NULL || better(f, g, b, r)))
			b = g;
	return b;
}

/*
 * The letters that spell r, if it's a word: puts them in w, which
 * holds Mixword, and returns how many, 0 if it isn't.  For runes
 * that mixfind doesn't find in f itself.
 */
int
mixword(FT_ULong r, FT_ULong *w)
{
	unsigned char *s;
	FT_ULong n;
	int i, k;

	for(i = 0; words[i].s != NULL; i++){
		if(r < words[i].lo)
			break;
		n = r - words[i].lo;
		for(s = (unsigned char*)words[i].s; *s != 0 && n > 0; s++)
			if(*s == ' ')
				n--;
		for(k = 0; *s != 0 && *s != ' ' && k < Mixword; s++)
			if(*s < 0x80)
				w[k++] = *s;
			else{	/* µ, ², ³, Ω */
				w[k++] = (*s&0x1f)<<6 | s[1]&0x3f;
				s++;
			}
		if(k > 0)
			return k;
	}
	return 0;
}

/*
 * A quick look before asking mixfind for each of the 32 runes
 * around r: 0 if none of them can be drawn.
 */
int
mixany(Mixface *list, FT_ULong r)
{
	Mixface *g;
	FT_UInt32 *b;

	/* another rune's glyph may do, or a word's */
	if(r >= 0x1d400 && r < 0x1d800 || r>>8 == 0x21 || r>>8 == 0x24
	|| r>>8 == 0x33 || r>>8 == 0x1f1)
		return 1;
	for(g = list; g != NULL; g = g->next){
		b = g->cover[r>>8];
		if(b != NULL && b[r>>5&7] != 0)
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
