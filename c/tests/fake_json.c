/* Minimal JSON decoder/encoder reproducing the Playdate SDK callback contract,
   as observed with verify_game (see ../verify_game/results.txt):
   - root sublist is named "_root"; array positions start at 1
   - a container inside an array is named "<parent>[<pos>]"
   - decodeString returns 1 on success, 0 on error
   - pretty encoder: tab indent, "key":scalar without space, "key": {/[ with space,
     closing brackets always on their own line */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fake_pd.h"

#define FAKE_JSON_ROOT_NAME   "_root"
#define FAKE_JSON_ARRAY_BASE  1
#define FAKE_JSON_RET_OK      1
#define FAKE_JSON_RET_ERR     0

/* ================= decoder ================= */
typedef struct { const char* s; size_t pos; json_decoder* d; int line; int failed; int silent; char path[256]; } parser;

static void perr(parser* p, const char* msg)
{
	if (p->failed) return;
	p->failed = 1;
	if (p->d->decodeError) p->d->decodeError(p->d, msg, p->line);
}
static void skip_ws(parser* p)
{
	for (;;) {
		char c = p->s[p->pos];
		if (c == '\n') { p->line++; p->pos++; }
		else if (c == ' ' || c == '\t' || c == '\r') p->pos++;
		else return;
	}
}
static int parse_value(parser* p, const char* name, json_value* out);

static char* parse_string(parser* p)
{
	if (p->s[p->pos] != '"') { perr(p, "expected string"); return NULL; }
	p->pos++;
	size_t cap = 32, len = 0; char* buf = malloc(cap);
	for (;;) {
		char c = p->s[p->pos];
		if (c == 0) { perr(p, "unterminated string"); free(buf); return NULL; }
		p->pos++;
		if (c == '"') break;
		if (c == '\\') {
			char e = p->s[p->pos++];
			switch (e) {
				case '"': c = '"'; break; case '\\': c = '\\'; break; case '/': c = '/'; break;
				case 'b': c = '\b'; break; case 'f': c = '\f'; break; case 'n': c = '\n'; break;
				case 'r': c = '\r'; break; case 't': c = '\t'; break;
				case 'u': {
					unsigned cp = 0;
					for (int i = 0; i < 4; i++) { char h = p->s[p->pos++]; cp <<= 4;
						if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0'); else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10); else { perr(p, "bad \\u escape"); free(buf); return NULL; } }
					if (len + 4 >= cap) { cap *= 2; buf = realloc(buf, cap); }
					if (cp < 0x80) buf[len++] = (char)cp;
					else if (cp < 0x800) { buf[len++] = (char)(0xC0 | (cp >> 6)); buf[len++] = (char)(0x80 | (cp & 0x3F)); }
					else { buf[len++] = (char)(0xE0 | (cp >> 12)); buf[len++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[len++] = (char)(0x80 | (cp & 0x3F)); }
					continue;
				}
				default: perr(p, "bad escape"); free(buf); return NULL;
			}
		}
		if (len + 2 >= cap) { cap *= 2; buf = realloc(buf, cap); }
		buf[len++] = c;
	}
	buf[len] = 0;
	return buf;
}

static void free_if_string(json_value* v) { if (v->type == kJSONString) free(v->data.stringval); }
static void emit_table_value(parser* p, const char* key, json_value v)
{ if (!p->silent && p->d->didDecodeTableValue) p->d->didDecodeTableValue(p->d, key, v); }
static void emit_array_value(parser* p, int pos, json_value v)
{ if (!p->silent && p->d->didDecodeArrayValue) p->d->didDecodeArrayValue(p->d, pos, v); }

static int parse_container(parser* p, const char* name, json_value_type type, json_value* out)
{
	char close = type == kJSONTable ? '}' : ']';
	p->pos++;   /* consume open */
	if (!p->silent && p->d->willDecodeSublist) p->d->willDecodeSublist(p->d, name, type);
	skip_ws(p);
	int index = FAKE_JSON_ARRAY_BASE;
	if (p->s[p->pos] != close) {
		for (;;) {
			skip_ws(p);
			if (type == kJSONTable) {
				char* key = parse_string(p);
				if (!key) return 0;
				skip_ws(p);
				if (p->s[p->pos] != ':') { perr(p, "expected ':'"); free(key); return 0; }
				p->pos++; skip_ws(p);
				int want = 1;
				if (!p->silent && p->d->shouldDecodeTableValueForKey) want = p->d->shouldDecodeTableValueForKey(p->d, key);
				int saved = p->silent; if (!want) p->silent = 1;
				json_value v;
				snprintf(p->path, sizeof p->path, "%s", key); p->d->path = p->path;
				if (!parse_value(p, key, &v)) { free(key); return 0; }
				p->silent = saved;
				snprintf(p->path, sizeof p->path, "%s", strcmp(name, FAKE_JSON_ROOT_NAME) == 0 ? "_root" : name); p->d->path = p->path;
				if (want) emit_table_value(p, key, v);
				free_if_string(&v);
				free(key);
			} else {
				int want = 1;
				if (!p->silent && p->d->shouldDecodeArrayValueAtIndex) want = p->d->shouldDecodeArrayValueAtIndex(p->d, index);
				int saved = p->silent; if (!want) p->silent = 1;
				json_value v;
				char subname[128]; snprintf(subname, sizeof subname, "%s[%d]", name, index);
				snprintf(p->path, sizeof p->path, "%s", subname); p->d->path = p->path;
				if (!parse_value(p, subname, &v)) return 0;
				p->silent = saved;
				snprintf(p->path, sizeof p->path, "%s", name); p->d->path = p->path;
				if (want) emit_array_value(p, index, v);
				free_if_string(&v);
				index++;
			}
			skip_ws(p);
			if (p->s[p->pos] == ',') { p->pos++; continue; }
			if (p->s[p->pos] == close) break;
			perr(p, "expected ',' or close"); return 0;
		}
	}
	p->pos++;   /* consume close */
	void* ptr = NULL;
	if (!p->silent && p->d->didDecodeSublist) ptr = p->d->didDecodeSublist(p->d, name, type);
	out->type = (char)type;
	if (type == kJSONTable) out->data.tableval = ptr; else out->data.arrayval = ptr;
	return 1;
}

static int parse_value(parser* p, const char* name, json_value* out)
{
	skip_ws(p);
	char c = p->s[p->pos];
	memset(out, 0, sizeof *out);
	if (c == '{') return parse_container(p, name, kJSONTable, out);
	if (c == '[') return parse_container(p, name, kJSONArray, out);
	if (c == '"') {
		char* s = parse_string(p);
		if (!s) return 0;
		out->type = kJSONString; out->data.stringval = s;   /* freed by the container after the callback */
		return 1;
	}
	if (strncmp(p->s + p->pos, "true", 4) == 0) { p->pos += 4; out->type = kJSONTrue; return 1; }
	if (strncmp(p->s + p->pos, "false", 5) == 0) { p->pos += 5; out->type = kJSONFalse; return 1; }
	if (strncmp(p->s + p->pos, "null", 4) == 0) { p->pos += 4; out->type = kJSONNull; return 1; }
	if (c == '-' || (c >= '0' && c <= '9')) {
		const char* start = p->s + p->pos; char* end;
		int is_float = 0;
		for (const char* q = start; *q && strchr("-+0123456789.eE", *q); q++) if (*q == '.' || *q == 'e' || *q == 'E') is_float = 1;
		if (is_float) { out->type = kJSONFloat; out->data.floatval = strtof(start, &end); }
		else { out->type = kJSONInteger; out->data.intval = (int)strtol(start, &end, 10); }
		p->pos += (size_t)(end - start);
		return 1;
	}
	perr(p, c == 0 ? "json decode_value() unexpected end of input" : "json decode_value() read unexpected character");
	return 0;
}

static int decode_text(json_decoder* d, const char* text, json_value* outval)
{
	parser p; memset(&p, 0, sizeof p);
	p.s = text; p.d = d; p.line = 1;
	d->path = p.path;
	json_value v;
	skip_ws(&p);
	int ok;
	if (p.s[p.pos] == '{' || p.s[p.pos] == '[')
		ok = parse_value(&p, FAKE_JSON_ROOT_NAME, &v);
	else {
		ok = parse_value(&p, FAKE_JSON_ROOT_NAME, &v);
		if (ok && d->didDecodeArrayValue) d->didDecodeArrayValue(d, 0, v);
		free_if_string(&v);
	}
	if (ok) { skip_ws(&p); if (p.s[p.pos] != 0) { perr(&p, "trailing characters"); ok = 0; } }
	if (outval) { if (ok) *outval = v; else memset(outval, 0, sizeof *outval); }
	d->path = NULL;
	return ok && !p.failed ? FAKE_JSON_RET_OK : FAKE_JSON_RET_ERR;
}

static int fj_decode_string(json_decoder* d, const char* s, json_value* outval) { return decode_text(d, s, outval); }

static int fj_decode(json_decoder* d, json_reader reader, json_value* outval)
{
	size_t cap = 1024, len = 0; char* buf = malloc(cap);
	for (;;) {
		if (len + 512 > cap) { cap *= 2; buf = realloc(buf, cap); }
		int n = reader.read(reader.userdata, (uint8_t*)buf + len, 512);
		if (n <= 0) break;
		len += (size_t)n;
	}
	buf[len] = 0;
	int r = decode_text(d, buf, outval);
	free(buf);
	return r;
}

/* ================= encoder ================= */
/* The SDK's json_encoder has bitfields pretty/startedTable/startedArray/depth; we use
   startedTable as "container just opened" and startedArray as "a key was just written". */
static void ew(json_encoder* e, const char* s, int len) { e->writeStringFunc(e->userdata, s, len); }
static void ews(json_encoder* e, const char* s) { ew(e, s, (int)strlen(s)); }
static void newline_indent(json_encoder* e)
{
	if (!e->pretty) return;
	ew(e, "\n", 1);
	for (int i = 0; i < e->depth; i++) ew(e, "\t", 1);
}
static void write_escaped(json_encoder* e, const char* s, int len)
{
	ew(e, "\"", 1);
	for (int i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		switch (c) {
			case '"': ews(e, "\\\""); break; case '\\': ews(e, "\\\\"); break;
			case '\n': ews(e, "\\n"); break; case '\r': ews(e, "\\r"); break; case '\t': ews(e, "\\t"); break;
			default: if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); ews(e, b); } else ew(e, s + i, 1);
		}
	}
	ew(e, "\"", 1);
}
static void open_container(json_encoder* e, const char* bracket)
{
	if (e->pretty && e->startedArray) ew(e, " ", 1);   /* after a key: "key": { */
	ew(e, bracket, 1);
	e->depth++; e->startedTable = 1; e->startedArray = 0;
}
static void close_container(json_encoder* e, const char* bracket)
{
	e->depth--;
	newline_indent(e);
	ew(e, bracket, 1);
	e->startedTable = 0; e->startedArray = 0;
}
static void member_prefix(json_encoder* e)
{
	if (!e->startedTable) ew(e, ",", 1);
	e->startedTable = 0;
	newline_indent(e);
}
static void fe_start_table(json_encoder* e) { open_container(e, "{"); }
static void fe_end_table(json_encoder* e) { close_container(e, "}"); }
static void fe_start_array(json_encoder* e) { open_container(e, "["); }
static void fe_end_array(json_encoder* e) { close_container(e, "]"); }
static void fe_add_table_member(json_encoder* e, const char* name, int len)
{
	member_prefix(e);
	write_escaped(e, name, len);
	ew(e, ":", 1);
	e->startedArray = 1;
}
static void fe_add_array_member(json_encoder* e) { member_prefix(e); e->startedArray = 0; }
static void scalar(json_encoder* e, const char* s) { ews(e, s); e->startedArray = 0; }
static void fe_null(json_encoder* e) { scalar(e, "null"); }
static void fe_false(json_encoder* e) { scalar(e, "false"); }
static void fe_true(json_encoder* e) { scalar(e, "true"); }
static void fe_int(json_encoder* e, int n) { char b[32]; snprintf(b, sizeof b, "%d", n); scalar(e, b); }
static void fe_double(json_encoder* e, double d) { char b[64]; snprintf(b, sizeof b, "%.9g", d); if (!strpbrk(b, ".eE")) strcat(b, ".0"); scalar(e, b); }
static void fe_string(json_encoder* e, const char* s, int len) { write_escaped(e, s, len); e->startedArray = 0; }

static void fj_init_encoder(json_encoder* e, json_writeFunc* write, void* ud, int pretty)
{
	memset(e, 0, sizeof *e);
	e->writeStringFunc = write; e->userdata = ud; e->pretty = pretty ? 1 : 0;
	e->startArray = fe_start_array; e->addArrayMember = fe_add_array_member; e->endArray = fe_end_array;
	e->startTable = fe_start_table; e->addTableMember = fe_add_table_member; e->endTable = fe_end_table;
	e->writeNull = fe_null; e->writeFalse = fe_false; e->writeTrue = fe_true;
	e->writeInt = fe_int; e->writeDouble = fe_double; e->writeString = fe_string;
}

const struct playdate_json fake_json_api = { .initEncoder = fj_init_encoder, .decode = fj_decode, .decodeString = fj_decode_string };
