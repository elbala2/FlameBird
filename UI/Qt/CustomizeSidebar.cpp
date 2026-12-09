/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Function.h>
#include <LibWebView/Settings.h>
#include <UI/Qt/Application.h>
#include <UI/Qt/BrowserWindow.h>
#include <UI/Qt/ChromeStyle.h>
#include <UI/Qt/CustomizeSidebar.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/SidebarButtons.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/Motion.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Theme.h>

#include <QAbstractButton>
#include <QApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace Ladybird {

static constexpr qreal PANEL_RADIUS = 14;
static constexpr int PANEL_WIDTH = 440;

enum class LayoutChoice : u8 {
    AlongTheTop,
    DownTheSide,
    InTheSidebar,
};

static LayoutChoice current_layout_choice()
{
    auto const& settings = Application::settings().tab_settings();
    if (!settings.vertical_tabs_enabled)
        return LayoutChoice::AlongTheTop;
    if (settings.everything_in_sidebar)
        return LayoutChoice::InTheSidebar;
    return LayoutChoice::DownTheSide;
}

static void choose_layout(LayoutChoice choice)
{
    auto settings = Application::settings().tab_settings();
    settings.vertical_tabs_enabled = choice != LayoutChoice::AlongTheTop;
    settings.everything_in_sidebar = choice == LayoutChoice::InTheSidebar;
    Application::settings().set_tab_settings(settings);
}

// A small drawing of a window with the tabs laid out one way, to pick that layout.
class LayoutTile final : public QAbstractButton {
public:
    LayoutTile(QWidget& parent, LayoutChoice choice, QString const& label)
        : QAbstractButton(&parent)
        , m_choice(choice)
    {
        setText(label);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(124, 92);
        setFocusPolicy(Qt::TabFocus);
        setAccessibleName(label);
    }

    LayoutChoice choice() const { return m_choice; }

private:
    virtual void enterEvent(QEnterEvent* event) override
    {
        m_hovered = true;
        update();
        QAbstractButton::enterEvent(event);
    }

    virtual void leaveEvent(QEvent* event) override
    {
        m_hovered = false;
        update();
        QAbstractButton::leaveEvent(event);
    }

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& panel = Theme::panel();
        auto accent = Theme::accent();

        // The drawing of the window.
        QRectF window_rect(8, 6, width() - 16, 54);
        painter.setPen(QPen(isChecked() ? accent : (m_hovered ? panel.muted : panel.separator), isChecked() ? 2 : 1));
        painter.setBrush(panel.page);
        painter.drawRoundedRect(window_rect, 7, 7);

        auto chrome = panel.control;
        auto line = panel.muted;
        line.setAlphaF(0.55);
        auto highlight = isChecked() ? accent : panel.muted;
        painter.setPen(Qt::NoPen);
        auto inner = window_rect.adjusted(4, 4, -4, -4);
        auto draw_rows = [&](QRectF column) {
            for (int row = 0; row < 4; ++row) {
                QRectF bar(column.left() + 3, column.top() + 4 + (row * 7), column.width() - 6, 3.5);
                painter.setBrush(row == 0 ? highlight : line);
                painter.drawRoundedRect(bar, 1.5, 1.5);
            }
        };

        switch (m_choice) {
        case LayoutChoice::AlongTheTop: {
            painter.setBrush(chrome);
            painter.drawRoundedRect(QRectF(inner.left(), inner.top(), inner.width(), 14), 3, 3);
            for (int tab = 0; tab < 3; ++tab) {
                painter.setBrush(tab == 0 ? highlight : line);
                painter.drawRoundedRect(QRectF(inner.left() + 3 + (tab * 18), inner.top() + 2.5, 15, 4), 1.5, 1.5);
            }
            painter.setBrush(line);
            painter.drawRoundedRect(QRectF(inner.left() + 3, inner.top() + 9, inner.width() - 6, 3), 1.5, 1.5);
            break;
        }
        case LayoutChoice::DownTheSide: {
            auto on_left = Application::settings().tab_settings().vertical_tabs_position != WebView::VerticalTabsPosition::Right;
            painter.setBrush(chrome);
            painter.drawRoundedRect(QRectF(inner.left(), inner.top(), inner.width(), 7), 3, 3);
            painter.setBrush(line);
            painter.drawRoundedRect(QRectF(inner.left() + 3, inner.top() + 2, inner.width() - 6, 3), 1.5, 1.5);
            QRectF column(on_left ? inner.left() : inner.right() - 28, inner.top() + 9, 28, inner.height() - 9);
            painter.setBrush(chrome);
            painter.drawRoundedRect(column, 3, 3);
            draw_rows(column);
            break;
        }
        case LayoutChoice::InTheSidebar: {
            QRectF column(inner.left(), inner.top(), 26, inner.height());
            painter.setBrush(chrome);
            painter.drawRoundedRect(column, 3, 3);
            painter.setBrush(line);
            painter.drawRoundedRect(QRectF(column.left() + 3, column.top() + 3, column.width() - 6, 4), 2, 2);
            draw_rows(column.adjusted(0, 6, 0, 0));
            break;
        }
        }

        painter.setPen(isChecked() ? panel.text : panel.muted);
        auto font = ChromeStyle::chrome_title_font();
        if (isChecked())
            font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.drawText(QRect(0, 62, width(), height() - 62), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, text());
    }

    LayoutChoice m_choice;
    bool m_hovered { false };
};

// A setting that is on or off: its name, a line of detail, and a switch whose knob slides across.
class SwitchRow final : public QWidget {
public:
    SwitchRow(QWidget& parent, QString const& title, QString const& detail = {})
        : QWidget(&parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAccessibleName(title);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(10, 7, 62, 7);
        layout->setSpacing(1);
        m_title = new QLabel(title, this);
        m_detail = new QLabel(detail, this);
        m_detail->setWordWrap(true);
        m_detail->setVisible(!detail.isEmpty());
        layout->addWidget(m_title);
        layout->addWidget(m_detail);

        m_animation = new QVariantAnimation(this);
        m_animation->setDuration(Motion::BASE);
        m_animation->setEasingCurve(Motion::enter_easing());
        QObject::connect(m_animation, &QVariantAnimation::valueChanged, this, [this](QVariant const& value) {
            m_knob = value.toReal();
            update();
        });
    }

    Function<void(bool)> on_toggled;

    void set_title(QString const& title)
    {
        m_title->setText(title);
        setAccessibleName(title);
    }

    void set_detail(QString const& detail)
    {
        m_detail->setText(detail);
        m_detail->setVisible(!detail.isEmpty());
    }

    void set_checked(bool checked)
    {
        if (m_checked == checked && m_animation->state() != QAbstractAnimation::Running)
            return;
        auto target = checked ? 1.0 : 0.0;
        m_checked = checked;
        if (!isVisible() || SystemAppearance::prefers_reduced_motion()) {
            m_animation->stop();
            m_knob = target;
            update();
            return;
        }
        m_animation->stop();
        m_animation->setStartValue(m_knob);
        m_animation->setEndValue(target);
        m_animation->start();
    }

    void apply_colors()
    {
        auto const& panel = Theme::panel();
        m_title->setStyleSheet(QStringLiteral("color: %1;").arg(panel.text.name()));
        m_detail->setStyleSheet(QStringLiteral("color: %1;").arg(panel.muted.name()));
    }

private:
    virtual void enterEvent(QEnterEvent* event) override
    {
        m_hovered = true;
        update();
        QWidget::enterEvent(event);
    }

    virtual void leaveEvent(QEvent* event) override
    {
        m_hovered = false;
        update();
        QWidget::leaveEvent(event);
    }

    virtual void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
            toggle();
    }

    virtual void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            toggle();
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void toggle()
    {
        set_checked(!m_checked);
        if (on_toggled)
            on_toggled(m_checked);
    }

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& panel = Theme::panel();
        if (m_hovered || hasFocus()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(panel.control);
            painter.drawRoundedRect(QRectF(rect()), 9, 9);
        }

        QRectF track(width() - 52, (height() - 22) / 2.0, 38, 22);
        auto off = panel.separator;
        auto on = Theme::accent();
        auto mix = [&](QColor const& from, QColor const& to) {
            return QColor::fromRgbF(from.redF() + ((to.redF() - from.redF()) * m_knob), from.greenF() + ((to.greenF() - from.greenF()) * m_knob),
                from.blueF() + ((to.blueF() - from.blueF()) * m_knob), from.alphaF() + ((to.alphaF() - from.alphaF()) * m_knob));
        };
        painter.setPen(Qt::NoPen);
        painter.setBrush(mix(off, on));
        painter.drawRoundedRect(track, 11, 11);
        auto knob_x = track.left() + 3 + ((track.width() - 22) * m_knob);
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRectF(knob_x, track.top() + 3, 16, 16));
    }

    QLabel* m_title { nullptr };
    QLabel* m_detail { nullptr };
    QVariantAnimation* m_animation { nullptr };
    bool m_checked { false };
    bool m_hovered { false };
    qreal m_knob { 0 };
};

// FlameBird: the buttons at the foot of the sidebar, chosen by dragging. The strip at the top stands for the foot, in
// its order; the grid below holds the buttons that are not in it. A button dragged into the strip joins it where it is
// dropped, one dragged within it moves, and one dragged out of it leaves. A click on a button in the grid adds it, and a
// double click on one in the strip takes it out.
class SidebarButtonsEditor final : public QWidget {
public:
    explicit SidebarButtonsEditor(QWidget& parent)
        : QWidget(&parent)
    {
        setMouseTracking(true);
        setFixedWidth(PANEL_WIDTH - 32);
        update_height();
    }

    Function<void(Vector<String> const&)> on_change;

    void set_ids(Vector<String> ids)
    {
        if (m_drag.has_value() || m_ids == ids)
            return;
        m_ids = AK::move(ids);
        update_height();
        update();
    }

private:
    static constexpr int LABEL_HEIGHT = 20;
    static constexpr int STRIP_HEIGHT = 48;
    static constexpr int STRIP_TILE = 32;
    static constexpr int STRIP_GAP = 3;
    static constexpr int GRID_GAP = 6;
    static constexpr int GRID_COLUMNS = 4;
    static constexpr int GRID_TILE_HEIGHT = 62;

    struct Drag {
        String id;
        bool from_strip { false };
        QPointF position;
        bool started { false };
        QPointF press_position;
    };

    QRectF strip_rect() const { return QRectF(4, LABEL_HEIGHT, width() - 8, STRIP_HEIGHT); }
    qreal grid_top() const { return strip_rect().bottom() + 14 + LABEL_HEIGHT; }

    Vector<String> available_ids() const
    {
        Vector<String> ids;
        for (auto const& kind : sidebar_button_kinds) {
            auto id = MUST(String::from_utf8(kind.id));
            if (!m_ids.contains_slow(id))
                ids.append(id);
        }
        return ids;
    }

    QRectF strip_tile_rect(size_t index) const
    {
        auto strip = strip_rect();
        return QRectF(strip.left() + 6 + (index * (STRIP_TILE + STRIP_GAP)), strip.top() + ((STRIP_HEIGHT - STRIP_TILE) / 2.0), STRIP_TILE, STRIP_TILE);
    }

    QRectF grid_tile_rect(size_t index) const
    {
        auto tile_width = (width() - 8 - ((GRID_COLUMNS - 1) * GRID_GAP)) / static_cast<qreal>(GRID_COLUMNS);
        auto column = index % GRID_COLUMNS;
        auto row = index / GRID_COLUMNS;
        return QRectF(4 + (column * (tile_width + GRID_GAP)), grid_top() + (row * (GRID_TILE_HEIGHT + GRID_GAP)), tile_width, GRID_TILE_HEIGHT);
    }

    void update_height()
    {
        auto rows = max<size_t>(1, (sidebar_button_kinds.size() + GRID_COLUMNS - 1) / GRID_COLUMNS);
        setFixedHeight(static_cast<int>(grid_top() + (rows * (GRID_TILE_HEIGHT + GRID_GAP)) + 4));
    }

    // The strip's tiles as laid out while dragging, without the one being dragged.
    Vector<String> strip_ids_without_drag() const
    {
        Vector<String> ids;
        for (auto const& id : m_ids) {
            if (m_drag.has_value() && m_drag->started && m_drag->from_strip && m_drag->id == id)
                continue;
            ids.append(id);
        }
        return ids;
    }

    bool drag_is_over_strip() const
    {
        return m_drag.has_value() && m_drag->started && strip_rect().adjusted(-12, -16, 12, 16).contains(m_drag->position);
    }

    size_t insertion_index() const
    {
        auto ids = strip_ids_without_drag();
        size_t index = 0;
        for (; index < ids.size(); ++index) {
            if (m_drag->position.x() < strip_tile_rect(index).center().x())
                break;
        }
        return index;
    }

    struct Hit {
        String id;
        bool in_strip { false };
    };

    Optional<Hit> hit_at(QPointF point) const
    {
        for (size_t index = 0; index < m_ids.size(); ++index) {
            if (strip_tile_rect(index).contains(point))
                return Hit { m_ids[index], true };
        }
        auto available = available_ids();
        for (size_t index = 0; index < available.size(); ++index) {
            if (grid_tile_rect(index).contains(point))
                return Hit { available[index], false };
        }
        return {};
    }

    void changed()
    {
        update_height();
        update();
        if (on_change)
            on_change(m_ids);
    }

    void paint_icon(QPainter& painter, StringView id, QRectF const& area, QColor const& color) const
    {
        auto const* kind = find_sidebar_button_kind(id);
        if (!kind)
            return;
        auto icon = create_chrome_icon(kind->icon, color);
        QRectF glyph(area.center().x() - 9, area.center().y() - 9, 18, 18);
        icon.paint(&painter, glyph.toAlignedRect());
    }

    void paint_grid_tile(QPainter& painter, StringView id, QRectF const& rect, bool hovered, qreal opacity = 1.0) const
    {
        auto const& panel = Theme::panel();
        auto const* kind = find_sidebar_button_kind(id);
        if (!kind)
            return;
        painter.save();
        painter.setOpacity(opacity);
        painter.setPen(QPen(panel.separator_soft, 1));
        painter.setBrush(hovered ? panel.pressed : panel.control);
        painter.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 9, 9);
        paint_icon(painter, id, QRectF(rect.left(), rect.top() + 6, rect.width(), 26), panel.body);
        auto font = this->font();
        font.setPointSizeF(font.pointSizeF() * 0.85);
        painter.setFont(font);
        painter.setPen(panel.muted);
        auto label = QFontMetrics(font).elidedText(qstring_from_ak_string(kind->label), Qt::ElideRight, static_cast<int>(rect.width()) - 8);
        painter.drawText(QRectF(rect.left() + 4, rect.top() + 34, rect.width() - 8, 22), Qt::AlignHCenter | Qt::AlignTop, label);
        painter.restore();
    }

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto const& panel = Theme::panel();

        auto small_font = font();
        small_font.setPointSizeF(small_font.pointSizeF() * 0.9);
        painter.setFont(small_font);
        painter.setPen(panel.muted);
        painter.drawText(QRectF(10, 0, width() - 20, LABEL_HEIGHT - 4), Qt::AlignLeft | Qt::AlignVCenter, "In the sidebar — drag to reorder, out to remove");

        // The strip, which lights up while a button can be dropped into it.
        auto strip = strip_rect();
        auto over_strip = drag_is_over_strip();
        painter.setPen(QPen(over_strip ? Theme::accent() : panel.separator, over_strip ? 1.5 : 1, over_strip ? Qt::SolidLine : Qt::DashLine));
        painter.setBrush(panel.page);
        painter.drawRoundedRect(strip.adjusted(0.5, 0.5, -0.5, -0.5), 11, 11);

        auto ids = strip_ids_without_drag();
        Optional<size_t> gap;
        if (over_strip)
            gap = insertion_index();
        for (size_t index = 0, slot = 0; index < ids.size(); ++index, ++slot) {
            if (gap.has_value() && *gap == index)
                ++slot;
            auto rect = strip_tile_rect(slot);
            auto hovered = !m_drag.has_value() && m_hovered.has_value() && m_hovered->in_strip && m_hovered->id == ids[index];
            if (hovered) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(panel.control);
                painter.drawRoundedRect(rect, 8, 8);
            }
            paint_icon(painter, ids[index], rect, panel.body);
        }
        if (gap.has_value()) {
            auto rect = strip_tile_rect(*gap);
            painter.setPen(QPen(Theme::accent(), 1.5, Qt::DashLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(rect.adjusted(1, 1, -1, -1), 8, 8);
        }
        if (ids.is_empty() && !gap.has_value()) {
            painter.setPen(panel.muted);
            painter.setFont(small_font);
            painter.drawText(strip, Qt::AlignCenter, "Drag buttons here");
        }

        painter.setPen(panel.muted);
        painter.setFont(small_font);
        painter.drawText(QRectF(10, strip.bottom() + 14, width() - 20, LABEL_HEIGHT - 4), Qt::AlignLeft | Qt::AlignVCenter, "Available — drag into the sidebar, or click to add");

        auto available = available_ids();
        for (size_t index = 0; index < available.size(); ++index) {
            auto dragged = m_drag.has_value() && m_drag->started && !m_drag->from_strip && m_drag->id == available[index];
            auto hovered = !m_drag.has_value() && m_hovered.has_value() && !m_hovered->in_strip && m_hovered->id == available[index];
            paint_grid_tile(painter, available[index], grid_tile_rect(index), hovered, dragged ? 0.35 : 1.0);
        }
        if (available.is_empty()) {
            painter.setPen(panel.muted);
            painter.drawText(QRectF(4, grid_top(), width() - 8, GRID_TILE_HEIGHT), Qt::AlignCenter, "Every button is in the sidebar");
        }

        // The button being dragged follows the pointer.
        if (m_drag.has_value() && m_drag->started) {
            QRectF ghost(m_drag->position.x() - (STRIP_TILE / 2.0), m_drag->position.y() - (STRIP_TILE / 2.0), STRIP_TILE, STRIP_TILE);
            painter.setPen(QPen(Theme::accent(), 1));
            painter.setBrush(panel.surface);
            painter.drawRoundedRect(ghost, 8, 8);
            paint_icon(painter, m_drag->id, ghost, panel.text);
        }
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        auto hit = hit_at(event->position());
        if (!hit.has_value())
            return;
        m_drag = Drag { hit->id, hit->in_strip, event->position(), false, event->position() };
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_drag.has_value()) {
            m_drag->position = event->position();
            if (!m_drag->started && (event->position() - m_drag->press_position).manhattanLength() >= QApplication::startDragDistance()) {
                m_drag->started = true;
                setCursor(Qt::ClosedHandCursor);
            }
            update();
            return;
        }
        auto hovered = hit_at(event->position());
        auto changed = hovered.has_value() != m_hovered.has_value() || (hovered.has_value() && (hovered->id != m_hovered->id || hovered->in_strip != m_hovered->in_strip));
        if (changed) {
            m_hovered = hovered;
            setCursor(hovered.has_value() ? Qt::OpenHandCursor : Qt::ArrowCursor);
            update();
        }
    }

    virtual void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton || !m_drag.has_value())
            return;
        auto drag = m_drag.release_value();
        setCursor(Qt::OpenHandCursor);
        if (!drag.started) {
            // A click on an available button adds it at the end.
            if (!drag.from_strip) {
                m_ids.append(drag.id);
                changed();
            }
            update();
            return;
        }
        m_drag = drag;
        auto over_strip = drag_is_over_strip();
        auto index = over_strip ? insertion_index() : 0;
        m_drag.clear();
        if (over_strip) {
            m_ids.remove_all_matching([&](auto const& id) { return id == drag.id; });
            m_ids.insert(min(index, m_ids.size()), drag.id);
            changed();
        } else if (drag.from_strip) {
            m_ids.remove_all_matching([&](auto const& id) { return id == drag.id; });
            changed();
        }
        update();
    }

    virtual void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (auto hit = hit_at(event->position()); hit.has_value() && hit->in_strip) {
            m_drag.clear();
            m_ids.remove_all_matching([&](auto const& id) { return id == hit->id; });
            changed();
        }
    }

    virtual void leaveEvent(QEvent*) override
    {
        m_hovered.clear();
        update();
    }

    Vector<String> m_ids;
    Optional<Drag> m_drag;
    Optional<Hit> m_hovered;
};

static QLabel* make_heading(QWidget& parent, QString const& text)
{
    auto* label = new QLabel(text.toUpper(), &parent);
    auto font = ChromeStyle::chrome_title_font();
    font.setPointSizeF(font.pointSizeF() * 0.82);
    font.setWeight(QFont::DemiBold);
    font.setLetterSpacing(QFont::PercentageSpacing, 108);
    label->setFont(font);
    label->setContentsMargins(10, 10, 0, 2);
    return label;
}

CustomizeSidebar::CustomizeSidebar(BrowserWindow& window)
    : QWidget(&window, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , m_window(window)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(PANEL_WIDTH);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(2);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    auto* title = new QLabel("Customize tabs and sidebar", this);
    auto title_font = ChromeStyle::chrome_title_font();
    title_font.setPointSizeF(title_font.pointSizeF() * 1.2);
    title_font.setWeight(QFont::DemiBold);
    title->setFont(title_font);
    title->setContentsMargins(10, 0, 0, 4);
    title->setObjectName("title");
    layout->addWidget(title);

    layout->addWidget(make_heading(*this, "Tabs"));
    auto* tiles = new QHBoxLayout;
    tiles->setSpacing(4);
    tiles->setContentsMargins(4, 4, 4, 0);
    auto add_tile = [&](LayoutChoice choice, QString const& label) {
        auto* tile = new LayoutTile(*this, choice, label);
        QObject::connect(tile, &QAbstractButton::clicked, this, [choice] { choose_layout(choice); });
        tiles->addWidget(tile);
        m_layout_tiles.append(tile);
    };
    add_tile(LayoutChoice::AlongTheTop, "Along the top");
    add_tile(LayoutChoice::DownTheSide, "Down the side");
    add_tile(LayoutChoice::InTheSidebar, "All in the sidebar");
    layout->addLayout(tiles);

    m_layout_note = new QLabel("Essentials and the space's folders show when the tabs are in a sidebar.", this);
    m_layout_note->setWordWrap(true);
    m_layout_note->setContentsMargins(10, 6, 10, 0);
    layout->addWidget(m_layout_note);

    auto bind = [](SwitchRow* row, bool WebView::TabSettings::* field) {
        row->on_toggled = [field](bool value) {
            auto settings = Application::settings().tab_settings();
            settings.*field = value;
            Application::settings().set_tab_settings(settings);
        };
    };

    m_show_heading = make_heading(*this, "Show");
    layout->addWidget(m_show_heading);
    m_essentials_as_icons = new SwitchRow(*this, "Essentials as icons", "A grid of icons at the top. Off, they are rows like the other tabs.");
    bind(m_essentials_as_icons, &WebView::TabSettings::show_essentials_as_icons);
    m_folders = new SwitchRow(*this, "Folders and bookmarks", "The space's folders, under the essentials.");
    bind(m_folders, &WebView::TabSettings::show_sidebar_folders);
    m_space_switcher = new SwitchRow(*this, "Spaces");
    bind(m_space_switcher, &WebView::TabSettings::show_space_switcher);
    m_new_tab_button = new SwitchRow(*this, "New tab button");
    bind(m_new_tab_button, &WebView::TabSettings::show_sidebar_new_tab_button);
    for (auto* row : { m_essentials_as_icons, m_folders, m_space_switcher, m_new_tab_button })
        layout->addWidget(row);

    m_behaviour_heading = make_heading(*this, "Behaviour");
    layout->addWidget(m_behaviour_heading);
    m_sidebar_on_right = new SwitchRow(*this, "Sidebar on the right", "Place the sidebar on the right edge instead of the left.");
    m_sidebar_on_right->on_toggled = [](bool value) {
        auto settings = Application::settings().tab_settings();
        settings.vertical_tabs_position = value ? WebView::VerticalTabsPosition::Right : WebView::VerticalTabsPosition::Left;
        Application::settings().set_tab_settings(settings);
    };
    m_autohide_sidebar = new SwitchRow(*this, "Hide the sidebar", "It floats over the page when the pointer reaches its edge.");
    bind(m_autohide_sidebar, &WebView::TabSettings::autohide_sidebar);
    m_expand_on_hover = new SwitchRow(*this, "Expand on hover", "The collapsed sidebar opens while the pointer is over it.");
    bind(m_expand_on_hover, &WebView::TabSettings::vertical_tabs_expand_on_hover);
    m_autohide_toolbar = new SwitchRow(*this, "Hide the toolbar", "It shows when the pointer reaches the top of the window.");
    bind(m_autohide_toolbar, &WebView::TabSettings::autohide_toolbar);
    for (auto* row : { m_sidebar_on_right, m_autohide_sidebar, m_expand_on_hover, m_autohide_toolbar })
        layout->addWidget(row);
    m_buttons_heading = make_heading(*this, "Sidebar buttons");
    layout->addWidget(m_buttons_heading);
    m_buttons_note = new QLabel("Buttons can be arranged when everything is in the sidebar.", this);
    m_buttons_note->setWordWrap(true);
    m_buttons_note->setContentsMargins(10, 4, 10, 0);
    layout->addWidget(m_buttons_note);
    m_buttons_editor = new SidebarButtonsEditor(*this);
    m_buttons_editor->on_change = [](Vector<String> const& ids) {
        auto settings = Application::settings().tab_settings();
        settings.sidebar_buttons = serialize_sidebar_buttons(ids);
        Application::settings().set_tab_settings(settings);
    };
    layout->addWidget(m_buttons_editor, 0, Qt::AlignHCenter);
}

void CustomizeSidebar::open()
{
    refresh();
    place();
    show();
    raise();
    activateWindow();
    for (auto* tile : m_layout_tiles) {
        if (tile->isChecked())
            tile->setFocus(Qt::PopupFocusReason);
    }
}

void CustomizeSidebar::refresh()
{
    auto const& settings = Application::settings().tab_settings();
    auto choice = current_layout_choice();
    auto vertical = choice != LayoutChoice::AlongTheTop;

    auto const& panel = Theme::panel();
    for (auto* label : findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) {
        auto is_title = label->objectName() == "title";
        label->setStyleSheet(QStringLiteral("color: %1;").arg((is_title ? panel.text : panel.muted).name()));
    }
    for (auto* row : { m_essentials_as_icons, m_folders, m_space_switcher, m_new_tab_button, m_sidebar_on_right, m_autohide_sidebar, m_expand_on_hover, m_autohide_toolbar })
        row->apply_colors();

    for (auto* tile : m_layout_tiles) {
        tile->setChecked(tile->choice() == choice);
        tile->update();
    }

    m_layout_note->setVisible(!vertical);
    m_essentials_as_icons->setVisible(vertical);
    m_folders->setVisible(vertical);
    m_space_switcher->set_title(vertical ? "Space switcher" : "Space button");
    m_space_switcher->set_detail(vertical ? "A button per space at the foot of the sidebar." : "The current space before the tabs, with a menu of the others.");
    m_new_tab_button->set_detail(vertical ? "Under the tabs." : "After the last tab.");
    m_sidebar_on_right->setVisible(vertical);
    m_autohide_sidebar->setVisible(vertical);
    m_expand_on_hover->setVisible(vertical && !settings.autohide_sidebar);
    // With everything in the sidebar, the toolbar is in the sidebar too.
    m_autohide_toolbar->setVisible(choice != LayoutChoice::InTheSidebar);

    m_essentials_as_icons->set_checked(settings.show_essentials_as_icons);
    m_folders->set_checked(settings.show_sidebar_folders);
    m_space_switcher->set_checked(settings.show_space_switcher);
    m_new_tab_button->set_checked(settings.show_sidebar_new_tab_button);
    m_sidebar_on_right->set_checked(settings.vertical_tabs_position == WebView::VerticalTabsPosition::Right);
    m_autohide_sidebar->set_checked(settings.autohide_sidebar);
    m_expand_on_hover->set_checked(settings.vertical_tabs_expand_on_hover);
    m_autohide_toolbar->set_checked(settings.autohide_toolbar);

    auto in_sidebar = choice == LayoutChoice::InTheSidebar;
    m_buttons_note->setVisible(!in_sidebar);
    m_buttons_editor->setVisible(in_sidebar);
    m_buttons_editor->set_ids(parse_sidebar_buttons(settings.sidebar_buttons));

    if (isVisible()) {
        adjustSize();
        place();
        update();
    }
}

void CustomizeSidebar::place()
{
    adjustSize();
    // FlameBird: along the side of the window, as Firefox's, away from the sidebar so that its foot shows each change.
    auto window_rect = m_window.frameGeometry();
    auto const& settings = Application::settings().tab_settings();
    auto sidebar_on_right = settings.vertical_tabs_enabled && settings.vertical_tabs_position == WebView::VerticalTabsPosition::Right;
    auto x = sidebar_on_right ? window_rect.left() + 12 : window_rect.right() - width() - 12;
    auto position = QPoint(x, window_rect.top() + 12);
    move(position);
}

void CustomizeSidebar::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto const& panel = Theme::panel();
    auto card = QRectF(rect()).adjusted(3, 3, -3, -3);
    for (int ring = 3; ring >= 1; --ring) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 22 / ring));
        painter.drawRoundedRect(card.adjusted(-ring, -ring + 1, ring, ring + 1), PANEL_RADIUS + ring, PANEL_RADIUS + ring);
    }
    painter.setPen(QPen(panel.edge, 1));
    painter.setBrush(panel.surface);
    painter.drawRoundedRect(card, PANEL_RADIUS, PANEL_RADIUS);
}

void CustomizeSidebar::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

}
