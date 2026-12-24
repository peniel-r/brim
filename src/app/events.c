#include "app/events.h"

#include "app/app.h"
#include "base/json.h"

void event_subscribed(Subscriber *to) {
    ipc_publish(to, S("{\"ok\":true,\"event\":\"subscribed\",\"version\":\"" BRIM_VERSION "\"}\n"));
}

void event_reload(void) {
    ipc_publish(nullptr, S("{\"ok\":true,\"event\":\"reload\"}\n"));
}

void event_log(String line) {
    if (ipc_has_subscribers()) {
        Arena *arena = arena_create(2048);
        ipc_publish(nullptr, F(arena, "{\"ok\":true,\"event\":\"log\",\"text\":" STR_FMT "}\n",
                               STR_ARG(json_quote(arena, line))));
        ArenaFree(arena);
    }
}

static bool wanted(const Widget *widget) {
    return widget->config->name.length > 0 && ipc_has_subscribers();
}

void event_text(Arena **scratch, Subscriber *to, const Widget *widget, size_t index, String monitor) {
    if (!wanted(widget)) {
        return;
    }
    const WidgetText *text  = &widget->texts[index];
    String            name  = json_quote(*scratch, widget->config->name);
    String            value = json_quote(*scratch, str_view(text->data, text->length));
    String            where = widget->type->per_monitor
                                  ? F(*scratch, ",\"monitor\":" STR_FMT, STR_ARG(json_quote(*scratch, monitor)))
                                  : S("");
    ipc_publish(to, F(*scratch, "{\"ok\":true,\"event\":\"text\",\"name\":" STR_FMT STR_FMT ",\"text\":" STR_FMT "}\n",
                      STR_ARG(name), STR_ARG(where), STR_ARG(value)));
    arena_clear(scratch);
}

void event_mouse(Arena **scratch, const Widget *widget, const MouseInput *input) {
    if (!wanted(widget)) {
        return;
    }
    String name = json_quote(*scratch, widget->config->name);
    if (input->action == MOUSE_SCROLL) {
        ipc_publish(nullptr, F(*scratch, "{\"ok\":true,\"event\":\"scroll\",\"name\":" STR_FMT ",\"steps\":%d}\n",
                               STR_ARG(name), input->steps));
    } else {
        ipc_publish(nullptr, F(*scratch, "{\"ok\":true,\"event\":\"click\",\"name\":" STR_FMT ",\"button\":\"%s\"}\n",
                               STR_ARG(name), widget_button_name(input->action)));
    }
    arena_clear(scratch);
}
