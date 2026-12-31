/* pui_widget.c — widget tree, property system and kind-specific state.
 *
 * The property system is the POORIA-facing surface behind ui_set/ui_get:
 * one string-keyed accessor per widget family keeps the native registry
 * small while staying typed on the POORIA side (src/ui.pooria validates
 * and documents each key).
 */
#include "pui.h"

#include <stdlib.h>
#include <string.h>

/* ================= kinds ================= */

static const char *PUI_KINDS[] = {
  "root", "box", "vbox", "hbox", "scroll", "spacer",
  "label", "button", "input", "checkbox", "radio", "slider", "progress",
  "separator", "image", "canvas",
  "list", "dropdown", "table", "tree", "tabs", "tab",
  "menubar", "menu", "menuitem",
  NULL
};

int pui_kind_valid(const char *kind) {
  for (int i = 0; PUI_KINDS[i]; i++)
    if (strcmp(PUI_KINDS[i], kind) == 0) return 1;
  return 0;
}

const char *pui_kind_of(PuiWidget *w) { return w->kind; }

int pui_is_interactive(PuiWidget *w) {
  static const char *k[] = {"button", "input", "checkbox", "radio", "slider",
    "list", "dropdown", "table", "tree", "tabs", "canvas", "menuitem", NULL};
  for (int i = 0; k[i]; i++) if (strcmp(k[i], w->kind) == 0) return 1;
  return 0;
}

int pui_is_focusable(PuiWidget *w) {
  if (!w->visible || !w->enabled) return 0;
  if (w->focusable == 0) return 0;
  if (w->focusable == 1) return 1;
  /* default: interactive kinds are focusable unless opted out */
  const char *k = w->kind;
  return strcmp(k, "input") == 0 || strcmp(k, "button") == 0 ||
         strcmp(k, "checkbox") == 0 || strcmp(k, "radio") == 0 ||
         strcmp(k, "slider") == 0 || strcmp(k, "list") == 0 ||
         strcmp(k, "table") == 0 || strcmp(k, "tree") == 0 ||
         strcmp(k, "dropdown") == 0 || strcmp(k, "tabs") == 0 ||
         strcmp(k, "canvas") == 0;
}

/* ================= lifecycle ================= */

static void ops_free(PuiCanvasOp *ops, int n);

static void state_free(PuiWidget *w) {
  if (!w->st) return;
  if (strcmp(w->kind, "list") == 0 || strcmp(w->kind, "table") == 0) {
    PuiTableSt *st = (PuiTableSt *)w->st;
    int ncols = st->ncols > 0 ? st->ncols : 1;
    for (int i = 0; i < st->ncols; i++) free(st->cols[i]);
    free(st->cols);
    for (int r = 0; r < st->nrows; r++) {
      for (int c = 0; c < ncols; c++) free(st->rows[r][c]);
      free(st->rows[r]);
    }
    free(st->rows);
  } else if (strcmp(w->kind, "dropdown") == 0) {
    PuiDropSt *st = (PuiDropSt *)w->st;
    for (int i = 0; i < st->n; i++) free(st->items[i]);
    free(st->items);
  } else if (strcmp(w->kind, "tree") == 0) {
    pui_tree_clear((PuiTreeSt *)w->st);
  } else if (strcmp(w->kind, "canvas") == 0) {
    PuiCanvasSt *st = (PuiCanvasSt *)w->st;
    ops_free(st->ops, st->n);
  } else if (strcmp(w->kind, "image") == 0) {
    PuiImageSt *st = (PuiImageSt *)w->st;
    if (st->tex) SDL_DestroyTexture(st->tex);
  }
  free(w->st);
  w->st = NULL;
}

static void state_init(PuiWidget *w) {
  const char *k = w->kind;
  if (strcmp(k, "input") == 0) {
    PuiInputSt *st = (PuiInputSt *)calloc(1, sizeof(PuiInputSt));
    st->blink = pui_now();
    w->st = st;
  } else if (strcmp(k, "dropdown") == 0) {
    w->st = calloc(1, sizeof(PuiDropSt));
  } else if (strcmp(k, "list") == 0) {
    /* lists share the table row store; selection lives in sel_row */
    PuiTableSt *st = (PuiTableSt *)calloc(1, sizeof(PuiTableSt));
    st->sel_row = st->sel_col = -1;
    w->st = st;
  } else if (strcmp(k, "table") == 0) {
    PuiTableSt *st = (PuiTableSt *)calloc(1, sizeof(PuiTableSt));
    st->sel_row = st->sel_col = -1;
    w->st = st;
  } else if (strcmp(k, "tree") == 0) {
    w->st = calloc(1, sizeof(PuiTreeSt));
  } else if (strcmp(k, "tabs") == 0) {
    w->st = calloc(1, sizeof(PuiTabsSt));
  } else if (strcmp(k, "canvas") == 0) {
    w->st = calloc(1, sizeof(PuiCanvasSt));
  } else if (strcmp(k, "image") == 0) {
    w->st = calloc(1, sizeof(PuiImageSt));
  } else if (strcmp(k, "menuitem") == 0) {
    w->st = calloc(1, sizeof(PuiMenuSt));
  }
}

PuiWidget *pui_widget_new(PuiApp *a, PuiWidget *parent, const char *kind) {
  PuiWidget *w = (PuiWidget *)calloc(1, sizeof(PuiWidget));
  if (!w) return NULL;
  w->app = a;
  w->kind = pui_strdup(kind); /* owned: the source Text may be collected */
  w->parent = parent;
  w->visible = 1;
  w->enabled = 1;
  w->shrink = 1;
  w->grow = 0;
  w->align = 0;      /* stretch */
  w->justify = 0;
  w->mw = w->mh = w->Mw = w->Mh = -1;
  w->min = -1; w->max = -1;
  w->step = 1;
  w->wrap = 0;
  w->bold = -1;
  w->rtl = -1;
  w->border_w = -1;
  w->radius = -1;
  w->font_size = -1;
  for (int i = 0; i < 4; i++) w->pad[i] = -1;
  w->gap = -1;
  w->bg.a = w->fg.a = w->border.a = -1;

  if (strcmp(kind, "root") == 0 || strcmp(kind, "vbox") == 0) w->axis = 0;
  else if (strcmp(kind, "hbox") == 0 || strcmp(kind, "menubar") == 0) w->axis = 1;

  if (strcmp(kind, "root") == 0) w->clip = 1;
  if (strcmp(kind, "scroll") == 0) { w->grow = 1; w->clip = 1; }
  if (strcmp(kind, "list") == 0 || strcmp(kind, "table") == 0 ||
      strcmp(kind, "tree") == 0) {
    w->grow = 1; w->clip = 1;
  }
  if (strcmp(kind, "tabs") == 0) { w->grow = 1; w->clip = 1; }
  if (strcmp(kind, "canvas") == 0) w->focusable = 0; /* opt-in via ui_set */
  if (strcmp(kind, "button") == 0 || strcmp(kind, "input") == 0 ||
      strcmp(kind, "checkbox") == 0 || strcmp(kind, "radio") == 0 ||
      strcmp(kind, "slider") == 0 || strcmp(kind, "list") == 0 ||
      strcmp(kind, "dropdown") == 0 || strcmp(kind, "table") == 0 ||
      strcmp(kind, "tree") == 0 || strcmp(kind, "tabs") == 0) {
    w->focusable = 1;
  }
  if (strcmp(kind, "spacer") == 0) w->grow = 1;

  state_init(w);

  w->id = pui_register_obj(PUI_OBJ_WIDGET, w);
  if (parent) {
    w->next = NULL;
    if (parent->last_child) parent->last_child->next = w;
    else parent->first_child = w;
    parent->last_child = w;
  }
  return w;
}

void pui_widget_destroy(PuiWidget *w) {
  if (!w) return;
  /* children first */
  while (w->first_child) {
    PuiWidget *c = w->first_child;
    w->first_child = c->next;
    c->next = NULL;
    c->parent = NULL;
    pui_widget_destroy(c);
  }
  if (w->app && w->app->focus == w->id) w->app->focus = 0;
  if (w->app && w->app->hover == w->id) w->app->hover = 0;
  if (w->app && w->app->press == w->id) w->app->press = 0;
  if (w->app) {
    for (int i = 0; i < w->app->nopen; i++)
      if (w->app->open_chain[i] == w->id) w->app->nopen = 0;
  }
  state_free(w);
  free(w->text);
  free(w->placeholder);
  free((void *)w->kind);
  pui_release_handle(w->id);
  free(w);
}

void pui_widget_remove(PuiWidget *w) {
  if (!w || !w->parent) {
    pui_widget_destroy(w);
    return;
  }
  PuiWidget *p = w->parent;
  PuiWidget **pp = &p->first_child;
  while (*pp && *pp != w) pp = &(*pp)->next;
  if (*pp == w) {
    *pp = w->next;
    if (p->last_child == w) {
      p->last_child = NULL;
      for (PuiWidget *c = p->first_child; c; c = c->next) p->last_child = c;
    }
  }
  w->parent = NULL;
  w->next = NULL;
  pui_widget_destroy(w);
}

PuiWidget *next_sibling(PuiWidget *w, PuiWidget *c) {
  (void)w;
  return c ? c->next : NULL;
}

PuiWidget *prev_sibling(PuiWidget *w, PuiWidget *c) {
  /* children are singly linked: walk from the head */
  if (!w) return NULL;
  for (PuiWidget *x = w->first_child; x; x = x->next)
    if (x->next == c) return x;
  return NULL;
}

PuiWidget *pui_child_by_id(PuiWidget *parent, int id) {
  for (PuiWidget *c = parent->first_child; c; c = c->next)
    if (c->id == id) return c;
  return NULL;
}

/* ================= value type checks ================= */

static int type_fault(VM *vm, const char *key, const char *want) {
  vm_raise_msg(vm, "fault", "ui_set: '%s' expects %s", key, want);
  return 1;
}

/* ================= input editing ================= */

void pui_input_insert(PuiApp *a, PuiWidget *w, const char *utf8, int len) {
  PuiInputSt *st = (PuiInputSt *)w->st;
  if (!st || st->readonly || len <= 0) return;
  int caret = st->caret, anchor = st->anchor;
  if (caret != anchor) {
    int lo = caret < anchor ? caret : anchor;
    int hi = caret < anchor ? anchor : caret;
    pui_input_delete(w, lo, hi);
    caret = anchor = lo;
  }
  int tlen = w->text ? (int)strlen(w->text) : 0;
  if (caret < 0) caret = 0;
  if (caret > tlen) caret = tlen;
  int nt = tlen + len;
  char *ntext = (char *)malloc((size_t)nt + 1);
  if (!ntext) return;
  if (w->text) memcpy(ntext, w->text, (size_t)caret);
  memcpy(ntext + caret, utf8, (size_t)len);
  if (tlen > caret) memcpy(ntext + caret + len, w->text + caret, (size_t)(tlen - caret));
  ntext[nt] = 0;
  free(w->text);
  w->text = ntext;
  st->caret = st->anchor = caret + len;
  st->blink = pui_now();
  pui_ev_push(a, PUI_EV_INPUT, w->id);
}

void pui_input_delete(PuiWidget *w, int from, int to) {
  PuiInputSt *st = (PuiInputSt *)w->st;
  if (!st || !w->text) return;
  int tlen = (int)strlen(w->text);
  if (from < 0) from = 0;
  if (to > tlen) to = tlen;
  if (from >= to) return;
  int nt = tlen - (to - from);
  char *ntext = (char *)malloc((size_t)nt + 1);
  if (!ntext) return;
  memcpy(ntext, w->text, (size_t)from);
  memcpy(ntext + from, w->text + to, (size_t)(tlen - to));
  ntext[nt] = 0;
  free(w->text);
  w->text = ntext;
  st->caret = st->anchor = from;
  st->blink = pui_now();
}

/* ================= tree state ================= */

void pui_tree_clear(PuiTreeSt *t) {
  if (!t) return;
  for (int i = 0; i < t->n; i++) free(t->text[i]);
  free(t->text);
  free(t->id);
  free(t->depth);
  free(t->expanded);
  free(t->parent);
  free(t->has_kids);
  free(t->vis);
  memset(t, 0, sizeof(*t));
}

static void tree_grow(PuiTreeSt *t) {
  if (t->n < t->cap) return;
  int cap = t->cap ? t->cap * 2 : 16;
  t->id = (int *)realloc(t->id, (size_t)cap * sizeof(int));
  t->text = (char **)realloc(t->text, (size_t)cap * sizeof(char *));
  t->depth = (int8_t *)realloc(t->depth, (size_t)cap);
  t->expanded = (uint8_t *)realloc(t->expanded, (size_t)cap);
  t->parent = (int *)realloc(t->parent, (size_t)cap * sizeof(int));
  t->has_kids = (uint8_t *)realloc(t->has_kids, (size_t)cap);
  t->cap = cap;
}

static void tree_walk(PuiWidget *w, List *items, int parent, int depth,
                      int *seq) {
  PuiTreeSt *t = (PuiTreeSt *)w->st;
  for (int i = 0; i < items->len; i++) {
    Value v = items->items[i];
    if (!is_obj(v, OBJ_MAP)) continue;
    Map *m = (Map *)v.o;
    const char *text = "";
    int expanded = 1;
    List *children = NULL;
    for (int k = 0; k < m->cap; k++) {
      if (m->state[k] != 1) continue;
      Value key = m->keys[k];
      if (!is_obj(key, OBJ_STR)) continue;
      const char *ks = ((Str *)key.o)->bytes;
      if (strcmp(ks, "text") == 0 && is_obj(m->vals[k], OBJ_STR))
        text = ((Str *)m->vals[k].o)->bytes;
      else if (strcmp(ks, "children") == 0 && is_obj(m->vals[k], OBJ_LIST))
        children = (List *)m->vals[k].o;
      else if (strcmp(ks, "expanded") == 0 && m->vals[k].tag == VAL_BOOL)
        expanded = m->vals[k].b;
    }
    int idx = t->n;
    tree_grow(t);
    if (t->n >= t->cap) break;
    t->id[idx] = ++(*seq);
    t->text[idx] = pui_strdup(text);
    t->depth[idx] = (int8_t)depth;
    t->expanded[idx] = (uint8_t)(expanded ? 1 : 0);
    t->parent[idx] = parent;
    t->has_kids[idx] = (uint8_t)(children && children->len > 0);
    t->n++;
    if (children && children->len > 0)
      tree_walk(w, children, t->id[idx], depth + 1, seq);
  }
}

int pui_tree_set_items(PuiWidget *w, List *items) {
  if (!w->st || strcmp(w->kind, "tree") != 0) return 0;
  PuiTreeSt *t = (PuiTreeSt *)w->st;
  pui_tree_clear(t);
  int seq = 0;
  tree_walk(w, items, 0, 0, &seq);
  t->sel = 0;
  pui_tree_rebuild_vis(w);
  return 1;
}

void pui_tree_rebuild_vis(PuiWidget *w) {
  PuiTreeSt *t = (PuiTreeSt *)w->st;
  if (!t) return;
  if (t->viscap < t->n) {
    t->vis = (int *)realloc(t->vis, (size_t)(t->n ? t->n : 1) * sizeof(int));
    t->viscap = t->n;
  }
  int last_by_depth[64];
  uint8_t vis[512];
  for (int i = 0; i < 64; i++) last_by_depth[i] = -1;
  t->nvis = 0;
  for (int i = 0; i < t->n; i++) {
    int d = t->depth[i];
    int visible;
    if (d <= 0 || i >= 512) visible = 1;
    else {
      int pi = last_by_depth[d - 1];
      visible = (pi >= 0 && vis[pi] && t->expanded[pi]);
    }
    if (i < 512) vis[i] = (uint8_t)visible;
    if (d < 64) last_by_depth[d] = i;
    if (d + 1 < 64) for (int dd = d + 1; dd < 64; dd++) last_by_depth[dd] = -1;
    if (visible) t->vis[t->nvis++] = i;
  }
}

/* ================= canvas ops ================= */

static int op_color(Map *m, const char *key, PuiColor *out, int *has) {
  for (int i = 0; i < m->cap; i++) {
    if (m->state[i] != 1) continue;
    if (!is_obj(m->keys[i], OBJ_STR)) continue;
    if (strcmp(((Str *)m->keys[i].o)->bytes, key) != 0) continue;
    if (!is_obj(m->vals[i], OBJ_STR)) return 0;
    *out = pui_hex(((Str *)m->vals[i].o)->bytes, (PuiColor){0, 0, 0, 1});
    *has = 1;
    return 1;
  }
  return 1;
}

static int op_num(Map *m, const char *key, double *out) {
  for (int i = 0; i < m->cap; i++) {
    if (m->state[i] != 1) continue;
    if (!is_obj(m->keys[i], OBJ_STR)) continue;
    if (strcmp(((Str *)m->keys[i].o)->bytes, key) != 0) continue;
    Value v = m->vals[i];
    if (v.tag == VAL_NUM) { *out = v.n; return 1; }
    if (v.tag == VAL_INT) { *out = (double)v.i; return 1; }
    return 0;
  }
  return 1; /* absent: keep default */
}

static int op_text(Map *m, const char *key, char **out) {
  for (int i = 0; i < m->cap; i++) {
    if (m->state[i] != 1) continue;
    if (!is_obj(m->keys[i], OBJ_STR)) continue;
    if (strcmp(((Str *)m->keys[i].o)->bytes, key) != 0) continue;
    if (!is_obj(m->vals[i], OBJ_STR)) return 0;
    free(*out);
    *out = pui_strdup(((Str *)m->vals[i].o)->bytes);
    return 1;
  }
  return 1;
}

/* Releases every owned buffer of an op list, including GPU textures of
 * IMAGE ops (the texture lives as long as the op that loaded it). */
static void ops_free(PuiCanvasOp *ops, int n) {
  for (int i = 0; i < n; i++) {
    free(ops[i].text);
    free(ops[i].pts);
    if (ops[i].tex) SDL_DestroyTexture(ops[i].tex);
  }
  free(ops);
}

int pui_canvas_set_ops(PuiWidget *w, List *list) {
  if (!w->st || strcmp(w->kind, "canvas") != 0) return 0;
  PuiCanvasOp *ops = (PuiCanvasOp *)calloc((size_t)(list->len ? list->len : 1),
                                           sizeof(PuiCanvasOp));
  if (!ops) return 0;
  int n = 0, ok = 1;
  for (int i = 0; i < list->len && ok; i++) {
    if (!is_obj(list->items[i], OBJ_MAP)) { ok = 0; break; }
    Map *m = (Map *)list->items[i].o;
    PuiCanvasOp *o = &ops[n];
    o->lw = 1;
    o->size = 0;
    o->align = 0;
    o->fill.a = -1;
    o->stroke.a = -1;
    char *opname = NULL;
    if (!op_text(m, "op", &opname)) { ok = 0; break; }
    if (!opname) { ok = 0; break; }
    if (strcmp(opname, "rect") == 0) o->op = PUI_OP_RECT;
    else if (strcmp(opname, "line") == 0) o->op = PUI_OP_LINE;
    else if (strcmp(opname, "circle") == 0) o->op = PUI_OP_CIRCLE;
    else if (strcmp(opname, "text") == 0) o->op = PUI_OP_TEXT;
    else if (strcmp(opname, "poly") == 0) o->op = PUI_OP_POLY;
    else if (strcmp(opname, "polyline") == 0) o->op = PUI_OP_POLYLINE;
    else if (strcmp(opname, "image") == 0) o->op = PUI_OP_IMAGE;
    else if (strcmp(opname, "clip") == 0) o->op = PUI_OP_CLIP;
    else if (strcmp(opname, "unclip") == 0) o->op = PUI_OP_UNCLIP;
    else { free(opname); ok = 0; break; }
    free(opname);
    if (!op_num(m, "x", &o->x)) ok = 0;
    if (!op_num(m, "y", &o->y)) ok = 0;
    if (!op_num(m, "w", &o->w)) ok = 0;
    if (!op_num(m, "h", &o->h)) ok = 0;
    if (!op_num(m, "x2", &o->x2)) ok = 0;
    if (!op_num(m, "y2", &o->y2)) ok = 0;
    if (!op_num(m, "r", &o->r)) ok = 0;
    if (!op_num(m, "lw", &o->lw)) ok = 0;
    if (!op_num(m, "size", &o->size)) ok = 0;
    if (!op_color(m, "fill", &o->fill, &o->has_fill)) ok = 0;
    if (!op_color(m, "stroke", &o->stroke, &o->has_stroke)) ok = 0;
    if (!op_text(m, "text", &o->text)) ok = 0;
    if (!op_text(m, "path", &o->text)) ok = 0;
    Value av;
    for (int k = 0; k < m->cap; k++)
      if (m->state[k] == 1 && is_obj(m->keys[k], OBJ_STR) &&
          strcmp(((Str *)m->keys[k].o)->bytes, "align") == 0 &&
          is_obj(m->vals[k], OBJ_STR)) {
        const char *s = ((Str *)m->vals[k].o)->bytes;
        if (strcmp(s, "center") == 0) o->align = 1;
        else if (strcmp(s, "end") == 0 || strcmp(s, "right") == 0) o->align = 2;
        else o->align = 0;
      }
    (void)av;
    if (o->op == PUI_OP_POLY || o->op == PUI_OP_POLYLINE) {
      Value pts;
      int found = 0;
      for (int k = 0; k < m->cap; k++)
        if (m->state[k] == 1 && is_obj(m->keys[k], OBJ_STR) &&
            strcmp(((Str *)m->keys[k].o)->bytes, "points") == 0) {
          pts = m->vals[k];
          found = 1;
        }
      if (!found || !is_obj(pts, OBJ_LIST)) { ok = 0; break; }
      List *pl = (List *)pts.o;
      o->npts = 0;
      o->pts = (float *)malloc((size_t)(pl->len ? pl->len : 1) * 2 * sizeof(float));
      for (int k = 0; k < pl->len; k++) {
        if (!is_obj(pl->items[k], OBJ_LIST)) { ok = 0; break; }
        List *pt = (List *)pl->items[k].o;
        if (pt->len < 2) { ok = 0; break; }
        double px = pt->items[0].tag == VAL_NUM ? pt->items[0].n : (double)pt->items[0].i;
        double py = pt->items[1].tag == VAL_NUM ? pt->items[1].n : (double)pt->items[1].i;
        o->pts[o->npts * 2] = (float)px;
        o->pts[o->npts * 2 + 1] = (float)py;
        o->npts++;
      }
    }
    n++;
  }
  /* ops beyond n (including a half-built op) are zeroed, so freeing the
   * whole allocation releases exactly what was allocated */
  if (!ok) { ops_free(ops, list->len ? list->len : 1); return 0; }
  PuiCanvasSt *st = (PuiCanvasSt *)w->st;
  /* Rebuilding the op list is the normal way to animate a canvas. Keep the
   * decoded texture of any image op whose path is unchanged instead of
   * re-reading the file and creating a new texture every frame. */
  for (int i = 0; i < n; i++) {
    PuiCanvasOp *no = &ops[i];
    if (no->op != PUI_OP_IMAGE || !no->text) continue;
    for (int j = 0; j < st->n; j++) {
      PuiCanvasOp *oo = &st->ops[j];
      if (oo->op == PUI_OP_IMAGE && oo->tex && oo->text &&
          strcmp(oo->text, no->text) == 0) {
        no->tex = oo->tex;
        no->tw = oo->tw;
        no->th = oo->th;
        oo->tex = NULL;
        break;
      }
    }
  }
  ops_free(st->ops, st->n);
  st->ops = ops;
  st->n = n;
  st->cap = list->len;
  return 1;
}

/* ================= menus ================= */

PuiWidget *pui_menubar_find(PuiWidget *root) {
  for (PuiWidget *c = root->first_child; c; c = c->next) {
    if (strcmp(c->kind, "menubar") == 0) return c;
    PuiWidget *found = pui_menubar_find(c);
    if (found) return found;
  }
  return NULL;
}

double pui_menu_rowh(PuiApp *a) {
  double fs = a->theme.font_size;
  double h = fs * 1.5 + 10;
  return (double)(int)(h + 0.5);
}

static int menu_item_index(PuiWidget *menu, PuiWidget *item) {
  int i = 0;
  for (PuiWidget *c = menu->first_child; c; c = c->next, i++)
    if (c == item) return i;
  return -1;
}

int pui_menu_open(PuiApp *a, PuiWidget *menu) {
  if (!menu || strcmp(menu->kind, "menu") != 0) return 0;
  PuiWidget *parent_item = menu->parent;
  PuiWidget *owner_menu = parent_item ? parent_item->parent : NULL;
  double fs = a->theme.font_size;
  double rowh = pui_menu_rowh(a);
  double pad = 6;

  /* measure the popup */
  double pw = 180, ph = 0;
  int n = 0;
  for (PuiWidget *c = menu->first_child; c; c = c->next, n++) {
    double tw = c->text ? pui_text_width(a, c->text, (int)strlen(c->text),
                                         (int)(fs * a->dpi)) / a->dpi : 0;
    double aw = 0;
    if (c->placeholder)
      aw = pui_text_width(a, c->placeholder, (int)strlen(c->placeholder),
                          (int)(fs * 0.9 * a->dpi)) / a->dpi + 24;
    double need = tw + aw + pad * 2 + (c->first_child ? 18 : 0);
    if (need > pw) pw = need;
  }
  ph = n * rowh + pad * 2;

  if (owner_menu && parent_item) {
    /* submenu: to the right of the parent popup, at the item's row */
    int idx = menu_item_index(owner_menu, parent_item);
    menu->px = owner_menu->px + owner_menu->pw;
    menu->py = owner_menu->py + pad + idx * rowh;
  } else {
    /* top-level: anchored under its menubar title */
    PuiWidget *bar = pui_menubar_find(a->root);
    if (!bar) return 0;
    menu->px = menu->ax;
    menu->py = bar->ay + bar->h;
    a->nopen = 0; /* opening a top-level menu closes everything */
  }
  menu->pw = pw;
  menu->ph = ph;

  /* truncate the chain to the owner, then push */
  int keep = 0;
  if (owner_menu) {
    for (int i = 0; i < a->nopen; i++) {
      if (a->open_chain[i] == owner_menu->id) keep = i + 1;
    }
    if (keep == 0) keep = a->nopen; /* owner not open: replace chain */
  } else {
    keep = 0;
  }
  a->nopen = keep;
  if (a->nopen < 8) a->open_chain[a->nopen++] = menu->id;
  return 1;
}

void pui_menu_close_all(PuiApp *a) { a->nopen = 0; }

PuiWidget *pui_menu_item_at(PuiApp *a, PuiWidget *menu, int mx, int my,
                            int *out_row) {
  double pad = 6;
  double rowh = pui_menu_rowh(a);
  if (mx < menu->px || mx >= menu->px + menu->pw ||
      my < menu->py || my >= menu->py + menu->ph)
    return NULL;
  int row = (int)((my - menu->py - pad) / rowh);
  if (row < 0) return NULL;
  PuiWidget *c = menu->first_child;
  for (int i = 0; c && i < row; i++) c = c->next;
  if (!c) return NULL;
  if (out_row) *out_row = row;
  return c;
}

/* ================= image loading ================= */

#define STB_IMAGE_IMPLEMENTATION
#include "pui_vendor/stb_image.h"

static int image_load(PuiApp *a, PuiWidget *w, const char *path) {
  PuiImageSt *st = (PuiImageSt *)w->st;
  if (!st) return 0;
  if (st->tex) { SDL_DestroyTexture(st->tex); st->tex = NULL; }
  if (!path || !*path) return 1;
  int iw = 0, ih = 0, n = 0;
  unsigned char *px = stbi_load(path, &iw, &ih, &n, 4);
  if (!px) return 0;
  SDL_Texture *tex = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STREAMING, iw, ih);
  if (tex) {
    SDL_UpdateTexture(tex, NULL, px, iw * 4);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    st->tex = tex;
    st->iw = iw;
    st->ih = ih;
  }
  stbi_image_free(px);
  return tex != NULL;
}

/* ================= theme overrides ================= */

static PuiColor *theme_field(PuiTheme *t, const char *key) {
  struct { const char *k; PuiColor *c; } map[] = {
    {"bg", &t->bg}, {"panel", &t->panel}, {"panel_alt", &t->panel_alt},
    {"text", &t->text}, {"text_dim", &t->text_dim}, {"accent", &t->accent},
    {"accent_fg", &t->accent_fg}, {"border", &t->border},
    {"input_bg", &t->input_bg}, {"hover", &t->hover}, {"pressed", &t->pressed},
    {"selection", &t->selection}, {"overlay", &t->overlay},
    {"danger", &t->danger}, {"success", &t->success}, {"warning", &t->warning},
    {"shadow", &t->shadow}, {NULL, NULL}
  };
  for (int i = 0; map[i].k; i++)
    if (strcmp(map[i].k, key) == 0) return map[i].c;
  return NULL;
}

static void apply_overrides(PuiApp *a) {
  for (int i = 0; i < a->nov; i++) {
    PuiColor *f = theme_field(&a->theme, a->ov_key[i]);
    if (f) *f = a->ov_val[i];
  }
}

/* ================= property setters ================= */

static int set_prop_widget(PuiApp *a, PuiWidget *w, const char *key, Value v,
                          VM *vm) {
  /* ---- text-like ---- */
  if (strcmp(key, "text") == 0 || strcmp(key, "placeholder") == 0 ||
      strcmp(key, "accel") == 0 || strcmp(key, "source") == 0 ||
      strcmp(key, "title") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    const char *s = ((Str *)v.o)->bytes;
    if (strcmp(key, "text") == 0) {
      free(w->text);
      w->text = pui_strdup(s);
      PuiInputSt *st = (PuiInputSt *)w->st;
      if (st && strcmp(w->kind, "input") == 0) {
        int len = (int)strlen(w->text);
        if (st->caret > len) st->caret = len;
        if (st->anchor > len) st->anchor = len;
      }
    } else if (strcmp(key, "placeholder") == 0) {
      free(w->placeholder);
      w->placeholder = pui_strdup(s);
    } else if (strcmp(key, "accel") == 0) {
      free(w->placeholder);
      w->placeholder = pui_strdup(s);
    } else if (strcmp(key, "source") == 0) {
      if (strcmp(w->kind, "image") != 0)
        return type_fault(vm, "source", "available on image widgets only"), 1;
      if (!image_load(a, w, s))
        vm_raise_msg(vm, "io", "ui_set: cannot load image '%s'", s);
    } else if (strcmp(key, "title") == 0) {
      if (strcmp(w->kind, "menu") == 0 || strcmp(w->kind, "menuitem") == 0) {
        free(w->text);
        w->text = pui_strdup(s);
      } else {
        return type_fault(vm, "title", "available on menu widgets only"), 1;
      }
    }
    return 1;
  }

  /* ---- booleans ---- */
  if (strcmp(key, "visible") == 0 || strcmp(key, "enabled") == 0 ||
      strcmp(key, "checked") == 0 || strcmp(key, "focusable") == 0 ||
      strcmp(key, "password") == 0 || strcmp(key, "readonly") == 0 ||
      strcmp(key, "bold") == 0 || strcmp(key, "absolute") == 0 ||
      strcmp(key, "wrap") == 0 || strcmp(key, "separator") == 0 ||
      strcmp(key, "clip") == 0) {
    if (v.tag != VAL_BOOL) return type_fault(vm, key, "Bool");
    int b = v.b;
    if (strcmp(key, "visible") == 0) {
      if (!b && a->focus == w->id) a->focus = 0;
      w->visible = b;
    } else if (strcmp(key, "enabled") == 0) {
      if (!b && a->focus == w->id) a->focus = 0;
      w->enabled = b;
    } else if (strcmp(key, "checked") == 0) {
      w->checked = b;
    } else if (strcmp(key, "focusable") == 0) {
      w->focusable = b;
    } else if (strcmp(key, "password") == 0) {
      PuiInputSt *st = (PuiInputSt *)w->st;
      if (st) st->password = b;
    } else if (strcmp(key, "readonly") == 0) {
      PuiInputSt *st = (PuiInputSt *)w->st;
      if (st) st->readonly = b;
    } else if (strcmp(key, "bold") == 0) {
      w->bold = b;
    } else if (strcmp(key, "absolute") == 0) {
      w->absolute = b;
    } else if (strcmp(key, "wrap") == 0) {
      w->wrap = b;
    } else if (strcmp(key, "separator") == 0) {
      PuiMenuSt *st = (PuiMenuSt *)w->st;
      if (st) st->sep = b;
    } else if (strcmp(key, "clip") == 0) {
      w->clip = b;
    }
    return 1;
  }

  /* ---- numbers ---- */
  if (strcmp(key, "value") == 0 || strcmp(key, "min") == 0 ||
      strcmp(key, "max") == 0 || strcmp(key, "step") == 0 ||
      strcmp(key, "width") == 0 || strcmp(key, "height") == 0 ||
      strcmp(key, "min_width") == 0 || strcmp(key, "min_height") == 0 ||
      strcmp(key, "max_width") == 0 || strcmp(key, "max_height") == 0 ||
      strcmp(key, "padding") == 0 || strcmp(key, "gap") == 0 ||
      strcmp(key, "radius") == 0 || strcmp(key, "font_size") == 0 ||
      strcmp(key, "border_width") == 0 || strcmp(key, "x") == 0 ||
      strcmp(key, "y") == 0 || strcmp(key, "scroll_x") == 0 ||
      strcmp(key, "scroll_y") == 0) {
    if (v.tag != VAL_NUM && v.tag != VAL_INT)
      return type_fault(vm, key, "Num");
    double d = v.tag == VAL_NUM ? v.n : (double)v.i;
    if (strcmp(key, "value") == 0) w->value = d;
    else if (strcmp(key, "min") == 0) w->min = d;
    else if (strcmp(key, "max") == 0) w->max = d;
    else if (strcmp(key, "step") == 0) w->step = d <= 0 ? 1 : d;
    else if (strcmp(key, "width") == 0) { w->has_w = d >= 0; w->w = d >= 0 ? d : 0; }
    else if (strcmp(key, "height") == 0) { w->has_h = d >= 0; w->h = d >= 0 ? d : 0; }
    else if (strcmp(key, "min_width") == 0) w->mw = d;
    else if (strcmp(key, "min_height") == 0) w->mh = d;
    else if (strcmp(key, "max_width") == 0) w->Mw = d;
    else if (strcmp(key, "max_height") == 0) w->Mh = d;
    else if (strcmp(key, "padding") == 0)
      for (int i = 0; i < 4; i++) w->pad[i] = d;
    else if (strcmp(key, "gap") == 0) w->gap = d;
    else if (strcmp(key, "radius") == 0) w->radius = d;
    else if (strcmp(key, "font_size") == 0) w->font_size = d;
    else if (strcmp(key, "border_width") == 0) w->border_w = d;
    else if (strcmp(key, "x") == 0) { w->has_x = 1; w->x = d; }
    else if (strcmp(key, "y") == 0) { w->has_y = 1; w->y = d; }
    else if (strcmp(key, "scroll_x") == 0) w->scroll_x = d;
    else if (strcmp(key, "scroll_y") == 0) w->scroll_y = d;
    return 1;
  }

  /* ---- integers ---- */
  if (strcmp(key, "grow") == 0 || strcmp(key, "shrink") == 0 ||
      strcmp(key, "selected") == 0) {
    if (v.tag != VAL_INT) return type_fault(vm, key, "Int");
    int64_t n = v.i;
    if (strcmp(key, "grow") == 0) w->grow = (int)n;
    else if (strcmp(key, "shrink") == 0) w->shrink = (int)n;
    else {
      /* kind-dispatched selection */
      if (strcmp(w->kind, "list") == 0) {
        ((PuiTableSt *)w->st)->sel_row = (int)n;
      } else if (strcmp(w->kind, "dropdown") == 0) {
        PuiDropSt *st = (PuiDropSt *)w->st;
        st->sel = (int)n;
        if (st->sel >= 0 && st->sel < st->n) {
          free(w->text);
          w->text = pui_strdup(st->items[st->sel]);
        }
      } else if (strcmp(w->kind, "table") == 0) {
        ((PuiTableSt *)w->st)->sel_row = (int)n;
      } else if (strcmp(w->kind, "tree") == 0) {
        ((PuiTreeSt *)w->st)->sel = (int)n;
      } else if (strcmp(w->kind, "tabs") == 0) {
        PuiTabsSt *st = (PuiTabsSt *)w->st;
        st->sel = (int)n;
      } else {
        return type_fault(vm, "selected", "available on list/dropdown/table/tree/tabs"), 1;
      }
    }
    return 1;
  }

  /* ---- enums ---- */
  if (strcmp(key, "align") == 0 || strcmp(key, "justify") == 0 ||
      strcmp(key, "direction") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    const char *s = ((Str *)v.o)->bytes;
    if (strcmp(key, "align") == 0) {
      if (strcmp(s, "stretch") == 0) w->align = 0;
      else if (strcmp(s, "start") == 0) w->align = 1;
      else if (strcmp(s, "center") == 0) w->align = 2;
      else if (strcmp(s, "end") == 0) w->align = 3;
      else return type_fault(vm, "align", "start, center, end or stretch"), 1;
    } else if (strcmp(key, "justify") == 0) {
      if (strcmp(s, "start") == 0) w->justify = 0;
      else if (strcmp(s, "center") == 0) w->justify = 1;
      else if (strcmp(s, "end") == 0) w->justify = 2;
      else if (strcmp(s, "space_between") == 0) w->justify = 3;
      else return type_fault(vm, "justify", "start, center, end or space_between"), 1;
    } else { /* direction (box) */
      if (strcmp(s, "vertical") == 0) w->axis = 0;
      else if (strcmp(s, "horizontal") == 0) w->axis = 1;
      else return type_fault(vm, "direction", "vertical or horizontal"), 1;
    }
    return 1;
  }

  /* ---- colors ---- */
  if (strcmp(key, "color") == 0 || strcmp(key, "bg") == 0 ||
      strcmp(key, "border_color") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text (#hex)");
    const char *s = ((Str *)v.o)->bytes;
    PuiColor c = pui_hex(s, (PuiColor){0, 0, 0, -1});
    if (!*s) c.a = -1; /* "" clears the override */
    if (strcmp(key, "color") == 0) w->fg = c;
    else if (strcmp(key, "bg") == 0) w->bg = c;
    else w->border = c;
    return 1;
  }

  /* ---- collection properties ---- */
  if (strcmp(key, "items") == 0 &&
      (strcmp(w->kind, "dropdown") == 0 || strcmp(w->kind, "tree") == 0)) {
    if (!is_obj(v, OBJ_LIST)) return type_fault(vm, key, "List");
    List *list = (List *)v.o;
    if (strcmp(w->kind, "dropdown") == 0) {
      PuiDropSt *st = (PuiDropSt *)w->st;
      for (int i = 0; i < st->n; i++) free(st->items[i]);
      st->n = 0;
      for (int i = 0; i < list->len; i++) {
        const char *txt = NULL;
        if (is_obj(list->items[i], OBJ_STR))
          txt = ((Str *)list->items[i].o)->bytes;
        else if (is_obj(list->items[i], OBJ_MAP)) {
          Map *m = (Map *)list->items[i].o;
          for (int k = 0; k < m->cap; k++)
            if (m->state[k] == 1 && is_obj(m->keys[k], OBJ_STR) &&
                strcmp(((Str *)m->keys[k].o)->bytes, "text") == 0 &&
                is_obj(m->vals[k], OBJ_STR))
              txt = ((Str *)m->vals[k].o)->bytes;
        }
        if (!txt) continue;
        if (st->n == st->cap) {
          st->cap = st->cap ? st->cap * 2 : 8;
          st->items = (char **)realloc(st->items, (size_t)st->cap * sizeof(char *));
        }
        st->items[st->n++] = pui_strdup(txt);
      }
      /* clamp selection */
      if (st->sel >= st->n) st->sel = st->n ? 0 : -1;
      free(w->text);
      w->text = (st->sel >= 0 && st->sel < st->n) ? pui_strdup(st->items[st->sel]) : pui_strdup("");
    } else if (strcmp(w->kind, "list") == 0) {
      /* list items live in the rows-style storage below via "rows" */
      return type_fault(vm, "items", "use rows for lists (ui.set_rows)"), 1;
    } else if (strcmp(w->kind, "tree") == 0) {
      if (!pui_tree_set_items(w, list)) return type_fault(vm, "items", "List[Map]"), 1;
    } else {
      return type_fault(vm, "items", "available on dropdown and tree widgets"), 1;
    }
    return 1;
  }

  if (strcmp(key, "columns") == 0) {
    if (!is_obj(v, OBJ_LIST)) return type_fault(vm, key, "List");
    if (strcmp(w->kind, "table") != 0 && strcmp(w->kind, "list") != 0)
      return type_fault(vm, "columns", "available on table widgets"), 1;
    List *list = (List *)v.o;
    if (strcmp(w->kind, "table") != 0) {
      /* list: columns of length 1 acts as its single header */
    }
    PuiTableSt *st = (PuiTableSt *)w->st;
    int oldnc = st->ncols;
    for (int i = 0; i < st->ncols; i++) free(st->cols[i]);
    st->ncols = 0;
    for (int i = 0; i < list->len; i++) {
      if (!is_obj(list->items[i], OBJ_STR)) continue;
      if (st->ncols == st->colcap) {
        st->colcap = st->colcap ? st->colcap * 2 : 4;
        st->cols = (char **)realloc(st->cols, (size_t)st->colcap * sizeof(char *));
      }
      st->cols[st->ncols++] = pui_strdup(((Str *)list->items[i].o)->bytes);
    }
    /* re-fit existing rows to the new column count — map iteration order
       is unspecified, so "columns" may arrive after "rows" */
    for (int r = 0; r < st->nrows; r++) {
      char **old = st->rows[r];
      char **cells = (char **)calloc(st->ncols ? (size_t)st->ncols : 1,
                                     sizeof(char *));
      if (!cells) continue;
      for (int c = 0; c < oldnc && c < st->ncols; c++) cells[c] = old[c];
      for (int c = oldnc; c < st->ncols; c++) cells[c] = pui_strdup("");
      for (int c = st->ncols; c < oldnc; c++) free(old[c]);
      free(old);
      st->rows[r] = cells;
    }
    return 1;
  }

  if (strcmp(key, "rows") == 0 || strcmp(key, "items") == 0) {
    if (!is_obj(v, OBJ_LIST)) return type_fault(vm, key, "List");
    if (strcmp(w->kind, "table") != 0 && strcmp(w->kind, "list") != 0)
      return type_fault(vm, "rows", "available on table and list widgets"), 1;
    List *list = (List *)v.o;
    PuiTableSt *st = (PuiTableSt *)w->st;
    /* Map iteration order is unspecified: "rows" may arrive before
       "columns". Grow the column count to the widest input row with
       placeholder headers so no cell is ever dropped; a later "columns"
       prop refits the arrays in place. */
    int want = 0;
    for (int r = 0; r < list->len; r++) {
      Value cellv = list->items[r];
      if (is_obj(cellv, OBJ_LIST)) {
        int wl = ((List *)cellv.o)->len;
        if (wl > want) want = wl;
      } else if (is_obj(cellv, OBJ_STR)) {
        if (want < 1) want = 1;
      }
    }
    if (want < 1) want = 1;
    if (st->ncols < want) {
      if (st->colcap < want) {
        st->colcap = want < 4 ? 4 : want;
        st->cols = (char **)realloc(st->cols, (size_t)st->colcap * sizeof(char *));
      }
      for (int i = st->ncols; i < want; i++) st->cols[i] = pui_strdup("");
      st->ncols = want;
    }
    int oldnc = st->ncols;
    for (int r = 0; r < st->nrows; r++) {
      for (int c = 0; c < oldnc; c++) free(st->rows[r][c]);
      free(st->rows[r]);
    }
    free(st->rows);
    st->rows = NULL;
    st->nrows = 0;
    int ncols = st->ncols;
    for (int r = 0; r < list->len; r++) {
      Value cellv = list->items[r];
      char **cells = (char **)calloc((size_t)ncols, sizeof(char *));
      if (!cells) break;
      if (is_obj(cellv, OBJ_LIST)) {
        List *row = (List *)cellv.o;
        for (int c = 0; c < ncols; c++) {
          if (c < row->len) {
            Buf b;
            buf_init(&b);
            value_to_text(vm, row->items[c], &b);
            cells[c] = pui_strndup(b.data ? b.data : "", b.len);
            buf_free(&b);
          } else {
            cells[c] = pui_strdup("");
          }
        }
      } else if (is_obj(cellv, OBJ_STR)) {
        /* list widgets also accept a flat List[Text] */
        for (int c = 0; c < ncols; c++)
          cells[c] = c == 0 ? pui_strdup(((Str *)cellv.o)->bytes) : pui_strdup("");
      } else {
        for (int c = 0; c < ncols; c++) cells[c] = pui_strdup("");
      }
      if (st->nrows == st->rowcap) {
        st->rowcap = st->rowcap ? st->rowcap * 2 : 16;
        st->rows = (char ***)realloc(st->rows, (size_t)st->rowcap * sizeof(char **));
      }
      st->rows[st->nrows++] = cells;
    }
    if (st->sel_row >= st->nrows) st->sel_row = -1;
    return 1;
  }

  return 0; /* unknown key */
}

/* ================= property get ================= */

static void list_push_text(VM *vm, List *l, const char *s) {
  Str *s2 = str_new(vm, s ? s : "", s ? (int)strlen(s) : 0);
  vm_push(vm, val_obj((Obj *)s2));
  list_push_value(vm, l, val_obj((Obj *)s2));
  vm_pop(vm);
}

static int get_prop_widget(PuiApp *a, PuiWidget *w, const char *key, Value *out,
                          VM *vm) {
  (void)a;
  if (strcmp(key, "kind") == 0) {
    Str *s = str_new(vm, w->kind, (int)strlen(w->kind));
    *out = val_obj((Obj *)s);
    return 1;
  }
  if (strcmp(key, "text") == 0 || strcmp(key, "placeholder") == 0) {
    const char *s = strcmp(key, "text") == 0 ? w->text : w->placeholder;
    Str *o = str_new(vm, s ? s : "", s ? (int)strlen(s) : 0);
    *out = val_obj((Obj *)o);
    return 1;
  }
  if (strcmp(key, "visible") == 0 || strcmp(key, "enabled") == 0 ||
      strcmp(key, "checked") == 0 || strcmp(key, "focusable") == 0 ||
      strcmp(key, "hovered") == 0 || strcmp(key, "focused") == 0 ||
      strcmp(key, "wrap") == 0 || strcmp(key, "absolute") == 0) {
    int b = 0;
    if (strcmp(key, "visible") == 0) b = w->visible;
    else if (strcmp(key, "enabled") == 0) b = w->enabled;
    else if (strcmp(key, "checked") == 0) b = w->checked;
    else if (strcmp(key, "focusable") == 0) b = w->focusable;
    else if (strcmp(key, "hovered") == 0) b = w->hovered;
    else if (strcmp(key, "focused") == 0) b = a->focus == w->id;
    else if (strcmp(key, "wrap") == 0) b = w->wrap;
    else b = w->absolute;
    *out = val_bool(b);
    return 1;
  }
  if (strcmp(key, "value") == 0 || strcmp(key, "min") == 0 ||
      strcmp(key, "max") == 0 || strcmp(key, "x") == 0 ||
      strcmp(key, "y") == 0 || strcmp(key, "width") == 0 ||
      strcmp(key, "height") == 0 || strcmp(key, "scroll_x") == 0 ||
      strcmp(key, "scroll_y") == 0 || strcmp(key, "content_width") == 0 ||
      strcmp(key, "content_height") == 0 || strcmp(key, "font_size") == 0 ||
      strcmp(key, "radius") == 0 || strcmp(key, "gap") == 0 ||
      strcmp(key, "border_width") == 0 || strcmp(key, "step") == 0 ||
      strcmp(key, "padding") == 0) {
    double d = 0;
    if (strcmp(key, "value") == 0) d = w->value;
    else if (strcmp(key, "min") == 0) d = w->min < 0 ? 0 : w->min;
    else if (strcmp(key, "max") == 0) d = w->max < 0 ? 100 : w->max;
    else if (strcmp(key, "x") == 0) d = w->ax;
    else if (strcmp(key, "y") == 0) d = w->ay;
    else if (strcmp(key, "width") == 0) d = w->w;
    else if (strcmp(key, "height") == 0) d = w->h;
    else if (strcmp(key, "scroll_x") == 0) d = w->scroll_x;
    else if (strcmp(key, "scroll_y") == 0) d = w->scroll_y;
    else if (strcmp(key, "content_width") == 0) d = w->content_w;
    else if (strcmp(key, "content_height") == 0) d = w->content_h;
    else if (strcmp(key, "font_size") == 0) d = w->font_size;
    else if (strcmp(key, "radius") == 0) d = w->radius;
    else if (strcmp(key, "gap") == 0) d = w->gap;
    else if (strcmp(key, "border_width") == 0) d = w->border_w;
    else if (strcmp(key, "step") == 0) d = w->step;
    else d = w->pad[0]; /* padding: top edge (uniform in practice) */
    *out = val_num(d);
    return 1;
  }
  if (strcmp(key, "selected") == 0) {
    int64_t n = -1;
    if (strcmp(w->kind, "list") == 0) n = ((PuiTableSt *)w->st)->sel_row;
    else if (strcmp(w->kind, "dropdown") == 0) n = ((PuiDropSt *)w->st)->sel;
    else if (strcmp(w->kind, "table") == 0) n = ((PuiTableSt *)w->st)->sel_row;
    else if (strcmp(w->kind, "tree") == 0) n = ((PuiTreeSt *)w->st)->sel;
    else if (strcmp(w->kind, "tabs") == 0) n = ((PuiTabsSt *)w->st)->sel;
    else {
      vm_raise_msg(vm, "fault",
                   "ui_get: 'selected' not available on %s widgets", w->kind);
      return 1;
    }
    *out = val_int(n);
    return 1;
  }
  if (strcmp(key, "items") == 0) {
    if (strcmp(w->kind, "dropdown") == 0) {
      PuiDropSt *st = (PuiDropSt *)w->st;
      List *l = list_new(vm, st->n);
      vm_push(vm, val_obj((Obj *)l));
      for (int i = 0; i < st->n; i++) list_push_text(vm, l, st->items[i]);
      vm_pop(vm);
      *out = val_obj((Obj *)l);
      return 1;
    }
    if (strcmp(w->kind, "list") == 0 || strcmp(w->kind, "table") == 0) {
      PuiTableSt *st = (PuiTableSt *)w->st;
      List *l = list_new(vm, st->nrows);
      vm_push(vm, val_obj((Obj *)l));
      for (int r = 0; r < st->nrows; r++) {
        List *row = list_new(vm, st->ncols);
        vm_push(vm, val_obj((Obj *)row));
        for (int c = 0; c < st->ncols; c++) list_push_text(vm, row, st->rows[r][c]);
        list_push_value(vm, l, val_obj((Obj *)row));
        vm_pop(vm);
      }
      vm_pop(vm);
      *out = val_obj((Obj *)l);
      return 1;
    }
    vm_raise_msg(vm, "fault", "ui_get: 'items' not available on %s widgets", w->kind);
    return 1;
  }
  return 0;
}

/* ================= app-level properties ================= */

static int set_prop_app(PuiApp *a, const char *key, Value v, VM *vm) {
  if (strcmp(key, "title") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    const char *s = ((Str *)v.o)->bytes;
    free(a->title);
    a->title = pui_strdup(s);
    SDL_SetWindowTitle(a->win, s);
    return 1;
  }
  if (strcmp(key, "theme") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    const char *s = ((Str *)v.o)->bytes;
    if (strcmp(s, "dark") == 0) pui_theme_default(&a->theme, 1);
    else if (strcmp(s, "light") == 0) pui_theme_default(&a->theme, 0);
    else return type_fault(vm, "theme", "light or dark"), 1;
    apply_overrides(a);
    return 1;
  }
  if (strcmp(key, "theme_colors") == 0) {
    if (!is_obj(v, OBJ_MAP)) return type_fault(vm, key, "Map");
    Map *m = (Map *)v.o;
    /* replacing the override set frees the previous key strings */
    for (int i = 0; i < a->nov; i++) {
      free(a->ov_key[i]);
      a->ov_key[i] = NULL;
    }
    a->nov = 0;
    for (int i = 0; i < m->cap; i++) {
      if (m->state[i] != 1) continue;
      if (!is_obj(m->keys[i], OBJ_STR) || !is_obj(m->vals[i], OBJ_STR)) continue;
      const char *k = ((Str *)m->keys[i].o)->bytes;
      PuiColor *f = theme_field(&a->theme, k);
      if (!f) {
        vm_raise_msg(vm, "fault", "ui_set: unknown theme color '%s'", k);
        return 1;
      }
      if (a->nov < 32) {
        a->ov_key[a->nov] = pui_strdup(k);
        a->ov_val[a->nov] = pui_hex(((Str *)m->vals[i].o)->bytes, *f);
        a->nov++;
      }
    }
    apply_overrides(a);
    return 1;
  }
  if (strcmp(key, "direction") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    const char *s = ((Str *)v.o)->bytes;
    if (strcmp(s, "rtl") == 0) a->rtl = 1;
    else if (strcmp(s, "ltr") == 0) a->rtl = 0;
    else return type_fault(vm, "direction", "ltr or rtl"), 1;
    return 1;
  }
  if (strcmp(key, "font") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text");
    pui_font_add(a, ((Str *)v.o)->bytes);
    return 1;
  }
  if (strcmp(key, "font_size") == 0) {
    if (v.tag != VAL_NUM && v.tag != VAL_INT) return type_fault(vm, key, "Num");
    double d = v.tag == VAL_NUM ? v.n : (double)v.i;
    if (d < 6) d = 6;
    if (d > 160) d = 160;
    a->theme.font_size = d;
    return 1;
  }
  if (strcmp(key, "bg") == 0) {
    if (!is_obj(v, OBJ_STR)) return type_fault(vm, key, "Text (#hex)");
    a->theme.bg = pui_hex(((Str *)v.o)->bytes, a->theme.bg);
    return 1;
  }
  if (strcmp(key, "width") == 0 || strcmp(key, "height") == 0) {
    if (v.tag != VAL_NUM && v.tag != VAL_INT) return type_fault(vm, key, "Num");
    int d = (int)(v.tag == VAL_NUM ? v.n : (double)v.i);
    if (d < 40) d = 40;
    if (strcmp(key, "width") == 0) a->win_w = d; else a->win_h = d;
    SDL_SetWindowSize(a->win, a->win_w, a->win_h);
    SDL_RenderSetLogicalSize(a->ren, a->win_w, a->win_h);
    return 1;
  }
  return 0;
}

static int get_prop_app(PuiApp *a, const char *key, Value *out, VM *vm) {
  if (strcmp(key, "title") == 0) {
    Str *s = str_new(vm, a->title ? a->title : "", a->title ? (int)strlen(a->title) : 0);
    *out = val_obj((Obj *)s);
    return 1;
  }
  if (strcmp(key, "theme") == 0) {
    Str *s = str_new(vm, a->theme.dark ? "dark" : "light", a->theme.dark ? 4 : 5);
    *out = val_obj((Obj *)s);
    return 1;
  }
  if (strcmp(key, "direction") == 0) {
    Str *s = str_new(vm, a->rtl ? "rtl" : "ltr", 3);
    *out = val_obj((Obj *)s);
    return 1;
  }
  if (strcmp(key, "width") == 0) { *out = val_int(a->win_w); return 1; }
  if (strcmp(key, "height") == 0) { *out = val_int(a->win_h); return 1; }
  if (strcmp(key, "scale") == 0) { *out = val_num(a->dpi); return 1; }
  if (strcmp(key, "running") == 0) { *out = val_bool(a->running); return 1; }
  if (strcmp(key, "focused") == 0) { *out = val_int(a->focus); return 1; }
  if (strcmp(key, "font_size") == 0) { *out = val_num(a->theme.font_size); return 1; }
  if (strcmp(key, "mouse_x") == 0) { *out = val_int(a->mouse_x); return 1; }
  if (strcmp(key, "mouse_y") == 0) { *out = val_int(a->mouse_y); return 1; }
  if (strcmp(key, "mouse_down") == 0) { *out = val_bool(a->mouse_down); return 1; }
  (void)vm;
  return 0;
}

/* ================= dispatch ================= */

int pui_widget_set_num(PuiWidget *w, const char *key, double v) {
  if (!w) return 0;
  if (strcmp(key, "value") == 0) w->value = v;
  else if (strcmp(key, "width") == 0) { w->has_w = v >= 0; w->w = v >= 0 ? v : 0; }
  else if (strcmp(key, "height") == 0) { w->has_h = v >= 0; w->h = v >= 0 ? v : 0; }
  else if (strcmp(key, "font_size") == 0) w->font_size = v;
  else if (strcmp(key, "radius") == 0) w->radius = v;
  else if (strcmp(key, "padding") == 0) { for (int i = 0; i < 4; i++) w->pad[i] = v; }
  else if (strcmp(key, "gap") == 0) w->gap = v;
  else if (strcmp(key, "x") == 0) { w->has_x = 1; w->x = v; }
  else if (strcmp(key, "y") == 0) { w->has_y = 1; w->y = v; }
  else if (strcmp(key, "scroll_x") == 0) w->scroll_x = v;
  else if (strcmp(key, "scroll_y") == 0) w->scroll_y = v;
  else if (strcmp(key, "min") == 0) w->min = v;
  else if (strcmp(key, "max") == 0) w->max = v;
  else return 0;
  return 1;
}

int pui_widget_set(PuiApp *a, PuiWidget *w, const char *key, Value v, VM *vm) {
  if (!w) return set_prop_app(a, key, v, vm);
  return set_prop_widget(a, w, key, v, vm);
}

int pui_widget_get(PuiApp *a, PuiWidget *w, const char *key, Value *out,
                   VM *vm) {
  if (!w) return get_prop_app(a, key, out, vm);
  return get_prop_widget(a, w, key, out, vm);
}
