// SPDX-License-Identifier: MPL-2.0
// Shared between the API files.
#pragma once

#include "http_server.h"
#include "json_writer.h"

// Sends what was written and frees the buffer given to jw_init.
esp_err_t api_send_writer(httpd_req_t *req, jw_t *w);
// Allocates a buffer and starts an object in it. Sends an error if out of memory.
bool api_begin(httpd_req_t *req, jw_t *w, size_t size);
void api_restart_soon(void);
void api_register_system(void);
