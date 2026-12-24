#ifndef BRIM_SCRIPT_H
#define BRIM_SCRIPT_H

#include "base/text.h"

#include "lua.h"

// A Lua state with a memory cap and a time limit on every call. Keep it at one address while open.
typedef struct {
    lua_State *L;
    size_t     used;
    size_t     limit;
    uint64_t   deadline;
    bool       showing; // Inside a function that says what to show, which must not ask to be called again
} Script;

// Where brim.widget and brim.panel of the runtime keep their tables by name in the registry of Lua, for the
// configuration
constexpr char SCRIPT_WIDGETS[] = "brim.widgets";
constexpr char SCRIPT_PANELS[]  = "brim.panels";

// Besides the standard libraries, scripts get brim.run(target, arguments); see platform/launch.h. The runtime adds
// the rest of `brim`. os.exit, debug.sethook, what loads DLLs and what waits for other programs are missing.
bool script_open(Script *script, size_t memory_limit);
void script_close(Script *script);

// Loads source text as a function on the stack. On failure writes a message to `error`.
bool script_load(Script *script, String source, const char *name, char *error, size_t cap);

// Calls the function below its `args` arguments. On failure the stack is left without results.
bool script_call(Script *script, int args, int results, uint32_t budget_ms, char *error, size_t cap);

#endif
