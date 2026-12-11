/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// FlameBird: The spaces in the sidebar: their switcher, the button before the tabs along the top, and the change between them.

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
#include <QDateTime>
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
using namespace FlameBird::TabBarInternals;

// One round button per space, the current one filled with the accent, and one more to add a space. A
// space's button has a menu to rename or delete it, and the wheel over the row moves between the spaces.
class SpaceSwitcherButton final : public QToolButton {
public:
    using QToolButton::QToolButton;

    Function<void(QWheelEvent const&)> on_wheel;

private:
    virtual void wheelEvent(QWheelEvent* event) override
    {
        if (on_wheel)
            on_wheel(*event);
        event->accept();
    }
};

// A space at the foot of the sidebar is just its icon. The current one is drawn in full, with a dot below
// it in the accent color; the others are quieter until hovered.
class SpaceDotButton final : public QToolButton {
public:
    SpaceDotButton(QWidget* parent, QPixmap icon, QPixmap muted_icon, bool current)
        : QToolButton(parent)
        , m_icon(AK::move(icon))
        , m_muted_icon(AK::move(muted_icon))
        , m_current(current)
    {
        setFixedSize(30, 32);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

    Function<void(QWheelEvent const&)> on_wheel;

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
        auto hovered = underMouse();
        if (hovered || isDown()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(text.red(), text.green(), text.blue(), isDown() ? 44 : 28));
            painter.drawRoundedRect(QRectF(2, 1, width() - 4, height() - 7), 8, 8);
        }
        auto const& pixmap = (m_current || hovered) ? m_icon : m_muted_icon;
        auto side = pixmap.width() / pixmap.devicePixelRatio();
        painter.drawPixmap(QPointF((width() - side) / 2.0, ((height() - 6) - side) / 2.0 + 1), pixmap);
        if (m_current) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(Theme::accent());
            painter.drawEllipse(QPointF(width() / 2.0, height() - 3.0), 2.0, 2.0);
        }
    }

    virtual void wheelEvent(QWheelEvent* event) override
    {
        if (on_wheel)
            on_wheel(*event);
        event->accept();
    }

    QPixmap m_icon;
    QPixmap m_muted_icon;
    bool m_current { false };
};

void TabWidget::update_space_switcher()
{
    if (!m_space_switcher)
        return;
    auto* window = qobject_cast<BrowserWindow*>(this->window());
    if (!window)
        return;

    auto* layout = m_space_switcher->layout();
    while (auto* item = layout->takeAt(0)) {
        if (auto* widget = item->widget())
            widget->deleteLater();
        delete item;
    }

    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto quiet_text = QColor(text.red(), text.green(), text.blue(), 120);
    auto device_pixel_ratio = m_space_switcher->devicePixelRatioF();

    QPointer<BrowserWindow> window_pointer = window;
    auto wheel = [this]() -> Function<void(QWheelEvent const&)> {
        return [self = QPointer<TabWidget> { this }](QWheelEvent const& event) {
            if (self)
                self->wheel_between_spaces(event);
        };
    };

    auto current_id = window->current_space_id();
    m_space_colors.clear();
    if (auto current = Application::space_store().find(current_id); current.has_value() && !m_is_private_window) {
        for (auto const& color : current->colors)
            m_space_colors.append(SpaceTheme::color_from_hex(qstring_from_ak_string(color)));
    }
    m_vertical_tab_bar_column->update();
    m_tab_bar_row->update();
    m_toolbar->update();
    m_tab_bar->update();
    update_split_chrome();
    // The spaces sit centered, and a quiet button after them makes another.
    as<QHBoxLayout>(*layout).addStretch(1);
    for (auto const& space : Application::space_store().spaces()) {
        auto* button = new SpaceDotButton(m_space_switcher, space_icon_pixmap(space, text, 18, device_pixel_ratio), space_icon_pixmap(space, quiet_text, 18, device_pixel_ratio), space.id == current_id);
        button->setToolTip(qstring_from_ak_string(space.name));
        button->setAccessibleName(qstring_from_ak_string(space.name));
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        button->on_wheel = wheel();
        connect(button, &QToolButton::clicked, this, [window_pointer, id = space.id] {
            if (window_pointer)
                window_pointer->switch_to_space(id);
        });
        connect(button, &QWidget::customContextMenuRequested, this, [this, button, window_pointer, id = space.id](QPoint position) {
            QMenu menu(this);
            menu.addAction("Edit Space…", [window_pointer, id] {
                if (window_pointer)
                    window_pointer->edit_space(id);
            });
            menu.addAction("Theme Colors…", [window_pointer, id] {
                if (window_pointer)
                    window_pointer->choose_space_colors(id);
            });
            menu.addSeparator();
            auto* delete_action = menu.addAction("Delete Space…", [window_pointer, id] {
                if (window_pointer)
                    window_pointer->delete_space(id);
            });
            delete_action->setEnabled(Application::space_store().spaces().size() > 1);
            menu.exec(button->mapToGlobal(position));
        });
        layout->addWidget(button);
    }
    {
        auto plus = Ladybird::create_chrome_icon_pixmap(ChromeIcon::NewTab, quiet_text, device_pixel_ratio);
        auto plus_hovered = Ladybird::create_chrome_icon_pixmap(ChromeIcon::NewTab, text, device_pixel_ratio);
        auto* new_space = new SpaceDotButton(m_space_switcher, plus_hovered, plus, false);
        new_space->setToolTip("New Space…");
        new_space->setAccessibleName("New Space");
        new_space->on_wheel = wheel();
        connect(new_space, &QToolButton::clicked, this, [window_pointer] {
            if (window_pointer)
                window_pointer->create_space();
        });
        layout->addWidget(new_space);
    }
    as<QHBoxLayout>(*layout).addStretch(1);
    m_toolbar->update_space_selectors();
    install_sidebar_mouse_navigation();
    update_space_button();
}

void TabWidget::set_sidebar_contents(SidebarContents contents)
{
    if (m_sidebar_contents == contents)
        return;
    m_sidebar_contents = contents;
    m_tab_bar->set_shows_sidebar_folders(contents.folders);
    m_tab_bar->set_pinned_tabs_in_rows((m_vertical_tabs_hover_expanded && !m_vertical_tabs_expanded) || !contents.essentials_as_icons);
    rebuild_layout();
}

void TabWidget::set_sidebar_buttons(Vector<String> top_ids, Vector<String> foot_ids)
{
    if (m_sidebar_top_buttons == top_ids && m_toolbar->sidebar_button_ids() == foot_ids)
        return;
    m_sidebar_top_buttons = AK::move(top_ids);
    m_toolbar->set_sidebar_buttons(AK::move(foot_ids));
    if (m_vertical_tabs_expanded && toolbar_is_in_sidebar())
        rebuild_layout();
}

// A touchpad sends a swipe as many small steps, and a wheel turned briskly as several notches in a row. Either moves
// one space only: the steps add up to a notch's worth, and then the rest of the gesture, or of the turn, is let go.
void TabWidget::wheel_between_spaces(QWheelEvent const& event)
{
    static constexpr int NOTCH = 120;
    static constexpr i64 SETTLE_MS = 350;
    if (event.phase() == Qt::ScrollMomentum)
        return;
    auto now = QDateTime::currentMSecsSinceEpoch();
    auto since_last_event = now - m_space_wheel_last_event_ms;
    m_space_wheel_last_event_ms = now;
    if (event.phase() == Qt::ScrollBegin || event.phase() == Qt::ScrollEnd || since_last_event > SETTLE_MS) {
        m_space_wheel_delta = 0;
        m_space_wheel_switched = false;
    }
    auto angle = event.angleDelta();
    auto delta = qAbs(angle.x()) > qAbs(angle.y()) ? angle.x() : angle.y();
    if (m_space_wheel_switched || delta == 0)
        return;
    m_space_wheel_delta += delta;
    if (qAbs(m_space_wheel_delta) < NOTCH)
        return;
    auto direction = m_space_wheel_delta > 0 ? -1 : 1;
    m_space_wheel_delta = 0;
    m_space_wheel_switched = true;
    if (auto* window = qobject_cast<BrowserWindow*>(this->window()))
        window->switch_to_adjacent_space(direction);
}

void TabWidget::update_space_button()
{
    auto* window = qobject_cast<BrowserWindow*>(this->window());
    if (!window)
        return;
    if (!m_space_button) {
        auto* button = new SpaceSwitcherButton(m_tab_bar_row);
        button->setObjectName("FlameBirdSpaceButton");
        button->setProperty(WINDOW_DRAG_REGION_PROPERTY, false);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        button->setPopupMode(QToolButton::InstantPopup);
        QPointer<BrowserWindow> window_pointer = window;
        button->on_wheel = [self = QPointer<TabWidget> { this }](QWheelEvent const& event) {
            if (self)
                self->wheel_between_spaces(event);
        };
        auto* menu = new QMenu(button);
        connect(menu, &QMenu::aboutToShow, this, [menu, window_pointer] {
            if (!window_pointer)
                return;
            window_pointer->fill_space_menu(*menu);
            menu->addSeparator();
            menu->addAction("Customize Tabs and Sidebar…", [window_pointer] {
                if (window_pointer)
                    window_pointer->show_customize_sidebar();
            });
        });
        button->setMenu(menu);
        m_space_button = button;
        if (m_sidebar_mouse_navigation_filter)
            m_space_button->installEventFilter(m_sidebar_mouse_navigation_filter);
    }

    auto current_id = window->current_space_id();
    auto space = Application::space_store().find(current_id);
    auto name = space.has_value() ? qstring_from_ak_string(space->name) : QStringLiteral("Space");
    auto button_text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    m_space_button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_space_button->setIconSize({ 16, 16 });
    m_space_button->setIcon(space.has_value() ? space_icon(*space, button_text, 16, m_space_button->devicePixelRatioF()) : QIcon());
    m_space_button->setText(name);
    m_space_button->setToolTip("Spaces — the wheel moves between them");

    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    m_space_button->setStyleSheet(QStringLiteral("QToolButton { border: none; border-radius: 9px; padding: 3px 10px; background: %1; color: %2; font-weight: 600; }"
                                                 " QToolButton:hover { background: %3; } QToolButton::menu-indicator { image: none; width: 0; }")
            .arg(QColor(text.red(), text.green(), text.blue(), 24).name(QColor::HexArgb), text.name(QColor::HexArgb), QColor(text.red(), text.green(), text.blue(), 48).name(QColor::HexArgb)));
    auto shows = m_sidebar_contents.space_switcher && !m_is_private_window && !m_vertical_tabs_enabled;
    m_space_button->setVisible(shows);
}

// The mouse's back and forward buttons move between the spaces while the pointer is over the sidebar.
class SidebarMouseNavigationFilter final : public QObject {
public:
    explicit SidebarMouseNavigationFilter(TabWidget& tab_widget)
        : QObject(&tab_widget)
        , m_tab_widget(tab_widget)
    {
    }

private:
    virtual bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick)
            return false;
        auto button = static_cast<QMouseEvent*>(event)->button();
        if (button != Qt::BackButton && button != Qt::ForwardButton)
            return false;
        if (auto* window = qobject_cast<BrowserWindow*>(m_tab_widget.window()))
            window->switch_to_adjacent_space(button == Qt::BackButton ? -1 : 1);
        return true;
    }

    TabWidget& m_tab_widget;
};

void TabWidget::install_sidebar_mouse_navigation()
{
    if (!m_sidebar_mouse_navigation_filter)
        m_sidebar_mouse_navigation_filter = new SidebarMouseNavigationFilter(*this);
    m_vertical_tab_bar_column->installEventFilter(m_sidebar_mouse_navigation_filter);
    for (auto* child : m_vertical_tab_bar_column->findChildren<QWidget*>())
        child->installEventFilter(m_sidebar_mouse_navigation_filter);
    // With the tabs along the top, the strip does the same.
    m_tab_bar_row->installEventFilter(m_sidebar_mouse_navigation_filter);
    m_tab_bar->installEventFilter(m_sidebar_mouse_navigation_filter);
    if (m_space_button)
        m_space_button->installEventFilter(m_sidebar_mouse_navigation_filter);
}

bool TabWidget::sidebar_contains(QPoint global_position) const
{
    if (!m_vertical_tab_bar_column->isVisible() || m_tab_bar->tab_layout() == TabLayout::Horizontal)
        return false;
    return m_vertical_tab_bar_column->rect().contains(m_vertical_tab_bar_column->mapFromGlobal(global_position));
}

// The whole sidebar as one space leaves and the next comes in. The two lie side by side and slide together,
// like pages, so that the sidebar's colors, essentials, folders and tabs all go with their space.
class SpaceSlide final : public QWidget {
public:
    SpaceSlide(QWidget& parent, QPixmap old_contents)
        : QWidget(&parent)
        , m_old_contents(AK::move(old_contents))
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(parent.rect());
    }

    void set_new_contents(QPixmap new_contents, int direction)
    {
        m_new_contents = AK::move(new_contents);
        m_direction = direction >= 0 ? 1 : -1;
    }

    void set_progress(qreal progress)
    {
        m_progress = progress;
        update();
    }

private:
    // The spaces slide as separate pages, with a gap between them in which the window shows.
    static constexpr int PAGE_GAP = 16;
    static constexpr qreal PAGE_RADIUS = 12;
    static constexpr int PAGE_SHADOW_RINGS = 7;
    static constexpr int PAGE_SHADOW_ALPHA = 46;

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setClipRect(rect());
        if (m_new_contents.isNull()) {
            painter.drawPixmap(QPointF(0, 0), m_old_contents);
            return;
        }
        auto window = parentWidget() ? parentWidget()->palette().color(QPalette::Window) : palette().color(QPalette::Window);
        painter.fillRect(rect(), window.lightness() < 128 ? window.darker(140) : window.darker(112));

        // Each page rounds its corners while it moves, and the gap is as wide at every moment of the slide.
        auto travel = width() + PAGE_GAP;
        auto offset = travel * m_progress;
        auto rounding = PAGE_RADIUS * min(1.0, 4 * min(m_progress, 1.0 - m_progress));
        auto draw_page = [&](QPixmap const& page, qreal x, qreal opacity) {
            // Each page casts a soft shadow into the gap, so that the spaces read as cards.
            auto shadow_strength = min(1.0, 4 * min(m_progress, 1.0 - m_progress));
            if (shadow_strength > 0) {
                painter.save();
                painter.setPen(Qt::NoPen);
                for (int ring = PAGE_SHADOW_RINGS; ring >= 1; --ring) {
                    auto alpha = qRound((PAGE_SHADOW_ALPHA * shadow_strength * opacity) / ring);
                    painter.setBrush(QColor(0, 0, 0, alpha));
                    QRectF ring_rect(x - ring, -ring + 2, width() + (2 * ring), height() + (2 * ring));
                    painter.drawRoundedRect(ring_rect, rounding + ring, rounding + ring);
                }
                painter.restore();
            }
            QPainterPath clip;
            clip.addRoundedRect(QRectF(x, 0, width(), height()), rounding, rounding);
            painter.save();
            painter.setClipPath(clip, Qt::IntersectClip);
            painter.setOpacity(opacity);
            painter.drawPixmap(QPointF(x, 0), page);
            painter.restore();
        };
        // The leaving space dims a little as it goes, so that the coming one reads as in front.
        draw_page(m_old_contents, -m_direction * offset, 1.0 - (0.35 * m_progress));
        draw_page(m_new_contents, m_direction * (travel - offset), 1.0);
    }

    QPixmap m_old_contents;
    QPixmap m_new_contents;
    int m_direction { 1 };
    qreal m_progress { 0 };
};

QWidget* TabWidget::space_change_target() const
{
    if (m_tab_bar->tab_layout() != TabLayout::Horizontal)
        return m_vertical_tab_bar_column->isVisible() ? m_vertical_tab_bar_column : nullptr;
    return m_tab_bar_row->isVisible() ? m_tab_bar_row : nullptr;
}

Vector<QWidget*> TabWidget::space_change_targets() const
{
    Vector<QWidget*> targets;
    if (auto* target = space_change_target())
        targets.append(target);
    // The toolbar and bookmarks bar show the space's current tab too, so they go with it unless the sidebar holds them.
    auto add = [&](QWidget* widget) {
        if (!widget || !widget->isVisible() || widget->width() <= 0 || widget->height() <= 0)
            return;
        for (auto* target : targets) {
            if (target == widget || target->isAncestorOf(widget))
                return;
        }
        targets.append(widget);
    };
    add(m_toolbar);
    add(m_bookmarks_bar);
    return targets;
}

// A picture of a part of the chrome as it shows. The address field's panel floats over the window rather
// than inside it, so it is pictured into the part it lies over, and slides with it.
QPixmap TabWidget::picture_for_space_change(QWidget& target) const
{
    auto picture = target.grab();
    auto* panel = m_toolbar->field_panel();
    if (!panel || !panel->isVisible() || panel->size().isEmpty() || panel->parentWidget() == nullptr)
        return picture;
    // NB: The panel's parent is the window, which holds the target, so the panel's place is mapped down into the target.
    auto panel_rect = QRect(target.mapFrom(panel->parentWidget(), panel->pos()), panel->size());
    if (!panel_rect.intersects(target.rect()))
        return picture;
    // NB: grab() would fill the panel with the window's background first, which shows as a dark box where the panel
    //     is see-through. Only what the panel and the field paint is pictured.
    auto device_pixel_ratio = picture.devicePixelRatio();
    QPixmap panel_picture(panel->size() * device_pixel_ratio);
    panel_picture.setDevicePixelRatio(device_pixel_ratio);
    panel_picture.fill(Qt::transparent);
    panel->render(&panel_picture, QPoint(), QRegion(), QWidget::DrawChildren);
    QPainter painter(&picture);
    painter.drawPixmap(panel_rect.topLeft(), panel_picture);
    return picture;
}

void TabWidget::begin_space_change()
{
    for (auto& slide : m_space_slides) {
        if (slide)
            slide->deleteLater();
    }
    m_space_slides.clear();
    m_toolbar->set_field_panel_held(false);
    if (SystemAppearance::prefers_reduced_motion())
        return;
    // The old space stays pictured over each part of the chrome while its tabs are swapped for the new space's.
    for (auto* target : space_change_targets()) {
        auto* slide = new SpaceSlide(*target, picture_for_space_change(*target));
        slide->show();
        slide->raise();
        m_space_slides.append(slide);
    }
    // NB: The address field's panel stays shown above the slides until the new space is pictured with it, so that it
    //     never blinks out while the space changes. Then it is hidden, and its pictures slide in its place.
}

void TabWidget::animate_space_change(int direction)
{
    if (m_space_slides.is_empty()) {
        m_toolbar->set_field_panel_held(false);
        return;
    }
    auto slides = m_space_slides;

    // The new space is pictured once its tabs have been laid out.
    QTimer::singleShot(0, this, [this, slides = AK::move(slides), direction] {
        Vector<QPointer<SpaceSlide>> live_slides;
        for (auto const& pointer : slides) {
            auto* slide = static_cast<SpaceSlide*>(pointer.data());
            if (!slide || !m_space_slides.contains_slow(pointer))
                continue;
            auto* target = slide->parentWidget();
            // A part that is gone now, or moved into the sidebar, has nothing to slide to.
            if (!space_change_targets().contains_slow(target)) {
                slide->deleteLater();
                continue;
            }
            slide->hide();
            auto new_contents = picture_for_space_change(*target);
            slide->setGeometry(target->rect());
            slide->set_new_contents(AK::move(new_contents), direction);
            slide->show();
            slide->raise();
            live_slides.append(slide);
        }
        if (live_slides.is_empty()) {
            m_toolbar->set_field_panel_held(false);
            return;
        }
        m_toolbar->set_field_panel_held(true);

        // All the parts slide together, on one animation, and the address field comes back once they are done.
        auto* animation = new QVariantAnimation(live_slides.first().data());
        animation->setDuration(380);
        animation->setEasingCurve(Motion::enter_easing());
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        connect(animation, &QVariantAnimation::valueChanged, animation, [live_slides](QVariant const& value) {
            for (auto const& slide : live_slides) {
                if (slide)
                    slide->set_progress(value.toReal());
            }
        });
        QPointer<TabWidget> self = this;
        connect(animation, &QVariantAnimation::finished, animation, [self, live_slides] {
            for (auto const& slide : live_slides) {
                if (slide)
                    slide->deleteLater();
            }
            if (self)
                self->m_toolbar->set_field_panel_held(false);
        });
        animation->start();
    });
}

// The menu and window buttons go to the sidebar's foot when the user put them there, rather than in its top row.
void TabWidget::initialize_sidebar_footer()
{
    m_toolbar->sidebar_footer_widget_for_id = [this](StringView id) -> QWidget* {
        if (!toolbar_is_in_sidebar())
            return nullptr;
        if (id == SIDEBAR_MENU_ID) {
            if (m_sidebar_top_buttons.contains_slow(SIDEBAR_MENU_ID))
                return nullptr;
            m_ladybird_button->set_tile_vertical_offset(0);
            return m_ladybird_buttons;
        }
        if (id == SIDEBAR_WINDOW_CONTROLS_ID) {
            if (use_native_macos_window_controls() || m_sidebar_top_buttons.contains_slow(SIDEBAR_WINDOW_CONTROLS_ID) || m_vertical_tabs_toggling || !m_window_controls_visible)
                return nullptr;
            return m_window_controls;
        }
        return nullptr;
    };
}

// The sidebar's sections below the tabs: the space's bookmarks, the switcher between spaces and the media center.
void TabWidget::initialize_sidebar_sections()
{
    // Reuse the existing bookmark actions and nested menus in the expanded sidebar. This keeps bookmark
    // editing, drag-and-drop, and persistence identical to the normal bookmarks bar while giving Essentials a
    // dedicated folder area below the tabs.
    m_sidebar_bookmarks_bar = new BookmarksBar(m_vertical_tab_bar_column);
    m_sidebar_bookmarks_bar->setObjectName("FlameBirdSidebarBookmarks");
    m_sidebar_bookmarks_bar->setOrientation(Qt::Vertical);
    m_sidebar_bookmarks_bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_sidebar_bookmarks_bar->setMaximumHeight(220);
    m_sidebar_bookmarks_bar->setVisible(false);
    m_sidebar_bookmarks_bar->set_is_sidebar(true);
    m_sidebar_bookmarks_bar->setProperty(WINDOW_DRAG_REGION_PROPERTY, false);

    m_sidebar_bookmarks_add_button = new QToolButton(m_vertical_tab_bar_column);
    m_sidebar_bookmarks_add_button->setText("+");
    m_sidebar_bookmarks_add_button->setToolTip("Create bookmark folder");
    m_sidebar_bookmarks_add_button->setAccessibleName("Create bookmark folder");
    m_sidebar_bookmarks_add_button->setAutoRaise(true);
    m_sidebar_bookmarks_add_button->setFixedHeight(28);
    m_sidebar_bookmarks_add_button->setVisible(false);
    connect(m_sidebar_bookmarks_add_button, &QToolButton::clicked, this, [this] {
        bool accepted = false;
        auto title = QInputDialog::getText(this, "New bookmark folder", "Folder name:", QLineEdit::Normal, {}, &accepted);
        if (!accepted || title.trimmed().isEmpty())
            return;
        // In a space, the folder goes into the space's own.
        auto const& root_folder_id = m_sidebar_bookmarks_bar->root_folder_id();
        Application::bookmark_store().add_folder(ak_string_from_qstring(title.trimmed()), root_folder_id.has_value() ? Optional<String const&> { *root_folder_id } : Optional<String const&> {});
    });

    m_space_switcher = new QWidget(m_vertical_tab_bar_column);
    m_space_switcher->setObjectName("FlameBirdSpaceSwitcher");
    m_space_switcher->setProperty(WINDOW_DRAG_REGION_PROPERTY, false);
    auto* space_switcher_layout = new QHBoxLayout(m_space_switcher);
    space_switcher_layout->setContentsMargins(6, 2, 6, 4);
    space_switcher_layout->setSpacing(2);
    m_space_switcher->setVisible(false);

    initialize_media_center();
}

// What the window's filter does for FlameBird's sidebar and the space's colors. True if it handled the event.
bool TabWidget::filter_sidebar_event(QObject* watched, QEvent* event)
{
    // Outside the sidebar, the toolbar takes the space's colors too. Floating over the page, it also has a
    // clear edge toward the page, as the floating sidebar does.
    if (watched == m_toolbar && event->type() == QEvent::Paint && m_toolbar->parentWidget() != m_vertical_tab_bar_column) {
        auto floats = autohides_toolbar() && m_toolbar_follows_page_column;
        if (floats || !m_space_colors.is_empty()) {
            QPainter painter(m_toolbar);
            auto const& chrome = Theme::chrome(*this);
            auto rect = QRectF(m_toolbar->rect());
            painter.fillRect(rect, chrome.toolbar);
            SpaceTheme::paint_tint(painter, rect, m_space_colors);
            if (floats) {
                painter.setRenderHint(QPainter::Antialiasing, false);
                painter.setPen(QPen(chrome.divider, 1));
                painter.drawLine(m_toolbar->rect().bottomLeft(), m_toolbar->rect().bottomRight());
            }
            return true;
        }
    }

    // The strip of tabs along the top takes the space's colors too.
    if (watched == m_tab_bar_row && event->type() == QEvent::Paint && !m_space_colors.is_empty()) {
        QPainter painter(m_tab_bar_row);
        QStyleOption option;
        option.initFrom(m_tab_bar_row);
        m_tab_bar_row->style()->drawPrimitive(QStyle::PE_Widget, &option, &painter, m_tab_bar_row);
        SpaceTheme::paint_tint(painter, QRectF(m_tab_bar_row->rect()), m_space_colors);
        return true;
    }

    // A right click on an empty part of the sidebar, or on anything in it without a menu of its own (which
    // passes the click on to the column), opens the sidebar's menu.
    if (watched == m_vertical_tab_bar_column && event->type() == QEvent::ContextMenu) {
        if (auto* window = qobject_cast<BrowserWindow*>(this->window())) {
            window->show_sidebar_context_menu(static_cast<QContextMenuEvent*>(event)->globalPos());
            return true;
        }
    }

    return false;
}

// With everything in the sidebar, its top row holds the buttons chosen in Customize Sidebar, in their order. The window
// buttons show only where they were placed: in neither row, they are hidden.
void TabWidget::lay_out_sidebar_top_row(QHBoxLayout* top_row_layout)
{
    auto has_controls = !use_native_macos_window_controls() && vertical_tabs_hold_window_controls();
    top_row_layout->setContentsMargins(SIDEBAR_TOGGLE_PAGE_SIDE_MARGIN, 0, SIDEBAR_TOGGLE_PAGE_SIDE_MARGIN, 0);
    top_row_layout->addStrut(WindowToolbar::toolbar_height(should_show_window_controls_in_tab_toolbar()));

    auto const& foot_ids = m_toolbar->sidebar_button_ids();
    bool placed_navigation = false;
    bool placed_downloads = false;
    bool previous_was_button = false;
    for (auto const& id : m_sidebar_top_buttons) {
        if (id == SIDEBAR_SPACER_ID) {
            top_row_layout->addStretch(1);
            previous_was_button = false;
            continue;
        }
        QWidget* widget = nullptr;
        if (id == SIDEBAR_MENU_ID) {
            m_ladybird_buttons->setParent(m_vertical_tab_bar_column);
            m_ladybird_button->set_tile_vertical_offset(0);
            widget = m_ladybird_buttons;
        } else if (id == SIDEBAR_WINDOW_CONTROLS_ID) {
            // NB: While the sidebar toggles, a picture of the controls floats in their place.
            if (!has_controls || m_vertical_tabs_toggling)
                continue;
            m_window_controls->setParent(m_vertical_tab_bar_column);
            widget = m_window_controls;
        } else if (id == SIDEBAR_NAVIGATION_ID) {
            auto& navigation_buttons = m_toolbar->navigation_buttons();
            placed_navigation = true;
            navigation_buttons.show();
            // NB: While the sidebar toggles, the buttons are placed by move_toolbar_with_toggling_sidebar().
            if (toggle_moves_toolbar()) {
                navigation_buttons.setParent(m_vertical_tab_bar_column);
                continue;
            }
            widget = &navigation_buttons;
        } else if (id == "downloads"sv) {
            widget = &m_toolbar->downloads_button();
            widget->setParent(m_vertical_tab_bar_column);
            placed_downloads = true;
        } else if (sidebar_button_fits_row(id, SidebarButtonRow::Top)) {
            auto* button = m_toolbar->create_sidebar_button(id, *m_vertical_tab_bar_column);
            m_sidebar_top_extra_buttons.append(button);
            widget = button;
        }
        if (!widget)
            continue;
        if (previous_was_button)
            top_row_layout->addSpacing(4);
        top_row_layout->addWidget(widget, 0, Qt::AlignVCenter);
        widget->show();
        previous_was_button = true;
    }
    if (!m_sidebar_top_buttons.contains_slow(SIDEBAR_MENU_ID) && !foot_ids.contains_slow(SIDEBAR_MENU_ID))
        m_ladybird_buttons->hide();
    if (!placed_navigation)
        m_toolbar->navigation_buttons().hide();
    m_toolbar->set_downloads_in_sidebar_top(placed_downloads);

    // The foot takes the menu or the window buttons back when it holds them.
    m_toolbar->place_sidebar_buttons();
}

// The sidebar's sections below the tabs: the media center and the switcher between spaces. The space's folders are drawn
// inside the tab bar, so the bar of bookmarks stays hidden.
void TabWidget::lay_out_sidebar_sections()
{
    m_sidebar_bookmarks_bar->setVisible(false);
    m_sidebar_bookmarks_add_button->setVisible(false);
    m_new_tab_button->setVisible(m_sidebar_contents.new_tab_button);
    m_vertical_tab_bar_column_layout->addWidget(m_media_center);
    update_media_center();
    m_space_switcher->setVisible(m_sidebar_contents.space_switcher && m_vertical_tabs_expanded && m_tab_bar_visible && !m_is_private_window);
    if (m_space_button)
        m_space_button->hide();
    m_vertical_tab_bar_column_layout->addWidget(m_space_switcher);
    install_sidebar_mouse_navigation();
}

}
