#include "pda_internal.h"
#define TEST_TEARDOWN pda__reset_for_tests()
#include "harness.h"

static const pda_achievement_def_t DEFS[] = { { .id = "a", .name = "A", .description = "D" } };
static void init_core(PlaydateAPI* pd)
{
	pda_config_t c = { .game_id = "com.me.game", .name = "G", .author = "A", .description = "D", .version = "1",
		.achievements = DEFS, .achievement_count = 1, .quiet = true };
	pda_init(pd, &c);
}

TEST(requires_core_initialized)
{
	fake_pd_create();
	char** ids = NULL;
	ASSERT_EQ_INT(pda_crossgame_list_games(&ids), -1);
	ASSERT_FALSE(pda_crossgame_game_played("com.me.game"));
	ASSERT_NULL(pda_crossgame_get_data("com.me.game"));
	ASSERT_NULL(pda_crossgame_load_image("com.me.game", "x"));
	ASSERT_EQ_INT(fake_alloc_live(), 0);
}

TEST(list_games_returns_directories_only)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);   /* creates /Shared/Achievements/com.me.game/ */
	fake_fs_put_str("/Shared/Achievements/com.other.one/Achievements.json", "{}");
	fake_fs_put_str("/Shared/Achievements/stray.txt", "x");
	char** ids = NULL;
	int n = pda_crossgame_list_games(&ids);
	ASSERT_EQ_INT(n, 2);
	ASSERT_EQ_STR(ids[0], "com.me.game");
	ASSERT_EQ_STR(ids[1], "com.other.one");
	pda_crossgame_free_list(ids, n);
	ASSERT_TRUE(pda_crossgame_game_played("com.other.one"));
	ASSERT_FALSE(pda_crossgame_game_played("com.none"));
	ASSERT_FALSE(pda_crossgame_game_played(NULL));
}

TEST(list_games_when_folder_missing)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	pd->file->unlink("/Shared/Achievements", 1);
	char** ids = (char**)1;
	ASSERT_EQ_INT(pda_crossgame_list_games(&ids), -1);
	ASSERT_NULL(ids);
	ASSERT_EQ_INT(pda_crossgame_list_games(NULL), -1);
}

static const char* OTHER =
	"{\n\t\"specVersion\":\"1.0.0\",\n\t\"gameID\":\"com.other.one\",\n\t\"name\":\"Other\",\n\t\"author\":\"Au\",\n"
	"\t\"description\":\"De\",\n\t\"version\":\"2.0\",\n\t\"iconPath\":\"icon\",\n\t\"achievements\": [\n"
	"\t\t {\"id\":\"x\",\"name\":\"X\",\"description\":\"DX\",\"grantedAt\":123,\"icon\":\"ix\",\"iconLocked\":\"lx\",\"descriptionLocked\":\"dl\"},\n"
	"\t\t {\"id\":\"y\",\"name\":\"Y\",\"description\":\"DY\",\"progressMax\":10,\"progress\":5,\"progressIsPercentage\":true,\"scoreValue\":3},\n"
	"\t\t {\"id\":\"z\",\"name\":\"Z\",\"description\":\"DZ\",\"isSecret\":true,\"scoreValue\":0}\n"
	"\t]\n}";

TEST(get_data_builds_owned_copy)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	fake_fs_put_str("/Shared/Achievements/com.other.one/Achievements.json", OTHER);
	int before = fake_alloc_live();
	pda_game_data_t* d = pda_crossgame_get_data("com.other.one");
	ASSERT_NOT_NULL(d);
	ASSERT_EQ_STR(d->spec_version, "1.0.0");
	ASSERT_EQ_STR(d->game_id, "com.other.one");
	ASSERT_EQ_STR(d->name, "Other"); ASSERT_EQ_STR(d->author, "Au"); ASSERT_EQ_STR(d->description, "De"); ASSERT_EQ_STR(d->version, "2.0");
	ASSERT_EQ_STR(d->icon_path, "icon"); ASSERT_NULL(d->card_path);
	ASSERT_EQ_INT(d->count, 3);
	ASSERT_EQ_STR(d->achievements[0].def.id, "x");
	ASSERT_EQ_STR(d->achievements[0].def.description_locked, "dl");
	ASSERT_EQ_STR(d->achievements[0].def.icon, "ix"); ASSERT_EQ_STR(d->achievements[0].def.icon_locked, "lx");
	ASSERT_EQ_INT(d->achievements[0].granted_at, 123);
	ASSERT_EQ_INT(d->achievements[0].def.score_value, 0);            /* absent = default */
	ASSERT_EQ_INT(d->achievements[1].def.progress_max, 10); ASSERT_EQ_INT(d->achievements[1].progress, 5);
	ASSERT_TRUE(d->achievements[1].def.progress_is_percentage);
	ASSERT_EQ_INT(d->achievements[1].def.score_value, 3);
	ASSERT_TRUE(d->achievements[2].def.is_secret);
	ASSERT_EQ_INT(d->achievements[2].def.score_value, PDA_SCORE_OPTIONAL);
	ASSERT_NULL(d->achievements[2].def.icon);
	/* weights 1,3,0 = 4; x granted (1) + y 5/10 of 3 (1.5) = 2.5/4 */
	ASSERT_NEAR(d->completion_percentage, 0.625, 1e-6);
	ASSERT_TRUE(fake_alloc_live() > before);
	pda_crossgame_free_data(d);
	ASSERT_EQ_INT(fake_alloc_live(), before);
	pda_crossgame_free_data(NULL);
}

TEST(get_data_rejects_missing_or_invalid)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	ASSERT_NULL(pda_crossgame_get_data("com.none"));
	fake_fs_put_str("/Shared/Achievements/com.nospec/Achievements.json", "{\"gameID\":\"com.nospec\",\"achievements\":[]}");
	int before = fake_alloc_live();
	ASSERT_NULL(pda_crossgame_get_data("com.nospec"));
	ASSERT_TRUE(fake_log_contains("not valid"));
	fake_fs_put_str("/Shared/Achievements/com.bad/Achievements.json", "{\"specVersion\":");
	ASSERT_NULL(pda_crossgame_get_data("com.bad"));
	ASSERT_EQ_INT(fake_alloc_live(), before);
	ASSERT_NULL(pda_crossgame_get_data(NULL));
}

TEST(get_data_with_no_achievements_is_complete)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	fake_fs_put_str("/Shared/Achievements/com.empty/Achievements.json", "{\"specVersion\":\"1.0.0\",\"gameID\":\"com.empty\",\"achievements\":[]}");
	pda_game_data_t* d = pda_crossgame_get_data("com.empty");
	ASSERT_NOT_NULL(d);
	ASSERT_EQ_INT(d->count, 0); ASSERT_NULL(d->achievements);
	ASSERT_NEAR(d->completion_percentage, 1.0, 1e-6);
	pda_crossgame_free_data(d);
}

TEST(get_data_reads_own_export)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	fake_set_time(50); pda_grant("a"); pda_save();
	pda_game_data_t* d = pda_crossgame_get_data("com.me.game");
	ASSERT_NOT_NULL(d);
	ASSERT_EQ_INT(d->count, 1);
	ASSERT_EQ_INT(d->achievements[0].granted_at, 50);
	ASSERT_NEAR(d->completion_percentage, 1.0, 1e-6);
	pda_crossgame_free_data(d);
}

TEST(load_image_resolves_shared_images_folder)
{
	PlaydateAPI* pd = fake_pd_create();
	init_core(pd);
	fake_fs_put_str("/Shared/Achievements/com.other.one/AchievementImages/img/ix.pdi", "bits");
	LCDBitmap* b = pda_crossgame_load_image("com.other.one", "img/ix");
	ASSERT_NOT_NULL(b);
	ASSERT_EQ_STR(fake_bitmap_path(b), "/Shared/Achievements/com.other.one/AchievementImages/img/ix");
	pd->graphics->freeBitmap(b);
	ASSERT_NULL(pda_crossgame_load_image("com.other.one", "missing"));
	ASSERT_TRUE(fake_log_contains("missing"));
	ASSERT_NULL(pda_crossgame_load_image(NULL, "x"));
	ASSERT_NULL(pda_crossgame_load_image("com.other.one", NULL));
	ASSERT_EQ_INT(fake_bitmaps_live(), 0);
}

TEST_MAIN({
	RUN(requires_core_initialized);
	RUN(list_games_returns_directories_only);
	RUN(list_games_when_folder_missing);
	RUN(get_data_builds_owned_copy);
	RUN(get_data_rejects_missing_or_invalid);
	RUN(get_data_with_no_achievements_is_complete);
	RUN(get_data_reads_own_export);
	RUN(load_image_resolves_shared_images_folder);
})
