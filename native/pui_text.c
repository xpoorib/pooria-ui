/* pui_text.c — the text stack.
 *
 *   decode UTF-8 → FriBidi (Unicode Bidirectional Algorithm)
 *                → runs by embedding level → HarfBuzz (shaping, kerning,
 *                  Arabic/Persian joining, ligatures)
 *                → FreeType (glyph rasterization) → SDL atlas → screen.
 *
 * Everything is cached: shaped strings (per text+size+wrap) and raster
 * glyphs (per face+size+glyph id) live in per-app hash tables, so a
 * steady-state frame only issues SDL_RenderCopy calls.
 *
 * Font discovery walks a curated per-OS list (plus $POORIA_UI_FONT and
 * ui_set(app, "font", path)); missing coverage falls through to the next
 * face via FreeType's cmap, which is what makes mixed Latin/Persian text
 * render with a single logical run layout.
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "pui.h"

#include <stdlib.h>
#include <string.h>

/* ================= glyph atlas ================= */

typedef struct {
  int used;
  int face, size;
  uint32_t gid;
  PuiGlyphSlot slot;
} GEnt;

typedef struct {
  GEnt *tab;
  int cap, used;
} PuiGlyphCache;

typedef struct {
  int used;
  uint64_t hash;
  int size_px, wrap_w;
  char *text;
  int len;
  PuiShaped *sh;
} SEnt;

typedef struct {
  SEnt *tab;
  int cap, used;
} PuiShapeCache;

#define PUI_PAGE 1024
#define PUI_GLYPH_CAP 4096
#define PUI_SHAPE_CAP 256

static PuiGlyphCache *gcache(PuiApp *a) {
  if (!a->glyph_cache) {
    PuiGlyphCache *g = (PuiGlyphCache *)calloc(1, sizeof(PuiGlyphCache));
    g->cap = PUI_GLYPH_CAP;
    g->tab = (GEnt *)calloc((size_t)g->cap, sizeof(GEnt));
    a->glyph_cache = g;
  }
  return (PuiGlyphCache *)a->glyph_cache;
}

static PuiShapeCache *scache(PuiApp *a) {
  if (!a->shape_cache) {
    PuiShapeCache *g = (PuiShapeCache *)calloc(1, sizeof(PuiShapeCache));
    g->cap = PUI_SHAPE_CAP;
    g->tab = (SEnt *)calloc((size_t)g->cap, sizeof(SEnt));
    a->shape_cache = g;
  }
  return (PuiShapeCache *)a->shape_cache;
}

static void shape_cache_clear(PuiApp *a) {
  PuiShapeCache *g = (PuiShapeCache *)a->shape_cache;
  if (!g) return;
  for (int i = 0; i < g->cap; i++) {
    if (g->tab[i].used) {
      pui_shaped_free(g->tab[i].sh);
      free(g->tab[i].text);
      g->tab[i].used = 0;
    }
  }
  g->used = 0;
}

void pui_text_reset(PuiApp *a) { shape_cache_clear(a); }

static void glyph_cache_reset(PuiApp *a) {
  PuiGlyphCache *g = gcache(a);
  memset(g->tab, 0, (size_t)g->cap * sizeof(GEnt));
  g->used = 0;
  for (int i = 0; i < a->npages; i++) {
    a->pages[i].sx = a->pages[i].sy = a->pages[i].sh = 0;
  }
}

/* ================= font discovery ================= */

static const char *FONT_CANDIDATES[] = {
  /* Linux */
  "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
  "/usr/share/fonts/TTF/DejaVuSans.ttf",
  "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
  "/usr/share/fonts/truetype/freefont/FreeSans.ttf",
  "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
  "/usr/share/fonts/noto/NotoSans-Regular.ttf",
  "/usr/share/fonts/truetype/ubuntu/Ubuntu-R.ttf",
  "/usr/share/fonts/opentype/noto/NotoSansArabic-Regular.ttf",
  "/usr/share/fonts/truetype/noto/NotoNaskhArabic-Regular.ttf",
  "/usr/share/fonts/urw-base35/NimbusSans-Regular.otf",
  /* CJK (loaded as fallback faces when installed) */
  "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
  "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
  "/usr/share/fonts/opentype/noto/NotoSansCJKsc-Regular.otf",
  "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",
  /* Windows */
  "C:\\Windows\\Fonts\\msyh.ttc",
  "C:\\Windows\\Fonts\\simsun.ttc",
  "C:\\Windows\\Fonts\\segoeui.ttf",
  "C:\\Windows\\Fonts\\arial.ttf",
  "C:\\Windows\\Fonts\\tahoma.ttf",
  /* macOS */
  "/System/Library/Fonts/Helvetica.ttc",
  "/System/Library/Fonts/Supplemental/Arial.ttf",
  "/System/Library/Fonts/Supplemental/GeezaPro.ttc",
  "/Library/Fonts/Arial.ttf",
  "/System/Library/Fonts/PingFang.ttc",
  "/System/Library/Fonts/Supplemental/Songti.ttc",
  NULL
};

static int face_covers(FT_Face face, uint32_t cp) {
  if (!face) return 0;
  return FT_Get_Char_Index(face, cp) != 0;
}

static FT_Library g_ft = NULL;

static int font_load_at(PuiApp *a, const char *path, int at_front) {
  if (!g_ft) return 0;
  FT_Face face = NULL;
  if (FT_New_Face(g_ft, path, 0, &face) != 0 || !face) return 0;

  if (a->nfonts == a->caps_fonts) {
    int cap = a->caps_fonts ? a->caps_fonts * 2 : 8;
    PuiFontFace *nf = (PuiFontFace *)realloc(a->fonts,
                                             (size_t)cap * sizeof(PuiFontFace));
    if (!nf) { FT_Done_Face(face); return 0; }
    memset(nf + a->caps_fonts, 0, (size_t)(cap - a->caps_fonts) * sizeof(PuiFontFace));
    a->fonts = nf;
    a->caps_fonts = cap;
  }
  int idx = at_front ? 0 : a->nfonts;
  if (at_front && a->nfonts > 0)
    memmove(a->fonts + 1, a->fonts, (size_t)a->nfonts * sizeof(PuiFontFace));
  memset(&a->fonts[idx], 0, sizeof(PuiFontFace));
  a->fonts[idx].path = pui_strdup(path);
  a->fonts[idx].face = face;
  a->fonts[idx].loaded = 1;
  a->fonts[idx].px_size = -1;
  hb_blob_t *blob = hb_blob_create_from_file(path);
  if (blob) {
    a->fonts[idx].hb = hb_face_create(blob, 0);
    hb_blob_destroy(blob);
  }
  if (a->fonts[idx].hb)
    a->fonts[idx].hbfont = hb_font_create(a->fonts[idx].hb);
  a->nfonts++;

  /* indices shifted: glyph cache keys are stale */
  glyph_cache_reset(a);
  shape_cache_clear(a);
  return 1;
}

void pui_font_add(PuiApp *a, const char *path) {
  if (!path || !*path) return;
  font_load_at(a, path, 1);
}

void pui_text_init(PuiApp *a) {
  if (!g_ft) {
    if (FT_Init_FreeType(&g_ft) != 0) g_ft = NULL;
  }
  if (!g_ft) return;

  /* $POORIA_UI_FONT — colon (semicolon on Windows) separated, primary first */
  const char *env = SDL_getenv("POORIA_UI_FONT");
  if (env && *env) {
    char *copy = pui_strdup(env);
    char *save = NULL;
    char *tok = strtok_r(copy, ":;", &save);
    while (tok) {
      font_load_at(a, tok, 1); /* each becomes the new primary; reverse ok */
      tok = strtok_r(NULL, ":;", &save);
    }
    free(copy);
  }
  for (int i = 0; FONT_CANDIDATES[i]; i++) {
    if (a->nfonts >= 16) break;
    /* skip duplicates of what we already loaded */
    int dup = 0;
    for (int f = 0; f < a->nfonts; f++)
      if (strcmp(a->fonts[f].path, FONT_CANDIDATES[i]) == 0) dup = 1;
    if (dup) continue;
    font_load_at(a, FONT_CANDIDATES[i], 0);
  }
}

int pui_text_ready(PuiApp *a) { return a->nfonts > 0; }

void pui_text_free(PuiApp *a) {
  /* the caches are created lazily: teardown after a failed start-up (no
   * text was ever drawn) must not touch them */
  shape_cache_clear(a);
  if (a->shape_cache) {
    free(((PuiShapeCache *)a->shape_cache)->tab);
    free(a->shape_cache);
    a->shape_cache = NULL;
  }
  if (a->glyph_cache) {
    free(((PuiGlyphCache *)a->glyph_cache)->tab);
    free(a->glyph_cache);
    a->glyph_cache = NULL;
  }
  for (int i = 0; i < a->npages; i++)
    if (a->pages[i].tex) SDL_DestroyTexture(a->pages[i].tex);
  a->npages = 0;
  for (int i = 0; i < a->nfonts; i++) {
    if (a->fonts[i].hbfont) hb_font_destroy(a->fonts[i].hbfont);
    if (a->fonts[i].hb) hb_face_destroy(a->fonts[i].hb);
    if (a->fonts[i].face) FT_Done_Face(a->fonts[i].face);
    free(a->fonts[i].path);
  }
  free(a->fonts);
  a->fonts = NULL;
  a->nfonts = a->caps_fonts = 0;
}

static int face_for_cp(PuiApp *a, uint32_t cp) {
  for (int i = 0; i < a->nfonts; i++)
    if (face_covers(a->fonts[i].face, cp)) return i;
  return 0;
}

static void face_set_size(PuiApp *a, int face, int size_px) {
  PuiFontFace *f = &a->fonts[face];
  if (f->px_size != size_px) {
    FT_Set_Pixel_Sizes(f->face, 0, size_px);
    f->px_size = size_px;
  }
  if (f->hbfont) hb_font_set_scale(f->hbfont, size_px * 64, size_px * 64);
}

void pui_font_metrics(PuiApp *a, int size_px, double *ascent, double *descent,
                      double *line_h) {
  if (a->nfonts == 0 || !a->fonts[0].face) {
    *ascent = size_px * 0.8;
    *descent = size_px * 0.2;
    *line_h = size_px * 1.2;
    return;
  }
  face_set_size(a, 0, size_px);
  FT_Face f = a->fonts[0].face;
  *ascent = f->size->metrics.ascender / 64.0;
  *descent = -f->size->metrics.descender / 64.0;
  *line_h = f->size->metrics.height / 64.0;
  if (*line_h < *ascent + *descent) *line_h = *ascent + *descent;
  if (*line_h <= 0) *line_h = size_px * 1.2;
}

/* ================= glyph rasterization ================= */

static int atlas_pack(PuiApp *a, int w, int h, SDL_Rect *out, int *page_out) {
  if (w <= 0 || h <= 0) {
    out->x = out->y = out->w = out->h = 0;
    *page_out = -1;
    return 1;
  }
  w += 1; h += 1; /* 1px gutter */
  for (int attempt = 0; attempt < 3; attempt++) {
    for (int p = 0; p < a->npages; p++) {
      PuiAtlasPage *pg = &a->pages[p];
      if (pg->sx + w > PUI_PAGE) { /* shelf full: next shelf */
        pg->sx = 0;
        pg->sy += pg->sh;
        pg->sh = 0;
      }
      if (pg->sy + h <= PUI_PAGE) {
        out->x = pg->sx;
        out->y = pg->sy;
        out->w = w - 1;
        out->h = h - 1;
        pg->sx += w;
        if (h > pg->sh) pg->sh = h;
        *page_out = p;
        return 1;
      }
      /* page full: try the next one */
    }
    if (a->npages < 8) {
      int p = a->npages++;
      PuiAtlasPage *pg = &a->pages[p];
      memset(pg, 0, sizeof(*pg));
      pg->w = pg->h = PUI_PAGE;
      pg->tex = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888,
                                  SDL_TEXTUREACCESS_STREAMING, PUI_PAGE, PUI_PAGE);
      if (!pg->tex) return 0;
      unsigned char *zero = (unsigned char *)calloc((size_t)PUI_PAGE * PUI_PAGE, 4);
      if (zero) {
        SDL_UpdateTexture(pg->tex, NULL, zero, PUI_PAGE * 4);
        free(zero);
      }
      SDL_SetTextureBlendMode(pg->tex, SDL_BLENDMODE_BLEND);
      continue;
    }
    glyph_cache_reset(a); /* atlas full: recycle */
  }
  return 0;
}

static uint64_t glyph_key(int face, int size, uint32_t gid) {
  uint64_t h = pui_hash(&face, sizeof face);
  h = h * 31 + (uint64_t)size;
  h = h * 31 + gid;
  return h;
}

PuiGlyphSlot *pui_glyph_slot(PuiApp *a, int face, uint32_t gid, int size_px) {
  if (face < 0 || face >= a->nfonts || size_px < 1) return NULL;
  PuiGlyphCache *g = gcache(a);
  uint64_t h = glyph_key(face, size_px, gid);
  int mask = g->cap - 1;
  int i = (int)(h & (uint64_t)mask);
  for (;;) {
    GEnt *e = &g->tab[i];
    if (!e->used) break;
    if (e->face == face && e->size == size_px && e->gid == gid)
      return &e->slot;
    i = (i + 1) & mask;
  }
  if (g->used * 4 >= g->cap * 3) { glyph_cache_reset(a); return pui_glyph_slot(a, face, gid, size_px); }

  PuiFontFace *f = &a->fonts[face];
  face_set_size(a, face, size_px);
  if (FT_Load_Glyph(f->face, gid, FT_LOAD_RENDER) != 0) return NULL;
  FT_GlyphSlot slot = f->face->glyph;

  GEnt *e = NULL;
  i = (int)(h & (uint64_t)mask);
  for (;;) {
    GEnt *c = &g->tab[i];
    if (!c->used) { e = c; break; }
    i = (i + 1) & mask;
  }
  e->used = 1;
  e->face = face;
  e->size = size_px;
  e->gid = gid;
  memset(&e->slot, 0, sizeof(e->slot));
  e->slot.face = face;
  e->slot.size_px = size_px;
  e->slot.bl = slot->bitmap_left;
  e->slot.bt = slot->bitmap_top;
  g->used++;

  int bw = (int)slot->bitmap.width, bh = (int)slot->bitmap.rows;
  if (bw == 0 || bh == 0) {
    e->slot.page = -1;
    return &e->slot;
  }
  SDL_Rect r;
  int page = -1;
  if (!atlas_pack(a, bw, bh, &r, &page) || page < 0) return &e->slot;
  e->slot.page = page;
  e->slot.rect = r;

  /* upload: white RGB + coverage alpha */
  unsigned char *px = (unsigned char *)malloc((size_t)r.w * (size_t)r.h * 4);
  if (px) {
    int pitch = slot->bitmap.pitch;
    for (int y = 0; y < r.h; y++) {
      const unsigned char *src = slot->bitmap.buffer + y * pitch;
      unsigned char *dst = px + (size_t)y * (size_t)r.w * 4;
      for (int x = 0; x < r.w; x++) {
        unsigned char v = x < bw ? src[x] : 0;
        dst[x * 4 + 0] = 255;
        dst[x * 4 + 1] = 255;
        dst[x * 4 + 2] = 255;
        dst[x * 4 + 3] = v;
      }
    }
    SDL_UpdateTexture(a->pages[page].tex, &r, px, r.w * 4);
    free(px);
  }
  return &e->slot;
}

/* ================= shaping ================= */

static PuiShapedLine *line_new(void) {
  PuiShapedLine *l = (PuiShapedLine *)calloc(1, sizeof(PuiShapedLine));
  return l;
}

/* Release a line's arrays in place (the line itself may live in an
 * array or on the stack). */
static void line_clear(PuiShapedLine *l) {
  free(l->gid); free(l->fc); free(l->ox); free(l->oy);
  free(l->bw); free(l->bh); free(l->adv); free(l->cl);
  memset(l, 0, sizeof(*l));
}

void pui_shaped_free(PuiShaped *s) {
  if (!s) return;
  for (int i = 0; i < s->nl; i++) line_clear(&s->lines[i]);
  free(s->lines);
  free(s);
}

static PuiShaped *shaped_new(int nl, int size_px) {
  PuiShaped *s = (PuiShaped *)calloc(1, sizeof(PuiShaped));
  s->nl = nl;
  s->lines = (PuiShapedLine *)calloc((size_t)(nl ? nl : 1), sizeof(PuiShapedLine));
  s->size_px = size_px;
  return s;
}

static PuiShaped *shaped_clone(PuiShaped *src) {
  PuiShaped *s = shaped_new(src->nl, src->size_px);
  s->line_h = src->line_h;
  s->width = src->width;
  s->height = src->height;
  s->face = src->face;
  for (int li = 0; li < src->nl; li++) {
    PuiShapedLine *d = &s->lines[li];
    PuiShapedLine *u = &src->lines[li];
    *d = *u;
    if (u->n > 0) {
      size_t n = (size_t)u->n;
      d->gid = (uint32_t *)malloc(n * sizeof(uint32_t));
      d->fc = (int *)malloc(n * sizeof(int));
      d->ox = (float *)malloc(n * sizeof(float));
      d->oy = (float *)malloc(n * sizeof(float));
      d->bw = (int *)malloc(n * sizeof(int));
      d->bh = (int *)malloc(n * sizeof(int));
      d->adv = (float *)malloc(n * sizeof(float));
      d->cl = (int *)malloc(n * sizeof(int));
      memcpy(d->gid, u->gid, n * sizeof(uint32_t));
      memcpy(d->fc, u->fc, n * sizeof(int));
      memcpy(d->ox, u->ox, n * sizeof(float));
      memcpy(d->oy, u->oy, n * sizeof(float));
      memcpy(d->bw, u->bw, n * sizeof(int));
      memcpy(d->bh, u->bh, n * sizeof(int));
      memcpy(d->adv, u->adv, n * sizeof(float));
      memcpy(d->cl, u->cl, n * sizeof(int));
    } else {
      memset(d, 0, sizeof(*d));
      d->off = u->off;
      d->width = 0;
      d->ascent = u->ascent;
      d->descent = u->descent;
    }
  }
  return s;
}

/* Append one glyph to a line being built. */
typedef struct {
  PuiShapedLine *l;
  int cap;
} LineBuilder;

static void lb_init(LineBuilder *b, PuiShapedLine *l) {
  b->l = l;
  b->cap = 0;
}

static void lb_push(LineBuilder *b, uint32_t gid, int face, float ox, float oy,
                    int bw, int bh, float adv, int cl) {
  PuiShapedLine *l = b->l;
  if (l->n == b->cap) {
    int cap = b->cap ? b->cap * 2 : 16;
    l->gid = (uint32_t *)realloc(l->gid, (size_t)cap * sizeof(uint32_t));
    l->fc = (int *)realloc(l->fc, (size_t)cap * sizeof(int));
    l->ox = (float *)realloc(l->ox, (size_t)cap * sizeof(float));
    l->oy = (float *)realloc(l->oy, (size_t)cap * sizeof(float));
    l->bw = (int *)realloc(l->bw, (size_t)cap * sizeof(int));
    l->bh = (int *)realloc(l->bh, (size_t)cap * sizeof(int));
    l->adv = (float *)realloc(l->adv, (size_t)cap * sizeof(float));
    l->cl = (int *)realloc(l->cl, (size_t)cap * sizeof(int));
    b->cap = cap;
  }
  int i = l->n++;
  l->gid[i] = gid;
  l->fc[i] = face;
  l->ox[i] = ox;
  l->oy[i] = oy;
  l->bw[i] = bw;
  l->bh[i] = bh;
  l->adv[i] = adv;
  l->cl[i] = cl;
}

/* Shape one physical line (no newlines) into `line`. Returns line width. */
static float shape_line(PuiApp *a, const char *text, int len, int size_px,
                        int line_off, PuiShapedLine *line) {
  double asc, desc, lh;
  pui_font_metrics(a, size_px, &asc, &desc, &lh);
  line->off = line_off;
  line->ascent = (float)asc;
  line->descent = (float)desc;
  line->width = 0;
  if (len <= 0) return 0;

  /* decode UTF-8 → code points + byte offsets */
  int maxcp = len + 1;
  FriBidiChar *cp = (FriBidiChar *)malloc((size_t)maxcp * sizeof(FriBidiChar));
  int *cboff = (int *)malloc((size_t)maxcp * sizeof(int));
  int ncp = 0;
  int i = 0;
  while (i < len) {
    int adv = 0;
    uint32_t c = pui_utf8_at(text, len, i, &adv);
    if (adv <= 0) break;
    cp[ncp] = (FriBidiChar)c;
    cboff[ncp] = i;
    ncp++;
    i += adv;
  }
  if (ncp == 0) { free(cp); free(cboff); return 0; }

  FriBidiLevel *levels = (FriBidiLevel *)malloc((size_t)ncp);
  FriBidiStrIndex *v2l = (FriBidiStrIndex *)malloc((size_t)ncp * sizeof(FriBidiStrIndex));
  FriBidiChar *visual = (FriBidiChar *)malloc((size_t)ncp * sizeof(FriBidiChar));
  FriBidiStrIndex *l2v = (FriBidiStrIndex *)malloc((size_t)ncp * sizeof(FriBidiStrIndex));
  FriBidiParType base = FRIBIDI_PAR_ON;
  FriBidiStrIndex got = fribidi_log2vis(cp, ncp, &base, visual, l2v, v2l, levels);
  if (got <= 0) { /* bidi failed: lay out LTR as-is */
    got = 0;
    for (int k = 0; k < ncp; k++) { visual[k] = cp[k]; v2l[k] = k; levels[k] = 0; }
  }

  /* group visual positions into runs of equal level */
  LineBuilder b;
  lb_init(&b, line);
  float pen = 0;
  int vi = 0;
  hb_buffer_t *buf = hb_buffer_create();
  uint32_t *tmpcp = (uint32_t *)malloc((size_t)ncp * sizeof(uint32_t));

  while (vi < ncp) {
    FriBidiLevel lvl = levels[v2l[vi]];
    int vj = vi;
    while (vj < ncp && levels[v2l[vj]] == lvl) vj++;
    /* logical range of this run */
    int l0 = ncp, l1 = 0;
    for (int k = vi; k < vj; k++) {
      int L = v2l[k];
      if (L < l0) l0 = L;
      if (L + 1 > l1) l1 = L + 1;
    }
    int nrun = l1 - l0;
    int rtl = lvl & 1;

    /* logical-order code points, mirrored when the run is RTL */
    for (int k = 0; k < nrun; k++) {
      FriBidiChar m = cp[l0 + k];
      if (rtl) {
        FriBidiChar mm;
        if (fribidi_get_mirror_char(m, &mm)) m = mm;
      }
      tmpcp[k] = (uint32_t)m;
    }

    hb_buffer_reset(buf);
    hb_buffer_add_utf32(buf, tmpcp, nrun, 0, nrun);
    hb_buffer_guess_segment_properties(buf);
    hb_buffer_set_direction(buf, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);

    int face = face_for_cp(a, cp[l0]);
    if (a->nfonts > 0 && a->fonts[face].hbfont) {
      face_set_size(a, face, size_px);
      hb_shape(a->fonts[face].hbfont, buf, NULL, 0);
    } else {
      hb_buffer_set_length(buf, 0);
    }

    unsigned int ng = 0;
    hb_glyph_info_t *infos = hb_buffer_get_glyph_infos(buf, &ng);
    hb_glyph_position_t *poss = hb_buffer_get_glyph_positions(buf, &ng);

    for (unsigned int k = 0; k < ng; k++) {
      int cluster = l0 + (int)infos[k].cluster; /* logical cp index */
      uint32_t gid = infos[k].codepoint;
      float adv = poss ? poss[k].x_advance / 64.0f : 0;
      float xoff = poss ? poss[k].x_offset / 64.0f : 0;
      float yoff = poss ? poss[k].y_offset / 64.0f : 0;
      /* fallback: a glyph this face lacks → try the covering face alone */
      if (gid == 0 && a->nfonts > 1) {
        int alt = face_for_cp(a, cp[cluster]);
        if (alt != face && a->fonts[alt].hbfont) {
          hb_buffer_t *b2 = hb_buffer_create();
          hb_buffer_add_utf32(b2, &tmpcp[cluster - l0], 1, 0, 1);
          hb_buffer_guess_segment_properties(b2);
          hb_buffer_set_direction(b2, rtl ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
          face_set_size(a, alt, size_px);
          hb_shape(a->fonts[alt].hbfont, b2, NULL, 0);
          unsigned int n2 = 0;
          hb_glyph_info_t *i2 = hb_buffer_get_glyph_infos(b2, &n2);
          hb_glyph_position_t *p2 = hb_buffer_get_glyph_positions(b2, &n2);
          if (n2 > 0 && i2[0].codepoint != 0) {
            gid = i2[0].codepoint;
            face = alt;
            adv = p2[0].x_advance / 64.0f;
            xoff = p2[0].x_offset / 64.0f;
            yoff = p2[0].y_offset / 64.0f;
          }
          hb_buffer_destroy(b2);
        }
      }
      PuiGlyphSlot *gs = pui_glyph_slot(a, face, gid, size_px);
      int bw = gs ? gs->rect.w : 0, bh = gs ? gs->rect.h : 0;
      lb_push(&b, gid, face, pen + xoff, -yoff, bw, bh, adv, cboff[cluster]);
      pen += adv;
    }
    vi = vj;
  }

  hb_buffer_destroy(buf);
  free(tmpcp);
  free(cp);
  free(cboff);
  free(levels);
  free(v2l);
  free(visual);
  free(l2v);
  line->width = pen;
  return pen;
}

/* greedy word wrap around ASCII spaces */
static void shape_wrapped(PuiApp *a, const char *text, int len, int size_px,
                          int wrap_w, int line_off, PuiShapedLine **out_lines,
                          int *out_n, int *out_cap) {
  double asc, desc, lh;
  pui_font_metrics(a, size_px, &asc, &desc, &lh);

  /* first: does the whole line fit? */
  PuiShapedLine tmp;
  memset(&tmp, 0, sizeof tmp);
  float w = shape_line(a, text, len, size_px, line_off, &tmp);
  if (w <= wrap_w || len == 0) {
    /* keep as-is */
    if (*out_n == *out_cap) {
      *out_cap = *out_cap ? *out_cap * 2 : 4;
      *out_lines = (PuiShapedLine *)realloc(*out_lines,
                                            (size_t)*out_cap * sizeof(PuiShapedLine));
    }
    (*out_lines)[(*out_n)++] = tmp;
    return;
  }
  line_clear(&tmp);

  /* split into space-separated tokens */
  int pos = 0;
  PuiShapedLine cur;
  memset(&cur, 0, sizeof cur);
  LineBuilder b;
  lb_init(&b, &cur);
  float pen = 0;
  while (pos < len) {
    /* token: [pos, tend) */
    int tend = pos;
    while (tend < len && text[tend] != ' ') tend++;
    /* include trailing spaces with the word */
    int wend = tend;
    while (wend < len && text[wend] == ' ') wend++;

    PuiShapedLine tok;
    memset(&tok, 0, sizeof tok);
    float tw = shape_line(a, text + pos, wend - pos, size_px, line_off + pos, &tok);
    if (pen > 0 && pen + tw > wrap_w && tok.n > 0) {
      /* flush current line */
      cur.width = pen;
      cur.off = line_off;
      cur.ascent = (float)asc;
      cur.descent = (float)desc;
      if (*out_n == *out_cap) {
        *out_cap = *out_cap ? *out_cap * 2 : 4;
        *out_lines = (PuiShapedLine *)realloc(*out_lines,
                                              (size_t)*out_cap * sizeof(PuiShapedLine));
      }
      (*out_lines)[(*out_n)++] = cur;
      lb_init(&b, &cur);
      pen = 0;
    }
    for (int k = 0; k < tok.n; k++) {
      lb_push(&b, tok.gid[k], tok.fc[k], pen + tok.ox[k], tok.oy[k],
              tok.bw[k], tok.bh[k], tok.adv[k], tok.cl[k]);
    }
    pen += tw;
    line_clear(&tok);
    pos = wend;
    if (wend == tend && tend < len) pos = tend + 1; /* safety on spaces only */
  }
  cur.width = pen;
  cur.off = line_off;
  cur.ascent = (float)asc;
  cur.descent = (float)desc;
  if (*out_n == *out_cap) {
    *out_cap = *out_cap ? *out_cap * 2 : 4;
    *out_lines = (PuiShapedLine *)realloc(*out_lines,
                                          (size_t)*out_cap * sizeof(PuiShapedLine));
  }
  (*out_lines)[(*out_n)++] = cur;
}

static uint64_t shape_hash(const char *text, int len, int size_px, int wrap_w) {
  uint64_t h = pui_hash(text, (size_t)len);
  h ^= (uint64_t)size_px * 0x9e3779b97f4a7c15ULL;
  h ^= (uint64_t)(wrap_w + 1) * 0xbf58476d1ce4e5b9ULL;
  return h;
}

static PuiShaped *shape_build(PuiApp *a, const char *text, int len, int size_px,
                              int wrap_w) {
  /* split physical lines on \n */
  int nlines = 1;
  for (int i = 0; i < len; i++) if (text[i] == '\n') nlines++;
  PuiShaped *s = shaped_new(0, size_px);
  PuiShapedLine *lines = NULL;
  int n = 0, cap = 0;
  int pos = 0;
  for (int li = 0; li < nlines; li++) {
    int end = pos;
    while (end < len && text[end] != '\n') end++;
    int llen = end - pos;
    if (wrap_w > 0 && llen > 0) {
      shape_wrapped(a, text + pos, llen, size_px, wrap_w, pos, &lines, &n, &cap);
    } else {
      if (n == cap) {
        cap = cap ? cap * 2 : 4;
        lines = (PuiShapedLine *)realloc(lines, (size_t)cap * sizeof(PuiShapedLine));
      }
      memset(&lines[n], 0, sizeof(PuiShapedLine));
      shape_line(a, text + pos, llen, size_px, pos, &lines[n]);
      n++;
    }
    pos = end + 1;
  }
  if (n == 0) {
    lines = (PuiShapedLine *)calloc(1, sizeof(PuiShapedLine));
    n = 1;
    lines[0].ascent = (float)(size_px * 0.8);
    lines[0].descent = (float)(size_px * 0.2);
  }
  s->nl = n;
  s->lines = lines;
  double asc, desc, lh;
  pui_font_metrics(a, size_px, &asc, &desc, &lh);
  s->line_h = (float)lh;
  s->height = (float)(lh * n);
  s->width = 0;
  for (int i = 0; i < n; i++)
    if (lines[i].width > s->width) s->width = lines[i].width;
  s->face = 0;
  return s;
}

PuiShaped *pui_shape(PuiApp *a, const char *text, int len, int size_px,
                     int wrap_w) {
  if (size_px < 1) size_px = 12;
  if (a->nfonts == 0) {
    /* no font: produce an empty shape so layout still works */
    PuiShaped *s = shaped_new(1, size_px);
    s->line_h = (float)(size_px * 1.2);
    s->height = s->line_h;
    return s;
  }
  uint64_t h = shape_hash(text, len, size_px, wrap_w);
  PuiShapeCache *g = scache(a);
  int mask = g->cap - 1;
  int i = (int)(h & (uint64_t)mask);
  for (;;) {
    SEnt *e = &g->tab[i];
    if (!e->used) break;
    if (e->hash == h && e->size_px == size_px && e->wrap_w == wrap_w &&
        e->len == len && memcmp(e->text, text, (size_t)len) == 0)
      return shaped_clone(e->sh);
    i = (i + 1) & mask;
  }
  PuiShaped *built = shape_build(a, text, len, size_px, wrap_w);
  if (g->used * 4 >= g->cap * 3) {
    /* wipe oldest half (simple: clear all) */
    shape_cache_clear(a);
    i = (int)(h & (uint64_t)mask);
  }
  for (;;) {
    SEnt *e = &g->tab[i];
    if (!e->used) {
      e->used = 1;
      e->hash = h;
      e->size_px = size_px;
      e->wrap_w = wrap_w;
      e->len = len;
      e->text = pui_strndup(text, (size_t)len);
      e->sh = shaped_clone(built);
      g->used++;
      break;
    }
    i = (i + 1) & mask;
  }
  return built;
}

double pui_text_width(PuiApp *a, const char *text, int len, int size_px) {
  PuiShaped *s = pui_shape(a, text, len, size_px, 0);
  double w = s->width;
  pui_shaped_free(s);
  return w;
}

/* ================= drawing ================= */

void pui_draw_shaped(PuiApp *a, const PuiShaped *s, double x, double y,
                     double w, int align, PuiColor color, const SDL_Rect *clip,
                     int bold) {
  if (!s || s->nl == 0) return;
  SDL_Rect old_clip;
  int had_clip = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &old_clip);
  if (clip) {
    SDL_Rect cur = old_clip;
    if (!had_clip) { cur.x = 0; cur.y = 0; cur.w = a->win_w; cur.h = a->win_h; }
    SDL_Rect out;
    int ix = cur.x > clip->x ? cur.x : clip->x;
    int iy = cur.y > clip->y ? cur.y : clip->y;
    int ir = (cur.x + cur.w) < (clip->x + clip->w) ? (cur.x + cur.w) : (clip->x + clip->w);
    int ib = (cur.y + cur.h) < (clip->y + clip->h) ? (cur.y + cur.h) : (clip->y + clip->h);
    out.x = ix; out.y = iy; out.w = ir > ix ? ir - ix : 0; out.h = ib > iy ? ib - iy : 0;
    SDL_RenderSetClipRect(a->ren, &out);
  }

  Uint8 cr = (Uint8)(color.r * 255), cg = (Uint8)(color.g * 255),
        cb = (Uint8)(color.b * 255), ca = (Uint8)(color.a * 255);
  int size_px = s->size_px;

  for (int li = 0; li < s->nl; li++) {
    const PuiShapedLine *l = &s->lines[li];
    double lx = x;
    if (align == 1) lx = x + (w - l->width) / 2;
    else if (align == 2) lx = x + w - l->width;
    double baseline = y + li * s->line_h + l->ascent;
    for (int gi = 0; gi < l->n; gi++) {
      if (l->bw[gi] <= 0 || l->bh[gi] <= 0) continue;
      PuiGlyphSlot *gs = pui_glyph_slot(a, l->fc[gi], l->gid[gi], size_px);
      if (!gs || gs->page < 0 || gs->rect.w == 0) continue;
      SDL_Rect dst;
      dst.x = (int)(lx + l->ox[gi] + gs->bl + (bold ? 1 : 0));
      dst.y = (int)(baseline + l->oy[gi] - gs->bt);
      dst.w = gs->rect.w;
      dst.h = gs->rect.h;
      SDL_Texture *tex = a->pages[gs->page].tex;
      SDL_SetTextureColorMod(tex, cr, cg, cb);
      SDL_SetTextureAlphaMod(tex, ca);
      SDL_RenderCopy(a->ren, tex, &gs->rect, &dst);
      if (bold) {
        dst.x += 1;
        SDL_RenderCopy(a->ren, tex, &gs->rect, &dst);
      }
    }
  }
  if (clip) {
    if (had_clip) SDL_RenderSetClipRect(a->ren, &old_clip);
    else SDL_RenderSetClipRect(a->ren, NULL);
  }
}

/* Hit-test: point (px) relative to the shaped box origin (x0) → byte
 * offset of the nearest cluster boundary in the source text. */
int pui_hit_text(PuiApp *a, const PuiShaped *s, double x0, double px) {
  (void)a;
  if (!s || s->nl == 0) return 0;
  const PuiShapedLine *l = &s->lines[0]; /* inputs are single-line */
  double rel = px - x0;
  if (l->n == 0) return l->off;
  int best = 0;
  double bestd = 1e30;
  for (int i = 0; i < l->n; i++) {
    double gs = l->ox[i], ge = l->ox[i] + l->adv[i];
    double d;
    if (rel < gs) d = gs - rel;
    else if (rel > ge) d = rel - ge;
    else d = 0;
    if (d < bestd) { bestd = d; best = i; }
  }
  /* click inside the right half of the glyph → after it */
  int cl = l->cl[best];
  if (rel > l->ox[best] + l->adv[best] * 0.5 && best + 1 < l->n)
    cl = l->cl[best + 1];
  return l->off + cl;
}
