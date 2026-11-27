/*
	PlaydateSquad Achievements Library — C reference implementation
	Internal helpers: memory, paths, files, pdxinfo, logging.

	Released to the public domain under the Unlicense <https://unlicense.org>.
*/
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "pda_internal.h"

/* ---------- memory ---------- */
void* pda__alloc(PlaydateAPI* pd, size_t size)
{
	void* p = pd->system->realloc(NULL, size);
	if (p) memset(p, 0, size);
	return p;
}

void pda__free(PlaydateAPI* pd, void* p)
{
	if (p) pd->system->realloc(p, 0);
}

char* pda__strdup(PlaydateAPI* pd, const char* s)
{
	if (!s) return NULL;
	size_t n = strlen(s) + 1;
	char* d = pd->system->realloc(NULL, n);
	if (d) memcpy(d, s, n);
	return d;
}

/* Uses the SDK formatter: on the device, libc's vsnprintf drags newlib's stdio syscalls into the link. */
char* pda__format(PlaydateAPI* pd, const char* fmt, ...)
{
	char* out = NULL;
	va_list args;
	va_start(args, fmt);
	int n = pd->system->vaFormatString(&out, fmt, args);
	va_end(args);
	if (n < 0) { pda__free(pd, out); return NULL; }
	return out;
}

/* ---------- paths ---------- */
char* pda__path_game_root(PlaydateAPI* pd, const char* game_id)
{
	return pda__format(pd, "%s%s/", PDA_SHARED_ROOT, game_id);
}

char* pda__path_data_file(PlaydateAPI* pd, const char* game_id)
{
	return pda__format(pd, "%s%s/%s", PDA_SHARED_ROOT, game_id, PDA_DATA_FILE_NAME);
}

char* pda__path_images_dir(PlaydateAPI* pd, const char* game_id)
{
	return pda__format(pd, "%s%s/%s", PDA_SHARED_ROOT, game_id, PDA_IMAGES_SUBDIR);
}

char* pda__path_images_version(PlaydateAPI* pd, const char* game_id)
{
	return pda__format(pd, "%s%s/%s%s", PDA_SHARED_ROOT, game_id, PDA_IMAGES_SUBDIR, PDA_IMAGES_VERSION_FILE);
}

/* Lua: str:gsub("%.%w+$", "") .. new_ext — strips a trailing ".alnum" only if it follows the last path segment */
char* pda__force_extension(PlaydateAPI* pd, const char* path, const char* ext)
{
	const char* dot = strrchr(path, '.');
	const char* slash = strrchr(path, '/');
	size_t stem = strlen(path);
	if (dot && (!slash || dot > slash) && dot[1] != 0) {
		bool alnum = true;
		for (const char* q = dot + 1; *q; q++)
			if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '_')) { alnum = false; break; }
		if (alnum) stem = (size_t)(dot - path);
	}
	return pda__format(pd, "%.*s%s", (int)stem, path, ext);
}

char* pda__dirname(PlaydateAPI* pd, const char* path)
{
	size_t n = strlen(path);
	while (n > 0 && path[n - 1] != '/' && path[n - 1] != '\\') n--;
	return pda__format(pd, "%.*s", (int)n, path);
}

/* ---------- files ---------- */
bool pda__file_exists(PlaydateAPI* pd, const char* path)
{
	FileStat st;
	return pd->file->stat(path, &st) == 0 && st.isdir == 0;
}

bool pda__dir_exists(PlaydateAPI* pd, const char* path)
{
	FileStat st;
	return pd->file->stat(path, &st) == 0 && st.isdir != 0;
}

bool pda__mkdir_p(PlaydateAPI* pd, const char* path)
{
	char buf[512];
	size_t n = strlen(path);
	if (n == 0) return true;
	if (n >= sizeof buf) return false;
	memcpy(buf, path, n + 1);
	for (size_t i = 1; i <= n; i++) {
		if (buf[i] == '/' || buf[i] == 0) {
			char save = buf[i];
			buf[i] = 0;
			if (!pda__dir_exists(pd, buf)) {
				pd->file->mkdir(buf);   /* return value ignored: the simulator reports -1 for existing dirs */
				if (!pda__dir_exists(pd, buf)) {
					pda__log(pd, false, "achievements: mkdir '%s' failed: %s", buf, pd->file->geterr());
					return false;
				}
			}
			buf[i] = save;
		}
	}
	return true;
}

char* pda__read_file(PlaydateAPI* pd, const char* path, FileOptions mode, size_t* out_len)
{
	if (out_len) *out_len = 0;
	SDFile* f = pd->file->open(path, mode);
	if (!f) return NULL;
	size_t cap = 1024, len = 0;
	char* buf = pd->system->realloc(NULL, cap);
	for (;;) {
		if (len + 512 >= cap) {
			cap *= 2;
			buf = pd->system->realloc(buf, cap);
		}
		int n = pd->file->read(f, buf + len, 512);
		if (n <= 0) break;
		len += (size_t)n;
	}
	pd->file->close(f);
	buf[len] = 0;
	if (out_len) *out_len = len;
	return buf;
}

bool pda__write_file(PlaydateAPI* pd, const char* path, const void* data, size_t len)
{
	SDFile* f = pd->file->open(path, kFileWrite);
	if (!f) {
		pda__log(pd, false, "achievements: cannot open '%s' for writing: %s", path, pd->file->geterr());
		return false;
	}
	bool ok = len == 0 || pd->file->write(f, data, (unsigned)len) == (int)len;
	pd->file->close(f);
	return ok;
}

bool pda__copy_file(PlaydateAPI* pd, const char* src, const char* dst)
{
	size_t len;
	char* data = pda__read_file(pd, src, kFileRead, &len);
	if (!data) {
		pda__log(pd, false, "achievements: cannot read '%s': %s", src, pd->file->geterr());
		return false;
	}
	char* dir = pda__dirname(pd, dst);
	bool ok = pda__mkdir_p(pd, dir) && pda__write_file(pd, dst, data, len);
	pda__free(pd, dir);
	pda__free(pd, data);
	return ok;
}

/* ---------- logging ---------- */
void pda__log(PlaydateAPI* pd, bool quiet, const char* fmt, ...)
{
	if (quiet || !pd) return;   /* no pd before pda_init succeeds: nothing to log through */
	char* msg = NULL;
	va_list args;
	va_start(args, fmt);
	int n = pd->system->vaFormatString(&msg, fmt, args);
	va_end(args);
	if (n >= 0 && msg) pd->system->logToConsole("%s", msg);
	pda__free(pd, msg);
}

/* ---------- pdxinfo ---------- */
static void pdxinfo_set(PlaydateAPI* pd, char** slot, const char* value, size_t len)
{
	if (*slot) return;   /* first occurrence wins */
	if (len > PDA_PDXINFO_LINE_MAX - 1) len = PDA_PDXINFO_LINE_MAX - 1;
	*slot = pd->system->realloc(NULL, len + 1);
	if (!*slot) return;
	memcpy(*slot, value, len);
	(*slot)[len] = 0;
}

bool pda__read_pdxinfo(PlaydateAPI* pd, pda__pdxinfo_t* out)
{
	memset(out, 0, sizeof *out);
	size_t len;
	char* text = pda__read_file(pd, "pdxinfo", kFileRead, &len);
	if (!text) return false;
	char* line = text;
	while (*line) {
		char* end = strchr(line, '\n');
		size_t n = end ? (size_t)(end - line) : strlen(line);
		size_t vis = n;
		if (vis > 0 && line[vis - 1] == '\r') vis--;
		if (vis > PDA_PDXINFO_LINE_MAX - 1) vis = PDA_PDXINFO_LINE_MAX - 1;   /* truncate long lines */
		char* eq = memchr(line, '=', vis);
		if (eq) {
			size_t klen = (size_t)(eq - line);
			const char* val = eq + 1;
			size_t vlen = vis - klen - 1;
			if (klen == 4 && strncmp(line, "name", 4) == 0) pdxinfo_set(pd, &out->name, val, vlen);
			else if (klen == 6 && strncmp(line, "author", 6) == 0) pdxinfo_set(pd, &out->author, val, vlen);
			else if (klen == 11 && strncmp(line, "description", 11) == 0) pdxinfo_set(pd, &out->description, val, vlen);
			else if (klen == 7 && strncmp(line, "version", 7) == 0) pdxinfo_set(pd, &out->version, val, vlen);
			else if (klen == 8 && strncmp(line, "bundleID", 8) == 0) pdxinfo_set(pd, &out->bundle_id, val, vlen);
			else if (klen == 11 && strncmp(line, "buildNumber", 11) == 0) {
				char tmp[32]; size_t c = vlen < sizeof tmp - 1 ? vlen : sizeof tmp - 1;
				memcpy(tmp, val, c); tmp[c] = 0;
				out->build_number = (int)strtol(tmp, NULL, 10);
			}
		}
		if (!end) break;
		line = end + 1;
	}
	pda__free(pd, text);
	return true;
}

void pda__free_pdxinfo(PlaydateAPI* pd, pda__pdxinfo_t* info)
{
	pda__free(pd, info->name); pda__free(pd, info->author); pda__free(pd, info->description);
	pda__free(pd, info->version); pda__free(pd, info->bundle_id);
	memset(info, 0, sizeof *info);
}

/* Lua: string.gsub(bundleID, "^user%.%d+%.", "") */
void pda__strip_user_prefix(char* bundle_id)
{
	if (strncmp(bundle_id, "user.", 5) != 0) return;
	const char* p = bundle_id + 5;
	if (*p < '0' || *p > '9') return;
	while (*p >= '0' && *p <= '9') p++;
	if (*p != '.') return;
	p++;
	memmove(bundle_id, p, strlen(p) + 1);
}
