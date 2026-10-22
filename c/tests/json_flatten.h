#ifndef JSON_FLATTEN_H
#define JSON_FLATTEN_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pd_api.h"

/* Flattens a JSON document into sorted "path=value" lines so two documents can be
   compared regardless of whitespace or key order. Arrays index from 0. */
typedef struct { char stack[16][64]; int idx[16]; int depth; char* out; size_t cap; size_t len; int base; } flat_ctx;

static void flat_emit(flat_ctx* c, const char* key, json_value v)
{
	char line[512]; size_t n = 0;
	for (int i = 1; i < c->depth; i++) n += (size_t)snprintf(line + n, sizeof line - n, "%s/", c->stack[i]);
	n += (size_t)snprintf(line + n, sizeof line - n, "%s=", key);
	switch (v.type) {
		case kJSONNull: snprintf(line + n, sizeof line - n, "null"); break;
		case kJSONTrue: snprintf(line + n, sizeof line - n, "true"); break;
		case kJSONFalse: snprintf(line + n, sizeof line - n, "false"); break;
		case kJSONInteger: snprintf(line + n, sizeof line - n, "%d", v.data.intval); break;
		case kJSONFloat: snprintf(line + n, sizeof line - n, "%g", (double)v.data.floatval); break;
		case kJSONString: snprintf(line + n, sizeof line - n, "\"%s\"", v.data.stringval); break;
		default: return;   /* containers are described by their leaves */
	}
	size_t l = strlen(line);
	if (c->len + l + 2 > c->cap) return;
	memcpy(c->out + c->len, line, l); c->len += l; c->out[c->len++] = '\n'; c->out[c->len] = 0;
}
static void flat_err(json_decoder* d, const char* e, int ln) { (void)d; (void)e; (void)ln; }
static void flat_will(json_decoder* d, const char* name, json_value_type t)
{
	flat_ctx* c = d->userdata; (void)t;
	if (c->depth > 0) {
		/* inside an array the SDK names the sublist "<parent>[<pos>]"; use the running index instead */
		if (c->idx[c->depth] > 0) snprintf(c->stack[c->depth], 64, "%d", c->idx[c->depth] - c->base);
		else snprintf(c->stack[c->depth], 64, "%s", name ? name : "?");
	}
	c->depth++; c->idx[c->depth] = 0;
}
static void* flat_did(json_decoder* d, const char* name, json_value_type t) { (void)name; (void)t; ((flat_ctx*)d->userdata)->depth--; return NULL; }
static void flat_table(json_decoder* d, const char* key, json_value v) { flat_emit((flat_ctx*)d->userdata, key, v); }
static int flat_should_array(json_decoder* d, int pos) { flat_ctx* c = d->userdata; c->idx[c->depth] = pos; return 1; }
static void flat_array(json_decoder* d, int pos, json_value v)
{
	flat_ctx* c = d->userdata; char k[16]; snprintf(k, sizeof k, "%d", pos - c->base);
	flat_emit(c, k, v);
}
static int flat_cmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }

static int json_flatten(PlaydateAPI* pd, const char* text, char* out, size_t cap)
{
	flat_ctx c; memset(&c, 0, sizeof c); c.out = out; c.cap = cap; c.base = 1; out[0] = 0;
	json_decoder d;
	memset(&d, 0, sizeof d);
	d.decodeError = flat_err; d.willDecodeSublist = flat_will; d.didDecodeTableValue = flat_table;
	d.shouldDecodeArrayValueAtIndex = flat_should_array; d.didDecodeArrayValue = flat_array; d.didDecodeSublist = flat_did;
	d.userdata = &c;
	json_value v;
	if (pd->json->decodeString(&d, text, &v) == 0) return 0;
	char* lines[256]; int n = 0;
	for (char* p = out; *p && n < 256; ) { lines[n++] = p; char* e = strchr(p, '\n'); if (!e) break; *e = 0; p = e + 1; }
	qsort(lines, (size_t)n, sizeof lines[0], flat_cmp);
	char* tmp = malloc(cap); size_t len = 0;
	for (int i = 0; i < n; i++) { size_t l = strlen(lines[i]); memcpy(tmp + len, lines[i], l); len += l; tmp[len++] = '\n'; }
	tmp[len] = 0; memcpy(out, tmp, len + 1); free(tmp);
	return 1;
}
#endif
