"""Call the C exports of an SKSE plugin from inside the game (load through spf_run_python).

    exec(open(r"<skill folder>/scripts/native.py", encoding="utf8").read(), globals())
    P = Plugin("MyMod.dll")
    P.json("MyMod_GetStatsJson")            # int f(char* buf, int size) -> bytes written
    P.option("MyMod_SetOption", "range", 900)   # bool f(const char* name, float value)
    P.call("MyMod_Rescan")

Exports may run on SPF's worker thread: the plugin must queue engine work to the game thread itself.
"""

import ctypes
import json


class Plugin:
    def __init__(self, dll, size=1 << 21):
        self.dll = ctypes.WinDLL(dll)  # already loaded by SKSE: gives the same module
        self.buf = ctypes.create_string_buffer(size)

    def json(self, name):
        f = getattr(self.dll, name)
        f.argtypes, f.restype = [ctypes.c_char_p, ctypes.c_int], ctypes.c_int
        n = f(self.buf, len(self.buf))
        return json.loads(self.buf.value.decode("utf8", "replace")) if n > 0 else None

    def option(self, name, key, value):
        f = getattr(self.dll, name)
        f.argtypes, f.restype = [ctypes.c_char_p, ctypes.c_float], ctypes.c_int
        return f(key.encode(), float(value))

    def call(self, name, *args, argtypes=None, restype=ctypes.c_int):
        f = getattr(self.dll, name)
        if argtypes:
            f.argtypes = argtypes
        f.restype = restype
        return f(*args)

    def has(self, name):
        return hasattr(self.dll, name)
