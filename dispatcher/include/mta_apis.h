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
#ifndef MTA_APIS_H
#define MTA_APIS_H
#include <stddef.h>
#include "vl_common.h"
#include "vl_generic.h"
/*
 * Callers serialize requests and own mutable NUL-terminated input and output
 * buffers. Capacity includes the response NUL. Returns VL_OK,
 * VL_INVALID_REQUEST or VL_HAL_ERROR; native HAL data stays process-local.
 * JSON input is API name + newline + object. Command input accepts --list-apis
 * or --mta-api NAME / --mta-api=NAME plus --key=value / --key value fields.
 * Both entry points use the API table and the same typed call_<API> adapter.
 * Each native request owns a disposable worker; the HAL defines no deinit API.
 */
int mta_dispatch_command(char *request, char *response, size_t capacity);
int mta_dispatch_json(char *request, char *response, size_t capacity);
#endif
