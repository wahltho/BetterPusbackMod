#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "acf_outline.h"
#include "support/aircraft_file.h"

#define HEADER "I\n1200 Version\nACF\nPROPERTIES_BEGIN\n"
#define END "PROPERTIES_END\n"
#define DAMP "P acf/_wing_damp_rat "

static int warnings;

static void
capture_log(const char *msg)
{
    if (strstr(msg, "ignoring duplicate") != NULL)
        warnings++;
}

static void
write_fixture(const char *path, const char *data, size_t size)
{
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL);
    assert(fwrite(data, 1, size, fp) == size);
    assert(fclose(fp) == 0);
}

static void
reject(const char *path, const char *data, size_t size)
{
    write_fixture(path, data, size);
    assert(acf_file_read(path) == NULL);
    assert(acf_file_read_for_outline(path) == NULL);
}

static void
test_parser(const char *path)
{
    static const char *invalid[] = {
        "", "I\n1200 Version\n\n", "I\n12bad Version\nACF\n",
        "I\n9999999999999999999999 Version\nACF\n",
        "I\n1200 Version\nACF\n" END, HEADER "P x 1\n",
        HEADER "PROPERTIES_ENDx\n", HEADER "PROPERTIES_BEGIN\n" END,
        HEADER "P  1\n" END, HEADER "P x\n" END,
        HEADER "P acf/_cgZ 1\nP acf/_cgZ 1\n" END,
        HEADER "P acf/_cgZ 1\nP acf/_cgZ 2\n" END,
        HEADER DAMP "1\n" DAMP "2\nP x 1\nP x 2\n" END,
        HEADER "P acf/_wing_damp_rat2 1\nP acf/_wing_damp_rat2 2\n" END
    };
    static const char binary[] = HEADER "P x 1\0hidden\n" END;
    static const char valid[] = "A\r\n1100 Version\r\nACF\r\n\r\n"
        "PROPERTIES_BEGIN\r\nP name text with spaces\r\nPROPERTIES_END";
    static const char repeated[] = HEADER DAMP "4.000000012\n" DAMP "0.800000012\n" END;
    for (size_t i = 0; i < sizeof (invalid) / sizeof (invalid[0]); i++)
        reject(path, invalid[i], strlen(invalid[i]));
    reject(path, binary, sizeof (binary) - 1);
    const size_t limit = 1024 * 1024;
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL && fputs(HEADER "P x ", fp) >= 0);
    for (size_t i = 0; i < limit - 4; i++)
        assert(fputc('a', fp) != EOF);
    assert(fputs("\n" END, fp) >= 0 && fclose(fp) == 0);
    acf_file_t *boundary = acf_file_read(path);
    assert(boundary != NULL && strlen(acf_prop_find(boundary, "x")) == limit - 4);
    acf_file_free(boundary);
    fp = fopen(path, "r+b");
    assert(fp != NULL && fseek(fp, (long)(strlen(HEADER) + limit), SEEK_SET) == 0);
    assert(fputs("a\n" END, fp) >= 0 && fclose(fp) == 0);
    assert(acf_file_read_for_outline(path) == NULL);
    write_fixture(path, valid, sizeof (valid) - 1);
    acf_file_t *acf = acf_file_read(path);
    assert(acf != NULL && acf_file_get_version(acf) == 1100);
    assert(strcmp(acf_prop_find(acf, "name"), "text with spaces") == 0);
    acf_file_free(acf);
    write_fixture(path, repeated, sizeof (repeated) - 1);
    assert(acf_file_read(path) == NULL);
    warnings = 0;
    acf = acf_file_read_for_outline(path);
    assert(acf != NULL && warnings == 1);
    assert(strcmp(acf_prop_find(acf, "acf/_wing_damp_rat"), "4.000000012") == 0);
    acf_file_free(acf);
}

static void
test_limits(const char *path)
{
    FILE *fp = fopen(path, "wb");
    assert(fp != NULL && fputs(HEADER, fp) >= 0);
    for (int i = 0; i <= 500000; i++)
        assert(fprintf(fp, "P key%d 1\n", i) > 0);
    assert(fputs(END, fp) >= 0 && fclose(fp) == 0);
    assert(acf_file_read_for_outline(path) == NULL);
    fp = fopen(path, "wb");
    assert(fp != NULL && fputs(HEADER, fp) >= 0);
    char *value = malloc(1024 * 1024);
    assert(value != NULL);
    memset(value, 'x', 1024 * 1024 - 32);
    value[1024 * 1024 - 32] = 0;
    for (int i = 0; i < 65; i++)
        assert(fprintf(fp, "P key%d %s\n", i, value) > 0);
    free(value);
    assert(fputs(END, fp) >= 0 && fclose(fp) == 0);
    assert(acf_file_read(path) == NULL);
}

static void
test_geometry(const char *path)
{
#define CG HEADER "P acf/_cgZ 0\n"
#define BODY CG "P _body/0/_s_dim 2\nP _body/0/_r_dim 1\n"
#define WING CG "P _wing/1/_Croot 2\nP _wing/1/_part_x 1\n"
    const char *invalid[] = {
        CG "P _body/0/_s_dim -1\n" END, CG "P _body/0/_s_dim 2x\n" END,
        CG "P _body/0/_s_dim 9999999999999999999999\n" END,
        CG "P _body/0/_s_dim 4096\nP _body/0/_r_dim 4096\n" END,
        CG "P _body/0/_s_dim 1\nP _body/0/_r_dim 0\n" END,
        BODY "P _body/0/_geo_xyz/0,0,0 1\n" END,
        BODY "P _body/0/_geo_xyz/0,0,0 nan\nP _body/0/_geo_xyz/0,0,2 -1\n" END,
        CG "P _wing/1/_Croot -1\n" END, CG "P _wing/1/_Croot inf\n" END,
        WING "P _wing/1/_sweep_design 1e9999\n" END, WING END,
        CG END
    };
    for (size_t i = 0; i < sizeof (invalid) / sizeof (invalid[0]); i++) {
        write_fixture(path, invalid[i], strlen(invalid[i]));
        assert(acf_outline_read(path) == NULL);
    }
    const char valid[] = WING "P _wing/1/_sweep_design 0\nP _wing/1/_semilen_SEG 2\n"
        "P _wing/1/_dihed_design 0\nP _wing/1/_Ctip 1\nP _wing/1/_part_z 0\n"
        DAMP "4.000000012\n" DAMP "0.800000012\n" END;
    write_fixture(path, valid, sizeof (valid) - 1);
    acf_outline_t *outline = acf_outline_read(path);
    assert(outline != NULL && outline->num_pts == 6);
    assert(fabs(outline->wingtip.x - 3 * 0.3048) < 1e-12 && outline->wingtip.y == 0);
    assert(outline->pts[0].x != outline->pts[0].x);
    acf_outline_free(outline);
    const char same_side[] = CG "P _body/0/_s_dim 2\nP _body/0/_r_dim 2\n"
        "P _body/0/_geo_xyz/0,0,0 1\nP _body/0/_geo_xyz/0,0,2 -4\n"
        "P _body/0/_geo_xyz/0,1,0 0\nP _body/0/_geo_xyz/0,1,2 -5\n"
        "P _body/0/_geo_xyz/1,0,0 1\nP _body/0/_geo_xyz/1,0,2 -2\n"
        "P _body/0/_geo_xyz/1,1,0 2\nP _body/0/_geo_xyz/1,1,2 -3\n" END;
    write_fixture(path, same_side, sizeof (same_side) - 1);
    outline = acf_outline_read(path);
    assert(outline != NULL && outline->num_pts == 4);
    assert(outline->pts[1].x == 2 * 0.3048 && outline->pts[1].y == -3 * 0.3048);
    acf_outline_free(outline);
}

static void
test_outline(const char *original, const char *fixture)
{
    acf_outline_t *before = acf_outline_read(original);
    assert(before != NULL && before->num_pts > 0);
    FILE *src = fopen(original, "rb");
    FILE *dst = fopen(fixture, "wb");
    assert(src != NULL && dst != NULL);
    char line[4096];
    int inserted = 0;
    while (fgets(line, sizeof (line), src) != NULL) {
        if (strncmp(line, "PROPERTIES_END", 14) == 0) {
            assert(fputs(DAMP "0.125\n", dst) >= 0);
            inserted++;
        }
        assert(fputs(line, dst) >= 0);
    }
    assert(!ferror(src) && inserted == 1);
    assert(fclose(src) == 0 && fclose(dst) == 0);
    warnings = 0;
    acf_outline_t *after = acf_outline_read(fixture);
    assert(after != NULL && warnings == 1);
    assert(before->num_pts == after->num_pts);
    assert(before->semispan == after->semispan && before->length == after->length);
    assert(memcmp(&before->wingtip, &after->wingtip, sizeof (before->wingtip)) == 0);
    assert(memcmp(before->pts, after->pts, before->num_pts * sizeof (*before->pts)) == 0);
    acf_outline_free(before);
    acf_outline_free(after);
}

int
main(int argc, char **argv)
{
    assert(argc >= 3);
    log_init(capture_log, "acf-test");
    test_parser(argv[1]);
    test_limits(argv[1]);
    test_geometry(argv[1]);
    if (setlocale(LC_NUMERIC, "de_DE.UTF-8") != NULL ||
        setlocale(LC_NUMERIC, "German_Germany.1252") != NULL) {
        test_geometry(argv[1]);
        assert(setlocale(LC_NUMERIC, "C") != NULL);
    }
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--installed") == 0) {
            for (int j = i + 1; j < argc; j++) {
                acf_outline_t *model = acf_outline_read(argv[j]);
                if (model == NULL) {
                    fprintf(stderr, "Rejected: %s\n", argv[j]);
                    return 1;
                }
                acf_outline_free(model);
            }
            printf("Installed models: %d accepted\n", argc - i - 1);
            break;
        }
        test_outline(argv[i], argv[1]);
    }
    assert(remove(argv[1]) == 0);
    log_fini();
    puts("ACF parser and outline checks passed");
    return 0;
}
