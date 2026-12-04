#include "TestHarness.h"
#include "app/AppSettings.h"
#include "app/AppUri.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "editor/MarkdownEditor.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QSettings>
#include <QTemporaryDir>
#include <QUrl>

#include "panels/SearchPanel.h"

TEST_CASE(app_uri_parsing)
{
    using Kind = AppUri::Action::Kind;
    const QString root = QStringLiteral("/notes");
    AppUri::Action a = AppUri::parse(QStringLiteral("mdeditor://open?path=%2Fhome%2Fme%2FMy%20note.md"), root);
    CHECK(a.kind == Kind::Open && a.path == QStringLiteral("/home/me/My note.md"));
    a = AppUri::parse(QStringLiteral("mdeditor://open?file=work%2FPlan%23Goals"), root);
    CHECK(a.kind == Kind::Open && a.path == QStringLiteral("/notes/work/Plan.md") && a.anchor == QStringLiteral("Goals"));
    CHECK(AppUri::parse(QStringLiteral("mdeditor://open?file=x"), QString()).kind == Kind::Invalid); // no folder open
    a = AppUri::parse(QStringLiteral("mdeditor://new?name=Idea&content=Hello%20there&append=true"), root);
    CHECK(a.kind == Kind::New && a.path == QStringLiteral("/notes/Idea.md") && a.content == QStringLiteral("Hello there") && a.append);
    a = AppUri::parse(QStringLiteral("mdeditor://search?query=tag%3A%23x"), root);
    CHECK(a.kind == Kind::Search && a.query == QStringLiteral("tag:#x"));
    CHECK(AppUri::parse(QStringLiteral("mdeditor://delete?path=/x.md"), root).kind == Kind::Invalid);
    CHECK(AppUri::parse(QStringLiteral("https://open?path=/x.md"), root).kind == Kind::Invalid);
    // A link made by openLink comes back as the same path.
    const QString path = QStringLiteral("/home/me/Ünïcode & spaces #1.md");
    const QString link = AppUri::openLink(path);
    CHECK(link.startsWith(QStringLiteral("mdeditor://open?path=")) && !link.contains(u' '));
    CHECK(AppUri::parse(link, root).path == path);
}

TEST_CASE(app_uris_open_create_and_search)
{
    QTemporaryDir dir;
    {
        QFile file(dir.filePath(QStringLiteral("Plan.md")));
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("# Plan\n\nintro\n\n## Goals\n\ngoal\n");
    }
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.show();
    window.openFolder(dir.path());
    const auto tabFor = [&](const QString &name) -> EditorTab * {
        for (EditorTab *tab : window.findChildren<EditorTab *>()) {
            if (QFileInfo(tab->filePath()).fileName() == name)
                return tab;
        }
        return nullptr;
    };
    CHECK(window.openUri(QStringLiteral("mdeditor://open?file=Plan%23Goals")));
    CHECK(tabFor(QStringLiteral("Plan.md")) && tabFor(QStringLiteral("Plan.md"))->editor()->textCursor().blockNumber() == 4);
    CHECK(window.openUri(AppUri::openLink(dir.filePath(QStringLiteral("Plan.md")))));

    CHECK(window.openUri(QStringLiteral("mdeditor://new?name=Inbox&content=first")));
    QFile inbox(dir.filePath(QStringLiteral("Inbox.md")));
    CHECK(inbox.open(QIODevice::ReadOnly) && inbox.readAll() == "first");
    inbox.close();
    CHECK(window.openUri(QStringLiteral("mdeditor://new?name=Inbox&content=second&append=true")));
    CHECK(inbox.open(QIODevice::ReadOnly) && inbox.readAll() == "first\nsecond");
    inbox.close();
    CHECK(window.openUri(QStringLiteral("mdeditor://new?name=Inbox&content=other")));
    CHECK(QFile::exists(dir.filePath(QStringLiteral("Inbox 1.md")))); // the existing note stays

    CHECK(window.openUri(QStringLiteral("mdeditor://search?query=goal")));
    auto *search = window.findChild<SearchPanel *>();
    CHECK(search && search->findChild<QLineEdit *>()->text() == QStringLiteral("goal"));
    CHECK(!window.openUri(QStringLiteral("mdeditor://open?file=Missing")));
}

#include "editor/RemoteImages.h"

#include <QBuffer>
#include <QImage>
#include <QTcpServer>
#include <QTcpSocket>

TEST_CASE(downloading_a_notes_web_images)
{
    // A tiny web server: /pic.png is an image, anything else 404.
    QImage picture(8, 8, QImage::Format_RGB32);
    picture.fill(Qt::red);
    QByteArray png;
    QBuffer buffer(&png);
    CHECK(buffer.open(QIODevice::WriteOnly) && picture.save(&buffer, "PNG"));
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost));
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, png] {
            const QByteArray request = socket->readAll();
            const bool found = request.startsWith("GET /pic.png");
            socket->write(found ? "HTTP/1.0 200 OK\r\nContent-Type: image/png\r\nContent-Length: " + QByteArray::number(png.size()) + "\r\n\r\n" + png
                                : QByteArray("HTTP/1.0 404 Not Found\r\nContent-Length: 0\r\n\r\n"));
            socket->disconnectFromHost();
        });
    });
    const QString base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());

    QTemporaryDir dir;
    const QString notePath = dir.filePath(QStringLiteral("Note.md"));
    MarkdownEditor editor;
    editor.setDocumentPath(notePath);
    const QString text = QStringLiteral("# Pics\n\n![red](%1/pic.png)\n\nagain ![](%1/pic.png) and ![x](%1/missing.png)\n\n"
                                        "```\n![code](%1/pic.png)\n```\n").arg(base);
    editor.setMarkdown(text);
    QString message;
    QObject::connect(&editor, &MarkdownEditor::statusMessage, [&message](const QString &m) { message = m; });
    editor.downloadAttachments();
    QElapsedTimer wait;
    wait.start();
    while (!message.startsWith(QStringLiteral("Downloaded")) && wait.elapsed() < 10000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    CHECK(message == QStringLiteral("Downloaded 1 of 2 images"));
    const QString folder = AppSettings::instance().attachmentsFolder();
    CHECK(QFile::exists(dir.filePath(folder + QStringLiteral("/pic.png"))));
    QFile saved(dir.filePath(folder + QStringLiteral("/pic.png")));
    CHECK(saved.open(QIODevice::ReadOnly) && saved.readAll() == png); // the bytes as served
    const QString local = folder + QStringLiteral("/pic.png");
    CHECK(editor.markdown().contains(QStringLiteral("![red](%1)").arg(local)));
    CHECK(editor.markdown().contains(QStringLiteral("again ![](%1)").arg(local)));
    CHECK(editor.markdown().contains(QStringLiteral("![x](%1/missing.png)").arg(base))); // failed: left alone
    CHECK(editor.markdown().contains(QStringLiteral("![code](%1/pic.png)").arg(base)));  // code is text
    editor.document()->undo();
    CHECK(editor.markdown() == text);
}
