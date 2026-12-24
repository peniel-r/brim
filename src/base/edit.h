#ifndef BRIM_EDIT_H
#define BRIM_EDIT_H

#include "base/text.h"

// One line of text that the user edits, without anything about windows or drawing. Positions count
// UTF-16 units, as Windows does, and never lie inside a character.

constexpr size_t EDIT_CAP = 256;

typedef struct {
    size_t  length;
    size_t  caret, anchor; // What lies between them is selected
    wchar_t text[EDIT_CAP];
} EditState;

typedef struct {
    EditState now;
    EditState before; // For edit_undo
    bool      typing; // The next character belongs to the same change
} Edit;

typedef enum { EDIT_CHARACTER, EDIT_WORD, EDIT_LINE } EditUnit;

void   edit_set(Edit *edit, String text); // Shortened to fit, with the caret at the end. Cannot be undone
String edit_text(const Edit *edit, char *out, size_t cap);
void   edit_selection(const Edit *edit, size_t *from, size_t *to);

// With `select`, the anchor stays. Without it, a step by a character first goes to the end of what is selected.
void edit_move(Edit *edit, EditUnit unit, bool forward, bool select);
void edit_point(Edit *edit, size_t at, bool select);
void edit_select_word(Edit *edit, size_t at);
void edit_select_all(Edit *edit);

// These return whether the text has changed. They first remove what is selected.
bool edit_insert(Edit *edit, const wchar_t *text, size_t length); // As much as fits; line breaks become spaces
bool edit_delete(Edit *edit, EditUnit unit, bool forward);
bool edit_undo(Edit *edit); // Once; again, it brings the change back

#endif
