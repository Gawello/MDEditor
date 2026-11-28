#pragma once

#include <QWidget>

class QTabWidget;

// Obsidian's pop-out window: one pane of tabs in a window of its own. The pane stays one of the main window's
// panes (MainWindow::m_panes), so tabs, twins and closing work as everywhere; closing the window asks the main
// window to close its tabs.
class PopoutWindow : public QWidget {
    Q_OBJECT

public:
    PopoutWindow(QTabWidget *pane, QWidget *parent);
    QTabWidget *pane() const { return m_pane; }

signals:
    void closeRequested();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QTabWidget *m_pane;
};
