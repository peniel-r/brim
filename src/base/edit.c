#include "base/edit.h"

#include <string.h>
#include <windows.h>

constexpr wchar_t JOINER = 0x200D; // Makes one emoji of several

// Accents, variants and skin colors, which belong to the character before them
static bool belongs_to_last(const EditState *state, size_t at) {
    wchar_t c    = state->text[at];
    WORD    type = 0;
    if (IS_LOW_SURROGATE(c)) {
        return IS_HIGH_SURROGATE(state->text[at - 1]);
    }
    if (c == 0xD83C && at + 1 < state->length) {
        return state->text[at + 1] >= 0xDFFB && state->text[at + 1] <= 0xDFFF;
    }
    return c == JOINER || (c >= 0xFE00 && c <= 0xFE0F) || state->text[at - 1] == JOINER ||
           (GetStringTypeW(CT_CTYPE3, &c, 1, &type) && (type & C3_NONSPACING) != 0);
}

static size_t round_down(const EditState *state, size_t at) {
    at = at < state->length ? at : state->length;
    while (at > 0 && at < state->length && belongs_to_last(state, at)) {
        at--;
    }
    return at;
}

static size_t next_character(const EditState *state, size_t at) {
    do {
        at++;
    } while (at < state->length && belongs_to_last(state, at));
    return at < state->length ? at : state->length;
}

typedef enum { KIND_SPACE, KIND_WORD, KIND_SIGN } Kind;

static Kind kind_at(const EditState *state, size_t at) {
    wchar_t c = state->text[at];
    return c == L' ' || c == 0xA0 ? KIND_SPACE
           : IsCharAlphaNumericW(c) || c == L'_' || IS_SURROGATE_PAIR(c, 0xDC00) || IS_LOW_SURROGATE(c) ||
                   (at > 0 && belongs_to_last(state, at))
               ? KIND_WORD
               : KIND_SIGN;
}

// Where a step ends. Words end where the next one begins, as everywhere in Windows.
static size_t step(const EditState *state, size_t at, EditUnit unit, bool forward) {
    if (unit == EDIT_LINE) {
        return forward ? state->length : 0;
    }
    if (unit == EDIT_CHARACTER) {
        return forward ? next_character(state, at) : at > 0 ? round_down(state, at - 1) : 0;
    }
    if (forward) {
        Kind kind = at < state->length ? kind_at(state, at) : KIND_SPACE;
        while (at < state->length && kind != KIND_SPACE && kind_at(state, at) == kind) {
            at++;
        }
        while (at < state->length && kind_at(state, at) == KIND_SPACE) {
            at++;
        }
    } else {
        while (at > 0 && kind_at(state, at - 1) == KIND_SPACE) {
            at--;
        }
        Kind kind = at > 0 ? kind_at(state, at - 1) : KIND_SPACE;
        while (at > 0 && kind_at(state, at - 1) == kind) {
            at--;
        }
    }
    return round_down(state, at);
}

void edit_set(Edit *edit, String text) {
    *edit = (Edit){};
    text  = str_clip(text, EDIT_CAP); // Never needs more units than bytes
    if (text.length > 0) {
        int count        = MultiByteToWideChar(CP_UTF8, 0, text.data, (int)text.length, edit->now.text, (int)EDIT_CAP);
        edit->now.length = (size_t)count;
    }
    for (size_t i = 0; i < edit->now.length; i++) {
        edit->now.text[i] = edit->now.text[i] < L' ' ? L' ' : edit->now.text[i];
    }
    edit->now.caret = edit->now.anchor = edit->now.length;
    edit->before                       = edit->now;
}

String edit_text(const Edit *edit, char *out, size_t cap) {
    return str_from_wide(edit->now.text, edit->now.length, out, cap);
}

void edit_selection(const Edit *edit, size_t *from, size_t *to) {
    bool forward = edit->now.anchor < edit->now.caret;
    *from        = forward ? edit->now.anchor : edit->now.caret;
    *to          = forward ? edit->now.caret : edit->now.anchor;
}

void edit_point(Edit *edit, size_t at, bool select) {
    edit->now.caret  = round_down(&edit->now, at);
    edit->now.anchor = select ? edit->now.anchor : edit->now.caret;
    edit->typing     = false;
}

void edit_move(Edit *edit, EditUnit unit, bool forward, bool select) {
    size_t from, to;
    edit_selection(edit, &from, &to);
    if (from != to && !select && unit == EDIT_CHARACTER) {
        edit_point(edit, forward ? to : from, false);
    } else {
        edit_point(edit, step(&edit->now, edit->now.caret, unit, forward), select);
    }
}

void edit_select_word(Edit *edit, size_t at) {
    const EditState *state = &edit->now;
    at                     = round_down(state, at);
    if (at == state->length && at > 0) {
        at = round_down(state, at - 1);
    }
    size_t from = at, to = at;
    if (state->length > 0) {
        Kind kind = kind_at(state, at);
        while (from > 0 && kind_at(state, from - 1) == kind) {
            from--;
        }
        while (to < state->length && kind_at(state, to) == kind) {
            to++;
        }
    }
    edit_point(edit, from, false);
    edit_point(edit, to, true);
}

void edit_select_all(Edit *edit) {
    edit_point(edit, 0, false);
    edit_point(edit, edit->now.length, true);
}

static void remove_range(EditState *state, size_t from, size_t to) {
    memmove(state->text + from, state->text + to, (state->length - to) * sizeof(wchar_t));
    state->length -= to - from;
    state->caret = state->anchor = from;
}

bool edit_insert(Edit *edit, const wchar_t *text, size_t length) {
    EditState last = edit->now;
    size_t    from, to;
    edit_selection(edit, &from, &to);
    size_t room = EDIT_CAP - (last.length - (to - from));
    length      = length < room ? length : room;
    if (length > 0 && IS_HIGH_SURROGATE(text[length - 1])) {
        length--; // Its other half did not fit
    }
    if (length == 0) {
        return false;
    }
    EditState *now = &edit->now;
    remove_range(now, from, to);
    memmove(now->text + from + length, now->text + from, (now->length - from) * sizeof(wchar_t));
    for (size_t i = 0; i < length; i++) {
        now->text[from + i] = text[i] < L' ' ? L' ' : text[i];
    }
    now->length += length;
    now->caret = now->anchor = from + length;
    if (!edit->typing) {
        edit->before = last;
    }
    edit->typing = length <= 2; // A pasted text is a change of its own
    return true;
}

bool edit_delete(Edit *edit, EditUnit unit, bool forward) {
    EditState last = edit->now;
    size_t    from, to;
    edit_selection(edit, &from, &to);
    if (from == to) {
        size_t other = step(&last, last.caret, unit, forward);
        from         = other < from ? other : from;
        to           = other > to ? other : to;
    }
    if (from == to) {
        return false;
    }
    remove_range(&edit->now, from, to);
    edit->before = last;
    edit->typing = false;
    return true;
}

bool edit_undo(Edit *edit) {
    EditState last = edit->now;
    bool      same =
        last.length == edit->before.length && memcmp(last.text, edit->before.text, last.length * sizeof(wchar_t)) == 0;
    edit->now    = edit->before;
    edit->before = last;
    edit->typing = false;
    return !same;
}
