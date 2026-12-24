#include "platform/accessible.h"

#include <uiautomation.h>

#include <stdlib.h>
#include <string.h>

// The window itself or one of its parts. It looks its part up each time, because the part may be gone.
typedef struct {
    IRawElementProviderSimple       simple;
    IRawElementProviderFragment     fragment;
    IRawElementProviderFragmentRoot root;   // Only of the window
    IInvokeProvider                 invoke; // Only of a button
    IRangeValueProvider             range;  // Only of a slider
    volatile LONG                   references;
    Accessible                     *owner;
    int                             id; // 0: the window
} Element;

struct Accessible {
    volatile LONG    references; // One of its own and one for each element
    HWND             window;     // nullptr once it is closed
    AccessibleList   list;
    UINT             message;
    Element         *root;             // nullptr once it is closed
    AccessibleParts *parts, *previous; // As of the last update and the one before; nullptr after closing
    bool             updating;
};

// Loaded on first use: the library would take memory from everyone else
static struct {
    HMODULE                                         library;
    typeof(UiaReturnRawElementProvider)            *answer;
    typeof(UiaHostProviderFromHwnd)                *host;
    typeof(UiaClientsAreListening)                 *listening;
    typeof(UiaRaiseAutomationEvent)                *raise;
    typeof(UiaRaiseAutomationPropertyChangedEvent) *raise_property;
    typeof(UiaRaiseStructureChangedEvent)          *raise_structure;
    typeof(UiaDisconnectProvider)                  *disconnect;
    typeof(UiaRaiseNotificationEvent)              *notify; // nullptr before Windows 10 1709
} g_uia;

static bool load_library(void) {
    if (g_uia.library != nullptr) {
        return g_uia.disconnect != nullptr;
    }
    HMODULE library = LoadLibraryExW(L"uiautomationcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (library == nullptr) {
        return false;
    }
#define LOAD(name) (typeof(name) *)(void (*)(void))GetProcAddress(library, #name)
    g_uia.library         = library;
    g_uia.answer          = LOAD(UiaReturnRawElementProvider);
    g_uia.host            = LOAD(UiaHostProviderFromHwnd);
    g_uia.listening       = LOAD(UiaClientsAreListening);
    g_uia.raise           = LOAD(UiaRaiseAutomationEvent);
    g_uia.raise_property  = LOAD(UiaRaiseAutomationPropertyChangedEvent);
    g_uia.raise_structure = LOAD(UiaRaiseStructureChangedEvent);
    g_uia.disconnect      = LOAD(UiaDisconnectProvider); // The newest one that has to be there
    g_uia.notify          = LOAD(UiaRaiseNotificationEvent);
#undef LOAD
    return g_uia.disconnect != nullptr;
}

void accessible_add(AccessibleParts *parts, AccessiblePart part, String name) {
    if (parts->count < ACCESSIBLE_MAX_PARTS) {
        name = str_clip(name, sizeof(part.name) - 1);
        if (name.length > 0) {
            memcpy(part.name, name.data, name.length);
        }
        part.name[name.length]       = '\0';
        parts->items[parts->count++] = part;
    }
}

// Whether `a` is read after `b`: it is further down, or in the same row and further right
static bool comes_after(const RECT *a, const RECT *b) {
    constexpr LONG SAME_ROW = 6;
    LONG           below    = (a->top + a->bottom - b->top - b->bottom) / 2;
    return below >= SAME_ROW || (below > -SAME_ROW && a->left > b->left);
}

void accessible_sort(AccessibleParts *parts) {
    for (size_t i = 1; i < parts->count; i++) {
        AccessiblePart part = parts->items[i];
        size_t         at   = i;
        for (; at > 0 && comes_after(&parts->items[at - 1].rect, &part.rect); at--) {
            parts->items[at] = parts->items[at - 1];
        }
        parts->items[at] = part;
    }
}

// Lifetime

static void free_parts(Accessible *accessible) {
    free(accessible->parts);
    free(accessible->previous);
    accessible->parts    = nullptr;
    accessible->previous = nullptr;
}

static void release_owner(Accessible *accessible) {
    if (InterlockedDecrement(&accessible->references) == 0) {
        free_parts(accessible);
        free(accessible);
    }
}

static ULONG add_reference(Element *element) {
    return (ULONG)InterlockedIncrement(&element->references);
}

static ULONG release(Element *element) {
    LONG left = InterlockedDecrement(&element->references);
    if (left == 0) {
        release_owner(element->owner);
        free(element);
    }
    return (ULONG)left;
}

static Element *element_create(Accessible *owner, int id);

static const AccessiblePart *find_part(const AccessibleParts *parts, int id) {
    for (size_t i = 0; i < parts->count; i++) {
        if (parts->items[i].id == id) {
            return &parts->items[i];
        }
    }
    return nullptr;
}

static const AccessiblePart *part_of(const Element *element) { // nullptr for the window and what is gone
    const Accessible *owner = element->owner;
    return element->id != 0 && owner->window != nullptr ? find_part(owner->parts, element->id) : nullptr;
}

static bool is_gone(const Element *element) {
    return element->owner->window == nullptr || (element->id != 0 && part_of(element) == nullptr);
}

static bool is_kind(const Element *element, PartKind kind) {
    const AccessiblePart *part = part_of(element);
    return part != nullptr && part->kind == kind;
}

static HRESULT query(Element *element, REFIID id, void **out) {
    static const GUID UNKNOWN  = { 0x00000000, 0x0000, 0x0000, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
    static const GUID SIMPLE   = { 0xd6dd68d1, 0x86fd, 0x4332, { 0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c } };
    static const GUID FRAGMENT = { 0xf7063da8, 0x8359, 0x439c, { 0x92, 0x97, 0xbb, 0xc5, 0x29, 0x9a, 0x7d, 0x87 } };
    static const GUID ROOT     = { 0x620ce2a5, 0xab8f, 0x40a9, { 0x86, 0xcb, 0xde, 0x3c, 0x75, 0x59, 0x9b, 0x58 } };
    static const GUID INVOKE   = { 0x54fcb24b, 0xe18e, 0x47a2, { 0xb4, 0xd3, 0xec, 0xcb, 0xe7, 0x75, 0x99, 0xa2 } };
    static const GUID RANGE    = { 0x36dc7aef, 0x33e6, 0x4691, { 0xaf, 0xe1, 0x2b, 0xe7, 0x27, 0x4b, 0x3d, 0x33 } };
    *out                       = nullptr;
    if (IsEqualGUID(id, &UNKNOWN) || IsEqualGUID(id, &SIMPLE)) {
        *out = &element->simple;
    } else if (IsEqualGUID(id, &FRAGMENT)) {
        *out = &element->fragment;
    } else if (IsEqualGUID(id, &ROOT) && element->id == 0) {
        *out = &element->root;
    } else if (IsEqualGUID(id, &INVOKE) && is_kind(element, PART_BUTTON)) {
        *out = &element->invoke;
    } else if (IsEqualGUID(id, &RANGE) && is_kind(element, PART_SLIDER)) {
        *out = &element->range;
    } else {
        return E_NOINTERFACE;
    }
    add_reference(element);
    return S_OK;
}

// The element that an interface belongs to
#define ELEMENT(this, member) ((Element *)((char *)(this) - offsetof(Element, member)))

#define UNKNOWN(Interface, member)                                                                                     \
    static HRESULT STDMETHODCALLTYPE member##_query(Interface *this, REFIID id, void **out) {                          \
        return query(ELEMENT(this, member), id, out);                                                                  \
    }                                                                                                                  \
    static ULONG STDMETHODCALLTYPE member##_add(Interface *this) {                                                     \
        return add_reference(ELEMENT(this, member));                                                                   \
    }                                                                                                                  \
    static ULONG STDMETHODCALLTYPE member##_release(Interface *this) {                                                 \
        return release(ELEMENT(this, member));                                                                         \
    }

UNKNOWN(IRawElementProviderSimple, simple)
UNKNOWN(IRawElementProviderFragment, fragment)
UNKNOWN(IRawElementProviderFragmentRoot, root)
UNKNOWN(IInvokeProvider, invoke)
UNKNOWN(IRangeValueProvider, range)

// What an element is

static BSTR to_bstr(String text) {
    wchar_t wide[sizeof(((AccessiblePart *)nullptr)->name)];
    text       = str_clip(text, sizeof(wide) / sizeof(wide[0]) - 1); // Never needs more units than bytes
    int length = text.length > 0 ? MultiByteToWideChar(CP_UTF8, 0, text.data, (int)text.length, wide,
                                                       (int)(sizeof(wide) / sizeof(wide[0])))
                                 : 0;
    return SysAllocStringLen(wide, (UINT)length);
}

static VARIANT name_variant(const char *name) {
    VARIANT value  = {};
    V_VT(&value)   = VT_BSTR;
    V_BSTR(&value) = to_bstr(s((char *)name));
    return value;
}

static VARIANT number_variant(double number) {
    VARIANT value = {};
    V_VT(&value)  = VT_R8;
    V_R8(&value)  = number;
    return value;
}

static double percent(float level) {
    return (double)(int)(level * 100 + 0.5f);
}

static HRESULT STDMETHODCALLTYPE simple_options(IRawElementProviderSimple *, enum ProviderOptions *out) {
    *out = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading; // Calls arrive on our thread
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE simple_pattern(IRawElementProviderSimple *this, PATTERNID pattern, IUnknown **out) {
    Element *element = ELEMENT(this, simple);
    *out             = nullptr;
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (pattern == UIA_InvokePatternId && is_kind(element, PART_BUTTON)) {
        *out = (IUnknown *)&element->invoke;
    } else if (pattern == UIA_RangeValuePatternId && is_kind(element, PART_SLIDER)) {
        *out = (IUnknown *)&element->range;
    }
    if (*out != nullptr) {
        add_reference(element);
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE simple_property(IRawElementProviderSimple *this, PROPERTYID property, VARIANT *out) {
    static const LONG     KINDS[] = { [PART_TEXT]   = UIA_TextControlTypeId,
                                      [PART_BUTTON] = UIA_ButtonControlTypeId,
                                      [PART_SLIDER] = UIA_SliderControlTypeId };
    const Element        *element = ELEMENT(this, simple);
    const Accessible     *owner   = element->owner;
    const AccessiblePart *part    = part_of(element);
    bool                  answer  = false;
    *out                          = (VARIANT){}; // Means that there is nothing to say
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    switch (property) {
        case UIA_ControlTypePropertyId:
            V_VT(out) = VT_I4;
            V_I4(out) = part != nullptr         ? KINDS[part->kind]
                        : owner->parts->toolbar ? UIA_ToolBarControlTypeId
                                                : UIA_PaneControlTypeId;
            return S_OK;
        case UIA_NamePropertyId:
            *out = name_variant(part != nullptr ? part->name : owner->parts->name);
            return S_OK;
        case UIA_IsEnabledPropertyId:
            answer = true;
            break;
        case UIA_IsKeyboardFocusablePropertyId:
            answer = part == nullptr || part->kind != PART_TEXT || owner->parts->toolbar;
            break;
        case UIA_HasKeyboardFocusPropertyId: {
            bool in_part = false;
            for (size_t i = 0; i < owner->parts->count; i++) {
                in_part = in_part || owner->parts->items[i].focused;
            }
            answer = GetFocus() == owner->window && (part != nullptr ? part->focused : !in_part);
            break;
        }
        case UIA_IsDialogPropertyId:
            answer = part == nullptr && !owner->parts->toolbar;
            break;
        default:
            return S_OK;
    }
    V_VT(out)   = VT_BOOL;
    V_BOOL(out) = answer ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE simple_host(IRawElementProviderSimple *this, IRawElementProviderSimple **out) {
    const Element *element = ELEMENT(this, simple);
    *out                   = nullptr;
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    return element->id == 0 ? g_uia.host(element->owner->window, out) : S_OK;
}

// Where it is

static HRESULT give_part(Accessible *owner, int id, IRawElementProviderFragment **out) {
    Element *element = element_create(owner, id);
    *out             = element != nullptr ? &element->fragment : nullptr;
    return element != nullptr ? S_OK : E_OUTOFMEMORY;
}

static HRESULT give_root(const Accessible *owner, IRawElementProviderFragment **out) {
    add_reference(owner->root);
    *out = &owner->root->fragment;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE fragment_navigate(IRawElementProviderFragment *this, enum NavigateDirection direction,
                                                   IRawElementProviderFragment **out) {
    const Element         *element = ELEMENT(this, fragment);
    const AccessibleParts *parts   = element->owner->parts;
    size_t                 index   = SIZE_MAX; // SIZE_MAX: nothing is there
    *out                           = nullptr;
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (element->id == 0) {
        index = direction == NavigateDirection_FirstChild  ? 0
                : direction == NavigateDirection_LastChild ? parts->count - 1 // SIZE_MAX without parts
                                                           : SIZE_MAX;
    } else if (direction == NavigateDirection_Parent) {
        return give_root(element->owner, out);
    } else {
        size_t here = (size_t)(part_of(element) - parts->items);
        index       = direction == NavigateDirection_NextSibling       ? here + 1
                      : direction == NavigateDirection_PreviousSibling ? here - 1 // SIZE_MAX before the first
                                                                       : SIZE_MAX;
    }
    return index < parts->count ? give_part(element->owner, parts->items[index].id, out) : S_OK;
}

static HRESULT STDMETHODCALLTYPE fragment_id(IRawElementProviderFragment *this, SAFEARRAY **out) {
    const Element *element = ELEMENT(this, fragment);
    int            ids[]   = { UiaAppendRuntimeId, element->id };
    *out                   = nullptr;
    if (element->id == 0) {
        return S_OK; // Windows knows that of a window
    }
    SAFEARRAY *array = SafeArrayCreateVector(VT_I4, 0, 2);
    if (array == nullptr) {
        return E_OUTOFMEMORY;
    }
    for (LONG i = 0; i < 2; i++) {
        SafeArrayPutElement(array, &i, &ids[i]);
    }
    *out = array;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE fragment_rect(IRawElementProviderFragment *this, struct UiaRect *out) {
    const Element *element = ELEMENT(this, fragment);
    *out                   = (struct UiaRect){};
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (element->id != 0) { // Windows knows that of a window
        RECT  rect   = part_of(element)->rect;
        POINT corner = { rect.left, rect.top };
        ClientToScreen(element->owner->window, &corner);
        *out = (struct UiaRect){ corner.x, corner.y, rect.right - rect.left, rect.bottom - rect.top };
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE fragment_embedded(IRawElementProviderFragment *, SAFEARRAY **out) {
    *out = nullptr;
    return S_OK;
}

// The window acts later, because the screen reader must not wait for it
static HRESULT ask(const Element *element, LPARAM what) {
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    PostMessageW(element->owner->window, element->owner->message, (WPARAM)element->id, what);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE fragment_focus(IRawElementProviderFragment *this) {
    return ask(ELEMENT(this, fragment), ACCESSIBLE_FOCUS);
}

static HRESULT STDMETHODCALLTYPE fragment_root(IRawElementProviderFragment      *this,
                                               IRawElementProviderFragmentRoot **out) {
    const Element *element = ELEMENT(this, fragment);
    *out                   = nullptr;
    if (element->owner->root == nullptr) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    add_reference(element->owner->root);
    *out = &element->owner->root->root;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE root_at(IRawElementProviderFragmentRoot *this, double x, double y,
                                         IRawElementProviderFragment **out) {
    const Element         *element = ELEMENT(this, root);
    const AccessibleParts *parts   = element->owner->parts;
    POINT                  at      = { (LONG)x, (LONG)y };
    *out                           = nullptr;
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    ScreenToClient(element->owner->window, &at);
    for (size_t i = 0; i < parts->count; i++) {
        if (PtInRect(&parts->items[i].rect, at)) {
            return give_part(element->owner, parts->items[i].id, out);
        }
    }
    return give_root(element->owner, out);
}

static HRESULT STDMETHODCALLTYPE root_focus(IRawElementProviderFragmentRoot *this, IRawElementProviderFragment **out) {
    const Element         *element = ELEMENT(this, root);
    const AccessibleParts *parts   = element->owner->parts;
    *out                           = nullptr;
    if (is_gone(element)) {
        return (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
    }
    for (size_t i = 0; i < parts->count; i++) {
        if (parts->items[i].focused) {
            return give_part(element->owner, parts->items[i].id, out);
        }
    }
    return S_OK; // The window itself
}

// What can be done with it

static HRESULT STDMETHODCALLTYPE invoke_use(IInvokeProvider *this) {
    return ask(ELEMENT(this, invoke), ACCESSIBLE_USE);
}

static HRESULT STDMETHODCALLTYPE range_set(IRangeValueProvider *this, double value) {
    return value >= 0 && value <= 100 ? ask(ELEMENT(this, range), (LPARAM)(value * 10 + 0.5)) : E_INVALIDARG;
}

static HRESULT STDMETHODCALLTYPE range_get(IRangeValueProvider *this, double *out) {
    const AccessiblePart *part = part_of(ELEMENT(this, range));
    *out                       = part != nullptr ? percent(part->level) : 0;
    return part != nullptr ? S_OK : (HRESULT)UIA_E_ELEMENTNOTAVAILABLE;
}

static HRESULT STDMETHODCALLTYPE range_read_only(IRangeValueProvider *, WINBOOL *out) {
    *out = FALSE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE range_maximum(IRangeValueProvider *, double *out) {
    *out = 100;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE range_minimum(IRangeValueProvider *, double *out) {
    *out = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE range_large(IRangeValueProvider *, double *out) {
    *out = 10;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE range_small(IRangeValueProvider *, double *out) {
    *out = 5;
    return S_OK;
}

static Element *element_create(Accessible *owner, int id) {
    static IRawElementProviderSimpleVtbl   SIMPLE   = { simple_query,   simple_add,      simple_release, simple_options,
                                                        simple_pattern, simple_property, simple_host };
    static IRawElementProviderFragmentVtbl FRAGMENT = { fragment_query,    fragment_add,   fragment_release,
                                                        fragment_navigate, fragment_id,    fragment_rect,
                                                        fragment_embedded, fragment_focus, fragment_root };
    static IRawElementProviderFragmentRootVtbl ROOT = { root_query, root_add, root_release, root_at, root_focus };
    static IInvokeProviderVtbl                 INVOKE = { invoke_query, invoke_add, invoke_release, invoke_use };
    static IRangeValueProviderVtbl RANGE = { range_query,     range_add,     range_release, range_set,   range_get,
                                             range_read_only, range_maximum, range_minimum, range_large, range_small };
    Element                       *element = calloc(1, sizeof(Element));
    if (element != nullptr) {
        *element = (Element){ .simple     = { &SIMPLE },
                              .fragment   = { &FRAGMENT },
                              .root       = { &ROOT },
                              .invoke     = { &INVOKE },
                              .range      = { &RANGE },
                              .references = 1,
                              .owner      = owner,
                              .id         = id };
        InterlockedIncrement(&owner->references);
    }
    return element;
}

// The window's side

static Accessible *create(AccessibleList list, UINT message, HWND window) {
    Accessible *accessible = calloc(1, sizeof(Accessible));
    if (accessible == nullptr) {
        return nullptr;
    }
    *accessible = (Accessible){ .references = 1,
                                .window     = window,
                                .list       = list,
                                .message    = message,
                                .parts      = calloc(1, sizeof(AccessibleParts)),
                                .previous   = calloc(1, sizeof(AccessibleParts)) };
    if (accessible->parts != nullptr && accessible->previous != nullptr) {
        accessible->root = element_create(accessible, 0);
    }
    if (accessible->root == nullptr) {
        release_owner(accessible);
        return nullptr;
    }
    list(window, accessible->parts);
    return accessible;
}

LRESULT accessible_answer(Accessible **accessible, AccessibleList list, UINT message, HWND window, WPARAM wparam,
                          LPARAM lparam) {
    if ((DWORD)lparam == (DWORD)UiaRootObjectId && load_library()) {
        if (*accessible == nullptr) {
            *accessible = create(list, message, window);
        }
        if (*accessible != nullptr) {
            return g_uia.answer(window, wparam, lparam, &(*accessible)->root->simple);
        }
    }
    return DefWindowProcW(window, WM_GETOBJECT, wparam, lparam);
}

static void raise_changes(Accessible *accessible, const AccessiblePart *old, const AccessiblePart *part) {
    bool renamed = old != nullptr && strcmp(old->name, part->name) != 0;
    bool moved   = old != nullptr && part->kind == PART_SLIDER && percent(old->level) != percent(part->level);
    bool focused = part->focused && (old == nullptr || !old->focused);
    if (!renamed && !moved && !focused) {
        return;
    }
    Element *element = element_create(accessible, part->id);
    if (element == nullptr) {
        return;
    }
    if (renamed) {
        VARIANT before = name_variant(old->name), after = name_variant(part->name);
        g_uia.raise_property(&element->simple, UIA_NamePropertyId, before, after);
        VariantClear(&before);
        VariantClear(&after);
    }
    if (moved) {
        g_uia.raise_property(&element->simple, UIA_RangeValueValuePropertyId, number_variant(percent(old->level)),
                             number_variant(percent(part->level)));
    }
    if (focused) {
        g_uia.raise(&element->simple, UIA_AutomationFocusChangedEventId);
    }
    release(element);
}

static bool same_parts(const AccessibleParts *a, const AccessibleParts *b) {
    bool same = a->count == b->count;
    for (size_t i = 0; same && i < a->count; i++) {
        same = a->items[i].id == b->items[i].id && a->items[i].kind == b->items[i].kind;
    }
    return same;
}

void accessible_update(Accessible *accessible) {
    if (accessible == nullptr || accessible->updating) {
        return;
    }
    AccessibleParts *parts = accessible->previous;
    accessible->previous   = accessible->parts;
    accessible->parts      = parts;
    *parts                 = (AccessibleParts){};
    accessible->list(accessible->window, parts);
    if (!g_uia.listening()) {
        return;
    }
    // Windows may hand us messages meanwhile, even one that closes this
    InterlockedIncrement(&accessible->references);
    accessible->updating = true;
    if (!same_parts(accessible->previous, parts)) {
        g_uia.raise_structure(&accessible->root->simple, StructureChangeType_ChildrenInvalidated, nullptr, 0);
    }
    for (size_t i = 0; accessible->window != nullptr && i < parts->count; i++) {
        raise_changes(accessible, find_part(accessible->previous, parts->items[i].id), &parts->items[i]);
    }
    accessible->updating = false;
    if (accessible->window == nullptr) {
        free_parts(accessible);
    }
    release_owner(accessible);
}

void accessible_announce(Accessible *accessible, String text) {
    if (accessible != nullptr && g_uia.notify != nullptr && g_uia.listening()) {
        BSTR message = to_bstr(text), activity = to_bstr(S("message"));
        g_uia.notify(&accessible->root->simple, NotificationKind_Other, NotificationProcessing_ImportantMostRecent,
                     message, activity);
        SysFreeString(message);
        SysFreeString(activity);
    }
}

void accessible_close(Accessible **slot) {
    Accessible *accessible = *slot;
    if (accessible != nullptr) {
        Element *root      = accessible->root;
        *slot              = nullptr;
        accessible->window = nullptr;
        accessible->root   = nullptr;
        g_uia.disconnect(&root->simple); // Screen readers let go of it
        release(root);
        if (!accessible->updating) {
            free_parts(accessible); // Now, because a screen reader may keep its elements for long
        }
        release_owner(accessible);
    }
}
