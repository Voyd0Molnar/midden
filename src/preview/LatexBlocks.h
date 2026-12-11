// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QHash>
#include <QImage>
#include <QObject>
#include <QStringList>

class QProcess;

// Typesets ```latex blocks with a real TeX engine (tectonic, or pdflatex as a
// fallback) into PDFs cached by content, and renders them for the preview.
class LatexBlocks : public QObject
{
    Q_OBJECT
public:
    enum class State { Ready, Pending, Failed, NoEngine };

    explicit LatexBlocks(QObject *parent = nullptr);
    ~LatexBlocks() override;

    // Where PDFs are cached: <project>/.indeks/latex, or a user cache dir.
    void setCacheDir(const QString &dir);
    QString cacheDir() const { return m_cacheDir; }

    static QString buildDocument(const QString &block);
    static QString engine(); // path of tectonic or pdflatex, empty if none
    static QString keyFor(const QString &block);

    State state(const QString &key, QString *error = nullptr) const;
    QString pdfPath(const QString &key) const;
    QImage image(const QString &key, qreal pixelsPerPoint, qreal dpr, const QColor &tint);

    // Compile what is missing; anything queued for an older text is dropped.
    void request(const QStringList &blocks);

    // Synchronous version for export (safe to call from a worker thread).
    static QString compileBlocking(const QString &block, const QString &cacheDir, QString *error);

signals:
    void blockFinished(const QString &key);

private:
    void startNext();
    static QStringList arguments(const QString &engine, const QString &texFile, const QString &outDir);
    static QString extractError(const QString &log);

    QString m_cacheDir;
    QStringList m_queue;
    QHash<QString, QString> m_documents;
    QHash<QString, QString> m_errors;
    QHash<QString, QImage> m_images;
    QString m_running;
    QString m_workDir;
    QProcess *m_process = nullptr;
};
