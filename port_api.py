"""Load the project's C ABI in a card-specific process. Python 3.8+."""
import ctypes as ct
import json
import os
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def load_library():
    lib = ct.CDLL(str(ROOT / "build/libport.so"))
    lib.port_open.argtypes = [ct.c_char_p, ct.c_char_p, ct.c_char_p, ct.c_int]
    lib.port_open.restype = ct.c_void_p
    lib.port_next.argtypes = [ct.c_void_p, ct.POINTER(ct.c_char_p)]
    lib.port_next.restype = ct.c_int
    lib.port_error.argtypes = []
    lib.port_error.restype = ct.c_char_p
    lib.port_close.argtypes = [ct.c_void_p]
    lib.port_close.restype = None
    return lib


def detect(model, names, video, device):
    """Yield one dictionary per frame. Close the generator when stopping early."""
    for path in (model, names, video):
        if not Path(path).is_file():
            raise FileNotFoundError(path)
    if not 0 <= device <= 2147483647:
        raise ValueError("Invalid device ID")
    lib = load_library()
    session = lib.port_open(os.fsencode(model), os.fsencode(names), os.fsencode(video), device)
    if not session:
        raise RuntimeError(lib.port_error().decode(errors="replace"))
    try:
        record = ct.c_char_p()
        while True:
            status = lib.port_next(session, ct.byref(record))
            if status == 0:
                return
            if status != 1:
                raise RuntimeError(lib.port_error().decode(errors="replace"))
            yield json.loads(record.value)
    finally:
        lib.port_close(session)
