/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QColor>
#include <QPainter>
#include <QPalette>
#include <QRectF>

// FlameBird: what FlameBird's files share of the drawing of the tabs, which is private to TabBar.cpp. TabBar.cpp defines
// these at its end from its own, so that the sidebar's folders are drawn as its tabs are.
namespace Ladybird::FlameBird::TabBarInternals {

extern int const TAB_DRAG_IMAGE_MARGIN;
extern int const VERTICAL_TAB_HEIGHT;
extern qreal const VERTICAL_TAB_RADIUS;
extern int const VERTICAL_TAB_CONTENT_LEADING_INSET;
extern int const VERTICAL_TAB_BAR_END_ROOM;
extern int const TAB_CARD_SHAPE_HORIZONTAL_INSET;
extern int const TAB_CONTENT_HORIZONTAL_INSET;
extern int const HORIZONTAL_TAB_CONTENT_GAP;
extern int const SIDEBAR_TOGGLE_MINIMUM_GAP;
extern int const SIDEBAR_TOGGLE_PAGE_SIDE_MARGIN;

// The box of a split in the expanded sidebar: room around it, room inside it, and the gap between its tabs, which the
// line between them sits in the middle of.
inline constexpr int SPLIT_BOX_MARGIN = 6;
inline constexpr int SPLIT_BOX_SIDE_MARGIN = 8;
inline constexpr int SPLIT_BOX_PADDING = 8;
// NB: Each tab's card is already inset within its part at its sides, but not at its top, so the box's room at its sides
//     makes up the rest of its room at its top and bottom.
inline constexpr int SPLIT_BOX_SIDE_PADDING = 3;
inline constexpr int SPLIT_BOX_CELL_GAP = 11;

QRectF tab_card_shape_rect(QRectF const&);
QColor vertical_tab_hover_surface(QPalette const&, qreal hover_progress);
void paint_selected_vertical_tab(QPainter&, QPalette const&, QRectF const& shape_rect, qreal radius);
int vertical_tabs_side_margin(bool expanded);

}
