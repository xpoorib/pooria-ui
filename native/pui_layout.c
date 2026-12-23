/* pui_layout.c — measure (desired size) and arrange (final rects).
 *
 * A two-pass box model: pui_measure computes each widget's intrinsic
 * size bottom-up (text shaping gives labels/buttons their width), then
 * pui_arrange distributes the parent's rectangle top-down — flex grow
 * shares leftover space, proportional shrink absorbs deficits with a
 * per-kind floor so interactive rows never collapse, and horizontal
 * boxes mirror under the app's RTL direction.
 */
#include "pui.h"

#include <math.h>
#include <string.h>

/* ---- theme-resolved parameters ---- */

static double pad_at(PuiWidget *w, int i, PuiTheme *t) {
  return w->pad[i] < 0 ? t->padding : w->pad[i];
}

double pui_pad_l(PuiWidget *w) { return pad_at(w, 3, &w->app->theme); }
double pui_pad_t(PuiWidget *w) { return pad_at(w, 0, &w->app->theme); }
double pui_pad_r(PuiWidget *w) { return pad_at(w, 1, &w->app->theme); }
double pui_pad_b(PuiWidget *w) { return pad_at(w, 2, &w->app->theme); }

double pui_gap(PuiWidget *w) {
  return w->gap < 0 ? w->app->theme.gap : w->gap;
}

double pui_font_size(PuiWidget *w) {
  return w->font_size > 0 ? w->font_size : w->app->theme.font_size;
}

static int is_box(PuiWidget *w) {
  return strcmp(w->kind, "root") == 0 || strcmp(w->kind, "box") == 0 ||
         strcmp(w->kind, "vbox") == 0 || strcmp(w->kind, "hbox") == 0 ||
         strcmp(w->kind, "tab") == 0;
}

static int eff_grow(PuiWidget *w) {
  /* text fields fill the main axis of horizontal toolbars */
  if (w->grow) return w->grow;
  if (strcmp(w->kind, "input") == 0 && w->parent && w->parent->axis == 1)
    return 1;
  return 0;
}

static double floor_main(PuiWidget *w, int axis) {
  (void)axis;
  static const char *row_kinds[] = {"button", "input", "checkbox", "radio",
    "dropdown", "menuitem", NULL};
  for (int i = 0; row_kinds[i]; i++)
    if (strcmp(w->kind, row_kinds[i]) == 0) return 22;
  if (strcmp(w->kind, "slider") == 0) return 16;
  if (strcmp(w->kind, "menubar") == 0) return 20;
  if (strcmp(w->kind, "separator") == 0) return 1;
  return 0;
}

static void clamp_min_max(PuiWidget *w, double *dw, double *dh) {
  if (w->mw >= 0 && *dw < w->mw) *dw = w->mw;
  if (w->mh >= 0 && *dh < w->mh) *dh = w->mh;
  if (w->Mw >= 0 && *dw > w->Mw) *dw = w->Mw;
  if (w->Mh >= 0 && *dh > w->Mh) *dh = w->Mh;
}

static int finite_(double v) { return v < PUI_INF * 0.5; }

/* ---- measure ---- */

static double text_w(PuiApp *a, const char *s, int size_px) {
  if (!s || !*s) return 0;
  return pui_text_width(a, s, (int)strlen(s), size_px) / a->dpi;
}

void pui_measure(PuiApp *a, PuiWidget *w, double avail_w, double avail_h) {
  PuiTheme *t = &a->theme;
  double pl = pad_at(w, 3, t), pr = pad_at(w, 1, t);
  double pt = pad_at(w, 0, t), pb = pad_at(w, 2, t);
  double dw = 0, dh = 0;
  double fs = pui_font_size(w);
  int size_px = (int)(fs * a->dpi + 0.5);
  if (size_px < 1) size_px = 1;

  w->content_w = w->content_h = 0;

  if (strcmp(w->kind, "label") == 0) {
    double wrap_w = (w->wrap && finite_(avail_w)) ? (avail_w - pl - pr) : 0;
    PuiShaped *s = pui_shape(a, w->text ? w->text : "", w->text ? (int)strlen(w->text) : 0,
                             size_px, (int)(wrap_w * a->dpi));
    dw = s->width / a->dpi + pl + pr;
    dh = s->height / a->dpi + pt + pb;
    pui_shaped_free(s);
  } else if (strcmp(w->kind, "button") == 0) {
    double tw = text_w(a, w->text, size_px);
    dw = tw + pl + pr + 20;
    dh = fs * 1.5 + pt + pb;
    if (dh < 26) dh = 26;
  } else if (strcmp(w->kind, "input") == 0) {
    double tw = text_w(a, w->text, size_px);
    double ph = w->placeholder ? text_w(a, w->placeholder, size_px) : 0;
    dw = 140 + pl + pr;
    if (tw + 8 > dw - pl - pr) dw = tw + 8 + pl + pr;
    if (ph + 8 > dw - pl - pr && tw == 0) dw = ph + 8 + pl + pr;
    dh = fs * 1.6 + pt + pb;
    if (dh < 28) dh = 28;
  } else if (strcmp(w->kind, "checkbox") == 0 || strcmp(w->kind, "radio") == 0) {
    double box = fs * 1.05;
    if (box < 16) box = 16;
    double tw = text_w(a, w->text, size_px);
    dw = box + 8 + tw + pl + pr;
    dh = fs * 1.5 + pt + pb;
    if (dh < 24) dh = 24;
  } else if (strcmp(w->kind, "slider") == 0) {
    dw = 140 + pl + pr;
    dh = 20 + pt + pb;
  } else if (strcmp(w->kind, "progress") == 0) {
    dw = 140 + pl + pr;
    dh = 8 + pt + pb;
    if (dh < 10) dh = 10;
  } else if (strcmp(w->kind, "separator") == 0) {
    dw = 2; dh = 2;
  } else if (strcmp(w->kind, "spacer") == 0) {
    dw = 0; dh = 0;
  } else if (strcmp(w->kind, "image") == 0) {
    PuiImageSt *st = (PuiImageSt *)w->st;
    dw = st && st->tex ? st->iw : 32;
    dh = st && st->tex ? st->ih : 32;
    if (finite_(avail_w) && dw > avail_w - pl - pr && dw > 0) {
      double scale = (avail_w - pl - pr) / dw;
      dh *= scale;
      dw = avail_w - pl - pr;
    }
  } else if (strcmp(w->kind, "canvas") == 0) {
    dw = w->has_w ? w->w : 100;
    dh = w->has_h ? w->h : 100;
  } else if (strcmp(w->kind, "list") == 0 || strcmp(w->kind, "table") == 0) {
    PuiTableSt *st = (PuiTableSt *)w->st;
    double row_h = fs * 1.55 + 8;
    int rows = st->nrows + (strcmp(w->kind, "table") == 0 && st->ncols > 0 ? 1 : 0);
    dw = 120 + pl + pr;
    dh = rows * row_h + pt + pb;
    if (strcmp(w->kind, "table") == 0 && st->ncols > 0) {
      double cw = pl + pr;
      for (int c = 0; c < st->ncols; c++) {
        double colw = text_w(a, st->cols[c], (int)(fs * a->dpi)) + 24;
        if (colw < 60) colw = 60;
        cw += colw;
      }
      if (cw > dw) dw = cw;
    } else {
      /* widest row as desired width */
      double mx = 0;
      for (int r = 0; r < st->nrows; r++) {
        double tw = text_w(a, st->rows[r][0], size_px) + 24;
        if (tw > mx) mx = tw;
      }
      if (mx + pl + pr > dw) dw = mx + pl + pr;
    }
  } else if (strcmp(w->kind, "tree") == 0) {
    PuiTreeSt *st = (PuiTreeSt *)w->st;
    double row_h = fs * 1.55 + 6;
    dw = 140 + pl + pr;
    dh = st->nvis * row_h + pt + pb;
  } else if (strcmp(w->kind, "dropdown") == 0) {
    double tw = text_w(a, w->text, size_px);
    dw = 140 + pl + pr;
    if (tw + 32 > dw - pl - pr) dw = tw + 32 + pl + pr;
    dh = fs * 1.6 + pt + pb;
    if (dh < 28) dh = 28;
  } else if (strcmp(w->kind, "tabs") == 0) {
    double header = fs * 1.5 + 12;
    dw = 0;
    dh = header + pt + pb;
    int idx = 0;
    for (PuiWidget *c = w->first_child; c; c = c->next, idx++) {
      if (!c->visible) continue;
      if (idx == ((PuiTabsSt *)w->st)->sel) {
        pui_measure(a, c, finite_(avail_w) ? avail_w - pl - pr : PUI_INF, PUI_INF);
        dw = c->des_w;
        dh += c->des_h;
      }
    }
    dw += pl + pr;
  } else if (strcmp(w->kind, "menubar") == 0) {
    double rowh = fs * 1.5 + 10;
    dw = pl + pr;
    dh = rowh + pt + pb;
    for (PuiWidget *c = w->first_child; c; c = c->next) {
      if (!c->visible) continue;
      double tw = text_w(a, c->text, size_px) + 24;
      dw += tw + pui_gap(w);
      pui_measure(a, c, tw, rowh);
    }
  } else if (strcmp(w->kind, "menu") == 0) {
    if (w->parent && strcmp(w->parent->kind, "menubar") == 0) {
      /* menubar title cell */
      dw = text_w(a, w->text, size_px) + 24;
      dh = fs * 1.5 + 10;
    } else {
      /* popup content: laid out when opened, not in flow */
      dw = 0; dh = 0;
    }
  } else if (strcmp(w->kind, "menuitem") == 0) {
    /* popup content: laid out when opened, not in flow */
    dw = 0; dh = 0;
  } else if (strcmp(w->kind, "scroll") == 0) {
    PuiWidget *c = w->first_child;
    double cw = 0, ch = 0;
    if (c && c->visible) {
      pui_measure(a, c, PUI_INF, PUI_INF);
      cw = c->des_w;
      ch = c->des_h;
    }
    w->content_w = cw;
    w->content_h = ch;
    dw = (finite_(avail_w) && cw > avail_w - pl - pr) ? avail_w : cw + pl + pr;
    dh = (finite_(avail_h) && ch > avail_h - pt - pb) ? avail_h : ch + pt + pb;
  } else if (is_box(w)) {
    double gap = pui_gap(w);
    double main_des = 0, cross_des = 0;
    int n = 0;
    double ca = w->axis == 1 ? avail_h : avail_w;  /* cross availability */
    for (PuiWidget *c = w->first_child; c; c = c->next) {
      if (!c->visible || c->absolute) continue;
      double caw = w->axis == 1 ? PUI_INF : (finite_(ca) ? ca - pl - pr : PUI_INF);
      double cah = w->axis == 1 ? (finite_(ca) ? ca - pt - pb : PUI_INF) : PUI_INF;
      pui_measure(a, c, caw, cah);
      main_des += w->axis == 1 ? c->des_w : c->des_h;
      double cc = w->axis == 1 ? c->des_h : c->des_w;
      if (cc > cross_des) cross_des = cc;
      n++;
    }
    if (n > 1) main_des += gap * (n - 1);
    if (w->axis == 1) {
      dw = main_des + pl + pr;
      dh = cross_des + pt + pb;
      if (finite_(avail_h) && dh > avail_h) dh = avail_h;
      if (finite_(avail_w) && dw > avail_w && n > 0) dw = avail_w;
    } else {
      dh = main_des + pt + pb;
      dw = cross_des + pl + pr;
      if (finite_(avail_w) && dw > avail_w) dw = avail_w;
      if (finite_(avail_h) && dh > avail_h && n > 0) dh = avail_h;
    }
  } else {
    /* unknown/leaf: prefer explicit sizes */
    dw = 0; dh = 0;
  }

  if (w->has_w) dw = w->w;
  if (w->has_h) dh = w->h;
  clamp_min_max(w, &dw, &dh);
  w->des_w = dw;
  w->des_h = dh;
}

/* ---- arrange ---- */

static void arrange_child(PuiApp *a, PuiWidget *c, double x, double y,
                          double cw, double ch) {
  pui_arrange(a, c, x, y, cw, ch);
}

static double cross_place(double cross_avail, double cross, PuiWidget *c) {
  if (c->align == 2) return (cross_avail - cross) / 2;
  if (c->align == 3) return cross_avail - cross;
  return 0;
}

static void arrange_box(PuiApp *a, PuiWidget *w, double content_w,
                        double content_h) {
  double gap = pui_gap(w);
  int vertical = w->axis == 0;
  double avail = vertical ? content_h : content_w;
  double cross_avail = vertical ? content_w : content_h;

  /* absolute children: manual rects, no flow space */
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (!c->visible || !c->absolute) continue;
    /* explicit position when given; a sized absolute child with no
       position is centered in its parent (dialog panels); a positioned
       child with no size stretches to the parent's edge */
    double ax = c->has_x ? c->x : (c->has_w ? (content_w - c->w) / 2 : 0);
    double ay = c->has_y ? c->y : (content_h - c->h) / 2;
    if (ax < 0) ax = 0;
    if (ay < 0) ay = 0;
    double aw = c->has_w ? c->w : content_w - ax;
    double ah;
    if (c->has_h) ah = c->h;
    else if (c->has_y) ah = content_h - ay;   /* anchored → stretch */
    else ah = c->h;                            /* centered → natural height */
    if (aw < 0) aw = 0;
    if (ah < 0) ah = 0;
    arrange_child(a, c, ax, ay, aw, ah);
  }

  PuiWidget *kids[512];
  int nk = 0;
  for (PuiWidget *c = w->first_child; c && nk < 512; c = c->next)
    if (c->visible && !c->absolute) kids[nk++] = c;
  if (nk == 0) return;

  double sum_des = 0, sum_grow = 0;
  for (int i = 0; i < nk; i++) {
    sum_des += vertical ? kids[i]->des_h : kids[i]->des_w;
    sum_grow += eff_grow(kids[i]);
  }
  if (nk > 1) sum_des += gap * (nk - 1);

  double sizes[512];
  int fixed_main[512];   /* explicit size on the main axis: never shrinks */
  for (int i = 0; i < nk; i++) {
    sizes[i] = vertical ? kids[i]->des_h : kids[i]->des_w;
    fixed_main[i] = vertical ? kids[i]->has_h : kids[i]->has_w;
  }

  if (sum_des <= avail) {
    double extra = avail - sum_des;
    if (extra > 0 && sum_grow > 0)
      for (int i = 0; i < nk; i++) {
        if (fixed_main[i]) continue;
        int g = eff_grow(kids[i]);
        if (g > 0) sizes[i] += extra * ((double)g / sum_grow);
      }
  } else {
    /* Overflow: fixed-size rows keep their size; flexible grow regions
       (the viewport) absorb the whole shortfall, otherwise spread it by
       shrink weight. Children already at their size floor are skipped
       so their share isn't wasted. */
    double deficit = sum_des - avail;
    int any_grow = 0;
    for (int i = 0; i < nk; i++)
      if (!fixed_main[i] && eff_grow(kids[i]) > 0) any_grow = 1;
    double weight = 0;
    for (int i = 0; i < nk; i++) {
      PuiWidget *c = kids[i];
      if (fixed_main[i]) continue;
      if (sizes[i] <= floor_main(c, vertical)) continue;
      if (any_grow) {
        if (eff_grow(c) > 0) weight += eff_grow(c);
      } else if (c->shrink > 0) {
        weight += c->shrink;
      }
    }
    if (weight > 0)
      for (int i = 0; i < nk; i++) {
        PuiWidget *c = kids[i];
        if (fixed_main[i]) continue;
        double wgt = any_grow ? (eff_grow(c) > 0 ? (double)eff_grow(c) : 0.0)
                              : (c->shrink > 0 ? (double)c->shrink : 0.0);
        if (wgt <= 0) continue;
        double floor_sz = floor_main(c, vertical);
        if (sizes[i] <= floor_sz) continue;
        double take = deficit * (wgt / weight);
        double sz = sizes[i] - take;
        if (sz < floor_sz) sz = floor_sz;
        if (sz < 0) sz = 0;
        sizes[i] = sz;
      }
    /* floors can leave leftover room: hand it to the grow regions */
    double tot2 = 0;
    for (int i = 0; i < nk; i++) tot2 += sizes[i];
    if (nk > 1) tot2 += gap * (nk - 1);
    if (tot2 < avail && sum_grow > 0) {
      double extra = avail - tot2;
      for (int i = 0; i < nk; i++) {
        if (fixed_main[i]) continue;
        int g = eff_grow(kids[i]);
        if (g > 0) sizes[i] += extra * ((double)g / sum_grow);
      }
    }
  }

  for (int i = 0; i < nk; i++) {
    PuiWidget *c = kids[i];
    if (vertical) {
      if (c->mh >= 0 && sizes[i] < c->mh) sizes[i] = c->mh;
      if (c->Mh >= 0 && sizes[i] > c->Mh) sizes[i] = c->Mh;
    } else {
      if (c->mw >= 0 && sizes[i] < c->mw) sizes[i] = c->mw;
      if (c->Mw >= 0 && sizes[i] > c->Mw) sizes[i] = c->Mw;
    }
  }

  double total = 0;
  for (int i = 0; i < nk; i++) total += sizes[i];
  if (nk > 1) total += gap * (nk - 1);

  double cursor = 0;
  double leftover = avail - total;
  if (leftover > 0) {
    if (w->justify == 1) cursor = leftover / 2;
    else if (w->justify == 2) cursor = leftover;
  }
  double between_gap = gap;
  if (w->justify == 3 && nk > 1 && leftover > 0)
    between_gap = gap + leftover / (nk - 1);

  int rtl = a->rtl && !vertical;

  for (int i = 0; i < nk; i++) {
    PuiWidget *c = kids[i];
    double size = sizes[i];
    double cross;
    if (c->align == 0) {                 /* stretch */
      cross = cross_avail;
      if (cross < 0) cross = 0;
      if (vertical && c->has_w && cross > c->w) cross = c->w;
      if (!vertical && c->has_h && cross > c->h) cross = c->h;
    } else {
      double des = vertical ? c->des_w : c->des_h;
      cross = des;
    }
    double place = cross_place(cross_avail, cross, c);
    if (vertical) {
      arrange_child(a, c, place, cursor, cross, size);
    } else {
      double xflow = cursor;
      if (rtl) xflow = avail - cursor - size;
      arrange_child(a, c, xflow, place, size, cross);
    }
    cursor += size + between_gap;
  }
}

static void arrange_scroll(PuiApp *a, PuiWidget *w, double content_w,
                           double content_h) {
  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double vw = content_w, vh = content_h;
  w->content_w = w->content_w; /* kept from measure */
  PuiWidget *c = w->first_child;
  if (!c || !c->visible) return;
  double cw = c->des_w > vw - pl - pui_pad_r(w) ? c->des_w : vw - pl - pui_pad_r(w);
  double ch = c->des_h > vh - pt - pui_pad_b(w) ? c->des_h : vh - pt - pui_pad_b(w);
  /* clamp scroll offsets */
  double maxx = cw - (vw - pl - pui_pad_r(w));
  double maxy = ch - (vh - pt - pui_pad_b(w));
  if (maxx < 0) maxx = 0;
  if (maxy < 0) maxy = 0;
  if (w->scroll_x > maxx) w->scroll_x = maxx;
  if (w->scroll_y > maxy) w->scroll_y = maxy;
  if (w->scroll_x < 0) w->scroll_x = 0;
  if (w->scroll_y < 0) w->scroll_y = 0;
  arrange_child(a, c, -w->scroll_x, -w->scroll_y, cw, ch);
}

static void arrange_tabs(PuiApp *a, PuiWidget *w, double content_w,
                         double content_h) {
  double fs = pui_font_size(w);
  double header = fs * 1.5 + 12;
  PuiTabsSt *st = (PuiTabsSt *)w->st;
  int idx = 0;
  for (PuiWidget *c = w->first_child; c; c = c->next, idx++) {
    if (idx == st->sel && c->visible)
      arrange_child(a, c, 0, header, content_w,
                    content_h - header > 0 ? content_h - header : 0);
  }
}

static void arrange_menubar(PuiApp *a, PuiWidget *w, double content_w,
                            double content_h) {
  arrange_box(a, w, content_w, content_h); /* titles flow like an hbox */
}

void pui_arrange(PuiApp *a, PuiWidget *w, double x, double y, double wdt,
                 double hgt) {
  w->x = x;
  w->y = y;
  w->w = wdt;
  w->h = hgt;
  double ox = w->parent ? w->parent->ax + pui_pad_l(w->parent) : 0;
  double oy = w->parent ? w->parent->ay + pui_pad_t(w->parent) : 0;
  w->ax = ox + x;
  w->ay = oy + y;

  double pl = pui_pad_l(w), pt = pui_pad_t(w);
  double content_w = wdt - pl - pui_pad_r(w);
  double content_h = hgt - pt - pui_pad_b(w);
  if (content_w < 0) content_w = 0;
  if (content_h < 0) content_h = 0;

  if (is_box(w)) arrange_box(a, w, content_w, content_h);
  else if (strcmp(w->kind, "scroll") == 0) arrange_scroll(a, w, wdt, hgt);
  else if (strcmp(w->kind, "tabs") == 0) arrange_tabs(a, w, content_w, content_h);
  else if (strcmp(w->kind, "menubar") == 0) arrange_menubar(a, w, content_w, content_h);
  else if (strcmp(w->kind, "menu") == 0) {
    /* popup items are placed by the menu drawing code; children only
     * need their widget records intact */
  } else if (w->first_child) {
    /* generic containers stack like a vbox */
    arrange_box(a, w, content_w, content_h);
  }
}

void pui_layout(PuiApp *a) {
  pui_measure(a, a->root, a->win_w, a->win_h);
  pui_arrange(a, a->root, 0, 0, a->win_w, a->win_h);
}
