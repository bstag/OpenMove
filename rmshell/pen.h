// Pen as a pointer: the e-ink platform plugin only reads the touchscreen, so the
// marker would do nothing outside Notes. PenPointer reads the marker directly and
// turns pen-down / move / pen-up into mouse events for the whole UI, except over
// an open handwriting canvas (g_inkItem), where the canvas owns the pen.
#pragma once
#include <QObject>
#include <QRectF>
#include <QPointF>
#include <QSize>
class QWindow;
class QSocketNotifier;

class QQuickItem;
extern QQuickItem *g_inkItem;            // the open handwriting canvas, if any

int openMarker();

// Maps evdev marker coordinates to window coordinates. Notes and the pen
// pointer use the same calibration so they agree at the canvas boundary.
struct PenMapping {
    int axisX = 0, axisY = 1;
    double ax = 954.0 / 6760, bx = 0, ay = 1696.0 / 11960, by = 0;
    void setDeviceDefaults(int fd, QSize windowSize);
    QPointF toScene(int rx, int ry) const;
    bool load();
    bool save() const;
    static QString path();
};

class PenPointer : public QObject {
public:
    PenPointer(QWindow *w, QObject *parent = nullptr);
    ~PenPointer() override;
private:
    void read();
    void report();
    QPointF toScene() const;
    void loadCalibration();
    void send(int type, QPointF p);
    QWindow *m_win;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    int m_rx = 0, m_ry = 0;
    bool m_touch = false, m_down = false, m_ink = false;
    qint64 m_calMtime = 0;
    PenMapping m_mapping;
};
