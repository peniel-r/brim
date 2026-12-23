#include "script/config.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    Arena *arena;
    Script script;
    Config config;
    char   error[256];
} Fixture;

static bool load(Fixture *f, String source) {
    f->arena = arena_create(1024);
    CHECK(script_open(&f->script, 4 * 1024 * 1024));
    f->error[0] = '\0';
    return config_load(&f->config, &f->script, f->arena, source, f->error, sizeof(f->error));
}

static void unload(Fixture *f) {
    CHECK(lua_gettop(f->script.L) == 0); // Nothing left on the stack, whatever happened
    script_close(&f->script);
    CHECK(f->script.used == 0); // Lua gave everything back
    ArenaFree(f->arena);
}

static void rejects(String source, const char *reason) {
    Fixture f;
    CHECK(!load(&f, source));
    if (strstr(f.error, reason) == nullptr) {
        fprintf(stderr, "expected '%s' in: %s\n", reason, f.error);
        exit(1);
    }
    unload(&f);
}

// Damaged configurations must be refused or loaded, never crash
static void test_damaged(void) {
    static const char GOOD[] = "return { height = 40, background = '#102030', font = { family = 'X', size = 9 },"
                               " left = { { type = 'lua', update = function() return 'a' end } } }";
    uint32_t          random = 12345;
    for (int round = 0; round < 2000; round++) {
        char text[sizeof(GOOD)];
        memcpy(text, GOOD, sizeof(GOOD));
        for (int change = 0; change < 3; change++) {
            random                                   = random * 1664525 + 1013904223;
            text[(random >> 8) % (sizeof(GOOD) - 1)] = (char)(random >> 24);
        }
        Fixture f;
        load(&f, str_view(text, sizeof(GOOD) - 1));
        unload(&f);
    }
}

void test_config(void) {
    Fixture f;
    CHECK(load(&f, (String){}));
    CHECK(f.config.height == 32 && f.config.reserve_space && !f.config.gpu);
    CHECK(f.config.background == 0xE6141A24 && f.config.foreground == 0xFFE6EDF3);
    CHECK(f.config.widgets[SIDE_CENTER].count == 1 && StrEq(f.config.widgets[SIDE_CENTER].items[0].type, S("clock")));
    CHECK(f.config.widgets[SIDE_LEFT].count == 2 && StrEq(f.config.widgets[SIDE_LEFT].items[1].type, S("wmstack")));
    unload(&f);

    // Missing values keep their defaults, and an empty list removes the widgets
    CHECK(load(
        &f,
        S("return { height = 40, font = { size = 20 }, left = {}, right = { { type = 'cpu', interval = 0.5 } } }")));
    CHECK(f.config.height == 40 && f.config.font_size == 20 && StrEq(f.config.font_family, S("Segoe UI")));
    CHECK(f.config.widgets[SIDE_LEFT].count == 0 && f.config.widgets[SIDE_CENTER].count == 1);
    CHECK(f.config.widgets[SIDE_RIGHT].items[0].interval_ms == 500);
    unload(&f);

    rejects(S("return {"), "expected");
    rejects(S("return 5"), "must return a table");
    rejects(S("return { height = 'tall' }"), "'height' must be a number, not a string");
    rejects(S("return { height = 5000 }"), "between");
    rejects(S("return { height = 0/0 }"), "between");
    rejects(S("return { background = 'red' }"), "#RRGGBB");
    rejects(S("return { background = '#12345' }"), "#RRGGBB");
    rejects(S("return { left = { {} } }"), "needs a 'type'");
    rejects(S("return { left = { 5 } }"), "table");
    rejects(S("while true do end"), "took too long");
    rejects(S("return { x = string.rep('x', 100000000) }"), "not enough memory");
    rejects(S("\x1bLua"), "binary");
    test_damaged();
}
