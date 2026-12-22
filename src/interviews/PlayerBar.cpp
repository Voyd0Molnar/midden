// SPDX-License-Identifier: MPL-2.0
#include "PlayerBar.h"

#include "Transcript.h"

#include <QAudioOutput>
#include <QComboBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMediaPlayer>
#include <QSettings>
#include <QSlider>
#include <QToolButton>
#include <QUrl>

namespace {
constexpr qint64 kResumeStepBack = 1500;
}

PlayerBar::PlayerBar(QWidget *parent)
    : QWidget(parent)
    , m_player(new QMediaPlayer(this))
    , m_play(new QToolButton)
    , m_back(new QToolButton)
    , m_forward(new QToolButton)
    , m_slider(new QSlider(Qt::Horizontal))
    , m_time(new QLabel)
    , m_speed(new QComboBox)
    , m_follow(new QToolButton)
{
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this] { applyPending(); });
    // Tests and screenshots run offscreen: never make a sound there.
    if (QGuiApplication::platformName() != QLatin1String("offscreen") && qEnvironmentVariableIsEmpty("MIDDEN_MUTE")) {
        m_audio = new QAudioOutput(this);
        m_player->setAudioOutput(m_audio);
    }
    m_play->setText(QStringLiteral("▶"));
    m_back->setText(QStringLiteral("−5 s"));
    m_forward->setText(QStringLiteral("+5 s"));
    showKeys({}, {}, {});
    m_follow->setText(tr("Follow"));
    m_follow->setCheckable(true);
    m_follow->setChecked(QSettings().value(QStringLiteral("player/follow"), true).toBool());
    m_follow->setToolTip(tr("Keep the line being played in view"));
    for (qreal r : {0.5, 0.75, 1.0, 1.25, 1.5, 2.0})
        m_speed->addItem(QStringLiteral("%1×").arg(QLocale().toString(r)), r);
    m_speed->setCurrentIndex(2);
    m_speed->setToolTip(tr("Playback speed"));
    m_time->setMinimumWidth(m_time->fontMetrics().horizontalAdvance(QStringLiteral("00:00:00 / 00:00:00")));
    m_slider->setRange(0, 0);

    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(4, 2, 4, 2);
    l->setSpacing(4);
    l->addWidget(m_back);
    l->addWidget(m_play);
    l->addWidget(m_forward);
    l->addWidget(m_slider, 1);
    l->addWidget(m_time);
    l->addWidget(m_speed);
    l->addWidget(m_follow);

    connect(m_play, &QToolButton::clicked, this, &PlayerBar::togglePlay);
    connect(m_back, &QToolButton::clicked, this, [this] { seekBy(-5000); });
    connect(m_forward, &QToolButton::clicked, this, [this] { seekBy(5000); });
    connect(m_follow, &QToolButton::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("player/follow"), on); });
    connect(m_speed, &QComboBox::currentIndexChanged, this,
            [this] { m_player->setPlaybackRate(m_speed->currentData().toReal()); });
    connect(m_slider, &QSlider::sliderPressed, this, [this] { m_dragging = true; });
    connect(m_slider, &QSlider::sliderReleased, this, [this] {
        m_dragging = false;
        seek(m_slider->value());
    });
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        m_slider->setRange(0, int(d));
        updateTime();
    });
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](qint64 p) {
        if (!m_dragging)
            m_slider->setValue(int(p));
        updateTime();
        emit positionChanged(p);
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
        m_play->setText(s == QMediaPlayer::PlayingState ? QStringLiteral("❚❚") : QStringLiteral("▶"));
        emit playingChanged(s == QMediaPlayer::PlayingState);
    });
    updateTime();
}

void PlayerBar::setSource(const QString &audioFile)
{
    if (audioFile == m_source)
        return;
    m_player->stop();
    m_pending = -1;
    m_pendingPlay = false;
    m_source = audioFile;
    m_player->setSource(audioFile.isEmpty() ? QUrl() : QUrl::fromLocalFile(audioFile));
    m_userPaused = false;
    updateTime();
}

void PlayerBar::clear()
{
    setSource(QString());
}

qint64 PlayerBar::position() const { return m_pending >= 0 ? m_pending : m_player->position(); }

bool PlayerBar::ready() const
{
    switch (m_player->mediaStatus()) {
    case QMediaPlayer::LoadedMedia:
    case QMediaPlayer::BufferingMedia:
    case QMediaPlayer::BufferedMedia:
    case QMediaPlayer::EndOfMedia:
        return true;
    default:
        return false;
    }
}

void PlayerBar::applyPending()
{
    if (m_pending < 0 || !ready())
        return;
    const qint64 to = m_pending;
    const bool play = m_pendingPlay;
    m_pending = -1;
    m_pendingPlay = false;
    m_player->setPosition(to);
    if (play)
        m_player->play();
}
qint64 PlayerBar::duration() const { return m_player->duration(); }
bool PlayerBar::isPlaying() const { return m_player->playbackState() == QMediaPlayer::PlayingState; }
bool PlayerBar::follow() const { return m_follow->isChecked(); }

void PlayerBar::playFrom(qint64 ms)
{
    m_userPaused = false;
    if (!ready() && !m_source.isEmpty()) {
        m_pending = qMax<qint64>(0, ms);
        m_pendingPlay = true;
        emit positionChanged(m_pending);
        return;
    }
    m_player->setPosition(qMax<qint64>(0, ms));
    m_player->play();
}

void PlayerBar::seek(qint64 ms)
{
    m_userPaused = false;
    if (!ready() && !m_source.isEmpty()) {
        m_pending = qMax<qint64>(0, ms);
        emit positionChanged(m_pending);
        return;
    }
    const qint64 d = m_player->duration();
    m_player->setPosition(d > 0 ? qBound<qint64>(0, ms, d) : qMax<qint64>(0, ms));
}

void PlayerBar::showKeys(const QString &play, const QString &back, const QString &forward)
{
    const auto with = [](const QString &what, const QString &keys) {
        return keys.isEmpty() ? what : QStringLiteral("%1 (%2)").arg(what, keys);
    };
    m_play->setToolTip(with(tr("Play / pause"), play));
    m_back->setToolTip(with(tr("Back 5 seconds"), back));
    m_forward->setToolTip(with(tr("Forward 5 seconds"), forward));
}

void PlayerBar::togglePlay()
{
    if (isPlaying()) {
        pause();
        return;
    }
    if (m_userPaused)
        m_player->setPosition(qMax<qint64>(0, m_player->position() - kResumeStepBack));
    m_userPaused = false;
    m_player->play();
}

void PlayerBar::pause()
{
    m_player->pause();
    m_userPaused = true;
}

void PlayerBar::seekBy(qint64 ms)
{
    if (!ready() && !m_source.isEmpty()) {
        seek(position() + ms);
        return;
    }
    const qint64 d = m_player->duration(), to = m_player->position() + ms;
    m_player->setPosition(d > 0 ? qBound<qint64>(0, to, d) : qMax<qint64>(0, to));
}

void PlayerBar::updateTime()
{
    m_time->setText(QStringLiteral("%1 / %2").arg(Transcript::formatShort(m_player->position()),
                                                 Transcript::formatShort(m_player->duration())));
}
