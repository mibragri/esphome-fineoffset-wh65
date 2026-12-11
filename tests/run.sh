#!/bin/sh
# Host tests: decoder, component flows (with stand-in ESPHome headers in stubs/),
# and the differential test against rtl_433's own decoder code.
# Any sanitizer finding aborts the run.
set -e
cd "$(dirname "$0")"
mkdir -p build
FLAGS="-std=c++20 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -fno-sanitize-recover=all"
C=../components/fineoffset_wh65

g++ $FLAGS -o build/test_wh65_decode test_wh65_decode.cpp
./build/test_wh65_decode

g++ $FLAGS -I stubs -I $C -o build/test_component test_component.cpp $C/fineoffset_wh65.cpp
./build/test_component

# rtl_433's code is C written for gcc; compile the oracle without -Werror on its style.
g++ -std=c++20 -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -w \
  -o build/rtl433_diff_test differential/rtl433_diff_test.cpp
./build/rtl433_diff_test
