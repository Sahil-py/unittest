#!/usr/bin/env bash
# Compile every unit of the Beacon corpus with GCC, warnings-as-information, and report.
# make-free so it runs anywhere gcc is on PATH. Exit non-zero on any error OR any warning:
# a corpus that warns is a corpus that will teach the engine to tolerate warnings.
set -u

CC="${CC:-gcc}"
CFLAGS="-std=c11 -Wall -Wextra -Iinclude"
mkdir -p build
rc=0

for f in src/*.c; do
    base="$(basename "${f%.c}")"
    log="build/${base}.log"
    if "$CC" $CFLAGS -c "$f" -o "build/${base}.o" 2> "$log"; then
        if [ -s "$log" ]; then
            echo "WARN  $f"
            cat "$log"
            rc=1
        else
            echo "ok    $f"
        fi
    else
        echo "ERROR $f"
        cat "$log"
        rc=1
    fi
done

echo "----"
echo "objects: $(ls build/*.o 2>/dev/null | wc -l) / $(ls src/*.c | wc -l)"
[ "$rc" -eq 0 ] && echo "RESULT: clean (0 warnings, 0 errors)" || echo "RESULT: issues found"
exit "$rc"
