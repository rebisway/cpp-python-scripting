#!/bin/sh
# Links libpython3.so (which the program asks for) to the shared library of the newest Python of the system, from 3.12.
#
# usage: link-python.sh folder-of-the-program
set -e

dir="$1"
for version in 3.20 3.19 3.18 3.17 3.16 3.15 3.14 3.13 3.12; do
	for folder in /usr/lib/*-linux-gnu /usr/lib64 /usr/lib /usr/local/lib; do
		library="$folder/libpython$version.so.1.0"
		if [ -e "$library" ]; then
			ln -sf "$library" "$dir/libpython3.so"
			echo "link-python: $library"
			exit 0
		fi
	done
done
echo "link-python: no libpython3.12 or later found, install the shared library of Python" >&2
exit 1
