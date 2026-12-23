# If not stated otherwise in this file or this component's LICENSE file the
# following copyright and licenses apply:
#
# Copyright 2026 RDK Management
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

AC_PREREQ([2.69])
AC_INIT([rdkb-halif-test-mta], [1.0])
AC_CONFIG_SRCDIR([dispatcher/src/mta_apis.c])
AC_CONFIG_AUX_DIR([build-aux])
AM_INIT_AUTOMAKE([foreign subdir-objects -Wall nostdinc])
AC_PROG_CC
AM_PROG_AR
AC_PROG_RANLIB
AC_PROG_INSTALL

# Append, rather than replace, the toolchain flags. Do not enable GNU C extensions.
CFLAGS="$CFLAGS -std=c11"
AC_MSG_CHECKING([for ISO C11 support])
AC_COMPILE_IFELSE([AC_LANG_SOURCE([[
#if !defined(__STDC_VERSION__) || __STDC_VERSION__ < 201112L
#error ISO C11 is required
#endif
_Static_assert(_Generic(1, int: 1, default: 0), "C11 required");
int main(void) { return 0; }
]])], [AC_MSG_RESULT([yes])],
    [AC_MSG_FAILURE([a compiler supporting -std=c11 is required])])

AC_ARG_VAR([MTA_HAL_LIB], [BSP HAL file; takes precedence over MTA_HAL_LIBRARY])
AC_ARG_VAR([MTA_HAL_LIBRARY], [legacy BSP HAL file override])
AC_ARG_VAR([MTA_HAL_INCLUDE_DIR], [optional directory containing BSP mta_hal.h])
AC_ARG_VAR([MTA_HAL_DEFINITIONS], [server-only definitions, separated by semicolons, without -D])
AC_ARG_VAR([COMMON_LIB], [additional server libraries, separated by semicolons])

# These helpers are local to this standalone component: no custom m4 file.
vts_quote () {
    printf '"%s"' "$(printf '%s' "[$]1" | sed 's/[[\\$`"]]/\\&/g')"
}
vts_absolute () {
    (cd "$(dirname "[$]1")" && printf '%s/%s\n' "$PWD" "$(basename "[$]1")")
}
vts_find_library () {
    for vts_name in "[$]@"; do
        for vts_ext in so a; do
            vts_file=$(eval "$CC $CFLAGS $CPPFLAGS $LDFLAGS -print-file-name=lib$vts_name.$vts_ext" 2>/dev/null)
            if test -f "$vts_file"; then
                vts_absolute "$vts_file"
                return 0
            fi
        done
    done
    return 1
}
vts_find_header () {
    vts_header=[$]1
    shift
    for vts_suffix in "" "[$]@"; do
        vts_include=${vts_suffix:+$vts_suffix/}$vts_header
        vts_path=$(
            printf '#include <%s>\n' "$vts_include" |
                eval "$CC $CPPFLAGS $CFLAGS -E -x c -" 2>/dev/null |
                sed -n 's/^# [[0-9]][[0-9]]* "\(.*\)".*/\1/p' |
                while IFS= read -r vts_marker; do
                    case "$vts_marker" in
                        */"$vts_header")
                            if test -f "$vts_marker"; then
                                vts_absolute "$vts_marker"
                                break
                            fi ;;
                    esac
                done
        )
        if test -n "$vts_path"; then
            dirname "$vts_path"
            return 0
        fi
    done
    return 1
}
vts_definitions () (
    IFS=';'
    set -f
    for vts_item in [$]1; do
        test -z "$vts_item" || { vts_quote "-D$vts_item"; printf ' '; }
    done
)
vts_libraries () (
    IFS=';'
    set -f
    for vts_item in [$]1; do
        test -n "$vts_item" || continue
        case "$vts_item" in
            -*) ;;
            */*|*.a|*.so|*.so.*)
                vts_item=$(vts_absolute "$vts_item") || exit 1 ;;
            *) vts_item="-l$vts_item" ;;
        esac
        vts_quote "$vts_item"
        printf ' '
    done
)

test -n "$MTA_HAL_LIB" || MTA_HAL_LIB=$MTA_HAL_LIBRARY
test -n "$MTA_HAL_LIB" ||
    MTA_HAL_LIB=$(vts_find_library mta_hal)
AS_IF([test ! -f "$MTA_HAL_LIB"],
    [AC_MSG_ERROR([MTA requires a BSP HAL: set MTA_HAL_LIB (or MTA_HAL_LIBRARY), or supply toolchain search paths])])
MTA_HAL_LIB=$(vts_absolute "$MTA_HAL_LIB")

# Prefer the matching BSP header; retain the existing bundled-header fallback.
AS_IF([test -z "$MTA_HAL_INCLUDE_DIR"],
    [MTA_HAL_INCLUDE_DIR=$(vts_find_header mta_hal.h mta ccsp hal)])
AS_IF([test -n "$MTA_HAL_INCLUDE_DIR"], [
    AS_IF([test ! -f "$MTA_HAL_INCLUDE_DIR/mta_hal.h"],
        [AC_MSG_ERROR([MTA_HAL_INCLUDE_DIR must contain mta_hal.h])])
    MTA_HAL_INCLUDE_DIR=$(cd "$MTA_HAL_INCLUDE_DIR" && pwd)
    MTA_HAL_CPPFLAGS="-I$(vts_quote "$MTA_HAL_INCLUDE_DIR")"
], [MTA_HAL_CPPFLAGS=""])
MTA_COMMON_LIBS=$(vts_libraries "$COMMON_LIB") ||
    AC_MSG_ERROR([could not resolve COMMON_LIB paths])
MTA_HAL_LIBS="$(vts_quote "$MTA_HAL_LIB") $MTA_COMMON_LIBS"
MTA_SERVER_DEFINITIONS=$(vts_definitions "$MTA_HAL_DEFINITIONS")

# MTA's callback worker uses mutexes. Keep thread flags off the CLI/transport.
AC_MSG_CHECKING([for POSIX threads with -pthread])
mta_save_CFLAGS=$CFLAGS
mta_save_LIBS=$LIBS
CFLAGS="$CFLAGS -pthread"
LIBS="-pthread $LIBS"
AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <pthread.h>]], [[
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    if (pthread_mutex_lock(&lock)) return 1;
    return pthread_mutex_unlock(&lock);
]])], [mta_have_threads=yes], [mta_have_threads=no])
CFLAGS=$mta_save_CFLAGS
LIBS=$mta_save_LIBS
AC_MSG_RESULT([$mta_have_threads])
AS_IF([test "$mta_have_threads" != yes],
    [AC_MSG_ERROR([MTA requires POSIX threads and a compiler supporting -pthread])])
MTA_THREAD_FLAGS="-pthread"

# Keep dependency flags out of global LIBS/CPPFLAGS and thus out of the CLI.
AC_SUBST([MTA_HAL_CPPFLAGS])
AC_SUBST([MTA_HAL_LIBS])
AC_SUBST([MTA_SERVER_DEFINITIONS])
AC_SUBST([MTA_THREAD_FLAGS])
AC_CONFIG_FILES([Makefile])
AC_OUTPUT
