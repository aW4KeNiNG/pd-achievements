#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include "fake_pd.h"

/* ---------- allocator with tracking ---------- */
#define MAX_ALLOCS 8192
static struct { void* p; size_t n; } allocs[MAX_ALLOCS];
static int alloc_live;
static size_t alloc_bytes;
static int error_calls;

static int alloc_find(void* p) { for (int i = 0; i < MAX_ALLOCS; i++) if (allocs[i].p == p) return i; return -1; }

static void* fk_realloc(void* p, size_t n)
{
	if (p == NULL && n == 0) return NULL;
	if (n == 0) {
		int i = alloc_find(p);
		if (i < 0) { fprintf(stderr, "fake_pd: free of unknown pointer %p\n", p); abort(); }
		alloc_bytes -= allocs[i].n; allocs[i].p = NULL; alloc_live--;
		memset(p, 0xDD, allocs[i].n);   /* poison: reads after free see garbage */
		free(p);
		return NULL;
	}
	if (p == NULL) {
		void* q = malloc(n);
		int i = alloc_find(NULL);
		allocs[i].p = q; allocs[i].n = n; alloc_live++; alloc_bytes += n;
		return q;
	}
	int i = alloc_find(p);
	if (i < 0) { fprintf(stderr, "fake_pd: realloc of unknown pointer %p\n", p); abort(); }
	void* q = realloc(p, n);
	alloc_bytes += n - allocs[i].n; allocs[i].p = q; allocs[i].n = n;
	return q;
}
int fake_alloc_live(void) { return alloc_live; }
size_t fake_alloc_bytes(void) { return alloc_bytes; }

/* ---------- log ---------- */
static char logbuf[1 << 16];
static size_t loglen;
static void fk_log(const char* fmt, ...)
{
	va_list a; va_start(a, fmt);
	int n = vsnprintf(logbuf + loglen, sizeof logbuf - loglen - 1, fmt, a);
	va_end(a);
	if (n < 0) return;
	if (getenv("FAKE_PD_VERBOSE")) printf("    [log] %s\n", logbuf + loglen);
	loglen += (size_t)n; if (loglen >= sizeof logbuf - 2) loglen = sizeof logbuf - 2;
	logbuf[loglen++] = '\n'; logbuf[loglen] = 0;
}
static void fk_error(const char* fmt, ...)
{
	va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); fputc('\n', stderr);
	error_calls++;
}
const char* fake_log(void) { return logbuf; }
int fake_log_contains(const char* s) { return strstr(logbuf, s) != NULL; }
void fake_log_clear(void) { loglen = 0; logbuf[0] = 0; }
int fake_error_count(void) { return error_calls; }

static int fk_vaformat(char** out, const char* fmt, va_list a)
{
	va_list b; va_copy(b, a);
	int n = vsnprintf(NULL, 0, fmt, b);
	va_end(b);
	*out = fk_realloc(NULL, (size_t)n + 1);
	vsnprintf(*out, (size_t)n + 1, fmt, a);
	return n;
}
static int fk_format(char** out, const char* fmt, ...)
{
	va_list a; va_start(a, fmt);
	int n = fk_vaformat(out, fmt, a);
	va_end(a);
	return n;
}

/* ---------- clock ---------- */
static unsigned int now_secs;
void fake_set_time(unsigned int s) { now_secs = s; }
static unsigned int fk_epoch(unsigned int* ms) { if (ms) *ms = 0; return now_secs; }
static double now_ms;   /* getCurrentTimeMilliseconds; fractional so frame steps don't drift */
void fake_set_ms(unsigned int ms) { now_ms = ms; }
void fake_advance_ms(double ms) { now_ms += ms; }
static unsigned int fk_current_ms(void) { return (unsigned int)now_ms; }
static void fk_epoch_to_dt(uint32_t epoch, struct PDDateTime* dt)
{
	time_t t = (time_t)946684800u + (time_t)epoch;   /* 2000-01-01T00:00:00Z */
	struct tm* g = gmtime(&t);
	dt->year = (uint16_t)(g->tm_year + 1900); dt->month = (uint8_t)(g->tm_mon + 1); dt->day = (uint8_t)g->tm_mday;
	dt->weekday = (uint8_t)(g->tm_wday == 0 ? 7 : g->tm_wday);
	dt->hour = (uint8_t)g->tm_hour; dt->minute = (uint8_t)g->tm_min; dt->second = (uint8_t)g->tm_sec;
}

/* ---------- input ---------- */
static PDButtons btn_current, btn_pushed;
static float crank_change;
void fake_set_buttons(PDButtons current, PDButtons pushed) { btn_current = current; btn_pushed = pushed; }
void fake_set_crank(float change) { crank_change = change; }
static void fk_buttons(PDButtons* current, PDButtons* pushed, PDButtons* released)
{
	if (current) *current = btn_current;
	if (pushed) *pushed = btn_pushed;
	if (released) *released = 0;
	btn_pushed = 0;
}
static float fk_crank(void) { float c = crank_change; crank_change = 0.0f; return c; }
static float fk_crank_angle(void) { return 0.0f; }
static int fk_crank_docked(void) { return 0; }

static const struct playdate_sys fake_sys = {
	.getCurrentTimeMilliseconds = fk_current_ms,
	.getButtonState = fk_buttons,
	.getCrankChange = fk_crank,
	.getCrankAngle = fk_crank_angle,
	.isCrankDocked = fk_crank_docked,
	.realloc = fk_realloc,
	.formatString = fk_format,
	.vaFormatString = fk_vaformat,
	.logToConsole = fk_log,
	.error = fk_error,
	.getSecondsSinceEpoch = fk_epoch,
	.convertEpochToDateTime = fk_epoch_to_dt,
};

/* ---------- in-memory file system ---------- */
#define MAX_FILES 256
#define MAX_PATH_LEN 256
typedef struct { char path[MAX_PATH_LEN]; int is_dir; int used; uint8_t* data; size_t size; size_t cap; } fs_entry;
static fs_entry files[MAX_FILES];
static const char* last_err = "";

static fs_entry* fs_find(const char* path)
{
	for (int i = 0; i < MAX_FILES; i++) if (files[i].used && strcmp(files[i].path, path) == 0) return &files[i];
	return NULL;
}
static fs_entry* fs_find_dir(const char* path)   /* accepts with or without trailing slash */
{
	char tmp[MAX_PATH_LEN]; size_t n = strlen(path);
	if (n == 0 || n >= MAX_PATH_LEN - 1) return NULL;
	memcpy(tmp, path, n + 1);
	if (tmp[n - 1] != '/') { tmp[n] = '/'; tmp[n + 1] = 0; }
	fs_entry* e = fs_find(tmp);
	return (e && e->is_dir) ? e : NULL;
}
static int fs_is_root(const char* dir)   /* implicit roots always exist */
{
	return strcmp(dir, "") == 0 || strcmp(dir, "data:") == 0 || strcmp(dir, "bundle:") == 0 ||
	       strcmp(dir, "/Shared") == 0 || strcmp(dir, "/Shared/") == 0 || strcmp(dir, "/") == 0;
}
static int fs_parent_exists(const char* path)
{
	char tmp[MAX_PATH_LEN]; size_t n = strlen(path);
	memcpy(tmp, path, n + 1);
	if (n > 0 && tmp[n - 1] == '/') tmp[--n] = 0;
	char* slash = strrchr(tmp, '/');
	if (!slash) { char* colon = strchr(tmp, ':'); if (colon) { colon[1] = 0; return fs_is_root(tmp); } return 1; }
	slash[0] = 0;
	if (fs_is_root(tmp)) return 1;
	{ char* colon = strchr(tmp, ':'); if (colon && colon[1] == 0) return 1; }
	return fs_find_dir(tmp) != NULL;
}
static fs_entry* fs_new(const char* path, int is_dir)
{
	for (int i = 0; i < MAX_FILES; i++) if (!files[i].used) {
		files[i].used = 1; files[i].is_dir = is_dir; files[i].data = NULL; files[i].size = 0; files[i].cap = 0;
		strncpy(files[i].path, path, MAX_PATH_LEN - 1); files[i].path[MAX_PATH_LEN - 1] = 0;
		return &files[i];
	}
	fprintf(stderr, "fake_pd: too many files\n"); abort();
}
static void fs_free_entry(fs_entry* e) { free(e->data); memset(e, 0, sizeof *e); }
static void fs_write_bytes(fs_entry* e, size_t pos, const void* data, size_t len)
{
	if (pos + len > e->cap) { e->cap = (pos + len) * 2 + 64; e->data = realloc(e->data, e->cap); }
	memcpy(e->data + pos, data, len);
	if (pos + len > e->size) e->size = pos + len;
}
static void fs_mkdir_p_test(const char* path)   /* test helper: creates all levels */
{
	char tmp[MAX_PATH_LEN]; strncpy(tmp, path, MAX_PATH_LEN - 1); tmp[MAX_PATH_LEN - 1] = 0;
	size_t n = strlen(tmp);
	if (n == 0) return;
	if (tmp[n - 1] != '/') { tmp[n] = '/'; tmp[n + 1] = 0; }
	char* start = strchr(tmp, ':'); start = start ? start + 1 : tmp;
	if (*start == '/') start++;
	for (char* p = strchr(start, '/'); p; p = strchr(p + 1, '/')) {
		char save = p[1]; p[1] = 0;
		if (!fs_is_root(tmp) && !fs_find(tmp)) fs_new(tmp, 1);
		p[1] = save;
	}
}

void fake_fs_put(const char* path, const void* data, size_t len)
{
	char dir[MAX_PATH_LEN]; strncpy(dir, path, MAX_PATH_LEN - 1); dir[MAX_PATH_LEN - 1] = 0;
	char* slash = strrchr(dir, '/');
	if (slash) { slash[1] = 0; fs_mkdir_p_test(dir); }
	fs_entry* e = fs_find(path);
	if (!e) e = fs_new(path, 0);
	e->size = 0; fs_write_bytes(e, 0, data, len);
}
void fake_fs_put_str(const char* path, const char* s) { fake_fs_put(path, s, strlen(s)); }
void fake_fs_mkdir(const char* path) { fs_mkdir_p_test(path); }
const char* fake_fs_get(const char* path, size_t* len)
{
	fs_entry* e = fs_find(path);
	if (!e || e->is_dir) { if (len) *len = 0; return NULL; }
	if (len) *len = e->size;
	fs_write_bytes(e, e->size, "", 1); e->size--;   /* NUL-terminate without counting it */
	return (const char*)e->data;
}
int fake_fs_exists(const char* path) { return fs_find(path) != NULL || fs_find_dir(path) != NULL; }
int fake_fs_is_dir(const char* path) { return fs_find_dir(path) != NULL; }
int fake_fs_count(void) { int c = 0; for (int i = 0; i < MAX_FILES; i++) if (files[i].used) c++; return c; }
void fake_fs_dump(void) { for (int i = 0; i < MAX_FILES; i++) if (files[i].used) printf("    fs: %s (%lu)\n", files[i].path, (unsigned long)files[i].size); }

int fake_fs_put_host_file(const char* fake_path, const char* host_path)
{
	FILE* f = fopen(host_path, "rb");
	if (!f) return 0;
	fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
	char* buf = malloc((size_t)n + 1);
	size_t got = fread(buf, 1, (size_t)n, f);
	fclose(f);
	fake_fs_put(fake_path, buf, got);
	free(buf);
	return 1;
}

int fake_fs_export(const char* fake_path, const char* host_path)
{
	size_t n; const char* data = fake_fs_get(fake_path, &n);
	if (!data) return 0;
	FILE* f = fopen(host_path, "wb");
	if (!f) return 0;
	fwrite(data, 1, n, f);
	fclose(f);
	return 1;
}

/* resolution of SDK paths to namespaced paths */
static void resolve(const char* path, const char* ns, char* out)
{
	if (path[0] == '/') { strncpy(out, path, MAX_PATH_LEN - 1); out[MAX_PATH_LEN - 1] = 0; return; }
	snprintf(out, MAX_PATH_LEN, "%s%s", ns, path);
}

typedef struct { fs_entry* e; size_t pos; int writable; } fs_handle;

static SDFile* fk_open(const char* path, FileOptions mode)
{
	char r[MAX_PATH_LEN];
	fs_entry* e = NULL;
	int writable = (mode & (kFileWrite | kFileAppend)) != 0;
	if (writable) {
		resolve(path, "data:", r);
		if (!fs_parent_exists(r)) { last_err = "No such directory"; return NULL; }
		e = fs_find(r);
		if (e && e->is_dir) { last_err = "Is a directory"; return NULL; }
		if (!e) e = fs_new(r, 0);
		if (mode & kFileWrite) e->size = 0;
	} else {
		if (mode & kFileReadData) { resolve(path, "data:", r); e = fs_find(r); }
		if (!e && (mode & kFileRead)) { resolve(path, "bundle:", r); e = fs_find(r); }
		if (!e) { last_err = "No such file"; return NULL; }
		if (e->is_dir) { last_err = "Is a directory"; return NULL; }
	}
	fs_handle* h = malloc(sizeof *h);
	h->e = e; h->pos = (mode & kFileAppend) ? e->size : 0; h->writable = writable;
	return (SDFile*)h;
}
static int fk_close(SDFile* f) { free(f); return 0; }
static int fk_read(SDFile* f, void* buf, unsigned int len)
{
	fs_handle* h = (fs_handle*)f;
	size_t avail = h->e->size > h->pos ? h->e->size - h->pos : 0;
	if (len > avail) len = (unsigned)avail;
	memcpy(buf, h->e->data + h->pos, len); h->pos += len;
	return (int)len;
}
static int fk_write(SDFile* f, const void* buf, unsigned int len)
{
	fs_handle* h = (fs_handle*)f;
	if (!h->writable) { last_err = "Not writable"; return -1; }
	fs_write_bytes(h->e, h->pos, buf, len); h->pos += len;
	return (int)len;
}
static int fk_flush(SDFile* f) { (void)f; return 0; }
static int fk_tell(SDFile* f) { return (int)((fs_handle*)f)->pos; }
static int fk_seek(SDFile* f, int pos, int whence)
{
	fs_handle* h = (fs_handle*)f;
	long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long)h->pos : (long)h->e->size;
	if (base + pos < 0) return -1;
	h->pos = (size_t)(base + pos); return 0;
}
static int fk_stat(const char* path, FileStat* st)
{
	char r[MAX_PATH_LEN]; fs_entry* e;
	resolve(path, "data:", r);
	{ size_t n = strlen(r); if (n > 1 && r[n - 1] == '/') r[n - 1] = 0; }
	if (fs_is_root(r)) { memset(st, 0, sizeof *st); st->isdir = 1; return 0; }
	e = fs_find(r); if (!e) e = fs_find_dir(r);
	if (!e && path[0] != '/') { resolve(path, "bundle:", r); e = fs_find(r); if (!e) e = fs_find_dir(r); }
	if (!e) { last_err = "No such file"; return -1; }
	memset(st, 0, sizeof *st); st->isdir = e->is_dir; st->size = (unsigned)e->size;
	return 0;
}
static int fk_mkdir(const char* path)
{
	char r[MAX_PATH_LEN]; resolve(path, "data:", r);
	size_t n = strlen(r);
	if (n > 0 && r[n - 1] == '/') r[--n] = 0;
	if (fs_is_root(r)) return 0;
	if (fs_find_dir(r)) return 0;
	if (!fs_parent_exists(r)) { last_err = "No such directory"; return -1; }
	r[n] = '/'; r[n + 1] = 0;
	fs_new(r, 1);
	return 0;
}
static int fk_listfiles(const char* path, void (*cb)(const char*, void*), void* ud, int showhidden)
{
	char r[MAX_PATH_LEN]; resolve(path, "data:", r);
	size_t n = strlen(r);
	if (n == 0 || r[n - 1] != '/') { r[n] = '/'; r[n + 1] = 0; n++; }
	if (!fs_is_root(r) && !fs_find(r)) { last_err = "No such directory"; return -1; }
	for (int i = 0; i < MAX_FILES; i++) {
		if (!files[i].used || strncmp(files[i].path, r, n) != 0) continue;
		const char* rest = files[i].path + n;
		if (rest[0] == 0) continue;
		const char* slash = strchr(rest, '/');
		if (slash && slash[1] != 0) continue;
		if (!showhidden && rest[0] == '.') continue;
		cb(rest, ud);
	}
	return 0;
}
static int fk_unlink(const char* path, int recursive)
{
	char r[MAX_PATH_LEN]; resolve(path, "data:", r);
	fs_entry* e = fs_find(r);
	if (!e) e = fs_find_dir(r);
	if (!e) { last_err = "No such file"; return -1; }
	if (e->is_dir && recursive) {
		size_t n = strlen(e->path);
		for (int i = 0; i < MAX_FILES; i++)
			if (files[i].used && &files[i] != e && strncmp(files[i].path, e->path, n) == 0) fs_free_entry(&files[i]);
	}
	fs_free_entry(e);
	return 0;
}
static const char* fk_geterr(void) { return last_err; }

static const struct playdate_file fake_file = {
	.geterr = fk_geterr, .listfiles = fk_listfiles, .stat = fk_stat, .mkdir = fk_mkdir, .unlink = fk_unlink,
	.open = fk_open, .close = fk_close, .read = fk_read, .write = fk_write, .flush = fk_flush, .tell = fk_tell, .seek = fk_seek,
};

/* ---------- display ---------- */
static int scale = 1;
static float refresh = 30.0f;
void fake_set_scale(int s) { scale = s; }
void fake_set_refresh_rate(float r) { refresh = r; }
int fake_get_scale(void) { return scale; }
float fake_get_refresh_rate(void) { return refresh; }
static int fk_width(void) { return 400 / scale; }
static int fk_height(void) { return 240 / scale; }
static void fk_set_scale(unsigned int s) { scale = (int)s; }
static void fk_set_refresh(float r) { refresh = r; }
static float fk_get_refresh(void) { return refresh; }
static const struct playdate_display fake_display = {
	.getWidth = fk_width, .getHeight = fk_height, .setScale = fk_set_scale,
	.setRefreshRate = fk_set_refresh, .getRefreshRate = fk_get_refresh,
};

/* ---------- graphics: fake bitmaps + no-op drawing with call counters ---------- */
typedef struct { char path[256]; int width, height; LCDBitmap* mask; } fake_bitmap;
typedef struct { char path[256]; int count, width, height; fake_bitmap cell; } fake_table;
static int bitmaps_live;
static int ctx_depth;
static int last_draw_x, last_draw_y;
static int last_rrect_x, last_rrect_w;
static struct { const char* name; int count; } gfx_counts[] = {
	{ "drawBitmap", 0 }, { "fillRoundRect", 0 }, { "drawRoundRect", 0 }, { "drawTextInRect", 0 }, { "fillRect", 0 },
	{ "setStencilImage", 0 }, { "setDrawMode", 0 }, { "pushContext", 0 }, { "popContext", 0 }, { "drawText", 0 },
	{ "fillPolygon", 0 }, { "drawScaledBitmap", 0 }, { NULL, 0 } };
static void count(const char* n) { for (int i = 0; gfx_counts[i].name; i++) if (strcmp(gfx_counts[i].name, n) == 0) { gfx_counts[i].count++; return; } }
int fake_gfx_calls(const char* n) { for (int i = 0; gfx_counts[i].name; i++) if (strcmp(gfx_counts[i].name, n) == 0) return gfx_counts[i].count; return -1; }
void fake_gfx_last_draw_xy(int* x, int* y) { if (x) *x = last_draw_x; if (y) *y = last_draw_y; }
void fake_gfx_last_rrect(int* x, int* w) { if (x) *x = last_rrect_x; if (w) *w = last_rrect_w; }

static fake_bitmap* bm_new(int w, int h, const char* path)
{
	fake_bitmap* b = calloc(1, sizeof *b);
	if (path) strncpy(b->path, path, sizeof b->path - 1);
	b->width = w; b->height = h;
	bitmaps_live++;
	return b;
}
static fs_entry* find_asset(const char* path, const char* ext)
{
	char with_ext[MAX_PATH_LEN]; snprintf(with_ext, sizeof with_ext, "%s%s", path, ext);
	if (path[0] == '/') return fs_find(with_ext);
	char r[MAX_PATH_LEN]; resolve(with_ext, "bundle:", r);
	return fs_find(r);
}
static LCDBitmap* fk_load_bitmap(const char* path, const char** outerr)
{
	fs_entry* e = find_asset(path, ".pdi");
	if (!e || e->is_dir) { if (outerr) *outerr = "No such file"; return NULL; }
	return (LCDBitmap*)bm_new(32, 32, path);
}
static void fk_free_bitmap(LCDBitmap* b) { if (b) { free(b); bitmaps_live--; } }
static LCDBitmap* fk_new_bitmap(int w, int h, LCDColor bg) { (void)bg; return (LCDBitmap*)bm_new(w, h, NULL); }
static LCDBitmap* fk_copy_bitmap(LCDBitmap* b) { fake_bitmap* s = (fake_bitmap*)b; return (LCDBitmap*)bm_new(s->width, s->height, s->path); }
static void fk_get_bitmap_data(LCDBitmap* b, int* w, int* h, int* rb, uint8_t** mask, uint8_t** data)
{ fake_bitmap* s = (fake_bitmap*)b; if (w) *w = s->width; if (h) *h = s->height; if (rb) *rb = (s->width + 7) / 8; if (mask) *mask = NULL; if (data) *data = NULL; }
static int fk_set_bitmap_mask(LCDBitmap* b, LCDBitmap* m) { ((fake_bitmap*)b)->mask = m; return 1; }
static LCDBitmap* fk_get_bitmap_mask(LCDBitmap* b) { return ((fake_bitmap*)b)->mask; }
const char* fake_bitmap_path(LCDBitmap* b) { return ((fake_bitmap*)b)->path; }
int fake_bitmap_width(LCDBitmap* b) { return ((fake_bitmap*)b)->width; }
int fake_bitmap_height(LCDBitmap* b) { return ((fake_bitmap*)b)->height; }
int fake_bitmaps_live(void) { return bitmaps_live; }

static LCDBitmapTable* fk_load_table(const char* path, const char** outerr)
{
	char probe[MAX_PATH_LEN]; snprintf(probe, sizeof probe, "%s-table-32-32", path);
	fs_entry* e = find_asset(probe, ".pdi");
	if (!e) { snprintf(probe, sizeof probe, "%s-table-15-15", path); e = find_asset(probe, ".pdi"); }
	if (!e) { if (outerr) *outerr = "No such file"; return NULL; }
	fake_table* t = calloc(1, sizeof *t);
	strncpy(t->path, path, sizeof t->path - 1);
	t->count = 8; t->width = 32; t->height = 32; t->cell.width = 32; t->cell.height = 32;
	return (LCDBitmapTable*)t;
}
static void fk_free_table(LCDBitmapTable* t) { free(t); }
static LCDBitmap* fk_table_bitmap(LCDBitmapTable* t, int i) { fake_table* ft = (fake_table*)t; return (i >= 0 && i < ft->count) ? (LCDBitmap*)&ft->cell : NULL; }
static void fk_table_info(LCDBitmapTable* t, int* count, int* w) { fake_table* ft = (fake_table*)t; if (count) *count = ft->count; if (w) *w = ft->width; }

typedef struct { char path[256]; } fake_font;
static LCDFont* fk_load_font(const char* path, const char** outerr)
{
	if (strncmp(path, "/System/Fonts/", 14) != 0 && !find_asset(path, ".pft")) { if (outerr) *outerr = "No such font"; return NULL; }
	fake_font* f = calloc(1, sizeof *f); strncpy(f->path, path, sizeof f->path - 1); return (LCDFont*)f;
}
static int cur_tracking;
static int fk_text_width(LCDFont* f, const void* text, size_t len, PDStringEncoding enc, int tracking) { (void)f; (void)text; (void)enc; return (int)len * 6 + (len > 1 ? ((int)len - 1) * tracking : 0); }
static uint8_t fk_font_height(LCDFont* f) { (void)f; return 12; }
static int fk_text_height(LCDFont* f, const void* text, size_t len, int maxwidth, PDStringEncoding enc, PDTextWrappingMode wrap, int tracking, int leading)
{ (void)wrap; int w = fk_text_width(f, text, len, enc, tracking); if (maxwidth <= 0) maxwidth = 1; int lines = (w + maxwidth - 1) / maxwidth; if (lines < 1) lines = 1; return lines * (12 + leading); }
static void fk_set_font(LCDFont* f) { (void)f; }
static void fk_set_tracking(int t) { cur_tracking = t; }
static int fk_get_tracking(void) { return cur_tracking; }
static void fk_set_leading(int l) { (void)l; }
static int fk_draw_text(const void* t, size_t len, PDStringEncoding e, int x, int y) { (void)t; (void)e; (void)x; (void)y; count("drawText"); return (int)len * 6; }
static void fk_draw_text_rect(const void* t, size_t len, PDStringEncoding e, int x, int y, int w, int h, PDTextWrappingMode wrap, PDTextAlignment a)
{ (void)t; (void)len; (void)e; (void)x; (void)y; (void)w; (void)h; (void)wrap; (void)a; count("drawTextInRect"); }

static void fk_push(LCDBitmap* b) { (void)b; ctx_depth++; count("pushContext"); }
static void fk_pop(void) { ctx_depth--; count("popContext"); }
static void fk_draw_bitmap(LCDBitmap* b, int x, int y, LCDBitmapFlip f) { (void)b; (void)f; last_draw_x = x; last_draw_y = y; count("drawBitmap"); }
static void fk_draw_scaled(LCDBitmap* b, int x, int y, float xs, float ys) { (void)b; (void)x; (void)y; (void)xs; (void)ys; count("drawScaledBitmap"); }
static void fk_fill_rect(int x, int y, int w, int h, LCDColor c) { (void)x; (void)y; (void)w; (void)h; (void)c; count("fillRect"); }
static void fk_draw_rect(int x, int y, int w, int h, LCDColor c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static void fk_fill_rrect(int x, int y, int w, int h, int r, LCDColor c) { (void)x; (void)y; (void)w; (void)h; (void)r; (void)c; count("fillRoundRect"); }
static void fk_draw_rrect(int x, int y, int w, int h, int r, int lw, LCDColor c) { last_rrect_x = x; last_rrect_w = w; (void)y; (void)h; (void)r; (void)lw; (void)c; count("drawRoundRect"); }
static void fk_fill_poly(int n, int* coords, LCDColor c, LCDPolygonFillRule r) { (void)n; (void)coords; (void)c; (void)r; count("fillPolygon"); }
static void fk_clear(LCDColor c) { (void)c; }
static void fk_clear_bitmap(LCDBitmap* b, LCDColor c) { (void)b; (void)c; }
static LCDBitmapDrawMode fk_draw_mode(LCDBitmapDrawMode m) { (void)m; count("setDrawMode"); return kDrawModeCopy; }
static void fk_stencil(LCDBitmap* b, int tile)
{
	/* The real SDK crashes on a tiled stencil whose width is not a multiple of 32. */
	if (b && tile && ((fake_bitmap*)b)->width % 32 != 0) fk_error("setStencilImage: tiled stencil width %d is not a multiple of 32", ((fake_bitmap*)b)->width);
	count("setStencilImage");
}
static void fk_clip(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
static void fk_clear_clip(void) { }
static LCDBitmap* fk_copy_fb(void) { return (LCDBitmap*)bm_new(400, 240, "framebuffer"); }
static void fk_set_line_cap(LCDLineCapStyle s) { (void)s; }
static void fk_set_pixel(int x, int y, LCDColor c) { (void)x; (void)y; (void)c; }

static const struct playdate_graphics fake_graphics = {
	.setPixel = fk_set_pixel,
	.clear = fk_clear, .setDrawMode = fk_draw_mode, .setClipRect = fk_clip, .clearClipRect = fk_clear_clip, .setLineCapStyle = fk_set_line_cap,
	.setFont = fk_set_font, .setTextTracking = fk_set_tracking, .pushContext = fk_push, .popContext = fk_pop,
	.drawBitmap = fk_draw_bitmap, .drawRect = fk_draw_rect, .fillRect = fk_fill_rect, .drawScaledBitmap = fk_draw_scaled, .drawText = fk_draw_text,
	.newBitmap = fk_new_bitmap, .freeBitmap = fk_free_bitmap, .loadBitmap = fk_load_bitmap, .copyBitmap = fk_copy_bitmap,
	.getBitmapData = fk_get_bitmap_data, .clearBitmap = fk_clear_bitmap,
	.freeBitmapTable = fk_free_table, .loadBitmapTable = fk_load_table, .getTableBitmap = fk_table_bitmap,
	.loadFont = fk_load_font, .getTextWidth = fk_text_width, .copyFrameBufferBitmap = fk_copy_fb,
	.fillPolygon = fk_fill_poly, .getFontHeight = fk_font_height, .setTextLeading = fk_set_leading,
	.setBitmapMask = fk_set_bitmap_mask, .getBitmapMask = fk_get_bitmap_mask, .setStencilImage = fk_stencil,
	.getTextTracking = fk_get_tracking, .getBitmapTableInfo = fk_table_info,
	.drawTextInRect = fk_draw_text_rect, .getTextHeightForMaxWidth = fk_text_height,
	.drawRoundRect = fk_draw_rrect, .fillRoundRect = fk_fill_rrect,
};

/* ---------- sound ---------- */
typedef struct { char path[256]; } fake_sample;
typedef struct { fake_sample* sample; float vol; int playing; } fake_player;
static int players_live, play_count;
static char last_play_path[256]; static float last_play_vol, last_play_rate;

static AudioSample* fk_sample_load(const char* path)
{
	if (!find_asset(path, ".pda") && !find_asset(path, ".wav")) return NULL;
	fake_sample* s = calloc(1, sizeof *s); strncpy(s->path, path, sizeof s->path - 1); return (AudioSample*)s;
}
static void fk_sample_free(AudioSample* s) { free(s); }
static SamplePlayer* fk_player_new(void) { players_live++; return (SamplePlayer*)calloc(1, sizeof(fake_player)); }
static void fk_player_free(SamplePlayer* p) { if (p) { free(p); players_live--; } }
static void fk_player_set_sample(SamplePlayer* p, AudioSample* s) { ((fake_player*)p)->sample = (fake_sample*)s; }
static int fk_player_play(SamplePlayer* p, int repeat, float rate)
{
	(void)repeat; fake_player* fp = (fake_player*)p; fp->playing = 1; play_count++;
	strncpy(last_play_path, fp->sample ? fp->sample->path : "", sizeof last_play_path - 1); last_play_vol = fp->vol; last_play_rate = rate; return 1;
}
static int fk_player_playing(SamplePlayer* p) { return ((fake_player*)p)->playing; }
static void fk_player_stop(SamplePlayer* p) { ((fake_player*)p)->playing = 0; }
static void fk_player_volume(SamplePlayer* p, float l, float r) { (void)r; ((fake_player*)p)->vol = l; }
void fake_sound_last_play(const char** path, float* vol, float* rate) { if (path) *path = last_play_path; if (vol) *vol = last_play_vol; if (rate) *rate = last_play_rate; }
int fake_sound_play_count(void) { return play_count; }
int fake_players_live(void) { return players_live; }

static const struct playdate_sound_sample fake_sample_api = { .load = fk_sample_load, .freeSample = fk_sample_free };
static const struct playdate_sound_sampleplayer fake_player_api = {
	.newPlayer = fk_player_new, .freePlayer = fk_player_free, .setSample = fk_player_set_sample, .play = fk_player_play,
	.isPlaying = fk_player_playing, .stop = fk_player_stop, .setVolume = fk_player_volume };
static const struct playdate_sound fake_sound = { .sample = &fake_sample_api, .sampleplayer = &fake_player_api };

/* ---------- api ---------- */
static PlaydateAPI api;

void fake_pd_reset(void)
{
	for (int i = 0; i < MAX_FILES; i++) if (files[i].used) fs_free_entry(&files[i]);
	for (int i = 0; i < MAX_ALLOCS; i++) if (allocs[i].p) { free(allocs[i].p); allocs[i].p = NULL; }
	alloc_live = 0; alloc_bytes = 0; error_calls = 0; bitmaps_live = 0;
	ctx_depth = 0; last_draw_x = last_draw_y = 0; last_rrect_x = last_rrect_w = 0; cur_tracking = 0;
	for (int i = 0; gfx_counts[i].name; i++) gfx_counts[i].count = 0;
	players_live = 0; play_count = 0; last_play_path[0] = 0;
	btn_current = 0; btn_pushed = 0; crank_change = 0.0f;
	fake_log_clear();
	now_secs = 0; now_ms = 0; scale = 1; refresh = 30.0f; last_err = "";
}

PlaydateAPI* fake_pd_get(void) { return &api; }

PlaydateAPI* fake_pd_create(void)
{
	memset(&api, 0, sizeof api);
	api.system = &fake_sys;
	api.file = &fake_file;
	api.display = &fake_display;
	api.graphics = &fake_graphics;
	api.sound = &fake_sound;
	api.json = &fake_json_api;
	fake_pd_reset();
	return &api;
}
