/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: where a tab dragged along the strip can go besides the strip: a folder of the sidebar, which files it, or
// either half of the page, which splits it with the tab selected before.

#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/TabBarInternals.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/Tab.h>
#include <UI/Qt/TabBar.h>

namespace Ladybird {

using namespace FlameBird::TabBarInternals;

using SplitEdge = TabWidget::SplitEdge;

// The parts of the box are much wider than tall: their outer quarters take the sides, and the middle the top or bottom.
static SplitEdge edge_in_box_part(QRectF const& rect, QPointF point)
{
    auto x = rect.width() > 0 ? (point.x() - rect.left()) / rect.width() : 0.5;
    auto y = rect.height() > 0 ? (point.y() - rect.top()) / rect.height() : 0.5;
    if (x < 0.25)
        return SplitEdge::Left;
    if (x > 0.75)
        return SplitEdge::Right;
    return y < 0.5 ? SplitEdge::Top : SplitEdge::Bottom;
}

bool TabBar::update_split_box_drop(Tab& dragged, QPoint position)
{
    auto previous = m_split_box_drop_target;
    auto previous_edge = m_split_box_drop_edge;
    m_split_box_drop_target = nullptr;
    auto finish = [&](bool found) {
        if (previous != m_split_box_drop_target || previous_edge != m_split_box_drop_edge)
            update();
        return found;
    };
    if (!m_tab_widget || tab_layout() != TabLayout::VerticalExpanded)
        return finish(false);
    auto index = tab_index_at(position);
    auto* target = index >= 0 ? m_tab_widget->tab(index) : nullptr;
    if (!target || target == &dragged || !m_tab_widget->is_split(*target))
        return finish(false);
    if (!m_tab_widget->can_add_to_split(*target) && !m_tab_widget->split_companions(*target).contains_slow(&dragged))
        return finish(false);
    auto rect = QRectF(visual_tab_rect(index));
    auto edge = edge_in_box_part(rect, QPointF(position));
    m_split_box_drop_target = target;
    m_split_box_drop_edge = static_cast<u8>(edge);
    return finish(true);
}

QRect TabBar::split_box_drop_highlight() const
{
    if (!m_split_box_drop_target || !m_tab_widget)
        return {};
    auto index = m_tab_widget->index_of(m_split_box_drop_target);
    if (index < 0)
        return {};
    auto rect = visual_tab_rect(index);
    switch (static_cast<SplitEdge>(m_split_box_drop_edge)) {
    case SplitEdge::Left:
        return { rect.left(), rect.top(), rect.width() / 2, rect.height() };
    case SplitEdge::Right:
        return { rect.left() + (rect.width() / 2), rect.top(), rect.width() - (rect.width() / 2), rect.height() };
    case SplitEdge::Top:
        return { rect.left(), rect.top(), rect.width(), rect.height() / 2 };
    case SplitEdge::Bottom:
        return { rect.left(), rect.top() + (rect.height() / 2), rect.width(), rect.height() - (rect.height() / 2) };
    }
    return {};
}

void TabBar::clear_split_box_drop()
{
    if (!m_split_box_drop_target)
        return;
    m_split_box_drop_target = nullptr;
    update();
}

bool TabBar::drag_over_flamebird_targets(Tab& dragged, QPoint position)
{
    auto global_position = mapToGlobal(position);
    // FlameBird: Over a part of a split's box, the tab splits that part when dropped.
    if (update_split_box_drop(dragged, position)) {
        m_sidebar_folders->set_drop_folder({});
        m_tab_widget->cancel_split_drop();
        auto card_position = position - m_position_in_selected_tab_while_dragging + m_tab_drag_card_offset;
        m_strip_drag_card->move(mapTo(window(), card_position) - QPoint(TAB_DRAG_IMAGE_MARGIN, TAB_DRAG_IMAGE_MARGIN));
        hide_drop_preview();
        return true;
    }
    auto folder_id = dragged.is_pinned() ? QString {} : m_sidebar_folders->folder_at(global_position);
    m_sidebar_folders->set_drop_folder(folder_id);
    auto over_strip = m_tab_widget->tab_drop_area_contains(*this, position);
    auto splits_page = m_tab_widget->update_split_drop(dragged, global_position, folder_id.isEmpty() && !over_strip);
    // Over the page, between its parts or along its margins, the tab stays in the drag rather than coming loose into a
    // window of its own, which only happens once it leaves the window.
    auto over_page = !over_strip && m_tab_widget->rect().contains(m_tab_widget->mapFromGlobal(global_position));
    if (folder_id.isEmpty() && !splits_page && !over_page)
        return false;

    // The card follows the pointer, rather than sliding along the strip.
    auto card_rect = tab_drag_card_rect(m_tab_widget->index_of(&dragged));
    auto card_position = position - m_position_in_selected_tab_while_dragging + m_tab_drag_card_offset;
    if (tab_layout() == TabLayout::Horizontal)
        card_position.setY(card_rect.top());
    m_strip_drag_card->move(mapTo(window(), card_position) - QPoint(TAB_DRAG_IMAGE_MARGIN, TAB_DRAG_IMAGE_MARGIN));
    hide_drop_preview();
    return true;
}

bool TabBar::drop_on_flamebird_targets(Tab& dragged, QPoint global_position)
{
    if (QPointer<Tab> target = m_split_box_drop_target; target) {
        auto edge = static_cast<SplitEdge>(m_split_box_drop_edge);
        QPointer<Tab> dragged_tab = &dragged;
        clear_split_box_drop();
        m_tab_widget->cancel_split_drop();
        end_strip_drag();
        clear_drop_preview();
        if (dragged_tab && target && m_tab_widget->add_to_split(*target, *dragged_tab, edge))
            m_tab_widget->set_current_tab(dragged_tab);
        return true;
    }
    auto folder_id = dragged.is_pinned() ? QString {} : m_sidebar_folders->folder_at(global_position);
    if (m_tab_widget->finish_split_drop(dragged)) {
        end_strip_drag();
        clear_drop_preview();
        return true;
    }
    // Let go over the page where it splits nothing, the tab stays where it was.
    auto position = mapFromGlobal(global_position);
    if (folder_id.isEmpty() && !m_tab_widget->tab_drop_area_contains(*this, position) && m_tab_widget->rect().contains(m_tab_widget->mapFromGlobal(global_position))) {
        end_strip_drag();
        clear_drop_preview();
        return true;
    }
    if (folder_id.isEmpty())
        return false;
    QPointer<Tab> dragged_tab = &dragged;
    end_strip_drag();
    if (auto* window = qobject_cast<BrowserWindow*>(this->window()); window && dragged_tab)
        window->file_tab_in_folder(*dragged_tab, ak_string_from_qstring(folder_id));
    clear_drop_preview();
    return true;
}

void TabBar::end_flamebird_drag_targets()
{
    m_sidebar_folders->set_drop_folder({});
    m_tab_widget->cancel_split_drop();
    clear_split_box_drop();
}

}
