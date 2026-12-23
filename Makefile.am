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

# nostdinc omits implicit source includes so BSP headers come first.
AM_CPPFLAGS = -I"$(srcdir)/cli" -I"$(srcdir)/dispatcher/include"
AM_CFLAGS = -Wall -Wextra -Werror

noinst_LIBRARIES = libmta_transport.a
libmta_transport_a_SOURCES = dispatcher/src/vl_transport.c
noinst_HEADERS = cli/vl_generic.h dispatcher/include/vl_common.h \
    dispatcher/include/mta_apis.h dispatcher/include/mta_hal.h

bin_PROGRAMS = mta_cli mta_vl
mta_cli_SOURCES = cli/mta_vl_cli.c dispatcher/src/mta_vl_main.c
mta_cli_CPPFLAGS = $(AM_CPPFLAGS)
mta_cli_LDADD = libmta_transport.a

mta_vl_SOURCES = dispatcher/src/mta_vl_main.c \
    dispatcher/src/vl_server.c dispatcher/src/mta_apis.c
mta_vl_CPPFLAGS = $(MTA_HAL_CPPFLAGS) $(AM_CPPFLAGS) \
    $(MTA_SERVER_DEFINITIONS) -DVL_SERVER
mta_vl_CFLAGS = $(AM_CFLAGS) $(MTA_THREAD_FLAGS)
mta_vl_LDFLAGS = $(MTA_THREAD_FLAGS)
mta_vl_LDADD = libmta_transport.a $(MTA_HAL_LIBS)

# Only the executables are installed; the BSP retains ownership of its HAL.
EXTRA_DIST = README.md
