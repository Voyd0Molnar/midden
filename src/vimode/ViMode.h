// SPDX-License-Identifier: MIT
// Copyright (c) 2026 MIDDEN contributors
//
// A small, self-contained vi emulation for QPlainTextEdit. It covers the
// commands people use while writing prose: motions, operators with text
// objects (words, sentences, paragraphs, quotes, brackets), visual mode,
// search, registers, undo/redo, repeat and a few ex commands.
#pragma once

#include <QKeySequence>
#include <QObject>
#include <QString>
#include <QStringList>

class QPlainTextEdit;
class QKeyEvent;

class ViMode : public QObject
{
    Q_OBJECT
public:
    enum Mode { Normal, Insert, Visual, VisualLine, CommandLine };
    Q_ENUM(Mode)

    explicit ViMode(QPlainTextEdit *edit, QObject *parent = nullptr);
    ~ViMode() override;

    void setEnabled(bool on);
    bool isEnabled() const { return m_enabled; }
    Mode mode() const { return m_mode; }
    // Whether the vi mode has its own use for this key outside insert mode.
    static bool takes(const QKeySequence &key);

    // Feed keys in vim notation, e.g. "dw", "ciwword<Esc>", ":w<CR>".
    // Used by the tests; behaves as if the keys were typed.
    void feed(const QString &keys);

    // Text of the unnamed register (for tests and status display).
    QString registerText() const { return m_register.text; }

signals:
    void modeChanged(ViMode::Mode mode);
    void commandLineChanged(const QString &text); // ":w", "/szukaj", or empty
    void pendingKeysChanged(const QString &keys); // "d2", "ci", or empty
    void message(const QString &text);
    void writeRequested();
    void quitRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    enum class Result { Done, More, Fail };
    enum class MotionKind { Exclusive, Inclusive, Linewise };
    struct Motion {
        int target = 0;
        MotionKind kind = MotionKind::Exclusive;
    };
    struct Register {
        QString text;
        bool linewise = false;
    };

    static QStringList tokenize(const QString &keys);
    static QString tokenFor(QKeyEvent *event);
    static const QStringList &controlKeys();

    void processToken(const QString &token, bool synthetic);
    void handleInsertToken(const QString &token);
    void handleCommandLineToken(const QString &token);
    Result executePending();
    Result executeVisual(const QStringList &keys);

    // Parsing helpers. `i` is advanced past what was consumed.
    static bool parseCount(const QStringList &keys, int &i, int &count);
    Result parseMotion(const QStringList &keys, int &i, int count, bool hasCount, bool forOperator,
                       const QString &op, Motion &out);
    Result parseTextObject(const QStringList &keys, int &i, int count, int &start, int &end, bool &linewise);

    // Actions.
    void applyOperator(const QString &op, int start, int end, bool linewise, const QString &reg);
    void enterInsert(int position, int count = 1);
    void leaveInsert();
    void enterVisual(Mode visualMode);
    void leaveVisual();
    void updateVisualSelection();
    void paste(bool before, int count, const QString &reg);
    void runExCommand(const QString &cmd);
    bool search(const QString &pattern, bool forward, int from, bool moveCursor = true);
    void setMode(Mode m);
    void updateCursorShape();
    void setPosition(int pos, bool clamp = true);
    int position() const;
    void writeRegister(const QString &reg, const QString &text, bool linewise);
    Register readRegister(const QString &reg) const;

    // Text queries on the current document snapshot.
    QString text() const;
    int blockStart(int pos) const;
    int blockEnd(int pos) const;      // position of the newline (or end of text)
    int firstNonBlank(int pos) const;
    int clampNormal(int pos) const;   // keep the cursor on a character
    int lineNumber(int pos) const;    // 0-based
    int lineStartByNumber(int line) const;
    int charClass(int pos, bool bigWord) const;
    bool isBlankLine(int pos) const;
    int wordForward(int pos, bool big, bool stopAtLineEnd) const;
    int wordEndForward(int pos, bool big) const;
    int wordBackward(int pos, bool big) const;
    int wordEndBackward(int pos, bool big) const;
    QList<int> sentenceStarts(int from, int to) const;
    int paragraphForward(int pos) const;
    int paragraphBackward(int pos) const;
    int matchBracket(int pos) const;
    bool findEnclosing(int pos, QChar open, QChar close, int &openPos, int &closePos) const;
    int verticalMove(int pos, int lines, bool visual);

    QPlainTextEdit *m_edit;
    bool m_enabled = false;
    Mode m_mode = Normal;
    QStringList m_pending;
    QString m_commandLine;
    QChar m_commandPrefix;
    Register m_register;
    int m_visualAnchor = 0;
    int m_visualCursor = 0;
    int m_desiredColumn = -1;
    QString m_lastFind;   // "f", "F", "t" or "T" followed by the character
    QString m_lastSearch;
    bool m_lastSearchForward = true;
    QStringList m_lastChange;
    QStringList m_changeTokens;
    bool m_commandIsChange = false;
    bool m_changeRepeatable = false;
    bool m_replaying = false;
    int m_insertCount = 1;
    int m_insertStartToken = 0;
    QStringList m_insertRepeatPrefix;
    bool m_adjusting = false;
    mutable QString m_textCache;
    mutable bool m_textValid = false;
};
