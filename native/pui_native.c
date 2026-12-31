/* pui_native.c — POORIA-facing natives: object table, argument
 * validation, value helpers and the registry that natives.c consults
 * through pui_native_find().
 *
 * Every native follows the runtime contract: validate arguments (raise a
 * catchable "fault" on mismatch), never leak raw pointers, root fresh
 * POORIA values with vm_push()/vm_pop() while building containers.
 */
#include "pui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================= object table ================= */
/* Handles are monotonic (never reused), so a stale handle can never alias
 * a newer object. They are stored in an open-addressing hash table whose
 * entries are reclaimed on release: memory follows the number of LIVE
 * objects, not the number of widgets ever created (a long-running app
 * that rebuilds its lists would otherwise grow the table forever). */

typedef struct {
  int handle;   /* 0 = never used, -1 = tombstone */
  int type;     /* PUI_OBJ_* */
  void *ptr;
} PuiObjSlot;

static PuiObjSlot *g_objs = NULL;
static int g_objcap = 0;   /* slots, power of two */
static int g_objlive = 0;  /* live entries */
static int g_objused = 0;  /* live + tombstones */
static int g_next_handle = 1;

static uint32_t obj_hash(int h) {
  uint32_t x = (uint32_t)h;
  x ^= x >> 16; x *= 0x7feb352dU;
  x ^= x >> 15; x *= 0x846ca68bU;
  x ^= x >> 16;
  return x;
}

static int obj_rehash(int newcap) {
  PuiObjSlot *old = g_objs;
  int oldcap = g_objcap;
  PuiObjSlot *n = (PuiObjSlot *)calloc((size_t)newcap, sizeof(PuiObjSlot));
  if (!n) return 0;
  g_objs = n;
  g_objcap = newcap;
  g_objused = g_objlive;
  for (int i = 0; i < oldcap; i++) {
    if (old[i].handle <= 0) continue;
    uint32_t j = obj_hash(old[i].handle) & (uint32_t)(newcap - 1);
    while (g_objs[j].handle != 0) j = (j + 1) & (uint32_t)(newcap - 1);
    g_objs[j] = old[i];
  }
  free(old);
  return 1;
}

int pui_register_obj(int type, void *ptr) {
  /* keep (live + tombstones) under 70% of capacity */
  if (g_objcap == 0 || (g_objused + 1) * 10 >= g_objcap * 7) {
    int want = g_objlive * 2 + 64;
    int cap = 64;
    while (cap < want) cap <<= 1;
    if (!obj_rehash(cap)) return 0;
  }
  int h = g_next_handle++;
  uint32_t j = obj_hash(h) & (uint32_t)(g_objcap - 1);
  while (g_objs[j].handle > 0) j = (j + 1) & (uint32_t)(g_objcap - 1);
  if (g_objs[j].handle == 0) g_objused++;
  g_objs[j].handle = h;
  g_objs[j].type = type;
  g_objs[j].ptr = ptr;
  g_objlive++;
  return h;
}

static PuiObjSlot *obj_find(int handle) {
  if (handle <= 0 || g_objcap == 0) return NULL;
  uint32_t mask = (uint32_t)(g_objcap - 1);
  uint32_t j = obj_hash(handle) & mask;
  for (int probes = 0; probes < g_objcap; probes++) {
    PuiObjSlot *s = &g_objs[j];
    if (s->handle == 0) return NULL;
    if (s->handle == handle) return s;
    j = (j + 1) & mask;
  }
  return NULL;
}

void *pui_obj(int handle, int type) {
  PuiObjSlot *s = obj_find(handle);
  if (!s || s->type != type) return NULL;
  return s->ptr;
}

PuiApp *pui_app_of(int handle) { return (PuiApp *)pui_obj(handle, PUI_OBJ_APP); }
PuiWidget *pui_widget_of(int handle) {
  return (PuiWidget *)pui_obj(handle, PUI_OBJ_WIDGET);
}

/* 1 when the handle names a live app or widget. */
int pui_handle_alive(int handle) {
  PuiObjSlot *s = obj_find(handle);
  return s && s->type != PUI_OBJ_NONE;
}

int pui_handle_of_app(PuiApp *a) { return a ? a->id : 0; }
int pui_handle_of_widget(PuiWidget *w) { return w ? w->id : 0; }

void pui_release_handle(int handle) {
  PuiObjSlot *s = obj_find(handle);
  if (!s) return;
  /* tombstone: keeps probe chains intact until the next rehash */
  s->handle = -1;
  s->type = PUI_OBJ_NONE;
  s->ptr = NULL;
  g_objlive--;
  if (g_objcap > 64 && g_objlive * 8 < g_objcap) {
    int cap = 64;
    while (cap < g_objlive * 4) cap <<= 1;
    obj_rehash(cap);
  }
}

/* ================= utilities ================= */

PuiColor pui_rgba(float r, float g, float b, float a) {
  PuiColor c;
  c.r = r; c.g = g; c.b = b; c.a = a;
  return c;
}

static int hexv(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

PuiColor pui_hex(const char *s, PuiColor fallback) {
  if (!s || s[0] != '#') return fallback;
  int n = (int)strlen(s + 1);
  int v[8];
  for (int i = 0; i < n && i < 8; i++) {
    v[i] = hexv(s[1 + i]);
    if (v[i] < 0) return fallback;
  }
  PuiColor c;
  if (n == 3 || n == 4) {
    c.r = v[0] / 15.f; c.g = v[1] / 15.f; c.b = v[2] / 15.f;
    c.a = n == 4 ? v[3] / 15.f : 1.f;
  } else if (n == 6 || n == 8) {
    c.r = (v[0] * 16 + v[1]) / 255.f;
    c.g = (v[2] * 16 + v[3]) / 255.f;
    c.b = (v[4] * 16 + v[5]) / 255.f;
    c.a = n == 8 ? (v[6] * 16 + v[7]) / 255.f : 1.f;
  } else {
    return fallback;
  }
  return c;
}

int pui_color_eq(PuiColor a, PuiColor b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

char *pui_strdup(const char *s) {
  if (!s) s = "";
  size_t n = strlen(s);
  char *d = (char *)malloc(n + 1);
  if (d) memcpy(d, s, n + 1);
  return d;
}

char *pui_strndup(const char *s, size_t n) {
  char *d = (char *)malloc(n + 1);
  if (d) { memcpy(d, s, n); d[n] = 0; }
  return d;
}

uint64_t pui_hash(const void *data, size_t n) {
  /* FNV-1a 64 */
  const unsigned char *p = (const unsigned char *)data;
  uint64_t h = 1469598103934665603ULL;
  for (size_t i = 0; i < n; i++) {
    h ^= p[i];
    h *= 1099511628211ULL;
  }
  return h;
}

uint32_t pui_now(void) { return (uint32_t)SDL_GetTicks64(); }

/* ================= UTF-8 ================= */

int pui_utf8_len(unsigned char c) {
  if (c < 0x80) return 1;
  if ((c & 0xE0) == 0xC0) return 2;
  if ((c & 0xF0) == 0xE0) return 3;
  if ((c & 0xF8) == 0xF0) return 4;
  return 1;
}

int pui_utf8_prev(const char *s, int off) {
  if (off <= 0) return 0;
  int i = off - 1;
  while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
  return i;
}

int pui_utf8_next(const char *s, int len, int off) {
  if (off >= len) return len;
  int n = pui_utf8_len((unsigned char)s[off]);
  int nx = off + n;
  return nx > len ? len : nx;
}

uint32_t pui_utf8_at(const char *s, int len, int off, int *adv) {
  if (off >= len || off < 0) { if (adv) *adv = 0; return 0; }
  unsigned char c = (unsigned char)s[off];
  int n = pui_utf8_len(c);
  if (adv) *adv = n;
  uint32_t cp;
  if (n == 1) return c;
  if (n == 2) cp = c & 0x1F;
  else if (n == 3) cp = c & 0x0F;
  else cp = c & 0x07;
  for (int i = 1; i < n && off + i < len; i++)
    cp = (cp << 6) | ((unsigned char)s[off + i] & 0x3F);
  return cp;
}

/* ================= GC helpers ================= */

void pui_mput_str(VM *vm, Map *m, const char *key, Value v) {
  Str *k = str_new(vm, key, (int)strlen(key));
  vm_push(vm, val_obj((Obj *)k));
  map_set(vm, m, val_obj((Obj *)k), v);
  vm_pop(vm);
}

void pui_mput_int(VM *vm, Map *m, const char *key, int64_t v) {
  Str *k = str_new(vm, key, (int)strlen(key));
  vm_push(vm, val_obj((Obj *)k));
  map_set(vm, m, val_obj((Obj *)k), val_int(v));
  vm_pop(vm);
}

void pui_mput_num(VM *vm, Map *m, const char *key, double v) {
  Str *k = str_new(vm, key, (int)strlen(key));
  vm_push(vm, val_obj((Obj *)k));
  map_set(vm, m, val_obj((Obj *)k), val_num(v));
  vm_pop(vm);
}

void pui_mput_bool(VM *vm, Map *m, const char *key, int v) {
  Str *k = str_new(vm, key, (int)strlen(key));
  vm_push(vm, val_obj((Obj *)k));
  map_set(vm, m, val_obj((Obj *)k), val_bool(v));
  vm_pop(vm);
}

/* ================= argument validation ================= */

static void bad_arg(VM *vm, const char *fn, int i, const char *want) {
  vm_raise_msg(vm, "fault", "%s: argument %d must be %s", fn, i + 1, want);
}

const char *pui_arg_text(VM *vm, Value *args, int argc, int i, const char *fn) {
  if (argc <= i || !is_obj(args[i], OBJ_STR)) {
    bad_arg(vm, fn, i, "Text");
    return "";
  }
  return ((Str *)args[i].o)->bytes;
}

int64_t pui_arg_int(VM *vm, Value *args, int argc, int i, const char *fn) {
  if (argc <= i || args[i].tag != VAL_INT) {
    bad_arg(vm, fn, i, "Int");
    return 0;
  }
  return args[i].i;
}

double pui_arg_num(VM *vm, Value *args, int argc, int i, const char *fn) {
  if (argc <= i || (args[i].tag != VAL_NUM && args[i].tag != VAL_INT)) {
    bad_arg(vm, fn, i, "Num");
    return 0;
  }
  return args[i].tag == VAL_INT ? (double)args[i].i : args[i].n;
}

List *pui_arg_list(VM *vm, Value *args, int argc, int i, const char *fn) {
  if (argc <= i || !is_obj(args[i], OBJ_LIST)) {
    bad_arg(vm, fn, i, "List");
    return NULL;
  }
  return (List *)args[i].o;
}

Map *pui_arg_map(VM *vm, Value *args, int argc, int i, const char *fn) {
  if (argc <= i || !is_obj(args[i], OBJ_MAP)) {
    bad_arg(vm, fn, i, "Map");
    return NULL;
  }
  return (Map *)args[i].o;
}

/* ================= the natives ================= */

static Value n_ui_version(VM *vm, Value *args, int argc) {
  (void)vm; (void)args; (void)argc;
  Str *s = str_new(vm, PUI_VERSION, (int)strlen(PUI_VERSION));
  return val_obj((Obj *)s);
}

static Value n_ui_app(VM *vm, Value *args, int argc) {
  const char *title = pui_arg_text(vm, args, argc, 0, "ui_app");
  int64_t w = pui_arg_int(vm, args, argc, 1, "ui_app");
  int64_t h = pui_arg_int(vm, args, argc, 2, "ui_app");
  if (vm->has_error) return val_nil();
  if (w < 40) w = 40;
  if (h < 40) h = 40;
  if (w > 20000) w = 20000;
  if (h > 20000) h = 20000;
  PuiApp *a = pui_app_create(vm, title, (int)w, (int)h);
  if (!a) {
    if (!vm->has_error)
      vm_raise_msg(vm, "io", "ui_app: cannot create window (%s)",
                   SDL_GetError());
    return val_nil();
  }
  return val_int(a->id);
}

static Value n_ui_quit(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_quit");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_quit: not an app handle"); return val_nil(); }
  a->running = 0;
  return val_nil();
}

static Value n_ui_running(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_running");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_running: not an app handle"); return val_nil(); }
  return val_bool(a->running);
}

static Value n_ui_pump(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_pump");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_pump: not an app handle"); return val_nil(); }
  Value out;
  if (!pui_pump(a, vm, &out)) return val_nil();
  return out;
}

static Value n_ui_render(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_render");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_render: not an app handle"); return val_nil(); }
  pui_render_frame(a);
  return val_nil();
}

static Value n_ui_root(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_root");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_root: not an app handle"); return val_nil(); }
  return val_int(a->root->id);
}

static Value n_ui_add(VM *vm, Value *args, int argc) {
  int64_t parent_h = pui_arg_int(vm, args, argc, 0, "ui_add");
  const char *kind = pui_arg_text(vm, args, argc, 1, "ui_add");
  Map *opts = NULL;
  if (argc > 2 && !is_nil(args[2])) {
    if (!is_obj(args[2], OBJ_MAP)) { bad_arg(vm, "ui_add", 2, "Map"); return val_nil(); }
    opts = (Map *)args[2].o;
  }
  if (vm->has_error) return val_nil();

  PuiWidget *parent = pui_widget_of((int)parent_h);
  PuiApp *app = NULL;
  if (!parent) {
    app = pui_app_of((int)parent_h);
    if (app) parent = app->root;
  }
  if (!parent) {
    vm_raise_msg(vm, "fault", "ui_add: argument 1 must be a widget or app handle");
    return val_nil();
  }
  app = parent->app;

  if (!pui_kind_valid(kind)) {
    vm_raise_msg(vm, "fault", "ui_add: unknown widget kind '%s'", kind);
    return val_nil();
  }
  PuiWidget *w = pui_widget_new(app, parent, kind);
  if (!w) { vm_raise_msg(vm, "io", "ui_add: out of memory"); return val_nil(); }
  if (opts) {
    /* maps are open-addressed: walk slots, not 0..len */
    for (int i = 0; i < opts->cap; i++) {
      if (opts->state[i] != 1) continue;
      Value k = opts->keys[i];
      if (!is_obj(k, OBJ_STR)) continue;
      if (!pui_widget_set(app, w, ((Str *)k.o)->bytes, opts->vals[i], vm)) {
        /* unknown key: report so demos fail loudly instead of silently */
        pui_widget_destroy(w);
        vm_raise_msg(vm, "fault", "ui_add: unknown option '%s'",
                     ((Str *)k.o)->bytes);
        return val_nil();
      }
      if (vm->has_error) {
        pui_widget_destroy(w);
        return val_nil();
      }
    }
  }
  return val_int(w->id);
}

static Value n_ui_remove(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_remove");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_remove: not a widget handle"); return val_nil(); }
  pui_widget_remove(w);
  return val_nil();
}

static Value n_ui_clear(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_clear");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_clear: not a widget handle"); return val_nil(); }
  while (w->first_child) pui_widget_remove(w->first_child);
  return val_nil();
}

static Value n_ui_set(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_set");
  const char *key = pui_arg_text(vm, args, argc, 1, "ui_set");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  PuiApp *a = pui_app_of((int)h);
  if (!w && !a) {
    vm_raise_msg(vm, "fault", "ui_set: argument 1 must be a widget or app handle");
    return val_nil();
  }
  PuiApp *app = a ? a : w->app;
  if (!pui_widget_set(app, w, key, args[2], vm)) {
    if (!vm->has_error)
      vm_raise_msg(vm, "fault", "ui_set: unknown property '%s'", key);
    return val_nil();
  }
  return val_nil();
}

static Value n_ui_get(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_get");
  const char *key = pui_arg_text(vm, args, argc, 1, "ui_get");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  PuiApp *a = pui_app_of((int)h);
  if (!w && !a) {
    vm_raise_msg(vm, "fault", "ui_get: argument 1 must be a widget or app handle");
    return val_nil();
  }
  PuiApp *app = a ? a : w->app;
  Value out = val_nil();
  if (!pui_widget_get(app, w, key, &out, vm)) {
    if (!vm->has_error)
      vm_raise_msg(vm, "fault", "ui_get: unknown property '%s'", key);
    return val_nil();
  }
  return out;
}

static Value n_ui_focus(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_focus");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_focus: not a widget handle"); return val_nil(); }
  pui_set_focus(w->app, w->id);
  return val_nil();
}

static Value n_ui_focused(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_focused");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_focused: not an app handle"); return val_nil(); }
  return val_int(a->focus);
}

static Value n_ui_text_width(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_text_width");
  const char *text = pui_arg_text(vm, args, argc, 1, "ui_text_width");
  int64_t size = pui_arg_int(vm, args, argc, 2, "ui_text_width");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_text_width: not an app handle"); return val_nil(); }
  if (size < 1) size = (int64_t)a->theme.font_size;
  double wpx = pui_text_width(a, text, (int)strlen(text), (int)(size * a->dpi));
  return val_int((int64_t)(wpx / a->dpi + 0.5));
}

static Value n_ui_clipboard(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_clipboard");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_clipboard: not an app handle"); return val_nil(); }
  if (!SDL_HasClipboardText()) {
    Str *s = str_new(vm, "", 0);
    return val_obj((Obj *)s);
  }
  char *t = SDL_GetClipboardText();
  Str *s = str_new(vm, t ? t : "", t ? (int)strlen(t) : 0);
  SDL_free(t);
  return val_obj((Obj *)s);
}

static Value n_ui_set_clipboard(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_set_clipboard");
  const char *text = pui_arg_text(vm, args, argc, 1, "ui_set_clipboard");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_set_clipboard: not an app handle"); return val_nil(); }
  SDL_SetClipboardText(text);
  return val_nil();
}

static Value n_ui_message(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_message");
  const char *title = pui_arg_text(vm, args, argc, 1, "ui_message");
  const char *msg = pui_arg_text(vm, args, argc, 2, "ui_message");
  List *buttons = pui_arg_list(vm, args, argc, 3, "ui_message");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_message: not an app handle"); return val_nil(); }
  return val_int(pui_message_dialog(a, title, msg, buttons));
}

static Value n_ui_file_dialog(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_file_dialog");
  const char *mode = pui_arg_text(vm, args, argc, 1, "ui_file_dialog");
  const char *title = pui_arg_text(vm, args, argc, 2, "ui_file_dialog");
  const char *dir = pui_arg_text(vm, args, argc, 3, "ui_file_dialog");
  List *filters = pui_arg_list(vm, args, argc, 4, "ui_file_dialog");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_file_dialog: not an app handle"); return val_nil(); }
  int m = 0; /* 0 open, 1 save, 2 dir */
  if (strcmp(mode, "save") == 0) m = 1;
  else if (strcmp(mode, "dir") == 0) m = 2;
  else if (strcmp(mode, "open") != 0) {
    vm_raise_msg(vm, "fault", "ui_file_dialog: mode must be open, save or dir");
    return val_nil();
  }
  char *path = pui_file_dialog(a, m, title, dir, filters);
  if (!path) { if (!vm->has_error) vm_raise_msg(vm, "io", "ui_file_dialog failed"); return val_nil(); }
  Str *s = str_new(vm, path, (int)strlen(path));
  free(path);
  return val_obj((Obj *)s);
}

static Value n_ui_animate(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_animate");
  const char *key = pui_arg_text(vm, args, argc, 1, "ui_animate");
  double from = pui_arg_num(vm, args, argc, 2, "ui_animate");
  double to = pui_arg_num(vm, args, argc, 3, "ui_animate");
  int64_t dur = pui_arg_int(vm, args, argc, 4, "ui_animate");
  const char *easing = pui_arg_text(vm, args, argc, 5, "ui_animate");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_animate: not a widget handle"); return val_nil(); }
  if (dur < 1) dur = 1;
  int ez = PUI_EASE_OUT;
  if (strcmp(easing, "linear") == 0) ez = PUI_EASE_LINEAR;
  else if (strcmp(easing, "in") == 0) ez = PUI_EASE_IN;
  else if (strcmp(easing, "out") == 0) ez = PUI_EASE_OUT;
  else if (strcmp(easing, "in_out") == 0) ez = PUI_EASE_INOUT;
  else {
    vm_raise_msg(vm, "fault",
                 "ui_animate: easing must be linear, in, out or in_out");
    return val_nil();
  }
  PuiApp *a = w->app;
  PuiAnim *an = (PuiAnim *)calloc(1, sizeof(PuiAnim));
  if (!an) { vm_raise_msg(vm, "io", "ui_animate: out of memory"); return val_nil(); }
  an->id = ++a->anim_seq;
  an->widget = w->id;
  an->key = pui_strdup(key);
  an->from = from;
  an->to = to;
  an->start_ms = pui_now();
  an->dur_ms = (uint32_t)dur;
  an->easing = ez;
  /* replace a running animation on the same widget+property */
  PuiAnim **pp = &a->anim_head;
  while (*pp) {
    if ((*pp)->widget == an->widget && strcmp((*pp)->key, an->key) == 0) {
      PuiAnim *old = *pp;
      *pp = old->next;
      free(old->key);
      free(old);
      break;
    }
    pp = &(*pp)->next;
  }
  /* append */
  pp = &a->anim_head;
  while (*pp) pp = &(*pp)->next;
  *pp = an;
  if (!a->anim_tail) a->anim_tail = an;
  return val_int(an->id);
}

static Value n_ui_anim_running(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_anim_running");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_anim_running: not an app handle"); return val_nil(); }
  int n = 0;
  for (PuiAnim *an = a->anim_head; an; an = an->next)
    if (!an->done) n++;
  return val_int(n);
}

static Value n_ui_canvas(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_canvas");
  List *ops = pui_arg_list(vm, args, argc, 1, "ui_canvas");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_canvas: not a widget handle"); return val_nil(); }
  if (strcmp(w->kind, "canvas") != 0) {
    vm_raise_msg(vm, "fault", "ui_canvas: widget %d is a %s, not a canvas", (int)h, w->kind);
    return val_nil();
  }
  if (!pui_canvas_set_ops(w, ops)) {
    if (!vm->has_error)
      vm_raise_msg(vm, "fault", "ui_canvas: ops must be a list of maps");
    return val_nil();
  }
  return val_nil();
}

static Value n_ui_screenshot(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_screenshot");
  const char *path = pui_arg_text(vm, args, argc, 1, "ui_screenshot");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_screenshot: not an app handle"); return val_nil(); }
  if (!pui_screenshot(a, path)) {
    vm_raise_msg(vm, "io", "ui_screenshot: cannot write %s (%s)", path,
                 SDL_GetError());
    return val_nil();
  }
  return val_nil();
}

static Value n_ui_access_tree(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_access_tree");
  if (vm->has_error) return val_nil();
  PuiApp *a = pui_app_of((int)h);
  if (!a) { vm_raise_msg(vm, "fault", "ui_access_tree: not an app handle"); return val_nil(); }
  List *out = list_new(vm, 32);
  vm_push(vm, val_obj((Obj *)out));
  pui_access_build(vm, a, a->root, out);
  vm_pop(vm);
  return val_obj((Obj *)out);
}

static Value n_ui_alive(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_alive");
  if (vm->has_error) return val_nil();
  return val_bool(pui_handle_alive((int)h));
}

/* Parent widget id, 0 for the root (or an app handle). Used by the POORIA
 * layer to walk ancestors for event propagation. */
static Value n_ui_parent(VM *vm, Value *args, int argc) {
  int64_t h = pui_arg_int(vm, args, argc, 0, "ui_parent");
  if (vm->has_error) return val_nil();
  PuiWidget *w = pui_widget_of((int)h);
  if (!w) { vm_raise_msg(vm, "fault", "ui_parent: not a widget handle"); return val_nil(); }
  return val_int(w->parent ? w->parent->id : 0);
}

/* ---- synthetic input -------------------------------------------------
 * Feeds events through the same SDL event path as real input (see
 * pui_inject_event), so hit-testing, focus, press/release and accelerators
 * behave exactly as they do for a user. Coordinates are logical points. */

static PuiApp *inject_app(VM *vm, Value *args, int argc, const char *fn) {
  int64_t h = pui_arg_int(vm, args, argc, 0, fn);
  if (vm->has_error) return NULL;
  PuiApp *a = pui_app_of((int)h);
  if (!a) vm_raise_msg(vm, "fault", "%s: not an app handle", fn);
  return a;
}

static Value n_ui_move(VM *vm, Value *args, int argc) {
  PuiApp *a = inject_app(vm, args, argc, "ui_move");
  if (!a) return val_nil();
  int64_t x = pui_arg_int(vm, args, argc, 1, "ui_move");
  int64_t y = pui_arg_int(vm, args, argc, 2, "ui_move");
  if (vm->has_error) return val_nil();
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_MOUSEMOTION;
  e.motion.x = (int)x;
  e.motion.y = (int)y;
  pui_inject_event(a, &e);
  return val_nil();
}

/* press + release at (x, y); button 1 left, 2 middle, 3 right */
static Value n_ui_click(VM *vm, Value *args, int argc) {
  PuiApp *a = inject_app(vm, args, argc, "ui_click");
  if (!a) return val_nil();
  int64_t x = pui_arg_int(vm, args, argc, 1, "ui_click");
  int64_t y = pui_arg_int(vm, args, argc, 2, "ui_click");
  int64_t b = argc > 3 ? pui_arg_int(vm, args, argc, 3, "ui_click") : 1;
  if (vm->has_error) return val_nil();
  if (b < 1 || b > 3) {
    vm_raise_msg(vm, "fault", "ui_click: button must be 1, 2 or 3");
    return val_nil();
  }
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_MOUSEMOTION;
  e.motion.x = (int)x;
  e.motion.y = (int)y;
  pui_inject_event(a, &e);
  memset(&e, 0, sizeof e);
  e.type = SDL_MOUSEBUTTONDOWN;
  e.button.button = (Uint8)b;
  e.button.clicks = 1;
  e.button.x = (int)x;
  e.button.y = (int)y;
  pui_inject_event(a, &e);
  e.type = SDL_MOUSEBUTTONUP;
  pui_inject_event(a, &e);
  return val_nil();
}

/* key press + release. name is an SDL key name ("Tab", "Return", "A", …);
 * mods is a bitmask: 1 Shift, 2 Ctrl, 4 Alt, 8 Meta. */
static Value n_ui_key(VM *vm, Value *args, int argc) {
  PuiApp *a = inject_app(vm, args, argc, "ui_key");
  if (!a) return val_nil();
  const char *name = pui_arg_text(vm, args, argc, 1, "ui_key");
  int64_t mods = argc > 2 ? pui_arg_int(vm, args, argc, 2, "ui_key") : 0;
  if (vm->has_error) return val_nil();
  SDL_Keycode code = SDL_GetKeyFromName(name);
  if (code == SDLK_UNKNOWN) {
    vm_raise_msg(vm, "fault", "ui_key: unknown key name '%s'", name);
    return val_nil();
  }
  Uint16 km = 0;
  if (mods & 1) km |= KMOD_SHIFT;
  if (mods & 2) km |= KMOD_CTRL;
  if (mods & 4) km |= KMOD_ALT;
  if (mods & 8) km |= KMOD_GUI;
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_KEYDOWN;
  e.key.keysym.sym = code;
  e.key.keysym.mod = km;
  e.key.state = SDL_PRESSED;
  pui_inject_event(a, &e);
  e.type = SDL_KEYUP;
  e.key.state = SDL_RELEASED;
  pui_inject_event(a, &e);
  return val_nil();
}

/* text input (what the IME/keyboard would commit), up to SDL's 31 bytes */
static Value n_ui_text(VM *vm, Value *args, int argc) {
  PuiApp *a = inject_app(vm, args, argc, "ui_text");
  if (!a) return val_nil();
  const char *text = pui_arg_text(vm, args, argc, 1, "ui_text");
  if (vm->has_error) return val_nil();
  if (strlen(text) >= sizeof(((SDL_TextInputEvent *)0)->text)) {
    vm_raise_msg(vm, "fault", "ui_text: text longer than one input event");
    return val_nil();
  }
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = SDL_TEXTINPUT;
  strcpy(e.text.text, text);
  pui_inject_event(a, &e);
  return val_nil();
}

/* ---- registry ---- */

static const NativeEntry PUI_TABLE[] = {
  {"ui_version", n_ui_version, 0},
  {"ui_app", n_ui_app, 3},
  {"ui_quit", n_ui_quit, 1},
  {"ui_running", n_ui_running, 1},
  {"ui_pump", n_ui_pump, 1},
  {"ui_render", n_ui_render, 1},
  {"ui_root", n_ui_root, 1},
  {"ui_add", n_ui_add, 3},
  {"ui_remove", n_ui_remove, 1},
  {"ui_clear", n_ui_clear, 1},
  {"ui_set", n_ui_set, 3},
  {"ui_get", n_ui_get, 2},
  {"ui_focus", n_ui_focus, 1},
  {"ui_focused", n_ui_focused, 1},
  {"ui_text_width", n_ui_text_width, 3},
  {"ui_clipboard", n_ui_clipboard, 1},
  {"ui_set_clipboard", n_ui_set_clipboard, 2},
  {"ui_message", n_ui_message, 4},
  {"ui_file_dialog", n_ui_file_dialog, 5},
  {"ui_animate", n_ui_animate, 6},
  {"ui_anim_running", n_ui_anim_running, 1},
  {"ui_canvas", n_ui_canvas, 2},
  {"ui_screenshot", n_ui_screenshot, 2},
  {"ui_access_tree", n_ui_access_tree, 1},
  {"ui_alive", n_ui_alive, 1},
  {"ui_parent", n_ui_parent, 1},
  {"ui_move", n_ui_move, 3},
  {"ui_click", n_ui_click, 4},
  {"ui_key", n_ui_key, 3},
  {"ui_text", n_ui_text, 2},
  {NULL, NULL, 0}
};

const NativeEntry *pui_native_find(const char *name) {
  for (int i = 0; PUI_TABLE[i].name; i++)
    if (strcmp(PUI_TABLE[i].name, name) == 0) return &PUI_TABLE[i];
  return NULL;
}
