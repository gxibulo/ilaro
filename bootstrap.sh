#!/bin/sh
# Build a first munti with only the C compiler, and then ilaro with it. The
# arguments are the ones of munti. CC is the compiler for both:
#
#	CC=clang ./bootstrap.sh munti
set -e
cd "$(dirname "$0")"
mkdir -p build
${CC:-cc} -std=c99 -Ilibs -o build/bootstrap munti/munti.c \
	libs/munti/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
build/bootstrap ${CC:+"CC=$CC"} "$@"
