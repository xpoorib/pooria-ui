/* pui_dialog.c — modal message and file dialogs.
 *
 * Both dialogs build a small overlay subtree (dim backdrop + centered
 * panel), pump the shared event loop until the user decides, then tear
 * everything down. They are synchronous from the POORIA side: the
 * native call blocks (while pumping and rendering) and returns the
 * chosen button or file path.
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include "pui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define strtok_r strtok_s
#include <windows.h>   /* FindFirstFileA, GetFileAttributesA, ... */
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

/* ================= widget helpers ================= */

static PuiWidget *backdrop_new(PuiApp *a) {
  /* a disabled, unfocusable button: it paints as a plain dim rect but
     still reports clicks so dialogs can dismiss on outside-click */
  PuiWidget *bd = pui_widget_new(a, a->root, "button");
  bd->enabled = 0;
  bd->focusable = 0;
  bd->absolute = 1;
  bd->overlay = 1;
  bd->has_x = 1; bd->x = 0;
  bd->has_y = 1; bd->y = 0;
  bd->has_w = 1; bd->w = (double)a->win_w;
  bd->has_h = 1; bd->h = (double)a->win_h;
  bd->border_w = 0;
  bd->radius = 0;
  bd->text = pui_strdup("");
  bd->bg = a->theme.overlay;
  bd->pad[0] = bd->pad[1] = bd->pad[2] = bd->pad[3] = 0;
  bd->gap = 0;
  bd->clip = 1;
  a->modal = bd->id;
  pui_menu_close_all(a);
  return bd;
}

static PuiWidget *panel_new(PuiApp *a, PuiWidget *bd, double w) {
  PuiWidget *p = pui_widget_new(a, bd, "vbox");
  p->absolute = 1;
  p->has_w = 1;
  p->w = w;
  p->pad[0] = p->pad[1] = p->pad[2] = p->pad[3] = 20;
  p->gap = 14;
  p->radius = 12;
  p->bg = a->theme.panel;
  p->border = a->theme.border;
  p->border_w = 1;
  p->shrink = 0;
  p->grow = 0;
  return p;
}

static PuiWidget *label_new(PuiApp *a, PuiWidget *parent, const char *text,
                            int bold, int size_delta) {
  PuiWidget *l = pui_widget_new(a, parent, "label");
  l->text = pui_strdup(text);
  l->bold = bold ? 1 : 0;
  if (size_delta) l->font_size = pui_font_size(l) + size_delta;
  return l;
}

static PuiWidget *button_new(PuiApp *a, PuiWidget *parent, const char *text) {
  PuiWidget *b = pui_widget_new(a, parent, "button");
  b->text = pui_strdup(text);
  b->pad[1] = b->pad[3] = 18;
  b->grow = 0;
  b->shrink = 0;
  return b;
}

/* ================= shared loop ================= */

typedef int (*DlgEvent)(void *ctx, PuiApp *a, PuiEv *e);

static int modal_loop(PuiApp *a, void *ctx, DlgEvent on_ev, PuiWidget *focus) {
  if (focus) pui_set_focus(a, focus->id);
  int guard = 0;
  while (a->running && guard < 10000000) {
    guard++;
    pui_pump_events(a);
    PuiEv *queue = pui_ev_take(a);
    int stop = 0;
    for (PuiEv *e = queue; e; e = e->next) {
      if (on_ev(ctx, a, e)) stop = 1;
    }
    pui_ev_free(queue);
    if (stop) break;
    pui_render_frame(a);
  }
  return 0;
}

static void modal_cleanup(PuiApp *a, PuiWidget *backdrop) {
  a->modal = 0;
  pui_set_focus(a, 0);
  if (backdrop) pui_widget_destroy(backdrop);
}

/* ================= message dialog ================= */

typedef struct {
  PuiWidget *btns[8];
  int nbtns;
  PuiWidget *backdrop;
  int done, result;
} MsgCtx;

static int msg_event(void *ctx, PuiApp *a, PuiEv *e) {
  (void)a;
  MsgCtx *m = (MsgCtx *)ctx;
  if (e->type == PUI_EV_CLOSE) { m->result = -1; m->done = 1; return 1; }
  if (e->type == PUI_EV_KEY && e->s1 && strcmp(e->s1, "escape") == 0) {
    m->result = -1; m->done = 1; return 1;
  }
  if (e->type == PUI_EV_CLICK) {
    if (e->widget == (m->backdrop ? m->backdrop->id : -1)) {
      m->result = -1; m->done = 1; return 1;
    }
    for (int i = 0; i < m->nbtns; i++) {
      if (e->widget == m->btns[i]->id) {
        m->result = i;
        m->done = 1;
        return 1;
      }
    }
  }
  return 0;
}

int pui_message_dialog(PuiApp *a, const char *title, const char *msg,
                       List *buttons) {
  MsgCtx m;
  memset(&m, 0, sizeof(m));
  m.result = -1;

  PuiWidget *bd = backdrop_new(a);
  m.backdrop = bd;
  PuiWidget *panel = panel_new(a, bd, 460);
  label_new(a, panel, title ? title : "Message", 1, 1);
  PuiWidget *body = label_new(a, panel, msg ? msg : "", 0, 0);
  body->wrap = 1;

  PuiWidget *row = pui_widget_new(a, panel, "hbox");
  row->gap = 10;
  row->justify = 1; /* end */
  row->grow = 0;
  row->shrink = 0;
  row->has_h = 1;
  row->h = 34;

  /* buttons: List[Text] of labels, e.g. ["Yes", "No"] */
  if (buttons) {
    for (int i = 0; i < buttons->len && m.nbtns < 8; i++) {
      Value v = buttons->items[i];
      if (!is_obj(v, OBJ_STR)) continue;
      const char *lbl = ((Str *)v.o)->bytes;
      if (!*lbl) continue;
      m.btns[m.nbtns] = button_new(a, row, lbl);
      m.nbtns++;
    }
  }
  if (m.nbtns == 0) m.btns[m.nbtns++] = button_new(a, row, "OK");

  /* Enter = default (first) button: it gets initial focus */
  modal_loop(a, &m, msg_event, m.btns[0]);
  int result = m.result;
  modal_cleanup(a, bd);
  return result;
}

/* ================= file dialog ================= */

typedef struct {
  PuiWidget *backdrop;
  PuiWidget *path_input, *list, *name_input, *filter, *ok_btn;
  int done, result;
  int mode;                   /* 0 open, 1 save, 2 dir */
  char *path;                 /* result when result == 0 */
  char dir[1024];
  char **flab;                /* filter labels  */
  char **fext;                /* filter specs   */
  int nfilt, filt;
  char (*enames)[512];
  int *edir;
  int nents, cap;
} FileCtx;

/* --- entries --- */

static int ascii_casecmp(const char *a, const char *b) {
  for (;; a++, b++) {
    int ca = (unsigned char)*a, cb = (unsigned char)*b;
    if (ca >= 'A' && ca <= 'Z') ca += 32;
    if (cb >= 'A' && cb <= 'Z') cb += 32;
    if (ca != cb) return ca - cb;
    if (!ca) return 0;
  }
}

static int ends_with_ci(const char *s, const char *suf) {
  size_t ls = strlen(s), lf = strlen(suf);
  if (lf > ls) return 0;
  return ascii_casecmp(s + (ls - lf), suf) == 0;
}

static int match_filter(const char *name, const char *spec) {
  if (!spec || !*spec || strcmp(spec, "*.*") == 0) return 1;
  char buf[256];
  strncpy(buf, spec, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = 0;
  char *save = NULL;
  for (char *tok = strtok_r(buf, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
    while (*tok == ' ') tok++;
    if (!*tok) continue;
    if (strcmp(tok, "*") == 0) return 1;
    if (tok[0] == '*') tok++;          /* *.txt → .txt */
    if (*tok == '.') {
      if (ends_with_ci(name, tok)) return 1;
    } else {
      /* bare extension "txt" */
      char suf[64];
      snprintf(suf, sizeof(suf), ".%s", tok);
      if (ends_with_ci(name, suf)) return 1;
    }
  }
  return 0;
}

static void entries_clear(FileCtx *d) { d->nents = 0; }

static void entries_add(FileCtx *d, const char *name, int is_dir) {
  if (d->nents >= d->cap) {
    int nc = d->cap ? d->cap * 2 : 64;
    d->enames = (char (*)[512])realloc(d->enames, (size_t)nc * 512);
    d->edir = (int *)realloc(d->edir, (size_t)nc * sizeof(int));
    d->cap = nc;
  }
  strncpy(d->enames[d->nents], name, 511);
  d->enames[d->nents][511] = 0;
  d->edir[d->nents] = is_dir;
  d->nents++;
}

typedef struct { const char *name; int dir; int idx; } EntRef;

static int entref_cmp(const void *pa, const void *pb) {
  const EntRef *x = (const EntRef *)pa, *y = (const EntRef *)pb;
  if (strcmp(x->name, "..") == 0) return -1;
  if (strcmp(y->name, "..") == 0) return 1;
  if (x->dir != y->dir) return y->dir - x->dir; /* dirs first */
  return ascii_casecmp(x->name, y->name);
}

/* rebuild the list widget's rows from the current directory + filter */
static void file_list_refresh(PuiApp *a, FileCtx *d) {
  (void)a;
  EntRef *refs = NULL;
  int nref = 0;
  refs = (EntRef *)malloc((size_t)(d->nents + 2) * sizeof(EntRef));
  if (strcmp(d->dir, "/") != 0) {
    refs[nref].name = "..";
    refs[nref].dir = 1;
    refs[nref].idx = -1;
    nref++;
  }
  for (int i = 0; i < d->nents; i++) {
    const char *nm = d->enames[i];
    int isdir = d->edir[i];
    if (!isdir && strcmp(nm, "..") != 0 && d->filt >= 0 && d->nfilt > 0) {
      if (!match_filter(nm, d->fext[d->filt])) continue;
    }
    refs[nref].name = nm;
    refs[nref].dir = isdir;
    refs[nref].idx = i;
    nref++;
  }
  qsort(refs, (size_t)nref, sizeof(EntRef), entref_cmp);

  PuiTableSt *st = (PuiTableSt *)d->list->st;
  /* free old rows */
  for (int i = 0; i < st->nrows; i++) {
    if (st->rows[i]) { free(st->rows[i][0]); free(st->rows[i]); }
  }
  free(st->rows);
  st->nrows = 0;
  st->rows = (char ***)calloc(nref ? (size_t)nref : 1, sizeof(char **));
  st->rowcap = nref;
  for (int i = 0; i < nref; i++) {
    st->rows[i] = (char **)calloc(1, sizeof(char *));
    st->rows[i][0] = pui_strdup(refs[i].name);
  }
  st->nrows = nref;
  st->sel_row = -1;
  d->list->scroll_y = 0;
  free(refs);
}

/* scan the directory into d->enames (no filter) */
static void dir_scan(FileCtx *d) {
  entries_clear(d);
#ifdef _WIN32
  WIN32_FIND_DATAA fd;
  char pat[1100];
  snprintf(pat, sizeof(pat), "%s\\*", d->dir);
  HANDLE h = FindFirstFileA(pat, &fd);
  if (h == INVALID_HANDLE_VALUE) return;
  do {
    if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
      continue;
    int isdir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entries_add(d, fd.cFileName, isdir);
  } while (FindNextFileA(h, &fd));
  FindClose(h);
#else
  DIR *dp = opendir(d->dir);
  if (!dp) return;
  struct dirent *de;
  while ((de = readdir(dp)) != NULL) {
    if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0)
      continue;
    char full[1100];
    snprintf(full, sizeof(full), "%s/%s",
             strcmp(d->dir, "/") == 0 ? "" : d->dir, de->d_name);
    struct stat sb;
    int isdir = (stat(full, &sb) == 0) && S_ISDIR(sb.st_mode);
    entries_add(d, de->d_name, isdir);
  }
  closedir(dp);
#endif
}

static int dir_exists(const char *p) {
#ifdef _WIN32
  DWORD attr = GetFileAttributesA(p);
  return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
#else
  struct stat sb;
  return stat(p, &sb) == 0 && S_ISDIR(sb.st_mode);
#endif
}

static void set_text(PuiWidget *w, const char *t) {
  free(w->text);
  w->text = pui_strdup(t ? t : "");
  if (strcmp(w->kind, "input") == 0 && w->st) {
    PuiInputSt *st = (PuiInputSt *)w->st;
    st->caret = st->anchor = (int)strlen(w->text);
    st->blink = pui_now();
  }
}

static char *path_join(const char *dir, const char *name) {
  size_t ld = strlen(dir), ln = strlen(name);
  int need_sep = ld > 0 && dir[ld - 1] != '/' && dir[ld - 1] != '\\';
  char *r = (char *)malloc(ld + ln + 2);
  if (!r) return NULL;
  memcpy(r, dir, ld);
  int o = (int)ld;
  if (need_sep) r[o++] = '/';
  memcpy(r + o, name, ln);
  r[o + ln] = 0;
  return r;
}

static void file_navigate(PuiApp *a, FileCtx *d, const char *path) {
  if (!dir_exists(path)) {
    set_text(d->path_input, d->dir);
    return;
  }
  strncpy(d->dir, path, sizeof(d->dir) - 1);
  d->dir[sizeof(d->dir) - 1] = 0;
  /* strip trailing separators (keep root "/") */
  size_t L = strlen(d->dir);
  while (L > 1 && (d->dir[L - 1] == '/' || d->dir[L - 1] == '\\'))
    d->dir[--L] = 0;
  set_text(d->path_input, d->dir);
  set_text(d->name_input, "");
  dir_scan(d);
  file_list_refresh(a, d);
}

/* returns 1 when the dialog finished */
static int file_accept(PuiApp *a, FileCtx *d, const char *name) {
  if ((!name || !*name)) {
    PuiTableSt *st = (PuiTableSt *)d->list->st;
    if (st->sel_row >= 0 && st->sel_row < st->nrows)
      name = st->rows[st->sel_row][0];
  }
  if (!name || !*name) return 0;
  if (strcmp(name, "..") == 0) {
    char *up = path_join(d->dir, "..");
    file_navigate(a, d, up);
    free(up);
    return 0;
  }
  /* is it a directory? */
  for (int i = 0; i < d->nents; i++) {
    if (strcmp(d->enames[i], name) == 0 && d->edir[i]) {
      if (d->mode == 2) {
        /* dir picker: double-click/OK on a dir enters it; OK on the
           highlighted dir returns it — entering is the friendlier
           default, so navigate */
        char *full = path_join(d->dir, name);
        file_navigate(a, d, full);
        free(full);
        return 0;
      }
      char *full = path_join(d->dir, name);
      file_navigate(a, d, full);
      free(full);
      return 0;
    }
  }
  if (d->mode == 2) {
    /* dir mode: only directories are valid results — empty name means
       "the directory we are in" */
    if (name && *name) return 0; /* a file name was typed/selected */
    free(d->path);
    d->path = pui_strdup(d->dir);
    d->result = 0;
    d->done = 1;
    return 1;
  }
  free(d->path);
  d->path = path_join(d->dir, name);
  d->result = 0;
  d->done = 1;
  return 1;
}

static int file_event(void *ctx, PuiApp *a, PuiEv *e) {
  FileCtx *d = (FileCtx *)ctx;
  if (e->type == PUI_EV_CLOSE) { d->result = -1; d->done = 1; return 1; }
  if (e->type == PUI_EV_KEY && e->s1 && strcmp(e->s1, "escape") == 0) {
    d->result = -1; d->done = 1; return 1;
  }
  if (e->type == PUI_EV_CLICK) {
    if (e->widget == d->backdrop->id) { d->result = -1; d->done = 1; return 1; }
    if (e->widget == d->ok_btn->id)
      return file_accept(a, d, d->name_input->text);
    /* cancel button: any other button in the footer */
    PuiWidget *w = pui_widget_of(e->widget);
    if (w && strcmp(w->kind, "button") == 0 && w->parent &&
        w->parent == d->ok_btn->parent) {
      d->result = -1; d->done = 1; return 1;
    }
    return 0;
  }
  if (e->type == PUI_EV_SELECT && e->widget == d->list->id) {
    PuiTableSt *st = (PuiTableSt *)d->list->st;
    if (e->i1 >= 0 && e->i1 < st->nrows) {
      if (strcmp(st->rows[e->i1][0], "..") != 0)
        set_text(d->name_input, st->rows[e->i1][0]);
      else
        set_text(d->name_input, "..");
    }
    return 0;
  }
  if (e->type == PUI_EV_DBLCLICK && e->widget == d->list->id) {
    PuiTableSt *st = (PuiTableSt *)d->list->st;
    if (e->i1 >= 0 && e->i1 < st->nrows)
      return file_accept(a, d, st->rows[e->i1][0]);
    return 0;
  }
  if (e->type == PUI_EV_SELECT && e->widget == d->filter->id) {
    d->filt = e->i1;
    file_list_refresh(a, d);
    return 0;
  }
  if (e->type == PUI_EV_CHANGE && e->widget == d->path_input->id) {
    file_navigate(a, d, d->path_input->text ? d->path_input->text : d->dir);
    return 0;
  }
  return 0;
}

char *pui_file_dialog(PuiApp *a, int mode, const char *title,
                      const char *start_dir, List *filters) {
  FileCtx d;
  memset(&d, 0, sizeof(d));
  d.result = -1;
  d.filt = 0;
  d.mode = mode;

  /* filters: List[Text] of "Label:*.ext,*.ext2" entries */
  if (filters) {
    int cap = 8;
    d.flab = (char **)calloc((size_t)cap, sizeof(char *));
    d.fext = (char **)calloc((size_t)cap, sizeof(char *));
    for (int i = 0; i < filters->len && d.nfilt < 32; i++) {
      Value v = filters->items[i];
      if (!is_obj(v, OBJ_STR)) continue;
      const char *spec = ((Str *)v.o)->bytes;
      const char *colon = strchr(spec, ':');
      if (!colon) continue;
      if (d.nfilt >= cap) {
        cap *= 2;
        d.flab = (char **)realloc(d.flab, (size_t)cap * sizeof(char *));
        d.fext = (char **)realloc(d.fext, (size_t)cap * sizeof(char *));
      }
      size_t llen = (size_t)(colon - spec);
      char *lab = (char *)malloc(llen + 1);
      memcpy(lab, spec, llen);
      lab[llen] = 0;
      d.flab[d.nfilt] = lab;
      d.fext[d.nfilt] = pui_strdup(colon + 1);
      d.nfilt++;
    }
  }

  /* starting directory */
  const char *home = SDL_getenv("HOME");
#ifdef _WIN32
  if (!home) home = SDL_getenv("USERPROFILE");
#endif
  if (!home) home = ".";
  strncpy(d.dir, home, sizeof(d.dir) - 1);
  d.dir[sizeof(d.dir) - 1] = 0;

  char prefill[512];
  prefill[0] = 0;
  if (start_dir && *start_dir) {
    char tmp[1024];
    strncpy(tmp, start_dir, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = 0;
    if (dir_exists(tmp)) {
      strncpy(d.dir, tmp, sizeof(d.dir) - 1);
    } else {
      /* a file path: split into directory + file name */
      size_t L = strlen(tmp);
      char *slash = NULL;
      for (char *p = tmp + L; p > tmp; p--)
        if (p[-1] == '/' || p[-1] == '\\') { slash = p - 1; break; }
      if (slash) {
        char saved = *slash;
        *slash = 0;
        if (dir_exists(tmp)) strncpy(d.dir, tmp, sizeof(d.dir) - 1);
        *slash = saved;
        strncpy(prefill, slash + 1, sizeof(prefill) - 1);
      }
    }
  }

  PuiWidget *bd = backdrop_new(a);
  d.backdrop = bd;
  PuiWidget *panel = panel_new(a, bd, 560);
  label_new(a, panel, title ? title : "Open file", 1, 1);

  /* path bar */
  d.path_input = pui_widget_new(a, panel, "input");
  d.path_input->text = pui_strdup(d.dir);
  d.path_input->has_h = 1;
  d.path_input->h = 30;

  /* file list */
  d.list = pui_widget_new(a, panel, "list");
  d.list->has_h = 1;
  d.list->h = 300;
  d.list->grow = 1;
  d.list->shrink = 1;
  d.list->pad[0] = d.list->pad[1] = d.list->pad[2] = d.list->pad[3] = 4;
  {
    PuiTableSt *st = (PuiTableSt *)d.list->st;
    st->ncols = 1;
    st->cols = (char **)calloc(1, sizeof(char *));
    st->cols[0] = pui_strdup("");
    st->sel_row = -1;
    st->rows = (char ***)calloc(1, sizeof(char **));
    st->rowcap = 0;
    st->nrows = 0;
  }

  /* filename + filter row */
  PuiWidget *row = pui_widget_new(a, panel, "hbox");
  row->gap = 8;
  row->has_h = 1;
  row->h = 32;
  row->grow = 0;
  d.name_input = pui_widget_new(a, row, "input");
  d.name_input->grow = 1;
  d.name_input->has_h = 1;
  d.name_input->h = 30;
  d.name_input->text = pui_strdup(prefill);

  if (d.nfilt > 0) {
    d.filter = pui_widget_new(a, row, "dropdown");
    d.filter->has_w = 1;
    d.filter->w = 160;
    d.filter->shrink = 0;
    d.filter->grow = 0;
    PuiDropSt *ds = (PuiDropSt *)d.filter->st;
    ds->n = d.nfilt;
    ds->cap = d.nfilt;
    ds->items = (char **)calloc((size_t)d.nfilt, sizeof(char *));
    for (int i = 0; i < d.nfilt; i++) ds->items[i] = pui_strdup(d.flab[i]);
    ds->sel = 0;
    d.filter->text = pui_strdup(d.flab[0]);
  }

  /* buttons */
  PuiWidget *btns = pui_widget_new(a, panel, "hbox");
  btns->gap = 10;
  btns->justify = 1;
  btns->grow = 0;
  btns->shrink = 0;
  btns->has_h = 1;
  btns->h = 34;
  PuiWidget *cancel = button_new(a, btns, "Cancel");
  cancel->pad[1] = cancel->pad[3] = 16;
  d.ok_btn = button_new(a, btns, mode == 2 ? "Select" : "Open");
  d.ok_btn->pad[1] = d.ok_btn->pad[3] = 20;

  /* initial listing */
  dir_scan(&d);
  file_list_refresh(a, &d);

  modal_loop(a, &d, file_event, d.path_input);

  char *result_path = NULL;
  if (d.result == 0 && d.path) result_path = d.path;
  else {
    free(d.path);
    result_path = pui_strdup(""); /* cancel: empty string, not failure */
  }
  for (int i = 0; i < d.nfilt; i++) { free(d.flab[i]); free(d.fext[i]); }
  free(d.flab);
  free(d.fext);
  free(d.enames);
  free(d.edir);
  modal_cleanup(a, bd);
  return result_path;
}
