#include <assert.h>
#include <locale.h>
#include <stdio.h>
#include <string.h>

#include "msg.h"
#include "support/config.h"
#include "support/translate.h"

static void
discard_log(const char *msg)
{
    (void)msg;
}

static void
test_config(void)
{
    FILE *fp = tmpfile();
    assert(fp != NULL);
    assert(fputs("# comment\nempty =\nname = \xc3\xa4\nvalid = -23\n"
        "bad = 12junk\noverflow = 999999999999999999999\n"
        "inf = inf\nnan = nan\nfloat = 1e9999\n", fp) >= 0);
    rewind(fp);
    conf_t *conf = conf_read(fp, NULL);
    assert(conf != NULL);
    const char *value;
    assert(conf_get_str(conf, "empty", &value) && !*value);
    assert(conf_get_str(conf, "name", &value) && strcmp(value, "\xc3\xa4") == 0);
    int i = 0;
    assert(conf_get_i(conf, "valid", &i) && i == -23);
    assert(!conf_get_i(conf, "bad", &i) && i == -23);
    assert(!conf_get_i(conf, "overflow", &i) && i == -23);
    assert(!conf_get_i(conf, "empty", &i) && i == -23);
    double d = 3;
    float f = 2;
    assert(!conf_get_d(conf, "inf", &d) && d == 3);
    assert(!conf_get_d(conf, "bad", &d) && d == 3);
    assert(!conf_get_f(conf, "float", &f) && f == 2);
    assert(conf_get_f(conf, "nan", &f) && isnan(f));
    conf_set_str(conf, "dot", "0.5");
    conf_set_str(conf, "comma", "0,5");
    assert(conf_get_f(conf, "dot", &f) && f == 0.5f);
    assert(conf_get_d(conf, "comma", &d) && d == 0.5);
    conf_set_f(conf, "written", 0.5f);
    assert(conf_get_str(conf, "written", &value) && strcmp(value, "0.500000000000") == 0);
    conf_free(conf);
    fclose(fp);
    assert(lang_pref_from_int(-1) == LANG_PREF_MATCH_REAL);
    assert(lang_pref_from_int(99) == LANG_PREF_MATCH_REAL);
    assert(lang_pref_from_int(1) == LANG_PREF_NATIVE);
    assert(lang_pref_from_int(2) == LANG_PREF_MATCH_ENGLISH);
}

static void
test_translations(const char *path)
{
    const char *invalid[] = {
        "msgctxt \"x\"\n", "msgid \"a\"\nmsgstr \"b\"\nmsgid \"a\"\nmsgstr \"c\"\n",
        "msgid \"a\"\nmsgstr \"unterminated", "msgid \"a\"\nmsgstr\n",
        "msgid \"a\"\nmsgstr \"b\"\nmsgstr \"c\"\n", "msgstr \"a\"\n"
    };
    for (size_t i = 0; i < sizeof (invalid) / sizeof (invalid[0]); i++) {
        FILE *fp = fopen(path, "wb");
        assert(fp != NULL && fputs(invalid[i], fp) >= 0 && fclose(fp) == 0);
        assert(!acfutils_xlate_init(path));
        assert(strcmp(acfutils_xlate("a"), "a") == 0);
    }
    assert(remove(path) == 0);
}

int
main(int argc, char **argv)
{
    assert(argc >= 3);
    log_init(discard_log, "support-input");
    test_config();
    if (setlocale(LC_NUMERIC, "de_DE.UTF-8") != NULL ||
        setlocale(LC_NUMERIC, "German_Germany.1252") != NULL) {
        test_config();
        assert(setlocale(LC_NUMERIC, "C") != NULL);
        puts("Decimal comma checks passed");
    }
    test_translations(argv[1]);
    for (int i = 2; i < argc; i++) {
        assert(acfutils_xlate_init(argv[i]));
        acfutils_xlate_fini();
    }
    log_fini();
    printf("Support input checks passed; %d catalogs\n", argc - 2);
    return 0;
}
