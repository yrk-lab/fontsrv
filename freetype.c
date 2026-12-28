#include <ft2build.h>
#include 	FT_FREETYPE_H
#include 	FT_LCD_FILTER_H
#include 	FT_OUTLINE_H
#include <draw.h>
#include <memdraw.h>
#include <bio.h>
#include "dat.h"
#include "fontmix.h"

static FcConfig    *fc;
static FT_Library  lib;
static int dpi = 96;
static Mix *mix;

void
loadfonts(void)
{
	int i;
	FT_Error e;
	FcFontSet *sysfonts;

	if(!FcInit() || (fc=FcInitLoadConfigAndFonts()) == NULL) {
		fprint(2, "fontconfig initialization failed\n");
		exits("fontconfig failed");
	}

	e = FT_Init_FreeType(&lib);
	if(e) {
		fprint(2, "freetype initialization failed: %d\n", e);
		exits("freetype failed");
	}

	sysfonts = FcConfigGetFonts(fc, FcSetSystem);

	xfont = emalloc9p(sysfonts->nfont*sizeof xfont[0]);
	memset(xfont, 0, sysfonts->nfont*sizeof xfont[0]);
	for(i=0; i<sysfonts->nfont; i++) {
		FcChar8 *fullname, *fontfile;
		int index;
		FcPattern *pat = sysfonts->fonts[i];

		if(FcPatternGetString(pat, FC_POSTSCRIPT_NAME, 0, &fullname) != FcResultMatch ||
		   FcPatternGetString(pat, FC_FILE, 0, &fontfile) != FcResultMatch     ||
		   FcPatternGetInteger(pat, FC_INDEX, 0, &index) != FcResultMatch)
			continue;

		xfont[nxfont].name     = strdup((char*)fullname);
		xfont[nxfont].fontfile = strdup((char*)fontfile);
		xfont[nxfont].index    = index;
		nxfont++;
	}

	FcFontSetDestroy(sysfonts);
}

/* Type 1 fonts lend no glyphs, so are not worth opening */
static int
lends(char *file)
{
	uchar b[4];
	int fd, n;

	fd = open(file, OREAD);
	if(fd < 0)
		return 0;
	n = readn(fd, b, sizeof b);
	close(fd);
	return n == sizeof b && (memcmp(b, "\0\1\0\0", 4) == 0 || memcmp(b, "OTTO", 4) == 0
		|| memcmp(b, "true", 4) == 0 || memcmp(b, "ttcf", 4) == 0);
}

static void
loadmix(void)
{
	FT_Face face;
	XFont *f;

	mix = mixopen();
	if(mix == nil)
		sysfatal("out of memory");
	for(f=xfont; f<xfont+nxfont; f++) {
		if(!lends(f->fontfile) || FT_New_Face(lib, f->fontfile, f->index, &face))
			continue;
		f->mix = mixadd(mix, face, f);
		FT_Done_Face(face);
	}
}

void
load(XFont *f)
{
	FT_Face face;
	FT_Error e;
	int i;

	if(f->loaded)
		return;
	if(mix == nil)
		loadmix();

	e = FT_New_Face(lib, f->fontfile, f->index, &face);
	if(e){
		fprint(2, "load failed for %s (%s) index:%d\n", f->name, f->fontfile, f->index);
		return;
	}
	if(!FT_IS_SCALABLE(face)) {
		fprint(2, "%s is a non scalable font, skipping\n", f->name);
		FT_Done_Face(face);
		f->loaded = 1;
		return;
	}
	f->unit = face->units_per_EM;
	f->height = (int)((face->ascender - face->descender) * 1.35);
	f->originy = face->descender * 1.35; // bbox.yMin (or descender)  is negative, because the baseline is y-coord 0

	if(f->mix == nil)
		f->mix = mixadd(mix, face, f);
	FT_Done_Face(face);
	if(f->mix != nil)
		for(i=0; i<nelem(f->range); i++)
			f->range[i] = mixany(mix, f->mix, i*SubfontSize, (i+1)*SubfontSize-1);

	// libdraw expects U+0000 to be present
	if(!f->range[0])
		f->range[0] = 1;

	// fix up file list
	for(i=0; i<nelem(f->range); i++)
		if(f->range[i])
			f->file[f->nfile++] = i;

	f->loaded = 1;
}


/*
 * a glyph in colour: each of red, green and blue is how much of the
 * glyph its stripe has.  FreeType gives them in this order whatever
 * the panel's is; that only shifts what each is drawn from.
 * Nothing clears what a letter leaves outside its cell, the columns
 * x0 to x1: there it is as grey as in the grey sizes, which is the
 * green, the stripe in the pixel's middle.
 */
static void
copylcd(Memimage *m, FT_Bitmap *b, int x0, int x1)
{
	uchar *s, *d;
	int x, y, in;

	for(y=0; y<b->rows; y++) {
		s = b->buffer + y*b->pitch;
		d = byteaddr(m, Pt(0, y));
		for(x=0; x<b->width/3; x++) {
			in = x >= x0 && x < x1;
			d[0] = s[in ? 2 : 1];
			d[1] = s[1];
			d[2] = s[in ? 0 : 1];
			s += 3;
			d += 3;
		}
	}
}

/*
 * Load rune r of font xf, or of the font that stands in for it: then
 * as large as xf's letters, and no higher or lower than its line,
 * up pixels above the baseline and down below.
 */
static FT_GlyphSlot
loadglyph(XFont *xf, FT_Face face, int r, int size, int flags, int up, int down)
{
	FT_GlyphSlot g;
	FT_ULong rr;
	Mixface *mf;
	XFont *of;
	double scale, s;
	int k, i, top, bottom;

	k = FT_Get_Char_Index(face, r);
	if(k != 0 || xf->mix == nil)
		return k != 0 && FT_Load_Glyph(face, k, flags) == 0 ? face->glyph : nil;

	mf = mixfind(mix, xf->mix, r, &rr);
	if(mf == nil)
		return nil;
	of = mf->aux;
	if(of->face == nil && FT_New_Face(lib, of->fontfile, of->index, (FT_Face*)&of->face)) {
		of->face = nil;
		return nil;
	}
	face = of->face;
	scale = mixscale(xf->mix, mf, rr);
	g = nil;
	for(i=0; i<3; i++) {
		if(FT_Set_Char_Size(face, 0, size*64*scale, dpi, dpi) || FT_Load_Char(face, rr, flags))
			return nil;
		g = face->glyph;
		/* boxes and blocks join across lines; cut them */
		if(r >= 0x2500 && r < 0x25a0 || g->metrics.height <= 0)
			break;
		top = g->metrics.horiBearingY;
		bottom = g->metrics.height - top;
		s = 1;
		if(top > up*64)
			s = up*64.0/top;
		if(bottom > down*64 && down*64.0/bottom < s)
			s = down*64.0/bottom;
		if(s >= 1)
			break;
		if(s < 0.5)
			s = 0.5;
		scale *= s;
	}
	return g;
}

Memsubfont*
mksubfont(XFont *xf, char *name, int lo, int hi, int size, int smooth)
{
	/* the stripes' middles from the pixel's, in 1/64 of one: red, green, blue */
	static FT_Vector rgb[3] = { {-21, 0}, {0, 0}, {21, 0} };
	static FT_Vector bgr[3] = { {21, 0}, {0, 0}, {-21, 0} };
	FT_Face face;
	FT_Error e;
	Memimage *m, *mc, *m1;
	double pixel_size;
	int w, x, y, y0, bw, lcd;
	int i;
	ulong chan;
	Fontchar *fc, *fc0;
	Memsubfont *sf;
	//Point rect_points[4];

	USED(name);
	lcd = smooth == Srgb || smooth == Sbgr;
	chan = lcd ? RGB24 : smooth == Sgrey ? GREY8 : GREY1;

	e = FT_New_Face(lib, xf->fontfile, xf->index, &face);
	if(e){
		fprint(2, "load failed for %s (%s) index:%d\n", xf->name, xf->fontfile, xf->index);
		return nil;
	}

	e = FT_Set_Char_Size(face, 0, size<<6, dpi, dpi);
	if(e){
		fprint(2, "FT_Set_Char_Size failed\n");
		FT_Done_Face(face);
		return nil;
	}

	pixel_size = (dpi*size)/72.0;
	w = x = (int)((face->max_advance_width) * pixel_size/xf->unit + 0.99999999);
	y = (int)((face->ascender - face->descender) * pixel_size/xf->unit + 0.99999999);
	y0 = (int)(-face->descender * pixel_size/xf->unit + 0.99999999);

	if(lcd) {
		FT_Library_SetLcdGeometry(lib, smooth == Sbgr ? bgr : rgb);
		x += 2;	/* the shifted colours reach over the sides */
	}

	m = allocmemimage(Rect(0, 0, x*(hi+1-lo)+1, y+1), chan);
	if(m == nil) {
		FT_Done_Face(face);
		return nil;
	}
	mc = allocmemimage(Rect(0, 0, x+1, y+1), chan);
	if(mc == nil) {
		freememimage(m);
		FT_Done_Face(face);
		return nil;
	}
	memfillcolor(m, DBlack);
	memfillcolor(mc, DBlack);
	fc = malloc((hi+2 - lo) * sizeof fc[0]);
	sf = malloc(sizeof *sf);
	if(fc == nil || sf == nil) {
		freememimage(m);
		freememimage(mc);
		free(fc);
		free(sf);
		FT_Done_Face(face);
		return nil;
	}
	fc0 = fc;

	//rect_points[0] = mc->r.min;
	//rect_points[1] = Pt(mc->r.max.x, mc->r.min.y);
	//rect_points[2] = mc->r.max;
	//rect_points[3] = Pt(mc->r.min.x, mc->r.max.y);

	x = 0;
	for(i=lo; i<=hi; i++, fc++) {
		int r;
		int advance;
		FT_GlyphSlot g;
		Rectangle br;

		fc->x = x;
		fc->top = 0;
		fc->bottom = Dy(m->r);
		e = 1;
		/* hinted the same in grey and in colour, so as wide */
		g = loadglyph(xf, face, i, size, FT_LOAD_NO_AUTOHINT|(smooth != Smono ? 0:FT_LOAD_TARGET_MONO), y - y0, y0);
		if(g != nil) {
			e = FT_Render_Glyph(g, lcd ? FT_RENDER_MODE_LCD :
					smooth != Smono ? FT_RENDER_MODE_NORMAL : FT_RENDER_MODE_MONO);
		}
		if(e || g->advance.x <= 0) {
			fc->width = 0;
			fc->left = 0;
			if(i == 0) {
				drawpjw(m, fc, x, w, y, y - y0);
				x += fc->width;
			}
			continue;
		}

		FT_Bitmap *bitmap = &g->bitmap;
		bw = lcd ? bitmap->width/3 : bitmap->width;
		br = Rect(0, 0, bw, bitmap->rows);
		if(!rectinrect(br, mc->r)) {
			/* larger than the font says; grow */
			combinerect(&br, mc->r);
			freememimage(mc);
			mc = allocmemimage(br, m->chan);
			if(mc == nil)
				goto Err;
		}
		memfillcolor(mc, DBlack);
		uchar *base = byteaddr(mc, mc->r.min);
		advance = (g->advance.x+32) >> 6;

		if(lcd) {
			copylcd(mc, bitmap, -g->bitmap_left,
				advance - g->bitmap_left);
		} else for(r=0; r < bitmap->rows; r++)
			memmove(base + r*mc->width*sizeof(u32int), bitmap->buffer + r*bitmap->pitch, bitmap->pitch);

		if(x + bw > Dx(m->r)) {
			/* likewise */
			m1 = allocmemimage(Rect(0, 0, x + bw + w*(hi-i), Dy(m->r)), m->chan);
			if(m1 == nil)
				goto Err;
			memfillcolor(m1, DBlack);
			memimagedraw(m1, m->r, m, ZP, memopaque, ZP, S);
			freememimage(m);
			m = m1;
		}
		memimagedraw(m, Rect(x, 0, x + bw, y), mc,
			Pt(0, -(y - y0 - g->bitmap_top)),
			memopaque, ZP, S);

		fc->width = advance;
		fc->left = g->bitmap_left;
		x += bw;

#ifdef DEBUG_FT_BITMAP
		for(r=0; r < bitmap->rows; r++) {
			int c;
			uchar *span = bitmap->buffer+(r*bitmap->pitch);
			for(c = 0; c < bitmap->width; c++) {
				fprint(1, "%02x", span[c]);
			}
			fprint(1,"\n");
		}
#endif

#ifdef DEBUG_9_BITMAP
		for(r=0; r < mc->r.max.y; r++) {
			int c;
			uchar *span = base+(r*mc->width*sizeof(u32int));
			for(c = 0; c < Dx(mc->r); c++) {
				fprint(1, "%02x", span[c]);
			}
			fprint(1,"\n");
		}
#endif
	}
	fc->x = x;

	// round up to 32-bit boundary
	// so that in-memory data is same
	// layout as in-file data.
	if(x == 0)
		x = 1;
	if(y == 0)
		y = 1;
	if(smooth != Smono)
		x += -x & 3;
	else
		x += -x & 31;
	m1 = allocmemimage(Rect(0, 0, x, y), chan);
	memfillcolor(m1, DBlack);
	memimagedraw(m1, m1->r, m, m->r.min, memopaque, ZP, S);
	freememimage(m);
	freememimage(mc);

	sf->name = nil;
	sf->n = hi+1 - lo;
	sf->height = Dy(m1->r);
	sf->ascent = Dy(m1->r) - y0;
	sf->info = fc0;
	sf->bits = m1;

	FT_Done_Face(face);
	return sf;

Err:
	freememimage(m);
	freememimage(mc);
	free(fc0);
	free(sf);
	FT_Done_Face(face);
	return nil;
}
