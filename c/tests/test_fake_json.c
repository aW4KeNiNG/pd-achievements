#include "harness.h"

static char trace[4096];
static PlaydateAPI* g_pd;
static void t_err(json_decoder* d, const char* e, int ln) { (void)d; (void)ln; strcat(trace, "ERR("); strcat(trace, e); strcat(trace, ");"); }
static void t_will(json_decoder* d, const char* n, json_value_type t) { (void)d; char b[64]; snprintf(b, sizeof b, "will(%s,%d);", n ? n : "-", (int)t); strcat(trace, b); }
static void t_table(json_decoder* d, const char* k, json_value v) { (void)d; char b[96]; snprintf(b, sizeof b, "tab(%s,%d,%d,%s);", k, (int)v.type, json_intValue(v), v.type == kJSONString ? v.data.stringval : "-"); strcat(trace, b); }
static void t_array(json_decoder* d, int pos, json_value v) { (void)d; char b[64]; snprintf(b, sizeof b, "arr(%d,%d);", pos, (int)v.type); strcat(trace, b); }
static void* t_did(json_decoder* d, const char* n, json_value_type t) { (void)d; char b[64]; snprintf(b, sizeof b, "did(%s,%d);", n ? n : "-", (int)t); strcat(trace, b); return (void*)0x1; }
static json_decoder make_dec(void)
{
	json_decoder d = { .decodeError = t_err, .willDecodeSublist = t_will, .didDecodeTableValue = t_table,
	                   .didDecodeArrayValue = t_array, .didDecodeSublist = t_did };
	trace[0] = 0;
	return d;
}

/* Expected sequence taken from verify_game/results.txt (real SDK) */
TEST(decode_emits_sdk_callback_sequence)
{
	PlaydateAPI* pd = fake_pd_create();
	json_decoder d = make_dec(); json_value v;
	int r = pd->json->decodeString(&d, "{\"grantedAt\":{\"a\":5},\"list\":[1,{\"x\":2}],\"s\":\"str\"}", &v);
	ASSERT_EQ_INT(r, 1);
	ASSERT_EQ_INT(v.type, kJSONTable);
	ASSERT_EQ_STR(trace,
		"will(_root,7);"
		"will(grantedAt,7);tab(a,3,5,-);did(grantedAt,7);tab(grantedAt,7,0,-);"
		"will(list,6);arr(1,3);will(list[2],7);tab(x,3,2,-);did(list[2],7);arr(2,7);did(list,6);tab(list,6,0,-);"
		"tab(s,5,0,str);"
		"did(_root,7);");
}

TEST(decode_reports_errors)
{
	PlaydateAPI* pd = fake_pd_create();
	json_decoder d = make_dec(); json_value v;
	ASSERT_EQ_INT(pd->json->decodeString(&d, "{\"bad\":", &v), 0);
	ASSERT_TRUE(strstr(trace, "ERR(") != NULL);
	d = make_dec();
	ASSERT_EQ_INT(pd->json->decodeString(&d, "{} x", &v), 0);
}

TEST(decode_handles_escapes_floats_and_literals)
{
	PlaydateAPI* pd = fake_pd_create();
	json_decoder d = make_dec(); json_value v;
	pd->json->decodeString(&d, "{\"q\":\"a\\\"b\\n\\u00e9\",\"f\":1.5,\"t\":true,\"n\":null,\"neg\":-3}", &v);
	ASSERT_TRUE(strstr(trace, "tab(q,5,0,a\"b\n\xc3\xa9);") != NULL);
	ASSERT_TRUE(strstr(trace, "tab(f,4,1,-);") != NULL);
	ASSERT_TRUE(strstr(trace, "tab(t,1,1,-);") != NULL);
	ASSERT_TRUE(strstr(trace, "tab(n,0,0,-);") != NULL);
	ASSERT_TRUE(strstr(trace, "tab(neg,3,-3,-);") != NULL);
}

static int only_b(json_decoder* d, const char* k) { (void)d; return strcmp(k, "b") == 0; }
TEST(decode_respects_should_decode_key)
{
	PlaydateAPI* pd = fake_pd_create();
	json_decoder d = make_dec(); d.shouldDecodeTableValueForKey = only_b; json_value v;
	pd->json->decodeString(&d, "{\"a\":{\"x\":1},\"b\":2}", &v);
	ASSERT_EQ_STR(trace, "will(_root,7);tab(b,3,2,-);did(_root,7);");
}

static int read_cb(void* ud, uint8_t* buf, int n) { return g_pd->file->read((SDFile*)ud, buf, (unsigned)n); }
TEST(decode_reads_from_file_reader)
{
	PlaydateAPI* pd = fake_pd_create(); g_pd = pd;
	fake_fs_put_str("data:t.json", "{\"k\":9}");
	SDFile* f = pd->file->open("t.json", kFileReadData);
	json_decoder d = make_dec(); json_value v;
	int r = pd->json->decode(&d, (json_reader){ .read = read_cb, .userdata = f }, &v);
	pd->file->close(f);
	ASSERT_EQ_INT(r, 1);
	ASSERT_EQ_STR(trace, "will(_root,7);tab(k,3,9,-);did(_root,7);");
}

static void write_cb(void* ud, const char* str, int len) { g_pd->file->write((SDFile*)ud, str, (unsigned)len); }

static void encode_sample(PlaydateAPI* pd, const char* path, int pretty)
{
	g_pd = pd;
	SDFile* f = pd->file->open(path, kFileWrite);
	json_encoder e; pd->json->initEncoder(&e, write_cb, f, pretty);
	e.startTable(&e);
	e.addTableMember(&e, "a", 1); e.writeInt(&e, 1);
	e.addTableMember(&e, "b", 1); e.startArray(&e);
	e.addArrayMember(&e); e.writeString(&e, "x\"y", 3);
	e.addArrayMember(&e); e.writeTrue(&e);
	e.endArray(&e);
	e.addTableMember(&e, "c", 1); e.startTable(&e); e.endTable(&e);
	e.addTableMember(&e, "d", 1); e.writeDouble(&e, 2.5);
	e.endTable(&e);
	pd->file->close(f);
}

/* Expected text taken from verify_game/pda_verify_compact.json and pda_verify_pretty.json (real SDK) */
TEST(encoder_compact_output)
{
	PlaydateAPI* pd = fake_pd_create();
	encode_sample(pd, "c.json", 0);
	ASSERT_EQ_STR(fake_fs_get("data:c.json", NULL), "{\"a\":1,\"b\":[\"x\\\"y\",true],\"c\":{},\"d\":2.5}");
}

TEST(encoder_pretty_output_round_trips)
{
	PlaydateAPI* pd = fake_pd_create();
	encode_sample(pd, "p.json", 1);
	ASSERT_EQ_STR(fake_fs_get("data:p.json", NULL), "{\n\t\"a\":1,\n\t\"b\": [\n\t\t\"x\\\"y\",\n\t\ttrue\n\t],\n\t\"c\": {\n\t},\n\t\"d\":2.5\n}");
	json_decoder d = make_dec(); json_value v;
	ASSERT_EQ_INT(pd->json->decodeString(&d, fake_fs_get("data:p.json", NULL), &v), 1);
	ASSERT_TRUE(strstr(trace, "tab(a,3,1,-);") != NULL);
	ASSERT_TRUE(strstr(trace, "arr(1,5);arr(2,1);") != NULL);
}

TEST_MAIN({
	RUN(decode_emits_sdk_callback_sequence);
	RUN(decode_reports_errors);
	RUN(decode_handles_escapes_floats_and_literals);
	RUN(decode_respects_should_decode_key);
	RUN(decode_reads_from_file_reader);
	RUN(encoder_compact_output);
	RUN(encoder_pretty_output_round_trips);
})
