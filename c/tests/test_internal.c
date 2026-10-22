#include "pda_internal.h"
#include "harness.h"

TEST(strdup_and_format_use_pd_allocator)
{
	PlaydateAPI* pd = fake_pd_create();
	char* a = pda__strdup(pd, "abc"); ASSERT_EQ_STR(a, "abc");
	ASSERT_NULL(pda__strdup(pd, NULL));
	char* b = pda__format(pd, "%s-%d", a, 4); ASSERT_EQ_STR(b, "abc-4");
	ASSERT_EQ_INT(fake_alloc_live(), 2);
	pda__free(pd, a); pda__free(pd, b); pda__free(pd, NULL);
	ASSERT_EQ_INT(fake_alloc_live(), 0);
}

TEST(paths_follow_lua_layout)
{
	PlaydateAPI* pd = fake_pd_create();
	char* r = pda__path_game_root(pd, "com.x.g"); ASSERT_EQ_STR(r, "/Shared/Achievements/com.x.g/");
	char* d = pda__path_data_file(pd, "com.x.g"); ASSERT_EQ_STR(d, "/Shared/Achievements/com.x.g/Achievements.json");
	char* i = pda__path_images_dir(pd, "com.x.g"); ASSERT_EQ_STR(i, "/Shared/Achievements/com.x.g/AchievementImages/");
	char* v = pda__path_images_version(pd, "com.x.g"); ASSERT_EQ_STR(v, "/Shared/Achievements/com.x.g/AchievementImages/_last_seen_version.txt");
	pda__free(pd, r); pda__free(pd, d); pda__free(pd, i); pda__free(pd, v);
}

TEST(force_extension_and_dirname)
{
	PlaydateAPI* pd = fake_pd_create();
	char* a = pda__force_extension(pd, "images/icon", ".pdi"); ASSERT_EQ_STR(a, "images/icon.pdi");
	char* b = pda__force_extension(pd, "images/icon.png", ".pdi"); ASSERT_EQ_STR(b, "images/icon.pdi");
	char* c = pda__force_extension(pd, "img.v2/icon", ".pdi"); ASSERT_EQ_STR(c, "img.v2/icon.pdi");
	char* d = pda__dirname(pd, "a/b/c.pdi"); ASSERT_EQ_STR(d, "a/b/");
	char* e = pda__dirname(pd, "c.pdi"); ASSERT_EQ_STR(e, "");
	char* f = pda__dirname(pd, "/Shared/x/y"); ASSERT_EQ_STR(f, "/Shared/x/");
	pda__free(pd, a); pda__free(pd, b); pda__free(pd, c); pda__free(pd, d); pda__free(pd, e); pda__free(pd, f);
}

TEST(mkdir_p_creates_every_level)
{
	PlaydateAPI* pd = fake_pd_create();
	ASSERT_TRUE(pda__mkdir_p(pd, "/Shared/Achievements/g/AchievementImages/sub/"));
	ASSERT_TRUE(fake_fs_is_dir("/Shared/Achievements"));
	ASSERT_TRUE(fake_fs_is_dir("/Shared/Achievements/g"));
	ASSERT_TRUE(fake_fs_is_dir("/Shared/Achievements/g/AchievementImages/sub"));
	ASSERT_TRUE(pda__mkdir_p(pd, "/Shared/Achievements/g/AchievementImages/sub/"));   /* idempotent */
	ASSERT_TRUE(pda__mkdir_p(pd, "local/dir"));
	ASSERT_TRUE(fake_fs_is_dir("data:local/dir"));
	ASSERT_TRUE(pda__mkdir_p(pd, ""));
	ASSERT_TRUE(pda__dir_exists(pd, "/Shared/Achievements/g"));
	ASSERT_FALSE(pda__dir_exists(pd, "/Shared/Achievements/nope"));
}

TEST(read_write_and_exists)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo", "name=X\n");
	size_t n; char* s = pda__read_file(pd, "pdxinfo", kFileRead, &n);
	ASSERT_EQ_STR(s, "name=X\n"); ASSERT_EQ_INT(n, 7); pda__free(pd, s);
	ASSERT_NULL(pda__read_file(pd, "missing", kFileRead, &n)); ASSERT_EQ_INT(n, 0);
	ASSERT_TRUE(pda__file_exists(pd, "pdxinfo"));
	ASSERT_FALSE(pda__file_exists(pd, "missing"));
	ASSERT_TRUE(pda__mkdir_p(pd, "/Shared/Achievements/g/"));
	ASSERT_TRUE(pda__write_file(pd, "/Shared/Achievements/g/v.txt", "12", 2));
	ASSERT_EQ_STR(fake_fs_get("/Shared/Achievements/g/v.txt", NULL), "12");
	ASSERT_FALSE(pda__write_file(pd, "/Shared/Achievements/nodir/v.txt", "12", 2));
	ASSERT_FALSE(pda__file_exists(pd, "/Shared/Achievements/g"));   /* a dir is not a file */
}

TEST(copy_file_creates_parents_and_copies_bytes)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put("bundle:img/a.pdi", "\x00\x01\x02\xff", 4);
	ASSERT_TRUE(pda__copy_file(pd, "img/a.pdi", "/Shared/Achievements/g/AchievementImages/img/a.pdi"));
	size_t n; const char* got = fake_fs_get("/Shared/Achievements/g/AchievementImages/img/a.pdi", &n);
	ASSERT_EQ_INT(n, 4); ASSERT_TRUE(memcmp(got, "\x00\x01\x02\xff", 4) == 0);
	fake_fs_put("bundle:empty.pdi", "", 0);
	ASSERT_TRUE(pda__copy_file(pd, "empty.pdi", "/Shared/Achievements/g/empty.pdi"));
	ASSERT_TRUE(fake_fs_exists("/Shared/Achievements/g/empty.pdi"));
	ASSERT_FALSE(pda__copy_file(pd, "img/none.pdi", "/Shared/Achievements/g/none.pdi"));
	ASSERT_TRUE(fake_log_contains("img/none.pdi"));
}

TEST(log_respects_quiet)
{
	PlaydateAPI* pd = fake_pd_create();
	pda__log(pd, true, "silent %d", 1);
	ASSERT_FALSE(fake_log_contains("silent"));
	pda__log(pd, false, "loud %d", 2);
	ASSERT_TRUE(fake_log_contains("loud 2"));
}

TEST(pdxinfo_reads_known_keys_and_ignores_others)
{
	PlaydateAPI* pd = fake_pd_create();
	fake_fs_put_str("bundle:pdxinfo",
		"name=Achievement Test\r\nauthor=You, Inc\ndescription=Testing grounds for adding achievements.\n"
		"bundleID=user.12345.com.example.achievementtest\nversion=0.2\nbuildNumber=4\nimagePath=launcher\n\n");
	pda__pdxinfo_t info;
	ASSERT_TRUE(pda__read_pdxinfo(pd, &info));
	ASSERT_EQ_STR(info.name, "Achievement Test");
	ASSERT_EQ_STR(info.author, "You, Inc");
	ASSERT_EQ_STR(info.description, "Testing grounds for adding achievements.");
	ASSERT_EQ_STR(info.bundle_id, "user.12345.com.example.achievementtest");
	ASSERT_EQ_STR(info.version, "0.2");
	ASSERT_EQ_INT(info.build_number, 4);
	pda__free_pdxinfo(pd, &info);
	ASSERT_NULL(info.name);
}

TEST(pdxinfo_missing_file_and_missing_keys)
{
	PlaydateAPI* pd = fake_pd_create();
	pda__pdxinfo_t info;
	ASSERT_FALSE(pda__read_pdxinfo(pd, &info));
	ASSERT_NULL(info.name); ASSERT_EQ_INT(info.build_number, 0);
	fake_fs_put_str("bundle:pdxinfo", "name=Only\n");
	ASSERT_TRUE(pda__read_pdxinfo(pd, &info));
	ASSERT_EQ_STR(info.name, "Only"); ASSERT_NULL(info.author); ASSERT_NULL(info.bundle_id); ASSERT_EQ_INT(info.build_number, 0);
	pda__free_pdxinfo(pd, &info);
}

TEST(pdxinfo_truncates_long_lines)
{
	PlaydateAPI* pd = fake_pd_create();
	char line[600]; memset(line, 'x', sizeof line); memcpy(line, "description=", 12); line[598] = '\n'; line[599] = 0;
	fake_fs_put_str("bundle:pdxinfo", line);
	pda__pdxinfo_t info;
	ASSERT_TRUE(pda__read_pdxinfo(pd, &info));
	ASSERT_EQ_INT((int)strlen(info.description), PDA_PDXINFO_LINE_MAX - 1 - 12);
	pda__free_pdxinfo(pd, &info);
}

TEST(strip_user_prefix)
{
	char a[64] = "user.12345.com.example.game"; pda__strip_user_prefix(a); ASSERT_EQ_STR(a, "com.example.game");
	char b[64] = "com.example.game"; pda__strip_user_prefix(b); ASSERT_EQ_STR(b, "com.example.game");
	char c[64] = "user.x.com.example"; pda__strip_user_prefix(c); ASSERT_EQ_STR(c, "user.x.com.example");
	char d[64] = "user.7."; pda__strip_user_prefix(d); ASSERT_EQ_STR(d, "");
}

TEST_MAIN({
	RUN(strdup_and_format_use_pd_allocator);
	RUN(paths_follow_lua_layout);
	RUN(force_extension_and_dirname);
	RUN(mkdir_p_creates_every_level);
	RUN(read_write_and_exists);
	RUN(copy_file_creates_parents_and_copies_bytes);
	RUN(log_respects_quiet);
	RUN(pdxinfo_reads_known_keys_and_ignores_others);
	RUN(pdxinfo_missing_file_and_missing_keys);
	RUN(pdxinfo_truncates_long_lines);
	RUN(strip_user_prefix);
})
