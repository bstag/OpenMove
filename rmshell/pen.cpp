#include "pen.h"
#include "epfb.h"
#include <QWindow>
#include <QQuickItem>
#include <QSocketNotifier>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QDir>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <cmath>
#include <cstdio>

QQuickItem *g_inkItem = nullptr;

template <size_t N>
static bool hasBit(const unsigned long (&bits)[N], int bit) {
    constexpr int bitsPerWord = 8 * sizeof(unsigned long);
    return (bits[bit / bitsPerWord] >> (bit % bitsPerWord)) & 1;
}

int openMarker() {
    for (const QString &e : QDir("/dev/input").entryList({"event*"}, QDir::System)) {
        const int fd = ::open(QFile::encodeName("/dev/input/" + e).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {};
        unsigned long abs[ABS_MAX / (8 * sizeof(long)) + 1] = {};
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
        if (hasBit(keys, BTN_TOOL_PEN) && hasBit(abs, ABS_PRESSURE) &&
            hasBit(abs, ABS_X) && hasBit(abs, ABS_Y)) {
            fprintf(stderr, "[rmshell] marker on /dev/input/%s\n", qPrintable(e));
            return fd;
        }
        ::close(fd);
    }
    return -1;
}

QString PenMapping::path() {
    return isPaperPro() ? "/home/root/rmshell/pen-paper-pro.conf" : "/home/root/rmshell/pen.conf";
}

void PenMapping::setDeviceDefaults(int fd, QSize windowSize) {
    if (!isPaperPro() || windowSize.isEmpty()) return;
    input_absinfo x{}, y{};
    if (ioctl(fd, EVIOCGABS(ABS_X), &x) < 0 || x.maximum <= x.minimum) {
        x.minimum = 0;
        x.maximum = 11180;
    }
    if (ioctl(fd, EVIOCGABS(ABS_Y), &y) < 0 || y.maximum <= y.minimum) {
        y.minimum = 0;
        y.maximum = 15340;
    }
    ax = double(windowSize.width()) / (x.maximum - x.minimum);
    bx = -ax * x.minimum;
    ay = double(windowSize.height()) / (y.maximum - y.minimum);
    by = -ay * y.minimum;
}

QPointF PenMapping::toScene(int rx, int ry) const {
    const int raw[] = {rx, ry};
    return QPointF(ax * raw[axisX] + bx, ay * raw[axisY] + by);
}

bool PenMapping::load() {
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QStringList fields = QString::fromUtf8(f.readAll()).simplified().split(' ');
    if (fields.size() < 6) return false;
    bool valid[6];
    PenMapping loaded{fields[0].toInt(&valid[0]), fields[1].toInt(&valid[1]),
                      fields[2].toDouble(&valid[2]), fields[3].toDouble(&valid[3]),
                      fields[4].toDouble(&valid[4]), fields[5].toDouble(&valid[5])};
    for (bool ok : valid) if (!ok) return false;
    if (loaded.axisX < 0 || loaded.axisX > 1 || loaded.axisY != 1 - loaded.axisX ||
        !std::isfinite(loaded.ax) || !std::isfinite(loaded.ay) || loaded.ax == 0 || loaded.ay == 0 ||
        !std::isfinite(loaded.bx) || !std::isfinite(loaded.by)) return false;
    *this = loaded;
    return true;
}

bool PenMapping::save() const {
    QSaveFile f(path());
    const QByteArray data = QString("%1 %2 %3 %4 %5 %6\n").arg(axisX).arg(axisY).arg(ax, 0, 'g', 10)
                            .arg(bx, 0, 'g', 10).arg(ay, 0, 'g', 10).arg(by, 0, 'g', 10).toUtf8();
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

PenPointer::PenPointer(QWindow *w, QObject *parent) : QObject(parent), m_win(w), m_fd(openMarker()) {
    if (m_fd < 0) return;
    loadCalibration();
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this]() { read(); });
}

PenPointer::~PenPointer() {
    delete m_notifier;
    if (m_fd >= 0) ::close(m_fd);
}

void PenPointer::loadCalibration() {
    const qint64 mt = QFileInfo(PenMapping::path()).lastModified().toMSecsSinceEpoch();
    // Refresh defaults even before the first calibration.
    if (mt == 0) {
        m_mapping = {};
        m_mapping.setDeviceDefaults(m_fd, m_win->size());
    }
    if (mt == m_calMtime) return;
    m_calMtime = mt;
    m_mapping.load();
}

QPointF PenPointer::toScene() const {
    return m_mapping.toScene(m_rx, m_ry);
}

void PenPointer::send(int type, QPointF p) {
    const bool press = type == QEvent::MouseButtonPress, release = type == QEvent::MouseButtonRelease;
    QMouseEvent ev(QEvent::Type(type), p, p, m_win->mapToGlobal(p), Qt::LeftButton,
                   release ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier, QPointingDevice::primaryPointingDevice());
    QCoreApplication::sendEvent(m_win, &ev);
    Q_UNUSED(press);
}

void PenPointer::read() {
    input_event ev;
    while (::read(m_fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type == EV_ABS && ev.code == ABS_X) m_rx = ev.value;
        else if (ev.type == EV_ABS && ev.code == ABS_Y) m_ry = ev.value;
        else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) m_touch = ev.value;
        else if (ev.type == EV_SYN && ev.code == SYN_REPORT) report();
    }
}

void PenPointer::report() {
    if (m_touch && !m_down) {
        loadCalibration();
        const QPointF p = toScene();
        m_down = true;
        m_ink = g_inkItem && g_inkItem->isVisible() && g_inkItem->mapRectToScene(g_inkItem->boundingRect()).contains(p);         // the canvas draws this stroke itself
        if (!m_ink) send(QEvent::MouseButtonPress, p);
    } else if (m_touch && m_down) {
        if (!m_ink) send(QEvent::MouseMove, toScene());
    } else if (!m_touch && m_down) {
        m_down = false;
        if (!m_ink) send(QEvent::MouseButtonRelease, toScene());
    }
}
