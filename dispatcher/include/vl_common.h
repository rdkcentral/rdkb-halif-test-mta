/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2026 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#ifndef MTA_VL_COMMON_H
#define MTA_VL_COMMON_H
#include <stdint.h>
#define MTA_VL_COMPONENT "mta"
#define MTA_VL_MAGIC UINT32_C(0x4d544131)
#define MTA_VL_MAX_PAYLOAD 8192U
#define MTA_VL_MAX_RESPONSE (1024U * 1024U)
#define MTA_VL_TIMEOUT_MS 10000
#define MTA_VL_DEFAULT_SOCKET_PATH "/tmp/mta_vl-run.sock"
#define MTA_VL_SOCKET_ENV "MTA_VL_SOCKET_PATH"
/*
 * Three network-byte-order uint32_t header words: magic, type, size.
 * ACK has type 2 and size 0. Request type 3, response type 4.
 * Request payload: byte 1 + NUL-terminated "--mta-api NAME [--FIELD=VALUE ...]"
 * or "--list-apis". Value options also accept "--key value".
 * The public CLI --api is mapped to --mta-api by the component descriptor.
 * Command tokens cannot contain whitespace; use JSON for empty/string values.
 * JSON payload: byte 2 + API name + newline + flat JSON object + NUL.
 * Response: VL status byte + NUL-terminated result text ("status: N\n").
 * Exchange: request header, ACK, payload, response header, ACK, payload.
 * One request per connection; no pointers or native structures cross IPC.
 * JSON accepts unique keys and integer, string or null values.
 * Only quote, backslash and slash escapes are accepted.
 * API discovery reports required keys and ?optional keys. Common allow_write
 * and unsafe approval flags do not bypass server environment approval.
 */
#endif
