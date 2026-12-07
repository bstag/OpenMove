#include "doom.h"
#include "epfb.h"
#include <QProcess>
#include <QPainter>
#include <QFile>
#include <QDir>
#include <cmath>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <cstdio>

static const char *FB = "/tmp/rmdoom.fb", *KEYS = "/tmp/rmdoom.keys";
static const QString DIR = "/home/root/rmshell/doom";
struct DoomHeader { uint32_t magic, frame, w, h; };

DoomView::DoomView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    m_poll.setInterval(15);
    connect(&m_poll, &QTimer::timeout, this, &DoomView::poll);
}
DoomView::~DoomView() { stop(); }

void DoomView::setMode(int m) { if (m != m_mode) { m_mode = m; emit modeChanged(); } }

void DoomView::start() {
    if (m_proc) return;
    // the original game data wins if the user copied it in; otherwise Freedoom
    for (const char *w : {"doom.wad", "doom1.wad", "doom2.wad", "DOOM.WAD", "DOOM1.WAD", "DOOM2.WAD", "freedoom1.wad", "freedoom2.wad"})
        if (QFile::exists(DIR + "/" + w)) { m_wad = w; break; }
    if (m_wad.isEmpty()) { fprintf(stderr, "[rmshell] doom: no wad in %s\n", qPrintable(DIR)); emit finished(); return; }
    ::unlink(FB); ::unlink(KEYS);
    ::mkfifo(KEYS, 0600);
    m_keyFd = ::open(KEYS, O_RDWR | O_NONBLOCK | O_CLOEXEC);   // RDWR: never blocks, keeps the pipe open
    m_proc = new QProcess(this);
    m_proc->setWorkingDirectory(DIR);
    m_proc->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(m_proc, &QProcess::finished, this, [this]() { stop(); emit finished(); });
    m_proc->start(DIR + "/rmdoom", {"-iwad", m_wad});
    m_lastFrame = 0; m_frames = 0; m_fpsClock.start(); m_sincePresent.start();
    m_poll.start();
    emit runningChanged();
}

void DoomView::stop() {
    m_poll.stop();
    if (m_proc) {
        QProcess *p = m_proc; m_proc = nullptr;
        p->disconnect(this);
        if (p->state() != QProcess::NotRunning) { p->terminate(); if (!p->waitForFinished(1500)) p->kill(); p->waitForFinished(500); }
        p->deleteLater();
        emit runningChanged();
    }
    if (m_map) { ::munmap(m_map, m_mapSize); m_map = nullptr; }
    if (m_fbFd >= 0) { ::close(m_fbFd); m_fbFd = -1; }
    if (m_keyFd >= 0) { ::close(m_keyFd); m_keyFd = -1; }
}

void DoomView::key(int code, bool down) {
    if (m_keyFd < 0) return;
    unsigned char b[2] = {(unsigned char)(down ? 1 : 0), (unsigned char)code};
    if (::write(m_keyFd, b, 2) != 2) {}
}

void DoomView::poll() {
    if (!m_map) {
        m_fbFd = ::open(FB, O_RDONLY | O_CLOEXEC);
        if (m_fbFd < 0) return;
        struct stat st; ::fstat(m_fbFd, &st);
        if (st.st_size < (off_t)sizeof(DoomHeader) + 320 * 200 * 4) { ::close(m_fbFd); m_fbFd = -1; return; }
        m_mapSize = st.st_size;
        m_map = ::mmap(nullptr, m_mapSize, PROT_READ, MAP_SHARED, m_fbFd, 0);
        if (m_map == MAP_FAILED) { m_map = nullptr; ::close(m_fbFd); m_fbFd = -1; return; }
    }
    const DoomHeader *h = static_cast<const DoomHeader *>(m_map);
    if (h->magic != 0x4d4f4f44 || h->frame == m_lastFrame) return;
    const int minGap = m_mode == 2 ? 300 : 70;           // let the panel finish the previous update
    if (m_sincePresent.elapsed() < minGap) return;
    m_lastFrame = h->frame;
    render(reinterpret_cast<const uint32_t *>(h + 1), h->w, h->h);
    m_sincePresent.restart();
    m_frames++;
    if (m_fpsClock.elapsed() >= 2000) { m_fps = qRound(m_frames * 1000.0 / m_fpsClock.elapsed()); m_frames = 0; m_fpsClock.restart(); emit fpsChanged(); }
}

void DoomView::render(const uint32_t *px, int w, int h) {
    const int W = int(width()), H = int(height());
    if (W <= 0 || H <= 0) return;
    if (m_frame.size() != QSize(W, H)) m_frame = QImage(W, H, QImage::Format_RGB32);
    static uint8_t curve[256];
    static bool init = false;
    if (!init) { for (int i = 0; i < 256; i++) curve[i] = uint8_t(255.0 * std::pow(i / 255.0, 0.55)); init = true; }   // Doom is dark
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = 0; y < H; y++) {
        const uint32_t *src = px + (y * h / H) * w;
        uint32_t *dst = reinterpret_cast<uint32_t *>(m_frame.scanLine(y));
        for (int x = 0; x < W; x++) {
            const uint32_t c = src[x * w / W];
            int l = curve[(((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8];
            if (m_mode == 0) l = l * 17 / 16 > bayer[y & 3][x & 3] * 16 + 8 ? 255 : 0;
            dst[x] = 0xff000000u | (l << 16) | (l << 8) | l;
        }
    }
    QImage *target = epTarget();
    if (!target) { update(); return; }
    EPFramebuffer *fb = EPFramebuffer::instance();
    if (!fb) { update(); return; }
    const QPoint o = mapToScene(QPointF(0, 0)).toPoint();
    { QPainter p(target); p.drawImage(o, m_frame); }
    fb->swapBuffers(QRect(o, m_frame.size()), m_mode == 2 ? EPContent : EPAnimation, {});
}

void DoomView::paint(QPainter *p) {
    if (m_frame.isNull()) p->fillRect(boundingRect(), Qt::black);
    else p->drawImage(0, 0, m_frame);
}
