#ifndef PUI_H
#define PUI_H
/* POORIA UI — native GUI layer.
 *
 * A retained-mode widget toolkit drawn on SDL2, with FreeType glyph
 * rasterization, HarfBuzz shaping and FriBidi bidi reordering. This
 * header is the contract between the pui_*.c translation units; the
 * POORIA-facing surface is the registry in pui_native.c plus the
 * wrapper module src/ui.pooria.
 *
 * HANDLES
 *   POORIA sees only Int handles: an app handle from ui_app() and
 *   widget handles from ui_add(). Handles are 1-based, allocated from a
 *   monotonic counter and tombstoned on release, so a stale handle is
 *   always rejected with a catchable "fault" instead of hitting freed
 *   memory (the same discipline as the ecosystem native API).
 *
 * COORDINATES
 *   All geometry is in logical points (window coordinates). The
 *   renderer maps them to pixels through SDL_RenderSetLogicalSize, and
 *   text rasterizes at `size * dpi_scale`.
 *
 * EVENT MODEL
 *   ui_pump() drains SDL events + framework events into a C queue, then
 *   converts the queue into a POORIA List[Map]. The POORIA program owns
 *   the loop:  while ui.running(app) do ... ui.pump(app) ... ui.render(app) ... end
 *
 * GC
 *   Natives allocate POORIA values (event maps, access trees, ...).
 *   Fresh objects are parked with vm_push()/vm_pop() while further
 *   allocations happen. Widget state is plain C memory owned by the
 *   app; POORIA never sees a raw pointer.
 */
#include <stdint.h>
#include <stddef.h>

#include "value.h"
#include "vm.h"
#include "common.h"

#include <SDL.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <fribidi.h>

#define PUI_VERSION "0.1.0"

/* Unbounded layout constraint. */
#define PUI_INF (1e30)

typedef struct PuiApp PuiApp;
typedef struct PuiWidget PuiWidget;

/* ---- colors ------------------------------------------------------------ */
typedef struct {
  float r, g, b, a; /* 0..1 */
} PuiColor;

/* ---- theme ------------------------------------------------------------- */
typedef struct {
  PuiColor bg, panel, panel_alt, text, text_dim, accent, accent_fg, border,
      input_bg, hover, pressed, selection, overlay, danger, success, warning,
      shadow;
  double font_size; /* default widget font, logical px */
  double radius;    /* default corner radius */
  double gap;       /* default box gap */
  double padding;   /* default widget padding */
  int dark;
} PuiTheme;

/* ---- events ------------------------------------------------------------ */
enum {
  PUI_EV_CLOSE = 1, PUI_EV_RESIZE, PUI_EV_CLICK, PUI_EV_DBLCLICK,
  PUI_EV_INPUT, PUI_EV_CHANGE, PUI_EV_TOGGLE, PUI_EV_SELECT, PUI_EV_EXPAND,
  PUI_EV_SORT, PUI_EV_MENU, PUI_EV_KEY, PUI_EV_TEXT, PUI_EV_WHEEL,
  PUI_EV_FOCUS, PUI_EV_ANIM, PUI_EV_DROP, PUI_EV_MOVE
};

typedef struct PuiEv {
  int type;
  int widget;
  int i1, i2, i3;   /* indices, buttons, modifiers */
  double d1;         /* values (slider position etc.) */
  char *s1;          /* owned text (key name, path, ...) */
  int has_xy, x, y;
  int down;
  struct PuiEv *next;
} PuiEv;

/* ---- animations -------------------------------------------------------- */
typedef struct PuiAnim {
  int id;
  int widget;
  char *key;         /* numeric property being animated */
  double from, to;
  uint32_t start_ms, dur_ms;
  int easing;        /* PUI_EASE_* */
  int done;
  struct PuiAnim *next;
} PuiAnim;

enum { PUI_EASE_LINEAR, PUI_EASE_IN, PUI_EASE_OUT, PUI_EASE_INOUT };

/* ---- fonts / text ------------------------------------------------------ */
typedef struct {
  char *path;
  FT_Face face;
  int loaded;
  int px_size;        /* current FT pixel size, -1 = unset */
  hb_face_t *hb;
  hb_font_t *hbfont;
} PuiFontFace;

typedef struct {
  int face;      /* font index */
  int size_px;
  int page;      /* atlas page */
  SDL_Rect rect; /* location in page */
  int bl, bt;    /* FreeType bitmap_left / bitmap_top */
  int used;
  uint64_t gen;
} PuiGlyphSlot;

typedef struct {
  SDL_Texture *tex;
  int w, h;
  int sx, sy, sh; /* shelf packer: cursor x, shelf y, shelf height */
} PuiAtlasPage;

/* One shaped run: glyphs in visual order, positions baseline-relative. */
typedef struct {
  int n;
  uint32_t *gid;
  int *fc;          /* font index per glyph (fallback across faces) */
  float *ox, *oy;   /* ox: pen offset, oy: baseline→top (y down positive) */
  int *bw, *bh;     /* rasterized bitmap size */
  float *adv;       /* per-glyph advance (for caret math) */
  int *cl;          /* byte offset of the glyph's cluster in the source */
  float width;      /* total advance */
  int off;          /* byte offset of this line in the source text */
  float ascent, descent; /* line metrics (positive descent) */
} PuiShapedLine;

typedef struct {
  int nl;
  PuiShapedLine *lines;
  float line_h;
  float width;   /* max line width */
  float height;  /* total */
  int size_px;   /* rasterization size */
  int face;      /* dominant face (metrics) */
} PuiShaped;

/* ---- canvas ops -------------------------------------------------------- */
enum {
  PUI_OP_RECT = 1, PUI_OP_LINE, PUI_OP_CIRCLE, PUI_OP_TEXT, PUI_OP_POLY,
  PUI_OP_POLYLINE, PUI_OP_IMAGE, PUI_OP_CLIP, PUI_OP_UNCLIP
};

typedef struct {
  int op;
  double x, y, w, h, r, x2, y2, lw, size;
  PuiColor fill, stroke;
  int has_fill, has_stroke;
  int align;        /* 0 start, 1 center, 2 end */
  char *text;       /* TEXT / IMAGE payload (owned) */
  float *pts;       /* POLY / POLYLINE points (owned), 2 per vertex */
  int npts;
  SDL_Texture *tex; /* IMAGE: lazily loaded, owned */
  int tw, th;
  int load_failed;  /* IMAGE: decode attempted and failed; do not retry */
} PuiCanvasOp;

/* ---- kind-specific state ----------------------------------------------- */
typedef struct { int caret, anchor; int password, readonly; uint32_t blink; } PuiInputSt;
typedef struct { char **items; int n, cap; int sel; } PuiDropSt; /* popup child id in w->popup */
typedef struct { int sel; } PuiListSt;
typedef struct {
  char **cols; int ncols, colcap;
  char ***rows;  /* rows[r][c] */ int nrows, rowcap;
  int sel_row, sel_col;
} PuiTableSt;
typedef struct {
  int *id;          /* item ids, preorder */
  char **text;
  int8_t *depth;
  uint8_t *expanded;
  int *parent;
  uint8_t *has_kids;
  int n, cap;
  int sel;          /* selected item id (0 = none) */
  int *vis;         /* visible row item indices (into arrays), rebuilt on layout */
  int nvis, viscap;
} PuiTreeSt;
typedef struct { int sel; } PuiTabsSt;
typedef struct { PuiCanvasOp *ops; int n, cap; } PuiCanvasSt;
typedef struct { SDL_Texture *tex; int iw, ih; } PuiImageSt;
typedef struct { int sep; } PuiMenuSt;           /* menuitem: separator flag */

/* ---- widget ------------------------------------------------------------ */
typedef struct PuiWidget {
  int id;
  PuiApp *app;
  PuiWidget *parent;
  PuiWidget *first_child, *last_child;
  PuiWidget *next;              /* next sibling */
  const char *kind;             /* static string, see pui_kinds */

  /* arranged geometry, relative to parent content origin */
  double x, y, w, h;
  int axis;                    /* 0 vertical, 1 horizontal (boxes) */
  double px, py, pw, ph;       /* popup rect (menus), absolute window coords */
  double ax, ay;                /* absolute (window) position, set by arrange */
  double mw, mh, Mw, Mh;        /* min/max, -1 = unset */
  double des_w, des_h;          /* last measure */
  int grow, shrink;
  int absolute;                 /* positioned manually, skipped by flow */
  int has_x, has_y, has_w, has_h;
  int align;                    /* 0 stretch 1 start 2 center 3 end */
  int justify;                  /* 0 start 1 center 2 end 3 space_between */
  double pad[4];                /* t r b l; -1 = theme */
  double gap;                   /* -1 = theme */
  int visible, enabled;
  int focusable;
  int clip;                     /* clip drawing of children */
  int overlay;                  /* drawn/hit-tested in the overlay pass */
  int wrap;                     /* label: wrap text at the available width */

  /* appearance overrides; a<0 means unset */
  PuiColor bg, fg, border;
  double radius, font_size, border_w;
  int bold;                     /* -1 unset, 0 no, 1 yes */
  int rtl;                      /* -1 inherit, 0 ltr, 1 rtl */

  char *text;                   /* owned; label/button/value/menu title */
  char *placeholder;
  double value, min, max;       /* slider/progress; min<0 → 0, max<0 → 100 */
  double step;                  /* slider keyboard step, default 1 */
  int checked;

  int hovered, pressed;
  int hover_row;               /* list/table/tree: row under the cursor */
  double scroll_x, scroll_y;    /* scroll kind + internal popups */
  double content_w, content_h;  /* measured content of scrollables */

  int popup;                    /* child widget id used as open popup (dropdown) */

  void *st;                     /* kind-specific state, see PuiXxxSt */
} PuiWidget;

/* ---- app --------------------------------------------------------------- */
struct PuiApp {
  int id;                       /* handle (also the object-table slot) */
  SDL_Window *win;
  SDL_Renderer *ren;
  int win_w, win_h;             /* logical points */
  float dpi;                    /* pixels per point */
  int running;
  PuiWidget *root;

  PuiTheme theme;
  int rtl;                      /* app base direction */
  int nov;                      /* theme color overrides applied on switch */
  char *ov_key[32];
  PuiColor ov_val[32];

  /* fonts */
  PuiFontFace *fonts; int nfonts, caps_fonts;
  PuiAtlasPage pages[8]; int npages;
  PuiGlyphSlot *glyphs; int nglyphs, capglyphs; uint64_t gen_counter;
  void *glyph_cache;   /* PuiGlyphCache* */
  void *shape_cache;   /* PuiShapeCache* */

  /* focus / pointer */
  int focus;                    /* widget id, 0 = none */
  int hover;                    /* widget id under cursor */
  int mouse_x, mouse_y;
  int mouse_down;
  int press;                    /* widget id currently pressed */
  int press_btn;
  uint32_t last_click_t; int last_click_w, last_click_x, last_click_y;
  uint32_t drag_t;              /* slider/scrollbar drag target */

  /* event queue (C side) */
  PuiEv *ev_head, *ev_tail;

  /* menus / overlays */
  int open_chain[8]; int nopen;  /* menu widget ids, outermost first */
  int modal;                    /* >0: interaction restricted to overlay subtree */

  /* animations */
  PuiAnim *anim_head, *anim_tail;
  int anim_seq;
  uint32_t last_ticks;

  int smoke_left;               /* POORIA_UI_SMOKE_FRAMES countdown, <0 off */
  int screenshot_flag;
  char *title;
};

/* ---- object table (handles) -------------------------------------------- */
enum { PUI_OBJ_NONE = 0, PUI_OBJ_APP, PUI_OBJ_WIDGET };

void *pui_obj(int handle, int type);        /* validated lookup or NULL */
int pui_handle_alive(int handle);           /* 1 if an app/widget handle is live */
PuiApp *pui_app_of(int handle);
PuiWidget *pui_widget_of(int handle);
int pui_handle_of_app(PuiApp *a);
int pui_handle_of_widget(PuiWidget *w);
int pui_register_obj(int type, void *ptr);
void pui_release_handle(int handle);

/* ---- small utilities --------------------------------------------------- */
PuiColor pui_rgba(float r, float g, float b, float a);
PuiColor pui_hex(const char *s, PuiColor fallback);   /* "#rgb" "#rrggbb" "#rrggbbaa" */
int pui_color_eq(PuiColor a, PuiColor b);
char *pui_strdup(const char *s);
char *pui_strndup(const char *s, size_t n);
uint64_t pui_hash(const void *data, size_t n);
uint32_t pui_now(void);

/* UTF-8 helpers (byte offsets into a buffer). */
int pui_utf8_len(unsigned char c);
int pui_utf8_prev(const char *s, int off);   /* previous boundary < off */
int pui_utf8_next(const char *s, int len, int off);
uint32_t pui_utf8_at(const char *s, int len, int off, int *adv);

/* ---- text stack (pui_text.c) ------------------------------------------- */
void pui_text_init(PuiApp *a);                    /* discover fonts */
int pui_text_ready(PuiApp *a);                    /* at least one face */
void pui_text_free(PuiApp *a);
void pui_font_add(PuiApp *a, const char *path);   /* install as primary */
void pui_text_reset(PuiApp *a);                   /* drop shaped cache */
PuiShaped *pui_shape(PuiApp *a, const char *text, int len, int size_px,
                     int wrap_w);                 /* wrap_w<=0: no wrap */
void pui_shaped_free(PuiShaped *s);               /* only for non-cached */
double pui_text_width(PuiApp *a, const char *text, int len, int size_px);
/* Draw shaped text; x,y = top-left of the first line box. */
void pui_draw_shaped(PuiApp *a, const PuiShaped *s, double x, double y,
                     double w, int align, PuiColor color, const SDL_Rect *clip,
                     int bold);
/* Convert a point inside shaped text to a logical code-point byte offset. */
int pui_hit_text(PuiApp *a, const PuiShaped *s, double x0, double px);
PuiGlyphSlot *pui_glyph_slot(PuiApp *a, int face, uint32_t gid, int size_px);
/* Line metrics for a face at size; returns ascent (positive). */
void pui_font_metrics(PuiApp *a, int size_px, double *ascent, double *descent,
                      double *line_h);

/* ---- layout (pui_layout.c) --------------------------------------------- */
void pui_measure(PuiApp *a, PuiWidget *w, double avail_w, double avail_h);
void pui_arrange(PuiApp *a, PuiWidget *w, double x, double y, double wdt,
                 double hgt);
void pui_layout(PuiApp *a);   /* measure+arrange root to the window */
double pui_pad_l(PuiWidget *w);
double pui_pad_t(PuiWidget *w);
double pui_pad_r(PuiWidget *w);
double pui_pad_b(PuiWidget *w);
double pui_gap(PuiWidget *w);
double pui_font_size(PuiWidget *w);
/* Scrollbar geometry for scrollables (shared by draw + input). */
int pui_scrollbar(PuiApp *a, PuiWidget *w, SDL_Rect *track, SDL_Rect *thumb);

/* ---- drawing (pui_draw.c) ---------------------------------------------- */
void pui_theme_default(PuiTheme *t, int dark);
void pui_render_frame(PuiApp *a);
void pui_draw_widget(PuiApp *a, PuiWidget *w);
void pui_collect_overlays(PuiWidget *w, PuiWidget **out, int *n, int max);
PuiColor pui_widget_bg(PuiWidget *w);
PuiColor pui_widget_fg(PuiWidget *w);
PuiColor pui_widget_border(PuiWidget *w);
double pui_widget_radius(PuiWidget *w);
double pui_widget_font(PuiWidget *w);
void pui_rounded_rect(PuiApp *a, SDL_Rect r, double radius, PuiColor c);
void pui_fill_rect(PuiApp *a, SDL_Rect r, PuiColor c);
void pui_stroke_rect(PuiApp *a, SDL_Rect r, double radius, double lw, PuiColor c);
void pui_line(PuiApp *a, double x1, double y1, double x2, double y2, double lw,
              PuiColor c);
void pui_circle(PuiApp *a, double cx, double cy, double r, PuiColor fill,
                PuiColor stroke, double lw);
void pui_draw_canvas(PuiApp *a, PuiWidget *w);
void pui_draw_menu_popup(PuiApp *a, PuiWidget *menu);
int pui_screenshot(PuiApp *a, const char *path);

/* ---- widgets: tree, properties, state (pui_widget.c) -------------------- */
int pui_kind_valid(const char *kind);
PuiWidget *pui_widget_new(PuiApp *a, PuiWidget *parent, const char *kind);
void pui_widget_destroy(PuiWidget *w);
void pui_widget_remove(PuiWidget *w);           /* detach + destroy subtree */
PuiWidget *pui_child_by_id(PuiWidget *parent, int id);
PuiWidget *next_sibling(PuiWidget *w, PuiWidget *c);
PuiWidget *prev_sibling(PuiWidget *w, PuiWidget *c);
int pui_widget_set(PuiApp *a, PuiWidget *w, const char *key, Value v, VM *vm);
int pui_widget_get(PuiApp *a, PuiWidget *w, const char *key, Value *out,
                   VM *vm);
/* Set a numeric property without a VM (animations, internal state). */
int pui_widget_set_num(PuiWidget *w, const char *key, double v);
const char *pui_kind_of(PuiWidget *w);
int pui_is_interactive(PuiWidget *w);
int pui_is_focusable(PuiWidget *w);
/* input editing, shared with the event loop */
void pui_input_insert(PuiApp *a, PuiWidget *w, const char *utf8, int len);
void pui_input_delete(PuiWidget *w, int from, int to);
/* tree helpers */
void pui_tree_clear(PuiTreeSt *t);
int pui_tree_set_items(PuiWidget *w, List *items);
void pui_tree_rebuild_vis(PuiWidget *w);
/* canvas */
int pui_canvas_set_ops(PuiWidget *w, List *ops);
/* menus */
int pui_menu_open(PuiApp *a, PuiWidget *menu);   /* returns 0 ok */
void pui_menu_close_all(PuiApp *a);
PuiWidget *pui_menu_item_at(PuiApp *a, PuiWidget *menu, int mx, int my,
                            int *out_row);
PuiWidget *pui_menubar_find(PuiWidget *root);
double pui_menu_rowh(PuiApp *a);

/* ---- events / loop (pui_app.c) ----------------------------------------- */
PuiApp *pui_app_create(VM *vm, const char *title, int w, int h);
void pui_app_destroy(PuiApp *a);
void pui_access_build(VM *vm, PuiApp *a, PuiWidget *w, List *out);
void pui_ev_push(PuiApp *a, int type, int widget);
void pui_ev_push_xy(PuiApp *a, int type, int widget, int x, int y);
void pui_ev_push_key(PuiApp *a, int type, int widget, const char *key, int mods,
                     int down);
void pui_ev_push_text(PuiApp *a, int widget, const char *text);
void pui_ev_free(PuiEv *e);
int pui_pump(PuiApp *a, VM *vm, Value *out_list);   /* builds the POORIA list */
void pui_set_focus(PuiApp *a, int widget);
void pui_focus_next(PuiApp *a, int backwards);
PuiWidget *pui_hit(PuiApp *a, int x, int y);
void pui_anim_tick(PuiApp *a);
void pui_queue_anim_done(PuiApp *a, PuiAnim *an);
/* Low-level pump used by the modal dialogs: processes OS events into
 * the C event queue (no POORIA conversion). */
void pui_pump_events(PuiApp *a);
void pui_inject_event(PuiApp *a, const SDL_Event *e); /* synthetic input (tests) */
/* Detach and return the pending C event queue (caller frees). */
PuiEv *pui_ev_take(PuiApp *a);

/* ---- dialogs (pui_dialog.c) -------------------------------------------- */
int pui_message_dialog(PuiApp *a, const char *title, const char *msg,
                       List *buttons);          /* returns button index */
char *pui_file_dialog(PuiApp *a, int mode, const char *title,
                      const char *start_dir, List *filters); /* "" = cancel */

/* ---- native registry (pui_native.c) ------------------------------------ */
const NativeEntry *pui_native_find(const char *name);

/* Argument helpers shared by the natives. On failure they raise a
 * catchable "fault" and return a zero value; callers bail with
 * `if (vm->has_error) return val_nil();`. */
const char *pui_arg_text(VM *vm, Value *args, int argc, int i, const char *fn);
int64_t pui_arg_int(VM *vm, Value *args, int argc, int i, const char *fn);
double pui_arg_num(VM *vm, Value *args, int argc, int i, const char *fn);
List *pui_arg_list(VM *vm, Value *args, int argc, int i, const char *fn);
Map *pui_arg_map(VM *vm, Value *args, int argc, int i, const char *fn);
/* map helpers with GC rooting */
void pui_mput_str(VM *vm, Map *m, const char *key, Value v);
void pui_mput_int(VM *vm, Map *m, const char *key, int64_t v);
void pui_mput_num(VM *vm, Map *m, const char *key, double v);
void pui_mput_bool(VM *vm, Map *m, const char *key, int v);

#endif /* PUI_H */
