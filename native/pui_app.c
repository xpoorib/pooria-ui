/* pui_app.c — application lifecycle, the event pump and input dispatch.
 *
 * The POORIA program owns the loop; this file owns everything that
 * happens inside ui_pump():
 *
 *   SDL events → pointer/hover/press state → semantic widget events
 *   (click/toggle/select/menu/…) plus raw key/text events for custom
 *   widgets → a C event queue that ui_pump converts into a POORIA
 *   List[Map].
 *
 * Modal dialogs reuse the same pump and drain the queue themselves.
 */
#include "pui.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ================= events ================= */

void pui_ev_free(PuiEv *e) {
  while (e) {
    PuiEv *n = e->next;
    free(e->s1);
    free(e);
    e = n;
  }
}

static PuiEv *ev_new(PuiApp *a, int type, int widget) {
  PuiEv *e = (PuiEv *)calloc(1, sizeof(PuiEv));
  if (!e) return NULL;
  e->type = type;
  e->widget = widget;
  if (a->ev_tail) a->ev_tail->next = e;
  else a->ev_head = e;
  a->ev_tail = e;
  return e;
}

void pui_ev_push(PuiApp *a, int type, int widget) { ev_new(a, type, widget); }

void pui_ev_push_xy(PuiApp *a, int type, int widget, int x, int y) {
  PuiEv *e = ev_new(a, type, widget);
  if (!e) return;
  e->has_xy = 1;
  e->x = x;
  e->y = y;
}

void pui_ev_push_key(PuiApp *a, int type, int widget, const char *key,
                     int mods, int down) {
  PuiEv *e = ev_new(a, type, widget);
  if (!e) return;
  e->s1 = pui_strdup(key);
  e->i1 = mods;
  e->i2 = down;
}

void pui_ev_push_text(PuiApp *a, int widget, const char *text) {
  PuiEv *e = ev_new(a, PUI_EV_TEXT, widget);
  if (!e) return;
  e->s1 = pui_strdup(text);
}

PuiEv *pui_ev_take(PuiApp *a) {
  PuiEv *e = a->ev_head;
  a->ev_head = a->ev_tail = NULL;
  return e;
}

/* ================= app lifecycle ================= */

static int g_sdl_up = 0;

PuiApp *pui_app_create(VM *vm, const char *title, int w, int h) {
  if (!g_sdl_up) {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
      vm_raise_msg(vm, "io", "ui_app: SDL_Init failed: %s", SDL_GetError());
      return NULL;
    }
    g_sdl_up = 1;
    atexit(SDL_Quit);
  }

  PuiApp *a = (PuiApp *)calloc(1, sizeof(PuiApp));
  if (!a) {
    vm_raise_msg(vm, "io", "ui_app: out of memory");
    return NULL;
  }
  a->dpi = 1.0f;
  a->win_w = w;
  a->win_h = h;
  pui_theme_default(&a->theme, 1);

  Uint32 flags = SDL_WINDOW_SHOWN | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE;
  a->win = SDL_CreateWindow(title ? title : "POORIA UI", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, w, h, flags);
  if (!a->win) {
    vm_raise_msg(vm, "io", "ui_app: cannot create window: %s", SDL_GetError());
    free(a);
    return NULL;
  }
  a->ren = SDL_CreateRenderer(a->win, -1,
                              SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!a->ren)
    a->ren = SDL_CreateRenderer(a->win, -1, SDL_RENDERER_ACCELERATED);
  if (!a->ren)
    a->ren = SDL_CreateRenderer(a->win, -1, 0); /* software / dummy driver */
  if (!a->ren) {
    vm_raise_msg(vm, "io", "ui_app: cannot create renderer: %s", SDL_GetError());
    SDL_DestroyWindow(a->win);
    free(a);
    return NULL;
  }
  SDL_RenderSetLogicalSize(a->ren, w, h);
  SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_BLEND);

  /* HiDPI scale: pixels per logical point */
  int ow = 0, oh = 0;
  if (SDL_GetRendererOutputSize(a->ren, &ow, &oh) == 0 && ow > 0 && w > 0)
    a->dpi = (float)ow / (float)w;
  if (a->dpi < 0.5f) a->dpi = 1.0f;

  a->id = pui_register_obj(PUI_OBJ_APP, a);
  a->title = pui_strdup(title ? title : "");
  a->running = 1;
  a->focus = 0;
  a->last_ticks = pui_now();

  a->root = pui_widget_new(a, NULL, "root");
  a->root->pad[0] = a->root->pad[1] = a->root->pad[2] = a->root->pad[3] = 0;
  a->root->gap = 0;
  a->root->clip = 1;

  pui_text_init(a);
  if (!pui_text_ready(a)) {
    vm_raise_msg(vm, "io",
                 "ui_app: no usable font found — install fonts "
                 "(e.g. fonts-dejavu-core) or set POORIA_UI_FONT");
    pui_app_destroy(a);
    return NULL;
  }

  /* headless smoke testing: N pumps then auto-quit */
  const char *smoke = SDL_getenv("POORIA_UI_SMOKE_FRAMES");
  if (smoke && *smoke) {
    int n = atoi(smoke);
    a->smoke_left = n > 0 ? n : 0;
  } else {
    a->smoke_left = -1;
  }

  SDL_StartTextInput();
  return a;
}

void pui_app_destroy(PuiApp *a) {
  if (!a) return;
  pui_menu_close_all(a);
  if (a->root) pui_widget_destroy(a->root); /* releases widget handles */
  pui_ev_free(pui_ev_take(a));
  while (a->anim_head) {
    PuiAnim *n = a->anim_head->next;
    free(a->anim_head->key);
    free(a->anim_head);
    a->anim_head = n;
  }
  pui_text_free(a);
  free(a->title);
  for (int i = 0; i < a->nov; i++) free(a->ov_key[i]);
  if (a->ren) SDL_DestroyRenderer(a->ren);
  if (a->win) SDL_DestroyWindow(a->win);
  pui_release_handle(a->id);
  free(a);
}

/* ================= focus ================= */

static void collect_focusable(PuiWidget *w, PuiWidget **out, int *n, int max) {
  if (!w->visible) return;
  if (w->parent && strcmp(w->parent->kind, "tabs") == 0) {
    PuiTabsSt *st = (PuiTabsSt *)w->parent->st;
    int idx = 0;
    for (PuiWidget *c = w->parent->first_child; c && c != w; c = c->next) idx++;
    if (idx != st->sel) return;
  }
  if (pui_is_focusable(w) && *n < max) out[(*n)++] = w;
  for (PuiWidget *c = w->first_child; c; c = c->next)
    collect_focusable(c, out, n, max);
}

void pui_set_focus(PuiApp *a, int widget) {
  if (a->focus == widget) return;
  int old = a->focus;
  a->focus = widget;
  if (old) {
    PuiEv *e = ev_new(a, PUI_EV_FOCUS, old);
    if (e) e->i1 = 0;
  }
  if (widget) {
    PuiEv *e = ev_new(a, PUI_EV_FOCUS, widget);
    if (e) e->i1 = 1;
  }
}

void pui_focus_next(PuiApp *a, int backwards) {
  PuiWidget *list[512];
  int n = 0;
  PuiWidget *start = a->modal > 0 ? pui_widget_of(a->modal) : a->root;
  if (!start) start = a->root;
  collect_focusable(start, list, &n, 512);
  if (n == 0) { pui_set_focus(a, 0); return; }
  int cur = -1;
  for (int i = 0; i < n; i++)
    if (list[i]->id == a->focus) cur = i;
  int next;
  if (cur < 0) next = backwards ? n - 1 : 0;
  else next = (cur + (backwards ? -1 : 1) + n) % n;
  pui_set_focus(a, list[next]->id);
}

/* ================= hit testing ================= */

static int is_unselected_page(PuiWidget *w) {
  if (!w->parent || strcmp(w->parent->kind, "tabs") != 0) return 0;
  PuiTabsSt *st = (PuiTabsSt *)w->parent->st;
  int idx = 0;
  for (PuiWidget *c = w->parent->first_child; c && c != w; c = c->next) idx++;
  return idx != st->sel;
}

static PuiWidget *hit_within(PuiWidget *w, int x, int y) {
  if (!w->visible || is_unselected_page(w)) return NULL;
  if (x < w->ax || x >= w->ax + w->w || y < w->ay || y >= w->ay + w->h)
    return NULL;
  for (PuiWidget *c = w->last_child; c; c = prev_sibling(w, c)) {
    PuiWidget *hit = hit_within(c, x, y);
    if (hit) return hit;
  }
  return w;
}

PuiWidget *pui_hit(PuiApp *a, int x, int y) {
  /* open menu popups sit above everything */
  if (a->nopen > 0) {
    for (int i = a->nopen - 1; i >= 0; i--) {
      PuiWidget *m = pui_widget_of(a->open_chain[i]);
      if (!m) continue;
      int row = -1;
      PuiWidget *item = pui_menu_item_at(a, m, x, y, &row);
      if (item) return item;
      if (x >= m->px && x < m->px + m->pw && y >= m->py && y < m->py + m->ph)
        return m;
    }
  }
  /* overlay subtrees (dropdown popups, dialogs) */
  PuiWidget *overlays[64];
  int no = 0;
  pui_collect_overlays(a->root, overlays, &no, 64);
  for (int i = no - 1; i >= 0; i--) {
    PuiWidget *hit = hit_within(overlays[i], x, y);
    if (hit) return hit;
  }
  if (a->modal > 0) return NULL; /* outside the modal: no interaction */
  return hit_within(a->root, x, y);
}

/* ================= row hover ================= */

static void update_row_hover(PuiWidget *w, int my) {
  const char *k = w->kind;
  if (strcmp(k, "list") != 0 && strcmp(k, "table") != 0 &&
      strcmp(k, "tree") != 0)
    return;
  double rh = pui_font_size(w) * 1.55 + 8;
  if (strcmp(k, "tree") == 0) rh -= 2;
  double top = w->ay + pui_pad_t(w);
  int start = (strcmp(k, "table") == 0 && ((PuiTableSt *)w->st)->ncols > 0) ? 1 : 0;
  int idx = (int)((my - top + w->scroll_y) / rh) - start;
  int n = 0;
  if (strcmp(k, "tree") == 0) n = ((PuiTreeSt *)w->st)->nvis;
  else n = ((PuiTableSt *)w->st)->nrows;
  w->hover_row = (idx >= 0 && idx < n) ? idx : -1;
}

/* ================= dropdown popups ================= */

static void dropdown_close(PuiWidget *w) {
  if (w->popup) {
    PuiWidget *pop = pui_child_by_id(w, w->popup);
    if (pop) pui_widget_remove(pop);
    w->popup = 0;
  }
}

static void close_foreign_popups(PuiWidget *w, PuiWidget *keep_root) {
  /* close dropdown popups that are neither `keep_root` nor inside it */
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (c->popup) {
      PuiWidget *pop = pui_child_by_id(c, c->popup);
      int keep = 0;
      for (PuiWidget *o = keep_root; o; o = o->parent)
        if (o == c || o == pop) { keep = 1; break; }
      if (!keep) dropdown_close(c);
    }
    close_foreign_popups(c, keep_root);
  }
}

static void dropdown_open(PuiWidget *w) {
  PuiDropSt *st = (PuiDropSt *)w->st;
  if (!st || st->n == 0 || w->popup) return;
  PuiApp *a = w->app;
  close_foreign_popups(a->root, w);
  PuiWidget *pop = pui_widget_new(a, w, "list");
  pop->absolute = 1;
  pop->overlay = 1;
  pop->has_x = 1;
  pop->x = -pui_pad_l(w);
  pop->has_y = 1;
  pop->y = w->h - pui_pad_t(w);
  pop->has_w = 1;
  pop->w = w->w;
  double rh = pui_font_size(w) * 1.55 + 8;
  double ph = st->n * rh + 12;
  double maxh = pui_font_size(w) * 12;
  if (ph > maxh) ph = maxh;
  pop->has_h = 1;
  pop->h = ph;
  pop->shrink = 0;
  PuiTableSt *ps = (PuiTableSt *)pop->st;
  ps->ncols = 1;
  ps->cols = (char **)calloc(1, sizeof(char *));
  ps->cols[0] = pui_strdup("");
  ps->sel_row = st->sel;
  ps->rows = (char ***)calloc((size_t)st->n, sizeof(char **));
  ps->rowcap = st->n;
  for (int i = 0; i < st->n; i++) {
    ps->rows[i] = (char **)calloc(1, sizeof(char *));
    ps->rows[i][0] = pui_strdup(st->items[i]);
  }
  ps->nrows = st->n;
  w->popup = pop->id;
  pui_menu_close_all(a);
}

static void dropdown_select(PuiApp *a, PuiWidget *w, int idx) {
  PuiDropSt *st = (PuiDropSt *)w->st;
  dropdown_close(w);
  if (idx >= 0 && idx < st->n) {
    st->sel = idx;
    free(w->text);
    w->text = pui_strdup(st->items[idx]);
    PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
    if (e) e->i1 = idx;
    pui_ev_push(a, PUI_EV_CHANGE, w->id);
  }
}

/* ================= pointer ================= */

static void hover_set(PuiApp *a, PuiWidget *w) {
  int new_id = w ? w->id : 0;
  if (a->hover != new_id) {
    PuiWidget *oldw = pui_widget_of(a->hover);
    if (oldw) oldw->hovered = 0;
    a->hover = new_id;
    if (w) w->hovered = 1;
  }
  if (w) update_row_hover(w, a->mouse_y);
}

static PuiWidget *scroll_target(PuiWidget *w) {
  while (w) {
    const char *k = w->kind;
    if (strcmp(k, "scroll") == 0 || strcmp(k, "list") == 0 ||
        strcmp(k, "table") == 0 || strcmp(k, "tree") == 0)
      return w;
    w = w->parent;
  }
  return NULL;
}

static void clamp_scroll(PuiWidget *w) {
  double vx = w->w - pui_pad_l(w) - pui_pad_r(w);
  double vy = w->h - pui_pad_t(w) - pui_pad_b(w);
  double maxx = w->content_w - vx;
  double maxy = w->content_h - vy;
  if (maxx < 0) maxx = 0;
  if (maxy < 0) maxy = 0;
  if (w->scroll_x > maxx) w->scroll_x = maxx;
  if (w->scroll_y > maxy) w->scroll_y = maxy;
  if (w->scroll_x < 0) w->scroll_x = 0;
  if (w->scroll_y < 0) w->scroll_y = 0;
}

static int rtl_of(PuiWidget *w) { return w->app->rtl; }

static void slider_set_from_x(PuiWidget *w, double px) {
  double minv = w->min < 0 ? 0 : w->min;
  double maxv = w->max < 0 ? 100 : w->max;
  double pl = pui_pad_l(w);
  double track = w->w - pl - pui_pad_r(w);
  if (track <= 0) return;
  double frac = (px - (w->ax + pl)) / track;
  if (rtl_of(w)) frac = 1 - frac;
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  double v = minv + frac * (maxv - minv);
  if (w->step > 0)
    v = minv + round((v - minv) / w->step) * w->step;
  if (v > maxv) v = maxv;
  if (v < minv) v = minv;
  w->value = v;
}

/* ================= selection ================= */

static void select_row(PuiApp *a, PuiWidget *w, int row) {
  if (strcmp(w->kind, "tree") == 0) {
    PuiTreeSt *st = (PuiTreeSt *)w->st;
    if (row < 0 || row >= st->nvis) return;
    st->sel = st->id[st->vis[row]];
    PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
    if (e) e->i1 = st->sel;
    return;
  }
  PuiTableSt *st = (PuiTableSt *)w->st;
  if (row < 0 || row >= st->nrows) return;
  st->sel_row = row;
  PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
  if (e) e->i1 = row;
}

static int is_dblclick(PuiApp *a, int widget, int x, int y) {
  uint32_t now = pui_now();
  if (a->last_click_w == widget && now - a->last_click_t < 400 &&
      abs(x - a->last_click_x) < 5 && abs(y - a->last_click_y) < 5) {
    a->last_click_t = 0;
    return 1;
  }
  a->last_click_t = now;
  a->last_click_w = widget;
  a->last_click_x = x;
  a->last_click_y = y;
  return 0;
}

static void activate_menuitem(PuiApp *a, PuiWidget *item) {
  if (!item || strcmp(item->kind, "menuitem") != 0) return;
  if (!item->enabled) return;
  PuiMenuSt *st = (PuiMenuSt *)item->st;
  if (st && st->sep) return;
  if (item->first_child) return; /* submenu: opens on hover, no event */
  /* payload: `key` = accelerator text ("" when the item has none) */
  PuiEv *e = ev_new(a, PUI_EV_MENU, item->id);
  if (e) e->s1 = pui_strdup(item->placeholder ? item->placeholder : "");
  pui_menu_close_all(a);
}

static void radio_uncheck_siblings(PuiWidget *w) {
  PuiWidget *p = w->parent;
  if (!p) return;
  for (PuiWidget *c = p->first_child; c; c = c->next)
    if (c != w && strcmp(c->kind, "radio") == 0) c->checked = 0;
}

/* semantic target: a non-interactive child (label inside a button) promotes
 * to the nearest interactive ancestor so clicks land on the control */
static const char *SEMANTIC[] = {
    "button", "checkbox", "radio", "slider", "input", "canvas", "list",
    "table", "tree", "dropdown", "tabs", "menu", "menuitem", NULL};

static PuiWidget *semantic_ancestor(PuiWidget *w) {
  for (PuiWidget *o = w; o; o = o->parent) {
    for (int i = 0; SEMANTIC[i]; i++)
      if (strcmp(o->kind, SEMANTIC[i]) == 0) return o;
  }
  return w;
}

/* ================= press ================= */

static void handle_press(PuiApp *a, int button) {
  if (button != SDL_BUTTON_LEFT) return;
  int x = a->mouse_x, y = a->mouse_y;
  PuiWidget *hit = pui_hit(a, x, y);

  if (!hit) {
    if (a->nopen > 0) pui_menu_close_all(a);
    close_foreign_popups(a->root, NULL);
    pui_set_focus(a, 0);
    a->press = 0;
    return;
  }

  /* menu item? */
  if (strcmp(hit->kind, "menuitem") == 0) {
    activate_menuitem(a, hit);
    a->press = 0;
    return;
  }
  /* menubar title? */
  if (strcmp(hit->kind, "menu") == 0 && hit->parent &&
      strcmp(hit->parent->kind, "menubar") == 0) {
    if (a->nopen > 0 && a->open_chain[0] == hit->id) {
      pui_menu_close_all(a);
    } else {
      pui_menu_close_all(a);
      pui_menu_open(a, hit);
    }
    a->press = 0;
    return;
  }
  /* click elsewhere closes menus */
  if (a->nopen > 0) {
    int in_menu = 0;
    for (int i = 0; i < a->nopen && !in_menu; i++) {
      PuiWidget *m = pui_widget_of(a->open_chain[i]);
      if (m && x >= m->px && x < m->px + m->pw && y >= m->py && y < m->py + m->ph)
        in_menu = 1;
    }
    if (!in_menu) pui_menu_close_all(a);
  }

  PuiWidget *sem = semantic_ancestor(hit);

  /* focus */
  if (pui_is_focusable(sem)) pui_set_focus(a, sem->id);
  else pui_set_focus(a, 0);

  /* a click on a dropdown's popup list selects an item */
  if (hit->parent && strcmp(hit->parent->kind, "dropdown") == 0) {
    dropdown_select(a, hit->parent, hit->hover_row);
    a->press = 0;
    return;
  }

  a->press = sem->id;
  a->press_btn = button;
  const char *k = sem->kind;

  if (strcmp(k, "dropdown") == 0) {
    if (sem->popup) {
      dropdown_close(sem); /* click on the closed header toggles */
    } else {
      dropdown_open(sem);
    }
    a->press = 0;
    return;
  }
  if (strcmp(k, "input") == 0) {
    PuiInputSt *st = (PuiInputSt *)sem->st;
    if (st) {
      double fs = pui_font_size(sem);
      int size_px = (int)(fs * a->dpi + 0.5);
      const char *text = sem->text ? sem->text : "";
      int tlen = (int)strlen(text);
      PuiShaped *s = pui_shape(a, text, tlen, size_px, 0);
      double line_w = s->width / a->dpi;
      double x_start = a->rtl ? sem->ax + sem->w - pui_pad_r(sem) - 6 - line_w
                              : sem->ax + pui_pad_l(sem) + 6;
      int off = pui_hit_text(a, s, x_start, (double)x);
      pui_shaped_free(s);
      st->caret = off;
      st->anchor = off;
      st->blink = pui_now();
    }
    return;
  }
  if (strcmp(k, "slider") == 0) {
    slider_set_from_x(sem, (double)x);
    PuiEv *e = ev_new(a, PUI_EV_INPUT, sem->id);
    if (e) e->d1 = sem->value;
    return;
  }
  if (strcmp(k, "list") == 0 || strcmp(k, "table") == 0 ||
      strcmp(k, "tree") == 0) {
    if (strcmp(k, "table") == 0) {
      PuiTableSt *st = (PuiTableSt *)sem->st;
      if (st->ncols > 0) {
        double rh = pui_font_size(sem) * 1.55 + 8;
        double top = sem->ay + pui_pad_t(sem);
        if (y < top + rh) {
          double pl = pui_pad_l(sem);
          double cw = sem->w - pl * 2;
          double raw[64];
          double sum = 0;
          int nc = st->ncols < 64 ? st->ncols : 64;
          int size_px = (int)(pui_font_size(sem) * a->dpi + 0.5);
          for (int c = 0; c < nc; c++) {
            double mx = pui_text_width(a, st->cols[c],
                                       (int)strlen(st->cols[c]), size_px) / a->dpi + 24;
            for (int rr = 0; rr < st->nrows && rr < 200; rr++) {
              double tw = pui_text_width(a, st->rows[rr][c],
                                         (int)strlen(st->rows[rr][c]), size_px) / a->dpi + 24;
              if (tw > mx) mx = tw;
            }
            if (mx < 60) mx = 60;
            raw[c] = mx;
            sum += mx;
          }
          double scale = (sum > 0 && sum < cw) ? 1.0 : (sum > 0 ? cw / sum : 1.0);
          double rel = x - (sem->ax + pl);
          double colx = 0;
          int col = -1;
          for (int c = 0; c < nc; c++) {
            colx += raw[c] * scale;
            if (rel <= colx) { col = c; break; }
          }
          if (col >= 0) {
            PuiEv *e = ev_new(a, PUI_EV_SORT, sem->id);
            if (e) e->i1 = col;
            a->press = 0;
            return;
          }
        }
      }
    }
    if (sem->hover_row >= 0) {
      select_row(a, sem, sem->hover_row);
      /* window coordinates, as documented for dblclick */
      if (is_dblclick(a, sem->id, x, y)) pui_ev_push_xy(a, PUI_EV_DBLCLICK, sem->id, x, y);
    }
    return;
  }
  if (strcmp(k, "tabs") == 0) {
    double fs = pui_font_size(sem);
    double header = fs * 1.5 + 12;
    if (y < sem->ay + header) {
      int size_px = (int)(fs * a->dpi + 0.5);
      double tx = sem->ax + pui_pad_l(sem);
      int idx = 0;
      for (PuiWidget *c = sem->first_child; c; c = c->next, idx++) {
        if (!c->visible) continue;
        const char *title = c->text ? c->text : c->kind;
        double tw = pui_text_width(a, title, (int)strlen(title), size_px) / a->dpi + 28;
        if (x >= tx && x < tx + tw) {
          ((PuiTabsSt *)sem->st)->sel = idx;
          PuiEv *e = ev_new(a, PUI_EV_SELECT, sem->id);
          if (e) e->i1 = idx;
          break;
        }
        tx += tw;
      }
    }
    return;
  }
  if (strcmp(k, "canvas") == 0) {
    PuiEv *e = ev_new(a, PUI_EV_CLICK, sem->id);
    if (e) {
      e->has_xy = 1;
      e->x = x - (int)sem->ax;
      e->y = y - (int)sem->ay;
    }
    if (is_dblclick(a, sem->id, x, y)) {
      PuiEv *e2 = ev_new(a, PUI_EV_DBLCLICK, sem->id);
      if (e2) {
        e2->has_xy = 1;
        e2->x = x - (int)sem->ax;
        e2->y = y - (int)sem->ay;
      }
    }
    return;
  }
  if (strcmp(k, "button") == 0 || strcmp(k, "checkbox") == 0 ||
      strcmp(k, "radio") == 0) {
    sem->pressed = 1;
    return;
  }
}

static void handle_release(PuiApp *a, int button) {
  if (button != SDL_BUTTON_LEFT) return;
  int x = a->mouse_x, y = a->mouse_y;
  PuiWidget *w = pui_widget_of(a->press);
  a->press = 0;
  if (!w) return;
  w->pressed = 0;
  const char *k = w->kind;

  if (strcmp(k, "slider") == 0) {
    /* settled value, even if the cursor slid off the track */
    pui_ev_push(a, PUI_EV_CHANGE, w->id);
    return;
  }

  PuiWidget *over = pui_hit(a, x, y);
  int inside = 0;
  for (PuiWidget *o = over; o; o = o->parent)
    if (o == w) { inside = 1; break; }
  if (!inside) return;

  if (strcmp(k, "button") == 0) {
    pui_ev_push(a, PUI_EV_CLICK, w->id);
  } else if (strcmp(k, "checkbox") == 0) {
    w->checked = !w->checked;
    PuiEv *e = ev_new(a, PUI_EV_TOGGLE, w->id);
    if (e) e->i1 = w->checked;
  } else if (strcmp(k, "radio") == 0) {
    if (!w->checked) {
      radio_uncheck_siblings(w);
      w->checked = 1;
    }
    PuiEv *e = ev_new(a, PUI_EV_TOGGLE, w->id);
    if (e) e->i1 = w->checked;
  }
}

/* ================= wheel ================= */

static void handle_wheel(PuiApp *a, int dx, int dy) {
  PuiWidget *hover = pui_widget_of(a->hover);
  PuiWidget *target = scroll_target(hover);
  if (target) {
    double step = pui_font_size(target) * 1.55 + 8;
    if (strcmp(target->kind, "scroll") == 0) step = 48;
    if (SDL_GetModState() & KMOD_SHIFT) target->scroll_x -= dy * step;
    else target->scroll_y -= dy * step;
    clamp_scroll(target);
  }
  PuiEv *e = ev_new(a, PUI_EV_WHEEL, target ? target->id : (hover ? hover->id : 0));
  if (e) {
    e->i1 = dx;
    e->i2 = dy;
    if (hover) {
      e->has_xy = 1;
      e->x = a->mouse_x - (int)hover->ax;
      e->y = a->mouse_y - (int)hover->ay;
    }
  }
}

/* ================= keys ================= */

static const char *key_name(SDL_Keycode k) {
  static char buf[2];
  if (k >= SDLK_a && k <= SDLK_z) {
    buf[0] = (char)('a' + (k - SDLK_a));
    buf[1] = 0;
    return buf;
  }
  if (k >= SDLK_0 && k <= SDLK_9) {
    buf[0] = (char)('0' + (k - SDLK_0));
    buf[1] = 0;
    return buf;
  }
  switch (k) {
    case SDLK_RETURN: return "enter";
    case SDLK_ESCAPE: return "escape";
    case SDLK_TAB: return "tab";
    case SDLK_BACKSPACE: return "backspace";
    case SDLK_DELETE: return "delete";
    case SDLK_LEFT: return "left";
    case SDLK_RIGHT: return "right";
    case SDLK_UP: return "up";
    case SDLK_DOWN: return "down";
    case SDLK_HOME: return "home";
    case SDLK_END: return "end";
    case SDLK_PAGEUP: return "pageup";
    case SDLK_PAGEDOWN: return "pagedown";
    case SDLK_SPACE: return "space";
    case SDLK_LSHIFT: case SDLK_RSHIFT: return "shift";
    case SDLK_LCTRL: case SDLK_RCTRL: return "ctrl";
    case SDLK_LALT: case SDLK_RALT: return "alt";
    case SDLK_F1: return "f1"; case SDLK_F2: return "f2";
    case SDLK_F3: return "f3"; case SDLK_F4: return "f4";
    case SDLK_F5: return "f5"; case SDLK_F6: return "f6";
    case SDLK_F7: return "f7"; case SDLK_F8: return "f8";
    case SDLK_F9: return "f9"; case SDLK_F10: return "f10";
    case SDLK_F11: return "f11"; case SDLK_F12: return "f12";
    case SDLK_MINUS: return "minus";
    case SDLK_EQUALS: return "equals";
    case SDLK_LEFTBRACKET: return "lbracket";
    case SDLK_RIGHTBRACKET: return "rbracket";
    case SDLK_SEMICOLON: return "semicolon";
    case SDLK_QUOTE: return "quote";
    case SDLK_COMMA: return "comma";
    case SDLK_PERIOD: return "period";
    case SDLK_SLASH: return "slash";
    case SDLK_BACKSLASH: return "backslash";
    case SDLK_BACKQUOTE: return "grave";
    default: return "unknown";
  }
}

static int mods_of(SDL_Keymod m) {
  int r = 0;
  if (m & KMOD_SHIFT) r |= 1;
  if (m & KMOD_CTRL) r |= 2;
  if (m & KMOD_ALT) r |= 4;
  if (m & KMOD_GUI) r |= 8;
  return r;
}

/* Parse "Ctrl+Shift+O" style accelerators against a key name + mods. */
static int accel_match(const char *accel, const char *key, int mods) {
  if (!accel || !*accel) return 0;
  int want = 0, has_key = 0;
  char wantkey[32];
  wantkey[0] = 0;
  int n = (int)strlen(accel), i = 0;
  while (i < n) {
    char tok[32];
    int ti = 0;
    while (i < n && accel[i] != '+' && ti < 31)
      tok[ti++] = (char)tolower((unsigned char)accel[i++]);
    tok[ti] = 0;
    if (i < n && accel[i] == '+') i++;
    if (strcmp(tok, "ctrl") == 0) want |= 2;
    else if (strcmp(tok, "shift") == 0) want |= 1;
    else if (strcmp(tok, "alt") == 0) want |= 4;
    else if (strcmp(tok, "meta") == 0 || strcmp(tok, "cmd") == 0) want |= 8;
    else {
      strncpy(wantkey, tok, sizeof(wantkey) - 1);
      wantkey[sizeof(wantkey) - 1] = 0;
      has_key = 1;
    }
  }
  if (!has_key || want != mods) return 0;
  return strcmp(wantkey, key) == 0;
}

static int accel_scan(PuiWidget *w, const char *key, int mods, PuiWidget **out) {
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (strcmp(c->kind, "menuitem") == 0 && c->placeholder &&
        accel_match(c->placeholder, key, mods) && c->enabled) {
      *out = c;
      return 1;
    }
    if (accel_scan(c, key, mods, out)) return 1;
  }
  return 0;
}

/* input editing; returns 1 when the key was consumed */
static int input_key(PuiApp *a, PuiWidget *w, const char *key, int mods,
                     int down) {
  PuiInputSt *st = (PuiInputSt *)w->st;
  if (!st || !down) return 0;
  const char *text = w->text ? w->text : "";
  int len = (int)strlen(text);
  int shift = (mods & 1) != 0;
  int ctrl = (mods & 2) != 0;
  int changed = 0;

  if (strcmp(key, "left") == 0) {
    int t = st->caret;
    if (ctrl) {
      while (t > 0 && text[t - 1] == ' ') t--;
      while (t > 0 && text[t - 1] != ' ') t--;
    } else t = pui_utf8_prev(text, st->caret);
    st->caret = t;
    if (!shift) st->anchor = t;
    st->blink = pui_now();
    return 1;
  }
  if (strcmp(key, "right") == 0) {
    int t = st->caret;
    if (ctrl) {
      while (t < len && text[t] == ' ') t++;
      while (t < len && text[t] != ' ') t = pui_utf8_next(text, len, t);
    } else t = pui_utf8_next(text, len, st->caret);
    st->caret = t;
    if (!shift) st->anchor = t;
    st->blink = pui_now();
    return 1;
  }
  if (strcmp(key, "home") == 0) { st->caret = 0; if (!shift) st->anchor = 0; st->blink = pui_now(); return 1; }
  if (strcmp(key, "end") == 0) { st->caret = len; if (!shift) st->anchor = len; st->blink = pui_now(); return 1; }
  if (strcmp(key, "backspace") == 0) {
    if (st->readonly) return 1;
    if (st->caret != st->anchor) {
      int lo = st->caret < st->anchor ? st->caret : st->anchor;
      int hi = st->caret < st->anchor ? st->anchor : st->caret;
      pui_input_delete(w, lo, hi);
      changed = 1;
    } else if (st->caret > 0) {
      int prev = pui_utf8_prev(text, st->caret);
      pui_input_delete(w, prev, st->caret);
      changed = 1;
    }
  } else if (strcmp(key, "delete") == 0) {
    if (st->readonly) return 1;
    if (st->caret != st->anchor) {
      int lo = st->caret < st->anchor ? st->caret : st->anchor;
      int hi = st->caret < st->anchor ? st->anchor : st->caret;
      pui_input_delete(w, lo, hi);
      changed = 1;
    } else if (st->caret < len) {
      int nx = pui_utf8_next(text, len, st->caret);
      pui_input_delete(w, st->caret, nx);
      changed = 1;
    }
  }
  if (strcmp(key, "a") == 0 && ctrl) { st->anchor = 0; st->caret = len; st->blink = pui_now(); return 1; }
  if (strcmp(key, "c") == 0 && ctrl) {
    int lo = st->caret < st->anchor ? st->caret : st->anchor;
    int hi = st->caret < st->anchor ? st->anchor : st->caret;
    if (hi > lo) {
      char *sel = pui_strndup(text + lo, (size_t)(hi - lo));
      SDL_SetClipboardText(sel);
      free(sel);
    }
    return 1;
  }
  if (strcmp(key, "x") == 0 && ctrl) {
    int lo = st->caret < st->anchor ? st->caret : st->anchor;
    int hi = st->caret < st->anchor ? st->anchor : st->caret;
    if (hi > lo && !st->readonly) {
      char *sel = pui_strndup(text + lo, (size_t)(hi - lo));
      SDL_SetClipboardText(sel);
      free(sel);
      pui_input_delete(w, lo, hi);
      changed = 1;
    }
    return 1;
  }
  if (strcmp(key, "v") == 0 && ctrl) {
    if (st->readonly) return 1;
    if (SDL_HasClipboardText()) {
      char *clip = SDL_GetClipboardText();
      if (clip) {
        for (char *p = clip; *p; p++)
          if (*p == '\n' || *p == '\r') *p = ' ';
        pui_input_insert(a, w, clip, (int)strlen(clip)); /* pushes EV_INPUT */
        SDL_free(clip);
      }
    }
    return 1;
  }
  if (changed) {
    pui_ev_push(a, PUI_EV_INPUT, w->id);
    return 1;
  }
  return 0; /* fall through to EV_KEY */
}

/* composite widget keys; returns 1 when consumed */
static int composite_key(PuiApp *a, PuiWidget *w, const char *key, int mods,
                         int down) {
  if (!down || !w) return 0;
  const char *k = w->kind;

  if (strcmp(k, "list") == 0 || strcmp(k, "table") == 0) {
    PuiTableSt *st = (PuiTableSt *)w->st;
    int n = st->nrows;
    int cur = st->sel_row;
    if (strcmp(key, "down") == 0) { select_row(a, w, cur + 1 < n ? cur + 1 : (n ? n - 1 : 0)); return 1; }
    if (strcmp(key, "up") == 0) { select_row(a, w, cur > 0 ? cur - 1 : 0); return 1; }
    if (strcmp(key, "home") == 0) { select_row(a, w, 0); return 1; }
    if (strcmp(key, "end") == 0) { select_row(a, w, n - 1); return 1; }
    if (strcmp(key, "pageup") == 0) { select_row(a, w, cur - 8); return 1; }
    if (strcmp(key, "pagedown") == 0) { select_row(a, w, cur + 8); return 1; }
    if (strcmp(key, "enter") == 0 && cur >= 0) {
      /* keyboard activation has no pointer position: no x/y payload */
      pui_ev_push(a, PUI_EV_DBLCLICK, w->id);
      return 1;
    }
    return 0;
  }
  if (strcmp(k, "tree") == 0) {
    PuiTreeSt *st = (PuiTreeSt *)w->st;
    int cur_row = -1;
    for (int i = 0; i < st->nvis; i++)
      if (st->id[st->vis[i]] == st->sel) cur_row = i;
    if (strcmp(key, "down") == 0 && cur_row + 1 < st->nvis) {
      st->sel = st->id[st->vis[cur_row + 1]];
      PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
      if (e) e->i1 = st->sel;
      return 1;
    }
    if (strcmp(key, "up") == 0 && cur_row > 0) {
      st->sel = st->id[st->vis[cur_row - 1]];
      PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
      if (e) e->i1 = st->sel;
      return 1;
    }
    if (cur_row >= 0) {
      int it = st->vis[cur_row];
      if (strcmp(key, "right") == 0 && st->has_kids[it] && !st->expanded[it]) {
        st->expanded[it] = 1;
        pui_tree_rebuild_vis(w);
        PuiEv *e = ev_new(a, PUI_EV_EXPAND, w->id);
        if (e) { e->i1 = st->id[it]; e->i2 = 1; }
        return 1;
      }
      if (strcmp(key, "left") == 0) {
        if (st->has_kids[it] && st->expanded[it]) {
          st->expanded[it] = 0;
          pui_tree_rebuild_vis(w);
          PuiEv *e = ev_new(a, PUI_EV_EXPAND, w->id);
          if (e) { e->i1 = st->id[it]; e->i2 = 0; }
          return 1;
        }
        if (st->parent[it] > 0) {
          st->sel = st->parent[it];
          PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
          if (e) e->i1 = st->sel;
        }
        return 1;
      }
    }
    return 0;
  }
  if (strcmp(k, "tabs") == 0) {
    PuiTabsSt *st = (PuiTabsSt *)w->st;
    int n = 0;
    for (PuiWidget *c = w->first_child; c; c = c->next) if (c->visible) n++;
    if (n == 0) n = 1;
    if (strcmp(key, "right") == 0) {
      st->sel = (st->sel + 1) % n;
      PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
      if (e) e->i1 = st->sel;
      return 1;
    }
    if (strcmp(key, "left") == 0) {
      st->sel = (st->sel - 1 + n) % n;
      PuiEv *e = ev_new(a, PUI_EV_SELECT, w->id);
      if (e) e->i1 = st->sel;
      return 1;
    }
    return 0;
  }
  if (strcmp(k, "slider") == 0) {
    double minv = w->min < 0 ? 0 : w->min;
    double maxv = w->max < 0 ? 100 : w->max;
    double step = w->step > 0 ? w->step : 1;
    double nv = w->value;
    int fwd = rtl_of(w) ? -1 : 1;
    if (strcmp(key, "left") == 0) nv -= step * fwd;
    else if (strcmp(key, "right") == 0) nv += step * fwd;
    else if (strcmp(key, "down") == 0) nv -= step;
    else if (strcmp(key, "up") == 0) nv += step;
    else if (strcmp(key, "home") == 0) nv = minv;
    else if (strcmp(key, "end") == 0) nv = maxv;
    else return 0;
    if (nv < minv) nv = minv;
    if (nv > maxv) nv = maxv;
    if (nv != w->value) {
      w->value = nv;
      PuiEv *e = ev_new(a, PUI_EV_INPUT, w->id);
      if (e) e->d1 = nv;
    }
    return 1;
  }
  if (strcmp(k, "dropdown") == 0) {
    PuiDropSt *st = (PuiDropSt *)w->st;
    if (!w->popup) {
      if (strcmp(key, "enter") == 0 || strcmp(key, "space") == 0 ||
          (strcmp(key, "down") == 0 && (mods & 4))) {
        dropdown_open(w);
        return 1;
      }
      return 0;
    }
    /* popup open: navigate the list, Enter selects */
    int n = st->n;
    if (n == 0) return 1;
    if (strcmp(key, "down") == 0 || strcmp(key, "up") == 0) {
      int sel = st->sel;
      if (strcmp(key, "down") == 0) sel = sel + 1 < n ? sel + 1 : 0;
      else sel = sel > 0 ? sel - 1 : n - 1;
      st->sel = sel;
      free(w->text);
      w->text = pui_strdup(st->items[sel]);
      PuiWidget *pop = pui_child_by_id(w, w->popup);
      if (pop) ((PuiTableSt *)pop->st)->sel_row = sel;
      return 1;
    }
    if (strcmp(key, "enter") == 0 || strcmp(key, "space") == 0) {
      dropdown_select(a, w, st->sel >= 0 ? st->sel : 0);
      return 1;
    }
    return 0;
  }
  return 0;
}

static void handle_key(PuiApp *a, SDL_KeyboardEvent *ke, int down) {
  const char *key = key_name(ke->keysym.sym);
  int mods = mods_of(ke->keysym.mod);
  int is_modifier = strcmp(key, "shift") == 0 || strcmp(key, "ctrl") == 0 ||
                    strcmp(key, "alt") == 0;

  /* 1. open menus take precedence */
  if (a->nopen > 0 && down) {
    if (strcmp(key, "escape") == 0) {
      pui_menu_close_all(a);
      return;
    }
    PuiWidget *cur_menu = pui_widget_of(a->open_chain[a->nopen - 1]);
    if (cur_menu && (strcmp(key, "down") == 0 || strcmp(key, "up") == 0)) {
      PuiWidget *first = NULL, *last = NULL, *next_hot = NULL;
      int found = 0;
      for (PuiWidget *c = cur_menu->first_child; c; c = c->next) {
        if (strcmp(c->kind, "menuitem") != 0) continue;
        PuiMenuSt *ms = (PuiMenuSt *)c->st;
        if (ms && ms->sep) continue;
        if (!first) first = c;
        last = c;
        if (found && !next_hot) next_hot = c;
        if (c->hovered) found = 1;
      }
      PuiWidget *pick = NULL;
      if (strcmp(key, "down") == 0) pick = found ? next_hot : first;
      else {
        PuiWidget *prev = NULL;
        for (PuiWidget *c = cur_menu->first_child; c; c = c->next) {
          if (strcmp(c->kind, "menuitem") != 0) continue;
          PuiMenuSt *ms = (PuiMenuSt *)c->st;
          if (ms && ms->sep) continue;
          if (c->hovered) break;
          prev = c;
        }
        pick = prev ? prev : last;
      }
      for (PuiWidget *c = cur_menu->first_child; c; c = c->next)
        if (strcmp(c->kind, "menuitem") == 0) c->hovered = 0;
      if (pick) pick->hovered = 1;
      return;
    }
    if ((strcmp(key, "enter") == 0 || strcmp(key, "space") == 0) && cur_menu) {
      for (PuiWidget *c = cur_menu->first_child; c; c = c->next)
        if (c->hovered) { activate_menuitem(a, c); return; }
      return;
    }
    /* other keys fall through to the app */
  }

  /* 2. Escape closes a dropdown popup */
  PuiWidget *focus = pui_widget_of(a->focus);
  if (down && strcmp(key, "escape") == 0) {
    if (focus && focus->popup) {
      dropdown_close(focus);
      return;
    }
    if (a->nopen > 0) {
      pui_menu_close_all(a);
      return;
    }
  }

  /* 3. accelerators fire menu items anywhere except while a modal
     dialog owns the interaction */
  if (down && !is_modifier && a->nopen == 0 && a->modal == 0) {
    PuiWidget *bar = pui_menubar_find(a->root);
    if (bar) {
      PuiWidget *item = NULL;
      if (accel_scan(bar, key, mods, &item)) {
        activate_menuitem(a, item);
        return; /* consumed: no EV_KEY for an accelerator */
      }
    }
  }

  /* 4. Tab cycles focus (toolkit-owned) */
  if (down && strcmp(key, "tab") == 0) {
    pui_focus_next(a, (mods & 1) != 0);
    return;
  }

  /* 5. focused widget consumes its own keys */
  if (focus && focus->enabled) {
    if (strcmp(focus->kind, "input") == 0) {
      if (input_key(a, focus, key, mods, down)) return;
      if (down && strcmp(key, "enter") == 0) {
        pui_ev_push(a, PUI_EV_CHANGE, focus->id);
        return;
      }
    } else {
      if (composite_key(a, focus, key, mods, down)) return;
      if (down && (strcmp(key, "space") == 0 || strcmp(key, "enter") == 0)) {
        const char *k = focus->kind;
        if (strcmp(k, "button") == 0) {
          pui_ev_push(a, PUI_EV_CLICK, focus->id);
          return;
        }
        if (strcmp(k, "checkbox") == 0) {
          focus->checked = !focus->checked;
          PuiEv *e = ev_new(a, PUI_EV_TOGGLE, focus->id);
          if (e) e->i1 = focus->checked;
          return;
        }
        if (strcmp(k, "radio") == 0) {
          if (!focus->checked) {
            radio_uncheck_siblings(focus);
            focus->checked = 1;
          }
          PuiEv *e = ev_new(a, PUI_EV_TOGGLE, focus->id);
          if (e) e->i1 = focus->checked;
          return;
        }
      }
    }
  }

  /* 6. raw key event for the app */
  {
    PuiEv *e = ev_new(a, PUI_EV_KEY, focus ? focus->id : 0);
    if (e) {
      e->s1 = pui_strdup(key);
      e->i1 = mods;
      e->i2 = down;
    }
  }
}

/* ================= main pump ================= */

static void pump_window_event(PuiApp *a, SDL_WindowEvent *we) {
  switch (we->event) {
    case SDL_WINDOWEVENT_CLOSE:
      a->running = 0;
      pui_ev_push(a, PUI_EV_CLOSE, 0);
      break;
    case SDL_WINDOWEVENT_RESIZED:
    case SDL_WINDOWEVENT_SIZE_CHANGED: {
      int ww = 0, wh = 0;
      SDL_GetWindowSize(a->win, &ww, &wh);
      if (ww > 0 && wh > 0) {
        a->win_w = ww;
        a->win_h = wh;
        SDL_RenderSetLogicalSize(a->ren, ww, wh);
        int ow = 0, oh = 0;
        if (SDL_GetRendererOutputSize(a->ren, &ow, &oh) == 0 && ow > 0)
          a->dpi = (float)ow / (float)ww;
        if (a->dpi < 0.5f) a->dpi = 1.0f;
        PuiEv *e = ev_new(a, PUI_EV_RESIZE, 0);
        if (e) { e->i1 = ww; e->i2 = wh; }
      }
      break;
    }
    default: break;
  }
}

/* One SDL event through the toolkit. Real events come from SDL_PollEvent;
 * pui_inject_event() feeds synthetic ones through the same code path, so
 * tests exercise hit-testing, press/release and key handling for real. */
static void handle_sdl_event(PuiApp *a, const SDL_Event *ep) {
  SDL_Event e = *ep;
  {
    switch (e.type) {
      case SDL_QUIT:
        a->running = 0;
        pui_ev_push(a, PUI_EV_CLOSE, 0);
        break;
      case SDL_WINDOWEVENT:
        pump_window_event(a, &e.window);
        break;
      case SDL_MOUSEMOTION: {
        a->mouse_x = e.motion.x;
        a->mouse_y = e.motion.y;
        PuiWidget *hit = pui_hit(a, a->mouse_x, a->mouse_y);
        hover_set(a, hit);
        /* menu item hover: highlight + open submenus */
        if (a->nopen > 0 && hit && strcmp(hit->kind, "menuitem") == 0) {
          for (int i = 0; i < a->nopen; i++) {
            PuiWidget *m = pui_widget_of(a->open_chain[i]);
            if (m)
              for (PuiWidget *c = m->first_child; c; c = c->next)
                if (c != hit) c->hovered = 0;
          }
          hit->hovered = 1;
          if (hit->first_child) {
            PuiWidget *sub = hit->first_child;
            int already = 0;
            for (int i = 0; i < a->nopen; i++)
              if (a->open_chain[i] == sub->id) already = 1;
            if (!already) pui_menu_open(a, sub);
          } else {
            for (int i = a->nopen - 1; i >= 1; i--) {
              PuiWidget *m = pui_widget_of(a->open_chain[i]);
              if (m && m->parent != hit) a->nopen = i;
            }
          }
        }
        /* slider drag */
        if (a->press && a->mouse_down) {
          PuiWidget *pw = pui_widget_of(a->press);
          if (pw && strcmp(pw->kind, "slider") == 0) {
            slider_set_from_x(pw, (double)a->mouse_x);
            PuiEv *ev = ev_new(a, PUI_EV_INPUT, pw->id);
            if (ev) ev->d1 = pw->value;
          }
        }
        /* move events for custom canvases */
        if (hit && strcmp(hit->kind, "canvas") == 0) {
          PuiEv *ev = ev_new(a, PUI_EV_MOVE, hit->id);
          if (ev) {
            ev->has_xy = 1;
            ev->x = a->mouse_x - (int)hit->ax;
            ev->y = a->mouse_y - (int)hit->ay;
            ev->down = a->mouse_down;
          }
        }
        break;
      }
      case SDL_MOUSEBUTTONDOWN:
        a->mouse_down = 1;
        a->mouse_x = e.button.x;
        a->mouse_y = e.button.y;
        handle_press(a, e.button.button);
        break;
      case SDL_MOUSEBUTTONUP:
        a->mouse_down = 0;
        a->mouse_x = e.button.x;
        a->mouse_y = e.button.y;
        handle_release(a, e.button.button);
        break;
      case SDL_MOUSEWHEEL:
        if (e.wheel.preciseX != 0 || e.wheel.preciseY != 0)
          handle_wheel(a, (int)e.wheel.preciseX, (int)e.wheel.preciseY);
        break;
      case SDL_TEXTINPUT: {
        PuiWidget *focus = pui_widget_of(a->focus);
        if (focus && strcmp(focus->kind, "input") == 0) {
          PuiInputSt *st = (PuiInputSt *)focus->st;
          if (st && !st->readonly)
            pui_input_insert(a, focus, e.text.text, (int)strlen(e.text.text));
        } else if (!(focus && strcmp(focus->kind, "dropdown") == 0)) {
          pui_ev_push_text(a, focus ? focus->id : 0, e.text.text);
        }
        break;
      }
      case SDL_KEYDOWN:
        handle_key(a, &e.key, 1);
        break;
      case SDL_KEYUP:
        handle_key(a, &e.key, 0);
        break;
      case SDL_DROPFILE: {
        PuiEv *ev = ev_new(a, PUI_EV_DROP, 0);
        if (ev) ev->s1 = pui_strdup(e.drop.file);
        SDL_free(e.drop.file);
        break;
      }
      default: break;
    }
  }
}

void pui_inject_event(PuiApp *a, const SDL_Event *e) {
  handle_sdl_event(a, e);
}

void pui_pump_events(PuiApp *a) {
  SDL_Event e;
  while (SDL_PollEvent(&e)) handle_sdl_event(a, &e);

  /* smoke-test countdown */
  if (a->smoke_left > 0) {
    a->smoke_left--;
    if (a->smoke_left == 0) a->running = 0;
  }
}

/* ================= queue → POORIA ================= */

static const char *ev_type_name(int t) {
  switch (t) {
    case PUI_EV_CLOSE: return "close";
    case PUI_EV_RESIZE: return "resize";
    case PUI_EV_CLICK: return "click";
    case PUI_EV_DBLCLICK: return "dblclick";
    case PUI_EV_INPUT: return "input";
    case PUI_EV_CHANGE: return "change";
    case PUI_EV_TOGGLE: return "toggle";
    case PUI_EV_SELECT: return "select";
    case PUI_EV_EXPAND: return "expand";
    case PUI_EV_SORT: return "sort";
    case PUI_EV_MENU: return "menu";
    case PUI_EV_KEY: return "key";
    case PUI_EV_TEXT: return "text";
    case PUI_EV_WHEEL: return "wheel";
    case PUI_EV_FOCUS: return "focus";
    case PUI_EV_ANIM: return "anim";
    case PUI_EV_DROP: return "drop";
    case PUI_EV_MOVE: return "move";
    default: return "unknown";
  }
}

static Value str_val(VM *vm, const char *s) {
  return val_obj((Obj *)str_new(vm, s ? s : "", s ? (int)strlen(s) : 0));
}

static Value ev_to_map(VM *vm, PuiEv *ev) {
  Map *m = map_new(vm, 8);
  vm_push(vm, val_obj((Obj *)m));
  pui_mput_str(vm, m, "type", str_val(vm, ev_type_name(ev->type)));
  pui_mput_int(vm, m, "widget", ev->widget);
  if (ev->has_xy) {
    pui_mput_int(vm, m, "x", ev->x);
    pui_mput_int(vm, m, "y", ev->y);
  }
  PuiWidget *w = pui_widget_of(ev->widget);
  /* tree rows are identified by item id (documented as `id`); for other
   * kinds the payload keeps the row/tab/menu index as `index` */
  int is_tree = w && strcmp(w->kind, "tree") == 0;
  switch (ev->type) {
    case PUI_EV_RESIZE:
      pui_mput_int(vm, m, "width", ev->i1);
      pui_mput_int(vm, m, "height", ev->i2);
      break;
    case PUI_EV_INPUT:
      if (w && strcmp(w->kind, "input") == 0)
        pui_mput_str(vm, m, "text", str_val(vm, w->text));
      if (w && (strcmp(w->kind, "slider") == 0 || strcmp(w->kind, "progress") == 0))
        pui_mput_num(vm, m, "value", ev->d1);
      break;
    case PUI_EV_TOGGLE:
      pui_mput_bool(vm, m, "checked", ev->i1);
      break;
    case PUI_EV_SELECT:
      if (is_tree) pui_mput_int(vm, m, "id", ev->i1);
      else pui_mput_int(vm, m, "index", ev->i1);
      break;
    case PUI_EV_EXPAND:
      pui_mput_int(vm, m, "id", ev->i1);
      pui_mput_bool(vm, m, "expanded", ev->i2);
      break;
    case PUI_EV_SORT:
      pui_mput_int(vm, m, "col", ev->i1);
      break;
    case PUI_EV_KEY:
      pui_mput_str(vm, m, "key", str_val(vm, ev->s1));
      pui_mput_int(vm, m, "mods", ev->i1);
      pui_mput_bool(vm, m, "down", ev->i2);
      break;
    case PUI_EV_TEXT:
      pui_mput_str(vm, m, "text", str_val(vm, ev->s1));
      break;
    case PUI_EV_MENU:
      pui_mput_str(vm, m, "key", str_val(vm, ev->s1));
      if (w && w->text) pui_mput_str(vm, m, "title", str_val(vm, w->text));
      break;
    case PUI_EV_WHEEL:
      pui_mput_int(vm, m, "dx", ev->i1);
      pui_mput_int(vm, m, "dy", ev->i2);
      break;
    case PUI_EV_FOCUS:
      pui_mput_bool(vm, m, "gained", ev->i1);
      break;
    case PUI_EV_ANIM:
      pui_mput_int(vm, m, "id", ev->i1);
      break;
    case PUI_EV_DROP:
      pui_mput_str(vm, m, "path", str_val(vm, ev->s1));
      break;
    case PUI_EV_MOVE:
      pui_mput_bool(vm, m, "down", ev->down);
      break;
    default: break;
  }
  vm_pop(vm);
  return val_obj((Obj *)m);
}

int pui_pump(PuiApp *a, VM *vm, Value *out) {
  pui_pump_events(a);
  PuiEv *queue = pui_ev_take(a);
  int n = 0;
  for (PuiEv *e = queue; e; e = e->next) n++;
  List *l = list_new(vm, n ? n : 4);
  vm_push(vm, val_obj((Obj *)l));
  for (PuiEv *e = queue; e; e = e->next) {
    Value m = ev_to_map(vm, e);
    vm_push(vm, m);
    list_push_value(vm, l, m);
    vm_pop(vm);
  }
  vm_pop(vm);
  pui_ev_free(queue);
  *out = val_obj((Obj *)l);
  return 1;
}

/* ================= animations ================= */

static double ease_apply(int easing, double t) {
  switch (easing) {
    case PUI_EASE_IN: return t * t;
    case PUI_EASE_OUT: return 1 - (1 - t) * (1 - t);
    case PUI_EASE_INOUT:
      return t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) * (-2 * t + 2) / 2;
    default: return t;
  }
}

void pui_anim_tick(PuiApp *a) {
  uint32_t now = pui_now();
  PuiAnim **pp = &a->anim_head;
  while (*pp) {
    PuiAnim *an = *pp;
    if (an->done) {
      *pp = an->next;
      free(an->key);
      free(an);
      continue;
    }
    double t = an->dur_ms > 0 ? (double)(now - an->start_ms) / an->dur_ms : 1.0;
    int finished = t >= 1;
    if (t > 1) t = 1;
    double v = an->from + (an->to - an->from) * ease_apply(an->easing, t);
    PuiWidget *w = pui_widget_of(an->widget);
    if (w) pui_widget_set_num(w, an->key, v);
    if (finished) {
      an->done = 1;
      PuiEv *e = ev_new(a, PUI_EV_ANIM, an->widget);
      if (e) e->i1 = an->id;
      *pp = an->next;
      free(an->key);
      free(an);
      continue;
    }
    pp = &an->next;
  }
}

/* ================= accessibility tree ================= */

static void access_build(VM *vm, PuiWidget *w, List *out) {
  if (!w->visible) return;
  Map *m = map_new(vm, 8);
  vm_push(vm, val_obj((Obj *)m));
  pui_mput_int(vm, m, "id", w->id);
  pui_mput_str(vm, m, "role", str_val(vm, w->kind));
  const char *name = w->text ? w->text : (w->placeholder ? w->placeholder : "");
  pui_mput_str(vm, m, "name", str_val(vm, name));
  if (strcmp(w->kind, "slider") == 0 || strcmp(w->kind, "progress") == 0)
    pui_mput_num(vm, m, "value", w->value);

  List *states = list_new(vm, 4);
  vm_push(vm, val_obj((Obj *)states));
  const char *st[8];
  int ns = 0;
  if (w->app->focus == w->id) st[ns++] = "focused";
  if (!w->enabled) st[ns++] = "disabled";
  if (w->checked) st[ns++] = "checked";
  if (w->hovered) st[ns++] = "hovered";
  if (w->focusable) st[ns++] = "focusable";
  for (int i = 0; i < ns; i++) {
    Str *s = str_new(vm, st[i], (int)strlen(st[i]));
    vm_push(vm, val_obj((Obj *)s));
    list_push_value(vm, states, val_obj((Obj *)s));
    vm_pop(vm);
  }
  pui_mput_str(vm, m, "states", val_obj((Obj *)states));
  vm_pop(vm); /* states — map holds the ref */

  List *bounds = list_new(vm, 4);
  vm_push(vm, val_obj((Obj *)bounds));
  int bx[4] = {(int)w->ax, (int)w->ay, (int)w->w, (int)w->h};
  for (int i = 0; i < 4; i++) list_push_value(vm, bounds, val_int(bx[i]));
  pui_mput_str(vm, m, "bounds", val_obj((Obj *)bounds));
  vm_pop(vm); /* bounds */

  List *kids = list_new(vm, 4);
  vm_push(vm, val_obj((Obj *)kids));
  for (PuiWidget *c = w->first_child; c; c = c->next) {
    if (strcmp(w->kind, "tabs") == 0) {
      PuiTabsSt *ts = (PuiTabsSt *)w->st;
      int idx = 0;
      for (PuiWidget *t = w->first_child; t && t != c; t = t->next) idx++;
      if (idx != ts->sel) continue;
    }
    access_build(vm, c, kids);
  }
  pui_mput_str(vm, m, "children", val_obj((Obj *)kids));
  vm_pop(vm); /* kids */

  /* push into the (rooted) output list first, then unroot m */
  list_push_value(vm, out, val_obj((Obj *)m));
  vm_pop(vm); /* m */
}

void pui_access_build(VM *vm, PuiApp *a, PuiWidget *w, List *out) {
  (void)a;
  access_build(vm, w, out);
}
