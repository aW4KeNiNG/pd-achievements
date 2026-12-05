#include "pda_ui.h"
#define TEST_TEARDOWN do { pda_ui_clear_cache(fake_pd_get()); pda__reset_for_tests(); } while (0)
#include "harness.h"

TEST(easing_endpoints_and_midpoints)
{
	ASSERT_NEAR(pda_ui_in_quad(0, 0, 1, 1), 0, 1e-6); ASSERT_NEAR(pda_ui_in_quad(1, 0, 1, 1), 1, 1e-6); ASSERT_NEAR(pda_ui_in_quad(0.5f, 0, 1, 1), 0.25, 1e-6);
	ASSERT_NEAR(pda_ui_in_cubic(0.5f, 0, 1, 1), 0.125, 1e-6);
	ASSERT_NEAR(pda_ui_out_cubic(0.5f, 0, 1, 1), 0.875, 1e-6);
	ASSERT_NEAR(pda_ui_in_quint(0.5f, 0, 1, 1), 0.03125, 1e-6);
	ASSERT_NEAR(pda_ui_out_quint(0.5f, 0, 1, 1), 0.96875, 1e-6);
	ASSERT_NEAR(pda_ui_out_back(0, 0, 1, 1, 1.70158f), 0, 1e-6);
	ASSERT_NEAR(pda_ui_out_back(1, 0, 1, 1, 1.70158f), 1, 1e-6);
	ASSERT_TRUE(pda_ui_out_back(0.7f, 0, 1, 1, 1.70158f) > 1.0f);   /* overshoots */
	ASSERT_NEAR(pda_ui_out_cubic(10, 100, 50, 20), 143.75, 1e-3);   /* b/c/d scaling */
}

static int bits_set(const uint8_t* p) { int n = 0; for (int i = 0; i < 8; i++) for (int b = 0; b < 8; b++) n += (p[i] >> b) & 1; return n; }
TEST(dither_leaves_unpainted_pixels_transparent)
{
	LCDPattern p;   /* bytes 0-7 pixel data (1 = white), bytes 8-15 mask (1 = painted) */
	pda_ui_dither(kColorBlack, 0.0f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 64); ASSERT_EQ_INT(bits_set(p), 0);    /* solid black */
	pda_ui_dither(kColorBlack, 1.0f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 0);                                    /* invisible: nothing painted */
	pda_ui_dither(kColorBlack, 0.5f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 32); ASSERT_EQ_INT(bits_set(p), 0);    /* half the backdrop shows through */
	pda_ui_dither(kColorBlack, 0.25f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 48);
	pda_ui_dither(kColorWhite, 0.25f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 48); ASSERT_EQ_INT(bits_set(p), 48);   /* white paints wherever the mask is set */
	pda_ui_dither(kColorWhite, 0.0f, p);
	ASSERT_EQ_INT(bits_set(p + 8), 64); ASSERT_EQ_INT(bits_set(p), 64);
	ASSERT_EQ_INT(pda_ui_color(PDA_COLOR_BLACK), kColorBlack); ASSERT_EQ_INT(pda_ui_color(PDA_COLOR_WHITE), kColorWhite); ASSERT_EQ_INT(pda_ui_color(PDA_COLOR_NONE), kColorClear);
}

TEST(format_date_and_scale)
{
	PlaydateAPI* pd = fake_pd_create();
	char buf[16];
	ASSERT_EQ_STR(pda_ui_format_date(pd, 86400u * 366u, buf), "2001-01-01");
	ASSERT_EQ_STR(pda_ui_format_date(pd, 0, buf), "2000-01-01");
	ASSERT_EQ_INT(pda_ui_display_scale(pd), 1);
	fake_set_scale(2); ASSERT_EQ_INT(pda_ui_display_scale(pd), 2);
}

TEST(asset_cache_loads_once_and_frees)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:achievements/assets/check_box.pdi", "x");
	fake_fs_put_str("bundle:achievements/assets/mask_anim-table-32-32.pdi", "x");
	fake_fs_put_str("bundle:achievements/assets/toastSound.pda", "x");
	fake_fs_put_str("bundle:achievements/assets/font-Bitmore.pft", "x");
	LCDBitmap* a = pda_ui_bitmap(pd, "achievements/assets/check_box");
	LCDBitmap* b = pda_ui_bitmap(pd, "achievements/assets/check_box");
	ASSERT_NOT_NULL(a); ASSERT_TRUE(a == b);
	ASSERT_NOT_NULL(pda_ui_table(pd, "achievements/assets/mask_anim"));
	ASSERT_NOT_NULL(pda_ui_sample(pd, "achievements/assets/toastSound"));
	ASSERT_NOT_NULL(pda_ui_font(pd, "achievements/assets/font-Bitmore"));
	ASSERT_NOT_NULL(pda_ui_font(pd, "/System/Fonts/Roobert-11-Bold"));
	ASSERT_EQ_INT(pda_ui_cache_count(), 5);
	ASSERT_NULL(pda_ui_bitmap(pd, "achievements/assets/missing"));
	ASSERT_NULL(pda_ui_bitmap(pd, "achievements/assets/missing"));   /* not retried, not counted */
	ASSERT_EQ_INT(pda_ui_cache_count(), 5);
	ASSERT_TRUE(fake_log_contains("achievements/assets/missing"));
	pda_ui_clear_cache(pd);
	ASSERT_EQ_INT(pda_ui_cache_count(), 0);
	ASSERT_EQ_INT(fake_bitmaps_live(), 0); ASSERT_EQ_INT(fake_players_live(), 0);
}

TEST(fonts_load_from_system_and_assets)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:achievements/assets/Nontendo-Light.pft", "x");
	fake_fs_put_str("bundle:achievements/assets/Nontendo-Bold.pft", "x");
	fake_fs_put_str("bundle:achievements/assets/font-Bitmore.pft", "x");
	pda_ui_fonts_t f;
	ASSERT_TRUE(pda_ui_load_fonts(pd, "achievements/assets", &f));
	ASSERT_NOT_NULL(f.title); ASSERT_NOT_NULL(f.name_locked); ASSERT_NOT_NULL(f.name_granted);
	ASSERT_NOT_NULL(f.desc_locked); ASSERT_NOT_NULL(f.desc_granted); ASSERT_NOT_NULL(f.status);
	pda_ui_clear_cache(pd);
	ASSERT_FALSE(pda_ui_load_fonts(pd, "wrong/path", &f));
}

TEST(text_height_is_clamped)
{
	PlaydateAPI* pd = fake_pd_create();
	/* fake: 6 px per char, 12 px lines + leading */
	ASSERT_EQ_INT(pda_ui_text_height(pd, NULL, "abcdefghij", 30, 100, 3), 30);
	ASSERT_EQ_INT(pda_ui_text_height(pd, NULL, "abcdefghij", 30, 20, 3), 20);
	ASSERT_EQ_INT(pda_ui_text_height(pd, NULL, "", 30, 100, 0), 0);
	ASSERT_EQ_INT(pda_ui_text_width(pd, NULL, "abc", 1), 20);
	pda_ui_draw_text(pd, NULL, "hi", 0, 0, 50, 20, kAlignTextLeft, 0, 0);
	ASSERT_EQ_INT(fake_gfx_calls("drawTextInRect"), 1);
}

TEST(icon_resolution_local_foreign_and_defaults)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:test.pdi", "x");
	fake_fs_put_str("bundle:achievements/assets/default_icon.pdi", "x");
	fake_fs_put_str("bundle:achievements/assets/default_icon_locked.pdi", "x");
	fake_fs_put_str("/Shared/Achievements/com.other/AchievementImages/ox.pdi", "x");
	pda_achievement_t a = { .def = { .id = "a", .name = "A", .description = "D", .icon = "test" } };
	pda_game_data_t local = { .game_id = "com.me", .achievements = &a, .count = 1 };
	pda_achievement_t fa = { .def = { .id = "f", .icon = "ox" } };
	pda_game_data_t foreign = { .game_id = "com.other", .achievements = &fa, .count = 1 };
	pda_config_t c = { .game_id = "com.me", .name = "G", .author = "A", .description = "D", .version = "1", .achievements = &a.def, .achievement_count = 1, .quiet = true };
	pda_init(pd, &c);
	LCDBitmap* i1 = pda_ui_icon(pd, "achievements/assets", &local, &a, false);
	ASSERT_NOT_NULL(i1); ASSERT_EQ_STR(fake_bitmap_path(i1), "test");
	LCDBitmap* i2 = pda_ui_icon(pd, "achievements/assets", &local, &a, true);      /* no icon_locked: default */
	ASSERT_NOT_NULL(i2); ASSERT_EQ_STR(fake_bitmap_path(i2), "achievements/assets/default_icon_locked");
	LCDBitmap* i3 = pda_ui_icon(pd, "achievements/assets", &foreign, &fa, false);
	ASSERT_NOT_NULL(i3); ASSERT_EQ_STR(fake_bitmap_path(i3), "/Shared/Achievements/com.other/AchievementImages/ox");
}

TEST(play_respects_volume)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:achievements/assets/toastSound.pda", "x");
	SamplePlayer* p = pda_ui_sample(pd, "achievements/assets/toastSound");
	pda_ui_play(pd, p, 0.0f, 1.0f); ASSERT_EQ_INT(fake_sound_play_count(), 0);
	pda_ui_play(pd, p, 0.7f, 1.2f); ASSERT_EQ_INT(fake_sound_play_count(), 1);
	float vol, rate; fake_sound_last_play(NULL, &vol, &rate); ASSERT_NEAR(vol, 0.7, 1e-6); ASSERT_NEAR(rate, 1.2, 1e-6);
	pda_ui_play(pd, NULL, 1.0f, 1.0f);   /* tolerated */
}

static void put_ui_assets(void)
{
	const char* files[] = { "check_box", "check_box_checked", "default_icon", "default_icon_locked", "check_box_anim-table-15-15", "mask_anim-table-32-32" };
	for (int i = 0; i < 6; i++) { char p[128]; snprintf(p, sizeof p, "bundle:achievements/assets/%s.pdi", files[i]); fake_fs_put_str(p, "x"); }
	fake_fs_put_str("bundle:achievements/assets/Nontendo-Light.pft", "x");
	fake_fs_put_str("bundle:achievements/assets/Nontendo-Bold.pft", "x");
	fake_fs_put_str("bundle:achievements/assets/font-Bitmore.pft", "x");
}

TEST(card_draws_all_parts_without_leaking)
{
	PlaydateAPI* pd = fake_pd_create();
	put_ui_assets();
	pda_ui_fonts_t f; ASSERT_TRUE(pda_ui_load_fonts(pd, "achievements/assets", &f));
	pda_achievement_t a = { .def = { .id = "a", .name = "Name", .description = "Desc", .progress_max = 10 }, .progress = 4 };
	pda_game_data_t g = { .game_id = "com.me", .achievements = &a, .count = 1 };
	pda_card_t c = { .ach = &a, .game = &g, .fonts = &f, .asset_path = "achievements/assets", .width = 300, .height = 90,
		.granted = false, .progress = 4, .shadow = PDA_COLOR_BLACK, .shadow_size = 8 };
	pda_ui_draw_card(pd, &c);                                     /* first call may cache assets */
	int live = fake_alloc_live();
	pda_ui_draw_card(pd, &c);
	ASSERT_EQ_INT(fake_alloc_live(), live);                       /* temporary strings freed */
	ASSERT_TRUE(fake_gfx_calls("fillRoundRect") >= 3);            /* shadow, card, progress fill */
	ASSERT_TRUE(fake_gfx_calls("drawRoundRect") >= 2);            /* outline, progress outline */
	ASSERT_TRUE(fake_gfx_calls("drawTextInRect") >= 3);           /* name, description, status, progress text */
	ASSERT_TRUE(fake_gfx_calls("drawBitmap") >= 2);               /* icon, checkbox */
	c.granted = true; c.show_date = true; a.granted_at = 86400u * 366u; a.def.is_secret = true;
	pda_ui_draw_card(pd, &c);
	c.mini = true; c.show_unlocked_text = true; c.width = 184; c.height = 44;
	pda_ui_draw_card(pd, &c);
	c.update_minimally = true; c.checkbox_frame = 3; c.mask_frame = 2;
	int before = fake_gfx_calls("drawTextInRect");
	pda_ui_draw_card(pd, &c);
	ASSERT_EQ_INT(fake_gfx_calls("drawTextInRect"), before);       /* minimal update draws no text */
	ASSERT_TRUE(fake_gfx_calls("setStencilImage") >= 1);          /* masked icon animation */
	ASSERT_EQ_INT(fake_alloc_live(), live);
}

TEST(viewer_card_progress_bar_leaves_room_for_status_on_the_right)
{
	PlaydateAPI* pd = fake_pd_create();
	put_ui_assets();
	pda_ui_fonts_t f; ASSERT_TRUE(pda_ui_load_fonts(pd, "achievements/assets", &f));
	pda_achievement_t a = { .def = { .id = "a", .name = "Name", .description = "Desc", .progress_max = 10 }, .progress = 4 };
	pda_game_data_t g = { .game_id = "com.me", .achievements = &a, .count = 1 };
	pda_card_t c = { .ach = &a, .game = &g, .fonts = &f, .asset_path = "achievements/assets", .width = 300, .height = 90,
		.granted = false, .progress = 4, .show_date = true };
	pda_ui_draw_card(pd, &c);
	int bar_x, bar_w; fake_gfx_last_rrect(&bar_x, &bar_w);
	int status_w = pd->graphics->getTextWidth(f.status, "Locked", 6, kASCIIEncoding, 1);
	int text_w = pd->graphics->getTextWidth(f.status, "4/10", 4, kASCIIEncoding, 1);
	ASSERT_EQ_INT(bar_x, 8 + 15 + 10);                            /* margin + checkbox + status spacing, as in viewer.lua */
	ASSERT_EQ_INT(bar_x + bar_w, 300 - 8 - status_w - 10 - text_w - 4);   /* ends LAYOUT_SPACING before the "4/10" text */
}

TEST_MAIN({
	RUN(easing_endpoints_and_midpoints);
	RUN(dither_leaves_unpainted_pixels_transparent);
	RUN(format_date_and_scale);
	RUN(asset_cache_loads_once_and_frees);
	RUN(fonts_load_from_system_and_assets);
	RUN(text_height_is_clamped);
	RUN(icon_resolution_local_foreign_and_defaults);
	RUN(play_respects_volume);
	RUN(card_draws_all_parts_without_leaking);
	RUN(viewer_card_progress_bar_leaves_room_for_status_on_the_right);
})
