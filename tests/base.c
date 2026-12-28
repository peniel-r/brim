#include "base/json.h"
#include "platform/file.h"
#include "base/history.h"
#include "test.h"

#include <string.h>

#ifdef BRIM_ASAN
#include <sanitizer/asan_interface.h>
#include <windows.h>

#include <wchar.h>
#endif

// A release runs on other PCs. Zig compiles for the processor of this one unless mate.c names a target, and the
// program then ends at the first instruction that another processor does not have.
static void test_processor(void) {
#if defined(__SSE3__) || defined(__SSE4A__) || defined(__AVX__) || defined(__BMI__)
    bool any_processor = false;
#else
    bool any_processor = true;
#endif
    CHECK(any_processor);
}
static void test_arena(void) {
    Arena    *arena  = arena_create(1024);
    char     *byte   = arena_new(arena, char, 1);
    uint64_t *number = arena_new(arena, uint64_t, 4);
    CHECK((uintptr_t)number % alignof(uint64_t) == 0 && *byte == 0 && number[3] == 0);

    // Earlier pointers stay valid when the arena grows
    *number   = 42;
    char *big = arena_new(arena, char, 10'000);
    CHECK(*number == 42 && big[0] == 0 && big[9'999] == 0);
    memset(big, 0xFF, 10'000);

    // Reused memory is zero again
    arena_clear(&arena);
    big = arena_new(arena, char, 10'000);
    CHECK(big[0] == 0 && big[9'999] == 0);

#ifdef BRIM_ASAN
    CHECK(__asan_address_is_poisoned(big + 10'000)); // Just past the end
    char *stale = arena_new(arena, char, 8);
    arena_clear(&arena);
    CHECK(__asan_address_is_poisoned(stale)); // After a clear
#endif
    ArenaFree(arena);
}
static void test_str(void) {
    Arena *arena = arena_create(1024);
    CHECK(StrEq(str_trim(S(" \t a b\r\n")), S("a b")) && str_trim(S("  ")).length == 0);
    CHECK(StrEq((String){}, S("")) && !StrEq(S("a"), S("b")) && s(nullptr).length == 0);

    char   original[] = "  word ";
    String trimmed    = str_trim(s(original));
    CHECK(trimmed.data == original + 2 && trimmed.length == 4); // A view, not a copy
    CHECK(strcmp(original, "  word ") == 0);
    WideString wide = str_to_wide(arena, S("a\u00f1\U0001F600"));
    CHECK(wide.length == 4 && wide.data[1] == 0xF1 && wide.data[4] == 0);
    CHECK(str_to_wide(arena, (String){}).data != nullptr);
    CHECK(StrEq(json_quote(arena, S("a\"\\\n")), S("\"a\\\"\\\\\\u000a\"")));
    ArenaFree(arena);
}

static void test_byte_offset(void) {
    String text = S("a\u00f1\U0001F600b"); // 1, 2, 4 and 1 bytes; 1, 1, 2 and 1 units
    CHECK(str_byte_offset(text, 0) == 0 && str_byte_offset(text, 1) == 1 && str_byte_offset(text, 2) == 3);
    CHECK(str_byte_offset(text, 3) == 3 && str_byte_offset(text, 4) == 7 && str_byte_offset(text, 9) == 8);
}

static void test_json(void) {
    JsonValue root;
    CHECK(json_parse(S(" {\"a\":[1,-20,{}],\"b\":{\"c\":true},\"t\":\"x\\u00f1\\n\\ud83d\\ude00\\ud800\",\"n\":null} "),
                     &root));
    JsonIterator items = json_iterate(json_get(root, S("a")));
    JsonValue    item;
    CHECK(json_next(&items, nullptr, &item) && json_int(item) == 1);
    CHECK(json_next(&items, nullptr, &item) && json_int(item) == -20);
    CHECK(json_next(&items, nullptr, &item) && item.type == JSON_OBJECT && !json_next(&items, nullptr, &item));
    CHECK(json_bool(json_get(json_get(root, S("b")), S("c"))));
    CHECK(json_get(json_get(root, S("none")), S("c")).type == JSON_NONE); // Lookups can be chained

    char   text[32];
    size_t length = json_text(json_get(root, S("t")), text, sizeof(text));
    CHECK(StrEq(str_view(text, length), S("x\u00f1\n\U0001F600\uFFFD")));
    CHECK(json_text(json_get(root, S("t")), text, 2) == 1); // Does not split the second character
    CHECK(json_text(root, text, sizeof(text)) == 0);
    CHECK(json_parse(S("99999999999999999999"), &root) && json_int(root) == 0);

    static char *const BAD[] = { "",    "{",   "[1,]",    "{\"a\"}",     "{\"a\":1,}", "[1 2]", "01",    "1.",  "-",
                                 "tru", "\"a", "\"\\x\"", "\"\\u12g4\"", "\"\n\"",     "{} {}", "{a:1}", "\"\\" };
    for (size_t i = 0; i < sizeof(BAD) / sizeof(BAD[0]); i++) {
        CHECK(!json_parse(s(BAD[i]), &root) && root.type == JSON_NONE);
    }
    char deep[200];
    memset(deep, '[', sizeof(deep));
    CHECK(!json_parse(str_view(deep, sizeof(deep)), &root));
}

static void test_file(void) {
    wchar_t path[MAX_PATH], folder[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, folder) != 0 && GetTempFileNameW(folder, L"brm", 0, path) != 0);
    void    *watch = file_watch(path, false);
    uint64_t stamp = file_stamp(path);
    CHECK(watch != nullptr && stamp != 0);
    FILE *file = _wfopen(path, L"wb");
    CHECK(file != nullptr && fputs("changed", file) >= 0 && fclose(file) == 0);
    CHECK(WaitForSingleObject(watch, 5000) == WAIT_OBJECT_0 && file_stamp(path) != stamp);
    FindCloseChangeNotification(watch);
    CHECK(DeleteFileW(path) && file_stamp(path) == 0);
    CHECK(file_watch(L"Z:\\no\\such\\folder\\file.lua", false) == nullptr);
}

static bool narrows(const wchar_t *wide, size_t cap, String expected) {
    char   text[16];
    String result = str_from_wide(wide, wcslen(wide), text, cap);
    return StrEq(result, expected);
}

static void test_from_wide(void) {
    CHECK(narrows(L"", 8, S("")) && narrows(L"abc", 0, S("")));
    CHECK(narrows(L"abc", 3, S("abc")) && narrows(L"abcdef", 3, S("abc")));
    CHECK(narrows(L"\u20ac\u20ac\u20ac", 9, S("\u20ac\u20ac\u20ac"))); // Three bytes each
    CHECK(narrows(L"\u20ac\u20ac\u20ac", 8, S("\u20ac\u20ac")) && narrows(L"\u20ac", 2, S("")));
    CHECK(narrows(L"a\U0001F600b", 6, S("a\U0001F600b")) && narrows(L"a\U0001F600b", 5, S("a\U0001F600")));
    CHECK(narrows(L"a\U0001F600b", 4, S("a")) && narrows(L"a\U0001F600b", 2, S("a"))); // Never half of one
}

static void test_utf8(void) {
    CHECK(str_is_utf8(S("")) && str_is_utf8(S("a\u20ac\U0001F600")));
    CHECK(!str_is_utf8(S("\xff")) && !str_is_utf8(S("a\xe2\x82")) && !str_is_utf8(S("\xc0\x80")));
}

static void test_history(void) {
    History history = {};
    CHECK(history_highest(&history) == 0);
    for (size_t i = 0; i < HISTORY_CAP + 5; i++) {
        history_add(&history, 1000, 5000 + i * 1000, (float)i);
    }
    CHECK(history.count == HISTORY_CAP && history_at(&history, 0) == 5 && history_at(&history, HISTORY_CAP - 1) == 64);
    CHECK(history_highest(&history) == 64 && history.step_ms == 1000);
    uint64_t last = history.last_ms;
    history_add(&history, 1000, last + 100, 99); // Too early, as after a click
    CHECK(history_at(&history, HISTORY_CAP - 1) == 64);
    history_add(&history, 1000, last + 900, 7); // A timer may be a little early
    CHECK(history_at(&history, HISTORY_CAP - 1) == 7);
    history_add(&history, 1000, last + 3600000, 3); // After sleep
    CHECK(history.count == 1 && history_at(&history, 0) == 3);
}

void test_base(void) {
    test_processor();
    test_history();
    test_utf8();
    test_from_wide();
    test_file();
    test_arena();
    test_str();
    test_byte_offset();
    test_json();
}
