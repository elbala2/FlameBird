/*
 * Copyright (c) 2026-present, the FlameBird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Function.h>
#include <AK/Optional.h>
#include <LibWebCommon/MediaSession/MediaSessionState.h>

#include <QIcon>
#include <QPointer>
#include <QWidget>

class QLabel;
class QSlider;
class QTimer;
class QToolButton;
class QVBoxLayout;

namespace Ladybird {

class ElidedLabel;
class MediaSeekSlider;
class MediaVolumePopup;

// FlameBird: what is playing, as a card in the sidebar like the one Android shows. Folded, it shows a preview of what
// plays with a play button over it, what plays, and how far it has played along its bottom edge. Unfolded, it adds
// the video in Picture-in-Picture, which a button takes out of the sidebar into a window of its own, a bar to drag
// through the media, the play controls, and the tab's volume, whose slider floats out of its button on hover.
class MediaCard final : public QWidget {
public:
    explicit MediaCard(QWidget* parent);
    virtual ~MediaCard() override;

    void set_state(Optional<Web::MediaSession::MediaSessionState> const&);
    // The picture shown when what plays gives no artwork, such as its tab's icon.
    void set_fallback_preview(QIcon);
    void set_volume(float volume, bool muted);
    // The frame that holds the Picture-in-Picture view, which the card shows while it is unfolded.
    void set_picture_in_picture_frame(QWidget&);
    void set_picture_in_picture_state(bool has_picture_in_picture, bool popped_out);
    void set_expanded(bool);
    bool is_expanded() const { return m_expanded; }
    void update_colors();

    Function<void(float)> on_volume_change;
    Function<void()> on_mute_toggle;
    Function<void()> on_picture_in_picture_request;
    Function<void()> on_pop_out;
    Function<void()> on_return_to_sidebar;

private:
    virtual void paintEvent(QPaintEvent*) override;
    virtual void changeEvent(QEvent*) override;
    virtual bool eventFilter(QObject*, QEvent*) override;
    virtual void resizeEvent(QResizeEvent*) override;
    virtual void hideEvent(QHideEvent*) override;

    void show_volume_popup();
    void place_volume_popup();
    void toggle_play();

    void update_position();
    void update_play_button();
    void update_preview();
    void update_expanded_parts();
    double current_position() const;

    Optional<Web::MediaSession::MediaSessionState> m_state;
    QIcon m_fallback_preview;
    bool m_expanded { false };
    bool m_has_picture_in_picture { false };
    bool m_popped_out { false };
    bool m_muted { false };
    bool m_updating_colors { false };

    QLabel* m_preview { nullptr };
    QToolButton* m_preview_play_button { nullptr };
    QWidget* m_seek_area { nullptr };
    QWidget* m_controls_row { nullptr };
    QPointer<MediaVolumePopup> m_volume_popup;
    QTimer* m_volume_popup_hide_timer { nullptr };
    QTimer* m_picture_in_picture_timeout { nullptr };
    bool m_picture_in_picture_failed { false };
    double m_progress { 0 };
    bool m_shows_progress { false };
    ElidedLabel* m_title { nullptr };
    ElidedLabel* m_artist { nullptr };
    QToolButton* m_expand_button { nullptr };
    QVBoxLayout* m_picture_in_picture_slot { nullptr };
    QPointer<QWidget> m_picture_in_picture_frame;
    QWidget* m_picture_in_picture_bar { nullptr };
    QLabel* m_picture_in_picture_note { nullptr };
    QToolButton* m_pop_out_button { nullptr };
    MediaSeekSlider* m_seek_slider { nullptr };
    QLabel* m_elapsed { nullptr };
    QLabel* m_duration { nullptr };
    QToolButton* m_previous_button { nullptr };
    QToolButton* m_play_button { nullptr };
    QToolButton* m_next_button { nullptr };
    QToolButton* m_volume_button { nullptr };
    QSlider* m_volume_slider { nullptr };
    QTimer* m_position_timer { nullptr };
};

}
