#include "pda_internal.h"
#include "pda_ui.h"
#define TEST_TEARDOWN do { pda__toasts_reset(); pda_ui_clear_cache(fake_pd_get()); pda__reset_for_tests(); } while (0)
#include "harness.h"

static const pda_achievement_def_t DEFS[] = {
	{ .id = "a", .name = "A", .description = "DA", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "p", .name = "P", .description = "DP", .progress_max = 20 },
	{ .id = "s", .name = "S", .description = "DS", .is_secret = true, .progress_max = 4 },
};
static void put_assets(void)
{
	const char* imgs[] = { "check_box", "check_box_checked", "default_icon", "default_icon_locked", "check_box_anim-table-15-15", "mask_anim-table-32-32" };
	for (int i = 0; i < 6; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pdi", imgs[i]); fake_fs_put_str(p, "x"); }
	const char* fonts[] = { "Nontendo-Light", "Nontendo-Bold", "font-Bitmore" };
	for (int i = 0; i < 3; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pft", fonts[i]); fake_fs_put_str(p, "x"); }
	fake_fs_put_str("bundle:achievements/assets/toastSound.pda", "x");
	fake_fs_put_str("bundle:achievements/assets/toastProgressSound.pda", "x");
	fake_fs_put_str("bundle:test.pdi", "x"); fake_fs_put_str("bundle:test_locked.pdi", "x");
}
static PlaydateAPI* setup(void)
{
	PlaydateAPI* pd = fake_pd_create();
	put_assets();
	pda_config_t c = { .game_id = "com.me", .name = "G", .author = "A", .description = "D", .version = "1", .achievements = DEFS, .achievement_count = 3, .quiet = true };
	pda_init(pd, &c);
	fake_set_refresh_rate(30.0f);
	return pd;
}
static void frames(int n)   /* one frame = 1/refresh of fake time, then an update */
{
	for (int i = 0; i < n; i++) { fake_advance_ms(1000.0 / fake_get_refresh_rate()); pda_toasts_update(); }
}
static void frames_at(float fps, int n) { fake_set_refresh_rate(fps); frames(n); }
static double run_to_end(float fps)   /* fake ms until the sequence ends */
{
	fake_set_refresh_rate(fps);
	int n = 0;
	while (pda_toasts_is_toasting() && n < 100000) { frames(1); n++; }
	return n * (1000.0 / fps);
}
static pda__toasts_debug_t dbg(void) { pda__toasts_debug_t d; pda__toasts_debug(&d); return d; }

TEST(toast_queues_and_runs_through_phases)
{
	setup();
	ASSERT_FALSE(pda_toasts_is_toasting());
	pda_toasts_update();                                   /* idle: nothing drawn */
	ASSERT_EQ_INT(fake_gfx_calls("drawBitmap"), 0);
	ASSERT_FALSE(pda_toasts_toast("nope"));
	fake_set_time(9); pda_grant("a");
	ASSERT_TRUE(pda_toasts_toast("a"));
	ASSERT_TRUE(pda_toasts_is_toasting());
	pda_toasts_update();                                   /* first frame: sound + card render + draw */
	ASSERT_EQ_INT(fake_sound_play_count(), 1);
	const char* snd; fake_sound_last_play(&snd, NULL, NULL); ASSERT_EQ_STR(snd, "achievements/assets/toastSound");
	pda__toasts_debug_t d = dbg();
	ASSERT_EQ_INT(d.phase, 1); ASSERT_EQ_INT(d.w, 300); ASSERT_EQ_INT(d.h, 90); ASSERT_FALSE(d.mini);
	ASSERT_TRUE(fake_gfx_calls("drawBitmap") >= 1);
	frames(8);                                             /* 9 frames = 0.3 s > IN */
	d = dbg(); ASSERT_EQ_INT(d.phase, 2); ASSERT_EQ_INT(d.x, 50); ASSERT_EQ_INT(d.y, 240 - 12 - 90);
	frames(90);                                            /* 3 s pause (+1 frame) */
	frames(2);
	d = dbg(); ASSERT_EQ_INT(d.phase, 3);
	frames(8); d = dbg(); ASSERT_EQ_INT(d.phase, 4);
	frames(8);
	ASSERT_FALSE(pda_toasts_is_toasting());
	ASSERT_EQ_INT(dbg().phase, 0);
}

TEST(progress_toast_uses_progress_sound_and_no_animation)
{
	setup();
	pda_advance_to("p", 5);
	pda_toasts_toast("p");
	pda_toasts_update();
	const char* snd; fake_sound_last_play(&snd, NULL, NULL); ASSERT_EQ_STR(snd, "achievements/assets/toastProgressSound");
	frames(8);
	pda__toasts_debug_t d = dbg(); ASSERT_EQ_INT(d.phase, 2); ASSERT_EQ_INT(d.checkbox_frame, 0); ASSERT_EQ_INT(d.mask_frame, 0);
}

TEST(granted_toast_animates_checkbox_then_icon)
{
	setup();
	fake_set_time(9); pda_grant("a");
	pda_toasts_toast("a");
	frames(1); ASSERT_EQ_INT(dbg().checkbox_frame, 1);    /* in: first frame, locked icon */
	frames(8);                                             /* pause starts */
	frames(8);                                             /* 0.27 s into pause: checkbox mid-way, icon not yet (delay 0.6) */
	pda__toasts_debug_t d = dbg(); ASSERT_TRUE(d.checkbox_frame > 1 && d.checkbox_frame <= 8); ASSERT_EQ_INT(d.mask_frame, 1);
	frames(20);                                            /* 0.93 s: checkbox done (8), icon mid-way */
	d = dbg(); ASSERT_EQ_INT(d.checkbox_frame, 8); ASSERT_TRUE(d.mask_frame > 1 && d.mask_frame < 8);
	frames(10);                                            /* 1.27 s: icon done */
	ASSERT_EQ_INT(dbg().mask_frame, 8);
}

TEST(no_unlock_animation_and_mini_layout)
{
	setup();
	pda_toasts_config_t c = { .mini_mode = true, .no_unlock_animation = true, .num_description_lines = 1 };
	pda_toasts_init(&c);
	fake_set_time(9); pda_grant("a");
	pda_toasts_toast("a");
	frames(9);
	pda__toasts_debug_t d = dbg();
	ASSERT_TRUE(d.mini); ASSERT_EQ_INT(d.w, 184); ASSERT_EQ_INT(d.h, 44);
	ASSERT_EQ_INT(d.x, 108); ASSERT_EQ_INT(d.y, 240 - 44 - 7);
	ASSERT_EQ_INT(d.checkbox_frame, 0); ASSERT_EQ_INT(d.mask_frame, 0);
}

TEST(from_top_and_no_shadow_positions)
{
	setup();
	pda_toasts_config_t c = { .toast_from_top = true, .num_description_lines = 1 };
	pda_toasts_init(&c);
	pda_toasts_toast("a"); frames(9);
	pda__toasts_debug_t d = dbg(); ASSERT_EQ_INT(d.h, 74); ASSERT_EQ_INT(d.y, 12 - 8);
	pda__toasts_reset();
	pda_toasts_config_t c2 = { .shadow_color = PDA_COLOR_NONE };
	pda_toasts_init(&c2);
	pda_toasts_toast("a"); frames(9);
	ASSERT_EQ_INT(dbg().y, 240 - 12 - 90 + 8);
}

TEST(scale_two_forces_mini_without_shadow)
{
	PlaydateAPI* pd = setup();
	fake_set_scale(2); (void)pd;
	pda_toasts_init(NULL);
	pda_toasts_toast("a"); frames(9);
	pda__toasts_debug_t d = dbg(); ASSERT_TRUE(d.mini);
	ASSERT_EQ_INT(d.x, 108 - 200 + 100); ASSERT_EQ_INT(d.y, 120 - 44 - 7 + 5);
}

TEST(queue_is_circular_and_bounded)
{
	setup();
	for (int i = 0; i < 20; i++) pda_toasts_toast("a");
	ASSERT_EQ_INT(dbg().queue_len, 16);
	frames(1); ASSERT_EQ_INT(dbg().queue_len, 15);        /* first dequeued */
	pda_toasts_abort();
	ASSERT_EQ_INT(dbg().queue_len, 0);
	ASSERT_TRUE(pda_toasts_is_toasting());                 /* current one finishes */
	frames(1);
	ASSERT_EQ_INT(dbg().phase, 3);
	frames(20);
	ASSERT_FALSE(pda_toasts_is_toasting());
}

TEST(auto_toast_on_grant_only_on_transition)
{
	setup();
	pda_toasts_config_t c = { .toast_on_grant = true };
	pda_toasts_init(&c);
	fake_set_time(5);
	pda_grant("a"); ASSERT_TRUE(pda_toasts_is_toasting());
	ASSERT_EQ_INT(dbg().queue_len, 1);
	pda_grant("a"); ASSERT_EQ_INT(dbg().queue_len, 1);     /* already granted: nothing */
	pda_revoke("a"); ASSERT_EQ_INT(dbg().queue_len, 1);
}

static int fwd_count; static void fwd(pda_event_t e, const char* id, int p, void* ud) { (void)e; (void)id; (void)p; (void)ud; fwd_count++; }
TEST(auto_toast_on_advance_with_fraction_and_chaining)
{
	setup();
	fwd_count = 0;
	pda_set_event_callback(fwd, NULL);
	pda_toasts_config_t c = { .toast_on_advance = true, .toast_on_advance_fraction = 0.25f };
	pda_toasts_init(&c);
	pda_advance_to("p", 3); ASSERT_EQ_INT(dbg().queue_len, 0);     /* section = 5: 0 -> 3 no crossing */
	ASSERT_EQ_INT(fwd_count, 1);                                    /* previous callback still called */
	pda_advance_to("p", 5); ASSERT_EQ_INT(dbg().queue_len, 1);     /* crossed 5 */
	pda_advance_to("p", 9); ASSERT_EQ_INT(dbg().queue_len, 1);
	pda_advance_to("p", 10); ASSERT_EQ_INT(dbg().queue_len, 2);
	fake_set_time(7);
	pda_advance_to("p", 20); ASSERT_EQ_INT(dbg().queue_len, 2);    /* granted: no progress toast (and no grant toast: on_grant off) */
	pda_advance_to("s", 2); ASSERT_EQ_INT(dbg().queue_len, 2);     /* secret: never */
	pda__toasts_reset();
	pda_event_fn fn; void* ud; pda_get_event_callback(&fn, &ud);
	ASSERT_TRUE(fn == fwd);                                         /* unhooked restores the previous callback */
	pda_toasts_config_t c2 = { .toast_on_advance = true };
	pda_toasts_init(&c2);
	pda_advance_to("p", 0); ASSERT_EQ_INT(dbg().queue_len, 0);     /* revoked, progress dropped: no increase */
	pda_advance_to("p", 1); ASSERT_EQ_INT(dbg().queue_len, 1);     /* no fraction: any increase */
	pda_advance_to("p", 1); ASSERT_EQ_INT(dbg().queue_len, 1);     /* no increase */
}

TEST(foreign_game_data_and_assume_granted)
{
	PlaydateAPI* pd = setup();
	fake_fs_put_str("/Shared/Achievements/com.other/Achievements.json",
		"{\"specVersion\":\"1.0.0\",\"gameID\":\"com.other\",\"achievements\":[{\"id\":\"o\",\"name\":\"O\",\"description\":\"DO\",\"icon\":\"oi\"}]}");
	fake_fs_put_str("/Shared/Achievements/com.other/AchievementImages/oi.pdi", "x");
	pda_game_data_t* other = pda_crossgame_get_data("com.other");
	pda_toasts_config_t c = { .game_data = other, .assume_granted = true };
	pda_toasts_init(&c);
	ASSERT_FALSE(pda_toasts_toast("a"));                  /* not in the foreign data */
	ASSERT_TRUE(pda_toasts_toast("o"));
	frames(1);
	const char* snd; fake_sound_last_play(&snd, NULL, NULL); ASSERT_EQ_STR(snd, "achievements/assets/toastSound");
	frames(30);
	pda__toasts_reset();
	pda_crossgame_free_data(other);
	(void)pd;
}

static pda_game_data_t* other_game(void)   /* 1 achievement: o */
{
	fake_fs_put_str("/Shared/Achievements/com.other/Achievements.json",
		"{\"specVersion\":\"1.0.0\",\"gameID\":\"com.other\",\"achievements\":[{\"id\":\"o\",\"name\":\"O\",\"description\":\"DO\"}]}");
	return pda_crossgame_get_data("com.other");
}

TEST(auto_toasts_with_local_game_data_given_explicitly)
{
	setup();
	pda_toasts_config_t c = { .toast_on_grant = true, .game_data = pda_game_data() };
	pda_toasts_init(&c);
	fake_set_time(5);
	pda_grant("a");
	ASSERT_TRUE(pda_toasts_is_toasting());
	ASSERT_EQ_INT(dbg().queue_len, 1);
}

TEST(auto_toasts_skipped_for_foreign_data_until_config_without_it)
{
	setup();
	pda_game_data_t* other = other_game();
	pda_toasts_config_t c = { .toast_on_grant = true, .game_data = other };
	pda_toasts_init(&c);
	fake_set_time(5);
	pda_grant("a");
	ASSERT_FALSE(pda_toasts_is_toasting());               /* local achievement, foreign data: no toast */
	pda_toasts_init(NULL);                                 /* NULL keeps the foreign data */
	ASSERT_TRUE(pda_toasts_toast("o"));
	pda_toasts_abort(); frames(30);
	pda_toasts_config_t local = { .mini_mode = true };
	pda_toasts_init(&local);                               /* no game_data: back to the local game */
	pda_crossgame_free_data(other);
	ASSERT_FALSE(pda_toasts_toast("o"));
	pda_grant("p");
	ASSERT_EQ_INT(dbg().queue_len, 1);                     /* toast_on_grant kept by the merge */
}

TEST(switching_game_data_drops_pending_toasts)
{
	setup();
	pda_game_data_t* other = other_game();
	pda_toasts_config_t c = { .game_data = other };
	pda_toasts_init(&c);
	pda_toasts_toast("o"); pda_toasts_toast("o");
	frames(1);
	ASSERT_EQ_INT(dbg().queue_len, 1);
	pda_toasts_config_t same = { .game_data = other, .invert = true };
	pda_toasts_init(&same);                                /* same data: queue kept */
	ASSERT_TRUE(pda_toasts_is_toasting()); ASSERT_EQ_INT(dbg().queue_len, 1);
	pda_toasts_config_t local = { .invert = true };
	int bitmaps = fake_bitmaps_live();
	pda_toasts_init(&local);
	ASSERT_FALSE(pda_toasts_is_toasting()); ASSERT_EQ_INT(dbg().queue_len, 0);
	ASSERT_EQ_INT(fake_bitmaps_live(), bitmaps - 1);       /* card freed */
	pda_crossgame_free_data(other);                        /* safe right after the switch */
	int draws = fake_gfx_calls("drawBitmap");
	frames(10);
	ASSERT_EQ_INT(fake_gfx_calls("drawBitmap"), draws);
	ASSERT_TRUE(pda_toasts_toast("a"));
	frames(1);
	ASSERT_EQ_INT(dbg().phase, 1);
}

TEST(volume_and_reinit_merge)
{
	setup();
	pda_toasts_config_t c = { .sound_volume = 0.5f, .mini_mode = true };
	pda_toasts_init(&c);
	pda_toasts_config_t c2 = { .toast_from_top = true };
	pda_toasts_init(&c2);                                  /* mini stays, from_top added */
	pda_toasts_set_volume(0.25f);
	pda_toasts_toast("a"); frames(1);
	float vol; fake_sound_last_play(NULL, &vol, NULL); ASSERT_NEAR(vol, 0.25, 1e-6);
	frames(8); pda__toasts_debug_t d = dbg(); ASSERT_TRUE(d.mini); ASSERT_EQ_INT(d.y, 7 - 5);
	pda__toasts_reset();
	pda_toasts_config_t c3 = { .sound_volume = -1.0f };
	pda_toasts_init(&c3);
	int before = fake_sound_play_count();
	pda_toasts_toast("a"); frames(1);
	ASSERT_EQ_INT(fake_sound_play_count(), before);        /* silent */
}

TEST(first_frame_steps_one_refresh_interval)
{
	setup();
	fake_set_ms(123456);                                   /* no previous update: the clock is unknown */
	fake_set_refresh_rate(50.0f);
	pda_toasts_toast("a");
	pda_toasts_update();
	ASSERT_NEAR(dbg().anim, 0.02, 1e-6);
	pda__toasts_reset();
	fake_set_refresh_rate(0.0f);                           /* 0 falls back to 30 */
	pda_toasts_toast("a");
	pda_toasts_update();
	ASSERT_NEAR(dbg().anim, 1.0 / 30.0, 1e-6);
}

TEST(rate_change_mid_toast_keeps_total_duration)
{
	setup();
	fake_set_time(9); pda_grant("a");
	pda_toasts_toast("a");
	double steady = run_to_end(50.0f);
	pda_toasts_toast("a");
	frames_at(50.0f, 1);                                   /* starts at 50 fps (first frame steps 1/50) */
	frames_at(50.0f, 9);
	ASSERT_EQ_INT(dbg().phase, 1);
	double changed = 10 * 20.0 + run_to_end(8.0f);         /* ...and continues at 8 fps */
	ASSERT_TRUE(changed > steady - 260.0 && changed < steady + 260.0);   /* 8 fps frames quantize the pause early-out and the end */
	pda_toasts_toast("a");
	frames_at(8.0f, 1);
	frames_at(8.0f, 10);                                   /* starts slow, then speeds up */
	changed = 11 * 125.0 + run_to_end(50.0f);
	ASSERT_TRUE(changed > steady - 260.0 && changed < steady + 260.0);
}

TEST(long_stall_steps_at_most_a_quarter_second)
{
	setup();
	fake_set_time(9); pda_grant("a");
	pda_toasts_toast("a");
	frames(3);                                             /* 0.1 s: sliding in */
	ASSERT_EQ_INT(dbg().phase, 1);
	float before = dbg().anim;
	fake_advance_ms(10000.0);                              /* system menu, viewer, loading... */
	pda_toasts_update();
	ASSERT_NEAR(dbg().anim - before, 0.25, 1e-3);
	ASSERT_EQ_INT(dbg().phase, 2);
	ASSERT_TRUE(pda_toasts_is_toasting());
	frames(3); before = dbg().anim;                        /* the next frames step normally again */
	frames(1);
	ASSERT_NEAR(dbg().anim - before, 1.0 / 30.0, 1e-3);
	fake_advance_ms(60000.0); pda_toasts_update();         /* a stall in the pause doesn't jump to the end */
	ASSERT_EQ_INT(dbg().phase, 2);
}

TEST(pause_shortcut_uses_the_frame_step)
{
	setup();
	pda_toasts_toast("a");
	frames_at(50.0f, 1);
	while (dbg().phase != 3 && pda_toasts_is_toasting()) frames_at(8.0f, 1);
	ASSERT_EQ_INT(dbg().phase, 3);
	ASSERT_TRUE(dbg().anim - 4.25f < 0.01f);               /* shortcut lands just before the end of the pause, so the slide out starts at its first step */
}

TEST_MAIN({
	RUN(toast_queues_and_runs_through_phases);
	RUN(progress_toast_uses_progress_sound_and_no_animation);
	RUN(granted_toast_animates_checkbox_then_icon);
	RUN(no_unlock_animation_and_mini_layout);
	RUN(from_top_and_no_shadow_positions);
	RUN(scale_two_forces_mini_without_shadow);
	RUN(queue_is_circular_and_bounded);
	RUN(auto_toast_on_grant_only_on_transition);
	RUN(auto_toast_on_advance_with_fraction_and_chaining);
	RUN(foreign_game_data_and_assume_granted);
	RUN(auto_toasts_with_local_game_data_given_explicitly);
	RUN(auto_toasts_skipped_for_foreign_data_until_config_without_it);
	RUN(switching_game_data_drops_pending_toasts);
	RUN(volume_and_reinit_merge);
	RUN(first_frame_steps_one_refresh_interval);
	RUN(rate_change_mid_toast_keeps_total_duration);
	RUN(long_stall_steps_at_most_a_quarter_second);
	RUN(pause_shortcut_uses_the_frame_step);
})
