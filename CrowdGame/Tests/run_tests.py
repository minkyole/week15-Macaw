"""Run game rules against LuaJIT, using the engine's bundled runtime."""
import ctypes as c
import json
import os
from pathlib import Path

repo = Path(__file__).resolve().parents[2]
bin_dir = repo / "vcpkg_installed/x64-windows/bin"
with os.add_dll_directory(str(bin_dir)):
    lua = c.CDLL(str(bin_dir / "lua51.dll"))
lua.luaL_newstate.restype = c.c_void_p
lua.luaL_openlibs.argtypes = [c.c_void_p]
lua.luaL_loadfile.argtypes = [c.c_void_p, c.c_char_p]
lua.luaL_loadstring.argtypes = [c.c_void_p, c.c_char_p]
lua.lua_pcall.argtypes = [c.c_void_p, c.c_int, c.c_int, c.c_int]
lua.lua_tolstring.argtypes = [c.c_void_p, c.c_int, c.c_void_p]
lua.lua_tolstring.restype = c.c_char_p
lua.lua_settop.argtypes = [c.c_void_p, c.c_int]
lua.lua_close.argtypes = [c.c_void_p]
state = lua.luaL_newstate()
lua.luaL_openlibs(state)
def check(code):
    if code:
        raise RuntimeError(lua.lua_tolstring(state, -1, None).decode("utf-8"))
try:
    scripts = repo / "CrowdGame/Content/Scripts"
    for path in scripts.glob("*.lua"):
        check(lua.luaL_loadfile(state, str(path).encode("utf-8")))
        lua.lua_settop(state, 0)
    setup = "TEST_SCRIPT_ROOT = " + json.dumps(scripts.as_posix() + "/")
    check(lua.luaL_loadstring(state, setup.encode()))
    check(lua.lua_pcall(state, 0, 0, 0))
    for spec in sorted(Path(__file__).parent.glob("*.spec.lua")):
        check(lua.luaL_loadfile(state, str(spec).encode("utf-8")))
        check(lua.lua_pcall(state, 0, 0, 0))
finally:
    lua.lua_close(state)
