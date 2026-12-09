/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Vector.h>
#include <AK/kmalloc.h>

#include <QWidget>

class QLabel;
class QVBoxLayout;

class QScrollArea;

namespace Ladybird {

class BrowserWindow;
class LayoutTile;
class SidebarButtonsEditor;
class SwitchRow;
class ChoiceRow;

// FlameBird: a panel to choose where the tabs go and what the sidebar (or the strip along the top) shows, as in
// Firefox's Customize Sidebar. What it offers depends on the chosen layout, and every change applies at once.
class CustomizeSidebar final : public QWidget {
public:
    AK_ALLOC_WITH_KMALLOC;

    explicit CustomizeSidebar(BrowserWindow&);

    void open();
    // Takes the settings in again, after they changed here or elsewhere.
    void refresh();

private:
    virtual void paintEvent(QPaintEvent*) override;
    virtual void keyPressEvent(QKeyEvent*) override;

    void place();

    BrowserWindow& m_window;
    Vector<LayoutTile*> m_layout_tiles;
    QLabel* m_show_heading { nullptr };
    QLabel* m_layout_note { nullptr };
    SwitchRow* m_essentials_as_icons { nullptr };
    SwitchRow* m_folders { nullptr };
    SwitchRow* m_space_switcher { nullptr };
    SwitchRow* m_new_tab_button { nullptr };
    QLabel* m_behaviour_heading { nullptr };
    SwitchRow* m_sidebar_on_right { nullptr };
    SwitchRow* m_autohide_sidebar { nullptr };
    SwitchRow* m_expand_on_hover { nullptr };
    SwitchRow* m_autohide_toolbar { nullptr };
    QLabel* m_essentials_heading { nullptr };
    ChoiceRow* m_essentials_columns { nullptr };
    SwitchRow* m_essentials_fill { nullptr };
    SwitchRow* m_essentials_centered { nullptr };
    ChoiceRow* m_essentials_size { nullptr };
    QWidget* m_content { nullptr };
    QScrollArea* m_scroll_area { nullptr };
    QLabel* m_buttons_heading { nullptr };
    QLabel* m_buttons_note { nullptr };
    SidebarButtonsEditor* m_buttons_editor { nullptr };
};

}
