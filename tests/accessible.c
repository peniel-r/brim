#include "platform/accessible.h"
#include "test.h"

#include <uiautomation.h>

#include <string.h>
#include <wchar.h>

// A window with a text, a button, a slider and, in its second half, the other controls, and a client on another thread,
// as a screen reader is

constexpr UINT MESSAGE = WM_APP + 1;

static struct {
    Accessible *accessible;
    int         round; // The second time, the text is gone and the button has another name
    int         used, moved, focused, turned, written;
} g_state;

static void list(HWND, AccessibleParts *parts) {
    memcpy(parts->name, "Test", sizeof("Test"));
    if (g_state.round == 0) {
        accessible_add(parts, (AccessiblePart){ .id = 9, .kind = PART_TEXT, .rect = { 0, 0, 20, 10 } }, S("Text ä"));
    }
    accessible_add(parts, (AccessiblePart){ .id = 1, .kind = PART_BUTTON, .focused = true, .rect = { 20, 0, 40, 10 } },
                   g_state.round == 0 ? S("Button") : S("Renamed"));
    accessible_add(parts, (AccessiblePart){ .id = 2, .kind = PART_SLIDER, .level = 0.3f, .rect = { 40, 0, 60, 10 } },
                   S("Slider"));
    if (g_state.round == 1) {
        static const struct {
            PartKind kind;
            char    *name;
        } CONTROLS[] = { { PART_SWITCH, "Switch" }, { PART_CHECK, "Check" },       { PART_OPTION, "Option" },
                         { PART_CHOICE, "Choice" }, { PART_PROGRESS, "Progress" }, { PART_EDIT, "Edit" } };
        for (int i = 0; i < 6; i++) {
            accessible_add(parts,
                           (AccessiblePart){ .id    = 10 + i,
                                             .kind  = CONTROLS[i].kind,
                                             .on    = i % 2 == 0,
                                             .level = 0.6f,
                                             .value = S("typed ä"),
                                             .rect  = { 0, 10 * i, 60, 10 * i + 10 },
                                             .area  = { 0, 0, 60, 45 } },
                           s(CONTROLS[i].name));
        }
    }
}

static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_GETOBJECT) {
        return accessible_answer(&g_state.accessible, list, MESSAGE, window, wparam, lparam);
    }
    if (message == MESSAGE) {
        g_state.used += wparam == 1 && lparam == ACCESSIBLE_USE;
        g_state.moved += wparam == 2 && lparam == 755;
        g_state.focused += wparam == 1 && lparam == ACCESSIBLE_FOCUS;
        g_state.turned += wparam >= 10 && wparam <= 13 && lparam == ACCESSIBLE_USE;
        g_state.written +=
            wparam == 15 && lparam == ACCESSIBLE_WRITE && StrEq(accessible_written(g_state.accessible), S("new €"));
        return 0;
    }
    if (message == MESSAGE + 1) {
        g_state.round = 1;
        accessible_update(g_state.accessible);
        return 0;
    }
    if (message == MESSAGE + 2) {
        accessible_close(&g_state.accessible);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

static bool is_named(IUIAutomationElement *element, const wchar_t *expected, CONTROLTYPEID expected_type) {
    BSTR          name = nullptr;
    CONTROLTYPEID type = 0;
    bool same = SUCCEEDED(element->lpVtbl->get_CurrentName(element, &name)) && name != nullptr &&
                wcscmp(name, expected) == 0 && SUCCEEDED(element->lpVtbl->get_CurrentControlType(element, &type)) &&
                type == expected_type;
    SysFreeString(name);
    return same;
}

static IUIAutomationElementArray *children(IUIAutomation *client, IUIAutomationElement *root, int expected) {
    IUIAutomationCondition    *all   = nullptr;
    IUIAutomationElementArray *found = nullptr;
    int                        count = 0;
    CHECK(SUCCEEDED(client->lpVtbl->CreateTrueCondition(client, &all)));
    CHECK(SUCCEEDED(root->lpVtbl->FindAll(root, TreeScope_Children, all, &found)) && found != nullptr);
    CHECK(SUCCEEDED(found->lpVtbl->get_Length(found, &count)) && count == expected);
    all->lpVtbl->Release(all);
    return found;
}

static IUIAutomationElement *child(IUIAutomationElementArray *array, int index) {
    IUIAutomationElement *element = nullptr;
    CHECK(SUCCEEDED(array->lpVtbl->GetElement(array, index, &element)) && element != nullptr);
    return element;
}

// Each control offers what screen readers expect of its kind
static void check_controls(IUIAutomationElementArray *parts) {
    static const CONTROLTYPEID  TYPES[] = { UIA_ButtonControlTypeId,      UIA_CheckBoxControlTypeId,
                                            UIA_RadioButtonControlTypeId, UIA_ComboBoxControlTypeId,
                                            UIA_ProgressBarControlTypeId, UIA_EditControlTypeId };
    static const wchar_t *const NAMES[] = { L"Switch", L"Check", L"Option", L"Choice", L"Progress", L"Edit" };
    static const GUID     TOGGLE = { 0x94cf8058, 0x9b8d, 0x4ab9, { 0x8b, 0xfd, 0x4c, 0xd0, 0xa3, 0x3c, 0x8c, 0x70 } };
    static const GUID     VALUE  = { 0xa94cd8b1, 0x0844, 0x4cd6, { 0x9d, 0x2d, 0x64, 0x05, 0x37, 0xab, 0x39, 0xe9 } };
    static const GUID     OPTION = { 0xa8efa66a, 0x0fda, 0x421a, { 0x91, 0x94, 0x38, 0x02, 0x1f, 0x35, 0x78, 0xea } };
    static const GUID     CHOICE = { 0x619be086, 0x1f4e, 0x4ee4, { 0xba, 0xfa, 0x21, 0x01, 0x28, 0x73, 0x87, 0x30 } };
    static const GUID     RANGE  = { 0x59213f4f, 0x7346, 0x49e5, { 0xb1, 0x20, 0x80, 0x55, 0x59, 0x87, 0xa1, 0x48 } };
    IUIAutomationElement *items[6];
    for (int i = 0; i < 6; i++) {
        items[i] = child(parts, 2 + i);
        CHECK(is_named(items[i], NAMES[i], TYPES[i]));
        BOOL hidden = FALSE;
        CHECK(SUCCEEDED(items[i]->lpVtbl->get_CurrentIsOffscreen(items[i], &hidden)) && hidden == (i == 5));
    }
    RECT rect = {};
    CHECK(SUCCEEDED(items[4]->lpVtbl->get_CurrentBoundingRectangle(items[4], &rect)) && rect.bottom - rect.top == 5);

    for (int i = 0; i < 2; i++) {
        IUIAutomationTogglePattern *toggle = nullptr;
        enum ToggleState            state  = ToggleState_Indeterminate;
        CHECK(SUCCEEDED(
                  items[i]->lpVtbl->GetCurrentPatternAs(items[i], UIA_TogglePatternId, &TOGGLE, (void **)&toggle)) &&
              toggle != nullptr);
        CHECK(SUCCEEDED(toggle->lpVtbl->get_CurrentToggleState(toggle, &state)) &&
              state == (i == 0 ? ToggleState_On : ToggleState_Off) && SUCCEEDED(toggle->lpVtbl->Toggle(toggle)));
        toggle->lpVtbl->Release(toggle);
    }
    IUIAutomationSelectionItemPattern *option = nullptr;
    BOOL                               on     = FALSE;
    CHECK(SUCCEEDED(
              items[2]->lpVtbl->GetCurrentPatternAs(items[2], UIA_SelectionItemPatternId, &OPTION, (void **)&option)) &&
          option != nullptr);
    CHECK(SUCCEEDED(option->lpVtbl->get_CurrentIsSelected(option, &on)) && on &&
          SUCCEEDED(option->lpVtbl->Select(option)));
    option->lpVtbl->Release(option);

    IUIAutomationExpandCollapsePattern *choice = nullptr;
    enum ExpandCollapseState            state  = ExpandCollapseState_Expanded;
    CHECK(SUCCEEDED(items[3]->lpVtbl->GetCurrentPatternAs(items[3], UIA_ExpandCollapsePatternId, &CHOICE,
                                                          (void **)&choice)) &&
          choice != nullptr);
    CHECK(SUCCEEDED(choice->lpVtbl->get_CurrentExpandCollapseState(choice, &state)) &&
          state == ExpandCollapseState_Collapsed);
    CHECK(SUCCEEDED(choice->lpVtbl->Expand(choice)) &&
          SUCCEEDED(choice->lpVtbl->Collapse(choice))); // The second is so already
    choice->lpVtbl->Release(choice);

    IUIAutomationRangeValuePattern *range     = nullptr;
    BOOL                            read_only = FALSE;
    CHECK(
        SUCCEEDED(items[4]->lpVtbl->GetCurrentPatternAs(items[4], UIA_RangeValuePatternId, &RANGE, (void **)&range)) &&
        range != nullptr);
    CHECK(SUCCEEDED(range->lpVtbl->get_CurrentIsReadOnly(range, &read_only)) && read_only &&
          FAILED(range->lpVtbl->SetValue(range, 5)));
    range->lpVtbl->Release(range);

    IUIAutomationValuePattern *edit = nullptr;
    BSTR                       text = nullptr, wanted = SysAllocString(L"new \u20ac");
    CHECK(SUCCEEDED(items[5]->lpVtbl->GetCurrentPatternAs(items[5], UIA_ValuePatternId, &VALUE, (void **)&edit)) &&
          edit != nullptr);
    CHECK(SUCCEEDED(edit->lpVtbl->get_CurrentValue(edit, &text)) && text != nullptr &&
          wcscmp(text, L"typed \u00e4") == 0);
    CHECK(SUCCEEDED(edit->lpVtbl->SetValue(edit, wanted)));
    SysFreeString(text);
    SysFreeString(wanted);
    edit->lpVtbl->Release(edit);
    for (int i = 0; i < 6; i++) {
        items[i]->lpVtbl->Release(items[i]);
    }
}

static DWORD WINAPI run_client(void *data) {
    static const GUID     CLIENT = { 0xff48dba4, 0x60ef, 0x4201, { 0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e } };
    static const GUID     ID     = { 0x30cbe57d, 0xd9d0, 0x452a, { 0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee } };
    static const GUID     INVOKE = { 0xfb377fbe, 0x8ea6, 0x46d5, { 0x9c, 0x73, 0x64, 0x99, 0x64, 0x2d, 0x30, 0x59 } };
    static const GUID     RANGE  = { 0x59213f4f, 0x7346, 0x49e5, { 0xb1, 0x20, 0x80, 0x55, 0x59, 0x87, 0xa1, 0x48 } };
    HWND                  window = data;
    IUIAutomation        *client = nullptr;
    IUIAutomationElement *root   = nullptr;
    IUIAutomationInvokePattern     *invoke = nullptr;
    IUIAutomationRangeValuePattern *range  = nullptr;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)));
    CHECK(SUCCEEDED(CoCreateInstance(&CLIENT, nullptr, CLSCTX_INPROC_SERVER, &ID, (void **)&client)));
    CHECK(SUCCEEDED(client->lpVtbl->ElementFromHandle(client, window, &root)) && root != nullptr);
    CHECK(is_named(root, L"Test", UIA_PaneControlTypeId));

    IUIAutomationElementArray *parts = children(client, root, 3);
    IUIAutomationElement      *text = child(parts, 0), *button = child(parts, 1), *slider = child(parts, 2);
    RECT                       rect   = {};
    POINT                      corner = { 20, 0 };
    CHECK(is_named(text, L"Text \u00e4", UIA_TextControlTypeId));
    CHECK(is_named(button, L"Button", UIA_ButtonControlTypeId) && is_named(slider, L"Slider", UIA_SliderControlTypeId));
    ClientToScreen(window, &corner);
    CHECK(SUCCEEDED(button->lpVtbl->get_CurrentBoundingRectangle(button, &rect)));
    CHECK(rect.left == corner.x && rect.top == corner.y && rect.right == corner.x + 20 && rect.bottom == corner.y + 10);

    CHECK(FAILED(text->lpVtbl->GetCurrentPatternAs(text, UIA_InvokePatternId, &INVOKE, (void **)&invoke)) ||
          invoke == nullptr);
    CHECK(SUCCEEDED(button->lpVtbl->GetCurrentPatternAs(button, UIA_InvokePatternId, &INVOKE, (void **)&invoke)) &&
          invoke != nullptr && SUCCEEDED(invoke->lpVtbl->Invoke(invoke)));
    CHECK(SUCCEEDED(slider->lpVtbl->GetCurrentPatternAs(slider, UIA_RangeValuePatternId, &RANGE, (void **)&range)) &&
          range != nullptr);
    double value   = 0;
    BOOL   enabled = FALSE;
    CHECK(SUCCEEDED(slider->lpVtbl->get_CurrentIsEnabled(slider, &enabled)) && enabled);
    CHECK(SUCCEEDED(range->lpVtbl->get_CurrentValue(range, &value)) && value == 30);
    CHECK(SUCCEEDED(range->lpVtbl->SetValue(range, 75.5)) && FAILED(range->lpVtbl->SetValue(range, 101)));
    button->lpVtbl->SetFocus(button);

    SendMessageW(window, MESSAGE + 1, 0, 0);
    CHECK(is_named(button, L"Renamed", UIA_ButtonControlTypeId)); // Still the same button
    BSTR name = nullptr;
    CHECK(FAILED(text->lpVtbl->get_CurrentName(text, &name)));
    IUIAutomationElementArray *left = children(client, root, 8);
    check_controls(left);
    left->lpVtbl->Release(left);

    SendMessageW(window, MESSAGE + 2, 0, 0);
    CHECK(FAILED(button->lpVtbl->get_CurrentName(button, &name)) && FAILED(invoke->lpVtbl->Invoke(invoke)));
    range->lpVtbl->Release(range);
    invoke->lpVtbl->Release(invoke);
    text->lpVtbl->Release(text);
    button->lpVtbl->Release(button);
    slider->lpVtbl->Release(slider);
    parts->lpVtbl->Release(parts);
    root->lpVtbl->Release(root);
    client->lpVtbl->Release(client);
    CoUninitialize();
    return 0;
}

static void test_limits(void) {
    static AccessibleParts parts;
    static char            name[1000];
    memset(name, 'x', sizeof(name));
    for (size_t i = 0; i < ACCESSIBLE_MAX_PARTS + 5; i++) {
        accessible_add(&parts, (AccessiblePart){ .id = (int)i + 1 }, str_view(name, sizeof(name)));
    }
    CHECK(parts.count == ACCESSIBLE_MAX_PARTS && strlen(parts.items[0].name) == sizeof(parts.items[0].name) - 1);
    parts = (AccessibleParts){};
    accessible_add(&parts, (AccessiblePart){ .id = 3, .rect = { 50, 40, 90, 70 } }, S("")); // Right in the second row
    accessible_add(&parts, (AccessiblePart){ .id = 1, .rect = { 0, 0, 90, 30 } }, S(""));
    accessible_add(&parts, (AccessiblePart){ .id = 4, .rect = { 0, 80, 90, 90 } }, S(""));
    accessible_add(&parts, (AccessiblePart){ .id = 2, .rect = { 0, 45, 40, 65 } }, S("")); // Lower, but in the same row
    accessible_sort(&parts);
    for (int i = 0; i < 4; i++) {
        CHECK(parts.items[i].id == i + 1);
    }
    parts = (AccessibleParts){};
    accessible_add(&parts, (AccessiblePart){ .id = 4, .rect = { 0, 40, 90, 60 } }, S(""));
    RECT area = { 0, 20, 90, 40 };
    accessible_add(&parts, (AccessiblePart){ .id = 3, .rect = { 0, 50, 90, 70 }, .area = area }, S("")); // Hidden
    accessible_add(&parts, (AccessiblePart){ .id = 2, .rect = { 0, 20, 90, 40 }, .area = area }, S(""));
    accessible_add(&parts, (AccessiblePart){ .id = 1, .rect = { 0, 0, 90, 20 } }, S(""));
    accessible_sort(&parts);
    for (int i = 0; i < 4; i++) {
        CHECK(parts.items[i].id == i + 1);
    }
    accessible_update(nullptr);
    accessible_announce(nullptr, S("x"));
    accessible_close(&(Accessible *){ nullptr });
}

void test_accessible(void) {
    test_limits();
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    WNDCLASSW class = { .lpfnWndProc   = proc,
                        .hInstance     = GetModuleHandleW(nullptr),
                        .lpszClassName = L"BrimTestAccessible" };
    CHECK(RegisterClassW(&class));
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, class.lpszClassName, L"", WS_POPUP, 5, 5, 60, 10,
                                  nullptr, nullptr, class.hInstance, nullptr);
    CHECK(window != nullptr);
    HANDLE    client = CreateThread(nullptr, 0, run_client, window, 0, nullptr);
    ULONGLONG limit  = GetTickCount64() + 30000;
    CHECK(client != nullptr);
    while (MsgWaitForMultipleObjects(1, &client, FALSE, 1000, QS_ALLINPUT) != WAIT_OBJECT_0) {
        MSG message;
        CHECK(GetTickCount64() < limit);
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageW(&message);
        }
    }
    CloseHandle(client);
    CHECK(g_state.used == 1 && g_state.moved == 1 && g_state.focused == 1);
    CHECK(g_state.turned == 4 && g_state.written == 1);
    CHECK(g_state.accessible == nullptr);
    DestroyWindow(window);
    CoUninitialize();
}
