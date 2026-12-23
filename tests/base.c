#include "base/json.h"
#include "test.h"

#include <string.h>

#ifdef BRIM_ASAN
#include <sanitizer/asan_interface.h>
#endif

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

void test_base(void) {
    test_arena();
    test_str();
}
