/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/JsonObject.h>
#include <LibWebView/Settings.h>

// FlameBird: the tab settings of FlameBird's own, which Settings.cpp reads and writes with Ladybird's.
namespace WebView::FlameBird {

void serialize_tab_settings(JsonObject&, TabSettings const&);
void parse_tab_settings(JsonObject const&, TabSettings&);

}
