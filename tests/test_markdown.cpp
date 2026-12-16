// SPDX-License-Identifier: MPL-2.0
#include "preview/MarkdownRenderer.h"
#include "preview/MathRenderer.h"

#include <QImage>
#include <QTest>

class TestMarkdown : public QObject
{
    Q_OBJECT
private slots:
    void inlineMath()
    {
        const auto r = MarkdownRenderer::render(QStringLiteral("If $p \\to q$ and $p$, then $q$."));
        QCOMPARE(r.math.size(), 3);
        QCOMPARE(r.math.at(0).tex, QStringLiteral("p \\to q"));
        QVERIFY(!r.math.at(0).display);
        QVERIFY(r.html.contains(MarkdownRenderer::mathPlaceholder(2)));
        QVERIFY(!r.html.contains(QLatin1String("x-equation")));
    }
    void displayMath()
    {
        const auto r = MarkdownRenderer::render(QStringLiteral("Text\n\n$$\\forall x\\, (Px \\lor \\neg Px)$$\n\nMore"));
        QCOMPARE(r.math.size(), 1);
        QVERIFY(r.math.at(0).display);
        QCOMPARE(r.math.at(0).tex, QStringLiteral("\\forall x\\, (Px \\lor \\neg Px)"));
        QVERIFY(r.html.contains(QStringLiteral("<p align=\"center\">%1</p>").arg(MarkdownRenderer::mathPlaceholder(0))));
    }
    void escapedEntitiesInMath()
    {
        const auto r = MarkdownRenderer::render(QStringLiteral("$a < b \\& c > d$"));
        QCOMPARE(r.math.size(), 1);
        QCOMPARE(r.math.at(0).tex, QStringLiteral("a < b \\& c > d"));
    }
    void latexBlock()
    {
        const QString src = QStringLiteral("Before\n\n```latex\n\\usepackage{forest}\n\\begin{forest}[S [NP] [VP]]\\end{forest}\n```\n\nAfter");
        const auto r = MarkdownRenderer::render(src);
        QCOMPARE(r.latexBlocks.size(), 1);
        QVERIFY(r.latexBlocks.at(0).contains(QLatin1String("\\begin{forest}[S [NP] [VP]]")));
        QVERIFY(r.html.contains(MarkdownRenderer::blockPlaceholder(0)));
        QVERIFY(r.html.contains(QLatin1String("After")));
    }
    void otherCodeBlocksUntouched()
    {
        const auto r = MarkdownRenderer::render(QStringLiteral("```python\nprint('$x$')\n```"));
        QCOMPARE(r.latexBlocks.size(), 0);
        QCOMPARE(r.math.size(), 0);
        QVERIFY(r.html.contains(QLatin1String("language-python")));
    }
    void plainText()
    {
        const auto r = MarkdownRenderer::renderPlain(QStringLiteral("One <b>\nline\n\nTwo $x$"));
        QCOMPARE(r.math.size(), 0);
        QVERIFY(r.html.contains(QLatin1String("<p>One &lt;b&gt;<br/>line</p>")));
        QVERIFY(r.html.contains(QLatin1String("<p>Two $x$</p>")));
    }

    // Half-typed formulas, as the live preview sees them while one writes or deletes.
    // An accent with nothing under it made MicroTeX read past a font table (caught
    // in a build with -fsanitize=address; in a plain build it crashed now and then),
    // and a lone "}" in display math crashed it outright.
    void unfinishedMath()
    {
        MathRenderer &m = MathRenderer::instance();
        for (const char *tex : {"\\b", "\\hat", "\\bar", "\\vec", "\\dot", "\\ddot", "\\tilde", "\\acute",
                                "\\grave", "\\check", "\\breve", "\\u", "\\v", "\\H", "\\b x", "\\hat{}",
                                "\\frac", "\\sqrt", "x^", "\\left(", "\\begin{matrix}", "{", "}", "\\displaystyle }", "\\limits",
                                "\\multicolumn{2}{c}", "\\mathop\\choose"}) {
            QString error;
            m.render(QString::fromLatin1(tex), false, 17, Qt::black, 1, &error);
            m.render(QString::fromLatin1(tex), true, 19, Qt::black, 2, &error);
        }
        // A mistake inside braces used to leave MicroTeX pointing at freed memory, and the
        // formula after it crashed.
        {
            QString error;
            QVERIFY(m.render(QStringLiteral("x^{&}"), false, 17, Qt::black, 1, &error).isNull());
            QVERIFY(!error.isEmpty());
            QVERIFY(!m.render(QStringLiteral("x + 1"), false, 17, Qt::black, 1, &error).isNull());
        }
        QString error;
        QVERIFY2(!m.render(QStringLiteral("\\hat{a} + \\vec{v}"), false, 17, Qt::black, 1, &error).isNull(),
                 qPrintable(error));
    }
};

QTEST_MAIN(TestMarkdown)
#include "test_markdown.moc"
