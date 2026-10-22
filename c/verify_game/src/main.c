#include <stdio.h>
#include <string.h>
#include "pd_api.h"

static PlaydateAPI* pd;
static SDFile* out;

static void line(const char* fmt, ...)
{
	char buf[512];
	va_list args;
	va_start(args, fmt);
	int n = vsnprintf(buf, sizeof buf, fmt, args);
	va_end(args);
	if (n > (int)sizeof buf - 2) n = (int)sizeof buf - 2;
	buf[n++] = '\n';
	pd->file->write(out, buf, (unsigned)n);
	pd->system->logToConsole("%.*s", n - 1, buf);
}

static const char* P(json_decoder* d) { return d->path ? d->path : "(null)"; }

static void j_error(json_decoder* d, const char* err, int ln) { (void)d; line("json: error %s line %d", err, ln); }
static void j_will(json_decoder* d, const char* name, json_value_type t)
{ line("json: will name=%s type=%d path=%s", name ? name : "(null)", (int)t, P(d)); }
static void j_table(json_decoder* d, const char* key, json_value v)
{ line("json: table key=%s type=%d int=%d path=%s", key, (int)v.type, json_intValue(v), P(d)); }
static void j_array(json_decoder* d, int pos, json_value v)
{ line("json: array pos=%d type=%d path=%s", pos, (int)v.type, P(d)); }
static void* j_did(json_decoder* d, const char* name, json_value_type t)
{ line("json: did name=%s type=%d path=%s", name ? name : "(null)", (int)t, P(d)); return (void*)0x1; }

static void encode_sample(const char* path, int pretty)
{
	SDFile* f = pd->file->open(path, kFileWrite);
	json_encoder enc;
	pd->json->initEncoder(&enc, (json_writeFunc*)pd->file->write, f, pretty);
	enc.startTable(&enc);
	enc.addTableMember(&enc, "a", 1); enc.writeInt(&enc, 1);
	enc.addTableMember(&enc, "b", 1); enc.startArray(&enc);
	enc.addArrayMember(&enc); enc.writeString(&enc, "x\"y", 3);
	enc.addArrayMember(&enc); enc.writeTrue(&enc);
	enc.endArray(&enc);
	enc.addTableMember(&enc, "c", 1); enc.startTable(&enc); enc.endTable(&enc);
	enc.addTableMember(&enc, "d", 1); enc.writeDouble(&enc, 2.5);
	enc.endTable(&enc);
	pd->file->close(f);
}

static void verify(void)
{
	out = pd->file->open("pda_verify.txt", kFileWrite);
	if (!out) { pd->system->logToConsole("cannot open pda_verify.txt: %s", pd->file->geterr()); return; }

	/* 1. pdxinfo readable from bundle */
	SDFile* f = pd->file->open("pdxinfo", kFileRead);
	if (f) {
		char buf[256]; int n = pd->file->read(f, buf, sizeof buf - 1);
		pd->file->close(f);
		buf[n > 0 ? n : 0] = 0;
		line("pdxinfo: %s bytes=%d has_buildNumber=%d", n > 0 ? "PASS" : "FAIL", n, strstr(buf, "buildNumber=7") != NULL);
	} else {
		line("pdxinfo: FAIL open error=%s", pd->file->geterr());
	}

	/* 2. getWidth reflects scale */
	int w1 = pd->display->getWidth();
	pd->display->setScale(2);
	int w2 = pd->display->getWidth();
	pd->display->setScale(1);
	line("scale: %s w1=%d w2=%d", (w1 == 400 && w2 == 200) ? "PASS" : "FAIL", w1, w2);

	/* 3. mkdir does not create intermediates; one level at a time works */
	int r1 = pd->file->mkdir("/Shared/Achievements/pdaverify/a/b");
	int r2 = pd->file->mkdir("/Shared/Achievements");
	int r3 = pd->file->mkdir("/Shared/Achievements/pdaverify");
	int r4 = pd->file->mkdir("/Shared/Achievements/pdaverify/a");
	int r5 = pd->file->mkdir("/Shared/Achievements/pdaverify/a/b");
	FileStat st; int r6 = pd->file->stat("/Shared/Achievements/pdaverify/a/b", &st);
	line("mkdir: nested_first=%d root=%d game=%d a=%d b=%d stat=%d isdir=%d", r1, r2, r3, r4, r5, r6, r6 == 0 ? st.isdir : -1);

	/* 3b. write then read back a /Shared file with each read mode */
	SDFile* w = pd->file->open("/Shared/Achievements/pdaverify/a/b/t.txt", kFileWrite);
	if (w) { pd->file->write(w, "shared", 6); pd->file->close(w); }
	SDFile* rA = pd->file->open("/Shared/Achievements/pdaverify/a/b/t.txt", kFileRead);
	SDFile* rB = pd->file->open("/Shared/Achievements/pdaverify/a/b/t.txt", kFileReadData);
	SDFile* rC = pd->file->open("/Shared/Achievements/pdaverify/a/b/t.txt", kFileRead | kFileReadData);
	line("shared_read: write=%d kFileRead=%d kFileReadData=%d both=%d", w != NULL, rA != NULL, rB != NULL, rC != NULL);
	if (rA) pd->file->close(rA);
	if (rB) pd->file->close(rB);
	if (rC) pd->file->close(rC);

	/* 4. stat on a bundle file */
	int r7 = pd->file->stat("pdxinfo", &st);
	line("stat_bundle: %s ret=%d size=%u isdir=%d", r7 == 0 ? "PASS" : "FAIL", r7, r7 == 0 ? st.size : 0u, r7 == 0 ? st.isdir : -1);

	/* 5. JSON decoder callback contract */
	json_decoder dec = { .decodeError = j_error, .willDecodeSublist = j_will,
		.didDecodeTableValue = j_table, .didDecodeArrayValue = j_array, .didDecodeSublist = j_did };
	json_value v;
	int ok = pd->json->decodeString(&dec, "{\"grantedAt\":{\"a\":5},\"progress\":{},\"list\":[1,{\"x\":2}],\"s\":\"str\",\"f\":1.5,\"t\":true}", &v);
	line("json: decodeString ret=%d outtype=%d", ok, (int)v.type);
	ok = pd->json->decodeString(&dec, "{\"bad\":", &v);
	line("json: decodeString(bad) ret=%d", ok);
	pd->file->close(out);

	/* 6. Encoder output, pretty and compact */
	encode_sample("pda_verify_pretty.json", 1);
	encode_sample("pda_verify_compact.json", 0);
}

static int update(void* ud)
{
	(void)ud;
	pd->graphics->clear(kColorWhite);
	pd->graphics->drawText("pda_verify done", 15, kASCIIEncoding, 20, 20);
	return 1;
}

#ifdef _WINDLL
__declspec(dllexport)
#endif
int eventHandler(PlaydateAPI* api, PDSystemEvent event, uint32_t arg)
{
	(void)arg;
	if (event == kEventInit) {
		pd = api;
		verify();
		pd->system->setUpdateCallback(update, NULL);
	}
	return 0;
}
