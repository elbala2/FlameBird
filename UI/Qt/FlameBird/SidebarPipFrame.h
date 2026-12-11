/*
 * Copyright (c) 2026, the FlameBird developers
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <LibGfx/Size.h>
#include <QVBoxLayout>
#include <QWidget>

namespace Ladybird {

// FlameBird: the frame of the sidebar's Picture-in-Picture view, always as tall as the video is for its width.
class SidebarPipFrame final : public QWidget {
public:
    explicit SidebarPipFrame(QWidget* parent)
        : QWidget(parent)
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto policy = sizePolicy();
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    void set_aspect_ratio(Gfx::IntSize aspect_ratio)
    {
        if (aspect_ratio.width() <= 0 || aspect_ratio.height() <= 0)
            aspect_ratio = { 16, 9 };
        m_aspect_ratio = aspect_ratio;
        updateGeometry();
    }

    virtual bool hasHeightForWidth() const override { return true; }
    virtual int heightForWidth(int width) const override { return (width * m_aspect_ratio.height()) / m_aspect_ratio.width(); }
    virtual QSize sizeHint() const override { return { 220, heightForWidth(220) }; }

private:
    Gfx::IntSize m_aspect_ratio { 16, 9 };
};

}
