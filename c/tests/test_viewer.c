#include "pda_internal.h"
#include "pda_ui.h"
#define TEST_TEARDOWN do { pda__viewer_reset(); pda_ui_clear_cache(fake_pd_get()); pda__reset_for_tests(); } while (0)
#include "harness.h"

/* a: granted 100; b: granted 200; c: 3/10; d: 5/10 percentage; e: locked; f: secret locked; g: secret granted 50 */
static const pda_achievement_def_t DEFS[] = {
	{ .id = "a", .name = "Delta", .description = "D" },
	{ .id = "b", .name = "Alpha", .description = "D" },
	{ .id = "c", .name = "Charlie", .description = "D", .progress_max = 10 },
	{ .id = "d", .name = "Bravo", .description = "D", .progress_max = 10, .progress_is_percentage = true },
	{ .id = "e", .name = "Echo", .description = "D" },
	{ .id = "f", .name = "Foxtrot", .description = "D", .is_secret = true },
	{ .id = "g", .name = "Golf", .description = "D", .is_secret = true },
};
static void put_assets(void)
{
	const char* imgs[] = { "check_box", "check_box_checked", "default_icon", "default_icon_locked", "check_box_anim-table-15-15", "mask_anim-table-32-32", "back_button", "about_button", "about_screen" };
	for (int i = 0; i < 9; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pdi", imgs[i]); fake_fs_put_str(p, "x"); }
	const char* fonts[] = { "Nontendo-Light", "Nontendo-Bold", "font-Bitmore" };
	for (int i = 0; i < 3; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pft", fonts[i]); fake_fs_put_str(p, "x"); }
	const char* snds[] = { "launchSound", "exitSound", "sortSound", "scrollSound" };
	for (int i = 0; i < 4; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pda", snds[i]); fake_fs_put_str(p, "x"); }
}
static PlaydateAPI* setup(void)
{
	PlaydateAPI* pd = fake_pd_create();
	put_assets();
	pda_config_t c = { .game_id = "com.me", .name = "G", .author = "A", .description = "D", .version = "1", .achievements = DEFS, .achievement_count = PDA_COUNT(DEFS), .quiet = true };
	pda_init(pd, &c);
	fake_set_time(100); pda_grant("a");
	fake_set_time(200); pda_grant("b");
	fake_set_time(50); pda_grant("g");
	pda_advance_to("c", 3); pda_advance_to("d", 5);
	fake_set_refresh_rate(30.0f);
	return pd;
}
static void frames(int n) { for (int i = 0; i < n; i++) pda_viewer_update(); }
static pda__viewer_debug_t dbg(void) { pda__viewer_debug_t d; pda__viewer_debug(&d); return d; }
static int order_is(const int* order, const char* ids)   /* ids like "abcdefg" in definition-letter order */
{
	for (int i = 0; ids[i]; i++) if (DEFS[order[i]].id[0] != ids[i]) return 0;
	return 1;
}

TEST(requires_core_and_launch_takes_over_display)
{
	fake_pd_create();
	ASSERT_FALSE(pda_viewer_init(NULL));
	ASSERT_FALSE(pda_viewer_launch(NULL));
	setup();
	ASSERT_TRUE(pda_viewer_init(NULL));
	ASSERT_FALSE(pda_viewer_has_launched());
	ASSERT_FALSE(pda_viewer_update());
	fake_set_scale(2);
	ASSERT_TRUE(pda_viewer_launch(NULL));
	ASSERT_TRUE(pda_viewer_has_launched());
	ASSERT_NEAR(fake_get_refresh_rate(), 50.0, 1e-6);
	ASSERT_EQ_INT(fake_get_scale(), 1);
	const char* snd; fake_sound_last_play(&snd, NULL, NULL); ASSERT_EQ_STR(snd, "achievements/assets/launchSound");
	ASSERT_FALSE(pda_viewer_launch(NULL));                /* already running */
	ASSERT_TRUE(pda_viewer_update()); ASSERT_EQ_INT(dbg().phase, 1);
	frames(19); ASSERT_EQ_INT(dbg().phase, 1);            /* 20 frames: anim_frame becomes 21 only on the 21st */
	frames(1); ASSERT_EQ_INT(dbg().phase, 2);
	ASSERT_TRUE(fake_gfx_calls("drawBitmap") > 20);       /* backdrop, cards, title, buttons */
}

TEST(counts_and_default_sort)
{
	setup();
	pda_viewer_launch(NULL);
	pda__viewer_debug_t d = dbg();
	ASSERT_EQ_INT(d.count, 7);
	ASSERT_EQ_INT(d.num_hidden, 1);                       /* f */
	ASSERT_EQ_INT(d.num_completed, 3);                    /* a, b, g */
	ASSERT_EQ_INT(d.possible_score, 7);
	ASSERT_EQ_INT(d.completion_score, 38);                /* 3 + 0.3 + 0.5 = 3.8 (tenths) */
	ASSERT_NEAR(d.completion, 3.8 / 7.0, 1e-5);
	ASSERT_EQ_INT(d.card_height, 90);
	ASSERT_TRUE(order_is(d.order, "abcdegf"));            /* definition order, hidden last */
}

TEST(sort_orders_match_lua)
{
	setup();
	pda_viewer_config_t c = { .sort_order = PDA_SORT_RECENT };
	pda_viewer_launch(&c);
	ASSERT_TRUE(order_is(dbg().order, "bagcdef"));        /* granted by time desc, then locked by index, hidden last */
	pda__viewer_reset();
	pda_viewer_config_t c2 = { .sort_order = PDA_SORT_PROGRESS };
	pda_viewer_launch(&c2);
	ASSERT_TRUE(order_is(dbg().order, "dceabgf"));        /* in-progress by fraction desc, other locked, granted by index, hidden */
	pda__viewer_reset();
	pda_viewer_config_t c3 = { .sort_order = PDA_SORT_NAME };
	pda_viewer_launch(&c3);
	ASSERT_TRUE(order_is(dbg().order, "bdcaegf"));        /* Alpha Bravo Charlie Delta Echo Golf, Foxtrot hidden */
}

TEST(right_and_left_cycle_sort_and_scroll_to_top)
{
	setup();
	pda_viewer_launch(NULL);
	frames(21);
	int plays = fake_sound_play_count();
	fake_set_buttons(0, kButtonRight); frames(1);
	pda__viewer_debug_t d = dbg(); ASSERT_EQ_INT(d.sort_order, PDA_SORT_RECENT);
	ASSERT_EQ_INT(fake_sound_play_count(), plays + 1);
	fake_set_buttons(0, kButtonLeft); frames(1); fake_set_buttons(0, kButtonLeft); frames(1);
	ASSERT_EQ_INT(dbg().sort_order, PDA_SORT_NAME);
	ASSERT_TRUE(order_is(dbg().order, "bdcaegf"));
}

TEST(scrolling_with_buttons_and_crank)
{
	setup();
	pda_viewer_config_t c = { .num_description_lines = 3 };   /* taller cards: 106 px, 6 visible + summary */
	pda_viewer_launch(&c);
	frames(21);
	pda__viewer_debug_t d = dbg();
	/* max = y(last visible=5th index) + h - 240 + 16 + summary(48): 72 + 5*114 + 106 - 240 + 16 + 48 = 572 */
	ASSERT_NEAR(d.max_scroll, 572.0, 1e-3);
	ASSERT_NEAR(d.scroll, 0.0, 1e-3);
	fake_set_buttons(kButtonDown, 0);
	for (int i = 0; i < 30; i++) { fake_set_buttons(kButtonDown, 0); pda_viewer_update(); }
	d = dbg(); ASSERT_TRUE(d.scroll > 50.0f);
	for (int i = 0; i < 200; i++) { fake_set_buttons(kButtonDown, 0); pda_viewer_update(); }
	d = dbg(); ASSERT_NEAR(d.scroll, 572.0, 1e-3);          /* clamped */
	for (int i = 0; i < 400; i++) { fake_set_buttons(kButtonUp, 0); pda_viewer_update(); }
	ASSERT_NEAR(dbg().scroll, 0.0, 1e-3);
	fake_set_buttons(0, 0);
	fake_set_crank(40.0f); pda_viewer_update();
	d = dbg(); ASSERT_TRUE(d.scroll > 40.0f && d.scroll < 200.0f);   /* accelerated */
	fake_set_crank(-500.0f); pda_viewer_update();
	ASSERT_NEAR(dbg().scroll, 0.0, 1e-3);
}

TEST(about_screen_opens_and_closes_then_b_exits)
{
	setup();
	pda_viewer_launch(NULL);
	frames(21);
	ASSERT_EQ_INT(dbg().about_anim, -1);
	int errors = fake_error_count();
	fake_set_buttons(0, kButtonA); frames(1);
	ASSERT_TRUE(dbg().about_anim >= 0);
	frames(15); ASSERT_EQ_INT(dbg().about_anim, 12);
	ASSERT_TRUE(fake_gfx_calls("setStencilImage") >= 2);   /* faded drawing while opening */
	ASSERT_EQ_INT(fake_error_count(), errors);               /* the fake rejects stencils the SDK crashes on */
	fake_set_buttons(0, kButtonB); frames(1);
	frames(15); ASSERT_EQ_INT(dbg().about_anim, -1);
	ASSERT_EQ_INT(dbg().phase, 2);
	fake_set_buttons(0, kButtonB); frames(1);
	ASSERT_EQ_INT(dbg().phase, 3);
}

static int returned; static void on_return(void* ud) { returned++; (void)ud; }
static float last_fade; static void on_update(float f, void* ud) { last_fade = f; (void)ud; }
TEST(exit_restores_display_and_calls_return)
{
	setup();
	returned = 0;
	fake_set_scale(2);
	pda_viewer_config_t c = { .return_fn = on_return, .update_fn = on_update, .userdata = (void*)1 };
	pda_viewer_launch(&c);
	frames(21);
	ASSERT_NEAR(last_fade, 1.0, 1e-6);
	fake_set_buttons(0, kButtonB); frames(1);
	ASSERT_EQ_INT(dbg().phase, 3);
	ASSERT_TRUE(pda_viewer_has_launched());
	frames(20);
	ASSERT_TRUE(pda_viewer_has_launched());
	ASSERT_TRUE(pda_viewer_update() == false);              /* 22nd frame: done */
	ASSERT_FALSE(pda_viewer_has_launched());
	ASSERT_EQ_INT(returned, 1);
	ASSERT_NEAR(last_fade, 0.0, 1e-6);
	ASSERT_NEAR(fake_get_refresh_rate(), 30.0, 1e-6);
	ASSERT_EQ_INT(fake_get_scale(), 2);
	ASSERT_TRUE(pda_viewer_launch(NULL));                   /* can launch again */
	pda_viewer_force_exit();
	ASSERT_EQ_INT(dbg().phase, 3);
	pda_viewer_force_exit();                                /* idempotent while exiting */
	frames(30);
	ASSERT_EQ_INT(returned, 2);
}

static pda_game_data_t* other_game(void)   /* 2 achievements: o granted, q secret */
{
	fake_fs_put_str("/Shared/Achievements/com.other/Achievements.json",
		"{\"specVersion\":\"1.0.0\",\"gameID\":\"com.other\",\"achievements\":[{\"id\":\"o\",\"name\":\"O\",\"description\":\"DO\",\"grantedAt\":5},{\"id\":\"q\",\"name\":\"Q\",\"description\":\"DQ\",\"isSecret\":true}]}");
	return pda_crossgame_get_data("com.other");
}
static void close_viewer(void) { pda_viewer_force_exit(); frames(30); }

TEST(foreign_game_data_and_no_background)
{
	setup();
	pda_game_data_t* other = other_game();
	pda_viewer_config_t c = { .game_data = other, .disable_background = true, .disable_about_screen = true, .summary_mode = PDA_SUMMARY_SCORE };
	ASSERT_TRUE(pda_viewer_launch(&c));
	pda__viewer_debug_t d = dbg();
	ASSERT_EQ_INT(d.count, 2); ASSERT_EQ_INT(d.num_hidden, 1); ASSERT_EQ_INT(d.num_completed, 1);
	frames(21);
	ASSERT_EQ_INT(dbg().phase, 2);
	fake_set_buttons(0, kButtonA); frames(1);
	ASSERT_EQ_INT(dbg().about_anim, -1);                    /* about screen disabled */
	pda__viewer_reset();
	pda_crossgame_free_data(other);
}

static pda_game_data_t* shown;
static void free_shown(void* ud) { (void)ud; ASSERT_FALSE(pda_viewer_has_launched()); pda_crossgame_free_data(shown); shown = NULL; }
TEST(config_without_game_data_shows_local_game_after_foreign_was_freed)
{
	setup();
	shown = other_game();
	pda_viewer_config_t c = { .game_data = shown, .return_fn = free_shown };
	ASSERT_TRUE(pda_viewer_launch(&c));
	ASSERT_EQ_INT(dbg().count, 2);
	close_viewer();
	ASSERT_NULL(shown);                                     /* return_fn freed it */
	pda_viewer_config_t local = { .num_description_lines = 1 };
	ASSERT_TRUE(pda_viewer_launch(&local));
	pda__viewer_debug_t d = dbg();
	ASSERT_EQ_INT(d.count, 7); ASSERT_EQ_INT(d.num_completed, 3);
	ASSERT_TRUE(order_is(d.order, "abcdegf"));
	frames(25);
}

TEST(viewer_forgets_foreign_game_data_when_it_closes)
{
	setup();
	shown = other_game();
	pda_viewer_config_t c = { .game_data = shown, .return_fn = free_shown };
	ASSERT_TRUE(pda_viewer_launch(&c));
	close_viewer();
	ASSERT_TRUE(pda_viewer_launch(NULL));                   /* keeps the config, not the freed data */
	ASSERT_EQ_INT(dbg().count, 7);
	frames(25);
}

TEST(init_null_keeps_game_data_and_config_without_it_switches_to_local)
{
	setup();
	pda_game_data_t* other = other_game();
	pda_viewer_config_t c = { .game_data = other };
	ASSERT_TRUE(pda_viewer_init(&c));
	ASSERT_TRUE(pda_viewer_init(NULL));
	ASSERT_TRUE(pda_viewer_launch(NULL));
	ASSERT_EQ_INT(dbg().count, 2);
	close_viewer();
	ASSERT_TRUE(pda_viewer_init(&c));
	pda_viewer_config_t c2 = { .sort_order = PDA_SORT_NAME };
	ASSERT_TRUE(pda_viewer_init(&c2));                      /* no game_data: the local game */
	pda_crossgame_free_data(other);
	ASSERT_TRUE(pda_viewer_launch(NULL));
	ASSERT_EQ_INT(dbg().count, 7);
	ASSERT_TRUE(order_is(dbg().order, "bdcaegf"));
}

TEST(open_viewer_keeps_its_game_data)
{
	setup();
	pda_game_data_t* other = other_game();
	pda_viewer_config_t c = { .game_data = other };
	ASSERT_TRUE(pda_viewer_launch(&c));
	frames(21);
	pda_viewer_config_t local = { .sound_volume = 0.5f };
	ASSERT_FALSE(pda_viewer_launch(&local));                /* already open: config not applied */
	ASSERT_TRUE(pda_viewer_init(&local));                   /* applies, but the open viewer keeps its data */
	ASSERT_EQ_INT(dbg().count, 2);
	frames(5);
	ASSERT_EQ_INT(dbg().phase, 2);
	close_viewer();
	pda_crossgame_free_data(other);
	ASSERT_TRUE(pda_viewer_launch(NULL));
	ASSERT_EQ_INT(dbg().count, 7);
}

TEST(reset_frees_everything)
{
	setup();
	pda_viewer_launch(NULL);
	frames(25);
	int before = fake_alloc_live();
	pda__viewer_reset();
	pda_ui_clear_cache(fake_pd_get());
	ASSERT_TRUE(fake_alloc_live() < before);
	ASSERT_EQ_INT(fake_bitmaps_live(), 0);
}

TEST_MAIN({
	RUN(requires_core_and_launch_takes_over_display);
	RUN(counts_and_default_sort);
	RUN(sort_orders_match_lua);
	RUN(right_and_left_cycle_sort_and_scroll_to_top);
	RUN(scrolling_with_buttons_and_crank);
	RUN(about_screen_opens_and_closes_then_b_exits);
	RUN(exit_restores_display_and_calls_return);
	RUN(foreign_game_data_and_no_background);
	RUN(config_without_game_data_shows_local_game_after_foreign_was_freed);
	RUN(viewer_forgets_foreign_game_data_when_it_closes);
	RUN(init_null_keeps_game_data_and_config_without_it_switches_to_local);
	RUN(open_viewer_keeps_its_game_data);
	RUN(reset_frees_everything);
})
