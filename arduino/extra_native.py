Import("env")

import subprocess

cflags = subprocess.check_output(
    ["pkg-config", "--cflags", "gio-2.0"], text=True
).split()

libs = subprocess.check_output(
    ["pkg-config", "--libs", "gio-2.0"], text=True
).split()

env.Append(CCFLAGS=cflags, LINKFLAGS=libs)
