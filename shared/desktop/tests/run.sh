#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
c++ -std=c++17 -O0 -fPIC -shared -Wall -Wextra -I. -I../../platforms/windows/include \
  resources.cpp schedule.cpp webdav.cpp tests/credentials.cpp -o "$work/desktop.so" \
  $(pkg-config --libs --cflags yaml-cpp libxml-2.0 libcurl glib-2.0)
python3 tests/test_desktop.py "$work/desktop.so"
