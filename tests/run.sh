#!/bin/sh
# Host tests for the WH65 decoder.
set -e
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -o build/test_wh65_decode test_wh65_decode.cpp
./build/test_wh65_decode
