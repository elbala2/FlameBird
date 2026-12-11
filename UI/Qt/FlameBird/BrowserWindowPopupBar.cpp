/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The slim bar of a popup window, which can turn the popup into a tab.

#include <AK/Platform.h>
#include <AK/StdLibExtras.h>
#include <AK/TypeCasts.h>
#include <AK/Vector.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/Application.h>
#include <LibWebView/HistoryStore.h>
#include <LibWebView/URL.h>
#include <UI/Qt/Application.h>
#include <AK/ScopeGuard.h>
#include <UI/Qt/BackgroundTabLoader.h>
#include <UI/Qt/BookmarkStore.h>
#include <UI/Qt/BookmarksBar.h>
#include <UI/Qt/FlameBird/CommandBar.h>
#include <UI/Qt/FlameBird/CustomizeSidebar.h>
#include <LibURL/InternalURLs.h>
#include <UI/Qt/FlameBird/SidebarButtons.h>
#include <UI/Qt/FlameBird/SpaceColorPicker.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/SpaceEditor.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/DevToolsBanner.h>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/RemoteDownloads.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#include <UI/Qt/WebContentView.h>
#include <UI/Qt/WheelInput.h>
#include <UI/Qt/WindowControlButton.h>
#include <QAbstractButton>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPlatformSurfaceEvent>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QSurfaceFormat>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>
#include <QWindow>
#if defined(AK_OS_WINDOWS)
#    include <AK/Windows.h>
#    include <dwmapi.h>
#endif

namespace Ladybird {

void BrowserWindow::initialize_popup_bar(QVBoxLayout& main_layout)
{
    m_popup_bar = new QWidget(this);
    m_popup_bar->setObjectName("FlameBirdPopupBar");
    m_popup_bar->setFixedHeight(38);
    auto* layout = new QHBoxLayout(m_popup_bar);
    layout->setContentsMargins(12, 4, 12, 4);
    layout->setSpacing(8);

    m_popup_title = new QLabel(m_popup_bar);
    m_popup_title->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_popup_title->setMaximumWidth(280);

    m_popup_domain = new QLabel(m_popup_bar);
    m_popup_domain->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_popup_domain->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_popup_copy_button = new QPushButton("Copy Link", m_popup_bar);
    m_popup_copy_button->setFocusPolicy(Qt::NoFocus);
    m_popup_copy_button->setCursor(Qt::PointingHandCursor);
    QObject::connect(m_popup_copy_button, &QPushButton::clicked, this, [this] {
        auto* tab = current_tab();
        if (!tab || !tab->is_loaded())
            return;
        if (auto* clipboard = QApplication::clipboard())
            clipboard->setText(qstring_from_ak_string(tab->view().url().serialize()));
        m_popup_copy_button->setText("Copied");
        QTimer::singleShot(1500, this, [this] {
            if (m_popup_copy_button)
                m_popup_copy_button->setText("Copy Link");
        });
    });

    m_popup_open_tab_button = new QPushButton("Open as Tab", m_popup_bar);
    m_popup_open_tab_button->setFocusPolicy(Qt::NoFocus);
    m_popup_open_tab_button->setCursor(Qt::PointingHandCursor);
    QObject::connect(m_popup_open_tab_button, &QPushButton::clicked, this, &BrowserWindow::open_popup_as_tab);

    layout->addWidget(m_popup_title);
    layout->addWidget(m_popup_domain, 1);
    layout->addWidget(m_popup_copy_button);
    layout->addWidget(m_popup_open_tab_button);

    main_layout.addWidget(m_popup_bar);
    update_popup_bar();
}

void BrowserWindow::update_popup_bar()
{
    if (!m_popup_bar)
        return;
    auto* tab = current_tab();
    if (!tab)
        return;
    auto title = tab->title().isEmpty() ? QStringLiteral("Popup") : tab->title();
    m_popup_title->setText(m_popup_title->fontMetrics().elidedText(title, Qt::ElideRight, m_popup_title->maximumWidth()));
    if (tab->is_loaded()) {
        auto url = tab->view().url();
        auto host = url.host().has_value() ? qstring_from_ak_string(url.serialized_host()) : qstring_from_ak_string(url.serialize());
        m_popup_domain->setText(host);
        m_popup_domain->setToolTip(qstring_from_ak_string(url.serialize()));
    }
}

void BrowserWindow::open_popup_as_tab()
{
    auto index = m_tabs_container->current_index();
    if (index < 0)
        return;

    BrowserWindow* target = nullptr;
    for (auto* widget : QApplication::topLevelWidgets()) {
        auto* window = qobject_cast<BrowserWindow*>(widget);
        if (window && window != this && window->is_popup_window() == IsPopupWindow::No && window->is_private() == m_is_private) {
            target = window;
            break;
        }
    }

    if (!target) {
        WindowConfiguration configuration {
            .x = Web::DevicePixels { pos().x() },
            .y = Web::DevicePixels { pos().y() },
            .width = Web::DevicePixels { max(width(), 1000) },
            .height = Web::DevicePixels { max(height(), 720) },
        };
        target = &Application::the().new_window({}, configuration, IsPopupWindow::No, m_is_private, {}, ShowWindow::No);
    }

    move_tab_to_window(index, *target, target->tab_count());
    target->show();
    target->activateWindow();
    target->raise();
    close();
}

void BrowserWindow::update_popup_bar_style()
{
    if (!m_popup_bar)
        return;
    auto const& chrome = Theme::chrome(*this);
    auto const& panel = Theme::panel();
    m_popup_bar->setStyleSheet(QStringLiteral("#FlameBirdPopupBar { background: %1; border-bottom: 1px solid %2; }")
            .arg(chrome.toolbar.name(QColor::HexArgb), chrome.divider.name(QColor::HexArgb)));
    m_popup_title->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(panel.text.name()));
    m_popup_domain->setStyleSheet(QStringLiteral("color: %1;").arg(panel.muted.name()));
    auto button_style = QStringLiteral("QPushButton { border: 1px solid %1; border-radius: 6px; padding: 3px 10px; background: %2; color: %3; }"
                                       " QPushButton:hover { background: %4; }")
                            .arg(chrome.divider.name(QColor::HexArgb), panel.control.name(QColor::HexArgb), panel.text.name(), chrome.hover.name(QColor::HexArgb));
    m_popup_copy_button->setStyleSheet(button_style);
    m_popup_open_tab_button->setStyleSheet(button_style);
}

}
