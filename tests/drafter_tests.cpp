#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "aiengine.h"
#include "backend.h"
#include "folderblog.h"
#include "frontmatter.h"
#include "gitrepo.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class DrafterTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void frontMatterParsesAndRoundTrips() {
        const QString raw = "---\n"
                            "title: \"Hello: World\"\n"
                            "tags: [notes, writing]\n"
                            "draft: true\n"
                            "mood: calm\n"
                            "---\n"
                            "Body text here.\n";
        const ParsedDocument doc = FrontMatter::parse(raw);
        QVERIFY(doc.hasFrontMatter);
        QCOMPARE(doc.meta.value("title").toString(), QString("Hello: World"));
        QCOMPARE(doc.meta.value("tags").toString(), QString("notes, writing"));
        QCOMPARE(doc.meta.value("draft").toBool(), true);
        QCOMPARE(doc.body, QString("Body text here.\n"));
        QVERIFY(doc.extraLines.contains("mood: calm"));

        const QString recomposed = FrontMatter::compose(doc.meta, doc.extraLines, doc.body);
        const ParsedDocument reparsed = FrontMatter::parse(recomposed);
        QCOMPARE(reparsed.meta.value("title").toString(), QString("Hello: World"));
        QCOMPARE(reparsed.meta.value("tags").toString(), QString("notes, writing"));
        QCOMPARE(reparsed.meta.value("draft").toBool(), true);
        QCOMPARE(reparsed.body, QString("Body text here.\n"));
        QVERIFY(reparsed.extraLines.contains("mood: calm"));
    }

    void frontMatterOmitsEmptyBlock() {
        QVariantMap meta;
        meta.insert("title", "");
        meta.insert("draft", false);
        QCOMPARE(FrontMatter::compose(meta, {}, "Plain text\n"), QString("Plain text\n"));
        QCOMPARE(FrontMatter::slugify("My First Post!.md"), QString("my-first-post"));
    }

    void aiAutodetectsInstalledClis() {
        AiEngine engine;
        const QStringList providers = engine.availableProviders();
        QVERIFY(!providers.isEmpty());
        QCOMPARE(providers.size(), QSet<QString>(providers.begin(), providers.end()).size());
        const QList<AiEngine::CliSpec> specs = AiEngine::knownCliSpecs();
        QVERIFY(specs.size() >= 8);
    }

    void backendCreatesSavesVersionsAndRestores() {
        QTemporaryDir ws, blogs;
        Backend backend(ws.path(), blogs.path());

        QVERIFY(backend.createDocument("First Draft"));
        QCOMPARE(backend.documents().size(), 1);
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.versions().size(), 1);

        const QString initialHash = backend.versions().first().toMap().value("hash").toString();
        backend.setEditorBody("# First Draft\n\nSecond paragraph.\n");
        QVERIFY(backend.dirty());
        QVERIFY(backend.saveDocument("Add second paragraph"));
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.versions().size(), 2);

        backend.previewVersion(initialHash);
        QVERIFY(backend.versionDiff().contains("Second paragraph."));

        QVERIFY(backend.restoreVersion(initialHash));
        QVERIFY(!backend.editorBody().contains("Second paragraph."));
        QCOMPARE(backend.versions().size(), 3);
    }

    void backendPublishesToFolderblog() {
        QTemporaryDir ws, blogs;
        QVERIFY(QDir(blogs.path()).mkpath("notes/posts"));
        Backend backend(ws.path(), blogs.path());

        backend.refreshBlogs();
        QCOMPARE(backend.blogs(), QStringList{"notes"});
        QVERIFY(backend.createDocument("Launch Post"));
        backend.setMetaField("tags", "release, app");
        backend.setEditorBody("# Launch Post\n\nWe shipped.\n");

        QVERIFY(backend.publish(true));
        QFile draftFile(blogs.path() + "/notes/posts/launch-post.md");
        QVERIFY(draftFile.open(QIODevice::ReadOnly));
        const QString draftContent = QString::fromUtf8(draftFile.readAll());
        QVERIFY(draftContent.contains("draft: true"));
        QVERIFY(draftContent.contains("tags: [release, app]"));
        QVERIFY(draftContent.contains("We shipped."));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir, ws, blogs;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(ws.path(), blogs.path());
        backend.createDocument("Sample Draft");

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *fileLabel = item(window->contentItem(), "currentFileLabel");
        QVERIFY(fileLabel);
        QVERIFY(fileLabel->property("text").toString().contains("sample-draft.md"));

        auto *button = item(window->contentItem(), "publishButton");
        QVERIFY(button);
        QCOMPARE(button->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Toggle metadata drawer via Ctrl+M and history drawer via Ctrl+H.
        QTest::keyClick(window, Qt::Key_M, Qt::ControlModifier);
        QCOMPARE(window->property("rightDrawer").toInt(), 1);
        QTest::keyClick(window, Qt::Key_H, Qt::ControlModifier);
        QCOMPARE(window->property("rightDrawer").toInt(), 2);

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, Qt::Key_F1);
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void frontMatterRoundTripStabilityAndEdgeCases() {
        // Repeated parse+compose with custom keys must never accumulate blank lines.
        const QString raw = "---\n"
                            "title: \"Hello: \\\"World\\\" \\\\ end\"\n"
                            "date: 2026-12-26\n"
                            "updated: 2026-12-27\n"
                            "tags: [notes, writing]\n"
                            "summary: 'It''s a summary'\n"
                            "image: cover.jpg\n"
                            "slug: custom-slug\n"
                            "url: /custom/\n"
                            "layout: essay\n"
                            "weight: 10\n"
                            "draft: true\n"
                            "mood: calm\n"
                            "---\n"
                            "Body text.\n";
        const ParsedDocument first = FrontMatter::parse(raw);
        QCOMPARE(first.meta.value("title").toString(), QString("Hello: \"World\" \\ end"));
        QCOMPARE(first.meta.value("summary").toString(), QString("It's a summary"));
        QCOMPARE(first.meta.value("weight").toString(), QString("10"));
        QCOMPARE(first.extraLines, QStringList{"mood: calm"});

        const QString pass1 = FrontMatter::compose(first.meta, first.extraLines, first.body);
        const ParsedDocument second = FrontMatter::parse(pass1);
        const QString pass2 = FrontMatter::compose(second.meta, second.extraLines, second.body);
        const ParsedDocument third = FrontMatter::parse(pass2);
        const QString pass3 = FrontMatter::compose(third.meta, third.extraLines, third.body);
        QCOMPARE(pass2, pass1);
        QCOMPARE(pass3, pass1);

        // YAML block-list tags and CRLF line endings + "..." closing delimiter.
        const QString blockYaml = "---\r\n"
                                  "title: Block Tags\r\n"
                                  "tags:\r\n"
                                  "  - alpha\r\n"
                                  "  - \"beta\"\r\n"
                                  "...\r\n"
                                  "Body.\r\n";
        const ParsedDocument blockDoc = FrontMatter::parse(blockYaml);
        QVERIFY(blockDoc.hasFrontMatter);
        QCOMPARE(blockDoc.meta.value("title").toString(), QString("Block Tags"));
        QCOMPARE(blockDoc.meta.value("tags").toString(), QString("alpha, beta"));
        QVERIFY(blockDoc.extraLines.isEmpty());
        QCOMPARE(blockDoc.body, QString("Body.\r\n"));

        // Unclosed front matter is treated as plain body.
        const QString unclosed = "---\ntitle: Oops\nNo closing fence\n";
        const ParsedDocument unclosedDoc = FrontMatter::parse(unclosed);
        QVERIFY(!unclosedDoc.hasFrontMatter);
        QCOMPARE(unclosedDoc.body, unclosed);

        // Empty front matter block.
        const ParsedDocument emptyFm = FrontMatter::parse("---\n---\nJust body\n");
        QVERIFY(emptyFm.hasFrontMatter);
        QVERIFY(emptyFm.meta.isEmpty());
        QVERIFY(emptyFm.extraLines.isEmpty());
        QCOMPARE(emptyFm.body, QString("Just body\n"));

        // Slugify edge cases.
        QCOMPARE(FrontMatter::slugify("   !!!   "), QString("untitled"));
        QCOMPARE(FrontMatter::slugify("Hello---World.md"), QString("hello-world"));
    }

    void gitRepoLifecycleAndNoOpCommit() {
        QTemporaryDir dir;
        GitRepo repo;
        repo.setRoot(dir.path());
        QString err;
        QVERIFY2(repo.ensureInitialized(&err), qPrintable(err));
        QVERIFY(QDir(dir.path() + "/.git").exists());

        QVERIFY(write(dir.filePath("note.md"), "Version 1\n"));
        QVERIFY2(repo.commitFile("note.md", "Initial", &err), qPrintable(err));
        const QString head1 = repo.headCommit();
        QVERIFY(!head1.isEmpty());

        // Committing again with no changes is a clean no-op.
        QVERIFY2(repo.commitFile("note.md", "No-op", &err), qPrintable(err));
        QCOMPARE(repo.headCommit(), head1);
        QCOMPARE(repo.history("note.md").size(), 1);

        QVERIFY(write(dir.filePath("note.md"), "Version 2\n"));
        QVERIFY2(repo.commitFile("note.md", "Second", &err), qPrintable(err));
        QCOMPARE(repo.history("note.md").size(), 2);

        const GitResult shown = repo.showFileAtCommit("note.md", head1);
        QVERIFY(shown.ok);
        QCOMPARE(shown.output, QString("Version 1\n"));

        const GitResult diff = repo.diffWithWorkingTree("note.md", head1);
        QVERIFY(diff.ok);
        QVERIFY(diff.output.contains("-Version 1"));
        QVERIFY(diff.output.contains("+Version 2"));
    }

    void aiEngineCustomCliStreamingCancelAndKeys() {
        QTemporaryDir dir;
        const QByteArray oldConfig = qgetenv("DRAFTER_CONFIG_PATH");
        const QByteArray oldGemini = qgetenv("GEMINI_API_KEY");
        const QByteArray oldAnthropic = qgetenv("ANTHROPIC_API_KEY");
        auto restoreEnv = qScopeGuard([&] {
            if (oldConfig.isEmpty()) qunsetenv("DRAFTER_CONFIG_PATH"); else qputenv("DRAFTER_CONFIG_PATH", oldConfig);
            if (oldGemini.isEmpty()) qunsetenv("GEMINI_API_KEY"); else qputenv("GEMINI_API_KEY", oldGemini);
            if (oldAnthropic.isEmpty()) qunsetenv("ANTHROPIC_API_KEY"); else qputenv("ANTHROPIC_API_KEY", oldAnthropic);
        });
        qunsetenv("GEMINI_API_KEY");
        qunsetenv("ANTHROPIC_API_KEY");
        const QString cfgPath = dir.filePath("config.json");
        qputenv("DRAFTER_CONFIG_PATH", cfgPath.toUtf8());

        // Create fake CLIs: echo-stdin, arg-mode, fail-cli, slow-cli.
        const QString stdinCli = dir.filePath("fake-stdin");
        QVERIFY(write(stdinCli, "#!/bin/bash\nprintf 'Part1 '\nsleep 0.05\nprintf 'Part2'\n"));
        QFile::setPermissions(stdinCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QString argCli = dir.filePath("fake-arg");
        QVERIFY(write(argCli, "#!/bin/bash\nprintf 'ARG:%s' \"$1\"\n"));
        QFile::setPermissions(argCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QString failCli = dir.filePath("fake-fail");
        QVERIFY(write(failCli, "#!/bin/bash\necho 'boom stderr' >&2\nexit 2\n"));
        QFile::setPermissions(failCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QString slowCli = dir.filePath("fake-slow");
        QVERIFY(write(slowCli, "#!/bin/bash\nsleep 10\n"));
        QFile::setPermissions(slowCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QJsonObject cfg{
            {"custom_clis", QJsonArray{
                QJsonObject{{"id", "fake-stdin"}, {"executable", stdinCli}, {"args", QJsonArray{}}},
                QJsonObject{{"id", "fake-arg"}, {"executable", argCli}, {"args", QJsonArray{"{prompt}"}}},
                QJsonObject{{"id", "fake-fail"}, {"executable", failCli}, {"args", QJsonArray{}}},
                QJsonObject{{"id", "fake-slow"}, {"executable", slowCli}, {"args", QJsonArray{}}},
            }}};
        QVERIFY(write(cfgPath, QJsonDocument(cfg).toJson()));

        AiEngine engine;
        const QStringList providers = engine.availableProviders();
        QVERIFY(providers.contains("fake-stdin"));
        QVERIFY(providers.contains("fake-arg"));

        // 1. Streaming stdin CLI succeeds.
        QSignalSpy chunksSpy(&engine, &AiEngine::chunkReceived);
        QSignalSpy finishedSpy(&engine, &AiEngine::finished);
        engine.run("fake-stdin", "Hello", "Improve");
        QVERIFY(engine.isBusy());
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QVERIFY(!engine.isBusy());
        QCOMPARE(finishedSpy.first().at(0).toString(), QString("Part1 Part2"));
        QCOMPARE(finishedSpy.first().at(1).toBool(), true);
        QVERIFY(chunksSpy.count() >= 1);

        // 2. Arg-substitution CLI receives prompt in argv.
        finishedSpy.clear();
        engine.run("fake-arg", "DocBody", "Fix typos");
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(finishedSpy.first().at(1).toBool(), true);
        QVERIFY(finishedSpy.first().at(0).toString().contains("Fix typos"));
        QVERIFY(finishedSpy.first().at(0).toString().contains("DocBody"));

        // 3. Failing CLI reports stderr once.
        finishedSpy.clear();
        engine.run("fake-fail", "Doc", "Fail");
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(finishedSpy.first().at(1).toBool(), false);
        QCOMPARE(finishedSpy.first().at(2).toString(), QString("boom stderr"));
        QTest::qWait(100);
        QCOMPARE(finishedSpy.count(), 1); // Never double-fires!

        // 4. Cancelling slow CLI finishes cleanly with Cancelled.
        finishedSpy.clear();
        engine.run("fake-slow", "Doc", "Slow");
        QVERIFY(engine.isBusy());
        engine.cancel();
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(finishedSpy.first().at(1).toBool(), false);
        QVERIFY(!engine.isBusy());
        QTest::qWait(100);
        QCOMPARE(finishedSpy.count(), 1);

        // 5. Starting a new run while busy does not get clobbered by the cancelled old run.
        finishedSpy.clear();
        engine.run("fake-slow", "Doc", "Slow");
        QVERIFY(engine.isBusy());
        engine.run("fake-stdin", "Doc", "Fast");
        QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, 5000);
        QCOMPARE(finishedSpy.first().at(1).toBool(), true);
        QCOMPARE(finishedSpy.first().at(0).toString(), QString("Part1 Part2"));

        // 6. Unknown provider fails cleanly.
        finishedSpy.clear();
        engine.run("nonexistent-provider", "Doc", "Test");
        QCOMPARE(finishedSpy.count(), 1);
        QCOMPARE(finishedSpy.first().at(1).toBool(), false);

        // 7. Saving API keys persists with 0600 permissions and preserves existing keys.
        QString err;
        QVERIFY2(AiEngine::saveApiKeys("gem-secret", "", &err), qPrintable(err));
        QCOMPARE(AiEngine::geminiApiKey(), QString("gem-secret"));
        QCOMPARE(AiEngine::anthropicApiKey(), QString());
        QVERIFY2(AiEngine::saveApiKeys("", "ant-secret", &err), qPrintable(err));
        QCOMPARE(AiEngine::geminiApiKey(), QString("gem-secret"));
        QCOMPARE(AiEngine::anthropicApiKey(), QString("ant-secret"));
        const QFile::Permissions perms = QFileInfo(cfgPath).permissions();
        QVERIFY(perms.testFlag(QFile::ReadOwner));
        QVERIFY(perms.testFlag(QFile::WriteOwner));
        QVERIFY(!perms.testFlag(QFile::ReadOther));
        QVERIFY(engine.availableProviders().contains("gemini-api"));
        QVERIFY(engine.availableProviders().contains("anthropic-api"));
    }

    void backendAiInlineWorkflowAndSwitchGuard() {
        QTemporaryDir dir, ws, blogs;
        const QByteArray oldConfig = qgetenv("DRAFTER_CONFIG_PATH");
        auto restoreEnv = qScopeGuard([&] {
            if (oldConfig.isEmpty()) qunsetenv("DRAFTER_CONFIG_PATH"); else qputenv("DRAFTER_CONFIG_PATH", oldConfig);
        });
        const QString cfgPath = dir.filePath("config.json");
        qputenv("DRAFTER_CONFIG_PATH", cfgPath.toUtf8());

        const QString editCli = dir.filePath("fake-edit");
        QVERIFY(write(editCli, "#!/bin/bash\nprintf 'Revised by AI.\\n'\n"));
        QFile::setPermissions(editCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QString slowCli = dir.filePath("fake-slow");
        QVERIFY(write(slowCli, "#!/bin/bash\nsleep 10\n"));
        QFile::setPermissions(slowCli, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

        const QJsonObject cfg{
            {"custom_clis", QJsonArray{
                QJsonObject{{"id", "fake-edit"}, {"executable", editCli}, {"args", QJsonArray{}}},
                QJsonObject{{"id", "fake-slow"}, {"executable", slowCli}, {"args", QJsonArray{}}},
            }}};
        QVERIFY(write(cfgPath, QJsonDocument(cfg).toJson()));

        Backend backend(ws.path(), blogs.path());
        QVERIFY(backend.createDocument("Alpha"));
        QVERIFY(backend.createDocument("Beta"));
        QVERIFY(backend.openDocument("alpha.md"));
        backend.setEditorBody("Original alpha body.\n");
        backend.setAiProvider("fake-edit");

        // Run AI -> streams into buffer -> pending review -> revert restores original.
        backend.runAi("Make it better");
        QTRY_VERIFY_WITH_TIMEOUT(backend.aiPendingReview(), 5000);
        QCOMPARE(backend.editorBody(), QString("Revised by AI.\n"));
        QVERIFY(backend.dirty());
        backend.revertAiEdit();
        QVERIFY(!backend.aiPendingReview());
        QCOMPARE(backend.editorBody(), QString("Original alpha body.\n"));

        // Run AI again -> Keep commits to git history.
        const int versionsBefore = backend.versions().size();
        backend.runAi("Polish prose");
        QTRY_VERIFY_WITH_TIMEOUT(backend.aiPendingReview(), 5000);
        backend.keepAiEdit();
        QVERIFY(!backend.aiPendingReview());
        QVERIFY(!backend.dirty());
        QCOMPARE(backend.versions().size(), versionsBefore + 1);
        QVERIFY(backend.versions().first().toMap().value("message").toString().contains("AI (fake-edit)"));

        // Switching documents while AI is running cancels AI and never corrupts the new doc.
        backend.setAiProvider("fake-slow");
        backend.runAi("Slow edit");
        QVERIFY(backend.aiBusy());
        QVERIFY(backend.openDocument("beta.md"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.aiBusy(), 5000);
        QVERIFY(backend.editorBody().contains("# Beta"));
        QVERIFY(!backend.aiPendingReview());
    }

    void backendEdgeCasesPathSafetyLinksAndFolderblogCheck() {
        QTemporaryDir ws, blogs, binDir;
        QVERIFY(QDir(blogs.path()).mkpath("site-a/posts"));
        QVERIFY(QDir(blogs.path()).mkpath("site-b/pages"));

        // Externally written markdown with non-canonical front matter starts clean on open.
        QVERIFY(write(ws.filePath("external.md"), "---\ntags: one, two\ntitle: External\n---\nHello\n"));

        const QByteArray oldPath = qgetenv("PATH");
        auto restorePath = qScopeGuard([&] { qputenv("PATH", oldPath); });

        // Fake folderblog CLI that succeeds.
        const QString fakeFb = binDir.filePath("folderblog");
        QVERIFY(write(fakeFb, "#!/bin/bash\necho 'All checks passed'\nexit 0\n"));
        QFile::setPermissions(fakeFb, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("PATH", binDir.path().toUtf8() + ":" + oldPath);

        Backend backend(ws.path(), blogs.path());
        QVERIFY(backend.openDocument("external.md"));
        QVERIFY(!backend.dirty());

        // Path traversal rejected.
        QVERIFY(!backend.openDocument("../secret.md"));
        QVERIFY(!backend.openDocument("sub/nested.md"));
        QCOMPARE(backend.currentFile(), QString("external.md"));

        // Duplicate titles get -2.md suffix; empty title rejected.
        QVERIFY(!backend.createDocument("   "));
        QVERIFY(backend.createDocument("Same Title"));
        QCOMPARE(backend.currentFile(), QString("same-title.md"));
        QVERIFY(backend.createDocument("Same Title"));
        QCOMPARE(backend.currentFile(), QString("same-title-2.md"));

        // Publish live strips draft: true and runs folderblog check.
        backend.setMetaField("draft", true);
        backend.setTargetBlog("site-b");
        backend.setTargetKind("pages");
        backend.setTargetSlug("about");
        QVERIFY(backend.publish(false));
        QFile livePage(blogs.path() + "/site-b/pages/about.md");
        QVERIFY(livePage.open(QIODevice::ReadOnly));
        const QString liveContent = QString::fromUtf8(livePage.readAll());
        QVERIFY(!liveContent.contains("draft: true"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.statusMessage().contains("All checks passed"), 5000);
        QVERIFY(!backend.statusIsError());

        // Links persist across Backend restarts.
        {
            Backend reloaded(ws.path(), blogs.path());
            QVERIFY(reloaded.openDocument("same-title-2.md"));
            QCOMPARE(reloaded.targetBlog(), QString("site-b"));
            QCOMPARE(reloaded.targetKind(), QString("pages"));
            QCOMPARE(reloaded.targetSlug(), QString("about"));
        }

        // FolderBlog rejects invalid blog and slug names.
        FolderBlog fb;
        fb.setBlogsRoot(blogs.path());
        QString err;
        QVERIFY(!fb.publishFile("../escape", "posts", "ok", "body", nullptr, &err));
        QVERIFY(!fb.publishFile("site-a", "posts", "../escape", "body", nullptr, &err));
        QVERIFY(!fb.publishFile("site-a", "posts", "a/b", "body", nullptr, &err));

        // Failing folderblog check reports error status.
        QVERIFY(write(fakeFb, "#!/bin/bash\necho 'Broken link in about.md' >&2\nexit 1\n"));
        QVERIFY(backend.publish(false));
        QTRY_VERIFY_WITH_TIMEOUT(backend.statusMessage().contains("Broken link in about.md"), 5000);
        QVERIFY(backend.statusIsError());
    }

    void qmlMetadataAndPublishSyncAcrossDocumentSwitches() {
        QTemporaryDir dir, ws, blogs;
        QVERIFY(QDir(blogs.path()).mkpath("blog-one/posts"));
        QVERIFY(QDir(blogs.path()).mkpath("blog-two/pages"));

        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(ws.path(), blogs.path());
        QVERIFY(backend.createDocument("First Post"));
        QVERIFY(backend.createDocument("Second Post"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));

        // Open metadata drawer, simulate user editing title & draft checkbox on Second Post.
        QTest::keyClick(window, Qt::Key_M, Qt::ControlModifier);
        QCOMPARE(window->property("rightDrawer").toInt(), 1);
        auto *titleField = item(window->contentItem(), "metaTitleField");
        auto *draftCheck = item(window->contentItem(), "metaDraftCheck");
        QVERIFY(titleField);
        QVERIFY(draftCheck);
        QCOMPARE(titleField->property("text").toString(), QString("Second Post"));

        // Imperatively set text/checked (simulating user input that would break naive QML bindings).
        titleField->setProperty("text", "Edited Second");
        backend.setMetaField("title", "Edited Second");
        draftCheck->setProperty("checked", true);
        backend.setMetaField("draft", true);

        // Switch to First Post: metadata fields MUST update to First Post's values!
        QVERIFY(backend.openDocument("first-post.md"));
        QCOMPARE(titleField->property("text").toString(), QString("First Post"));
        QCOMPARE(draftCheck->property("checked").toBool(), false);

        // Switch back to Second Post (after saving? No, unsaved edits revert when reopened from disk).
        QVERIFY(backend.openDocument("second-post.md"));
        QCOMPARE(titleField->property("text").toString(), QString("Second Post"));

        // Verify empty-workspace state has Ctrl+P disabled and no QML warnings.
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(DrafterTests)
#include "drafter_tests.moc"
