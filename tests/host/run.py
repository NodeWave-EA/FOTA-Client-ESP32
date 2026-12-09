#!/usr/bin/env python3
"""Run portable C vectors and real ArduinoHttpClient transport tests with ASan/UBSan."""
import ctypes
import json
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
http = Path(os.environ.get("ARDUINO_HTTP_CLIENT_DIR", root / ".pio/libdeps/az-delivery-devkit-v4/ArduinoHttpClient/src"))
if not (http / "HttpClient.cpp").exists():
    raise SystemExit("Install dependencies first: pio pkg install -e az-delivery-devkit-v4")
with tempfile.TemporaryDirectory(prefix="fota-test-") as temp:
    lib = Path(temp) / "version.so"
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC", str(root / "src/core/FotaVersion.c"), "-o", str(lib)], check=True)
    compare = ctypes.CDLL(str(lib)).fota_version_compare
    compare.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
    vectors = json.loads((root / "spec/test-vectors/versions.json").read_text())
    for left, right, expected in vectors:
        value = ctypes.c_int()
        valid = compare(left.encode(), right.encode(), ctypes.byref(value))
        assert bool(valid) == (expected is not None), (left, right)
        if valid:
            assert value.value == expected, (left, right, value.value)
    print(f"{len(vectors)} portable C version vectors passed", flush=True)
    executable = Path(temp) / "transport"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-Wall", "-Wextra",
                    "-I" + str(root / "tests/host/support"), "-I" + str(root / "src"), "-I" + str(http),
                    str(root / "tests/host/transport.cpp"), str(root / "src/net/FotaHttpClient.cpp"),
                    str(http / "HttpClient.cpp"), str(http / "b64.cpp"), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
