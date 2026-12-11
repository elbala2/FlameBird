/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Array.h>
#include <AK/NumericLimits.h>
#include <UI/Qt/FlameBird/SpaceColorPicker.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/Theme.h>

#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QtMath>

namespace Ladybird {

static constexpr int PICKER_WIDTH = 288;
static constexpr int WHEEL_SIDE = 208;
static constexpr int DOT_RADIUS = 9;

// The colors are picked at full strength; the intensity slider gives them their alpha.
static QColor opaque(QColor color)
{
    color.setAlpha(255);
    return color;
}

// How the space's colors look over the sidebar: the chrome's own color with the gradient over it.
class SpaceColorPreview final : public QWidget {
public:
    explicit SpaceColorPreview(QWidget* parent)
        : QWidget(parent)
    {
        setFixedHeight(52);
    }

    void set_colors(Vector<QColor> colors)
    {
        m_colors = AK::move(colors);
        update();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto rect = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(rect, 10, 10);
        painter.fillPath(path, Theme::chrome(*this).sidebar);
        SpaceTheme::paint_tint(painter, rect, m_colors, &path);

        // A few stand-in tabs, so that the tint reads as the sidebar's.
        auto text = Theme::panel().text;
        for (int row = 0; row < 2; ++row) {
            auto line = QRectF(rect.left() + 12, rect.top() + 12 + row * 16, rect.width() * (row == 0 ? 0.55 : 0.4), 7);
            QColor fill = text;
            fill.setAlphaF(row == 0 ? 0.35 : 0.2);
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRoundedRect(line, 3.5, 3.5);
        }
        painter.setPen(QPen(Theme::panel().edge, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
    }

    Vector<QColor> m_colors;
};

// A hue and saturation wheel with a dot for each color. Dots are dragged to change their color; a click on the wheel
// adds one (or moves the nearest when there are already three), and a double click or right click on a dot removes it.
class SpaceColorWheel final : public QWidget {
public:
    explicit SpaceColorWheel(QWidget* parent)
        : QWidget(parent)
    {
        setFixedSize(WHEEL_SIDE, WHEEL_SIDE);
        setCursor(Qt::CrossCursor);
        setMouseTracking(true);
    }

    Function<void(Vector<QColor> const&)> on_change;

    void set_colors(Vector<QColor> colors)
    {
        m_colors = AK::move(colors);
        update();
    }

private:
    QPointF center() const { return QPointF(width() / 2.0, height() / 2.0); }
    qreal radius() const { return (width() / 2.0) - DOT_RADIUS - 2; }

    QPointF position_for(QColor const& color) const
    {
        auto hue = color.hsvHueF() < 0 ? 0.0 : color.hsvHueF();
        auto angle = hue * 2 * M_PI;
        auto distance = color.hsvSaturationF() * radius();
        return center() + QPointF(qCos(angle) * distance, -qSin(angle) * distance);
    }

    QColor color_at(QPointF point) const
    {
        auto offset = point - center();
        auto distance = qMin(1.0, qSqrt((offset.x() * offset.x()) + (offset.y() * offset.y())) / radius());
        auto angle = qAtan2(-offset.y(), offset.x());
        if (angle < 0)
            angle += 2 * M_PI;
        return QColor::fromHsvF(static_cast<float>(angle / (2 * M_PI)), static_cast<float>(distance), 1.0f);
    }

    Optional<size_t> dot_at(QPointF point) const
    {
        for (size_t index = m_colors.size(); index-- > 0;) {
            auto offset = position_for(m_colors[index]) - point;
            if ((offset.x() * offset.x()) + (offset.y() * offset.y()) <= (DOT_RADIUS + 3) * (DOT_RADIUS + 3))
                return index;
        }
        return {};
    }

    void changed()
    {
        update();
        if (on_change)
            on_change(m_colors);
    }

    QImage const& wheel_image()
    {
        auto device_pixel_ratio = devicePixelRatioF();
        auto side = static_cast<int>(qCeil(radius() * 2 * device_pixel_ratio));
        if (m_wheel_image.width() == side)
            return m_wheel_image;
        m_wheel_image = QImage(side, side, QImage::Format_ARGB32_Premultiplied);
        m_wheel_image.fill(Qt::transparent);
        auto half = side / 2.0;
        for (int y = 0; y < side; ++y) {
            auto* line = reinterpret_cast<QRgb*>(m_wheel_image.scanLine(y));
            for (int x = 0; x < side; ++x) {
                auto dx = (x + 0.5) - half;
                auto dy = (y + 0.5) - half;
                auto distance = qSqrt((dx * dx) + (dy * dy)) / half;
                if (distance > 1.0)
                    continue;
                auto angle = qAtan2(-dy, dx);
                if (angle < 0)
                    angle += 2 * M_PI;
                // The edge fades over a pixel, so that the wheel is round without antialiasing a path.
                auto edge = qBound(0.0, (1.0 - distance) * half, 1.0);
                auto color = QColor::fromHsvF(static_cast<float>(angle / (2 * M_PI)), static_cast<float>(distance), 1.0f);
                color.setAlphaF(static_cast<float>(edge));
                line[x] = qPremultiply(color.rgba());
            }
        }
        m_wheel_image.setDevicePixelRatio(device_pixel_ratio);
        return m_wheel_image;
    }

    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto origin = center() - QPointF(radius(), radius());
        painter.drawImage(origin, wheel_image());

        // The gradient's order shows as a line through its dots.
        if (m_colors.size() > 1) {
            QPen line_pen(QColor(255, 255, 255, 200), 2);
            line_pen.setCapStyle(Qt::RoundCap);
            painter.setPen(line_pen);
            for (size_t index = 1; index < m_colors.size(); ++index)
                painter.drawLine(position_for(m_colors[index - 1]), position_for(m_colors[index]));
        }

        for (size_t index = 0; index < m_colors.size(); ++index) {
            auto position = position_for(m_colors[index]);
            auto radius = (m_hovered == index || m_dragged == index) ? DOT_RADIUS + 2 : DOT_RADIUS;
            painter.setPen(QPen(QColor(0, 0, 0, 70), 1));
            painter.setBrush(Qt::white);
            painter.drawEllipse(position, radius + 1, radius + 1);
            painter.setPen(Qt::NoPen);
            painter.setBrush(opaque(m_colors[index]));
            painter.drawEllipse(position, radius - 2.5, radius - 2.5);
        }
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        auto point = event->position();
        auto hit = dot_at(point);
        if (event->button() == Qt::RightButton) {
            if (hit.has_value()) {
                m_colors.remove(*hit);
                m_hovered.clear();
                changed();
            }
            return;
        }
        if (event->button() != Qt::LeftButton)
            return;

        if (!hit.has_value()) {
            auto offset = point - center();
            if ((offset.x() * offset.x()) + (offset.y() * offset.y()) > (radius() + DOT_RADIUS) * (radius() + DOT_RADIUS))
                return;
            if (m_colors.size() < SpaceColorPicker::maximum_colors) {
                m_colors.append(color_at(point));
                hit = m_colors.size() - 1;
            } else {
                // With every dot placed, the nearest one jumps to the click.
                size_t nearest = 0;
                qreal nearest_distance = NumericLimits<qreal>::max();
                for (size_t index = 0; index < m_colors.size(); ++index) {
                    auto distance_offset = position_for(m_colors[index]) - point;
                    auto distance = (distance_offset.x() * distance_offset.x()) + (distance_offset.y() * distance_offset.y());
                    if (distance < nearest_distance) {
                        nearest_distance = distance;
                        nearest = index;
                    }
                }
                m_colors[nearest] = color_at(point);
                hit = nearest;
            }
            changed();
        }
        m_dragged = hit;
        setCursor(Qt::ClosedHandCursor);
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        if (m_dragged.has_value()) {
            m_colors[*m_dragged] = color_at(event->position());
            changed();
            return;
        }
        auto hovered = dot_at(event->position());
        if (hovered != m_hovered) {
            m_hovered = hovered;
            setCursor(hovered.has_value() ? Qt::OpenHandCursor : Qt::CrossCursor);
            update();
        }
    }

    virtual void mouseReleaseEvent(QMouseEvent*) override
    {
        m_dragged.clear();
        setCursor(m_hovered.has_value() ? Qt::OpenHandCursor : Qt::CrossCursor);
        update();
    }

    virtual void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (auto hit = dot_at(event->position()); hit.has_value() && m_colors.size() > 1) {
            m_colors.remove(*hit);
            m_dragged.clear();
            m_hovered.clear();
            changed();
        }
    }

    virtual void leaveEvent(QEvent*) override
    {
        m_hovered.clear();
        update();
    }

    Vector<QColor> m_colors;
    Optional<size_t> m_hovered;
    Optional<size_t> m_dragged;
    QImage m_wheel_image;
};

struct SpaceColorPreset {
    char const* name;
    Array<char const*, 2> hexes;
};

static constexpr SpaceColorPreset space_color_presets[] = {
    { "Ocean", { "#1E66F5FF", "#179299FF" } },
    { "Sunset", { "#FE640BFF", "#D20F39FF" } },
    { "Forest", { "#40A02BFF", "#179299FF" } },
    { "Lavender", { "#8839EFFF", "#7287FDFF" } },
    { "Ember", { "#D20F39FF", "#DF8E1DFF" } },
    { "Rose", { "#EA76CBFF", "#DD7878FF" } },
    { "Gold", { "#DF8E1DFF", "#FE640BFF" } },
    { "Peach", { "#FAB387FF", "#F5C2E7FF" } },
};

static QPushButton* create_round_button(QWidget* parent, int side)
{
    auto* button = new QPushButton(parent);
    button->setFixedSize(side, side);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setObjectName("FlameBirdColorChip");
    return button;
}

static QIcon gradient_chip(Vector<QColor> const& colors, int side, qreal device_pixel_ratio)
{
    QPixmap pixmap(QSize(side, side) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    QPainterPath path;
    auto rect = QRectF(1, 1, side - 2, side - 2);
    path.addEllipse(rect);
    SpaceTheme::paint_tint(painter, rect, colors, &path);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor(0, 0, 0, 50), 1));
    painter.drawPath(path);
    return QIcon(pixmap);
}

SpaceColorPicker::SpaceColorPicker(QWidget* parent, QString const& space_name, Vector<QColor> colors)
    : Popover(parent)
{
    setAccessibleName("Space colors");
    card().setObjectName("FlameBirdSpaceColorPicker");
    card().setFixedWidth(PICKER_WIDTH);

    auto* layout = new QVBoxLayout(&card());
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(10);

    auto* header = new QHBoxLayout;
    auto* title = new QLabel("Space colors", &card());
    title->setObjectName("FlameBirdColorPickerTitle");
    header->addWidget(title);
    header->addStretch(1);
    auto* name = new QLabel(space_name, &card());
    name->setObjectName("FlameBirdColorPickerMuted");
    header->addWidget(name);
    layout->addLayout(header);

    m_preview = new SpaceColorPreview(&card());
    layout->addWidget(m_preview);

    m_wheel = new SpaceColorWheel(&card());
    m_wheel->on_change = [this](Vector<QColor> const& colors) {
        m_colors = colors;
        colors_changed();
    };
    layout->addWidget(m_wheel, 0, Qt::AlignHCenter);

    m_hint = new QLabel(&card());
    m_hint->setObjectName("FlameBirdColorPickerMuted");
    m_hint->setAlignment(Qt::AlignCenter);
    m_hint->setWordWrap(true);
    layout->addWidget(m_hint);

    auto* intensity_row = new QHBoxLayout;
    intensity_row->setSpacing(8);
    auto* intensity_label = new QLabel("Intensity", &card());
    intensity_row->addWidget(intensity_label);
    m_intensity_slider = new QSlider(Qt::Horizontal, &card());
    m_intensity_slider->setRange(5, 80);
    m_intensity_slider->setFocusPolicy(Qt::NoFocus);
    intensity_row->addWidget(m_intensity_slider, 1);
    m_intensity_value = new QLabel(&card());
    m_intensity_value->setObjectName("FlameBirdColorPickerMuted");
    m_intensity_value->setFixedWidth(34);
    m_intensity_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    intensity_row->addWidget(m_intensity_value);
    layout->addLayout(intensity_row);

    m_presets = new QWidget(&card());
    auto* presets_layout = new QHBoxLayout(m_presets);
    presets_layout->setContentsMargins(0, 0, 0, 0);
    presets_layout->setSpacing(6);
    for (auto const& preset : space_color_presets) {
        auto* button = create_round_button(m_presets, 24);
        button->setToolTip(QString::fromUtf8(preset.name));
        button->setAccessibleName(QString::fromUtf8(preset.name));
        QObject::connect(button, &QPushButton::clicked, this, [this, preset] {
            Vector<QColor> colors;
            for (auto const* hex : preset.hexes)
                colors.append(SpaceTheme::color_from_hex(QString::fromUtf8(hex)));
            set_colors(AK::move(colors));
        });
        presets_layout->addWidget(button);
    }
    presets_layout->addStretch(1);
    auto* clear_button = new QPushButton("None", m_presets);
    clear_button->setObjectName("FlameBirdColorPickerText");
    clear_button->setToolTip("Use the browser's own colors");
    clear_button->setCursor(Qt::PointingHandCursor);
    clear_button->setFocusPolicy(Qt::NoFocus);
    QObject::connect(clear_button, &QPushButton::clicked, this, [this] { set_colors({}); });
    presets_layout->addWidget(clear_button);
    layout->addWidget(m_presets);

    // The intensity is the strongest alpha among the colors kept, so that a space's colors open as they look.
    int alpha = 0;
    for (auto const& color : colors)
        alpha = max(alpha, color.alpha());
    if (alpha > 0)
        m_intensity = clamp(qRound(alpha * 100.0 / 255.0), 5, 80);
    m_intensity_slider->setValue(m_intensity);
    QObject::connect(m_intensity_slider, &QSlider::valueChanged, this, [this](int value) {
        m_intensity = value;
        colors_changed();
    });

    for (auto& color : colors)
        color = opaque(color);
    set_colors(AK::move(colors), false);
}

void SpaceColorPicker::set_colors(Vector<QColor> colors, bool notify)
{
    m_colors = AK::move(colors);
    m_wheel->set_colors(m_colors);
    if (notify)
        colors_changed();
    else
        m_preview->set_colors(colors_with_intensity());
    m_intensity_value->setText(QStringLiteral("%1%").arg(m_intensity));
    m_hint->setText(m_colors.is_empty() ? "Click the wheel to pick a color" : "Drag the dots · click to add · double-click to remove");
}

Vector<QColor> SpaceColorPicker::colors_with_intensity() const
{
    Vector<QColor> colors;
    for (auto color : m_colors) {
        color.setAlpha(qRound(m_intensity * 255.0 / 100.0));
        colors.append(color);
    }
    return colors;
}

void SpaceColorPicker::colors_changed()
{
    auto colors = colors_with_intensity();
    m_preview->set_colors(colors);
    m_intensity_value->setText(QStringLiteral("%1%").arg(m_intensity));
    m_hint->setText(m_colors.is_empty() ? "Click the wheel to pick a color" : "Drag the dots · click to add · double-click to remove");
    if (on_change)
        on_change(colors);
}

void SpaceColorPicker::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape) {
        if (on_cancel)
            on_cancel();
        close();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        close();
        return;
    }
    Popover::keyPressEvent(event);
}

void SpaceColorPicker::update_chrome_style(QPalette const& palette)
{
    setPalette(palette);
    auto const& panel = Theme::panel();
    setStyleSheet(QStringLiteral(R"(
QFrame#FlameBirdSpaceColorPicker { color: %1; background: %2; border: 1px solid %3; border-radius: 14px; }
QFrame#FlameBirdSpaceColorPicker QLabel { color: %1; background: transparent; }
QLabel#FlameBirdColorPickerTitle { font-weight: 600; }
QLabel#FlameBirdColorPickerMuted { color: %4; font-size: 12px; }
QPushButton#FlameBirdColorChip { border: 0; border-radius: 12px; background: transparent; padding: 0; }
QPushButton#FlameBirdColorChip:hover { background: %5; }
QPushButton#FlameBirdColorPickerText { border: 0; border-radius: 6px; padding: 3px 8px; background: %5; color: %1; }
QPushButton#FlameBirdColorPickerText:hover { background: %6; }
QSlider::groove:horizontal { height: 4px; border-radius: 2px; background: %5; }
QSlider::sub-page:horizontal { height: 4px; border-radius: 2px; background: %7; }
QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; background: white; border: 1px solid %3; }
)")
            .arg(panel.text.name(), panel.surface.name(QColor::HexArgb), panel.edge.name(QColor::HexArgb), panel.muted.name(),
                panel.control.name(QColor::HexArgb), panel.pressed.name(QColor::HexArgb), Theme::accent().name()));

    auto device_pixel_ratio = devicePixelRatioF();
    size_t index = 0;
    for (auto* button : m_presets->findChildren<QPushButton*>(QStringLiteral("FlameBirdColorChip"))) {
        if (index >= sizeof(space_color_presets) / sizeof(space_color_presets[0]))
            break;
        Vector<QColor> colors;
        for (auto const* hex : space_color_presets[index].hexes)
            colors.append(SpaceTheme::color_from_hex(QString::fromUtf8(hex)));
        button->setIcon(gradient_chip(colors, 20, device_pixel_ratio));
        button->setIconSize(QSize(20, 20));
        ++index;
    }
}

}
