// SPDX-License-Identifier: MPL-2.0
// The page files, packed by tools/pack_web.py during the build.
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *path;
    const char *type;
    const uint8_t *data;  // gzip compressed
    size_t length;
} web_asset_t;

extern const web_asset_t web_assets[];
extern const size_t web_asset_count;
