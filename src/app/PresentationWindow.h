#pragma once

#include "markdown/Slides.h"

#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QTextBrowser;
class QTextDocument;

// Obsidian's Slides: a note's slides (md::splitSlides) full screen, one at a time, centered. → ↓ Space PageDown
// go on, ← ↑ Backspace PageUp back, Home / End to the first and last, Esc ends.
class PresentationWindow : public QWidget {
    Q_OBJECT

public:
    // Draws a slide's Markdown for a text column `width` pixels wide, with the given font; the window owns
    // the document.
    using Renderer = std::function<QTextDocument *(const QString &markdown, const QFont &font, qreal width)>;

    PresentationWindow(std::vector<md::Slide> slides, int start, Renderer renderer, QWidget *parent = nullptr);

    int slideCount() const { return int(m_slides.size()); }
    int currentSlide() const { return m_current; }
    void showSlide(int index);
    void next() { showSlide(m_current + 1); }
    void previous() { showSlide(m_current - 1); }
    QTextBrowser *view() const { return m_view; } // tests

signals:
    void ended(int slide); // the slide shown last

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void render();

    std::vector<md::Slide> m_slides;
    int m_current = 0;
    bool m_renderQueued = false;
    Renderer m_renderer;
    QTextBrowser *m_view;
    QLabel *m_counter;
};
