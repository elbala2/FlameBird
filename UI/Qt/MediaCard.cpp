/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Math.h>
#include <AK/Time.h>
#include <UI/Qt/ElidedLabel.h>
#include <UI/Qt/HubConnection.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/MediaCard.h>
#include <UI/Qt/StringUtils.h>
#include <UI/Qt/Theme.h>

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace Ladybird {

using Web::Bindings::MediaSessionAction;
using Web::Bindings::MediaSessionPlaybackState;

static constexpr int PREVIEW_SIDE = 46;
static constexpr int CARD_RADIUS = 14;
static constexpr int SEEK_RESOLUTION = 1000;

static void send_media_action(MediaSessionAction action, Optional<double> seek_time = {})
{
    if (auto* hub = HubConnection::the_if_connected())
        hub->async_media_session_action(action, {}, seek_time, seek_time.has_value() ? Optional<bool> { false } : Optional<bool> {});
}

static QString format_time(double seconds)
{
    if (!isfinite(seconds) || seconds < 0)
        seconds = 0;
    auto total = static_cast<i64>(seconds);
    auto hours = total / 3600;
    auto minutes = (total / 60) % 60;
    auto secs = total % 60;
    if (hours > 0)
        return QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QChar('0')).arg(secs, 2, 10, QChar('0'));
    return QStringLiteral("%1:%2").arg(minutes).arg(secs, 2, 10, QChar('0'));
}

enum class MediaGlyph : u8 {
    Play,
    Pause,
    Previous,
    Next,
    Expand,
    Collapse,
    PopOut,
    ReturnToSidebar,
};

// The card's glyphs are drawn here, so that they match the chrome's color and are crisp at any scale.
static QIcon media_icon(MediaGlyph glyph, QColor const& color, int side, qreal device_pixel_ratio)
{
    QPixmap pixmap(QSize(side, side) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    auto s = static_cast<qreal>(side);
    auto stroke = QPen(color, max(1.5, s / 11), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);

    auto triangle = [&](qreal left, qreal right, bool points_right) {
        QPainterPath path;
        auto top = s * 0.22;
        auto bottom = s * 0.78;
        if (points_right) {
            path.moveTo(left, top);
            path.lineTo(right, s / 2);
            path.lineTo(left, bottom);
        } else {
            path.moveTo(right, top);
            path.lineTo(left, s / 2);
            path.lineTo(right, bottom);
        }
        path.closeSubpath();
        painter.drawPath(path);
    };

    switch (glyph) {
    case MediaGlyph::Play:
        triangle(s * 0.3, s * 0.8, true);
        break;
    case MediaGlyph::Pause:
        painter.drawRoundedRect(QRectF(s * 0.27, s * 0.22, s * 0.16, s * 0.56), s * 0.04, s * 0.04);
        painter.drawRoundedRect(QRectF(s * 0.57, s * 0.22, s * 0.16, s * 0.56), s * 0.04, s * 0.04);
        break;
    case MediaGlyph::Previous:
        painter.drawRoundedRect(QRectF(s * 0.22, s * 0.24, s * 0.1, s * 0.52), s * 0.03, s * 0.03);
        triangle(s * 0.32, s * 0.78, false);
        break;
    case MediaGlyph::Next:
        triangle(s * 0.22, s * 0.68, true);
        painter.drawRoundedRect(QRectF(s * 0.68, s * 0.24, s * 0.1, s * 0.52), s * 0.03, s * 0.03);
        break;
    case MediaGlyph::Expand:
    case MediaGlyph::Collapse: {
        painter.setPen(stroke);
        painter.setBrush(Qt::NoBrush);
        QPainterPath path;
        auto down = glyph == MediaGlyph::Expand;
        path.moveTo(s * 0.28, down ? s * 0.4 : s * 0.6);
        path.lineTo(s * 0.5, down ? s * 0.62 : s * 0.38);
        path.lineTo(s * 0.72, down ? s * 0.4 : s * 0.6);
        painter.drawPath(path);
        break;
    }
    case MediaGlyph::PopOut:
    case MediaGlyph::ReturnToSidebar: {
        painter.setPen(stroke);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(s * 0.16, s * 0.24, s * 0.68, s * 0.52), s * 0.08, s * 0.08);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        if (glyph == MediaGlyph::PopOut)
            painter.drawRoundedRect(QRectF(s * 0.48, s * 0.46, s * 0.28, s * 0.22), s * 0.04, s * 0.04);
        else
            painter.drawRoundedRect(QRectF(s * 0.24, s * 0.46, s * 0.28, s * 0.22), s * 0.04, s * 0.04);
        break;
    }
    }
    return QIcon(pixmap);
}

// A slider that goes to where it is pressed, rather than a page at a time, and reports where it was let go.
class MediaSeekSlider final : public QSlider {
public:
    explicit MediaSeekSlider(QWidget* parent)
        : QSlider(Qt::Horizontal, parent)
    {
    }

    Function<void(int)> on_seek;

private:
    int value_at(QPoint position) const
    {
        QStyleOptionSlider option;
        initStyleOption(&option);
        auto handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        auto span = width() - handle.width();
        return QStyle::sliderValueFromPosition(minimum(), maximum(), position.x() - (handle.width() / 2), max(1, span));
    }

    virtual void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) {
            QSlider::mousePressEvent(event);
            return;
        }
        setSliderDown(true);
        setValue(value_at(event->position().toPoint()));
        event->accept();
    }

    virtual void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!isSliderDown()) {
            QSlider::mouseMoveEvent(event);
            return;
        }
        setValue(value_at(event->position().toPoint()));
        event->accept();
    }

    virtual void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!isSliderDown()) {
            QSlider::mouseReleaseEvent(event);
            return;
        }
        setValue(value_at(event->position().toPoint()));
        setSliderDown(false);
        if (on_seek)
            on_seek(value());
        event->accept();
    }
};

// The tab's volume, in an upright pill that floats out of the volume button while the pointer is over either, as
// YouTube's. It floats over the whole window, so that it is not cut by the card.
class MediaVolumePopup final : public QWidget {
public:
    explicit MediaVolumePopup(QWidget* parent)
        : QWidget(parent)
    {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 12, 0, 12);
        slider = new QSlider(Qt::Vertical, this);
        slider->setRange(0, 100);
        slider->setValue(100);
        slider->setFocusPolicy(Qt::NoFocus);
        slider->setCursor(Qt::PointingHandCursor);
        slider->setAccessibleName("Volume");
        layout->addWidget(slider, 0, Qt::AlignHCenter);
        hide();
    }

    QSlider* slider { nullptr };

private:
    virtual void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        auto background = Theme::chrome_palette(*this).color(QPalette::Window);
        auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
        auto radius = width() / 2.0;
        for (int ring = 3; ring >= 1; --ring) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 26 / ring));
            painter.drawRoundedRect(QRectF(rect()).adjusted(3 - ring, 3 - ring + 1, ring - 3, ring - 3 + 1), radius, radius);
        }
        painter.setPen(QPen(QColor(text.red(), text.green(), text.blue(), 40), 1));
        painter.setBrush(background);
        painter.drawRoundedRect(QRectF(rect()).adjusted(3.5, 3.5, -3.5, -3.5), radius - 3, radius - 3);
    }

    virtual void wheelEvent(QWheelEvent* event) override
    {
        slider->setValue(slider->value() + (event->angleDelta().y() > 0 ? 5 : -5));
        event->accept();
    }
};

static QToolButton* make_button(QWidget* parent, QString const& tool_tip, int side)
{
    auto* button = new QToolButton(parent);
    button->setToolTip(tool_tip);
    button->setAccessibleName(tool_tip);
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFixedSize(side, side);
    return button;
}

MediaCard::MediaCard(QWidget* parent)
    : QWidget(parent)
{
    setObjectName("FlameBirdMediaCard");
    setAttribute(Qt::WA_StyledBackground, false);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    // The preview, what plays and who made it, and the button that unfolds the card.
    auto* header = new QHBoxLayout;
    header->setSpacing(4);
    m_preview = new QLabel(this);
    m_preview->setFixedSize(PREVIEW_SIDE, PREVIEW_SIDE);
    header->addWidget(m_preview, 0, Qt::AlignVCenter);
    // Folded, the preview holds the play button.
    m_preview_play_button = new QToolButton(m_preview);
    m_preview_play_button->setCursor(Qt::PointingHandCursor);
    m_preview_play_button->setFocusPolicy(Qt::NoFocus);
    m_preview_play_button->setFixedSize(28, 28);
    m_preview_play_button->setIconSize({ 16, 16 });
    m_preview_play_button->move((PREVIEW_SIDE - 28) / 2, (PREVIEW_SIDE - 28) / 2);
    m_preview_play_button->setStyleSheet("QToolButton { border: none; border-radius: 14px; background: rgba(0, 0, 0, 120); }"
                                         " QToolButton:hover { background: rgba(0, 0, 0, 170); }");
    QObject::connect(m_preview_play_button, &QToolButton::clicked, this, [this] { toggle_play(); });
    auto* labels = new QVBoxLayout;
    labels->setSpacing(1);
    m_title = new ElidedLabel({}, Qt::ElideRight, this);
    m_title->setTextFormat(Qt::PlainText);
    auto title_font = m_title->font();
    title_font.setWeight(QFont::DemiBold);
    m_title->setFont(title_font);
    labels->addWidget(m_title);
    m_artist = new ElidedLabel({}, Qt::ElideRight, this);
    m_artist->setTextFormat(Qt::PlainText);
    labels->addWidget(m_artist);
    header->addLayout(labels, 1);
    // The tab's volume sits by the button that unfolds the card.
    m_volume_button = make_button(this, "Mute tab", 26);
    QObject::connect(m_volume_button, &QToolButton::clicked, this, [this] {
        if (on_mute_toggle)
            on_mute_toggle();
    });
    header->addWidget(m_volume_button, 0, Qt::AlignVCenter);
    m_expand_button = make_button(this, "Show video", 26);
    QObject::connect(m_expand_button, &QToolButton::clicked, this, [this] {
        set_expanded(!m_expanded);
        if (m_expanded && !m_has_picture_in_picture && on_picture_in_picture_request) {
            m_picture_in_picture_failed = false;
            m_picture_in_picture_timeout->start();
            on_picture_in_picture_request();
            update_expanded_parts();
        }
    });
    header->addWidget(m_expand_button, 0, Qt::AlignVCenter);
    header->setSpacing(4);
    layout->addLayout(header);

    // Unfolded, the video in Picture-in-Picture, and the button that takes it out of the sidebar.
    m_picture_in_picture_slot = new QVBoxLayout;
    m_picture_in_picture_slot->setContentsMargins(0, 2, 0, 0);
    m_picture_in_picture_slot->setSpacing(4);
    layout->addLayout(m_picture_in_picture_slot);
    m_picture_in_picture_bar = new QWidget(this);
    auto* picture_in_picture_bar_layout = new QHBoxLayout(m_picture_in_picture_bar);
    picture_in_picture_bar_layout->setContentsMargins(0, 0, 0, 0);
    picture_in_picture_bar_layout->setSpacing(6);
    m_picture_in_picture_note = new QLabel(m_picture_in_picture_bar);
    m_picture_in_picture_note->setWordWrap(true);
    picture_in_picture_bar_layout->addWidget(m_picture_in_picture_note, 1);
    m_pop_out_button = make_button(m_picture_in_picture_bar, "Open in its own window", 26);
    QObject::connect(m_pop_out_button, &QToolButton::clicked, this, [this] {
        if (m_popped_out) {
            if (on_return_to_sidebar)
                on_return_to_sidebar();
        } else if (on_pop_out) {
            on_pop_out();
        }
    });
    picture_in_picture_bar_layout->addWidget(m_pop_out_button, 0, Qt::AlignVCenter);
    m_picture_in_picture_slot->addWidget(m_picture_in_picture_bar);

    // The bar to drag through what plays, with the time played and its length right under it.
    m_seek_area = new QWidget(this);
    auto* seek_layout = new QVBoxLayout(m_seek_area);
    seek_layout->setContentsMargins(0, 0, 0, 0);
    seek_layout->setSpacing(0);
    m_seek_slider = new MediaSeekSlider(m_seek_area);
    m_seek_slider->setFixedHeight(16);
    m_seek_slider->setRange(0, SEEK_RESOLUTION);
    m_seek_slider->setFocusPolicy(Qt::NoFocus);
    m_seek_slider->setCursor(Qt::PointingHandCursor);
    m_seek_slider->setAccessibleName("Position");
    QObject::connect(m_seek_slider, &QSlider::valueChanged, this, [this](int value) {
        if (!m_seek_slider->isSliderDown() || !m_state.has_value() || !m_state->position.has_value())
            return;
        m_elapsed->setText(format_time((value * m_state->position->duration) / SEEK_RESOLUTION));
    });
    m_seek_slider->on_seek = [this](int value) {
        if (!m_state.has_value() || !m_state->position.has_value())
            return;
        auto& position = *m_state->position;
        position.position = (value * position.duration) / SEEK_RESOLUTION;
        position.last_position_updated_time = MonotonicTime::now();
        send_media_action(MediaSessionAction::Seekto, position.position);
        update_position();
    };
    seek_layout->addWidget(m_seek_slider);
    auto* times = new QHBoxLayout;
    times->setContentsMargins(2, 0, 2, 0);
    m_elapsed = new QLabel(m_seek_area);
    m_duration = new QLabel(m_seek_area);
    times->addWidget(m_elapsed);
    times->addStretch(1);
    times->addWidget(m_duration);
    seek_layout->addLayout(times);
    layout->addWidget(m_seek_area);

    // The play controls, and the tab's volume.
    m_controls_row = new QWidget(this);
    auto* controls = new QHBoxLayout(m_controls_row);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(2);
    controls->addStretch(1);
    m_previous_button = make_button(m_controls_row, "Previous", 30);
    QObject::connect(m_previous_button, &QToolButton::clicked, this, [] { send_media_action(MediaSessionAction::Previoustrack); });
    controls->addWidget(m_previous_button);
    m_play_button = make_button(m_controls_row, "Play", 36);
    QObject::connect(m_play_button, &QToolButton::clicked, this, [this] { toggle_play(); });
    // FlameBird: play and pause live on the preview only, so the row holds no play button of its own.
    m_play_button->hide();
    m_next_button = make_button(m_controls_row, "Next", 30);
    QObject::connect(m_next_button, &QToolButton::clicked, this, [] { send_media_action(MediaSessionAction::Nexttrack); });
    controls->addWidget(m_next_button);
    controls->addStretch(1);
    m_volume_popup = new MediaVolumePopup(this);
    m_volume_slider = m_volume_popup->slider;
    m_volume_button->installEventFilter(this);
    m_volume_popup->installEventFilter(this);
    m_volume_popup_hide_timer = new QTimer(this);
    m_volume_popup_hide_timer->setSingleShot(true);
    m_volume_popup_hide_timer->setInterval(350);
    QObject::connect(m_volume_popup_hide_timer, &QTimer::timeout, this, [this] {
        if (!m_volume_slider->isSliderDown())
            m_volume_popup->hide();
        else
            m_volume_popup_hide_timer->start();
    });
    QObject::connect(m_volume_slider, &QSlider::valueChanged, this, [this](int value) {
        m_volume_slider->setToolTip(QStringLiteral("Volume %1%").arg(value));
        if (on_volume_change)
            on_volume_change(static_cast<float>(value) / 100.0f);
    });
    layout->addWidget(m_controls_row);

    // A video that does not come into Picture-in-Picture soon is not waited for.
    m_picture_in_picture_timeout = new QTimer(this);
    m_picture_in_picture_timeout->setSingleShot(true);
    m_picture_in_picture_timeout->setInterval(6000);
    QObject::connect(m_picture_in_picture_timeout, &QTimer::timeout, this, [this] {
        if (m_has_picture_in_picture)
            return;
        m_picture_in_picture_failed = true;
        update_expanded_parts();
    });

    // The position moves on while the media plays, without anything new from the page.
    m_position_timer = new QTimer(this);
    m_position_timer->setInterval(250);
    QObject::connect(m_position_timer, &QTimer::timeout, this, [this] { update_position(); });

    update_colors();
    update_expanded_parts();
}

MediaCard::~MediaCard()
{
    // The volume pill floats in the window rather than in the card once it has shown, so it goes with the card by hand.
    if (m_volume_popup && m_volume_popup->parentWidget() != this)
        m_volume_popup->deleteLater();
}

void MediaCard::set_state(Optional<Web::MediaSession::MediaSessionState> const& state)
{
    // NB: While the bar is dragged, what it shows is the user's, until it is let go.
    m_state = state;
    if (!m_state.has_value())
        return;

    auto title = m_state->title.is_empty() ? QStringLiteral("Playing") : qstring_from_ak_string(m_state->title);
    m_title->setText(title);
    m_title->setToolTip(title);
    auto artist = qstring_from_ak_string(m_state->artist.is_empty() ? m_state->album : m_state->artist);
    m_artist->setText(artist);
    m_artist->setVisible(!artist.isEmpty());

    auto supports = [&](MediaSessionAction action) { return m_state->supported_actions.contains_slow(action); };
    m_previous_button->setVisible(supports(MediaSessionAction::Previoustrack));
    m_next_button->setVisible(supports(MediaSessionAction::Nexttrack));
    auto can_seek = m_state->position.has_value() && isfinite(m_state->position->duration) && m_state->position->duration > 0;
    m_seek_slider->setEnabled(can_seek && supports(MediaSessionAction::Seekto));
    m_shows_progress = can_seek;
    m_seek_area->setVisible(m_expanded && can_seek);

    update_preview();
    update_play_button();
    update_position();
    if (m_state->playback_state == MediaSessionPlaybackState::Playing && can_seek)
        m_position_timer->start();
    else
        m_position_timer->stop();
}

void MediaCard::set_fallback_preview(QIcon icon)
{
    m_fallback_preview = AK::move(icon);
    update_preview();
}

void MediaCard::set_volume(float volume, bool muted)
{
    m_muted = muted;
    {
        QSignalBlocker blocker(m_volume_slider);
        m_volume_slider->setValue(static_cast<int>(round(clamp(volume, 0.0f, 1.0f) * 100)));
    }
    m_volume_slider->setToolTip(QStringLiteral("Volume %1%").arg(m_volume_slider->value()));
    auto palette = Theme::chrome_palette(*this);
    auto quiet = muted || m_volume_slider->value() == 0;
    m_volume_button->setIcon(create_chrome_icon(quiet ? ChromeIcon::VolumeMuted : ChromeIcon::Volume, palette));
    m_volume_button->setToolTip(muted ? "Unmute tab" : "Mute tab");
    m_volume_button->setAccessibleName(m_volume_button->toolTip());
}

void MediaCard::set_picture_in_picture_frame(QWidget& frame)
{
    m_picture_in_picture_frame = &frame;
    frame.setParent(this);
    m_picture_in_picture_slot->insertWidget(0, &frame);
    update_expanded_parts();
}

void MediaCard::set_picture_in_picture_state(bool has_picture_in_picture, bool popped_out)
{
    // A video that just went into Picture-in-Picture unfolds the card, so that it is seen.
    if (has_picture_in_picture && !m_has_picture_in_picture && !popped_out)
        m_expanded = true;
    m_has_picture_in_picture = has_picture_in_picture;
    m_popped_out = popped_out;
    if (has_picture_in_picture) {
        m_picture_in_picture_timeout->stop();
        m_picture_in_picture_failed = false;
    }
    update_expanded_parts();
}

void MediaCard::set_expanded(bool expanded)
{
    if (m_expanded == expanded)
        return;
    m_expanded = expanded;
    update_expanded_parts();
}

void MediaCard::update_expanded_parts()
{
    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto device_pixel_ratio = devicePixelRatioF();
    m_expand_button->setIcon(media_icon(m_expanded ? MediaGlyph::Collapse : MediaGlyph::Expand, text, 18, device_pixel_ratio));
    m_expand_button->setToolTip(m_expanded ? "Hide video" : "Show video");
    m_expand_button->setAccessibleName(m_expand_button->toolTip());

    if (m_picture_in_picture_frame)
        m_picture_in_picture_frame->setVisible(m_expanded && m_has_picture_in_picture && !m_popped_out);
    m_picture_in_picture_bar->setVisible(m_expanded);
    m_seek_area->setVisible(m_expanded && m_shows_progress);
    m_controls_row->setVisible(m_expanded);

    if (!m_has_picture_in_picture && m_picture_in_picture_failed)
        m_picture_in_picture_note->setText("There is no video to show here.");
    else if (!m_has_picture_in_picture)
        m_picture_in_picture_note->setText("Opening the video…");
    else if (m_popped_out)
        m_picture_in_picture_note->setText("The video is in its own window.");
    else
        m_picture_in_picture_note->setText({});
    m_pop_out_button->setVisible(m_has_picture_in_picture);
    m_pop_out_button->setIcon(media_icon(m_popped_out ? MediaGlyph::ReturnToSidebar : MediaGlyph::PopOut, text, 18, device_pixel_ratio));
    m_pop_out_button->setToolTip(m_popped_out ? "Bring the video back to the sidebar" : "Open the video in its own window");
    m_pop_out_button->setAccessibleName(m_pop_out_button->toolTip());
    updateGeometry();
}

double MediaCard::current_position() const
{
    if (!m_state.has_value() || !m_state->position.has_value())
        return 0;
    auto const& position = *m_state->position;
    auto value = position.position;
    if (m_state->playback_state == MediaSessionPlaybackState::Playing)
        value += (MonotonicTime::now() - position.last_position_updated_time).to_seconds_f64() * position.playback_rate;
    return clamp(value, 0.0, position.duration);
}

void MediaCard::update_position()
{
    if (!m_state.has_value() || !m_state->position.has_value() || m_seek_slider->isSliderDown())
        return;
    auto duration = m_state->position->duration;
    if (!isfinite(duration) || duration <= 0)
        return;
    auto position = current_position();
    m_progress = position / duration;
    update();
    QSignalBlocker blocker(m_seek_slider);
    m_seek_slider->setValue(static_cast<int>((position / duration) * SEEK_RESOLUTION));
    m_elapsed->setText(format_time(position));
    m_duration->setText(format_time(duration));
}

void MediaCard::update_play_button()
{
    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto is_playing = m_state.has_value() && m_state->playback_state == MediaSessionPlaybackState::Playing;
    m_play_button->setIcon(media_icon(is_playing ? MediaGlyph::Pause : MediaGlyph::Play, text, 22, devicePixelRatioF()));
    m_play_button->setIconSize({ 22, 22 });
    m_play_button->setToolTip(is_playing ? "Pause" : "Play");
    m_play_button->setAccessibleName(m_play_button->toolTip());
    m_preview_play_button->setIcon(media_icon(is_playing ? MediaGlyph::Pause : MediaGlyph::Play, Qt::white, 16, devicePixelRatioF()));
    m_preview_play_button->setToolTip(m_play_button->toolTip());
    m_preview_play_button->setAccessibleName(m_play_button->toolTip());
}

void MediaCard::toggle_play()
{
    auto is_playing = m_state.has_value() && m_state->playback_state == MediaSessionPlaybackState::Playing;
    send_media_action(is_playing ? MediaSessionAction::Pause : MediaSessionAction::Play);
}

void MediaCard::show_volume_popup()
{
    m_volume_popup_hide_timer->stop();
    // NB: The card is built before it is put in a window, so the pill moves to the card's window when it first shows.
    if (m_volume_popup->parentWidget() != window()) {
        m_volume_popup->setParent(window());
        m_volume_popup->hide();
    }
    place_volume_popup();
    m_volume_popup->show();
    m_volume_popup->raise();
}

// The pill stands over the volume button, its foot over the button's top, or hangs under it where there is no room
// above.
void MediaCard::place_volume_popup()
{
    auto* top_level = m_volume_popup->parentWidget();
    if (!top_level)
        return;
    static constexpr int pill_width = 36;
    static constexpr int pill_height = 128;
    auto button_rect = QRect(m_volume_button->mapTo(top_level, QPoint()), m_volume_button->size());
    auto x = button_rect.center().x() - (pill_width / 2) + 1;
    auto y = button_rect.top() - pill_height + 4;
    if (y < 0)
        y = button_rect.bottom() - 4;
    m_volume_popup->setGeometry(x, y, pill_width, pill_height);
}

void MediaCard::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    if (m_volume_popup)
        m_volume_popup->hide();
}

bool MediaCard::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_volume_button || watched == m_volume_popup) {
        switch (event->type()) {
        case QEvent::Enter:
            show_volume_popup();
            break;
        case QEvent::Leave:
            m_volume_popup_hide_timer->start();
            break;
        case QEvent::Wheel:
            if (watched == m_volume_button) {
                auto* wheel = static_cast<QWheelEvent*>(event);
                m_volume_slider->setValue(m_volume_slider->value() + (wheel->angleDelta().y() > 0 ? 5 : -5));
                show_volume_popup();
                return true;
            }
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MediaCard::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_volume_popup && m_volume_popup->isVisible())
        place_volume_popup();
}

// The artwork, or the fallback, cropped to a rounded square.
void MediaCard::update_preview()
{
    auto device_pixel_ratio = devicePixelRatioF();
    QPixmap pixmap(QSize(PREVIEW_SIDE, PREVIEW_SIDE) * device_pixel_ratio);
    pixmap.setDevicePixelRatio(device_pixel_ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, PREVIEW_SIDE, PREVIEW_SIDE), 10, 10);
    painter.setClipPath(clip);

    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    if (m_state.has_value() && m_state->artwork) {
        auto const& bitmap = *m_state->artwork;
        QImage image(bitmap.scanline_u8(0), bitmap.width(), bitmap.height(), static_cast<qsizetype>(bitmap.pitch()), QImage::Format_ARGB32);
        auto scaled = image.scaled(QSize(PREVIEW_SIDE, PREVIEW_SIDE) * device_pixel_ratio, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        auto source = QRectF((scaled.width() - (PREVIEW_SIDE * device_pixel_ratio)) / 2, (scaled.height() - (PREVIEW_SIDE * device_pixel_ratio)) / 2, PREVIEW_SIDE * device_pixel_ratio, PREVIEW_SIDE * device_pixel_ratio);
        painter.drawImage(QRectF(0, 0, PREVIEW_SIDE, PREVIEW_SIDE), scaled, source);
    } else {
        painter.fillRect(QRectF(0, 0, PREVIEW_SIDE, PREVIEW_SIDE), QColor(text.red(), text.green(), text.blue(), 30));
        if (!m_fallback_preview.isNull())
            m_fallback_preview.paint(&painter, QRect(PREVIEW_SIDE / 4, PREVIEW_SIDE / 4, PREVIEW_SIDE / 2, PREVIEW_SIDE / 2));
    }
    painter.end();
    m_preview->setPixmap(pixmap);
}

void MediaCard::update_colors()
{
    if (m_updating_colors)
        return;
    m_updating_colors = true;
    auto palette = Theme::chrome_palette(*this);
    auto text = palette.color(QPalette::ButtonText);
    auto muted_text = QColor(text.red(), text.green(), text.blue(), 160);
    auto hover = QColor(text.red(), text.green(), text.blue(), 40);
    auto track = QColor(text.red(), text.green(), text.blue(), 50);
    auto accent = Theme::accent();
    setStyleSheet(QStringLiteral(
        "QToolButton { border: none; border-radius: 8px; background: transparent; color: %1; }"
        "QToolButton:hover { background: %2; }"
        "QLabel { color: %1; background: transparent; }"
        "QSlider::groove:horizontal { height: 4px; border-radius: 2px; background: %3; }"
        "QSlider::sub-page:horizontal { height: 4px; border-radius: 2px; background: %4; }"
        "QSlider::handle:horizontal { width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; background: %4; }"
        "QSlider::handle:horizontal:disabled { background: transparent; }")
                      .arg(text.name(QColor::HexArgb), hover.name(QColor::HexArgb), track.name(QColor::HexArgb), accent.name(QColor::HexArgb)));
    m_artist->setStyleSheet(QStringLiteral("color: %1;").arg(muted_text.name(QColor::HexArgb)));
    auto small_font = font();
    small_font.setPointSizeF(small_font.pointSizeF() * 0.85);
    m_volume_popup->setStyleSheet(QStringLiteral(
        "QSlider::groove:vertical { width: 4px; border-radius: 2px; background: %1; }"
        "QSlider::add-page:vertical { width: 4px; border-radius: 2px; background: %2; }"
        "QSlider::sub-page:vertical { width: 4px; border-radius: 2px; background: %1; }"
        "QSlider::handle:vertical { width: 12px; height: 12px; margin: 0 -4px; border-radius: 6px; background: %2; }")
                                      .arg(track.name(QColor::HexArgb), accent.name(QColor::HexArgb)));
    m_volume_popup->update();
    for (auto* label : { m_elapsed, m_duration, m_picture_in_picture_note }) {
        label->setFont(small_font);
        label->setStyleSheet(QStringLiteral("color: %1;").arg(muted_text.name(QColor::HexArgb)));
    }
    auto device_pixel_ratio = devicePixelRatioF();
    m_previous_button->setIcon(media_icon(MediaGlyph::Previous, text, 18, device_pixel_ratio));
    m_next_button->setIcon(media_icon(MediaGlyph::Next, text, 18, device_pixel_ratio));
    set_volume(static_cast<float>(m_volume_slider->value()) / 100.0f, m_muted);
    update_play_button();
    update_expanded_parts();
    update_preview();
    m_updating_colors = false;
}

void MediaCard::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        update_colors();
}

void MediaCard::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    auto text = Theme::chrome_palette(*this).color(QPalette::ButtonText);
    painter.setPen(QPen(QColor(text.red(), text.green(), text.blue(), 34), 1));
    painter.setBrush(QColor(text.red(), text.green(), text.blue(), 20));
    auto card_rect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.drawRoundedRect(card_rect, CARD_RADIUS, CARD_RADIUS);

    // Folded, how far it has played runs along the card's bottom edge.
    if (!m_expanded && m_shows_progress) {
        QPainterPath clip;
        clip.addRoundedRect(card_rect, CARD_RADIUS, CARD_RADIUS);
        painter.setClipPath(clip);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(text.red(), text.green(), text.blue(), 30));
        painter.drawRect(QRectF(card_rect.left(), card_rect.bottom() - 3, card_rect.width(), 3));
        painter.setBrush(Theme::accent());
        painter.drawRect(QRectF(card_rect.left(), card_rect.bottom() - 3, card_rect.width() * clamp(m_progress, 0.0, 1.0), 3));
    }
}

}
