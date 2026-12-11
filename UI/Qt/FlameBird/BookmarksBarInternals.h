/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QAction>
#include <QString>

// FlameBird: what FlameBird's files share of the bookmarks bar, which is private to BookmarksBar.cpp. BookmarksBar.cpp
// defines these at its end from its own.
namespace Ladybird::FlameBird::BookmarksBarInternals {

extern char const* const BOOKMARK_ITEM_PROPERTY;
extern char const* const BOOKMARK_DROP_TARGET_PROPERTY;

QString bookmark_item_id(QAction const&);

}
