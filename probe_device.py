"""Probe BMLib directly without a model, SAIL or libport.so."""
import argparse
import ctypes as ct

parser = argparse.ArgumentParser()
parser.add_argument("device", type=int)
device = parser.parse_args().device
if not 0 <= device <= 2147483647:
    parser.error("Expected a nonnegative C int")

lib = ct.CDLL("libbmlib.so")
lib.bm_dev_request.argtypes = [ct.POINTER(ct.c_void_p), ct.c_int]
lib.bm_dev_request.restype = ct.c_int
lib.bm_get_devid.argtypes = [ct.c_void_p]
lib.bm_get_devid.restype = ct.c_int
lib.bm_dev_free.argtypes = [ct.c_void_p]
lib.bm_dev_free.restype = None

handle = ct.c_void_p()
rc = lib.bm_dev_request(ct.byref(handle), device)
if rc != 0:
    raise SystemExit("bm_dev_request failed, id={} rc={}".format(device, rc))
try:
    actual = lib.bm_get_devid(handle)
    print("requested={} actual={}".format(device, actual))
    if actual != device:
        raise SystemExit(1)
finally:
    lib.bm_dev_free(handle)
