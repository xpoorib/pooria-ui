/* pui_draw.c — themes and all widget painting.
 *
 * Every widget paints itself from the resolved theme (defaults per
 * kind + per-widget overrides from ui_set). Shapes are built with
 * SDL_RenderGeometry (rounded rects, circles, arcs) so the whole
 * toolkit needs no image assets and scales cleanly under HiDPI.
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "pui.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "pui_vendor/stb_image_write.h"
#include "pui_vendor/stb_image.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PUI_TAU 6.283185307179586
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ================= theme ================= */

static PuiColor hx(const char *s) { return pui_hex(s, (PuiColor){0, 0, 0, 1}); }

void pui_theme_default(PuiTheme *t, int dark) {
  memset(t, 0, sizeof(*t));
  t->dark = dark;
  if (dark) {
    t->bg        = hx("#171a21");
    t->panel     = hx("#1f232c");
    t->panel_alt = hx("#262b36");
    t->text      = hx("#e6e9ef");
    t->text_dim  = hx("#8b93a3");
    t->accent    = hx("#4f8cff");
    t->accent_fg = hx("#ffffff");
    t->border    = hx("#333a47");
    t->input_bg  = hx("#12151b");
    t->hover     = hx("#ffffff12");
    t->pressed   = hx("#ffffff1f");
    t->selection = hx("#4f8cff4d");
    t->overlay   = hx("#0000008c");
    t->danger    = hx("#e5534b");
    t->success   = hx("#3fb950");
    t->warning   = hx("#d29922");
    t->shadow    = hx("#00000073");
  } else {
    t->bg        = hx("#f5f6f8");
    t->panel     = hx("#ffffff");
    t->panel_alt = hx("#eceef2");
    t->text      = hx("#1b1f27");
    t->text_dim  = hx("#6b7280");
    t->accent    = hx("#2f6fed");
    t->accent_fg = hx("#ffffff");
    t->border    = hx("#d4d8e0");
    t->input_bg  = hx("#ffffff");
    t->hover     = hx("#0000000f");
    t->pressed   = hx("#0000001f");
    t->selection = hx("#2f6fed38");
    t->overlay   = hx("#14161a73");
    t->danger    = hx("#d93025");
    t->success   = hx("#1a7f37");
    t->warning   = hx("#b45309");
    t->shadow    = hx("#00000040");
  }
  t->font_size = 14;
  t->radius = 6;
  t->gap = 8;
  t->padding = 8;
}

/* ================= resolved widget style ================= */

PuiColor pui_widget_bg(PuiWidget *w) {
  PuiTheme *t = &w->app->theme;
  if (w->bg.a >= 0) return w->bg;
  const char *k = w->kind;
  if (strcmp(k, "button") == 0) return w->pressed ? t->pressed : (w->hovered ? hx("#ffffff1a") : t->panel);
  if (strcmp(k, "input") == 0 || strcmp(k, "dropdown") == 0) return t->input_bg;
  if (strcmp(k, "list") == 0 || strcmp(k, "table") == 0 ||
      strcmp(k, "tree") == 0 || strcmp(k, "scroll") == 0) return t->panel;
  if (strcmp(k, "tabs") == 0) return t->panel;
  if (strcmp(k, "menubar") == 0) return t->panel_alt;
  if (strcmp(k, "menu") == 0) return t->panel;
  if (strcmp(k, "progress") == 0) return t->panel_alt;
  if (strcmp(k, "slider") == 0) return (PuiColor){0, 0, 0, 0};
  if (strcmp(k, "separator") == 0) return t->border;
  return (PuiColor){0, 0, 0, 0}; /* transparent */
}

PuiColor pui_widget_fg(PuiWidget *w) {
  PuiTheme *t = &w->app->theme;
  if (w->fg.a >= 0) return w->fg;
  if (!w->enabled) return t->text_dim;
  return t->text;
}

PuiColor pui_widget_border(PuiWidget *w) {
  PuiTheme *t = &w->app->theme;
  if (w->border.a >= 0) return w->border;
  const char *k = w->kind;
  if (strcmp(k, "input") == 0 || strcmp(k, "dropdown") == 0 ||
      strcmp(k, "list") == 0 || strcmp(k, "table") == 0 ||
      strcmp(k, "tree") == 0) {
    if (w->app->focus == w->id) return t->accent;
    return t->border;
  }
  return t->border;
}

double pui_widget_radius(PuiWidget *w) {
  if (w->radius >= 0) return w->radius;
  const char *k = w->kind;
  if (strcmp(k, "label") == 0 || strcmp(k, "separator") == 0 ||
      strcmp(k, "spacer") == 0 || strcmp(k, "root") == 0 ||
      strcmp(k, "box") == 0 || strcmp(k, "vbox") == 0 ||
      strcmp(k, "hbox") == 0 || strcmp(k, "menubar") == 0 ||
      strcmp(k, "menu") == 0 || strcmp(k, "canvas") == 0)
    return 0;
  return w->app->theme.radius;
}

double pui_widget_font(PuiWidget *w) { return pui_font_size(w); }

/* ================= primitives ================= */

void pui_fill_rect(PuiApp *a, SDL_Rect r, PuiColor c) {
  if (r.w <= 0 || r.h <= 0 || c.a <= 0) return;
  SDL_SetRenderDrawColor(a->ren, (Uint8)(c.r * 255), (Uint8)(c.g * 255),
                         (Uint8)(c.b * 255), (Uint8)(c.a * 255));
  SDL_RenderFillRect(a->ren, &r);
}

static void geo_tri(PuiApp *a, float x1, float y1, float x2, float y2,
                    float x3, float y3, PuiColor c) {
  SDL_Vertex v[3];
  SDL_Color sc = {(Uint8)(c.r * 255), (Uint8)(c.g * 255), (Uint8)(c.b * 255),
                  (Uint8)(c.a * 255)};
  v[0].position.x = x1; v[0].position.y = y1;
  v[1].position.x = x2; v[1].position.y = y2;
  v[2].position.x = x3; v[2].position.y = y3;
  for (int i = 0; i < 3; i++) {
    v[i].color = sc;
    v[i].tex_coord.x = 0;
    v[i].tex_coord.y = 0;
  }
  SDL_RenderGeometry(a->ren, NULL, v, 3, NULL, 0);
}

static void corner_fan(PuiApp *a, float cx, float cy, float r, float a0,
                       float a1, PuiColor c) {
  const int steps = 8;
  for (int i = 0; i < steps; i++) {
    float t0 = a0 + (a1 - a0) * ((float)i / steps);
    float t1 = a0 + (a1 - a0) * ((float)(i + 1) / steps);
    geo_tri(a, cx, cy, cx + r * cosf(t0), cy + r * sinf(t0),
            cx + r * cosf(t1), cy + r * sinf(t1), c);
  }
}

static void corner_ring(PuiApp *a, float cx, float cy, float r_out,
                        float r_in, float a0, float a1, PuiColor c) {
  const int steps = 8;
  for (int i = 0; i < steps; i++) {
    float t0 = a0 + (a1 - a0) * ((float)i / steps);
    float t1 = a0 + (a1 - a0) * ((float)(i + 1) / steps);
    float o0x = cx + r_out * cosf(t0), o0y = cy + r_out * sinf(t0);
    float o1x = cx + r_out * cosf(t1), o1y = cy + r_out * sinf(t1);
    float i0x = cx + r_in * cosf(t0), i0y = cy + r_in * sinf(t0);
    float i1x = cx + r_in * cosf(t1), i1y = cy + r_in * sinf(t1);
    geo_tri(a, o0x, o0y, o1x, o1y, i1x, i1y, c);
    geo_tri(a, o0x, o0y, i1x, i1y, i0x, i0y, c);
  }
}

void pui_rounded_rect(PuiApp *a, SDL_Rect r, double radius, PuiColor c) {
  if (r.w <= 0 || r.h <= 0 || c.a <= 0) return;
  double rad = radius;
  if (rad > r.w / 2.0) rad = r.w / 2.0;
  if (rad > r.h / 2.0) rad = r.h / 2.0;
  if (rad < 0.75) {
    pui_fill_rect(a, r, c);
    return;
  }
  float x = (float)r.x, y = (float)r.y, w = (float)r.w, h = (float)r.h;
  float rr = (float)rad;
  /* center band + side bands */
  SDL_Rect mid = {r.x + (int)rr, r.y, r.w - (int)(rr * 2), r.h};
  pui_fill_rect(a, mid, c);
  SDL_Rect left = {r.x, r.y + (int)rr, (int)rr, r.h - (int)(rr * 2)};
  SDL_Rect right = {r.x + r.w - (int)rr, r.y + (int)rr, (int)rr, r.h - (int)(rr * 2)};
  pui_fill_rect(a, left, c);
  pui_fill_rect(a, right, c);
  /* corners (angles in SDL space: y down) */
  corner_fan(a, x + rr, y + rr, rr, (float)M_PI, (float)(M_PI * 1.5), c);           /* TL */
  corner_fan(a, x + w - rr, y + rr, rr, (float)(M_PI * 1.5), (float)(M_PI * 2), c); /* TR */
  corner_fan(a, x + w - rr, y + h - rr, rr, 0, (float)(M_PI * 0.5), c);             /* BR */
  corner_fan(a, x + rr, y + h - rr, rr, (float)(M_PI * 0.5), (float)M_PI, c);       /* BL */
}

void pui_stroke_rect(PuiApp *a, SDL_Rect r, double radius, double lw,
                     PuiColor c) {
  if (r.w <= 0 || r.h <= 0 || c.a <= 0 || lw <= 0) return;
  double rad = radius;
  if (rad > r.w / 2.0) rad = r.w / 2.0;
  if (rad > r.h / 2.0) rad = r.h / 2.0;
  int t = (int)(lw + 0.5);
  if (t < 1) t = 1;
  if (rad < 0.75) {
    SDL_Rect r1 = {r.x, r.y, r.w, t};
    SDL_Rect r2 = {r.x, r.y + r.h - t, r.w, t};
    SDL_Rect r3 = {r.x, r.y, t, r.h};
    SDL_Rect r4 = {r.x + r.w - t, r.y, t, r.h};
    pui_fill_rect(a, r1, c); pui_fill_rect(a, r2, c);
    pui_fill_rect(a, r3, c); pui_fill_rect(a, r4, c);
    return;
  }
  float x = (float)r.x, y = (float)r.y, w = (float)r.w, h = (float)r.h;
  float rr = (float)rad, li = (float)lw;
  /* side bands */
  SDL_Rect top = {r.x + (int)rr, r.y, r.w - (int)(rr * 2), t};
  SDL_Rect bot = {r.x + (int)rr, r.y + r.h - t, r.w - (int)(rr * 2), t};
  SDL_Rect lft = {r.x, r.y + (int)rr, t, r.h - (int)(rr * 2)};
  SDL_Rect rgt = {r.x + r.w - t, r.y + (int)rr, t, r.h - (int)(rr * 2)};
  pui_fill_rect(a, top, c); pui_fill_rect(a, bot, c);
  pui_fill_rect(a, lft, c); pui_fill_rect(a, rgt, c);
  /* corner rings */
  corner_ring(a, x + rr, y + rr, rr, rr - li, (float)M_PI, (float)(M_PI * 1.5), c);
  corner_ring(a, x + w - rr, y + rr, rr, rr - li, (float)(M_PI * 1.5), (float)(M_PI * 2), c);
  corner_ring(a, x + w - rr, y + h - rr, rr, rr - li, 0, (float)(M_PI * 0.5), c);
  corner_ring(a, x + rr, y + h - rr, rr, rr - li, (float)(M_PI * 0.5), (float)M_PI, c);
}

void pui_line(PuiApp *a, double x1, double y1, double x2, double y2,
              double lw, PuiColor c) {
  if (c.a <= 0 || lw <= 0) return;
  double dx = x2 - x1, dy = y2 - y1;
  double len = sqrt(dx * dx + dy * dy);
  if (len < 0.001) return;
  double nx = -dy / len * (lw / 2), ny = dx / len * (lw / 2);
  geo_tri(a, (float)(x1 + nx), (float)(y1 + ny), (float)(x2 + nx), (float)(y2 + ny),
          (float)(x2 - nx), (float)(y2 - ny), c);
  geo_tri(a, (float)(x1 + nx), (float)(y1 + ny), (float)(x2 - nx), (float)(y2 - ny),
          (float)(x1 - nx), (float)(y1 - ny), c);
}

void pui_circle(PuiApp *a, double cx, double cy, double r, PuiColor fill,
                PuiColor stroke, double lw) {
  if (fill.a > 0 && r > 0.5) {
    const int steps = 24;
    for (int i = 0; i < steps; i++) {
      float t0 = (float)(PUI_TAU * i / steps), t1 = (float)(PUI_TAU * (i + 1) / steps);
      geo_tri(a, (float)cx, (float)cy,
              (float)(cx + r * cos(t0)), (float)(cy + r * sin(t0)),
              (float)(cx + r * cos(t1)), (float)(cy + r * sin(t1)), fill);
    }
  }
  if (stroke.a > 0 && lw > 0) {
    const int steps = 24;
    float ri = (float)(r - lw);
    if (ri < 0) ri = 0;
    for (int i = 0; i < steps; i++) {
      float t0 = (float)(PUI_TAU * i / steps), t1 = (float)(PUI_TAU * (i + 1) / steps);
      float o0x = (float)(cx + r * cos(t0)), o0y = (float)(cy + r * sin(t0));
      float o1x = (float)(cx + r * cos(t1)), o1y = (float)(cy + r * sin(t1));
      float i0x = (float)(cx + ri * cos(t0)), i0y = (float)(cy + ri * sin(t0));
      float i1x = (float)(cx + ri * cos(t1)), i1y = (float)(cy + ri * sin(t1));
      geo_tri(a, o0x, o0y, o1x, o1y, i1x, i1y, stroke);
      geo_tri(a, o0x, o0y, i1x, i1y, i0x, i0y, stroke);
    }
  }
}

/* ================= text helpers ================= */

/* Align resolve: justify start/end mirror under RTL. */
static int text_align(PuiApp *a, PuiWidget *w) {
  int j = w->justify;
  if (a->rtl) {
    if (j == 0) j = 2;
    else if (j == 2) j = 0;
  }
  return j; /* 0 left, 1 center, 2 right */
}

/* For inputs: anchor of the text start edge. */
static double start_anchor(PuiApp *a, PuiWidget *w, double content_x,
                           double content_w, double line_w) {
  (void)w;
  if (a->rtl) return content_x + content_w - line_w;
  return content_x;
}

/* ================= scrollbar ================= */

int pui_scrollbar(PuiApp *a, PuiWidget *w, SDL_Rect *track, SDL_Rect *thumb) {
  (void)a;
  int vertical = w->content_h > w->h - pui_pad_t(w) - pui_pad_b(w) + 0.5;
  int horizontal = w->content_w > w->w - pui_pad_l(w) - pui_pad_r(w) + 0.5;
  if (!vertical && !horizontal) return 0;
  int bw = w->hovered ? 9 : 7;
  if (vertical) {
    track->x = (int)(w->ax + w->w - bw - 1);
    track->y = (int)(w->ay + pui_pad_t(w));
    track->w = bw;
    track->h = (int)(w->h - pui_pad_t(w) - pui_pad_b(w));
    double view = track->h;
    double max_scroll = w->content_h - view;
    if (max_scroll <= 0) return 0;
    double th = view * (view / w->content_h);
    if (th < 24) th = 24;
    thumb->x = track->x + 1;
    thumb->w = track->w - 2;
    thumb->y = track->y + (int)((track->h - th) * (w->scroll_y / max_scroll));
    thumb->h = (int)th;
    return 1;
  }
  if (horizontal) {
    track->y = (int)(w->ay + w->h - bw - 1);
    track->x = (int)(w->ax + pui_pad_l(w));
    track->h = bw;
    track->w = (int)(w->w - pui_pad_l(w) - pui_pad_r(w));
    double view = track->w;
    double max_scroll = w->content_w - view;
    if (max_scroll <= 0) return 0;
    double th = view * (view / w->content_w);
    if (th < 24) th = 24;
    thumb->y = track->y + 1;
    thumb->h = track->h - 2;
    thumb->x = track->x + (int)((track->w - th) * (w->scroll_x / max_scroll));
    thumb->w = (int)th;
    return 1;
  }
  return 0;
}

static void draw_scrollbar(PuiApp *a, PuiWidget *w) {
  SDL_Rect track, thumb;
  if (!pui_scrollbar(a, w, &track, &thumb)) return;
  PuiTheme *t = &a->theme;
  pui_rounded_rect(a, track, 3, (PuiColor){t->text.r, t->text.g, t->text.b, 0.12f});
  pui_rounded_rect(a, thumb, 3, (PuiColor){t->text.r, t->text.g, t->text.b,
                                           w->hovered ? 0.45f : 0.28f});
}

/* ================= canvas ================= */

void pui_draw_canvas(PuiApp *a, PuiWidget *w) {
  PuiCanvasSt *st = (PuiCanvasSt *)w->st;
  if (!st) return;
  double x0 = w->ax + pui_pad_l(w);
  double y0 = w->ay + pui_pad_t(w);
  SDL_Rect saved;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &saved);
  int clip_depth = 0;

  for (int i = 0; i < st->n; i++) {
    PuiCanvasOp *o = &st->ops[i];
    if (o->op == PUI_OP_UNCLIP) {
      if (clip_depth > 0) {
        clip_depth--;
        if (had) SDL_RenderSetClipRect(a->ren, &saved);
        else SDL_RenderSetClipRect(a->ren, NULL);
      }
      continue;
    }
    if (o->op == PUI_OP_CLIP) {
      SDL_Rect c;
      c.x = (int)(x0 + o->x); c.y = (int)(y0 + o->y);
      c.w = (int)o->w; c.h = (int)o->h;
      if (clip_depth == 0) {
        SDL_Rect base = saved;
        if (!had) { base.x = 0; base.y = 0; base.w = a->win_w; base.h = a->win_h; }
        SDL_Rect out;
        int ix = base.x > c.x ? base.x : c.x;
        int iy = base.y > c.y ? base.y : c.y;
        int ir = (base.x + base.w) < (c.x + c.w) ? (base.x + base.w) : (c.x + c.w);
        int ib = (base.y + base.h) < (c.y + c.h) ? (base.y + base.h) : (c.y + c.h);
        out.x = ix; out.y = iy;
        out.w = ir > ix ? ir - ix : 0;
        out.h = ib > iy ? ib - iy : 0;
        SDL_RenderSetClipRect(a->ren, &out);
      }
      clip_depth++;
      continue;
    }
    switch (o->op) {
      case PUI_OP_RECT: {
        SDL_Rect r = {(int)(x0 + o->x), (int)(y0 + o->y), (int)o->w, (int)o->h};
        if (o->has_fill) pui_rounded_rect(a, r, o->r, o->fill);
        if (o->has_stroke) pui_stroke_rect(a, r, o->r, o->lw, o->stroke);
        break;
      }
      case PUI_OP_LINE:
        pui_line(a, x0 + o->x, y0 + o->y, x0 + o->x2, y0 + o->y2, o->lw,
                 o->has_stroke ? o->stroke : (o->has_fill ? o->fill : a->theme.text));
        break;
      case PUI_OP_CIRCLE:
        pui_circle(a, x0 + o->x, y0 + o->y, o->r,
                   o->has_fill ? o->fill : (PuiColor){0, 0, 0, 0},
                   o->has_stroke ? o->stroke : (PuiColor){0, 0, 0, 0}, o->lw);
        break;
      case PUI_OP_TEXT: {
        if (!o->text) break;
        int size_px = (int)((o->size > 0 ? o->size : pui_font_size(w)) * a->dpi + 0.5);
        PuiShaped *s = pui_shape(a, o->text, (int)strlen(o->text), size_px, 0);
        double lw = s->width / a->dpi;
        double tx = x0 + o->x;
        if (o->align == 1) tx -= lw / 2;
        else if (o->align == 2) tx -= lw;
        PuiColor c = o->has_fill ? o->fill : pui_widget_fg(w);
        pui_draw_shaped(a, s, tx, y0 + o->y, lw, 0, c, NULL, 0);
        pui_shaped_free(s);
        break;
      }
      case PUI_OP_POLY:
      case PUI_OP_POLYLINE: {
        if (o->npts < 2) break;
        if (o->op == PUI_OP_POLY && o->has_fill) {
          for (int k = 1; k + 1 < o->npts; k++)
            geo_tri(a, (float)(x0 + o->pts[0]), (float)(y0 + o->pts[1]),
                    (float)(x0 + o->pts[k * 2]), (float)(y0 + o->pts[k * 2 + 1]),
                    (float)(x0 + o->pts[(k + 1) * 2]),
                    (float)(y0 + o->pts[(k + 1) * 2 + 1]), o->fill);
        }
        if (o->has_stroke || !o->has_fill) {
          PuiColor c = o->has_stroke ? o->stroke : a->theme.text;
          for (int k = 0; k + 1 < o->npts; k++)
            pui_line(a, x0 + o->pts[k * 2], y0 + o->pts[k * 2 + 1],
                     x0 + o->pts[(k + 1) * 2], y0 + o->pts[(k + 1) * 2 + 1],
                     o->lw, c);
        }
        break;
      }
      case PUI_OP_IMAGE: {
        if (!o->text) break;
        if (!o->tex && !o->load_failed) {
          /* decode once; a missing/corrupt file is remembered so the frame
           * loop does not retry the disk read on every render */
          int iw, ih, n;
          unsigned char *px = stbi_load(o->text, &iw, &ih, &n, 4);
          if (px) {
            o->tex = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STREAMING, iw, ih);
            if (o->tex) {
              SDL_UpdateTexture(o->tex, NULL, px, iw * 4);
              SDL_SetTextureBlendMode(o->tex, SDL_BLENDMODE_BLEND);
              o->tw = iw; o->th = ih;
            }
            stbi_image_free(px);
          }
          if (!o->tex) o->load_failed = 1;
        }
        if (o->tex) {
          SDL_Rect dst = {(int)(x0 + o->x), (int)(y0 + o->y),
                          o->w > 0 ? (int)o->w : o->tw,
                          o->h > 0 ? (int)o->h : o->th};
          SDL_RenderCopy(a->ren, o->tex, NULL, &dst);
        }
        break;
      }
      default: break;
    }
  }
  if (clip_depth > 0) {
    if (had) SDL_RenderSetClipRect(a->ren, &saved);
    else SDL_RenderSetClipRect(a->ren, NULL);
  }
}

/* ================= per-kind painting ================= */

static void draw_check(PuiApp *a, double x, double y, double s, PuiColor c) {
  pui_line(a, x + s * 0.2, y + s * 0.55, x + s * 0.42, y + s * 0.78, 2, c);
  pui_line(a, x + s * 0.42, y + s * 0.78, x + s * 0.8, y + s * 0.25, 2, c);
}

static void draw_label(PuiApp *a, PuiWidget *w) {
  double fs = pui_font_size(w);
  int size_px = (int)(fs * a->dpi + 0.5);
  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double cw = w->w - pl - pui_pad_r(w);
  double wrap_w = w->wrap ? cw * a->dpi : 0;
  PuiShaped *s = pui_shape(a, w->text ? w->text : "",
                           w->text ? (int)strlen(w->text) : 0, size_px,
                           (int)wrap_w);
  pui_draw_shaped(a, s, w->ax + pl, w->ay + pt, cw, text_align(a, w),
                  pui_widget_fg(w), NULL, w->bold == 1);
  pui_shaped_free(s);
}

static void draw_button(PuiApp *a, PuiWidget *w) {
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  PuiTheme *t = &a->theme;
  PuiColor bg = pui_widget_bg(w);
  if (!w->enabled) bg = t->panel_alt;
  pui_rounded_rect(a, r, pui_widget_radius(w), bg);
  if (w->app->focus == w->id)
    pui_stroke_rect(a, r, pui_widget_radius(w), 1.5, t->accent);
  else if (w->border.a >= 0 || w->bg.a >= 0)
    pui_stroke_rect(a, r, pui_widget_radius(w), 1, pui_widget_border(w));

  if (!w->text) return;
  double fs = pui_font_size(w);
  int size_px = (int)(fs * a->dpi + 0.5);
  PuiShaped *s = pui_shape(a, w->text, (int)strlen(w->text), size_px, 0);
  double lh = s->line_h / a->dpi;
  double tx = w->ax + (w->w - s->width / a->dpi) / 2;
  double ty = w->ay + (w->h - lh) / 2;
  pui_draw_shaped(a, s, tx, ty, s->width / a->dpi, 0, pui_widget_fg(w), NULL,
                  w->bold == 1);
  pui_shaped_free(s);
}

/* password masking: return a malloc'd bullet string for `text` */
static char *mask_text(const char *text, int *out_len) {
  int n = 0;
  for (int i = 0; text && text[i];) {
    int adv = pui_utf8_len((unsigned char)text[i]);
    i += adv;
    n++;
  }
  char *out = (char *)malloc((size_t)n * 3 + 1);
  if (!out) { *out_len = 0; return NULL; }
  int p = 0;
  for (int i = 0; i < n; i++) {
    out[p++] = (char)0xE2; out[p++] = (char)0x97; out[p++] = (char)0x8F; /* ● U+25CF */
  }
  out[p] = 0;
  *out_len = p;
  return out;
}

static void draw_input(PuiApp *a, PuiWidget *w) {
  PuiInputSt *st = (PuiInputSt *)w->st;
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  pui_rounded_rect(a, r, pui_widget_radius(w), pui_widget_bg(w));
  int focused = a->focus == w->id;
  pui_stroke_rect(a, r, pui_widget_radius(w), focused ? 1.5 : 1,
                  pui_widget_border(w));

  double fs = pui_font_size(w);
  int size_px = (int)(fs * a->dpi + 0.5);
  double pl = pui_pad_l(w) + 6, pt = pui_pad_t(w);
  double cw = w->w - pl - pui_pad_r(w) - 6;

  const char *shown = w->text ? w->text : "";
  int slen = (int)strlen(shown);
  char *masked = NULL;
  if (st && st->password && slen > 0) {
    masked = mask_text(shown, &slen);
    if (masked) shown = masked;
  }

  int is_empty = slen == 0;
  if (is_empty && w->placeholder) {
    PuiShaped *ps = pui_shape(a, w->placeholder, (int)strlen(w->placeholder),
                              size_px, 0);
    double ax0 = start_anchor(a, w, w->ax + pl, cw, ps->width / a->dpi);
    pui_draw_shaped(a, ps, ax0, w->ay + pt, cw, 0, t->text_dim, NULL, 0);
    pui_shaped_free(ps);
    free(masked);
    return;
  }

  PuiShaped *s = pui_shape(a, shown, slen, size_px, 0);
  double line_w = s->width / a->dpi;
  double x_start = start_anchor(a, w, w->ax + pl, cw, line_w);

  SDL_Rect content = {(int)(w->ax + pl - 4), (int)(w->ay + 1),
                      (int)(cw + 8), (int)(w->h - 2)};
  SDL_Rect oldc;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &oldc);
  SDL_RenderSetClipRect(a->ren, &content);

  /* selection */
  if (st && st->caret != st->anchor && s->nl > 0 && s->lines[0].n >= 0) {
    int lo = st->caret < st->anchor ? st->caret : st->anchor;
    int hi = st->caret < st->anchor ? st->anchor : st->caret;
    /* measure prefix widths in pixels */
    PuiShaped *pa = pui_shape(a, shown, lo, size_px, 0);
    PuiShaped *pb = pui_shape(a, shown, hi, size_px, 0);
    double wa = pa->width / a->dpi, wb = pb->width / a->dpi;
    double xa, xb;
    if (a->rtl) {
      xa = x_start + line_w - wa;
      xb = x_start + line_w - wb;
    } else {
      xa = x_start + wa;
      xb = x_start + wb;
    }
    double sx = xa < xb ? xa : xb;
    double sw = xb > xa ? xb - xa : xa - xb;
    SDL_Rect sel = {(int)sx, (int)(w->ay + 3), (int)sw, (int)(w->h - 6)};
    pui_fill_rect(a, sel, t->selection);
    pui_shaped_free(pa);
    pui_shaped_free(pb);
  }

  double ty = w->ay + (w->h - s->line_h / a->dpi) / 2;
  pui_draw_shaped(a, s, x_start, ty, line_w, 0, pui_widget_fg(w), NULL,
                  w->bold == 1);

  /* caret */
  if (focused && st && (((pui_now() - st->blink) / 530) % 2 == 0)) {
    double cx;
    if (s->nl > 0) {
      PuiShaped *pp = pui_shape(a, shown, st->caret, size_px, 0);
      double wc = pp->width / a->dpi;
      cx = a->rtl ? x_start + line_w - wc : x_start + wc;
      pui_shaped_free(pp);
    } else cx = x_start;
    pui_line(a, cx, w->ay + 4, cx, w->ay + w->h - 4, 1, t->text);
  }

  SDL_RenderSetClipRect(a->ren, had ? &oldc : NULL);
  pui_shaped_free(s);
  free(masked);
}

static void draw_checkbox(PuiApp *a, PuiWidget *w, int radio) {
  double fs = pui_font_size(w);
  double box = fs * 1.05;
  if (box < 16) box = 16;
  double cx = w->ax + pui_pad_l(w);
  double cy = w->ay + (w->h - box) / 2;
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)cx, (int)cy, (int)box, (int)box};
  if (radio) {
    PuiColor fill = w->checked ? t->accent : t->input_bg;
    pui_circle(a, cx + box / 2, cy + box / 2, box / 2 - 1, fill, t->border, 1);
    if (w->checked)
      pui_circle(a, cx + box / 2, cy + box / 2, box / 4, t->accent_fg,
                 (PuiColor){0, 0, 0, 0}, 0);
  } else {
    if (w->checked) {
      pui_rounded_rect(a, r, 4, t->accent);
      draw_check(a, cx, cy, box, t->accent_fg);
    } else {
      pui_rounded_rect(a, r, 4, t->input_bg);
      pui_stroke_rect(a, r, 4, 1, t->border);
    }
  }
  if (w->app->focus == w->id)
    pui_stroke_rect(a, radio ? (SDL_Rect){(int)cx - 2, (int)cy - 2, (int)box + 4, (int)box + 4} : r,
                    radio ? box / 2 + 2 : 4, 1.5, t->accent);
  if (!w->text) return;
  int size_px = (int)(fs * a->dpi + 0.5);
  PuiShaped *s = pui_shape(a, w->text, (int)strlen(w->text), size_px, 0);
  double tx = cx + box + 8;
  double ty = w->ay + (w->h - s->line_h / a->dpi) / 2;
  pui_draw_shaped(a, s, tx, ty, s->width / a->dpi, 0, pui_widget_fg(w), NULL,
                  w->bold == 1);
  pui_shaped_free(s);
}

static void draw_slider(PuiApp *a, PuiWidget *w) {
  PuiTheme *t = &a->theme;
  double pl = pui_pad_l(w), pr = pui_pad_r(w);
  double track_w = w->w - pl - pr;
  double cy = w->ay + w->h / 2;
  double minv = w->min < 0 ? 0 : w->min;
  double maxv = w->max < 0 ? 100 : w->max;
  double frac = maxv > minv ? (w->value - minv) / (maxv - minv) : 0;
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  if (a->rtl) frac = 1 - frac;

  SDL_Rect tr = {(int)(w->ax + pl), (int)(cy - 3), (int)track_w, 6};
  pui_rounded_rect(a, tr, 3, t->panel_alt);
  SDL_Rect fr = {tr.x, tr.y, (int)(track_w * frac), 6};
  pui_rounded_rect(a, fr, 3, w->enabled ? t->accent : t->border);

  double kx = w->ax + pl + track_w * frac;
  if (w->app->focus == w->id)
    pui_circle(a, kx, cy, 9, (PuiColor){t->accent.r, t->accent.g, t->accent.b, 0.30f},
               (PuiColor){0, 0, 0, 0}, 0);
  pui_circle(a, kx, cy, 7, w->enabled ? t->accent : t->border, t->panel, 2);
}

static void draw_progress(PuiApp *a, PuiWidget *w) {
  PuiTheme *t = &a->theme;
  double pl = pui_pad_l(w), pr = pui_pad_r(w);
  double track_w = w->w - pl - pr;
  double minv = w->min < 0 ? 0 : w->min;
  double maxv = w->max < 0 ? 100 : w->max;
  double frac = maxv > minv ? (w->value - minv) / (maxv - minv) : 0;
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  SDL_Rect tr = {(int)(w->ax + pl), (int)(w->ay + pui_pad_t(w)), (int)track_w, 8};
  pui_rounded_rect(a, tr, 4, t->panel_alt);
  SDL_Rect fr = {tr.x, tr.y, (int)(track_w * frac), 8};
  pui_rounded_rect(a, fr, 4, t->accent);
}

/* rows of list/table/tree share this geometry */
static double row_h_of(PuiWidget *w) {
  double fs = pui_font_size(w);
  return fs * 1.55 + 8;
}

static void draw_row_text(PuiApp *a, PuiWidget *w, const char *text, double x,
                          double y, double cw, PuiColor fg) {
  int size_px = (int)(pui_font_size(w) * a->dpi + 0.5);
  PuiShaped *s = pui_shape(a, text ? text : "", text ? (int)strlen(text) : 0,
                           size_px, (int)(cw * a->dpi));
  pui_draw_shaped(a, s, x, y + (row_h_of(w) - s->line_h / a->dpi) / 2, cw, 0,
                  fg, NULL, 0);
  pui_shaped_free(s);
}

static void draw_list(PuiApp *a, PuiWidget *w) {
  PuiTableSt *st = (PuiTableSt *)w->st;
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  pui_fill_rect(a, r, pui_widget_bg(w));
  pui_stroke_rect(a, r, pui_widget_radius(w), 1, pui_widget_border(w));

  double rh = row_h_of(w);
  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double cw = w->w - pl * 2;
  SDL_Rect oldc;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &oldc);
  SDL_Rect clip = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
  SDL_RenderSetClipRect(a->ren, &clip);

  for (int i = 0; i < st->nrows; i++) {
    double ry = w->ay + pt + i * rh - w->scroll_y;
    if (ry + rh < w->ay || ry > w->ay + w->h) continue;
    SDL_Rect rr = {(int)(w->ax + pl), (int)ry, (int)cw, (int)rh};
    if (st->sel_row == i) pui_fill_rect(a, rr, t->selection);
    else if (w->hover_row == i)
      pui_fill_rect(a, rr, t->hover);
    draw_row_text(a, w, st->rows[i][0], w->ax + pl + 10, ry, cw - 20,
                  pui_widget_fg(w));
  }
  SDL_RenderSetClipRect(a->ren, had ? &oldc : NULL);
  draw_scrollbar(a, w);
}

static void draw_table(PuiApp *a, PuiWidget *w) {
  PuiTableSt *st = (PuiTableSt *)w->st;
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  pui_fill_rect(a, r, pui_widget_bg(w));
  pui_stroke_rect(a, r, pui_widget_radius(w), 1, pui_widget_border(w));

  int size_px = (int)(pui_font_size(w) * a->dpi + 0.5);
  double rh = row_h_of(w);
  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double cw = w->w - pl * 2;

  /* column widths from content */
  double raw[64];
  int nc = st->ncols < 64 ? st->ncols : 64;
  double sum = 0;
  for (int c = 0; c < nc; c++) {
    double mx = pui_text_width(a, st->cols[c], (int)strlen(st->cols[c]), size_px) / a->dpi + 24;
    for (int rr = 0; rr < st->nrows; rr++) {
      const char *cell = st->rows[rr][c] ? st->rows[rr][c] : "";
      double tw = pui_text_width(a, cell, (int)strlen(cell), size_px) / a->dpi + 24;
      if (tw > mx) mx = tw;
    }
    if (mx < 60) mx = 60;
    raw[c] = mx;
    sum += mx;
  }
  double scale = sum > 0 && sum < cw ? 1.0 : (sum > 0 ? cw / sum : 1.0);
  if (sum <= 0) scale = 1.0;
  double colx = 0;

  SDL_Rect oldc;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &oldc);
  SDL_Rect clip = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
  SDL_RenderSetClipRect(a->ren, &clip);

  /* header */
  if (st->ncols > 0) {
    SDL_Rect hr = {(int)(w->ax + pl), (int)(w->ay + pt), (int)cw, (int)rh};
    pui_fill_rect(a, hr, t->panel_alt);
    colx = 0;
    for (int c = 0; c < nc; c++) {
      double cwid = raw[c] * scale;
      PuiShaped *s = pui_shape(a, st->cols[c], (int)strlen(st->cols[c]), size_px, 0);
      pui_draw_shaped(a, s, w->ax + pl + colx + 10, hr.y + (rh - s->line_h / a->dpi) / 2,
                      cwid - 16, 0, t->text, NULL, 1);
      pui_shaped_free(s);
      colx += cwid;
    }
  }

  for (int i = 0; i < st->nrows; i++) {
    double ry = w->ay + pt + (st->ncols > 0 ? rh : 0) + i * rh - w->scroll_y;
    if (ry + rh < w->ay || ry > w->ay + w->h) continue;
    SDL_Rect rr = {(int)(w->ax + pl), (int)ry, (int)cw, (int)rh};
    if (st->sel_row == i) pui_fill_rect(a, rr, t->selection);
    else if (i % 2 == 1) pui_fill_rect(a, rr, (PuiColor){t->text.r, t->text.g, t->text.b, 0.03f});
    colx = 0;
    for (int c = 0; c < nc; c++) {
      double cwid = raw[c] * scale;
      const char *cell = st->rows[i][c] ? st->rows[i][c] : "";
      PuiShaped *s = pui_shape(a, cell, (int)strlen(cell),
                               size_px, (int)((cwid - 16) * a->dpi));
      pui_draw_shaped(a, s, w->ax + pl + colx + 10,
                      ry + (rh - s->line_h / a->dpi) / 2, cwid - 16, 0,
                      pui_widget_fg(w), NULL, 0);
      pui_shaped_free(s);
      colx += cwid;
    }
  }
  /* column separators */
  colx = 0;
  for (int c = 0; c + 1 < nc; c++) {
    colx += raw[c] * scale;
    pui_line(a, w->ax + pl + colx, w->ay + pt, w->ax + pl + colx,
             w->ay + w->h - pui_pad_b(w), 1,
             (PuiColor){t->border.r, t->border.g, t->border.b, 0.7f});
  }
  SDL_RenderSetClipRect(a->ren, had ? &oldc : NULL);
  draw_scrollbar(a, w);
}

static void draw_tree(PuiApp *a, PuiWidget *w) {
  PuiTreeSt *st = (PuiTreeSt *)w->st;
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  pui_fill_rect(a, r, pui_widget_bg(w));
  pui_stroke_rect(a, r, pui_widget_radius(w), 1, pui_widget_border(w));

  double rh = row_h_of(w) - 2;
  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double cw = w->w - pl * 2;
  int size_px = (int)(pui_font_size(w) * a->dpi + 0.5);
  double fs = pui_font_size(w);

  SDL_Rect oldc;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &oldc);
  SDL_Rect clip = {r.x + 1, r.y + 1, r.w - 2, r.h - 2};
  SDL_RenderSetClipRect(a->ren, &clip);

  for (int i = 0; i < st->nvis; i++) {
    int it = st->vis[i];
    double ry = w->ay + pt + i * rh - w->scroll_y;
    if (ry + rh < w->ay || ry > w->ay + w->h) continue;
    SDL_Rect rr = {(int)(w->ax + pl), (int)ry, (int)cw, (int)rh};
    if (st->sel == st->id[it]) pui_fill_rect(a, rr, t->selection);
    else if (w->hover_row == i)
      pui_fill_rect(a, rr, t->hover);

    double indent = 8 + st->depth[it] * (fs * 0.85 + 6);
    double ix = w->ax + pl + indent;
    /* expander triangle */
    if (st->has_kids[it]) {
      double cx = ix, cy = ry + rh / 2;
      if (st->expanded[it]) {
        geo_tri(a, (float)(cx - 3), (float)(cy - 4), (float)(cx + 4), (float)(cy - 4),
                (float)(cx - 3), (float)(cy + 4), pui_widget_fg(w));
      } else {
        geo_tri(a, (float)(cx - 2), (float)(cy - 4), (float)(cx - 2), (float)(cy + 4),
                (float)(cx + 5), (float)(cy), pui_widget_fg(w));
      }
      ix += fs * 0.85 + 6;
    }
    PuiShaped *s = pui_shape(a, st->text[it], (int)strlen(st->text[it]), size_px, 0);
    pui_draw_shaped(a, s, ix + 4, ry + (rh - s->line_h / a->dpi) / 2,
                    cw - indent - 16, 0, pui_widget_fg(w), NULL, 0);
    pui_shaped_free(s);
  }
  SDL_RenderSetClipRect(a->ren, had ? &oldc : NULL);
  draw_scrollbar(a, w);
}

static void draw_tabs(PuiApp *a, PuiWidget *w) {
  PuiTabsSt *st = (PuiTabsSt *)w->st;
  PuiTheme *t = &a->theme;
  double fs = pui_font_size(w);
  double header = fs * 1.5 + 12;
  int size_px = (int)(fs * a->dpi + 0.5);
  double x = w->ax + pui_pad_l(w);
  int idx = 0;
  PuiWidget *sel_page = NULL;
  for (PuiWidget *c = w->first_child; c; c = c->next, idx++) {
    if (!c->visible) continue;
    const char *title = c->text ? c->text : c->kind;
    double tw = pui_text_width(a, title, (int)strlen(title), size_px) / a->dpi + 28;
    int selected = idx == st->sel;
    if (selected) {
      SDL_Rect tr = {(int)x, (int)w->ay, (int)tw, (int)header};
      pui_fill_rect(a, tr, t->panel);
      pui_line(a, x + 6, w->ay + header - 2, x + tw - 6, w->ay + header - 2, 2,
               t->accent);
      sel_page = c;
    } else if (c->hovered) {
      SDL_Rect tr = {(int)x, (int)w->ay, (int)tw, (int)header};
      pui_fill_rect(a, tr, t->hover);
    }
    PuiShaped *s = pui_shape(a, title, (int)strlen(title), size_px, 0);
    pui_draw_shaped(a, s, x + 14, w->ay + (header - s->line_h / a->dpi) / 2,
                    tw - 28, 0, selected ? t->text : t->text_dim, NULL,
                    selected && w->bold != 0);
    pui_shaped_free(s);
    x += tw;
  }
  /* content area border */
  SDL_Rect cr = {(int)w->ax, (int)(w->ay + header), (int)w->w,
                 (int)(w->h - header)};
  pui_stroke_rect(a, cr, 0, 1, t->border);
  if (sel_page) pui_draw_widget(a, sel_page);
}

static void draw_menubar(PuiApp *a, PuiWidget *w) {
  PuiTheme *t = &a->theme;
  SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  pui_fill_rect(a, r, pui_widget_bg(w));
  int size_px = (int)(pui_font_size(w) * a->dpi + 0.5);
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (!c->visible) continue;
    int open = a->nopen > 0 && a->open_chain[0] == c->id;
    if (open || c->hovered) {
      SDL_Rect tr = {(int)c->ax, (int)c->ay, (int)c->w, (int)c->h};
      pui_fill_rect(a, tr, open ? t->selection : t->hover);
    }
    const char *title = c->text ? c->text : "";
    PuiShaped *s = pui_shape(a, title, (int)strlen(title), size_px, 0);
    double tx = c->ax + (c->w - s->width / a->dpi) / 2;
    pui_draw_shaped(a, s, tx, c->ay + (c->h - s->line_h / a->dpi) / 2,
                    s->width / a->dpi, 0, pui_widget_fg(c), NULL, 0);
    pui_shaped_free(s);
  }
}

/* popup panel for an open menu (overlay pass) */
void pui_draw_menu_popup(PuiApp *a, PuiWidget *menu) {
  PuiTheme *t = &a->theme;
  double pad = 6;
  double rowh = pui_menu_rowh(a);
  SDL_Rect panel = {(int)menu->px, (int)menu->py, (int)menu->pw,
                    (int)menu->ph};
  /* shadow */
  SDL_Rect sh = {panel.x + 3, panel.y + 4, panel.w, panel.h};
  pui_rounded_rect(a, sh, 6, t->shadow);
  pui_rounded_rect(a, panel, 6, t->panel);
  pui_stroke_rect(a, panel, 6, 1, t->border);

  int size_px = (int)(pui_font_size(menu) * a->dpi + 0.5);
  int idx = 0;
  for (PuiWidget *c = menu->first_child; c; c = c->next, idx++) {
    double iy = menu->py + pad + idx * rowh;
    PuiMenuSt *st = (PuiMenuSt *)c->st;
    if (st && st->sep) {
      pui_line(a, menu->px + 6, iy + rowh / 2, menu->px + menu->pw - 6,
               iy + rowh / 2, 1, t->border);
      continue;
    }
    if (c->hovered && c->enabled) {
      SDL_Rect ir = {(int)menu->px + 4, (int)iy, (int)menu->pw - 8, (int)rowh};
      pui_rounded_rect(a, ir, 4, t->selection);
    }
    double tx = menu->px + 12;
    if (c->checked) {
      draw_check(a, menu->px + 8, iy + rowh / 2 - 6, 12, t->accent);
      tx = menu->px + 24;
    }
    PuiColor fg = c->enabled ? pui_widget_fg(c) : t->text_dim;
    if (c->placeholder) {
      /* accel label right-aligned */
      PuiShaped *as = pui_shape(a, c->placeholder, (int)strlen(c->placeholder),
                                (int)(size_px * 0.9), 0);
      double aw = as->width / a->dpi;
      pui_draw_shaped(a, as, menu->px + menu->pw - aw - 12,
                      iy + (rowh - as->line_h / a->dpi) / 2, aw, 0, t->text_dim,
                      NULL, 0);
      pui_shaped_free(as);
    }
    if (c->first_child) {
      /* submenu arrow */
      double ax = menu->px + menu->pw - 14, ay = iy + rowh / 2;
      geo_tri(a, (float)ax, (float)(ay - 4), (float)ax, (float)(ay + 4),
              (float)(ax + 5), (float)ay, fg);
    }
    if (c->text) {
      PuiShaped *s = pui_shape(a, c->text, (int)strlen(c->text), size_px, 0);
      double avail = menu->pw - (tx - menu->px) - 40;
      pui_draw_shaped(a, s, tx, iy + (rowh - s->line_h / a->dpi) / 2, avail, 0,
                      fg, NULL, 0);
      pui_shaped_free(s);
    }
  }
}

/* ================= focus ring + dispatch ================= */

static void draw_focus_ring(PuiApp *a, PuiWidget *w) {
  if (a->focus != w->id) return;
  if (strcmp(w->kind, "list") == 0 || strcmp(w->kind, "table") == 0 ||
      strcmp(w->kind, "tree") == 0 || strcmp(w->kind, "input") == 0 ||
      strcmp(w->kind, "dropdown") == 0 || strcmp(w->kind, "tabs") == 0)
    return; /* these draw their own accent border */
  SDL_Rect r = {(int)w->ax - 1, (int)w->ay - 1, (int)w->w + 2, (int)w->h + 2};
  pui_stroke_rect(a, r, pui_widget_radius(w) + 1, 1.5, a->theme.accent);
}

void pui_draw_widget(PuiApp *a, PuiWidget *w) {
  if (!w->visible) return;

  SDL_Rect oldc;
  int had = SDL_RenderIsClipEnabled(a->ren);
  SDL_RenderGetClipRect(a->ren, &oldc);
  if (w->clip) {
    SDL_Rect base = oldc;
    if (!had) { base.x = 0; base.y = 0; base.w = a->win_w; base.h = a->win_h; }
    SDL_Rect mine = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
    SDL_Rect out;
    int ix = base.x > mine.x ? base.x : mine.x;
    int iy = base.y > mine.y ? base.y : mine.y;
    int ir = (base.x + base.w) < (mine.x + mine.w) ? (base.x + base.w) : (mine.x + mine.w);
    int ib = (base.y + base.h) < (mine.y + mine.h) ? (base.y + base.h) : (mine.y + mine.h);
    out.x = ix; out.y = iy;
    out.w = ir > ix ? ir - ix : 0;
    out.h = ib > iy ? ib - iy : 0;
    SDL_RenderSetClipRect(a->ren, &out);
  }

  const char *k = w->kind;
  int is_popup_item = 0;
  (void)is_popup_item;

  if (strcmp(k, "label") == 0) draw_label(a, w);
  else if (strcmp(k, "button") == 0) draw_button(a, w);
  else if (strcmp(k, "input") == 0) draw_input(a, w);
  else if (strcmp(k, "checkbox") == 0) draw_checkbox(a, w, 0);
  else if (strcmp(k, "radio") == 0) draw_checkbox(a, w, 1);
  else if (strcmp(k, "slider") == 0) draw_slider(a, w);
  else if (strcmp(k, "progress") == 0) draw_progress(a, w);
  else if (strcmp(k, "separator") == 0) {
    SDL_Rect r = {(int)w->ax, (int)(w->ay + w->h / 2), (int)w->w, 1};
    if (a->rtl || w->h > w->w) {
      r.x = (int)(w->ax + w->w / 2); r.y = (int)w->ay; r.w = 1; r.h = (int)w->h;
    }
    pui_fill_rect(a, r, a->theme.border);
  }
  else if (strcmp(k, "image") == 0) {
    PuiImageSt *st = (PuiImageSt *)w->st;
    if (st && st->tex) {
      SDL_Rect dst = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
      SDL_RenderCopy(a->ren, st->tex, NULL, &dst);
    }
  }
  else if (strcmp(k, "canvas") == 0) {
    SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
    if (w->bg.a >= 0) pui_rounded_rect(a, r, pui_widget_radius(w), w->bg);
    pui_draw_canvas(a, w);
  }
  else if (strcmp(k, "list") == 0) draw_list(a, w);
  else if (strcmp(k, "table") == 0) draw_table(a, w);
  else if (strcmp(k, "tree") == 0) draw_tree(a, w);
  else if (strcmp(k, "dropdown") == 0) {
    SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
    pui_rounded_rect(a, r, pui_widget_radius(w), pui_widget_bg(w));
    pui_stroke_rect(a, r, pui_widget_radius(w),
                    a->focus == w->id ? 1.5 : 1, pui_widget_border(w));
    double fs = pui_font_size(w);
    int size_px = (int)(fs * a->dpi + 0.5);
    const char *shown = w->text ? w->text : "";
    PuiShaped *s = pui_shape(a, shown, (int)strlen(shown), size_px, 0);
    double lw = s->width / a->dpi;
    double x_start = start_anchor(a, w, w->ax + pui_pad_l(w) + 6,
                                  w->w - pui_pad_l(w) - pui_pad_r(w) - 26, lw);
    pui_draw_shaped(a, s, x_start, w->ay + (w->h - s->line_h / a->dpi) / 2, lw,
                    0, pui_widget_fg(w), NULL, 0);
    pui_shaped_free(s);
    /* arrow */
    double ax = w->ax + w->w - 16, ay = w->ay + w->h / 2;
    PuiColor fg = pui_widget_fg(w);
    geo_tri(a, (float)(ax - 4), (float)(ay - 2), (float)(ax + 4), (float)(ay - 2),
            (float)ax, (float)(ay + 5), fg);
  }
  else if (strcmp(k, "tabs") == 0) draw_tabs(a, w);
  else if (strcmp(k, "menubar") == 0) draw_menubar(a, w);
  else if (strcmp(k, "menu") == 0 || strcmp(k, "menuitem") == 0) {
    /* title cells draw with the menubar; popups draw in the overlay pass */
  }
  else if (strcmp(k, "root") == 0 || strcmp(k, "box") == 0 ||
           strcmp(k, "vbox") == 0 || strcmp(k, "hbox") == 0 ||
           strcmp(k, "scroll") == 0 || strcmp(k, "spacer") == 0) {
    SDL_Rect r = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
    if (w->bg.a > 0) pui_rounded_rect(a, r, pui_widget_radius(w), w->bg);
    if (strcmp(k, "scroll") == 0) draw_scrollbar(a, w);
  }

  draw_focus_ring(a, w);

  /* children (flow) */
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (!c->visible || c->overlay) continue;
    if (strcmp(w->kind, "tabs") == 0) {
      /* only the selected page was drawn above */
      continue;
    }
    if (strcmp(w->kind, "menu") == 0) continue;     /* popup drawn later */
    if (strcmp(w->kind, "menubar") == 0) continue;  /* titles drawn above */
    pui_draw_widget(a, c);
  }

  if (w->clip || had) {
    if (had) SDL_RenderSetClipRect(a->ren, &oldc);
    else SDL_RenderSetClipRect(a->ren, NULL);
  }
}

/* ================= frame ================= */

static void collect_overlays(PuiWidget *w, PuiWidget **out, int *n, int max);

void pui_collect_overlays(PuiWidget *w, PuiWidget **out, int *n, int max) {
  collect_overlays(w, out, n, max);
}

static void collect_overlays(PuiWidget *w, PuiWidget **out, int *n, int max) {
  if (w->overlay) {
    if (*n < max) out[(*n)++] = w;
    return; /* subtree drawn with the overlay root */
  }
  for (PuiWidget *c = w->first_child; c; c = c->next)
    collect_overlays(c, out, n, max);
}

void pui_render_frame(PuiApp *a) {
  pui_anim_tick(a);

  SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_BLEND);
  pui_layout(a);

  PuiTheme *t = &a->theme;
  SDL_SetRenderDrawColor(a->ren, (Uint8)(t->bg.r * 255), (Uint8)(t->bg.g * 255),
                         (Uint8)(t->bg.b * 255), 255);
  SDL_RenderClear(a->ren);

  /* window content */
  pui_draw_widget(a, a->root);

  /* overlay pass: dropdown popups, menus, dialogs */
  PuiWidget *overlays[64];
  int no = 0;
  collect_overlays(a->root, overlays, &no, 64);
  for (int i = 0; i < no; i++) pui_draw_widget(a, overlays[i]);
  for (int i = 0; i < a->nopen; i++) {
    PuiWidget *m = pui_widget_of(a->open_chain[i]);
    if (m) pui_draw_menu_popup(a, m);
  }

  SDL_RenderPresent(a->ren);
}

/* ================= screenshot ================= */

int pui_screenshot(PuiApp *a, const char *path) {
  int w = 0, h = 0;
  SDL_GetRendererOutputSize(a->ren, &w, &h);
  if (w <= 0 || h <= 0) { SDL_GetWindowSize(a->win, &w, &h); }
  SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32,
                                                     SDL_PIXELFORMAT_ABGR8888);
  if (!surf) return 0;
  if (SDL_RenderReadPixels(a->ren, NULL, surf->format->format, surf->pixels,
                           surf->pitch) != 0) {
    SDL_FreeSurface(surf);
    return 0;
  }
  int ok = 0;
  size_t n = strlen(path);
  if (n > 4 && (strcmp(path + n - 4, ".png") == 0 ||
                strcmp(path + n - 4, ".PNG") == 0)) {
    ok = stbi_write_png(path, w, h, 4, surf->pixels, surf->pitch) != 0;
  } else {
    ok = SDL_SaveBMP(surf, path) == 0;
  }
  SDL_FreeSurface(surf);
  return ok;
}
