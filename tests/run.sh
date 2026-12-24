#!/bin/sh
# Собирает tests/harness.c кросс-компилятором и запускает в wine с RichEdit из redist/.
# Нужны: gcc-mingw-w64-i686, wine, xvfb (или уже заданный DISPLAY), локаль ru_RU.UTF-8.
# Всё временное — в build/tests/ (каталог build в .gitignore).
set -e
cd "$(dirname "$0")/.."
out=build/tests
mkdir -p "$out" obj

i686-w64-mingw32-windres -Isrc -I. -O coff src/app.rc -o obj/app_res.o
i686-w64-mingw32-gcc -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -mconsole -O1 -Wall \
    -finput-charset=UTF-8 -fexec-charset=CP1251 \
    tests/harness.c src/printer.c src/preview.c obj/app_res.o -o "$out/harness.exe" \
    -lcomctl32 -lcomdlg32 -lgdi32 -lshell32

if [ -z "$DISPLAY" ]; then
    Xvfb :98 -screen 0 1024x768x24 >"$out/xvfb.log" 2>&1 &
    xpid=$!
    trap 'kill $xpid 2>/dev/null' EXIT
    DISPLAY=:98
    sleep 1
fi
WINE=$(command -v wine64 || echo /usr/lib/wine/wine64)
[ -x "$WINE" ] || WINE=$(command -v wine)

cd "$out"
prefix="${WINEPREFIX:-$PWD/wineprefix}"
# env -i: посторонние переменные окружения (контейнеры CI) могут ронять wine при запуске
run() {
    env -i PATH=/usr/bin:/bin HOME="$HOME" DISPLAY="$DISPLAY" LANG=ru_RU.UTF-8 LC_ALL=ru_RU.UTF-8 \
        WINEPREFIX="$prefix" WINEDEBUG=-all WINEDLLOVERRIDES="riched20,riched32=n" timeout 300 "$WINE" "$@"
}
[ -d "$prefix/dosdevices" ] || run wineboot -i >wineboot.log 2>&1
# «принтер»: LPT1 внутри wine — обычный файл lpt1.out, тест читает из него то, что ушло бы на СМ6337.
# Прежнюю привязку (если префикс чужой) возвращаем после прогона.
old_lpt=$(readlink "$prefix/dosdevices/lpt1" || true)
: >lpt1.out
ln -sfn "$PWD/lpt1.out" "$prefix/dosdevices/lpt1"
rc=0
run harness.exe >result.txt 2>wine.log || rc=$?
rm -f "$prefix/dosdevices/lpt1"
[ -z "$old_lpt" ] || ln -sfn "$old_lpt" "$prefix/dosdevices/lpt1"
iconv -f cp1251 -t utf-8 result.txt
exit $rc
