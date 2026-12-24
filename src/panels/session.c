#include "panels/session.h"

#include <string.h>

static uint64_t hash(String text) { // FNV-1a
    uint64_t result = 14695981039346656037u;
    for (size_t i = 0; i < text.length; i++) {
        result = (result ^ (unsigned char)text.data[i]) * 1099511628211u;
    }
    return result;
}

SessionInput *session_input(PanelSession *session, int action) {
    for (size_t i = 0; i < session->input_count && action != 0; i++) {
        if (session->inputs[i].action == action) {
            return &session->inputs[i];
        }
    }
    return nullptr;
}

static void restore_input(PanelSession *session, const PanelItem *item) {
    SessionInput *input = session_input(session, item->action);
    uint64_t      given = hash(item->value);
    if (input == nullptr) {
        if (session->input_count == PANEL_MAX_INPUTS) {
            return;
        }
        input  = &session->inputs[session->input_count++];
        *input = (SessionInput){ .action = item->action, .submitted = true };
    }
    if (input->submitted || input->given != given) {
        char   text[3 * EDIT_CAP];
        Edit   wanted;
        String typed = edit_text(&input->edit, text, sizeof(text));
        edit_set(&wanted, item->value);
        if (!StrEq(typed, item->value)) { // Otherwise the caret stays
            input->edit   = wanted;
            input->offset = 0;
        }
    }
    input->given     = given;
    input->submitted = false;
}

void session_restore(PanelSession *session, PanelView *view) {
    size_t kept = 0;
    for (size_t i = 0; i < session->input_count; i++) { // Forgets the ones that are gone
        const PanelItem *item = panel_item(view, session->inputs[i].action);
        if (item != nullptr && item->role == PANEL_INPUT) {
            if (kept != i) {
                session->inputs[kept] = session->inputs[i];
            }
            kept++;
        }
    }
    session->input_count = kept;
    for (size_t i = 0; i < view->count; i++) {
        if (view->items[i].role == PANEL_INPUT && view->items[i].action != 0) {
            restore_input(session, &view->items[i]);
        }
    }
    float offsets[PANEL_MAX_SCROLLS] = {};
    for (size_t i = 0; i < view->scroll_count; i++) {
        for (size_t k = 0; k < session->scroll_count; k++) {
            offsets[i] = session->scrolls[k].id == view->scrolls[i].id ? session->scrolls[k].offset : offsets[i];
        }
    }
    session->scroll_count = view->scroll_count;
    for (size_t i = 0; i < view->scroll_count; i++) {
        panel_scroll_to(view, i, offsets[i]);
        session->scrolls[i].id     = view->scrolls[i].id;
        session->scrolls[i].offset = view->scrolls[i].offset;
    }
}

bool session_scroll(PanelSession *session, PanelView *view, size_t scroll, float distance) {
    bool moved                      = panel_scroll_to(view, scroll, view->scrolls[scroll].offset + distance);
    session->scrolls[scroll].offset = view->scrolls[scroll].offset;
    return moved;
}

void session_reveal(PanelSession *session, PanelView *view, int action) {
    const PanelItem *item = panel_item(view, action);
    if (item != nullptr && item->clip > 0) {
        const PanelScroll *area  = &view->scrolls[item->clip - 1];
        float              above = item->y - area->y;
        float              below = item->y + item->height - area->y - area->height;
        session_scroll(session, view, item->clip - 1, above < 0 ? above : below > 0 ? below : 0);
    }
}
