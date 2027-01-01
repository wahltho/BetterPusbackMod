#define main reference_trace_main
#include "support_dataref_differential.c"
#undef main
#include "support/base64.h"
#include "support/clock.h"
#include "support/config.h"
#include "support/fs.h"
#include "support/geom.h"
#include "support/icao_locale.h"
#include "support/math_support.h"
#include "support/parser.h"
#include "support/riff.h"
#include "support/rng.h"
#include "support/string_support.h"
#if IBM
#include <direct.h>
#define rmdir _rmdir
#endif

static void
check_datarefs(void)
{
	dr_t dr;
	int values[] = {7, 8, 9}, out = 42;
	dr_cfg_t cfg = {.count = 3, .writable = B_TRUE};
	dr_create_vi_cfg(&dr, values, cfg, "test/array");
	mock_t *m = dr.dr;
	assert(m->rai(m->read, NULL, 0, 0) == 3);
	assert(m->rai(m->read, &out, -1, 1) == 0);
	assert(m->rai(m->read, &out, 0, -1) == 0);
	assert(m->rai(m->read, &out, INT_MAX, 1) == 0);
	assert(m->rai(m->read, &out, 1, INT_MAX) == 0);
	assert(out == 42);
	m->wai(m->write, &out, -1, 1);
	m->wai(m->write, &out, 0, -1);
	m->wai(m->write, NULL, 0, 1);
	assert(values[0] == 7);
	assert(dr_getvi(&dr, &out, UINT_MAX, 1) == 0);
	assert(dr_getvi(&dr, &out, INT_MAX, 1) == 0);
	assert(dr_getvi(&dr, NULL, 0, 1) == 0);
	dr_setvi(&dr, &out, 0, 0);
	assert(values[0] == 7);
	dr_delete(&dr);

	new_ref("test/float", xplmType_FloatArray, 1)->af[0] = NAN;
	assert(dr_find(&dr, "test/float"));
	assert(dr_getvi(&dr, &out, 0, 1) == 1 && out == 0);
	mock_t *bytes = new_ref("test/bytes", xplmType_Data, 0);
	assert(dr_find(&dr, "test/bytes"));
	char str[2] = {'x', 'y'};
	assert(dr_gets(&dr, str, 1) == 1 && str[0] == 0 && str[1] == 'y');
	char full[19] = {0};
	int len = dr_gets(&dr, NULL, 0);
	assert(len == 18 && dr_gets(&dr, full, len) == len);
	assert(!memcmp(full, bytes->bytes, 17) && full[17] == 0);
	bytes->bytes[4] = 0;
	len = dr_gets(&dr, NULL, 0);
	assert(len == 5 && dr_gets(&dr, full, len) == len);
	assert(!strcmp(full, "ABCD"));
	assert(!dr_find(&dr, "%0*d", (int)sizeof (dr.name), 1));
	assert(dr.dr == NULL && dr.name[0] == 0);
}

static void
check_strings(void)
{
	size_t n;
	char **parts = strsplit("unchanged", "", B_TRUE, &n);
	assert(n == 1 && !strcmp(parts[0], "unchanged"));
	free_strlist(parts, n);
	char c = 'a';
	lacf_strlcpy(&c, "b", 0);
	assert(c == 'a');
	char text[] = "\xff" "ab";
	strtoupper(text);
	assert(!strcmp(text + 1, "AB"));
	assert(!strcmp(icao2lang(""), "XX"));
	assert(icao2cc(NULL) == NULL);
	uint8_t raw[256], encoded[BASE64_ENC_SIZE(sizeof (raw))], out[257];
	for (int i = 0; i < 256; i++)
		raw[i] = i;
	for (int mod = 0; mod <= 1; mod++) {
		for (size_t len = 0; len <= sizeof (raw); len++) {
			n = lacf_base64_encode2(raw, len, encoded, mod);
			assert(n == BASE64_ENC_SIZE(len));
			out[len] = 0xa5;
			assert(lacf_base64_decode2(encoded, n, out, mod) ==
			    (ssize_t)len);
			assert(!memcmp(raw, out, len) && out[len] == 0xa5);
		}
	}
	assert(lacf_base64_decode((const uint8_t *)"A\0==", 4, out) == -1);
	assert(lacf_base64_decode((const uint8_t *)"AA=A", 4, out) == -1);
	assert(lacf_base64_decode((const uint8_t *)"AA==AAAA", 8, out) == -1);
}

static void
check_input(const char *file)
{
	const char bad[] = "key=value\0hidden\n";
	FILE *fp = fopen(file, "wb+");
	assert(fp && fwrite(bad, 1, sizeof (bad)-1, fp) == sizeof (bad)-1);
	rewind(fp);
	char *line = NULL;
	size_t cap = 0;
	assert(bp_support_getline(&line, &cap, fp) == sizeof (bad)-1);
	assert(!memcmp(line, bad, sizeof (bad)));
	free(line);
	rewind(fp);
	int errline = 0;
	assert(conf_read(fp, &errline) == NULL && errline == 1);
	fclose(fp);
	conf_t *cfg = conf_create_empty();
	conf_set_str(cfg, "alias", "retained");
	const char *v;
	assert(conf_get_str(cfg, "alias", &v));
	conf_set_str(cfg, "alias", v);
	assert(conf_get_str(cfg, "alias", &v) && !strcmp(v, "retained"));
	conf_free(cfg);
	fp = fopen(file, "wb+");
	assert(fp && fputs("key %= value%00hidden\n", fp) >= 0);
	rewind(fp);
	assert(conf_read(fp, &errline) == NULL && errline == 1);
	fclose(fp);
	fp = fopen(file, "wb+");
	assert(fp && fputs("\"abc\\000xyz\"", fp) >= 0);
	rewind(fp);
	assert(parser_get_next_quoted_str(fp) == NULL);
	fclose(fp);
}

static void
check_files(const char *dir)
{
	assert(!create_directory_recursive(""));
	char *nested = mkpathname(dir, "nested", NULL);
	assert(create_directory_recursive(nested));
	char *file = mkpathname(nested, "entry", NULL);
	check_input(file);
	assert(!create_directory(file));
	char *invalid = mkpathname(file, "child", NULL);
	assert(!create_directory_recursive(invalid));
	free(invalid);
	bool_t isdir = B_TRUE;
	assert(remove_file(file, B_FALSE));
	assert(!file_exists(file, &isdir) && !isdir);
	free(file);
#if IBM
	char path[] = "//server//share/dir";
	fix_pathsep(path);
	assert(!strcmp(path, "\\\\server\\share\\dir"));
	assert(!file_exists("\xff", &isdir) && errno == EINVAL);
	assert(opendir("") == NULL);
	struct stat st;
	assert(stat(nested, &st) == 0 && st.st_size == 0);
	char *link = mkpathname(nested, "wed-link", NULL);
	char *target = mkpathname(nested, "earth.wed.xml", NULL);
	WCHAR wlink[MAX_PATH], wtarget[MAX_PATH];
	assert(MultiByteToWideChar(CP_UTF8, 0, link, -1, wlink, MAX_PATH));
	assert(MultiByteToWideChar(CP_UTF8, 0, target, -1, wtarget, MAX_PATH));
	FILE *fp = fopen(target, "wb");
	assert(fp != NULL && fclose(fp) == 0);
	if (!CreateSymbolicLinkW(wlink, wtarget, 2)) {
		/* Pre-Developer Mode systems do not understand flag 2. */
		assert(CreateSymbolicLinkW(wlink, wtarget, 0));
	}
	fp = fopen(target, "wb");
	assert(fp != NULL && fputs("new WED", fp) >= 0 && fclose(fp) == 0);
	HANDLE handle = CreateFileW(wtarget, FILE_WRITE_ATTRIBUTES, 0, NULL,
	    OPEN_EXISTING, 0, NULL);
	assert(handle != INVALID_HANDLE_VALUE);
	ULARGE_INTEGER stamp;
	stamp.QuadPart = (11644473600ull + 1600000000ull) * 10000000ull;
	FILETIME modified = {stamp.LowPart, stamp.HighPart};
	assert(SetFileTime(handle, NULL, NULL, &modified));
	assert(CloseHandle(handle));
	struct stat actual;
	assert(stat(target, &actual) == 0 && stat(link, &st) == 0);
	assert(actual.st_mtime == 1600000000);
	assert(st.st_size == 7 && st.st_mtime == actual.st_mtime);
	assert(remove_file(link, B_FALSE) && remove_file(target, B_FALSE));
	free(link);
	free(target);
	WCHAR name[100];
	char utf8[300];
	for (int i = 0; i < 99; ++i)
		name[i] = 0x4e00;
	name[99] = 0;
	assert(WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8,
	    sizeof (utf8), NULL, NULL) == 298);
	file = mkpathname(nested, utf8, NULL);
	assert(create_directory(file));
	DIR *listing = opendir(nested);
	assert(listing != NULL);
	/* Inject a malformed first entry, then continue with real results. */
	listing->find_data.cFileName[0] = 0xd800;
	listing->find_data.cFileName[1] = 0;
	bool found = false;
	struct dirent *entry;
	while ((entry = readdir(listing)) != NULL)
		found |= !strcmp(entry->d_name, utf8);
	closedir(listing);
	assert(found);
	WCHAR wide[MAX_PATH];
	assert(MultiByteToWideChar(CP_UTF8, 0, file, -1, wide, MAX_PATH));
	assert(RemoveDirectoryW(wide));
	free(file);
#endif
	assert(rmdir(nested) == 0);
	free(nested);
}

static void
check_containers(void)
{
	list_t list;
	list_node_t node;
	list_link_init(&node);
	list_create(&list, sizeof (node), 0);
	list_insert_tail(&list, &node);
	list_move_tail(&list, &list);
	assert(list_count(&list) == 1 && list_get_i(&list, 0) == &node);
	list_remove(&list, &node);
	list_destroy(&list);
	crc64_init();
	uint64_t crc = crc64("abcdef", 6);
	assert(crc64_append(crc64("abc", 3), "def", 3) == crc);
	crc64_srand(42);
	uint64_t first = crc64_rand();
	crc64_srand(42);
	assert(crc64_rand() == first);
}

static void
check_math_and_riff(void)
{
	double roots[2];
	assert(quadratic_solve(INFINITY, 2, 1, roots) == 0);
	assert(isnan(fx_lin(1, 2, 3, 2, 4)));
	assert(isnan(dir2hdg(ZERO_VECT2)));
	assert(isnan(dir2hdg(VECT2(1, INFINITY))));
	assert(microclock() > 0);
	uint8_t bytes[] = {0, 'R','I','F','F', 4,0,0,0, 'W','A','V','E'};
	riff_chunk_t *riff = riff_parse(FOURCC("WAVE"), bytes + 1, 12);
	assert(riff != NULL);
	assert(riff_find_chunk(riff, FOURCC("data"), 0) == NULL);
	riff_free_chunk(riff);
	riff_free_chunk(NULL);
	assert(riff_parse(FOURCC("WAVE"), NULL, 12) == NULL);
}

int
main(int argc, char **argv)
{
	assert(argc == 2);
	log_init(discard_log, "bounds");
	check_datarefs();
	check_strings();
	check_containers();
	check_files(argv[1]);
	check_math_and_riff();
	log_fini();
	puts("Support boundary tests passed");
	return 0;
}
