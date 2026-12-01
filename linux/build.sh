#!/bin/sh
# Installs what the build needs, compiles, then makes the program independent of the version of Python.
# For Debian, Ubuntu and their derivatives. The program is in build-linux.
#
#   sh linux/build.sh
set -e

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/.." && pwd)
build="$root/build-linux"

if ! command -v apt-get >/dev/null 2>&1; then
	echo "This script is for Debian, Ubuntu and their derivatives (apt)." >&2
	exit 1
fi

echo "== Packages of the build (sudo asks for the password)"
sudo apt-get update
sudo apt-get install -y build-essential cmake patchelf python3-dev

if ! python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3, 12) else 1)'; then
	echo "Python 3.12 or later is needed, this system has $(python3 --version 2>&1)." >&2
	exit 1
fi

echo "== Build"
cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" -j "$(nproc)"

echo "== Any Python 3.12 or later"
sh "$here/portable-python.sh" "$build/example"
cp "$here/link-python.sh" "$build/"
sh "$build/link-python.sh" "$build"

echo
echo "== Result: $build/example"
