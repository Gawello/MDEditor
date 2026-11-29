#include "app/MainWindow.h"
#include "app/Translation.h"
#include "editor/MathRenderer.h"
#include "plugins/PluginManager.h"
#include "spell/SpellChecker.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("MDEditor"));
    QApplication::setOrganizationName(QStringLiteral("MDEditor"));
    QApplication::setApplicationVersion(QStringLiteral(MDEDITOR_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("mdeditor")); // matches mdeditor.desktop (Wayland icons)
    QIcon icon;
    for (const int size : {16, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/icons/mdeditor-%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(icon);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Markdown editor with live preview"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"), QStringLiteral("Files or mdeditor:// links to open."),
                                 QStringLiteral("[files...]"));
    parser.process(app);

    Translation::install(app); // before any window: texts are translated when widgets are made
    ThemeManager::instance().initialize();
    SpellChecker::instance().reload(); // in the background; text gets marked once it's loaded
    MainWindow window;
    window.show();
    window.restoreSession(parser.positionalArguments());
    window.checkForUpdatesOnStart();

    const int result = app.exec();
    PluginManager::instance().shutdown();
    MathRenderer::shutdown();
    return result;
}
