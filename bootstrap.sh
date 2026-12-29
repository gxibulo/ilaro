#!/bin/sh
# Build munti with only a C compiler. One command makes a first munti, and this
# one builds ilaro. All files go to build/bootstrap, so the files of a normal
# build in build/ stay as they are. The arguments are the ones of munti. CC is
# the compiler for both:
#
#	CC=clang ./bootstrap.sh munti
set -e
cd "$(dirname "$0")"
out=build/bootstrap
mkdir -p $out
${CC:-cc} -std=c99 -Ilibs -o $out/first munti/munti.c \
	libs/munti/*.c libs/arbo/*.c \
	$(ls libs/bazo/*/*.c | grep -v '_win\.c$')
$out/first O=$out ${CC:+"CC=$CC"} "$@"
