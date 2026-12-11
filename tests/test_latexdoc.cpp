// SPDX-License-Identifier: MPL-2.0
#include "preview/LatexBlocks.h"

#include <QTest>

class TestLatexDoc : public QObject
{
    Q_OBJECT
private slots:
    void wrapsBodyInStandalone()
    {
        const QString doc = LatexBlocks::buildDocument(QStringLiteral("\\[ a^2 + b^2 = c^2 \\]"));
        QVERIFY(doc.startsWith(QLatin1String("\\documentclass[varwidth,border=4pt]{standalone}")));
        QVERIFY(doc.contains(QLatin1String("\\begin{document}\n\\[ a^2 + b^2 = c^2 \\]\n\\end{document}")));
    }
    void movesPackagesToPreamble()
    {
        const QString doc = LatexBlocks::buildDocument(
            QStringLiteral("\\usepackage{fitch}\n\\begin{nd}\n\\hypo{1}{P}\n\\end{nd}\n"));
        const int pkg = doc.indexOf(QLatin1String("\\usepackage{fitch}"));
        const int begin = doc.indexOf(QLatin1String("\\begin{document}"));
        QVERIFY(pkg > 0);
        QVERIFY(pkg < begin);
        QVERIFY(doc.indexOf(QLatin1String("\\begin{nd}")) > begin);
    }
    void fullDocumentKept()
    {
        const QString full = QStringLiteral("\\documentclass{article}\n\\begin{document}x\\end{document}");
        QCOMPARE(LatexBlocks::buildDocument(full), full);
    }
    void keyDependsOnContent()
    {
        QVERIFY(LatexBlocks::keyFor(QStringLiteral("a")) != LatexBlocks::keyFor(QStringLiteral("b")));
        QCOMPARE(LatexBlocks::keyFor(QStringLiteral("a")), LatexBlocks::keyFor(QStringLiteral("a")));
    }
};

QTEST_MAIN(TestLatexDoc)
#include "test_latexdoc.moc"
