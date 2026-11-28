#include "TestHarness.h"
#include "app/AppSettings.h"
#include "app/EditorTab.h"
#include "app/MainWindow.h"
#include "editor/MarkdownEditor.h"
#include "notes/PropertyTypes.h"
#include "panels/FilePropertiesPanel.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDateTimeEdit>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMenuBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextLayout>
#include <QToolButton>

namespace {

bool waitFor(const std::function<bool()> &done)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

void settle()
{
    for (int i = 0; i < 5; ++i)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

template <typename T>
T *field(QWidget &panel, const QString &name)
{
    settle();
    return panel.findChild<T *>(name);
}

QAction *menuAction(MainWindow &window, const QString &text)
{
    for (QAction *action : window.menuBar()->findChildren<QAction *>()) {
        if (action->text() == text)
            return action;
    }
    return nullptr;
}

const QString note = QStringLiteral("---\n"
                                    "title: My note\n"
                                    "tags:\n"
                                    "  - one\n"
                                    "  - two\n"
                                    "count: 3\n"
                                    "done: false\n"
                                    "due: 2024-05-01\n"
                                    "nested:\n"
                                    "  a: 1\n"
                                    "---\n"
                                    "Body text\n");

} // namespace

TEST_CASE(file_properties_panel_edits_each_type)
{
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
    MarkdownEditor editor;
    editor.setMarkdown(note);
    FilePropertiesPanel panel(nullptr);
    panel.resize(320, 500);
    panel.show();
    panel.setEditor(&editor);

    // Text
    auto *title = field<QLineEdit>(panel, QStringLiteral("value:title"));
    CHECK(title && title->text() == "My note");
    if (title) {
        title->setText(QStringLiteral("New: one"));
        emit title->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ntitle: \"New: one\"\ntags:\n")));
    CHECK(editor.markdown().endsWith(QStringLiteral("---\nBody text\n")));

    // Number
    auto *count = field<QLineEdit>(panel, QStringLiteral("value:count"));
    CHECK(count && count->validator());
    if (count) {
        count->setText(QStringLiteral("4.5"));
        emit count->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ncount: 4.5\n")));

    // Checkbox
    auto *done = field<QCheckBox>(panel, QStringLiteral("value:done"));
    CHECK(done && !done->isChecked());
    if (done)
        done->setChecked(true);
    CHECK(editor.markdown().contains(QStringLiteral("\ndone: true\n")));

    // Date
    auto *due = field<QDateTimeEdit>(panel, QStringLiteral("value:due"));
    CHECK(due && due->date() == QDate(2024, 5, 1));
    if (due) {
        due->setDate(QDate(2025, 1, 2));
        emit due->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ndue: 2025-01-02\n")));

    // Tags as pills
    auto *tags = field<PillEdit>(panel, QStringLiteral("value:tags"));
    CHECK(tags && tags->items() == QStringList({"one", "two"}));
    if (tags)
        tags->add(QStringLiteral("#three"));
    CHECK(editor.markdown().contains(QStringLiteral("tags:\n  - one\n  - two\n  - three\ncount:")));
    tags = field<PillEdit>(panel, QStringLiteral("value:tags"));
    if (tags)
        tags->remove(0);
    CHECK(editor.markdown().contains(QStringLiteral("tags:\n  - two\n  - three\ncount:")));
    // Editing a pill puts it back where it was.
    tags = field<PillEdit>(panel, QStringLiteral("value:tags"));
    if (tags) {
        tags->edit(0);
        CHECK(tags->input()->text() == "two");
        tags->add(QStringLiteral("deux"));
    }
    CHECK(editor.markdown().contains(QStringLiteral("tags:\n  - deux\n  - three\ncount:")));

    // Nested values are shown, not edited.
    CHECK(field<QLabel>(panel, QStringLiteral("value:nested")) != nullptr);

    // Rename; a taken name is refused.
    auto *key = field<QLineEdit>(panel, QStringLiteral("key:count"));
    if (key) {
        key->setText(QStringLiteral("title"));
        emit key->editingFinished();
        CHECK(key->text() == "count");
        key->setText(QStringLiteral("total"));
        emit key->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ntotal: 4.5\n")) && !editor.markdown().contains(QStringLiteral("count:")));

    // Each change is one undo step.
    editor.undo();
    CHECK(editor.markdown().contains(QStringLiteral("\ncount: 4.5\n")));
    editor.redo();
    editor.document()->setModified(false);
}

TEST_CASE(file_properties_types_convert_and_warn)
{
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
    MarkdownEditor editor;
    editor.setMarkdown(note);
    FilePropertiesPanel panel(nullptr);
    panel.resize(320, 500);
    panel.show();
    panel.setEditor(&editor);
    settle();

    // Text -> List writes a list; back to Text joins it.
    panel.changeType(QStringLiteral("title"), md::PropertyType::List);
    CHECK(editor.markdown().contains(QStringLiteral("title:\n  - My note\ntags:")));
    CHECK(PropertyTypes::assigned(QStringLiteral("Title")) == md::PropertyType::List); // any case
    CHECK(field<PillEdit>(panel, QStringLiteral("value:title")) != nullptr);
    panel.changeType(QStringLiteral("tags"), md::PropertyType::Text);
    CHECK(editor.markdown().contains(QStringLiteral("\ntags: one, two\n")));
    panel.changeType(QStringLiteral("title"), md::PropertyType::Text);
    CHECK(editor.markdown().contains(QStringLiteral("\ntitle: My note\n")));

    // Text that isn't a number stays as written, with a warning.
    panel.changeType(QStringLiteral("title"), md::PropertyType::Number);
    CHECK(editor.markdown().contains(QStringLiteral("\ntitle: My note\n")));
    auto *button = field<QToolButton>(panel, QStringLiteral("type:title"));
    CHECK(button && button->text() == QStringLiteral("⚠"));
    auto *value = field<QLineEdit>(panel, QStringLiteral("value:title"));
    CHECK(value && value->text() == "My note");
    if (value) {
        value->setText(QStringLiteral("12"));
        emit value->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ntitle: 12\n"))); // a number now: plain
    button = field<QToolButton>(panel, QStringLiteral("type:title"));
    CHECK(button && button->text() == PropertyTypes::glyph(md::PropertyType::Number));

    // Date -> Date & time.
    panel.changeType(QStringLiteral("due"), md::PropertyType::DateTime);
    CHECK(editor.markdown().contains(QStringLiteral("\ndue: 2024-05-01T00:00\n")));
    auto *when = field<QDateTimeEdit>(panel, QStringLiteral("value:due"));
    CHECK(when && when->time() == QTime(0, 0));

    // Text typed into a text property that reads as a number is quoted.
    panel.changeType(QStringLiteral("title"), md::PropertyType::Text);
    value = field<QLineEdit>(panel, QStringLiteral("value:title"));
    if (value) {
        value->setText(QStringLiteral("007"));
        emit value->editingFinished();
    }
    CHECK(editor.markdown().contains(QStringLiteral("\ntitle: \"007\"\n")));
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
    editor.document()->setModified(false);
}

TEST_CASE(file_properties_add_remove_sort_clear)
{
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
    MarkdownEditor editor;
    editor.setMarkdown(QStringLiteral("Just text\n"));
    FilePropertiesPanel panel(nullptr);
    panel.resize(320, 500);
    panel.show();
    panel.setEditor(&editor);

    // A new row: the name first, then the value.
    panel.addProperty();
    auto *name = field<QLineEdit>(panel, QStringLiteral("new"));
    CHECK(name != nullptr);
    if (name) {
        name->setText(QStringLiteral("status"));
        emit name->editingFinished();
    }
    CHECK(editor.markdown() == "---\nstatus:\n---\nJust text\n");
    CHECK(field<QLineEdit>(panel, QStringLiteral("new")) == nullptr);
    auto *status = field<QLineEdit>(panel, QStringLiteral("value:status"));
    if (status) {
        status->setText(QStringLiteral("draft"));
        emit status->editingFinished();
    }
    CHECK(editor.markdown() == "---\nstatus: draft\n---\nJust text\n");

    // aliases come as a list; tags too.
    panel.addProperty(QStringLiteral("aliases"));
    auto *aliases = field<PillEdit>(panel, QStringLiteral("value:aliases"));
    CHECK(aliases != nullptr);
    if (aliases)
        aliases->add(QStringLiteral("1984"));
    CHECK(editor.markdown() == "---\nstatus: draft\naliases:\n  - \"1984\"\n---\nJust text\n");

    panel.sortProperties(false);
    CHECK(editor.markdown() == "---\naliases:\n  - \"1984\"\nstatus: draft\n---\nJust text\n");
    panel.removeProperty(QStringLiteral("aliases"));
    CHECK(editor.markdown() == "---\nstatus: draft\n---\nJust text\n");
    panel.clearProperties();
    CHECK(editor.markdown() == "Just text\n");
    CHECK(field<QPushButton>(panel, QStringLiteral("add")) != nullptr);

    // Plain-text files have none; a broken front matter isn't touched.
    editor.setMarkdownMode(false);
    settle();
    CHECK(field<QPushButton>(panel, QStringLiteral("add")) == nullptr);
    editor.setMarkdownMode(true);
    editor.setMarkdown(QStringLiteral("---\nopen: 1\n"));
    settle();
    panel.addProperty(QStringLiteral("x"));
    CHECK(editor.markdown() == "---\nopen: 1\n");
    CHECK(field<QPushButton>(panel, QStringLiteral("add")) == nullptr);
    editor.document()->setModified(false);
}

TEST_CASE(file_properties_from_the_window)
{
    QSettings().remove(QStringLiteral("session"));
    QSettings().remove(QStringLiteral("window"));
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("note.md"));
    {
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        file.write("---\r\ntitle: A\r\n---\r\nBody\r\n");
    }
    MainWindow window;
    window.show();
    window.openFile(path);
    auto *panel = window.findChild<FilePropertiesPanel *>();
    QAction *add = menuAction(window, MainWindow::tr("Add File Property"));
    QAction *alias = menuAction(window, MainWindow::tr("Add Alias"));
    CHECK(panel && add && alias);
    if (!panel || !add || !alias)
        return;
    CHECK(add->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_Semicolon));
    add->trigger();
    CHECK(waitFor([&] { return panel->isVisible() && panel->findChild<QLineEdit *>(QStringLiteral("new")); }));
    alias->trigger();
    CHECK(waitFor([&] { return panel->findChild<PillEdit *>(QStringLiteral("value:aliases")) != nullptr; }));
    auto *tab = window.findChild<EditorTab *>();
    CHECK(tab && tab->editor()->markdown() == "---\ntitle: A\naliases:\n---\nBody\n");
    // Saved with the file's CRLF line endings.
    QString error;
    CHECK(tab && tab->save(path, error) == EditorTab::SaveResult::Saved);
    QFile file(path);
    CHECK(file.open(QIODevice::ReadOnly) && file.readAll() == "---\r\ntitle: A\r\naliases:\r\n---\r\nBody\r\n");
    AppSettings::instance().setValue(AppSettings::propertyTypesKey, QString());
}

TEST_CASE(file_properties_keep_the_active_front_matter_shown)
{
    // The cursor in the front matter shows it raw as a whole; a property added from the panel lengthens it, and
    // the closing line must stay shown (it was collapsed: the active range wasn't updated).
    MarkdownEditor editor;
    editor.resize(600, 400);
    editor.show();
    editor.setMarkdown(QStringLiteral("---\na: [x]\n---\n# H\n\nBody\n"));
    settle();
    const auto closeHeight = [&] {
        const QTextBlock close = editor.document()->findBlockByNumber(editor.document()->blockCount() - 1)
                                     .previous().previous().previous().previous();
        CHECK(close.text() == "---");
        return close.layout()->boundingRect().height();
    };
    CHECK(closeHeight() > 5); // the cursor is on the first line
    editor.applyText(QStringLiteral("---\na: [x]\nstatus: draft\n---\n# H\n\nBody\n"));
    settle();
    CHECK(closeHeight() > 5);
    editor.applyText(QStringLiteral("---\na: [x]\n---\n# H\n\nBody\n"));
    settle();
    CHECK(closeHeight() > 5);
    editor.document()->setModified(false);
}
