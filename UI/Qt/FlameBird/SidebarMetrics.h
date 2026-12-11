/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QIcon>
#include <QRgb>

// FlameBird: the measurements of the sidebar's own parts, shared by TabBar.cpp and FlameBird's files.
namespace Ladybird::FlameBird {

// The room around the line between the sidebar's sections is 8 px on each side, as much as between the address field
// and the essentials: the field's 4 px within the toolbar, and the 4 px gap below the toolbar.
inline constexpr int SECTION_GAP = 8;
// The lines between the sidebar's sections stop this far from its edges.
inline constexpr int SECTION_SEPARATOR_INSET = 20;
inline constexpr int ESSENTIALS_FOLDERS_GAP = SECTION_GAP;

// Auto-hidden chrome shows once the pointer is this close to its edge of the window, and hides once the pointer has
// been away from it for a few polls.
inline constexpr int AUTOHIDE_POLL_INTERVAL_MS = 50;
inline constexpr int AUTOHIDE_REVEAL_EDGE_SIZE = 12;
// The pointer can also reveal the sidebar from just past the window's edge, as when the window doesn't reach the screen's.
inline constexpr int AUTOHIDE_REVEAL_OUTSIDE_SIZE = 8;
// The auto-hidden sidebar floats over the page as a panel, this far from the window's edges.
inline constexpr int AUTOHIDE_FLOATING_MARGIN = 8;
inline constexpr int AUTOHIDE_SCROLLBAR_ROOM = 12;
inline constexpr qreal AUTOHIDE_FLOATING_RADIUS = 12;
inline constexpr int AUTOHIDE_KEEP_MARGIN = 16;
inline constexpr int AUTOHIDE_IDLE_POLLS_BEFORE_HIDING = 8;

// The most saturated color an icon is mostly drawn in, for the outline of an open essential. Grey icons have none.
QRgb prominent_icon_color(QIcon const&);

}
