#!/bin/sh
# clang-tidy 22 with our own checks in lib/src/.clang-tidy switched on. run-clang-tidy-22 has no
# option for that, so it runs this script in place of clang-tidy.
exec clang-tidy-22 --experimental-custom-checks "$@"
