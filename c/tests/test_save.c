#include "pda_internal.h"
#define TEST_TEARDOWN pda__reset_for_tests()
#include "harness.h"

static const pda_achievement_def_t DEFS[] = {
	{ .id = "test_achievement", .name = "A1", .description = "D1", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_2", .name = "A2", .description = "D2", .score_value = PDA_SCORE_OPTIONAL },
	{ .id = "test_achievement_3", .name = "A3", .description = "D3", .progress_max = 5 },
	{ .id = "test_achievement_4", .name = "A4", .description = "D4", .is_secret = true, .progress_max = 5 },
	{ .id = "test_achievement_5", .name = "A5", .description = "D5", .is_secret = true },
};
static pda_config_t cfg(void)
{
	pda_config_t c = { .game_id = "com.example.achievementtest", .name = "G", .author = "A", .description = "D", .version = "1",
		.achievements = DEFS, .achievement_count = PDA_COUNT(DEFS), .quiet = true };
	return c;
}

TEST(save_writes_compact_lua_format)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); pda_init(pd, &c);
	fake_set_time(1000);
	pda_grant("test_achievement");
	pda_advance_to("test_achievement_3", 2);
	pda_save();
	ASSERT_EQ_STR(fake_fs_get("data:Achievements.json", NULL),
		"{\"grantedAt\":{\"test_achievement\":1000},\"progress\":{\"test_achievement_3\":2}}");
}

TEST(save_then_init_restores_state)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); pda_init(pd, &c);
	fake_set_time(1000);
	pda_grant("test_achievement_5");
	pda_advance_to("test_achievement_4", 3);
	pda_save();
	pda__reset_for_tests();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(pda_is_granted("test_achievement_5"));
	ASSERT_EQ_INT(pda_get_info("test_achievement_5")->granted_at, 1000);
	ASSERT_EQ_INT(pda_get_info("test_achievement_4")->progress, 3);
	ASSERT_FALSE(pda_is_granted("test_achievement_4"));
	ASSERT_EQ_INT(pda_get_info("test_achievement")->progress, 0);
}

TEST(load_lua_fixture)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_TRUE(fake_fs_put_host_file("data:Achievements.json", "fixtures/lua_save.json"));
	pda_config_t c = cfg(); ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(pda_is_granted("test_achievement"));
	ASSERT_TRUE(pda_get_info("test_achievement")->granted_at > 0);
	ASSERT_EQ_INT(pda_get_info("test_achievement_3")->progress, 2);
	ASSERT_FALSE(pda_is_granted("test_achievement_3"));
}

TEST(load_ignores_unknown_ids_and_progress_of_non_incremental)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("data:Achievements.json",
		"{\"grantedAt\":{\"retired\":5,\"test_achievement_2\":7},\"progress\":{\"test_achievement\":3,\"retired\":1,\"test_achievement_3\":4},\"extra\":{\"test_achievement\":9}}");
	pda_config_t c = cfg(); ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(pda_is_granted("test_achievement_2"));
	ASSERT_EQ_INT(pda_get_info("test_achievement")->progress, 0);    /* not incremental: ignored */
	ASSERT_EQ_INT(pda_get_info("test_achievement")->granted_at, 0);  /* "extra" section ignored */
	ASSERT_EQ_INT(pda_get_info("test_achievement_3")->progress, 4);
}

TEST(load_missing_or_malformed_file_leaves_zeros)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_FALSE(pda_is_granted("test_achievement"));
	pda__reset_for_tests();
	fake_fs_put_str("data:Achievements.json", "{\"grantedAt\":{\"test_achievement\":");
	c.quiet = false;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(fake_log_contains("Achievements.json"));
	ASSERT_FALSE(pda_is_granted("test_achievement"));
}

TEST(save_on_grant_or_revoke_flag)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = cfg(); c.save_on_grant_or_revoke = true; pda_init(pd, &c);
	fake_set_time(20);
	pda_grant("test_achievement");
	ASSERT_EQ_STR(fake_fs_get("data:Achievements.json", NULL), "{\"grantedAt\":{\"test_achievement\":20},\"progress\":{}}");
	pda_revoke("test_achievement");
	ASSERT_EQ_STR(fake_fs_get("data:Achievements.json", NULL), "{\"grantedAt\":{},\"progress\":{}}");
	pda_advance_to("test_achievement_3", 1);   /* progress alone does not save, like Lua */
	ASSERT_EQ_STR(fake_fs_get("data:Achievements.json", NULL), "{\"grantedAt\":{},\"progress\":{}}");
}

TEST_MAIN({
	RUN(save_writes_compact_lua_format);
	RUN(save_then_init_restores_state);
	RUN(load_lua_fixture);
	RUN(load_ignores_unknown_ids_and_progress_of_non_incremental);
	RUN(load_missing_or_malformed_file_leaves_zeros);
	RUN(save_on_grant_or_revoke_flag);
})
