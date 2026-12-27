#ifndef BRIM_SERVICES_H
#define BRIM_SERVICES_H

#include "platform/service.h"

#include "lua.h"

// What scripts can ask Windows and Brim: the tables brim.audio, brim.media and so on, and brim.json.
// Only for the runtime.

// The name of a service as an event and as a table in `brim`, such as "audio". nullptr: scripts cannot use it
const char *service_name(ServiceKind kind);

// Adds everything to the table on top of the stack. `need` is called with `context` before a service is used, and
// reports a failure with luaL_error.
void services_add(lua_State *L, void (*need)(lua_State *L, void *context, ServiceKind kind), void *context);

#endif
