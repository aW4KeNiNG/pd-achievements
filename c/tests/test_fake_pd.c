#include "harness.h"

TEST(alloc_tracks_live_blocks)
{
	PlaydateAPI* pd = fake_pd_create();
	void* a = pd->system->realloc(NULL, 10);
	void* b = pd->system->realloc(NULL, 20);
	ASSERT_EQ_INT(fake_alloc_live(), 2);
	a = pd->system->realloc(a, 40);
	ASSERT_EQ_INT(fake_alloc_bytes(), 60);
	pd->system->realloc(a, 0); pd->system->realloc(b, 0);
	ASSERT_EQ_INT(fake_alloc_live(), 0);
}

TEST(format_string_allocates)
{
	PlaydateAPI* pd = fake_pd_create();
	char* s; int n = pd->system->formatString(&s, "%s/%d", "a", 7);
	ASSERT_EQ_INT(n, 3); ASSERT_EQ_STR(s, "a/7");
	pd->system->realloc(s, 0);
}

TEST(write_goes_to_data_read_prefers_data_then_bundle)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:x.txt", "bundle");
	SDFile* f = pd->file->open("x.txt", kFileRead);
	char buf[16] = {0}; ASSERT_EQ_INT(pd->file->read(f, buf, 15), 6); ASSERT_EQ_STR(buf, "bundle"); pd->file->close(f);
	ASSERT_NULL(pd->file->open("x.txt", kFileReadData));
	f = pd->file->open("x.txt", kFileWrite); ASSERT_EQ_INT(pd->file->write(f, "data", 4), 4); pd->file->close(f);
	f = pd->file->open("x.txt", kFileRead | kFileReadData);
	memset(buf, 0, sizeof buf); pd->file->read(f, buf, 15); ASSERT_EQ_STR(buf, "data"); pd->file->close(f);
	size_t n; ASSERT_EQ_STR(fake_fs_get("data:x.txt", &n), "data"); ASSERT_EQ_INT(n, 4);
}

TEST(mkdir_requires_parent_and_shared_root_is_implicit)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_EQ_INT(pd->file->mkdir("/Shared/Achievements/g/a"), -1);
	ASSERT_EQ_INT(pd->file->mkdir("/Shared/Achievements"), 0);
	ASSERT_EQ_INT(pd->file->mkdir("/Shared/Achievements/g"), 0);
	ASSERT_EQ_INT(pd->file->mkdir("/Shared/Achievements/g/"), 0);
	ASSERT_EQ_INT(pd->file->mkdir("/Shared/Achievements/g/a"), 0);
	FileStat st; ASSERT_EQ_INT(pd->file->stat("/Shared/Achievements/g/a", &st), 0); ASSERT_EQ_INT(st.isdir, 1);
	ASSERT_EQ_INT(pd->file->mkdir("sub"), 0);
	ASSERT_TRUE(fake_fs_is_dir("data:sub"));
	SDFile* f = pd->file->open("/Shared/Achievements/g/a/f.json", kFileWrite); ASSERT_NOT_NULL(f); pd->file->close(f);
	ASSERT_NULL(pd->file->open("/Shared/Achievements/nope/f.json", kFileWrite));
}

static void collect(const char* name, void* ud) { strcat((char*)ud, name); strcat((char*)ud, ";"); }
TEST(listfiles_lists_direct_children_with_dir_slash)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("/Shared/Achievements/g1/Achievements.json", "{}");
	fake_fs_put_str("/Shared/Achievements/g2/AchievementImages/i.pdi", "x");
	fake_fs_put_str("/Shared/Achievements/.hidden", "x");
	char out[256] = ""; ASSERT_EQ_INT(pd->file->listfiles("/Shared/Achievements/", collect, out, 0), 0);
	ASSERT_EQ_STR(out, "g1/;g2/;");
	out[0] = 0; pd->file->listfiles("/Shared/Achievements", collect, out, 1); ASSERT_EQ_STR(out, "g1/;g2/;.hidden;");
	ASSERT_EQ_INT(pd->file->listfiles("/Shared/Nope/", collect, out, 0), -1);
}

TEST(stat_finds_bundle_files_and_sizes)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:img/a.pdi", "12345");
	FileStat st; ASSERT_EQ_INT(pd->file->stat("img/a.pdi", &st), 0); ASSERT_EQ_INT(st.size, 5); ASSERT_EQ_INT(st.isdir, 0);
	ASSERT_EQ_INT(pd->file->stat("img/none.pdi", &st), -1);
}

TEST(clock_and_datetime)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_set_time(86400u * 366u);   /* 2001-01-01 */
	ASSERT_EQ_INT(pd->system->getSecondsSinceEpoch(NULL), 86400u * 366u);
	struct PDDateTime dt; pd->system->convertEpochToDateTime(86400u * 366u, &dt);
	ASSERT_EQ_INT(dt.year, 2001); ASSERT_EQ_INT(dt.month, 1); ASSERT_EQ_INT(dt.day, 1);
}

TEST(log_accumulates)
{
	PlaydateAPI* pd = fake_pd_create();
	pd->system->logToConsole("hello %d", 5);
	ASSERT_TRUE(fake_log_contains("hello 5"));
}

TEST(display_scale)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_EQ_INT(pd->display->getWidth(), 400);
	pd->display->setScale(2); ASSERT_EQ_INT(pd->display->getWidth(), 200);
}

TEST(graphics_and_sound_fakes)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:achievements/assets/check_box_anim-table-15-15.pdi", "x");
	fake_fs_put_str("bundle:achievements/assets/toastSound.pda", "x");
	fake_fs_put_str("bundle:achievements/assets/font-Bitmore.pft", "x");
	const char* err = NULL;
	LCDBitmapTable* t = pd->graphics->loadBitmapTable("achievements/assets/check_box_anim", &err); ASSERT_NOT_NULL(t);
	int n; pd->graphics->getBitmapTableInfo(t, &n, NULL); ASSERT_EQ_INT(n, 8);
	ASSERT_NOT_NULL(pd->graphics->getTableBitmap(t, 7)); ASSERT_NULL(pd->graphics->getTableBitmap(t, 8));
	pd->graphics->freeBitmapTable(t);
	ASSERT_NULL(pd->graphics->loadBitmapTable("nope", &err));
	ASSERT_NOT_NULL(pd->graphics->loadFont("/System/Fonts/Roobert-11-Bold", &err));
	ASSERT_NOT_NULL(pd->graphics->loadFont("achievements/assets/font-Bitmore", &err));
	ASSERT_NULL(pd->graphics->loadFont("achievements/assets/missing", &err));
	ASSERT_EQ_INT(pd->graphics->getTextWidth(NULL, "abcd", 4, kASCIIEncoding, 1), 27);
	ASSERT_EQ_INT(pd->graphics->getTextHeightForMaxWidth(NULL, "abcdefghij", 10, 30, kASCIIEncoding, kWrapWord, 0, 3), 30);
	LCDBitmap* b = pd->graphics->newBitmap(10, 20, kColorWhite);
	pd->graphics->pushContext(b); pd->graphics->drawBitmap(b, 3, 4, kBitmapUnflipped); pd->graphics->popContext();
	int x, y; fake_gfx_last_draw_xy(&x, &y); ASSERT_EQ_INT(x, 3); ASSERT_EQ_INT(y, 4);
	ASSERT_EQ_INT(fake_gfx_calls("drawBitmap"), 1); ASSERT_EQ_INT(fake_gfx_calls("pushContext"), 1);
	pd->graphics->freeBitmap(b);
	AudioSample* s = pd->sound->sample->load("achievements/assets/toastSound"); ASSERT_NOT_NULL(s);
	SamplePlayer* p = pd->sound->sampleplayer->newPlayer(); pd->sound->sampleplayer->setSample(p, s);
	pd->sound->sampleplayer->setVolume(p, 0.5f, 0.5f); pd->sound->sampleplayer->play(p, 1, 1.2f);
	const char* path; float vol, rate; fake_sound_last_play(&path, &vol, &rate);
	ASSERT_EQ_STR(path, "achievements/assets/toastSound"); ASSERT_NEAR(vol, 0.5, 1e-6); ASSERT_NEAR(rate, 1.2, 1e-6);
	pd->sound->sampleplayer->freePlayer(p); pd->sound->sample->freeSample(s);
	ASSERT_EQ_INT(fake_players_live(), 0);
	fake_set_refresh_rate(50.0f); ASSERT_NEAR(pd->display->getRefreshRate(), 50.0, 1e-6);
}

TEST_MAIN({
	RUN(graphics_and_sound_fakes);
	RUN(alloc_tracks_live_blocks);
	RUN(format_string_allocates);
	RUN(write_goes_to_data_read_prefers_data_then_bundle);
	RUN(mkdir_requires_parent_and_shared_root_is_implicit);
	RUN(listfiles_lists_direct_children_with_dir_slash);
	RUN(stat_finds_bundle_files_and_sizes);
	RUN(clock_and_datetime);
	RUN(log_accumulates);
	RUN(display_scale);
})
