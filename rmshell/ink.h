// Notes: a handwriting canvas with a direct low-latency pen path, plus the note store.
#pragma once
#include "pen.h"
#include <QQuickPaintedItem>
#include <QImage>
#include <QSocketNotifier>
#include <QElapsedTimer>
#include <QTimer>
#include <QVariantList>

class InkCanvas : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY toolChanged)          // pen | eraser
    Q_PROPERTY(int size READ size WRITE setSize NOTIFY toolChanged)               // 0 fine, 1 medium, 2 bold
    Q_PROPERTY(QString noteId READ noteId NOTIFY pageChanged)
    Q_PROPERTY(int page READ page NOTIFY pageChanged)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY pageChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(int calibrationStep READ calibrationStep NOTIFY calibrationChanged) // -1 = calibrated
public:
    explicit InkCanvas(QQuickItem *parent = nullptr);
    ~InkCanvas() override;
    void paint(QPainter *p) override;

    QString tool() const { return m_tool; }
    void setTool(const QString &t) { if (t != m_tool) { m_tool = t; emit toolChanged(); } }
    int size() const { return m_size; }
    void setSize(int s) { if (s != m_size) { m_size = s; emit toolChanged(); } }
    QString noteId() const { return m_id; }
    int page() const { return m_page; }
    int pageCount() const { return m_pageCount; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int calibrationStep() const { return m_calStep; }

    Q_INVOKABLE void open(const QString &id);
    Q_INVOKABLE void close();                       // save + stop listening to the pen
    Q_INVOKABLE void gotoPage(int n);
    Q_INVOKABLE void addPage();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void clearPage();
    Q_INVOKABLE void startCalibration();
    Q_INVOKABLE QPointF calibrationTarget(int step) const;   // in item coordinates

signals:
    void toolChanged();
    void pageChanged();
    void historyChanged();
    void calibrationChanged();

private:
    void penEvents();
    void sample();                                  // one SYN_REPORT worth of pen state
    void stroke(QPointF from, QPointF to, double pressure);
    void flush();
    void compose(QRect itemRect);                   // template + ink → engine target (eraser)
    void loadPage();
    void savePage();
    void saveMeta();
    void drawTemplate(QPainter &p, QRect r) const;
    QImage *engineTarget() const;

    QString m_tool = "pen", m_id, m_template;
    int m_size = 1, m_page = 0, m_pageCount = 1;
    QImage m_ink;                                   // strokes only, transparent elsewhere
    QList<QImage> m_undo, m_redo;
    bool m_dirty = false;

    // pen device
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    int m_rx = 0, m_ry = 0, m_pressure = 0;
    bool m_touch = false, m_rubber = false, m_down = false;
    QPointF m_last;
    QRect m_pending;                                // scene rect waiting for swapBuffers
    QElapsedTimer m_sinceFlush;
    QTimer m_flushTimer;

    // calibration: screen = a * raw[axis] + b, per screen axis
    PenMapping m_mapping, m_defaultMapping;
    int m_calStep = -1;
    QPoint m_calRaw[2];
};

// The note store: /home/root/rmshell/notes/<id>/{meta.json,p<n>.png,thumb.png}
class Notes : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QVariantList list() const;
    Q_INVOKABLE QString create(const QString &templ);
    Q_INVOKABLE void remove(const QString &id);
};
