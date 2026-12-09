/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/String.h>
#include <AK/Vector.h>

#include <QColor>
#include <QDialog>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace Ladybird {

class SpaceEditorPreview;

// FlameBird: asks for a space's name, its icon and its theme colors, for a new space or one being edited. The icon is
// searched among Tabler's icons, or typed as an emoji or a letter or two.
class SpaceEditor final : public QDialog {
public:
    enum class Mode : u8 {
        Create,
        Edit,
    };

    SpaceEditor(QWidget* parent, Mode, QString const& name, QString const& icon, Vector<QColor> colors);

    QString name() const;
    QString icon() const { return m_icon; }
    Vector<QColor> colors() const { return m_colors; }
    // Whether the colors are to be fine-tuned on the color wheel once the dialog closes.
    bool wants_custom_colors() const { return m_wants_custom_colors; }

private:
    void update_icon_results();
    void update_preview();
    void update_color_chips();
    void set_icon(QString);

    QString m_icon;
    Vector<QColor> m_colors;
    bool m_wants_custom_colors { false };
    bool m_icon_chosen { false };

    SpaceEditorPreview* m_preview { nullptr };
    QLineEdit* m_name { nullptr };
    QLineEdit* m_icon_search { nullptr };
    QListWidget* m_icon_results { nullptr };
    QLabel* m_icon_hint { nullptr };
    QWidget* m_color_chips { nullptr };
    QPushButton* m_accept_button { nullptr };
};

}
