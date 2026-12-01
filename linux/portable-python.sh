#!/bin/sh
# The program is linked to libpython3.X.so, X being the version of the build system. Here it asks for
# libpython3.so instead, searched beside the program: link-python.sh makes this link towards the Python of
# the machine (the program uses the stable ABI of Python 3.12, so any later version is fine).
#
# usage: portable-python.sh program        needs: patchelf
set -e

exe="$1"
needed=$(patchelf --print-needed "$exe" | grep -E '^libpython3\.[0-9]+' | head -n 1 || true)
if [ -z "$needed" ]; then
	echo "portable-python: nothing to change"
	exit 0
fi

patchelf --replace-needed "$needed" libpython3.so --set-rpath '$ORIGIN' "$exe"
echo "portable-python: $needed replaced by libpython3.so"
