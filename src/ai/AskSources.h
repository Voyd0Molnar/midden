// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

// Asking the sources: a local model reads passages found for a question and
// may only point at words in them. Whatever it points at is looked up in the
// passage; only words found there are shown, always taken from the source file,
// never from the model's reply.
namespace AskSources {

struct Passage {
    QString text;
    QString label; // "luhmannowski2021, s. 41" or "W03 0:43"
};
QJsonObject request(const QString &question, const QList<Passage> &passages);

struct Pointer {
    int passage = 0; // index into the passages, from 0
    QString quote;   // as the model wrote it: never shown
};
// The pointers in a chat completion; `error` when the reply is not what was asked for.
QList<Pointer> parseReply(const QJsonObject &reply, QString *error = nullptr);

// Where the model's words are in the passage: an exact match, or one that only
// differs in spaces, line breaks, hyphenation at a line end, kinds of quotation
// marks and dashes, or letter case. False when the words are not there.
bool locate(const QString &passage, const QString &quote, int *start, int *end);

} // namespace AskSources
