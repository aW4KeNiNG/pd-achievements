#include "pda_internal.h"
#define TEST_TEARDOWN pda__reset_for_tests()
#include "harness.h"

static const pda_achievement_def_t DEFS[] = {
	{ .id = "test_achievement", .name = "Achievement 1 Name", .description = "Achievement 1 Description", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_2", .name = "Achievement 2 Name", .description = "Achievement 2 Description", .score_value = PDA_SCORE_OPTIONAL, .icon = "test", .icon_locked = "test_locked" },
	{ .id = "test_achievement_3", .name = "Achievement 3 Name", .description = "Achievement 3 Description", .icon = "test", .progress_max = 5 },
	{ .id = "test_achievement_4", .name = "Achievement 4 Name", .description = "Achievement 4 Description", .is_secret = true, .progress_max = 5 },
	{ .id = "test_achievement_5", .name = "Achievement 5 Name", .description = "Achievement 5 Description", .is_secret = true, .icon_locked = "test_locked" },
};

static const char* PDXINFO =
	"name=Achievement Test\nauthor=You, Inc\ndescription=Testing grounds for adding achievements.\n"
	"bundleID=com.example.achievementtest\nversion=0.2\nbuildNumber=4\n";

static pda_config_t base_config(void)
{
	pda_config_t c = { .game_id = "com.example.achievementtest", .name = "My Awesome Game", .author = "You, Inc",
		.description = "The next (r)evolution in cranking technology.", .achievements = DEFS, .achievement_count = PDA_COUNT(DEFS) };
	return c;
}

TEST(init_copies_definitions_and_exposes_data)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", PDXINFO);
	pda_config_t c = base_config();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	const pda_game_data_t* d = pda_game_data();
	ASSERT_NOT_NULL(d);
	ASSERT_EQ_STR(d->game_id, "com.example.achievementtest");
	ASSERT_EQ_STR(d->name, "My Awesome Game");
	ASSERT_EQ_STR(d->version, "0.2");                /* not configured: from pdxinfo */
	ASSERT_EQ_STR(d->spec_version, "1.0.0");
	ASSERT_EQ_INT(d->count, 5);
	ASSERT_EQ_STR(d->achievements[2].def.id, "test_achievement_3");
	ASSERT_EQ_INT(d->achievements[2].def.progress_max, 5);
	ASSERT_EQ_INT(d->achievements[2].granted_at, 0);
	ASSERT_TRUE(fake_log_contains("version not configured: defaulting to \"0.2\""));
	ASSERT_TRUE(fake_log_contains("Achievements have been initialized!"));
	ASSERT_TRUE(fake_fs_is_dir("/Shared/Achievements/com.example.achievementtest"));
}

TEST(init_defaults_game_id_from_bundle_id_without_user_prefix)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "name=N\nauthor=A\ndescription=D\nversion=1\nbundleID=user.99.com.example.game\n");
	pda_config_t c = base_config(); c.game_id = NULL; c.name = NULL; c.author = NULL; c.description = NULL;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(pda_game_data()->game_id, "com.example.game");
	ASSERT_EQ_STR(pda_game_data()->name, "N");
	ASSERT_TRUE(fake_log_contains("gameID not configured: defaulting to \"com.example.game\""));
}

TEST(init_without_pdxinfo_requires_game_id_and_warns)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = base_config(); c.game_id = NULL;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_MISSING_GAME_ID);
	ASSERT_NULL(pda_game_data());
	c.game_id = "com.x"; c.name = NULL;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_NULL(pda_game_data()->name);
	ASSERT_TRUE(fake_log_contains("WARNING: name not configured AND not present in pdxinfo metadata"));
}

TEST(init_rejects_bad_definitions)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = base_config();
	pda_achievement_def_t bad[2];
	memcpy(bad, DEFS, sizeof bad);
	c.achievements = bad; c.achievement_count = 2;
	bad[1].name = NULL;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_INVALID_FIELD);
	ASSERT_TRUE(fake_log_contains("expected 'name' to be a string"));
	memcpy(bad, DEFS, sizeof bad); bad[1].score_value = -7;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_INVALID_FIELD);
	memcpy(bad, DEFS, sizeof bad); bad[1].progress_max = -1;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_INVALID_FIELD);
	memcpy(bad, DEFS, sizeof bad); bad[1].id = "test_achievement";
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_DUPLICATE_ID);
	ASSERT_TRUE(fake_log_contains("achievement id 'test_achievement' defined multiple times"));
	ASSERT_EQ_INT(fake_alloc_live(), 0);   /* failed init leaves nothing behind */
	c.achievements = NULL; c.achievement_count = 3;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_INVALID_FIELD);
	ASSERT_EQ_INT(pda_init(pd, NULL), PDA_ERR_INVALID_FIELD);
}

TEST(init_twice_is_rejected_and_zero_achievements_warns)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = base_config(); c.achievement_count = 0; c.achievements = NULL;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(fake_log_contains("WARNING: no achievements configured"));
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_ALREADY_INITIALIZED);
	ASSERT_EQ_INT(pda_game_data()->count, 0);
}

TEST(quiet_suppresses_logging)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = base_config(); c.quiet = true;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_FALSE(fake_log_contains("Initializing achievements"));
}

TEST(get_info_and_is_granted_before_init_and_after)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_NULL(pda_get_info("test_achievement"));
	ASSERT_FALSE(pda_is_granted("test_achievement"));
	pda_config_t c = base_config();
	pda_init(pd, &c);
	const pda_achievement_t* a = pda_get_info("test_achievement_4");
	ASSERT_NOT_NULL(a);
	ASSERT_TRUE(a->def.is_secret);
	ASSERT_NULL(pda_get_info("nope"));
	ASSERT_NULL(pda_get_info(NULL));
	ASSERT_FALSE(pda_is_granted("test_achievement_4"));
}

TEST(play_calls_before_init_or_after_failed_init_return_false)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_FALSE(pda_grant("x"));                         /* no pd yet: nothing to log through */
	ASSERT_FALSE(pda_revoke("x"));
	ASSERT_FALSE(pda_advance("x", 1));
	ASSERT_FALSE(pda_advance_to("x", 1));
	pda_config_t c = base_config();
	pda_achievement_def_t dup[2];
	memcpy(dup, DEFS, sizeof dup); dup[1].id = dup[0].id;
	c.achievements = dup; c.achievement_count = 2;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_ERR_DUPLICATE_ID);
	ASSERT_FALSE(pda_grant("test_achievement"));
	ASSERT_FALSE(pda_revoke("test_achievement"));
	ASSERT_FALSE(pda_advance("test_achievement", 1));
	ASSERT_FALSE(pda_advance_to("test_achievement", 1));
}

TEST(icon_locked_without_icon_warns_but_is_accepted)
{
	PlaydateAPI* pd = fake_pd_create();
	pda_config_t c = base_config();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_TRUE(fake_log_contains("WARNING: achievement 'test_achievement_5' has iconLocked without icon"));
}

TEST(score_helper)
{
	pda_achievement_def_t d = { .id = "x" };
	ASSERT_EQ_INT(pda__score(&d), 1);
	d.score_value = 3; ASSERT_EQ_INT(pda__score(&d), 3);
	d.score_value = PDA_SCORE_OPTIONAL; ASSERT_EQ_INT(pda__score(&d), 0);
}

static int ev_count; static pda_event_t ev_last; static char ev_id[64]; static int ev_prev; static void* ev_ud;
static void on_event(pda_event_t e, const char* id, int prev, void* ud) { ev_count++; ev_last = e; strncpy(ev_id, id, 63); ev_id[63] = 0; ev_prev = prev; ev_ud = ud; }

static void init_default(PlaydateAPI* pd) { pda_config_t c = base_config(); pda_init(pd, &c); ev_count = 0; }

TEST(grant_sets_time_once_and_emits)
{
	PlaydateAPI* pd = fake_pd_create();
	init_default(pd);
	fake_set_time(1000);
	pda_set_event_callback(on_event, (void*)0x42);
	ASSERT_TRUE(pda_grant("test_achievement"));
	ASSERT_TRUE(pda_is_granted("test_achievement"));
	ASSERT_EQ_INT(pda_get_info("test_achievement")->granted_at, 1000);
	ASSERT_EQ_INT(ev_count, 1); ASSERT_EQ_INT(ev_last, PDA_EVENT_GRANT); ASSERT_EQ_STR(ev_id, "test_achievement"); ASSERT_TRUE(ev_ud == (void*)0x42);
	fake_set_time(2000);
	ASSERT_FALSE(pda_grant("test_achievement"));         /* already granted, time unchanged */
	ASSERT_EQ_INT(pda_get_info("test_achievement")->granted_at, 1000);
	ASSERT_EQ_INT(ev_count, 1);
	ASSERT_FALSE(pda_grant("nope"));
	ASSERT_TRUE(fake_log_contains("attempt to grant unconfigured achievement 'nope'"));
	ASSERT_FALSE(pda_grant(NULL));
}

TEST(revoke_clears_and_emits)
{
	PlaydateAPI* pd = fake_pd_create();
	init_default(pd); fake_set_time(1000);
	pda_grant("test_achievement");
	pda_set_event_callback(on_event, NULL);
	ASSERT_TRUE(pda_revoke("test_achievement"));
	ASSERT_FALSE(pda_is_granted("test_achievement"));
	ASSERT_EQ_INT(ev_last, PDA_EVENT_REVOKE);
	ASSERT_TRUE(pda_revoke("test_achievement"));         /* revoking twice is still true, like Lua */
	ASSERT_FALSE(pda_revoke("nope"));
	ASSERT_TRUE(fake_log_contains("attempt to revoke unconfigured achievement 'nope'"));
}

TEST(advance_to_clamps_grants_and_revokes)
{
	PlaydateAPI* pd = fake_pd_create();
	init_default(pd); fake_set_time(500);
	pda_set_event_callback(on_event, NULL);
	ASSERT_TRUE(pda_advance_to("test_achievement_3", 3));
	ASSERT_EQ_INT(pda_get_info("test_achievement_3")->progress, 3);
	ASSERT_EQ_INT(ev_count, 1); ASSERT_EQ_INT(ev_last, PDA_EVENT_ADVANCE); ASSERT_EQ_INT(ev_prev, 0);
	ASSERT_TRUE(pda_advance_to("test_achievement_3", 99));
	ASSERT_EQ_INT(pda_get_info("test_achievement_3")->progress, 5);
	ASSERT_TRUE(pda_is_granted("test_achievement_3"));
	ASSERT_EQ_INT(ev_count, 3);                           /* GRANT then ADVANCE */
	ASSERT_EQ_INT(ev_last, PDA_EVENT_ADVANCE); ASSERT_EQ_INT(ev_prev, 3);
	ASSERT_TRUE(pda_advance_to("test_achievement_3", -4));
	ASSERT_EQ_INT(pda_get_info("test_achievement_3")->progress, 0);
	ASSERT_FALSE(pda_is_granted("test_achievement_3"));   /* dropped below max: revoked */
	ASSERT_FALSE(pda_advance_to("test_achievement", 1));
	ASSERT_TRUE(fake_log_contains("attempt to progress an achievement without a configured 'progressMax'"));
	ASSERT_FALSE(pda_advance_to("nope", 1));
	ASSERT_TRUE(fake_log_contains("attempt to progress unconfigured achievement 'nope'"));
}

TEST(advance_adds_delta)
{
	PlaydateAPI* pd = fake_pd_create();
	init_default(pd); fake_set_time(500);
	ASSERT_TRUE(pda_advance("test_achievement_4", 2));
	ASSERT_TRUE(pda_advance("test_achievement_4", 2));
	ASSERT_EQ_INT(pda_get_info("test_achievement_4")->progress, 4);
	ASSERT_TRUE(pda_advance("test_achievement_4", -1));
	ASSERT_EQ_INT(pda_get_info("test_achievement_4")->progress, 3);
	ASSERT_TRUE(pda_advance("test_achievement_4", 10));
	ASSERT_TRUE(pda_is_granted("test_achievement_4"));
	ASSERT_FALSE(pda_advance("test_achievement", 1));
	ASSERT_FALSE(pda_advance("nope", 1));
}

TEST(completion_percentage_is_weighted)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_NEAR(pda_completion_percentage(), 1.0, 1e-6);   /* not initialized: total 0 */
	init_default(pd); fake_set_time(500);
	/* weights: 1, 0 (optional), 1, 1, 1 => total 4 */
	ASSERT_NEAR(pda_completion_percentage(), 0.0, 1e-6);
	pda_grant("test_achievement");
	ASSERT_NEAR(pda_completion_percentage(), 0.25, 1e-6);
	pda_grant("test_achievement_2");                       /* optional: no change */
	ASSERT_NEAR(pda_completion_percentage(), 0.25, 1e-6);
	pda_advance_to("test_achievement_3", 2);               /* 2/5 of weight 1 */
	ASSERT_NEAR(pda_completion_percentage(), 0.35, 1e-6);
	pda_advance_to("test_achievement_3", 5);
	ASSERT_NEAR(pda_completion_percentage(), 0.5, 1e-6);
}

TEST(event_callback_can_be_read_back_and_cleared)
{
	PlaydateAPI* pd = fake_pd_create();
	init_default(pd);
	pda_event_fn fn = NULL; void* ud = (void*)1;
	pda_get_event_callback(&fn, &ud);
	ASSERT_NULL((void*)fn); ASSERT_NULL(ud);
	pda_set_event_callback(on_event, (void*)7);
	pda_get_event_callback(&fn, &ud);
	ASSERT_TRUE(fn == on_event); ASSERT_TRUE(ud == (void*)7);
	pda_set_event_callback(NULL, NULL);
	fake_set_time(5); pda_grant("test_achievement");
	ASSERT_EQ_INT(ev_count, 0);
}

TEST(init_allocations_are_bounded_and_play_allocates_nothing)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", PDXINFO);
	fake_fs_put_str("bundle:test.pdi", "T"); fake_fs_put_str("bundle:test_locked.pdi", "L");
	pda_config_t c = base_config();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	/* achievements array + 5 pdxinfo strings (name, author, description, version, bundleID) */
	ASSERT_EQ_INT(fake_alloc_live(), 6);
	fake_set_time(9);
	pda_grant("test_achievement"); pda_advance("test_achievement_3", 2); pda_revoke("test_achievement");
	pda_completion_percentage(); pda_get_info("test_achievement_4"); pda_is_granted("x");
	ASSERT_EQ_INT(fake_alloc_live(), 6);
	pda_save();
	ASSERT_EQ_INT(fake_alloc_live(), 6);
	pda__reset_for_tests();
	ASSERT_EQ_INT(fake_alloc_live(), 0);
}

TEST_MAIN({
	RUN(init_copies_definitions_and_exposes_data);
	RUN(init_defaults_game_id_from_bundle_id_without_user_prefix);
	RUN(init_without_pdxinfo_requires_game_id_and_warns);
	RUN(init_rejects_bad_definitions);
	RUN(init_twice_is_rejected_and_zero_achievements_warns);
	RUN(quiet_suppresses_logging);
	RUN(get_info_and_is_granted_before_init_and_after);
	RUN(play_calls_before_init_or_after_failed_init_return_false);
	RUN(icon_locked_without_icon_warns_but_is_accepted);
	RUN(score_helper);
	RUN(grant_sets_time_once_and_emits);
	RUN(revoke_clears_and_emits);
	RUN(advance_to_clamps_grants_and_revokes);
	RUN(advance_adds_delta);
	RUN(completion_percentage_is_weighted);
	RUN(event_callback_can_be_read_back_and_cleared);
	RUN(init_allocations_are_bounded_and_play_allocates_nothing);
})
