#include "script/runtime.h"

#include "base/log.h"
#include "platform/curl.h"
#include "platform/file.h"
#include "platform/task.h"
#include "script/services.h"

#include "lauxlib.h"
#include "lualib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

constexpr uint32_t BUDGET_MS          = 50;
constexpr uint32_t MODULE_BUDGET_MS   = 500;
constexpr size_t   MAX_TIMERS         = 64;
constexpr size_t   MAX_HANDLERS       = 64;
constexpr size_t   MAX_JOBS           = 16;
constexpr size_t   MAX_REFRESH        = 16;
constexpr size_t   NAME_CAP           = 64;
constexpr size_t   MAX_MODULE_BYTES   = 1024 * 1024;
constexpr double   MAX_SECONDS        = 7 * 24 * 60 * 60;
constexpr double   SHORTEST_INTERVAL  = 0.1;
constexpr uint64_t SHORTEST_MS        = 10; // Also after 0 seconds, so that a function cannot keep the bar busy
constexpr double   EXEC_SECONDS       = 30;
constexpr double   MAX_EXEC_SECONDS   = 600;
constexpr ULONG    TIMER_TOLERANCE_MS = 16;

// The messages of a runtime: wParam is its number times SIGNALS, plus a ServiceKind or one of these
enum { SIGNAL_JOB = SERVICE_COUNT, SIGNAL_REFRESH, SIGNAL_SAVE, SIGNALS = 16 };

// Modules that Brim brings along. A file with the same name in the user's folder replaces it.
static const char SETTINGS_MODULE[] = {
#embed "../../examples/modules/settings.lua"
};

typedef struct {
    int      id; // 0: free
    int      function;
    uint64_t due_ms;      // As GetTickCount64
    uint64_t interval_ms; // 0: only once
} Timer;

typedef struct {
    ServiceKind kind;
    int         function;
} Handler;

typedef struct {
    Task *task; // nullptr: free
    int   function;
    bool  fetch;
} Job;

struct Runtime {
    Script      *script;
    RuntimeHost  host;
    WPARAM       number;
    bool         started;
    int          last_timer;
    Timer        timers[MAX_TIMERS];
    Handler      handlers[MAX_HANDLERS];
    size_t       handler_count;
    Service     *services[SERVICE_COUNT];
    Job          jobs[MAX_JOBS];
    char         refresh[MAX_REFRESH][NAME_CAP];
    size_t       refresh_count;
    bool         refresh_all;
    SettingsHost settings;
    bool         save, save_theme;
};

static Runtime *self(lua_State *L) {
    return lua_touserdata(L, lua_upvalueindex(1));
}

static int take_function(lua_State *L, int index) {
    lua_pushvalue(L, index);
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

// Modules

// For `require`: what a module needs is modules\<name>.lua or modules\<name>\init.lua. Dots are folders.
static int find_module(lua_State *L) {
    const Runtime *runtime = self(L);
    const char    *name    = luaL_checkstring(L, 1);
    const char    *slashed = luaL_gsub(L, name, ".", "\\");
    wchar_t        wide[MAX_PATH], path[2 * MAX_PATH];
    if (strpbrk(name, ":/\\") != nullptr || MultiByteToWideChar(CP_UTF8, 0, slashed, -1, wide, MAX_PATH) == 0) {
        lua_pushfstring(L, "'%s' cannot be the name of a module", name);
        return 1;
    }
    static const wchar_t *const PATTERNS[] = { L"%ls\\%ls.lua", L"%ls\\%ls\\init.lua" };
    static const char *const    SHOWN[]    = { "modules\\%s.lua", "modules\\%s\\init.lua" };
    for (size_t i = 0; i < 2 && runtime->host.modules != nullptr; i++) {
        if (swprintf(path, 2 * MAX_PATH, PATTERNS[i], runtime->host.modules, wide) < 0 || file_stamp(path) == 0) {
            continue;
        }
        const char *shown  = lua_pushfstring(L, SHOWN[i], slashed);
        const char *chunk  = lua_pushfstring(L, "=%s", shown);
        Arena      *arena  = arena_create(1024);
        String      source = {};
        bool        read   = file_read(arena, path, MAX_MODULE_BYTES, &source);
        // Text only: precompiled chunks can crash Lua
        int status =
            read ? luaL_loadbufferx(L, source.data != nullptr ? source.data : "", source.length, chunk, "t") : LUA_OK;
        ArenaFree(arena);
        if (!read) {
            return luaL_error(L, "%s cannot be read", shown);
        }
        if (status != LUA_OK) {
            return lua_error(L);
        }
        lua_pushstring(L, shown);
        return 2;
    }
    if (strcmp(name, "settings") == 0) {
        if (luaL_loadbufferx(L, SETTINGS_MODULE, sizeof(SETTINGS_MODULE), "=settings", "t") != LUA_OK) {
            return lua_error(L);
        }
        lua_pushliteral(L, "built in");
        return 2;
    }
    lua_pushfstring(L, "there is no modules\\%s.lua", slashed);
    return 1;
}

// Puts find_module after what is loaded already. package.path is empty: what Lua usually has there is not ours.
static void add_modules(lua_State *L, Runtime *runtime) {
    lua_getglobal(L, LUA_LOADLIBNAME);
    lua_pushliteral(L, "");
    lua_setfield(L, -2, "path");
    lua_getfield(L, -1, "searchers");
    lua_pushlightuserdata(L, runtime);
    lua_pushcclosure(L, find_module, 1);
    lua_rawseti(L, -2, 2);
    lua_pop(L, 2);
}

bool runtime_require(Runtime *runtime, const char *name, char *error, size_t cap) {
    lua_getglobal(runtime->script->L, "require");
    lua_pushstring(runtime->script->L, name);
    return script_call(runtime->script, 1, 0, MODULE_BUDGET_MS, error, cap);
}

// Widget types and panels, which config_load reads

static int define(lua_State *L, const char *function, const char *list) {
    luaL_checktype(L, 1, LUA_TSTRING);
    luaL_checktype(L, 2, LUA_TTABLE);
    if (self(L)->started) {
        return luaL_error(L, "%s only works while the configuration is read", function);
    }
    luaL_getsubtable(L, LUA_REGISTRYINDEX, list);
    lua_pushvalue(L, 1);
    lua_pushvalue(L, 2);
    lua_rawset(L, -3);
    return 0;
}

static int define_widget(lua_State *L) {
    return define(L, "brim.widget", SCRIPT_WIDGETS);
}

static int define_panel(lua_State *L) {
    return define(L, "brim.panel", SCRIPT_PANELS);
}

static int write_log(lua_State *L) {
    int         count = lua_gettop(L);
    luaL_Buffer buffer;
    size_t      length;
    luaL_buffinit(L, &buffer);
    for (int i = 1; i <= count; i++) {
        if (i > 1) {
            luaL_addchar(&buffer, ' ');
        }
        luaL_tolstring(L, i, nullptr);
        luaL_addvalue(&buffer);
    }
    luaL_pushresult(&buffer);
    const char *text = lua_tolstring(L, -1, &length);
    log_add(str_view(text, length));
    return 0;
}

// Asks to show something again

static void post(const Runtime *runtime, WPARAM signal) {
    if (runtime->host.window != nullptr) {
        PostMessageW(runtime->host.window, runtime->host.message, runtime->number * SIGNALS + signal, 0);
    }
}

static int refresh(lua_State *L) {
    Runtime    *runtime = self(L);
    size_t      length  = 0;
    const char *name    = luaL_optlstring(L, 1, nullptr, &length);
    if (runtime->script->showing) {
        return luaL_error(L, "brim.refresh does not work in 'update' and 'build', which it calls");
    }
    if (!runtime_wants_refresh(runtime)) {
        post(runtime, SIGNAL_REFRESH);
    }
    if (name == nullptr || length >= NAME_CAP || runtime->refresh_count == MAX_REFRESH) {
        runtime->refresh_all = true;
    } else {
        memcpy(runtime->refresh[runtime->refresh_count++], name, length + 1);
    }
    return 0;
}

bool runtime_wants_refresh(const Runtime *runtime) {
    return runtime->refresh_all || runtime->refresh_count > 0;
}

bool runtime_refreshes(const Runtime *runtime, String name) {
    for (size_t i = 0; i < runtime->refresh_count; i++) {
        if (StrEq(s((char *)runtime->refresh[i]), name)) {
            return true;
        }
    }
    return runtime->refresh_all;
}

void runtime_refreshed(Runtime *runtime) {
    runtime->refresh_count = 0;
    runtime->refresh_all   = false;
}

// Changed settings

static void change_settings(lua_State *L, void *context, const char *key) {
    Runtime *runtime = context;
    if (!runtime->started) {
        luaL_error(L, "brim.settings.set does not work while the configuration is read");
    }
    if (runtime->script->showing) {
        luaL_error(L, "brim.settings.set does not work in 'update' and 'build'");
    }
    if (!runtime->save) {
        post(runtime, SIGNAL_SAVE);
    }
    runtime->save       = true;
    runtime->save_theme = runtime->save_theme || strcmp(key, "theme") == 0;
}

bool runtime_wants_save(const Runtime *runtime) {
    return runtime->save;
}

bool runtime_wants_theme(const Runtime *runtime) {
    return runtime->save_theme;
}

void runtime_saved(Runtime *runtime) {
    runtime->save = runtime->save_theme = false;
}

// Timers

static void set_timer(const Runtime *runtime) {
    uint64_t now = GetTickCount64(), next = UINT64_MAX;
    if (!runtime->started || runtime->host.window == nullptr) {
        return;
    }
    for (size_t i = 0; i < MAX_TIMERS; i++) {
        const Timer *timer = &runtime->timers[i];
        next               = timer->id != 0 && timer->due_ms < next ? timer->due_ms : next;
    }
    if (next == UINT64_MAX) {
        KillTimer(runtime->host.window, runtime->host.timer);
    } else {
        uint64_t wait = next > now ? next - now : 0;
        SetCoalescableTimer(runtime->host.window, runtime->host.timer, (UINT)wait, nullptr, TIMER_TOLERANCE_MS);
    }
}

// At multiples of the interval on the wall clock, like widgets, so they wake the computer together
static uint64_t next_multiple(uint64_t interval_ms) {
    FILETIME wall;
    GetSystemTimeAsFileTime(&wall);
    uint64_t now = (((uint64_t)wall.dwHighDateTime << 32) | wall.dwLowDateTime) / 10000;
    return GetTickCount64() + interval_ms - now % interval_ms;
}

static int add_timer(lua_State *L, double least, bool repeat) {
    Runtime *runtime = self(L);
    double   seconds = luaL_checknumber(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (!(seconds >= least && seconds <= MAX_SECONDS)) {
        return luaL_argerror(L, 1, repeat ? "must be 0.1 seconds to a week" : "must be 0 seconds to a week");
    }
    for (size_t i = 0; i < MAX_TIMERS; i++) {
        Timer *timer = &runtime->timers[i];
        if (timer->id == 0) {
            uint64_t ms = (uint64_t)(seconds * 1000);
            ms          = ms < SHORTEST_MS ? SHORTEST_MS : ms;
            *timer      = (Timer){ .function    = take_function(L, 2),
                                   .due_ms      = repeat ? next_multiple(ms) : GetTickCount64() + ms,
                                   .interval_ms = repeat ? ms : 0 };
            timer->id   = ++runtime->last_timer;
            set_timer(runtime);
            lua_pushinteger(L, timer->id);
            return 1;
        }
    }
    return luaL_error(L, "there are more than %d timers", (int)MAX_TIMERS);
}

static int after(lua_State *L) {
    return add_timer(L, 0, false);
}

static int every(lua_State *L) {
    return add_timer(L, SHORTEST_INTERVAL, true);
}

static void remove_timer(Runtime *runtime, Timer *timer) {
    luaL_unref(runtime->script->L, LUA_REGISTRYINDEX, timer->function);
    *timer = (Timer){};
}

// Accepts nil, and timers that are over
static int cancel(lua_State *L) {
    Runtime    *runtime = self(L);
    lua_Integer id      = luaL_optinteger(L, 1, 0);
    for (size_t i = 0; i < MAX_TIMERS; i++) {
        if (id != 0 && runtime->timers[i].id == id) {
            remove_timer(runtime, &runtime->timers[i]);
            set_timer(runtime);
        }
    }
    return 0;
}

// Services

static void need_service(lua_State *L, void *context, ServiceKind kind) {
    Runtime *runtime = context;
    if (runtime->services[kind] == nullptr) {
        runtime->services[kind] =
            service_open(kind, runtime->host.window, runtime->host.message, runtime->number * SIGNALS + (WPARAM)kind);
        if (runtime->services[kind] == nullptr) {
            luaL_error(L, "Windows' service for '%s' is not available", service_name(kind));
        }
    }
}

static int on(lua_State *L) {
    Runtime    *runtime = self(L);
    const char *event   = luaL_checkstring(L, 1);
    ServiceKind kind    = 0;
    luaL_checktype(L, 2, LUA_TFUNCTION);
    while (kind < SERVICE_COUNT && (service_name(kind) == nullptr || strcmp(service_name(kind), event) != 0)) {
        kind++;
    }
    if (kind == SERVICE_COUNT) {
        return luaL_error(L, "brim.on: there is no event '%s'", event);
    }
    if (runtime->handler_count == MAX_HANDLERS) {
        return luaL_error(L, "there are more than %d functions for events", (int)MAX_HANDLERS);
    }
    need_service(L, runtime, kind);
    int function                                = take_function(L, 2);
    runtime->handlers[runtime->handler_count++] = (Handler){ kind, function };
    return 0;
}

// Programs and websites

static void read_option(lua_State *L, const char *key, int type) {
    int found = lua_getfield(L, 1, key);
    if (found != LUA_TNIL && found != type) {
        luaL_error(L, "brim.exec: '%s' must be a %s", key, lua_typename(L, type));
    }
}

static Job *free_job(lua_State *L, Runtime *runtime) {
    for (size_t i = 0; i < MAX_JOBS; i++) {
        if (runtime->jobs[i].task == nullptr) {
            return &runtime->jobs[i];
        }
    }
    luaL_error(L, "more than %d programs and requests at once", (int)MAX_JOBS);
    return nullptr;
}

static int finish_job(lua_State *L, Job *job, Task *task, bool fetch) {
    if (task == nullptr) {
        return luaL_error(L, "there is not enough memory for another thread");
    }
    *job          = (Job){ .task = task, .fetch = fetch, .function = LUA_NOREF };
    job->function = lua_isnoneornil(L, 2) ? LUA_NOREF : take_function(L, 2);
    return 0;
}

static void check_callback(lua_State *L) {
    if (!lua_isnoneornil(L, 2)) {
        luaL_checktype(L, 2, LUA_TFUNCTION);
    }
}

static bool ends_with(String text, String end) {
    return text.length >= end.length && _strnicmp(text.data + text.length - end.length, end.data, end.length) == 0;
}

// cmd.exe would read their arguments in its own way, so quoting them safely is not possible. Windows ignores dots
// and spaces at the end of a name.
static bool is_batch(String program) {
    while (program.length > 0 && strchr(". ", program.data[program.length - 1]) != nullptr) {
        program.length--;
    }
    return ends_with(program, S(".bat")) || ends_with(program, S(".cmd"));
}

// brim.exec({ "git", "status", folder = "C:\\project", timeout = 5 }, function(result) end)
static int exec(lua_State *L) {
    Runtime *runtime                   = self(L);
    wchar_t  command[TASK_COMMAND_CAP] = {}, folder[MAX_PATH] = {};
    luaL_checktype(L, 1, LUA_TTABLE);
    check_callback(L);
    lua_Integer count = (lua_Integer)lua_rawlen(L, 1);
    if (count == 0) {
        return luaL_error(L, "brim.exec: the first text must name a program");
    }
    for (lua_Integer i = 1; i <= count; i++) {
        size_t      length;
        const char *text = lua_rawgeti(L, 1, i) == LUA_TSTRING || lua_type(L, -1) == LUA_TNUMBER
                               ? lua_tolstring(L, -1, &length)
                               : nullptr;
        if (text == nullptr) {
            return luaL_error(L, "brim.exec: argument %d must be a text", (int)i);
        }
        if (i == 1 && is_batch(str_view(text, length))) {
            return luaL_error(L, "brim.exec: run batch files with { \"cmd\", \"/c\", … }");
        }
        if (!program_add_argument(command, TASK_COMMAND_CAP, str_view(text, length))) {
            return luaL_error(L, "brim.exec: the command is too long");
        }
        lua_pop(L, 1);
    }
    read_option(L, "folder", LUA_TSTRING);
    if (!lua_isnil(L, -1) && MultiByteToWideChar(CP_UTF8, 0, lua_tostring(L, -1), -1, folder, MAX_PATH) == 0) {
        return luaL_error(L, "brim.exec: 'folder' is too long");
    }
    read_option(L, "timeout", LUA_TNUMBER);
    double seconds = luaL_optnumber(L, -1, EXEC_SECONDS);
    if (!(seconds > 0 && seconds <= MAX_EXEC_SECONDS)) {
        return luaL_error(L, "brim.exec: 'timeout' must be up to %d seconds", (int)MAX_EXEC_SECONDS);
    }
    if (runtime->host.check) {
        return 0;
    }
    TaskHost host = { runtime->host.window, runtime->host.message, runtime->number * SIGNALS + SIGNAL_JOB };
    Job     *job  = free_job(L, runtime);
    return finish_job(
        L, job, task_exec(command, folder[0] != L'\0' ? folder : nullptr, (uint32_t)(seconds * 1000), &host), false);
}

static int fetch(lua_State *L) {
    Runtime    *runtime = self(L);
    size_t      length;
    const char *url = luaL_checklstring(L, 1, &length);
    check_callback(L);
    if (!curl_accepts(str_view(url, length))) {
        return luaL_error(L, "brim.fetch: the address must start with http or https, and have others than plain "
                             "characters as %%XX");
    }
    if (runtime->host.check) {
        return 0;
    }
    TaskHost host = { runtime->host.window, runtime->host.message, runtime->number * SIGNALS + SIGNAL_JOB };
    Job     *job  = free_job(L, runtime);
    return finish_job(L, job, task_fetch(str_view(url, length), &host), true);
}

static const char *describe_failure(const TaskResult *result, bool fetch) {
    static const char *const ENDS[] = { [PROGRAM_ENDED]       = nullptr,
                                        [PROGRAM_NOT_STARTED] = "the program cannot be started",
                                        [PROGRAM_TOO_SLOW]    = "it took too long",
                                        [PROGRAM_TOO_LONG]    = "there is more than 1 MB of text",
                                        [PROGRAM_STOPPED]     = "it was stopped" };
    if (result->program.end != PROGRAM_ENDED) {
        return ENDS[result->program.end];
    }
    return fetch && result->status == 0 ? "there is no answer" : nullptr;
}

// Everything that needs memory happens inside a protected call. Takes the job and its result.
static int call_back(lua_State *L) {
    const Job        *job    = lua_touserdata(L, 1);
    const TaskResult *result = lua_touserdata(L, 2);
    const char       *error  = describe_failure(result, job->fetch);
    int               status = job->fetch ? result->status : (int)result->program.code;
    lua_rawgeti(L, LUA_REGISTRYINDEX, job->function);
    lua_newtable(L);
    lua_pushboolean(L, error == nullptr && (job->fetch ? status >= 200 && status < 300 : status == 0));
    lua_setfield(L, -2, "ok");
    lua_pushlstring(L, result->program.text != nullptr ? result->program.text : "", result->program.length);
    lua_setfield(L, -2, "text");
    if (error == nullptr) {
        lua_pushinteger(L, status);
        lua_setfield(L, -2, job->fetch ? "status" : "code");
    } else {
        lua_pushstring(L, error);
        lua_setfield(L, -2, "error");
    }
    lua_call(L, 1, 0);
    return 0;
}

// Calling functions

static void report(char *message, char *error, size_t cap) {
    if (error[0] == '\0') {
        snprintf(error, cap, "%s", message);
    } else {
        log_add(s(message));
    }
}

static bool call(Runtime *runtime, int args, char *error, size_t cap) {
    char message[256];
    if (script_call(runtime->script, args, 0, BUDGET_MS, message, sizeof(message))) {
        return true;
    }
    report(message, error, cap);
    return false;
}

static void run_jobs(Runtime *runtime, char *error, size_t cap) {
    lua_State *L = runtime->script->L;
    for (size_t i = 0; i < MAX_JOBS; i++) {
        Job               job    = runtime->jobs[i];
        const TaskResult *result = job.task != nullptr ? task_result(job.task) : nullptr;
        if (result == nullptr) {
            continue;
        }
        runtime->jobs[i] = (Job){}; // The function may start the next one
        if (job.function != LUA_NOREF) {
            lua_pushcfunction(L, call_back);
            lua_pushlightuserdata(L, &job);
            lua_pushlightuserdata(L, (void *)result);
            call(runtime, 2, error, cap);
            luaL_unref(L, LUA_REGISTRYINDEX, job.function);
        }
        task_close(job.task);
    }
}

void runtime_wake(Runtime *runtime, WPARAM wparam, char *error, size_t cap) {
    WPARAM signal = wparam % SIGNALS;
    if (wparam / SIGNALS != runtime->number || !runtime->started) {
        return;
    }
    if (signal == SIGNAL_JOB) {
        run_jobs(runtime, error, cap);
    }
    size_t count = runtime->handler_count; // Without those that are added meanwhile
    for (size_t i = 0; signal < SERVICE_COUNT && i < count; i++) {
        if (runtime->handlers[i].kind == (ServiceKind)signal) {
            lua_rawgeti(runtime->script->L, LUA_REGISTRYINDEX, runtime->handlers[i].function);
            call(runtime, 0, error, cap);
        }
    }
}

void runtime_tick(Runtime *runtime, char *error, size_t cap) {
    uint64_t now = GetTickCount64();
    for (size_t i = 0; i < MAX_TIMERS; i++) {
        Timer *timer = &runtime->timers[i];
        int    id    = timer->id;
        if (id == 0 || timer->due_ms > now) {
            continue;
        }
        lua_rawgeti(runtime->script->L, LUA_REGISTRYINDEX, timer->function);
        if (timer->interval_ms != 0) {
            timer->due_ms = next_multiple(timer->interval_ms);
        } else {
            remove_timer(runtime, timer);
        }
        // One that fails would do so again and again
        if (!call(runtime, 0, error, cap) && timer->id == id) {
            remove_timer(runtime, timer);
        }
    }
    set_timer(runtime);
}

// Opening and closing

static int do_nothing(lua_State *) {
    return 0;
}

static int add_functions(lua_State *L) {
    static const luaL_Reg FUNCTIONS[] = { { "widget", define_widget },
                                          { "panel", define_panel },
                                          { "log", write_log },
                                          { "refresh", refresh },
                                          { "after", after },
                                          { "every", every },
                                          { "cancel", cancel },
                                          { "on", on },
                                          { "exec", exec },
                                          { "fetch", fetch },
                                          { nullptr, nullptr } };
    Runtime              *runtime     = lua_touserdata(L, 1);
    add_modules(L, runtime);
    lua_pushcfunction(L, write_log);
    lua_setglobal(L, "print");
    lua_getglobal(L, "brim");
    services_add(L, need_service, runtime);
    settings_add(L, &runtime->settings);
    if (runtime->host.check) {
        lua_pushcfunction(L, do_nothing);
        lua_setfield(L, -2, "run");
    }
    lua_pushlightuserdata(L, runtime);
    luaL_setfuncs(L, FUNCTIONS, 1);
    return 0;
}

Runtime *runtime_open(Script *script, const RuntimeHost *host) {
    static WPARAM number;
    char          error[128];
    Runtime      *runtime = calloc(1, sizeof(Runtime));
    if (runtime == nullptr) {
        return nullptr;
    }
    *runtime          = (Runtime){ .script = script, .host = *host, .number = ++number };
    runtime->settings = (SettingsHost){ .themes       = host->themes,
                                        .widgets      = host->widgets,
                                        .widget_count = host->widget_count,
                                        .changing     = change_settings,
                                        .context      = runtime };
    lua_pushcfunction(script->L, add_functions);
    lua_pushlightuserdata(script->L, runtime);
    if (!script_call(script, 1, 0, 1000, error, sizeof(error))) {
        free(runtime);
        return nullptr;
    }
    return runtime;
}

void runtime_close(Runtime *runtime) {
    if (runtime == nullptr) {
        return;
    }
    for (size_t i = 0; i < MAX_JOBS; i++) {
        task_close(runtime->jobs[i].task);
    }
    for (size_t i = 0; i < SERVICE_COUNT; i++) {
        service_close(runtime->services[i]);
    }
    free(runtime);
}

void runtime_start(Runtime *runtime) {
    runtime->started = true;
    if (runtime->host.window != nullptr) {
        KillTimer(runtime->host.window, runtime->host.timer); // That of the runtime before
    }
    set_timer(runtime);
    post(runtime, SIGNAL_JOB); // What was finished too early
}
