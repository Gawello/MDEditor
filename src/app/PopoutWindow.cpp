#include "app/PopoutWindow.h"

#include <QCloseEvent>
#include <QTabWidget>
#include <QVBoxLayout>

PopoutWindow::PopoutWindow(QTabWidget *pane, QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_pane(pane)
{
    setAttribute(Qt::WA_QuitOnClose, false); // the main window decides when the application ends
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(pane);
    resize(800, 650);
}

void PopoutWindow::closeEvent(QCloseEvent *event)
{
    // The tabs may have unsaved changes: the main window asks, and removes this window once they're gone.
    event->ignore();
    emit closeRequested();
}
