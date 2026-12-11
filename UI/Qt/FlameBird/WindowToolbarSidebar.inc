/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: the buttons the user chose for the sidebar's top row and foot, and the space selectors among them.
// NB: WindowToolbar.cpp includes this file at its end, as these use the toolbar's private classes.

namespace Ladybird {

QWidget* WindowToolbar::field_panel() const
{
    return m_field_panel.data();
}

void WindowToolbar::set_field_panel_held(bool held)
{
    if (m_field_panel_held == held)
        return;
    m_field_panel_held = held;
    update_field_panel();
}

void WindowToolbar::set_sidebar_buttons(Vector<String> ids)
{
    if (m_sidebar_button_ids == ids)
        return;
    m_sidebar_button_ids = AK::move(ids);
    place_sidebar_buttons();
}

QToolButton& WindowToolbar::downloads_button()
{
    return *m_downloads_button;
}

void WindowToolbar::set_downloads_in_sidebar_top(bool in_top)
{
    if (m_downloads_in_sidebar_top == in_top)
        return;
    m_downloads_in_sidebar_top = in_top;
    place_sidebar_buttons();
}

bool WindowToolbar::sidebar_shows_downloads() const
{
    return m_downloads_in_sidebar_top || m_sidebar_button_ids.contains_slow("downloads"sv);
}

QToolButton* WindowToolbar::create_sidebar_button(StringView id, QWidget& parent)
{
    auto const* kind = find_sidebar_button_kind(id);
    VERIFY(kind);
    if (id == SIDEBAR_SPACE_SELECTOR_ID) {
        auto* button = new QToolButton(&parent);
        button->setObjectName("FlameBirdSpaceSelector");
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setPopupMode(QToolButton::InstantPopup);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setIconSize({ 16, 16 });
        button->setFixedHeight(TOOLBAR_BUTTON_SIZE.height());
        button->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        auto* menu = new QMenu(button);
        QObject::connect(menu, &QMenu::aboutToShow, this, [this, menu] {
            browser_window().fill_space_menu(*menu);
        });
        button->setMenu(menu);
        m_space_selectors.append(button);
        update_space_selectors();
        return button;
    }
    auto* button = new ToolbarButton(&parent);
    button->setObjectName("FlameBirdSidebarButton");
    button->setProperty("flamebirdSidebarButton", qstring_from_ak_string(id));
    auto label = qstring_from_ak_string(kind->label);
    button->setToolTip(label);
    button->setAccessibleName(label);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize({ TOOLBAR_ICON_SIZE, TOOLBAR_ICON_SIZE });
    button->set_size(TOOLBAR_BUTTON_SIZE);
    button->setStyleSheet(styleSheet());
    button->setIcon(create_chrome_icon(kind->icon, Theme::chrome_palette(*this), ChromeStyle::window_activity(*this), TOOLBAR_ICON_SIZE));
    QObject::connect(button, &QToolButton::clicked, this, [this, id = MUST(String::from_utf8(id))] {
        browser_window().trigger_sidebar_button(id);
    });
    m_sidebar_buttons_for_icons.append(button);
    return button;
}

// The foot of the sidebar holds the chosen buttons in order, with flexible spaces taking the room left.
void WindowToolbar::place_sidebar_buttons()
{
    auto* footer_layout = static_cast<QBoxLayout*>(m_sidebar_footer->layout());
    for (int index = footer_layout->count() - 1; index >= 0; --index) {
        auto* widget = footer_layout->itemAt(index)->widget();
        auto is_borrowed = widget && m_sidebar_footer_borrowed_widgets.contains_slow(widget);
        if (!widget || is_borrowed || widget == m_downloads_button || widget == m_update_button || m_sidebar_extra_buttons.contains_slow(qobject_cast<QToolButton*>(widget))) {
            auto* item = footer_layout->takeAt(index);
            if (widget)
                footer_layout->removeWidget(widget);
            delete item;
        }
    }
    for (auto* button : m_sidebar_extra_buttons)
        button->deleteLater();
    m_sidebar_extra_buttons.clear();
    m_sidebar_footer_borrowed_widgets.clear();

    if (m_arrangement != ToolbarArrangement::Sidebar)
        return;

    for (auto const& id : m_sidebar_button_ids) {
        if (id == SIDEBAR_SPACER_ID) {
            footer_layout->addStretch(1);
            continue;
        }
        if (id == "downloads"sv) {
            if (!m_downloads_in_sidebar_top) {
                if (m_downloads_button->parentWidget() != m_sidebar_footer)
                    m_downloads_button->setParent(m_sidebar_footer);
                footer_layout->addWidget(m_downloads_button, 0, Qt::AlignVCenter);
            }
            continue;
        }
        if (id == SIDEBAR_MENU_ID || id == SIDEBAR_WINDOW_CONTROLS_ID) {
            auto* widget = sidebar_footer_widget_for_id ? sidebar_footer_widget_for_id(id) : nullptr;
            if (!widget)
                continue;
            if (widget->parentWidget() != m_sidebar_footer)
                widget->setParent(m_sidebar_footer);
            footer_layout->addWidget(widget, 0, Qt::AlignVCenter);
            widget->show();
            m_sidebar_footer_borrowed_widgets.append(widget);
            continue;
        }
        if (!sidebar_button_fits_row(id, SidebarButtonRow::Foot))
            continue;
        auto* button = create_sidebar_button(id, *m_sidebar_footer);
        footer_layout->addWidget(button, 0, Qt::AlignVCenter);
        button->show();
        m_sidebar_extra_buttons.append(button);
    }
    // The update button shows only while an update is offered, at the end of the foot.
    if (m_update_button->parentWidget() != m_sidebar_footer) {
        auto shows_update = !m_update_button->isHidden();
        m_update_button->setParent(m_sidebar_footer);
        m_update_button->setVisible(shows_update);
    }
    footer_layout->addWidget(m_update_button, 0, Qt::AlignVCenter);
    update_downloads_button();
}

void WindowToolbar::update_space_selectors()
{
    m_space_selectors.remove_all_matching([](auto const& button) { return !button; });
    if (m_space_selectors.is_empty())
        return;
    auto& window = browser_window();
    auto space = Application::space_store().find(window.current_space_id());
    auto name = space.has_value() ? qstring_from_ak_string(space->name) : QStringLiteral("Space");
    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto hover = QColor(text.red(), text.green(), text.blue(), 36);
    auto style = QStringLiteral("QToolButton { border: none; border-radius: 8px; padding: 2px 8px 2px 6px; background: transparent; color: %1; font-weight: 600; }"
                                " QToolButton:hover, QToolButton:pressed { background: %2; } QToolButton::menu-indicator { image: none; width: 0; }")
                     .arg(text.name(QColor::HexArgb), hover.name(QColor::HexArgb));
    for (auto const& button : m_space_selectors) {
        auto icon = space.has_value() ? space_icon(*space, text, 16, button->devicePixelRatioF()) : QIcon();
        button->setIcon(icon);
        button->setText(button->fontMetrics().elidedText(name, Qt::ElideRight, 120));
        button->setToolTip(QStringLiteral("%1 — switch spaces").arg(name));
        button->setAccessibleName(QStringLiteral("Space: %1").arg(name));
        button->setStyleSheet(style);
    }
}

}
