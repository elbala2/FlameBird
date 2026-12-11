/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Array.h>
#include <UI/Qt/FlameBird/SpaceEditor.h>
#include <UI/Qt/FlameBird/SpaceIcons.h>
#include <UI/Qt/FlameBird/SpaceTheme.h>
#include <UI/Qt/Theme.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

namespace Ladybird {

static constexpr int ICON_RESULT_LIMIT = 160;
static constexpr int ICON_CELL = 40;
// The presets tint the chrome as strongly as the color wheel does by default.
static constexpr int PRESET_ALPHA = 64;

struct ThemePreset {
    char const* name;
    Array<char const*, 2> hexes;
};

static constexpr ThemePreset theme_presets[] = {
    { "Ocean", { "#1E66F5", "#179299" } },
    { "Sunset", { "#FE640B", "#D20F39" } },
    { "Forest", { "#40A02B", "#179299" } },
    { "Lavender", { "#8839EF", "#7287FD" } },
    { "Ember", { "#D20F39", "#DF8E1D" } },
    { "Rose", { "#EA76CB", "#DD7878" } },
    { "Gold", { "#DF8E1D", "#FE640B" } },
    { "Peach", { "#FAB387", "#F5C2E7" } },
};

static Vector<QColor> preset_colors(ThemePreset const& preset)
{
    Vector<QColor> colors;
    for (auto const* hex : preset.hexes) {
        QColor color(QString::fromLatin1(hex));
        color.setAlpha(PRESET_ALPHA);
        colors.append(color);
    }
    return colors;
}

static bool same_hues(Vector<QColor> const& a, Vector<QColor> const& b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].rgb() != b[i].rgb())
            return false;
    }
    return true;
}

// A card like the space's button: its colors behind its icon and its name.
class SpaceEditorPreview final : public QWidget {
public:
    explicit SpaceEditorPreview(QWidget* parent)
        : QWidget(parent)
    {
        setFixedHeight(64);
    }

    void set(QString icon, QString name, Vector<QColor> colors)
    {
        m_icon = AK::move(icon);
        m_name = AK::move(name);
        m_colors = AK::move(colors);
        update();
    }

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto palette = Theme::chrome_palette(*this);
        auto text = palette.color(QPalette::ButtonText);
        auto card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(card, 14, 14);
        painter.fillPath(path, palette.color(QPalette::Window));
        Vector<QColor> strong;
        for (auto color : m_colors) {
            // The preview shows the colors a little more than the chrome does, so that they can be told apart.
            color.setAlpha(min(255, color.alpha() * 2));
            strong.append(color);
        }
        if (!strong.is_empty())
            SpaceTheme::paint_tint(painter, card, strong, &path);
        painter.setPen(QPen(QColor(text.red(), text.green(), text.blue(), 40), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);

        auto icon = space_icon_pixmap(m_icon, m_name, text, 28, devicePixelRatioF());
        painter.drawPixmap(QPointF(18, (height() - 28) / 2.0), icon);
        auto font = this->font();
        font.setPointSizeF(font.pointSizeF() * 1.15);
        font.setWeight(QFont::DemiBold);
        painter.setFont(font);
        painter.setPen(text);
        auto name = m_name.trimmed().isEmpty() ? QStringLiteral("New space") : m_name.trimmed();
        auto text_rect = QRectF(60, 0, width() - 76, height());
        painter.drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(font).elidedText(name, Qt::ElideRight, static_cast<int>(text_rect.width())));
    }

    QString m_icon;
    QString m_name;
    Vector<QColor> m_colors;
};

static QIcon theme_chip(Vector<QColor> const& colors, bool selected, QColor const& ring, int side, qreal device_pixel_ratio)
{
    QPixmap pixmap(QSize(side, side) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    auto inner = QRectF(4, 4, side - 8, side - 8);
    if (colors.is_empty()) {
        painter.setPen(QPen(ring, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(inner);
        painter.drawLine(QPointF(inner.left() + 3, inner.bottom() - 3), QPointF(inner.right() - 3, inner.top() + 3));
    } else {
        QLinearGradient gradient(inner.topLeft(), inner.bottomRight());
        for (size_t i = 0; i < colors.size(); ++i) {
            auto color = colors[i];
            color.setAlpha(255);
            gradient.setColorAt(colors.size() == 1 ? 0 : static_cast<qreal>(i) / (colors.size() - 1), color);
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawEllipse(inner);
    }
    if (selected) {
        painter.setPen(QPen(ring, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(1, 1, side - 2, side - 2));
    }
    return QIcon(pixmap);
}

static QLabel* make_section_label(QWidget* parent, QString const& text)
{
    auto* label = new QLabel(text, parent);
    auto font = label->font();
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    return label;
}

SpaceEditor::SpaceEditor(QWidget* parent, Mode mode, QString const& name, QString const& icon, Vector<QColor> colors)
    : QDialog(parent)
    , m_icon(icon)
    , m_colors(AK::move(colors))
    , m_icon_chosen(!icon.isEmpty())
{
    setWindowTitle(mode == Mode::Create ? "New Space" : "Edit Space");
    setModal(true);
    setMinimumWidth(420);

    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto faint = QColor(text.red(), text.green(), text.blue(), 22);
    auto muted = QColor(text.red(), text.green(), text.blue(), 150);
    auto accent = Theme::accent();
    setStyleSheet(QStringLiteral(
        "QLineEdit { border: 1px solid %1; border-radius: 8px; padding: 6px 8px; background: %2; }"
        "QLineEdit:focus { border-color: %3; }"
        "QListWidget { border: 1px solid %1; border-radius: 10px; background: %2; padding: 4px; }"
        "QListWidget::item { border-radius: 8px; }"
        "QListWidget::item:hover { background: %4; }"
        "QListWidget::item:selected { background: %3; }")
                      .arg(QColor(text.red(), text.green(), text.blue(), 50).name(QColor::HexArgb), faint.name(QColor::HexArgb), accent.name(QColor::HexArgb), QColor(text.red(), text.green(), text.blue(), 40).name(QColor::HexArgb)));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 18, 18, 16);
    layout->setSpacing(8);

    m_preview = new SpaceEditorPreview(this);
    layout->addWidget(m_preview);
    layout->addSpacing(6);

    layout->addWidget(make_section_label(this, "Name"));
    m_name = new QLineEdit(name, this);
    m_name->setPlaceholderText("Work, Personal, Studies…");
    m_name->setClearButtonEnabled(true);
    QObject::connect(m_name, &QLineEdit::textChanged, this, [this] {
        m_accept_button->setEnabled(!m_name->text().trimmed().isEmpty());
        update_preview();
    });
    layout->addWidget(m_name);
    layout->addSpacing(4);

    layout->addWidget(make_section_label(this, "Icon"));
    m_icon_search = new QLineEdit(this);
    m_icon_search->setPlaceholderText("Search icons, or type an emoji or letters");
    m_icon_search->setClearButtonEnabled(true);
    QObject::connect(m_icon_search, &QLineEdit::textChanged, this, [this] { update_icon_results(); });
    layout->addWidget(m_icon_search);
    m_icon_results = new QListWidget(this);
    m_icon_results->setViewMode(QListView::IconMode);
    m_icon_results->setResizeMode(QListView::Adjust);
    m_icon_results->setMovement(QListView::Static);
    m_icon_results->setUniformItemSizes(true);
    m_icon_results->setIconSize({ 22, 22 });
    m_icon_results->setGridSize({ ICON_CELL, ICON_CELL });
    m_icon_results->setSpacing(0);
    m_icon_results->setFixedHeight((ICON_CELL * 4) + 12);
    m_icon_results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QObject::connect(m_icon_results, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        m_icon_chosen = true;
        set_icon(item->data(Qt::UserRole).toString());
    });
    layout->addWidget(m_icon_results);
    m_icon_hint = new QLabel(this);
    m_icon_hint->setStyleSheet(QStringLiteral("color: %1;").arg(muted.name(QColor::HexArgb)));
    auto hint_font = m_icon_hint->font();
    hint_font.setPointSizeF(hint_font.pointSizeF() * 0.88);
    m_icon_hint->setFont(hint_font);
    layout->addWidget(m_icon_hint);
    layout->addSpacing(4);

    layout->addWidget(make_section_label(this, "Theme"));
    m_color_chips = new QWidget(this);
    auto* chips_layout = new QHBoxLayout(m_color_chips);
    chips_layout->setContentsMargins(0, 0, 0, 0);
    chips_layout->setSpacing(4);
    layout->addWidget(m_color_chips);

    layout->addSpacing(8);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* cancel_button = new QPushButton("Cancel", this);
    QObject::connect(cancel_button, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(cancel_button);
    m_accept_button = new QPushButton(mode == Mode::Create ? "Create Space" : "Save", this);
    m_accept_button->setDefault(true);
    m_accept_button->setEnabled(!name.trimmed().isEmpty());
    QObject::connect(m_accept_button, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(m_accept_button);
    layout->addLayout(buttons);

    update_color_chips();
    update_icon_results();
    update_preview();
    m_name->setFocus();
}

QString SpaceEditor::name() const
{
    return m_name->text().trimmed();
}

void SpaceEditor::set_icon(QString icon)
{
    m_icon = AK::move(icon);
    // The list shows which icon is chosen.
    for (int row = 0; row < m_icon_results->count(); ++row) {
        auto* item = m_icon_results->item(row);
        item->setSelected(item->data(Qt::UserRole).toString() == m_icon);
    }
    auto chosen = is_tabler_icon(m_icon) ? tabler_icon_name(m_icon) : m_icon;
    m_icon_hint->setText(m_icon.isEmpty() ? QStringLiteral("No icon chosen: the space shows its first letter.") : QStringLiteral("Chosen: %1").arg(chosen));
    update_preview();
}

void SpaceEditor::update_icon_results()
{
    auto& icons = TablerIcons::the();
    auto query = m_icon_search->text().trimmed();
    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    auto device_pixel_ratio = devicePixelRatioF();

    m_icon_results->clear();
    // What is typed can be the icon itself: an emoji, or a letter or two.
    auto could_be_text_icon = !query.isEmpty() && (query.size() <= 2 || !query.at(0).isLetterOrNumber()) && query.size() <= 8;
    if (could_be_text_icon) {
        auto* item = new QListWidgetItem(QIcon(space_icon_pixmap(query, {}, text, 22, device_pixel_ratio)), {});
        item->setData(Qt::UserRole, query);
        item->setToolTip(QStringLiteral("Use “%1”").arg(query));
        m_icon_results->addItem(item);
    }
    for (auto index : icons.search(query, ICON_RESULT_LIMIT)) {
        auto const& entry = icons.entry(index);
        auto* item = new QListWidgetItem(QIcon(icons.pixmap(index, text, 22, device_pixel_ratio, 1.75)), {});
        item->setData(Qt::UserRole, QString::fromLatin1(TABLER_ICON_PREFIX) + entry.name);
        item->setToolTip(entry.name);
        m_icon_results->addItem(item);
    }
    if (!icons.is_loaded())
        m_icon_hint->setText("The icon library is missing: type an emoji or letters instead.");

    // Searching picks the best match, until an icon is clicked.
    if (!m_icon_chosen && m_icon_results->count() > 0 && !query.isEmpty())
        m_icon = m_icon_results->item(0)->data(Qt::UserRole).toString();
    set_icon(m_icon);
}

void SpaceEditor::update_color_chips()
{
    auto* layout = static_cast<QHBoxLayout*>(m_color_chips->layout());
    while (auto* item = layout->takeAt(0)) {
        if (auto* widget = item->widget())
            widget->deleteLater();
        delete item;
    }
    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    auto device_pixel_ratio = devicePixelRatioF();
    auto add_chip = [&](QString const& tool_tip, Vector<QColor> colors) {
        auto* button = new QPushButton(m_color_chips);
        button->setFlat(true);
        button->setFixedSize(32, 32);
        button->setIconSize({ 28, 28 });
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tool_tip);
        button->setAccessibleName(tool_tip);
        button->setStyleSheet("QPushButton { border: none; background: transparent; }");
        auto selected = !m_wants_custom_colors && same_hues(colors, m_colors);
        button->setIcon(theme_chip(colors, selected, text, 28, device_pixel_ratio));
        QObject::connect(button, &QPushButton::clicked, this, [this, colors = AK::move(colors)] {
            m_colors = colors;
            m_wants_custom_colors = false;
            update_color_chips();
            update_preview();
        });
        layout->addWidget(button);
    };
    add_chip("Browser colors", {});
    for (auto const& preset : theme_presets)
        add_chip(QString::fromLatin1(preset.name), preset_colors(preset));
    layout->addStretch(1);
    auto* custom = new QPushButton(m_wants_custom_colors ? "Custom ✓" : "Custom…", m_color_chips);
    custom->setCursor(Qt::PointingHandCursor);
    custom->setToolTip("Pick the colors on a color wheel once the space is saved");
    QObject::connect(custom, &QPushButton::clicked, this, [this] {
        m_wants_custom_colors = !m_wants_custom_colors;
        update_color_chips();
    });
    layout->addWidget(custom);
}

void SpaceEditor::update_preview()
{
    m_preview->set(m_icon, m_name ? m_name->text() : QString {}, m_colors);
}

}
