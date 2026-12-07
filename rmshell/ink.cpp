#include "ink.h"
#include "epfb.h"
#include <QPainter>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QQuickWindow>
#include <unistd.h>
#include <cstdio>
#include <linux/input.h>

static const QString NOTES = "/home/root/rmshell/notes";
static const int UNDO_LEVELS = 12;
static const int FLUSH_MS = 6;              // coalesce pen samples into one engine update

static QString noteDir(const QString &id) { return NOTES + "/" + id; }
static QJsonObject readMeta(const QString &id) {
    QFile f(noteDir(id) + "/meta.json");
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
static void writeMeta(const QString &id, const QJsonObject &o) {
    QFile f(noteDir(id) + "/meta.json.tmp");
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson()) > 0) {
        f.close();
        ::rename(QFile::encodeName(f.fileName()).constData(), QFile::encodeName(noteDir(id) + "/meta.json").constData());
    }
}

InkCanvas::InkCanvas(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setOpaquePainting(true);
    setFillColor(Qt::white);
    m_flushTimer.setSingleShot(true);
    connect(&m_flushTimer, &QTimer::timeout, this, &InkCanvas::flush);
    m_sinceFlush.start();
}

InkCanvas::~InkCanvas() {
    close();                                         // also clears g_inkItem
}

QImage *InkCanvas::engineTarget() const { return epTarget(); }

// ── calibration ─────────────────────────────────────────────────────────────
void InkCanvas::startCalibration() { m_calStep = 0; emit calibrationChanged(); }

QPointF InkCanvas::calibrationTarget(int step) const {
    return step == 0 ? QPointF(90, 90) : QPointF(width() - 90, height() - 90);
}

// ── opening a note ──────────────────────────────────────────────────────────
void InkCanvas::open(const QString &id) {
    close();
    m_id = id;
    const QJsonObject meta = readMeta(id);
    m_template = meta.value("template").toString("blank");
    m_pageCount = qMax(1, meta.value("pages").toInt(1));
    m_page = qBound(0, meta.value("lastPage").toInt(0), m_pageCount - 1);
    loadPage();
    emit pageChanged();

    m_fd = openMarker();
    if (m_fd < 0) { fprintf(stderr, "[rmshell] notes: no pen device\n"); return; }
    m_defaultMapping.setDeviceDefaults(m_fd, window() ? window()->size() : QSize());
    m_mapping = m_defaultMapping;
    m_calStep = m_mapping.load() ? -1 : 0;
    m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Read, this);
    g_inkItem = this;
    connect(m_notifier, &QSocketNotifier::activated, this, &InkCanvas::penEvents);
    emit calibrationChanged();
}

void InkCanvas::close() {
    if (g_inkItem == this) g_inkItem = nullptr;
    if (!m_id.isEmpty()) { savePage(); saveMeta(); }
    delete m_notifier; m_notifier = nullptr;
    if (m_fd >= 0) { ::close(m_fd); m_fd = -1; }
    m_down = false;
    m_id.clear();
}

// ── pen input ───────────────────────────────────────────────────────────────
void InkCanvas::penEvents() {
    input_event ev;
    while (::read(m_fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type == EV_ABS) {
            if (ev.code == ABS_X) m_rx = ev.value;
            else if (ev.code == ABS_Y) m_ry = ev.value;
            else if (ev.code == ABS_PRESSURE) m_pressure = ev.value;
        } else if (ev.type == EV_KEY) {
            if (ev.code == BTN_TOUCH) m_touch = ev.value;
            else if (ev.code == BTN_TOOL_RUBBER) m_rubber = ev.value;
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            sample();
        }
    }
}

void InkCanvas::sample() {
    const bool down = m_touch;
    if (m_calStep >= 0) {                           // calibrating: record the raw tap positions
        if (down && !m_down) {
            m_calRaw[m_calStep] = QPoint(m_rx, m_ry);
            if (++m_calStep == 2) {
                const QPointF t0 = mapToScene(calibrationTarget(0)), t1 = mapToScene(calibrationTarget(1));
                const double dx = m_calRaw[1].x() - m_calRaw[0].x(), dy = m_calRaw[1].y() - m_calRaw[0].y();
                const double ax = dx ? (t1.x() - t0.x()) / dx : 0;
                const double ay = dy ? (t1.y() - t0.y()) / dy : 0;
                const double ex = m_defaultMapping.ax, ey = m_defaultMapping.ay;
                if (qAbs(ax) > ex / 2 && qAbs(ax) < ex * 2 && qAbs(ay) > ey / 2 && qAbs(ay) < ey * 2) {
                    m_mapping = {0, 1, ax, t0.x() - ax * m_calRaw[0].x(), ay, t0.y() - ay * m_calRaw[0].y()};
                    if (!m_mapping.save()) fprintf(stderr, "[rmshell] could not save marker calibration\n");
                    m_calStep = -1;
                } else {
                    m_calStep = 0;                  // implausible taps: start over
                }
            }
            emit calibrationChanged();
        }
        m_down = down;
        return;
    }

    const QPointF pt = mapFromScene(m_mapping.toScene(m_rx, m_ry));
    const double pressure = qBound(0.0, m_pressure / 4096.0, 1.0);
    if (down && !m_down) {
        if (!QRectF(0, 0, width(), height()).contains(pt)) return;    // started outside the page
        m_undo << m_ink;
        if (m_undo.size() > UNDO_LEVELS) m_undo.removeFirst();
        m_redo.clear();
        emit historyChanged();
        m_down = true;
        m_last = pt;
        stroke(pt, pt, pressure);
    } else if (down && m_down) {
        if ((pt - m_last).manhattanLength() < 0.6) return;
        stroke(m_last, pt, pressure);
        m_last = pt;
    } else if (!down && m_down) {
        m_down = false;
        flush();
        m_dirty = true;
        update();                                   // the scene graph catches up (same pixels)
        QTimer::singleShot(4000, this, [this]() { if (!m_down) savePage(); });
    }
}

void InkCanvas::stroke(QPointF from, QPointF to, double pressure) {
    QImage *target = engineTarget();
    const bool erase = m_rubber || m_tool == "eraser";
    const double base[3] = {2.2, 3.6, 6.5};
    const double w = erase ? 28 + 24 * pressure : qMax(1.2, base[qBound(0, m_size, 2)] * (0.45 + 0.85 * pressure));
    const QRectF br = QRectF(from, to).normalized().adjusted(-w, -w, w, w);
    const QRect ir = br.toAlignedRect() & QRect(0, 0, int(width()), int(height()));
    if (ir.isEmpty()) return;

    QPainter p(&m_ink);
    p.setRenderHint(QPainter::Antialiasing);
    if (erase) p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.setPen(QPen(Qt::black, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (from == to) p.drawPoint(from); else p.drawLine(from, to);
    p.end();

    if (!target) { update(ir); return; }           // no engine (desktop): plain repaint
    const QPoint origin = mapToScene(QPointF(0, 0)).toPoint();
    if (erase) {
        compose(ir);
    } else {
        QPainter tp(target);
        tp.setRenderHint(QPainter::Antialiasing);
        tp.translate(origin);
        tp.setClipRect(QRect(0, 0, int(width()), int(height())));
        tp.setPen(QPen(Qt::black, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (from == to) tp.drawPoint(from); else tp.drawLine(from, to);
    }
    m_pending |= ir.translated(origin);
    if (m_sinceFlush.elapsed() >= FLUSH_MS) flush();
    else if (!m_flushTimer.isActive()) m_flushTimer.start(FLUSH_MS);
}

void InkCanvas::compose(QRect r) {
    QImage *target = engineTarget();
    if (!target) return;
    QPainter tp(target);
    tp.translate(mapToScene(QPointF(0, 0)).toPoint());
    tp.setClipRect(r);
    tp.fillRect(r, Qt::white);
    drawTemplate(tp, r);
    tp.drawImage(r.topLeft(), m_ink, r);
}

void InkCanvas::flush() {
    m_flushTimer.stop();
    if (m_pending.isEmpty()) return;
    if (EPFramebuffer *fb = EPFramebuffer::instance()) fb->swapBuffers(m_pending, EPPen, {});
    m_pending = QRect();
    m_sinceFlush.restart();
}

// ── painting (scene graph path: page turns, undo, toolbar changes) ──────────
void InkCanvas::drawTemplate(QPainter &p, QRect r) const {
    p.save();
    p.setClipRect(r);
    p.setRenderHint(QPainter::Antialiasing, false);
    const int W = int(width()), H = int(height());
    if (m_template == "lined") {
        p.setPen(QPen(QColor(170, 170, 170), 2));
        for (int y = 150; y < H - 30; y += 64) if (y >= r.top() - 2 && y <= r.bottom() + 2) p.drawLine(48, y, W - 48, y);
    } else if (m_template == "grid") {
        p.setPen(QPen(QColor(200, 200, 200), 1));
        for (int x = 25; x < W; x += 52) if (x >= r.left() - 1 && x <= r.right() + 1) p.drawLine(x, r.top(), x, r.bottom());
        for (int y = 25; y < H; y += 52) if (y >= r.top() - 1 && y <= r.bottom() + 1) p.drawLine(r.left(), y, r.right(), y);
    } else if (m_template == "dots") {
        p.setPen(Qt::NoPen); p.setBrush(QColor(130, 130, 130));
        for (int y = 25; y < H; y += 52)
            for (int x = 25; x < W; x += 52)
                if (r.adjusted(-3, -3, 3, 3).contains(x, y)) p.drawRect(x - 2, y - 2, 4, 4);
    }
    p.restore();
}

void InkCanvas::paint(QPainter *p) {
    const QRect all(0, 0, int(width()), int(height()));
    p->fillRect(all, Qt::white);
    drawTemplate(*p, all);
    if (!m_ink.isNull()) p->drawImage(0, 0, m_ink);
}

// ── pages & storage ─────────────────────────────────────────────────────────
void InkCanvas::loadPage() {
    const QSize sz(qMax(1, int(width())), qMax(1, int(height())));
    m_ink = QImage(sz, QImage::Format_ARGB32_Premultiplied);
    m_ink.fill(Qt::transparent);
    QImage saved(noteDir(m_id) + QString("/p%1.png").arg(m_page));
    if (!saved.isNull()) { QPainter p(&m_ink); p.drawImage(0, 0, saved); }
    m_undo.clear(); m_redo.clear();
    m_dirty = false;
    emit historyChanged();
    update();
}

void InkCanvas::savePage() {
    if (m_id.isEmpty() || !m_dirty) return;
    QDir().mkpath(noteDir(m_id));
    m_ink.save(noteDir(m_id) + QString("/p%1.png.tmp").arg(m_page), "PNG");
    ::rename(QFile::encodeName(noteDir(m_id) + QString("/p%1.png.tmp").arg(m_page)).constData(),
             QFile::encodeName(noteDir(m_id) + QString("/p%1.png").arg(m_page)).constData());
    if (m_page == 0) {                              // library thumbnail
        QImage page(m_ink.size(), QImage::Format_RGB32);
        page.fill(Qt::white);
        QPainter p(&page);
        drawTemplate(p, page.rect());
        p.drawImage(0, 0, m_ink);
        p.end();
        page.scaledToWidth(300, Qt::SmoothTransformation).save(noteDir(m_id) + "/thumb.png");
    }
    m_dirty = false;
    saveMeta();
}

void InkCanvas::saveMeta() {
    if (m_id.isEmpty()) return;
    QJsonObject o = readMeta(m_id);
    o["pages"] = m_pageCount;
    o["lastPage"] = m_page;
    o["modified"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    writeMeta(m_id, o);
}

void InkCanvas::gotoPage(int n) {
    n = qBound(0, n, m_pageCount - 1);
    if (n == m_page) return;
    savePage();
    m_page = n;
    loadPage();
    saveMeta();
    emit pageChanged();
}

void InkCanvas::addPage() {
    savePage();
    m_page = m_pageCount++;
    loadPage();
    saveMeta();
    emit pageChanged();
}

void InkCanvas::undo() {
    if (m_undo.isEmpty()) return;
    m_redo << m_ink;
    m_ink = m_undo.takeLast();
    m_dirty = true;
    update();
    emit historyChanged();
}

void InkCanvas::redo() {
    if (m_redo.isEmpty()) return;
    m_undo << m_ink;
    m_ink = m_redo.takeLast();
    m_dirty = true;
    update();
    emit historyChanged();
}

void InkCanvas::clearPage() {
    m_undo << m_ink;
    if (m_undo.size() > UNDO_LEVELS) m_undo.removeFirst();
    m_redo.clear();
    m_ink.fill(Qt::transparent);
    m_dirty = true;
    update();
    emit historyChanged();
}

// ── note store ──────────────────────────────────────────────────────────────
QVariantList Notes::list() const {
    QList<QVariantMap> all;
    for (const QString &id : QDir(NOTES).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QJsonObject m = readMeta(id);
        if (m.isEmpty()) continue;
        const QString mod = m.value("modified").toString();
        const bool thumb = QFile::exists(noteDir(id) + "/thumb.png");
        all << QVariantMap{{"id", id}, {"title", m.value("title").toString()}, {"modified", mod},
                           {"pages", m.value("pages").toInt(1)}, {"template", m.value("template").toString()},
                           {"thumb", thumb ? "file://" + noteDir(id) + "/thumb.png?" + mod : QString()}};
    }
    std::sort(all.begin(), all.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a["modified"].toString() > b["modified"].toString();
    });
    QVariantList out;
    for (const QVariantMap &m : all) out << m;
    return out;
}

QString Notes::create(const QString &templ) {
    const QDateTime now = QDateTime::currentDateTime();
    QString id = now.toString("yyyyMMdd-HHmmss");
    while (QFile::exists(noteDir(id))) id += "x";
    QDir().mkpath(noteDir(id));
    writeMeta(id, QJsonObject{{"title", now.toString("d MMM, HH:mm")}, {"template", templ}, {"pages", 1},
                              {"created", now.toUTC().toString(Qt::ISODate)},
                              {"modified", now.toUTC().toString(Qt::ISODate)}});
    return id;
}

void Notes::remove(const QString &id) {
    if (!id.isEmpty() && !id.contains('/')) QDir(noteDir(id)).removeRecursively();
}
