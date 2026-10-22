#include "pda_internal.h"
#define TEST_TEARDOWN pda__reset_for_tests()
#include "harness.h"
#include "json_flatten.h"

#ifndef PDA_EXPORT_DIR
#define PDA_EXPORT_DIR "."
#endif

static const pda_achievement_def_t DEFS[] = {
	{ .id = "test_achievement", .name = "Achievement 1 Name", .description = "Achievement 1 Description", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_2", .name = "Achievement 2 Name", .description = "Achievement 2 Description", .score_value = PDA_SCORE_OPTIONAL, .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_3", .name = "Achievement 3 Name", .description = "Achievement 3 Description", .icon = "test", .progress_max = 5 },
	{ .id = "test_achievement_4", .name = "Achievement 4 Name", .description = "Achievement 4 Description", .is_secret = true, .progress_max = 5 },
	/* The Lua test game gives this one only iconLocked, which the schema rejects (iconLocked depends on icon). */
	{ .id = "test_achievement_5", .name = "Achievement 5 Name", .description = "Achievement 5 Description", .is_secret = true, .icon = "test", .icon_locked = "test_locked" },
};
static const char* EXPORT_PATH = "/Shared/Achievements/com.example.achievementtest/Achievements.json";
static pda_config_t cfg(void)
{
	pda_config_t c = { .game_id = "com.example.achievementtest", .name = "My Awesome Game", .author = "You, Inc",
		.description = "The next (r)evolution in cranking technology.", .version = "0.2",
		.achievements = DEFS, .achievement_count = PDA_COUNT(DEFS), .quiet = true };
	return c;
}
static char flat[8192];
static int has(const char* line) { char with[600]; snprintf(with, sizeof with, "%s\n", line); return strstr(flat, with) != NULL; }

TEST(export_written_on_init_with_required_fields)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); pda_init(pd, &c);
	const char* text = fake_fs_get(EXPORT_PATH, NULL);
	ASSERT_NOT_NULL(text);
	ASSERT_TRUE(json_flatten(pd, text, flat, sizeof flat));
	ASSERT_TRUE(has("specVersion=\"1.0.0\""));
	ASSERT_TRUE(has("gameID=\"com.example.achievementtest\""));
	ASSERT_TRUE(has("name=\"My Awesome Game\""));
	ASSERT_TRUE(has("author=\"You, Inc\""));
	ASSERT_TRUE(has("version=\"0.2\""));
	ASSERT_FALSE(strstr(flat, "iconPath=") != NULL);
	ASSERT_TRUE(has("achievements/0/id=\"test_achievement\""));
	ASSERT_TRUE(has("achievements/0/iconLocked=\"test_locked\""));
	ASSERT_TRUE(has("achievements/4/id=\"test_achievement_5\""));
	ASSERT_FALSE(strstr(flat, "achievements/5/") != NULL);
	ASSERT_TRUE(fake_fs_export(EXPORT_PATH, PDA_EXPORT_DIR "/init.json"));
}

TEST(export_omits_defaults_and_writes_optional_score_as_zero)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); c.icon_path = "icon"; c.card_path = "card"; pda_init(pd, &c);
	json_flatten(pd, fake_fs_get(EXPORT_PATH, NULL), flat, sizeof flat);
	ASSERT_TRUE(has("iconPath=\"icon\"")); ASSERT_TRUE(has("cardPath=\"card\""));
	ASSERT_FALSE(has("achievements/0/scoreValue=1"));
	ASSERT_TRUE(has("achievements/1/scoreValue=0"));
	ASSERT_FALSE(strstr(flat, "achievements/0/isSecret") != NULL);
	ASSERT_TRUE(has("achievements/3/isSecret=true"));
	ASSERT_TRUE(has("achievements/2/progressMax=5"));
	ASSERT_FALSE(strstr(flat, "achievements/2/progress=") != NULL);
	ASSERT_FALSE(strstr(flat, "achievements/2/iconLocked") != NULL);
	ASSERT_FALSE(strstr(flat, "grantedAt") != NULL);
	ASSERT_FALSE(strstr(flat, "progressIsPercentage") != NULL);
}

TEST(export_reflects_state_after_save)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_achievement_def_t defs[2]; memcpy(defs, DEFS, sizeof defs); defs[1].progress_max = 10; defs[1].progress_is_percentage = true; defs[1].score_value = 3;
	pda_config_t c = cfg(); c.achievements = defs; c.achievement_count = 2; pda_init(pd, &c);
	fake_set_time(777);
	pda_grant("test_achievement");
	pda_advance_to("test_achievement_2", 4);
	pda_save();
	json_flatten(pd, fake_fs_get(EXPORT_PATH, NULL), flat, sizeof flat);
	ASSERT_TRUE(has("achievements/0/grantedAt=777"));
	ASSERT_TRUE(has("achievements/1/progress=4"));
	ASSERT_TRUE(has("achievements/1/progressMax=10"));
	ASSERT_TRUE(has("achievements/1/progressIsPercentage=true"));
	ASSERT_TRUE(has("achievements/1/scoreValue=3"));
	ASSERT_TRUE(fake_fs_export(EXPORT_PATH, PDA_EXPORT_DIR "/after_save.json"));
}

static void mask_timestamps(char* s)
{
	for (char* p = strstr(s, "grantedAt="); p; p = strstr(p + 1, "grantedAt=")) { p += 10; char* e = strchr(p, '\n'); memmove(p + 1, e, strlen(e) + 1); *p = 'T'; }
}

TEST(export_matches_lua_fixture_except_timestamps)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); c.version = NULL;
	fake_fs_put_str("bundle:pdxinfo", "version=0.2\nbuildNumber=4\nbundleID=com.example.achievementtest\n");
	pda_init(pd, &c);
	fake_set_time(830000000);
	pda_grant("test_achievement");
	pda_advance_to("test_achievement_3", 2);
	pda_save();
	static char ours[8192], theirs[8192];
	json_flatten(pd, fake_fs_get(EXPORT_PATH, NULL), ours, sizeof ours);
	ASSERT_TRUE(fake_fs_put_host_file("data:lua_export.json", "fixtures/lua_export.json"));
	json_flatten(pd, fake_fs_get("data:lua_export.json", NULL), theirs, sizeof theirs);
	mask_timestamps(ours); mask_timestamps(theirs);
	if (strcmp(ours, theirs) != 0) { printf("---- ours ----\n%s---- lua ----\n%s", ours, theirs); }
	ASSERT_EQ_STR(ours, theirs);
}

TEST_MAIN({
	RUN(export_written_on_init_with_required_fields);
	RUN(export_omits_defaults_and_writes_optional_score_as_zero);
	RUN(export_reflects_state_after_save);
	RUN(export_matches_lua_fixture_except_timestamps);
})
