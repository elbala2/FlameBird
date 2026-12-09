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
#include <UI/Qt/Motion.h>
#include <UI/Qt/SystemAppearance.h>
#include <UI/Qt/Theme.h>

#include <QAbstractButton>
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
    m_sidebar_on_right->setVisible(choice == LayoutChoice::DownTheSide);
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

    if (isVisible()) {
        adjustSize();
        place();
        update();
    }
}

void CustomizeSidebar::place()
{
    adjustSize();
    // In the middle of the window, a little above its center.
    auto window_rect = m_window.frameGeometry();
    auto position = QPoint(window_rect.center().x() - (width() / 2), window_rect.top() + max(16, (window_rect.height() - height()) / 3));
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
