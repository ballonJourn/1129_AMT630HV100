

#ifndef D211ADASWEB_LUA_H
#define D211ADASWEB_LUA_H

#define LUA_LIB
#define LUA_COMPAT_LOG10
#define LUA_COMPAT_APIINTCASTS

#if defined(__cplusplus)
extern "C" {
#endif
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#if defined(__cplusplus)
} /* extern "C" */
#endif

#ifndef LUA_VERSION_NUM
#error "Unknown Lua version"

#elif LUA_VERSION_NUM == 501
/* Lua 5.1 detected */
#define LUA_OK 0
#define LUA_ERRGCMM 999 /* not supported */
#define mg_lua_load(a, b, c, d, e) lua_load(a, b, c, d)
#define lua_rawlen lua_objlen
#define mg_lua_newstate(a, b)                                                  \
	luaL_newstate() /* Must use luaL_newstate() for 64 bit target */
#define lua_pushinteger lua_pushnumber
#define luaL_newlib(L, t)                                                      \
	{                                                                          \
		luaL_Reg const *r = t;                                                 \
		while (r->name) {                                                      \
			lua_register(L, r->name, r->func);                                 \
			r++;                                                               \
		}                                                                      \
	}
#define luaL_setfuncs(L, r, u) lua_register(L, r->name, r->func)

#elif LUA_VERSION_NUM == 502 || LUA_VERSION_NUM == 503 || LUA_VERSION_NUM == 504
/* Lua 5.2 - 5.4 detected */
#define mg_lua_load lua_load
#define mg_lua_newstate lua_newstate


#elif LUA_VERSION_NUM == 505
/* Lua 5.2 - 5.5 detected */
#define mg_lua_load lua_load
// A third parameter "seed for the hashing of strings" has been added
#define mg_lua_newstate(f, ud) lua_newstate(f, ud, luaL_makeseed(NULL))

#else
#error "Lua version not supported (yet?)"

#endif

#if defined(LUA_VERSION_MAKEFILE)
#if LUA_VERSION_MAKEFILE != LUA_VERSION_NUM
#error                                                                         \
    "Mismatch between Lua version specified in Makefile and Lua version in lua.h"
#endif
#endif

#endif /* #ifndef D211ADASWEB_LUA_H */
