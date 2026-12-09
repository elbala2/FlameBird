/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Function.h>
#include <AK/Vector.h>
#include <AK/kmalloc.h>
#include <UI/Qt/Popover.h>

#include <QColor>

class QLabel;
class QSlider;

namespace Ladybird {

class SpaceColorPreview;
class SpaceColorWheel;

// FlameBird: picks a space's theme colors. Up to three dots on a color wheel make the gradient, a slider sets how
// strongly it tints the chrome, and presets fill it at once. Each change applies as it is made; Escape puts the colors
// back as they were.
class SpaceColorPicker final : public Popover {
public:
    AK_ALLOC_WITH_KMALLOC;

    SpaceColorPicker(QWidget* parent, QString const& space_name, Vector<QColor> colors);

    void update_chrome_style(QPalette const&);

    Function<void(Vector<QColor> const&)> on_change;
    Function<void()> on_cancel;

    static constexpr size_t maximum_colors = 3;

private:
    virtual void keyPressEvent(QKeyEvent*) override;

    void set_colors(Vector<QColor>, bool notify = true);
    Vector<QColor> colors_with_intensity() const;
    void colors_changed();

    Vector<QColor> m_colors;
    int m_intensity { 25 };
    SpaceColorPreview* m_preview { nullptr };
    SpaceColorWheel* m_wheel { nullptr };
    QSlider* m_intensity_slider { nullptr };
    QLabel* m_intensity_value { nullptr };
    QLabel* m_hint { nullptr };
    QWidget* m_presets { nullptr };
};

}
