// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QWidget>

class QMediaPlayer;
class QAudioOutput;
class QToolButton;
class QSlider;
class QLabel;
class QComboBox;

// A compact player for an interview recording. Resuming after a pause steps
// back a little, as transcribers expect.
class PlayerBar : public QWidget
{
    Q_OBJECT
public:
    explicit PlayerBar(QWidget *parent = nullptr);

    void setSource(const QString &audioFile);
    QString source() const { return m_source; }
    void clear();
    qint64 position() const;
    qint64 duration() const;
    bool isPlaying() const;
    bool follow() const;
    QMediaPlayer *player() const { return m_player; }
    // True when sound actually goes to the speakers (not in tests or screenshots).
    bool isAudible() const { return m_audio; }
    // The keys of the commands, for the tooltips.
    void showKeys(const QString &play, const QString &back, const QString &forward);
    QToolButton *backButton() const { return m_back; }

public slots:
    void playFrom(qint64 ms);
    void seek(qint64 ms);
    void togglePlay();
    void pause();
    void seekBy(qint64 ms);

signals:
    void positionChanged(qint64 ms);
    void playingChanged(bool playing);

private:
    void updateTime();

    QMediaPlayer *m_player;
    QAudioOutput *m_audio = nullptr;
    QToolButton *m_play;
    QToolButton *m_back;
    QToolButton *m_forward;
    QSlider *m_slider;
    QLabel *m_time;
    QComboBox *m_speed;
    QToolButton *m_follow;
    QString m_source;
    bool m_userPaused = false;
    bool m_dragging = false;
    // A seek asked for before the recording is loaded, applied once it is.
    qint64 m_pending = -1;
    bool m_pendingPlay = false;
    bool ready() const;
    void applyPending();
};
