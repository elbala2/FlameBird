/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The media center in the sidebar, with the video in Picture-in-Picture.

#include <AK/TemporaryChange.h>
#include <AK/Array.h>
#include <AK/Function.h>
#include <AK/QuickSort.h>
#include <AK/ScopeGuard.h>
#include <AK/StdLibExtras.h>
#include <AK/kmalloc.h>
#include <LibCore/EventLoop.h>
#include <LibWebView/HistoryStore.h>
#include <UI/Qt/AllTabsPopover.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/Bookmarks.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/FlameBird/SpaceStore.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/ChromeLayout.h>
#include <UI/Qt/ChromeStyle.h>
#if defined(USE_DIRECTX)
#    include <UI/Qt/FloatingSurfaceLayer.h>
#endif
#include <UI/Qt/Icon.h>
#include <UI/Qt/LadybirdButton.h>
#include <UI/Qt/FlameBird/MediaCard.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/SessionStore.h>
#include <UI/Qt/FlameBird/SidebarButtons.h>
#if defined(AK_OS_MACOS)
#    include <UI/Qt/MacWindow.h>
#endif
#include <UI/Qt/HiddenPageSizing.h>
#include <UI/Qt/Menu.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/Popover.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/TabBar.h>
#include <UI/Qt/Theme.h>
#if defined(LADYBIRD_HAS_WAYLAND_CLIENT)
#    include <UI/Qt/WaylandWindow.h>
#endif
#include <UI/Qt/WindowControlButton.h>
#include <UI/Qt/WindowControlsReveal.h>

#include <QApplication>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDataStream>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEasingCurve>
#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLayoutItem>
#include <QLinearGradient>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStaticText>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWindow>
#include <QtMath>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/FlameBird/SidebarFolders.h>
#include <UI/Qt/FlameBird/SidebarMetrics.h>
#include <UI/Qt/FlameBird/SidebarPipFrame.h>
#include <UI/Qt/FlameBird/TabBarInternals.h>

namespace Ladybird {

using namespace FlameBird;

// The window that the sidebar's Picture-in-Picture view goes to when it is taken out of the sidebar. It
// floats over other windows and keeps the video's shape; closing it brings the video back to the sidebar.
class SidebarPipPopout final : public QWidget {
public:
    SidebarPipPopout(QWidget& owner, Gfx::IntSize aspect_ratio)
        : QWidget(nullptr, Qt::Window | Qt::WindowStaysOnTopHint)
        , m_owner(&owner)
    {
        setAttribute(Qt::WA_DeleteOnClose, false);
        setWindowTitle("Picture-in-Picture");
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        set_aspect_ratio(aspect_ratio);
        auto width = 420;
        resize(width, (width * m_aspect_ratio.height()) / m_aspect_ratio.width());
        // It starts by the owner's window, toward its bottom right.
        if (auto* window = owner.window()) {
            auto frame = window->frameGeometry();
            move(frame.right() - this->width() - 32, frame.bottom() - height() - 48);
        }
    }

    Function<void()> on_close;

    void set_aspect_ratio(Gfx::IntSize aspect_ratio)
    {
        if (aspect_ratio.width() <= 0 || aspect_ratio.height() <= 0)
            aspect_ratio = { 16, 9 };
        m_aspect_ratio = aspect_ratio;
        if (isVisible())
            resize(width(), (width() * m_aspect_ratio.height()) / m_aspect_ratio.width());
    }

private:
    virtual void closeEvent(QCloseEvent* event) override
    {
        event->ignore();
        if (on_close)
            on_close();
    }

    QPointer<QWidget> m_owner;
    Gfx::IntSize m_aspect_ratio { 16, 9 };
};

void TabWidget::set_sidebar_pip_widget(QWidget* widget, Gfx::IntSize aspect_ratio)
{
    if (m_sidebar_pip && m_sidebar_pip != widget)
        clear_sidebar_pip_widget(m_sidebar_pip);
    m_sidebar_pip = widget;
    m_sidebar_pip_aspect_ratio = aspect_ratio;
    widget->setParent(m_sidebar_pip_frame);
    m_sidebar_pip_frame->layout()->addWidget(widget);
    m_sidebar_pip_frame->set_aspect_ratio(aspect_ratio);
    widget->show();
    update_media_center();
}

void TabWidget::clear_sidebar_pip_widget(QWidget* widget)
{
    if (m_sidebar_pip == widget) {
        m_sidebar_pip = nullptr;
        if (m_sidebar_pip_popout) {
            m_sidebar_pip_popout->hide();
            m_sidebar_pip_popout->deleteLater();
            m_sidebar_pip_popout = nullptr;
        }
    }
    if (widget)
        widget->deleteLater();
    update_media_center();
}

void TabWidget::set_sidebar_pip_aspect_ratio(Gfx::IntSize aspect_ratio)
{
    m_sidebar_pip_aspect_ratio = aspect_ratio;
    m_sidebar_pip_frame->set_aspect_ratio(aspect_ratio);
    if (auto* popout = static_cast<SidebarPipPopout*>(m_sidebar_pip_popout.data()))
        popout->set_aspect_ratio(aspect_ratio);
}

// The same view moves to a window of its own and back, so the video plays on without a break.
void TabWidget::pop_out_sidebar_pip()
{
    if (!m_sidebar_pip || m_sidebar_pip_popout)
        return;
    auto* popout = new SidebarPipPopout(*this, m_sidebar_pip_aspect_ratio);
    popout->on_close = [this] { return_sidebar_pip(); };
    m_sidebar_pip_frame->layout()->removeWidget(m_sidebar_pip);
    m_sidebar_pip->setParent(popout);
    popout->layout()->addWidget(m_sidebar_pip);
    m_sidebar_pip->show();
    m_sidebar_pip_popout = popout;
    popout->show();
    popout->raise();
    update_media_center();
}

void TabWidget::return_sidebar_pip()
{
    if (!m_sidebar_pip_popout)
        return;
    auto* popout = m_sidebar_pip_popout.data();
    m_sidebar_pip_popout = nullptr;
    if (m_sidebar_pip) {
        popout->layout()->removeWidget(m_sidebar_pip);
        m_sidebar_pip->setParent(m_sidebar_pip_frame);
        m_sidebar_pip_frame->layout()->addWidget(m_sidebar_pip);
        m_sidebar_pip->show();
    }
    popout->hide();
    popout->deleteLater();
    m_media_card->set_expanded(true);
    update_media_center();
}

Tab* TabWidget::media_card_tab() const
{
    if (m_media_tab && index_of(m_media_tab) >= 0)
        return m_media_tab;
    return nullptr;
}

// What the media center shows is rebuilt whenever the playing media or a tab's sound changes. The video
// frame stays, as it holds a live view.
void TabWidget::update_media_center()
{
    if (!m_media_center)
        return;
    auto* window = qobject_cast<BrowserWindow*>(this->window());

    auto* rows_layout = m_media_center_rows->layout();
    while (auto* item = rows_layout->takeAt(0)) {
        if (auto* widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto hover = QColor(text.red(), text.green(), text.blue(), 56);
    auto button_style = QStringLiteral("QToolButton { border: none; border-radius: 6px; padding: 2px 4px; color: %1; background: transparent; } "
                                       "QToolButton:hover { background: %2; }")
                            .arg(text.name(QColor::HexArgb), hover.name(QColor::HexArgb));
    auto make_button = [&](QWidget* parent, QString const& glyph, QString const& tool_tip) {
        auto* button = new QToolButton(parent);
        button->setText(glyph);
        button->setToolTip(tool_tip);
        button->setAccessibleName(tool_tip);
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoRaise(true);
        button->setStyleSheet(button_style);
        return button;
    };

    // What is playing, with its controls.
    auto const& state = Application::the().media_session_state();
    auto shows_now_playing = state.has_value() && (!state->title.is_empty() || state->playback_state != Web::Bindings::MediaSessionPlaybackState::None);
    m_media_card->set_state(state);

    // The tabs that make sound, or that were muted while they did.
    auto audible_tabs = 0;
    if (window) {
        for (int index = 0; index < count(); ++index) {
            auto* tab = this->tab(index);
            if (!tab || !tab->is_loaded())
                continue;
            auto muted = tab->view().page_mute_state() == Web::HTML::MuteState::Muted;
            if (!muted && !tab->view().tab_indicator_visible(WebView::TabIndicator::PlayingAudio))
                continue;
            ++audible_tabs;
            // The card's volume is for the tab that plays, preferring the one in view.
            if (!m_media_tab || index_of(m_media_tab) < 0 || index == current_index() || !m_media_tab->is_loaded())
                m_media_tab = tab;

            auto* row = new QWidget(m_media_center_rows);
            auto* row_layout = new QHBoxLayout(row);
            row_layout->setContentsMargins(0, 0, 0, 0);
            row_layout->setSpacing(2);
            auto* go_to_tab = make_button(row, {}, "Go to tab");
            go_to_tab->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            go_to_tab->setIcon(m_tab_bar->tabIcon(index));
            go_to_tab->setText(go_to_tab->fontMetrics().elidedText(m_tab_bar->tabText(index), Qt::ElideRight, 150));
            go_to_tab->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            go_to_tab->setStyleSheet(button_style + QStringLiteral(" QToolButton { text-align: left; }"));
            QPointer<Tab> tab_pointer = tab;
            connect(go_to_tab, &QToolButton::clicked, this, [this, tab_pointer] {
                if (tab_pointer)
                    set_current_tab(tab_pointer);
            });
            row_layout->addWidget(go_to_tab, 1);
            auto* mute = make_button(row, muted ? QStringLiteral("🔇") : QStringLiteral("🔊"), muted ? "Unmute tab" : "Mute tab");
            connect(mute, &QToolButton::clicked, this, [tab_pointer] {
                if (tab_pointer && tab_pointer->is_loaded())
                    tab_pointer->view().toggle_page_mute_state();
            });
            row_layout->addWidget(mute);
            rows_layout->addWidget(row);
        }
    }

    // The card stands for what plays while there is any, and for the video in Picture-in-Picture.
    auto shows_card = shows_now_playing || m_sidebar_pip;
    m_media_card->setVisible(shows_card);
    if (shows_card) {
        if (auto* tab = media_card_tab(); tab && tab->is_loaded()) {
            m_media_card->set_volume(tab->view().page_volume(), tab->view().page_mute_state() == Web::HTML::MuteState::Muted);
            m_media_card->set_fallback_preview(m_tab_bar->tabIcon(index_of(tab)));
        }
        m_media_card->set_picture_in_picture_state(m_sidebar_pip != nullptr, m_sidebar_pip_popout != nullptr);
    }
    // While the card shows, it stands for what plays, with no list of tabs under it.
    m_media_center_rows->setVisible(audible_tabs > 0 && !shows_card);
    auto has_content = shows_card || audible_tabs > 0;
    m_media_center->setVisible(has_content && m_vertical_tabs_enabled && m_vertical_tabs_expanded && m_tab_bar_visible);
}

void TabWidget::initialize_media_center()
{
    m_media_center = new QWidget(m_vertical_tab_bar_column);
    m_media_center->setObjectName("FlameBirdMediaCenter");
    m_media_center->setProperty(WINDOW_DRAG_REGION_PROPERTY, false);
    auto* media_center_layout = new QVBoxLayout(m_media_center);
    media_center_layout->setContentsMargins(8, 4, 8, 4);
    media_center_layout->setSpacing(4);
    m_media_card = new MediaCard(m_media_center);
    m_media_card->setVisible(false);
    media_center_layout->addWidget(m_media_card);
    m_sidebar_pip_frame = new SidebarPipFrame(m_media_card);
    m_sidebar_pip_frame->setVisible(false);
    m_media_card->set_picture_in_picture_frame(*m_sidebar_pip_frame);
    m_media_card->on_volume_change = [this](float volume) {
        if (auto* tab = media_card_tab(); tab && tab->is_loaded())
            tab->view().set_page_volume(volume);
    };
    m_media_card->on_mute_toggle = [this] {
        if (auto* tab = media_card_tab(); tab && tab->is_loaded())
            tab->view().toggle_page_mute_state();
    };
    m_media_card->on_picture_in_picture_request = [] {
        if (auto* hub = HubConnection::the_if_connected())
            hub->async_media_session_action(Web::Bindings::MediaSessionAction::Enterpictureinpicture, {}, {}, {});
    };
    m_media_card->on_pop_out = [this] { pop_out_sidebar_pip(); };
    m_media_card->on_return_to_sidebar = [this] { return_sidebar_pip(); };
    m_media_center_rows = new QWidget(m_media_center);
    auto* media_center_rows_layout = new QVBoxLayout(m_media_center_rows);
    media_center_rows_layout->setContentsMargins(0, 0, 0, 0);
    media_center_rows_layout->setSpacing(2);
    media_center_layout->addWidget(m_media_center_rows);
    m_media_center->setVisible(false);
}

}
