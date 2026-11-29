#include "TestHarness.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "canvas/CanvasView.h"
#include "editor/MarkdownEditor.h"

#include <QAction>
#include <QImage>
#include <cmath>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QMimeData>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

namespace {

void writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    file.write(data);
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QAction *action(MainWindow &window, const QString &text)
{
    for (QAction *candidate : window.findChildren<QAction *>()) {
        if (QString(candidate->text()).remove(u'&') == text)
            return candidate;
    }
    return nullptr;
}

QList<EditorTab *> viewsOf(MainWindow &window, const QString &path)
{
    QList<EditorTab *> views;
    for (EditorTab *tab : window.findChildren<EditorTab *>()) {
        if (tab->filePath() == QFileInfo(path).absoluteFilePath())
            views << tab;
    }
    return views;
}

bool waitFor(const std::function<bool()> &done, int milliseconds = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < milliseconds) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return done();
}

const QByteArray sample =
    "{\n"
    "\t\"nodes\":[\n"
    "\t\t{\"id\":\"g1\",\"type\":\"group\",\"x\":-300,\"y\":-200,\"width\":700,\"height\":500,\"label\":\"Plan\"},\n"
    "\t\t{\"id\":\"t1\",\"type\":\"text\",\"text\":\"# First\\n\\nsome **text**\",\"x\":-250,\"y\":-100,\"width\":250,\"height\":120},\n"
    "\t\t{\"id\":\"f1\",\"type\":\"file\",\"file\":\"notes/Idea.md\",\"x\":100,\"y\":-100,\"width\":250,\"height\":200}\n"
    "\t],\n"
    "\t\"edges\":[\n"
    "\t\t{\"id\":\"e1\",\"fromNode\":\"t1\",\"fromSide\":\"right\",\"toNode\":\"f1\",\"toSide\":\"left\"}\n"
    "\t]\n"
    "}";

} // namespace

TEST_CASE(canvas_files_open_as_boards)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("board.canvas"));
    writeFile(path, sample);
    QDir(dir.path()).mkpath(QStringLiteral("notes"));
    writeFile(dir.filePath(QStringLiteral("notes/Idea.md")), "# Idea\n\nThe idea.\n");
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    MainWindow window;
    window.resize(1100, 750);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(path));
    QList<EditorTab *> views = viewsOf(window, path);
    CHECK(views.size() == 1);
    if (views.isEmpty())
        return;
    EditorTab *tab = views.front();
    CanvasView *canvas = tab->canvasView();
    CHECK(canvas && canvas->isVisible());
    if (!canvas)
        return;
    CHECK(!tab->editor()->isVisible());
    CHECK(canvas->model().nodes.size() == 3);
    CHECK(canvas->model().edges.size() == 1);
    CHECK(canvas->resolveFile(QStringLiteral("notes/Idea.md")) == QDir::cleanPath(dir.filePath(QStringLiteral("notes/Idea.md"))));
    CHECK(!tab->isModified());

    // An edit goes into the text: the tab is modified and saving writes Obsidian's format.
    const QString added = canvas->addText(QPointF(0, 300), QStringLiteral("New card"));
    CHECK(!added.isEmpty());
    CHECK(tab->isModified());
    CHECK(tab->editor()->markdown().contains(QStringLiteral("\"text\":\"New card\"")));
    action(window, QStringLiteral("Save"))->trigger();
    CHECK(!tab->isModified());
    const QByteArray saved = readFile(path);
    CHECK(saved.startsWith(sample.left(sample.indexOf("\n\t],")))); // the cards that were there, unchanged
    CHECK(saved.contains("\"text\":\"New card\""));

    // Undo and redo go through the text.
    action(window, QStringLiteral("Undo"))->trigger();
    CHECK(canvas->model().nodes.size() == 3);
    action(window, QStringLiteral("Redo"))->trigger();
    CHECK(canvas->model().nodes.size() == 4);

    // Arrows, colors, sizes, text, removal.
    const QString edge = canvas->connectNodes(added, QStringLiteral("t1"), QStringLiteral("top"), QStringLiteral("bottom"));
    CHECK(!edge.isEmpty());
    CHECK(canvas->connectNodes(added, added).isEmpty());
    canvas->setColor({added, edge}, QStringLiteral("4"));
    canvas->setNodeRect(added, QRectF(10.4, 320, 300, 90)); // onto the 20 px grid
    canvas->setText(added, QStringLiteral("Changed"));
    canvas->setEdgeLabel(edge, QStringLiteral("because"));
    const canvas::Node *node = canvas->node(added);
    CHECK(node && node->x == 20 && node->width == 300 && node->color == u"4" && node->text == u"Changed");
    CHECK(canvas->model().edges.back().label == u"because");
    CHECK(tab->editor()->markdown().contains(QStringLiteral("\"label\":\"because\"")));
    canvas->remove({QStringLiteral("t1")});
    CHECK(canvas->model().nodes.size() == 3);
    CHECK(canvas->model().edges.empty()); // both arrows touched it

    // Editing a card's text in place.
    canvas->editText(added);
    CHECK(canvas->isEditing());
    QPlainTextEdit *field = nullptr;
    for (QGraphicsItem *item : canvas->scene()->items()) {
        if (auto *proxy = dynamic_cast<QGraphicsProxyWidget *>(item))
            field = qobject_cast<QPlainTextEdit *>(proxy->widget());
    }
    CHECK(field != nullptr);
    if (field)
        field->setPlainText(QStringLiteral("Typed **here**"));
    canvas->finishEditing();
    CHECK(!canvas->isEditing());
    CHECK(canvas->node(added)->text == u"Typed **here**");

    // Dragging a card with the mouse moves it (and only it).
    canvas->zoomToFit();
    const double before = canvas->node(QStringLiteral("f1"))->x;
    const QPoint start = canvas->mapFromScene(QPointF(canvas->node(QStringLiteral("f1"))->x + 120, canvas->node(QStringLiteral("f1"))->y + 100));
    const QPoint end = start + QPoint(50, 0);
    QMouseEvent press(QEvent::MouseButtonPress, start, canvas->viewport()->mapToGlobal(start), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas->viewport(), &press);
    QMouseEvent move(QEvent::MouseMove, end, canvas->viewport()->mapToGlobal(end), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(canvas->viewport(), &move);
    QMouseEvent release(QEvent::MouseButtonRelease, end, canvas->viewport()->mapToGlobal(end), Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(canvas->viewport(), &release);
    CHECK(canvas->node(QStringLiteral("f1"))->x > before + 20);

    // Dropped files become file cards, relative to the open folder.
    QMimeData data;
    data.setUrls({QUrl::fromLocalFile(dir.filePath(QStringLiteral("notes/Idea.md")))});
    const QPoint at = canvas->viewport()->rect().center();
    QDragEnterEvent enter(at, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas->viewport(), &enter);
    QDropEvent drop(QPointF(at), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas->viewport(), &drop);
    CHECK(canvas->model().nodes.back().file == u"notes/Idea.md");

    // Enter on a selected file card opens the note.
    canvas->selectIds({QStringLiteral("f1")});
    canvas->setFocus();
    QKeyEvent enterKey(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(canvas, &enterKey);
    CHECK(!viewsOf(window, dir.filePath(QStringLiteral("notes/Idea.md"))).isEmpty());

    // Another view of the canvas follows the edits.
    window.findChild<QTabWidget *>()->setCurrentWidget(tab);
    action(window, QStringLiteral("Split Right"))->trigger();
    views = viewsOf(window, path);
    CHECK(views.size() == 2);
    if (views.size() == 2) {
        CanvasView *other = views[0] == tab ? views[1]->canvasView() : views[0]->canvasView();
        CHECK(other && other->model().nodes.size() == canvas->model().nodes.size());
        canvas->addText(QPointF(500, 500), QStringLiteral("Mirrored"));
        CHECK(other && other->model().nodes.size() == canvas->model().nodes.size());
        CHECK(other && other->model().nodes.back().text == u"Mirrored");
    }

    // Saved, then changed on disk: shown again.
    action(window, QStringLiteral("Save"))->trigger();
    writeFile(path, "{\"nodes\":[{\"id\":\"x\",\"type\":\"text\",\"text\":\"Elsewhere\",\"x\":0,\"y\":0,\"width\":100,\"height\":50}],\"edges\":[]}");
    tab->checkDisk();
    CHECK(waitFor([&] { return canvas->model().nodes.size() == 1; }));

    // Text that isn't a canvas: the text itself, to fix by hand.
    tab->editor()->applyText(QStringLiteral("{ broken"));
    CHECK(!canvas->isVisible());
    CHECK(tab->editor()->isVisible());
    tab->editor()->applyText(QStringLiteral("{}"));
    CHECK(canvas->isVisible());
    CHECK(canvas->model().nodes.empty());
    action(window, QStringLiteral("Save"))->trigger(); // nothing left to ask about
    CHECK(readFile(path).startsWith("{"));
    window.close();
}

TEST_CASE(new_canvases_and_groups)
{
    CanvasView view;
    view.resize(800, 600);
    view.show();
    QStringList emitted;
    QObject::connect(&view, &CanvasView::changed, [&emitted](const QString &json) { emitted << json; });
    CHECK(view.setSource(QString()));
    const QString a = view.addText(QPointF(0, 0), QStringLiteral("a"));
    const QString b = view.addText(QPointF(400, 0), QStringLiteral("b"));
    const QString group = view.addGroup(QRectF(-200, -100, 800, 300), QStringLiteral("Both"));
    CHECK(emitted.size() == 3);
    // Groups go under the cards: first in the file.
    CHECK(view.model().nodes.front().id == group.toStdU16String());
    CHECK(view.model().nodes.front().label == u"Both");
    view.selectIds({a, b});
    CHECK(view.selectedIds().size() == 2);
    view.remove(view.selectedIds());
    CHECK(view.model().nodes.size() == 1);
    // Whatever the text says is shown, including an empty canvas.
    CHECK(view.setSource(QStringLiteral("{}")));
    CHECK(view.model().nodes.empty());
    QString error;
    CHECK(!view.setSource(QStringLiteral("[]"), &error));
    CHECK(!error.isEmpty());
    view.zoomIn();
    CHECK(view.zoom() > 1);
    view.zoomToFit();
}

TEST_CASE(canvas_snaps_exports_and_converts_cards)
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("snap.canvas"));
    writeFile(path, "{\"nodes\":[{\"id\":\"a\",\"type\":\"text\",\"text\":\"# Card idea\\nbody\",\"x\":3,\"y\":7,\"width\":250,\"height\":60}],\"edges\":[]}");
    QSettings().remove(QStringLiteral("session"));
    MainWindow window;
    window.resize(900, 600);
    window.show();
    window.openFolder(dir.path());
    CHECK(window.openFile(path));
    CanvasView *canvas = nullptr;
    for (EditorTab *tab : window.findChildren<EditorTab *>())
        canvas = tab->canvasView() ? tab->canvasView() : canvas;
    CHECK(canvas != nullptr);
    if (!canvas)
        return;
    CHECK(CanvasView::snapToGrid());
    // A card left alone keeps its place; one that's moved or resized lands on the grid.
    canvas->setNodeRect(QStringLiteral("a"), QRectF(33, 47, 251, 73));
    const canvas::Node *card = canvas->node(QStringLiteral("a"));
    CHECK(card->x == 40 && card->y == 40 && card->width == 260 && card->height == 80);
    const QString added = canvas->addText(QPointF(101, 99), QStringLiteral("x"));
    CHECK(std::fmod(canvas->node(added)->x, 20) == 0 && std::fmod(canvas->node(added)->y, 20) == 0);

    // Export as Image: everything, at twice the size.
    const QImage image = canvas->exportImage();
    CHECK(!image.isNull());
    CHECK(image.width() > 2 * 260);

    // Convert to File: a note with the card's text, and the card shows it.
    emit canvas->convertToFileRequested(QStringLiteral("a"), QStringLiteral("Card idea"), QStringLiteral("# Card idea\nbody"));
    const QString note = dir.filePath(QStringLiteral("Card idea.md"));
    CHECK(QFile::exists(note));
    CHECK(readFile(note) == "# Card idea\nbody");
    CHECK(canvas->node(QStringLiteral("a"))->type == u"file");
    CHECK(canvas->node(QStringLiteral("a"))->file == u"Card idea.md");
    // The same name again: a free one.
    emit canvas->convertToFileRequested(added, QStringLiteral("Card idea"), QStringLiteral("x"));
    CHECK(QFile::exists(dir.filePath(QStringLiteral("Card idea 1.md"))));
    action(window, QStringLiteral("Save"))->trigger();
    CHECK(readFile(path).contains("\"type\":\"file\",\"x\":40"));
    window.close();
}

TEST_CASE(canvas_align_and_arrange_like_obsidian)
{
    CanvasView view;
    view.resize(800, 600);
    // a at (0,0) 100x50, b at (300,20) 50x100, c at (120,200) 80x40
    CHECK(view.setSource(QStringLiteral(
        "{\"nodes\":[{\"id\":\"a\",\"type\":\"text\",\"text\":\"a\",\"x\":0,\"y\":0,\"width\":100,\"height\":50},"
        "{\"id\":\"b\",\"type\":\"text\",\"text\":\"b\",\"x\":300,\"y\":20,\"width\":50,\"height\":100},"
        "{\"id\":\"c\",\"type\":\"text\",\"text\":\"c\",\"x\":120,\"y\":200,\"width\":80,\"height\":40}],\"edges\":[]}")));
    const QString original = QString::fromStdU16String(canvas::write(view.model()));
    const auto rect = [&](const char *id) {
        for (const canvas::Node &n : view.model().nodes) {
            if (n.id == QString::fromLatin1(id).toStdU16String())
                return QRectF(n.x, n.y, n.width, n.height);
        }
        return QRectF();
    };
    const QStringList all{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
    // The box around them: (0,0)-(350,240).
    view.arrange(all, CanvasView::Arrange::Right);
    CHECK(rect("a").x() == 250 && rect("b").x() == 300 && rect("c").x() == 270);
    view.setSource(original);
    view.arrange(all, CanvasView::Arrange::Middle);
    CHECK(rect("a").y() == 95 && rect("b").y() == 70 && rect("c").y() == 100);
    view.setSource(original);
    // Rows: a and b overlap vertically (b starts above a's bottom), c is a row of its own.
    view.arrange(all, CanvasView::Arrange::Row);
    CHECK(rect("a").topLeft() == QPointF(0, 0) && rect("b").topLeft() == QPointF(120, 0) && rect("c").topLeft() == QPointF(190, 0));
    view.setSource(original);
    view.arrange(all, CanvasView::Arrange::Grid);
    CHECK(rect("a").topLeft() == QPointF(0, 0) && rect("b").topLeft() == QPointF(120, 0));
    CHECK(rect("c").topLeft() == QPointF(0, 120)); // below the taller of the first row, 20 apart
    view.setSource(original);
    // Equal gaps: widths 100 + 80 + 50 in 350 → 60 between; the outer cards stay.
    view.arrange(all, CanvasView::Arrange::DistributeHorizontally);
    CHECK(rect("a").x() == 0 && rect("c").x() == 160 && rect("b").x() == 300);
    view.setSource(original);
    view.arrange(all, CanvasView::Arrange::JustifyVertically);
    CHECK(rect("a").y() == 0 && rect("a").height() == 240 && rect("c").height() == 240);
    view.setSource(original);
    // One group: what's inside it, in the group's box 20 px in.
    const QString group = view.addGroup(QRectF(-40, -40, 450, 330), QStringLiteral("G"));
    view.arrange({group}, CanvasView::Arrange::Left);
    CHECK(rect("a").x() == -20 && rect("b").x() == -20 && rect("c").x() == -20);
}
