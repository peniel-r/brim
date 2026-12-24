#include "panels/layout.h"

#define CLAY_IMPLEMENTATION
#include "clay.h"

#include <stdlib.h>
#include <string.h>

constexpr int32_t MAX_ELEMENTS = 512; // Clay's memory grows with these two
constexpr int32_t MAX_WORDS    = 1024;
constexpr float   LINE_HEIGHT  = 20;
constexpr float   MAX_WIDTH    = 1000;
constexpr float   MAX_HEIGHT   = 2000; // Clay gets twice that, because it squeezes what is taller than its area

struct Layout {
    PanelView  *view;
    MeasureText measure;
    int32_t     elements;
    bool        failed;
    max_align_t memory[]; // Clay's
};

static Clay_Dimensions measure(Clay_StringSlice text, Clay_TextElementConfig *config, void *layout) {
    float width = text.length > 0
                      ? ((Layout *)layout)->measure(str_view(text.chars, (size_t)text.length), config->fontId != 0)
                      : 0;
    return (Clay_Dimensions){ width, LINE_HEIGHT };
}

static void note_error(Clay_ErrorData error) {
    ((Layout *)error.userData)->failed = true;
}

Layout *layout_create(MeasureText measure_text) {
    Clay_SetCurrentContext(nullptr); // The limits below are for the next context
    Clay_SetMaxElementCount(MAX_ELEMENTS);
    Clay_SetMaxMeasureTextCacheWordCount(MAX_WORDS);
    uint32_t size   = Clay_MinMemorySize();
    Layout  *layout = calloc(1, sizeof(Layout) + size);
    if (layout == nullptr) {
        return nullptr;
    }
    layout->measure = measure_text;
    Clay_Initialize(Clay_CreateArenaWithCapacityAndMemory(size, layout->memory),
                    (Clay_Dimensions){ MAX_WIDTH, 2 * MAX_HEIGHT }, (Clay_ErrorHandler){ note_error, layout });
    Clay_SetMeasureTextFunction(measure, layout);
    Clay_SetCullingEnabled(false);
    return layout;
}

void layout_destroy(Layout *layout) {
    Clay_SetCurrentContext(nullptr); // It is in the memory that goes
    free(layout);
}

// Clay stops the program or draws nonsense when it runs out, so it never gets that far
static bool has_room(Layout *layout) {
    layout->failed = layout->failed || layout->elements >= MAX_ELEMENTS - 8;
    layout->elements++;
    return !layout->failed;
}

static Clay_SizingAxis sizing(float size, float min) {
    if (size > 0) {
        return (Clay_SizingAxis){ .size.minMax = { size, size }, .type = CLAY__SIZING_TYPE_FIXED };
    }
    return (Clay_SizingAxis){ .size.minMax = { min, 0 },
                              .type        = size == LAYOUT_GROW ? CLAY__SIZING_TYPE_GROW : CLAY__SIZING_TYPE_FIT };
}

void layout_begin(Layout *layout, PanelView *view, float width) {
    static const PanelItem NOTHING = {};
    *view                          = (PanelView){};
    layout->view                   = view;
    layout->elements               = 0;
    layout->failed                 = false;
    Clay_ResetMeasureTextCache(); // Otherwise words of a text that was too long stay for good
    Clay_BeginLayout();
    // The first item stands for the panel as a whole and tells its size
    layout_box(layout,
               &(LayoutBox){ .width      = width,
                             .min_width  = 60,
                             .min_height = LINE_HEIGHT,
                             .padding_x  = PANEL_PADDING,
                             .padding_y  = PANEL_PADDING },
               &NOTHING);
}

void layout_box(Layout *layout, const LayoutBox *box, const PanelItem *item) {
    static const Clay_LayoutAlignmentX ALIGN_X[] = { CLAY_ALIGN_X_LEFT, CLAY_ALIGN_X_CENTER, CLAY_ALIGN_X_RIGHT };
    static const Clay_LayoutAlignmentY ALIGN_Y[] = { CLAY_ALIGN_Y_TOP, CLAY_ALIGN_Y_CENTER, CLAY_ALIGN_Y_BOTTOM };
    if (!has_room(layout)) {
        return;
    }
    uint16_t                x = (uint16_t)box->padding_x, y = (uint16_t)box->padding_y;
    Clay_ElementDeclaration declaration = {
        .layout = { .sizing          = { sizing(box->width, box->min_width), sizing(box->height, box->min_height) },
                    .padding         = { x, x, y, y },
                    .childGap        = (uint16_t)box->gap,
                    .childAlignment  = { ALIGN_X[box->align_x], ALIGN_Y[box->align_y] },
                    .layoutDirection = box->row ? CLAY_LEFT_TO_RIGHT : CLAY_TOP_TO_BOTTOM }
    };
    if (item != nullptr) {
        size_t before = layout->view->count;
        panel_add(layout->view, *item, S(""));
        layout->failed                = layout->failed || layout->view->count == before;
        declaration.custom.customData = (void *)(uintptr_t)(before + 1); // Comes back with the position
    }
    Clay__OpenElement();
    Clay__ConfigureOpenElementPtr(&declaration);
}

void layout_box_end(Layout *layout) {
    if (!layout->failed) {
        Clay__CloseElement();
    }
}

void layout_text(Layout *layout, String text, bool icon, PanelRole role, uint32_t color) {
    // One element per line: Clay 0.14 reads before the start of a text that begins with a line break
    while (text.length > 0 && has_room(layout)) {
        const char *end  = memchr(text.data, '\n', text.length);
        size_t      line = end != nullptr ? (size_t)(end - text.data) : text.length;
        String      part = line > 0 ? str_view(text.data, line) : S(" ");
        // The font and the color are ours to use; they come back with each wrapped line
        Clay__OpenTextElement((Clay_String){ .length = (int32_t)part.length, .chars = part.data },
                              Clay__StoreTextElementConfig((Clay_TextElementConfig){
                                  .textColor  = { (float)(color >> 16 & 255), (float)(color >> 8 & 255),
                                                  (float)(color & 255), (float)(color >> 24) },
                                  .fontId     = icon,
                                  .fontSize   = (uint16_t)(role == PANEL_ACCENT ? PANEL_ON_ACCENT : role),
                                  .lineHeight = (uint16_t)LINE_HEIGHT }));
        line = end != nullptr ? line + 1 : line;
        text = str_view(text.data + line, text.length - line);
    }
}

static void place_text(Layout *layout, const Clay_RenderCommand *command) {
    constexpr float            SLACK = 1; // Rounding must not shorten a text that fits
    const Clay_TextRenderData *text  = &command->renderData.text;
    Clay_Color                 color = text->textColor;
    Clay_BoundingBox           at    = command->boundingBox;
    PanelView                 *view  = layout->view;
    size_t                     count = view->count;
    float                      room  = view->width - PANEL_PADDING / 2 - at.x;
    panel_add(view,
              (PanelItem){ .x          = at.x - SLACK,
                           .y          = at.y,
                           .width      = (at.width < room ? at.width : room) + 2 * SLACK,
                           .height     = at.height,
                           .role       = (PanelRole)text->fontSize,
                           .icon       = text->fontId != 0,
                           .foreground = (uint32_t)color.a << 24 | (uint32_t)color.r << 16 | (uint32_t)color.g << 8 |
                                         (uint32_t)color.b },
              str_view(text->stringContents.chars, (size_t)text->stringContents.length));
    layout->failed = layout->failed || view->count == count;
}

bool layout_end(Layout *layout) {
    if (layout->failed) {
        return false; // The next Clay_BeginLayout starts afresh
    }
    layout_box_end(layout);
    Clay_RenderCommandArray commands = Clay_EndLayout();
    for (int32_t i = 0; i < commands.length && !layout->failed; i++) {
        const Clay_RenderCommand *command = &commands.internalArray[i];
        Clay_BoundingBox          at      = command->boundingBox;
        if (command->commandType == CLAY_RENDER_COMMAND_TYPE_TEXT) {
            if (at.x < layout->view->width - PANEL_PADDING) { // The rest of a row that is too long
                place_text(layout, command);
            }
        } else if (command->commandType == CLAY_RENDER_COMMAND_TYPE_CUSTOM) {
            size_t index = (size_t)(uintptr_t)command->renderData.custom.customData - 1;
            if (index == 0) { // The panel itself, which comes first
                layout->view->width  = at.width;
                layout->view->height = at.height;
            }
            layout->view->items[index].x      = at.x;
            layout->view->items[index].y      = at.y;
            layout->view->items[index].width  = at.width;
            layout->view->items[index].height = at.height;
        }
    }
    return !layout->failed && layout->view->width <= MAX_WIDTH && layout->view->height <= MAX_HEIGHT;
}
