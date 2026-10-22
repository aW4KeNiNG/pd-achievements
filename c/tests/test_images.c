#include "pda_internal.h"
#define TEST_TEARDOWN pda__reset_for_tests()
#include "harness.h"

#define ROOT "/Shared/Achievements/com.x/"
#define IMG  ROOT "AchievementImages/"
#define VER  IMG "_last_seen_version.txt"

static const pda_achievement_def_t DEFS[] = {
	{ .id = "a", .name = "A", .description = "D", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "b", .name = "B", .description = "D", .icon = "test", .icon_locked = "test_locked" },
	{ .id = "c", .name = "C", .description = "D", .icon = "images/sub/icon.png" },
	{ .id = "d", .name = "D", .description = "D" },
};
static pda_config_t cfg(void)
{
	pda_config_t c = { .game_id = "com.x", .name = "G", .author = "A", .description = "D", .version = "1",
		.achievements = DEFS, .achievement_count = PDA_COUNT(DEFS), .quiet = true };
	return c;
}
static void put_images(void)
{
	fake_fs_put_str("bundle:test.pdi", "T1");
	fake_fs_put_str("bundle:test_locked.pdi", "L1");
	fake_fs_put_str("bundle:images/sub/icon.pdi", "S1");
	fake_fs_put_str("bundle:launcher/icon.pdi", "I1");
	fake_fs_put_str("bundle:card.pdi", "C1");
}

TEST(images_copied_once_with_subpaths_and_version_written)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "buildNumber=4\n");
	put_images();
	pda_config_t c = cfg(); c.icon_path = "launcher/icon"; c.card_path = "card.png";
	int before = fake_fs_count();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(fake_fs_get(IMG "test.pdi", NULL), "T1");
	ASSERT_EQ_STR(fake_fs_get(IMG "test_locked.pdi", NULL), "L1");
	ASSERT_EQ_STR(fake_fs_get(IMG "images/sub/icon.pdi", NULL), "S1");
	ASSERT_EQ_STR(fake_fs_get(ROOT "launcher/icon.pdi", NULL), "I1");
	ASSERT_EQ_STR(fake_fs_get(ROOT "card.pdi", NULL), "C1");
	ASSERT_EQ_STR(fake_fs_get(VER, NULL), "4");
	/* dirs: Achievements, com.x, AchievementImages, images, images/sub, launcher = 6; files: 5 images + version + export = 7 */
	ASSERT_EQ_INT(fake_fs_count() - before, 13);
}

TEST(images_skipped_when_version_is_current_or_newer)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "buildNumber=4\n");
	fake_fs_put_str(VER, "4");
	pda_config_t c = cfg(); c.quiet = false;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);   /* bundle has no images: would log if it tried */
	ASSERT_FALSE(fake_fs_exists(IMG "test.pdi"));
	ASSERT_FALSE(fake_log_contains("cannot read"));
	pda__reset_for_tests();
	fake_fs_put_str(VER, "9");
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(fake_fs_get(VER, NULL), "9");
}

TEST(images_recopied_when_build_is_newer)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "buildNumber=5\n");
	fake_fs_put_str(VER, "4");
	fake_fs_put_str(IMG "test.pdi", "OLD");
	put_images();
	pda_config_t c = cfg();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(fake_fs_get(IMG "test.pdi", NULL), "T1");
	ASSERT_EQ_STR(fake_fs_get(VER, NULL), "5");
}

TEST(missing_source_is_logged_and_others_still_copied)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "buildNumber=2\n");
	fake_fs_put_str("bundle:test.pdi", "T1");
	pda_config_t c = cfg(); c.quiet = false;
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(fake_fs_get(IMG "test.pdi", NULL), "T1");
	ASSERT_FALSE(fake_fs_exists(IMG "test_locked.pdi"));
	ASSERT_TRUE(fake_log_contains("test_locked.pdi"));
	ASSERT_EQ_STR(fake_fs_get(VER, NULL), "2");
}

TEST(no_pdxinfo_means_build_zero)
{
	PlaydateAPI* pd = fake_pd_create();
	put_images();
	pda_config_t c = cfg();
	ASSERT_EQ_INT(pda_init(pd, &c), PDA_OK);
	ASSERT_EQ_STR(fake_fs_get(VER, NULL), "0");
	ASSERT_EQ_STR(fake_fs_get(IMG "test.pdi", NULL), "T1");
}

TEST_MAIN({
	RUN(images_copied_once_with_subpaths_and_version_written);
	RUN(images_skipped_when_version_is_current_or_newer);
	RUN(images_recopied_when_build_is_newer);
	RUN(missing_source_is_logged_and_others_still_copied);
	RUN(no_pdxinfo_means_build_zero);
})
