#include "app/field.h"

#include "platform/clipboard.h"

#include <imm.h>

static struct {
    wchar_t high; // The first half of a character whose second one comes with the next message
    LONG    height;
} g_field;

void field_focus(HWND window, bool on) {
    g_field.high = 0;
    if (on) {
        ImmAssociateContextEx(window, nullptr, IACE_DEFAULT);
    } else {
        ImmAssociateContextEx(window, nullptr, 0);
        DestroyCaret();
        g_field.height = 0;
    }
}

void field_place(HWND window, RECT caret) {
    LONG height = caret.bottom - caret.top;
    if (g_field.height != height) { // Never shown: we draw our own
        CreateCaret(window, nullptr, 1, (int)height);
        g_field.height = height;
    }
    SetCaretPos((int)caret.left, (int)caret.top);
    HIMC input = ImmGetContext(window);
    if (input != nullptr) {
        COMPOSITIONFORM form = { .dwStyle = CFS_POINT, .ptCurrentPos = { caret.left, caret.top } };
        LOGFONTW        font = { .lfHeight = -height * 3 / 4, .lfCharSet = DEFAULT_CHARSET };
        ImmSetCompositionWindow(input, &form);
        ImmSetCompositionFontW(input, &font);
        ImmReleaseContext(window, input);
    }
}

static bool copy(HWND window, const Edit *edit) {
    size_t from, to;
    edit_selection(edit, &from, &to);
    return from != to && clipboard_write(window, edit->now.text + from, to - from);
}

static FieldResult changed(bool yes) {
    return yes ? FIELD_CHANGED : FIELD_USED;
}

static FieldResult cut(HWND window, Edit *edit) {
    return changed(copy(window, edit) && edit_delete(edit, EDIT_CHARACTER, true));
}

static FieldResult paste(HWND window, Edit *edit) {
    wchar_t text[EDIT_CAP];
    size_t  length = clipboard_read(window, text, EDIT_CAP);
    return changed(edit_insert(edit, text, length));
}

FieldResult field_key(HWND window, Edit *edit, WPARAM key) {
    bool     control = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    bool     alt  = GetKeyState(VK_MENU) < 0; // Together with Control, it writes characters
    EditUnit unit = control ? EDIT_WORD : EDIT_CHARACTER;
    if (alt) {
        return FIELD_IGNORED;
    }
    switch (key) {
        case VK_LEFT:
        case VK_RIGHT:
            edit_move(edit, unit, key == VK_RIGHT, shift);
            return FIELD_USED;
        case VK_HOME:
        case VK_END:
            edit_move(edit, EDIT_LINE, key == VK_END, shift);
            return FIELD_USED;
        case VK_BACK:
            return changed(edit_delete(edit, unit, false));
        case VK_DELETE:
            return shift ? cut(window, edit) : changed(edit_delete(edit, unit, true));
        case VK_INSERT:
            if (control) {
                copy(window, edit);
            }
            return shift && !control ? paste(window, edit) : FIELD_USED;
        case VK_SPACE:
            return FIELD_USED; // Comes as a character
    }
    if (!control) {
        return FIELD_IGNORED;
    }
    switch (key) {
        case 'A':
            edit_select_all(edit);
            return FIELD_USED;
        case 'C':
            copy(window, edit);
            return FIELD_USED;
        case 'X':
            return cut(window, edit);
        case 'V':
            return paste(window, edit);
        case 'Z':
            return changed(edit_undo(edit));
    }
    return FIELD_IGNORED;
}

FieldResult field_character(Edit *edit, wchar_t unit) {
    wchar_t pair[2] = { g_field.high, unit };
    g_field.high    = 0;
    if (IS_HIGH_SURROGATE(unit)) {
        g_field.high = unit;
        return FIELD_USED;
    }
    if (IS_LOW_SURROGATE(unit)) {
        return pair[0] != 0 ? changed(edit_insert(edit, pair, 2)) : FIELD_USED;
    }
    if (unit < L' ' || unit == 0x7F) { // Of the keys above
        return FIELD_USED;
    }
    return changed(edit_insert(edit, &unit, 1));
}
