#include <algorithm>
#include <ctime>
// rmshell — a small launcher for reMarkable OS.
//
// Runs on the stock e-ink engine through the vendor epaper QPA/scenegraph (the
// same stack xochitl uses), so QML renders with the proper waveforms and touch
// works out of the box. Starting "Notebooks" hands the screen to xochitl
// (rmshell.service and xochitl.service conflict); a three-finger hold, watched
// by rmreturn, brings the launcher back.
#include "sys.h"
#include "live.h"
#include "ink.h"
#include "pen.h"
#include "doom.h"
#include "llm.h"
#include "engine.h"
#include "epfb.h"
#include <QtQml>
#include <QGuiApplication>
#include <QQuickView>
#include <QQmlContext>
#include <QQmlEngine>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QUrl>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStorageInfo>
#include <QNetworkInterface>
#include <QSysInfo>
#include <QDateTime>
#include <QImage>
#include <QFontDatabase>
#include <QTimeZone>
#include <QRegularExpression>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>
#include <sys/ioctl.h>

static const char *HOME = "/home/root/rmshell";
static const char *NEWS_JSON = "/home/root/rmnews/headlines.json";

static QByteArray readAll(const QString &p) {
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll().trimmed() : QByteArray();
}
static bool writeStr(const QString &p, const QByteArray &v) {
    QFile f(p);
    return f.open(QIODevice::WriteOnly) && f.write(v) == v.size();
}

Sys::Sys(QObject *parent) : QObject(parent) {
    // front light: first backlight device
    for (const QString &d : QDir("/sys/class/backlight").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        m_lightDir = "/sys/class/backlight/" + d;
        m_lightMax = readAll(m_lightDir + "/max_brightness").toInt();
        break;
    }
    refresh();
    watchPowerKey();
}

int Sys::light() const {
    if (m_lightMax <= 0) return -1;
    if (readAll(m_lightDir + "/bl_power").toInt() != 0) return 0;      // powered down
    return qRound(readAll(m_lightDir + "/brightness").toInt() * 100.0 / m_lightMax);
}

void Sys::setLight(int pct) {
    if (m_lightMax <= 0) return;
    pct = qBound(0, pct, 100);
    // the frontlight stays dark while bl_power is 4 (powerdown), whatever the brightness
    if (pct > 0) writeStr(m_lightDir + "/bl_power", "0");
    writeStr(m_lightDir + "/brightness", QByteArray::number(qMax(pct > 0 ? 1 : 0, qRound(pct * m_lightMax / 100.0))));
    if (pct == 0) writeStr(m_lightDir + "/bl_power", "4");
    emit lightChanged();
}

void Sys::refresh() {
    // battery: first power_supply of type Battery
    m_battery = -1; m_charging = false;
    for (const QString &d : QDir("/sys/class/power_supply").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString p = "/sys/class/power_supply/" + d;
        if (readAll(p + "/type") != "Battery") continue;
        m_battery = readAll(p + "/capacity").toInt();
        const QByteArray st = readAll(p + "/status");
        m_charging = st == "Charging" || st == "Full";
        break;
    }
    // network: wlan0 address, if any
    m_network = "Wi-Fi off";
    const QNetworkInterface wl = QNetworkInterface::interfaceFromName("wlan0");
    if (wl.isValid() && (wl.flags() & QNetworkInterface::IsUp)) {
        m_network = "Wi-Fi: no connection";
        for (const QNetworkAddressEntry &e : wl.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol) { m_network = "Wi-Fi " + e.ip().toString(); break; }
    }
    emit statusChanged();
    emit lightChanged();
    readHeadlines();
}

// ── settings: config.json (location, time zone, home panels, regional extras) ──
static QVariantMap mergeMaps(QVariantMap base, const QVariantMap &over) {
    for (auto it = over.begin(); it != over.end(); ++it) {
        if (it.value().typeId() == QMetaType::QVariantMap && base.value(it.key()).typeId() == QMetaType::QVariantMap)
            base[it.key()] = mergeMaps(base.value(it.key()).toMap(), it.value().toMap());
        else base[it.key()] = it.value();
    }
    return base;
}
QVariantMap Sys::loadConfig() {
    const QVariantMap defaults = QJsonDocument::fromJson(R"({
        "location": {"name": "", "lat": 0, "lon": 0},
        "timezone": "UTC",
        "home": {"top": "headlines", "bottom": "today"},
        "currency": "eur",
        "holidays": "none",
        "nl112": false
    })").object().toVariantMap();
    const QJsonDocument d = QJsonDocument::fromJson(readAll(QString(HOME) + "/config.json"));
    return mergeMaps(defaults, d.object().toVariantMap());
}
void Sys::setConfig(const QVariantMap &c) {
    m_config = mergeMaps(loadConfig(), c);
    const QString p = QString(HOME) + "/config.json";
    if (writeStr(p + ".tmp", QJsonDocument(QJsonObject::fromVariantMap(m_config)).toJson()))
        ::rename(QFile::encodeName(p + ".tmp").constData(), QFile::encodeName(p).constData());
    // time zone: env is read by the systemd units (launcher, news) at their next start
    QStringList env = QString::fromUtf8(readAll(QString(HOME) + "/env")).split('\n', Qt::SkipEmptyParts);
    env.erase(std::remove_if(env.begin(), env.end(), [](const QString &l) { return l.startsWith("TZ="); }), env.end());
    const QString tz = m_config.value("timezone").toString();
    if (!tz.isEmpty()) env << "TZ=" + tz;
    writeStr(QString(HOME) + "/env", (env.join('\n') + '\n').toUtf8());
    emit configChanged();
}

void Sys::readHeadlines() {
    QJsonDocument d = QJsonDocument::fromJson(readAll(NEWS_JSON));
    QVariantList list;
    for (const QJsonValue &v : d.object().value("items").toArray()) list << v.toObject().toVariantMap();
    m_headlines = list;
    QDateTime up = QDateTime::fromString(d.object().value("updated").toString(), Qt::ISODate);
    m_newsUpdated = up.isValid() ? up.toLocalTime().toString("HH:mm") : QString();
    emit headlinesChanged();
}

void Sys::openNotebooks() {
    QDir().mkpath("/run/rmshell");
    writeStr("/run/rmshell/allow-xochitl", "1");
    // xochitl.service conflicts with rmshell.service: systemd stops us first
    QProcess::startDetached("/bin/systemctl", {"--no-block", "start", "xochitl.service"});
}

void Sys::suspend() { QProcess::startDetached("/bin/systemctl", {"suspend"}); }
void Sys::restartLauncher() { QProcess::startDetached("/bin/systemctl", {"--no-block", "restart", "rmshell.service"}); }
void Sys::reboot() { QProcess::startDetached("/bin/systemctl", {"reboot"}); }
void Sys::poweroff() { QProcess::startDetached("/bin/systemctl", {"poweroff"}); }
void Sys::refreshNews() { QProcess::startDetached("/bin/systemctl", {"--no-block", "start", "rmnews.service"}); }

bool Sys::cpuFast() const { return QFile::exists(QString(HOME) + "/cpu-fast"); }
void Sys::setCpuFast(bool on) {
    if (on) writeStr(QString(HOME) + "/cpu-fast", "1"); else QFile::remove(QString(HOME) + "/cpu-fast");
    for (const QString &d : QDir("/sys/devices/system/cpu/cpufreq").entryList({"policy*"}, QDir::Dirs))
        writeStr("/sys/devices/system/cpu/cpufreq/" + d + "/scaling_governor", on ? "performance" : "schedutil");
}

static QString dataPath(const QString &name) {
    QString n = name; n.remove(QRegularExpression("[^A-Za-z0-9_-]"));
    return QString(HOME) + "/data/" + n + ".json";
}
bool Sys::fileExists(const QString &u) const { return QFile::exists(u.startsWith("file:") ? QUrl(u).toLocalFile() : u); }
QString Sys::readSys(const QString &p) const {
    if (!p.startsWith("/sys/") || p.contains("..")) return {};
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(4096)).trimmed();
}
QString Sys::readData(const QString &name) const { return QString::fromUtf8(readAll(dataPath(name))); }
void Sys::writeData(const QString &name, const QString &text) {
    QDir().mkpath(QString(HOME) + "/data");
    const QString p = dataPath(name), t = p + ".tmp";
    if (writeStr(t, text.toUtf8())) ::rename(QFile::encodeName(t).constData(), QFile::encodeName(p).constData());
}
QString Sys::timeIn(const QString &tz, const QString &fmt) const {
    return QDateTime::currentDateTime().toTimeZone(QTimeZone(tz.toUtf8())).toString(fmt);
}
int Sys::tzOffsetMinutes(const QString &tz) const {
    const QDateTime now = QDateTime::currentDateTime();
    return (QTimeZone(tz.toUtf8()).offsetFromUtc(now) - now.offsetFromUtc()) / 60;
}
int Sys::dayShift(const QString &tz) const {
    const QDateTime now = QDateTime::currentDateTime();
    return int(now.date().daysTo(now.toTimeZone(QTimeZone(tz.toUtf8())).date()));
}

bool Sys::bootToLauncher() const { return QFile::exists(QString(HOME) + "/enabled"); }
void Sys::setBootToLauncher(bool on) {
    if (on) writeStr(QString(HOME) + "/enabled", "1");
    else QFile::remove(QString(HOME) + "/enabled");
}

QVariantMap Sys::systemInfo() const {
    QVariantMap m;
    QStorageInfo home("/home");
    m["storage"] = QString("%1 GB free of %2 GB")
                       .arg(home.bytesAvailable() / 1e9, 0, 'f', 1).arg(home.bytesTotal() / 1e9, 0, 'f', 1);
    double up = readAll("/proc/uptime").split(' ').value(0).toDouble();
    m["uptime"] = QString("%1 h %2 min").arg(int(up / 3600)).arg(int(up / 60) % 60);
    m["os"] = QString::fromUtf8(readAll("/etc/version"));
    m["kernel"] = QSysInfo::kernelVersion();
    int t = 0;
    for (const QString &d : QDir("/sys/class/hwmon").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QByteArray v = readAll("/sys/class/hwmon/" + d + "/temp1_input");
        if (!v.isEmpty()) { t = v.toInt(); break; }
    }
    m["temperature"] = t ? QString("%1 °C").arg(t / 1000.0, 0, 'f', 1) : QString("n/a");
    return m;
}

// Power button: nobody else listens while xochitl is stopped. Watch every input
// device that reports KEY_POWER (without grabbing it) and tell QML.
void Sys::watchPowerKey() {
    for (const QString &e : QDir("/dev/input").entryList({"event*"}, QDir::System)) {
        int fd = ::open(QFile::encodeName("/dev/input/" + e).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0
                || !(keys[KEY_POWER / (8 * sizeof(long))] & (1UL << (KEY_POWER % (8 * sizeof(long)))))) {
            ::close(fd); continue;
        }
        fprintf(stderr, "[rmshell] power key on /dev/input/%s\n", qPrintable(e));
        auto *n = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(n, &QSocketNotifier::activated, this, [this, fd]() {
            input_event ev;
            while (::read(fd, &ev, sizeof ev) == (ssize_t)sizeof ev)
                if (ev.type == EV_KEY && ev.code == KEY_POWER && ev.value == 1) emit powerPressed();
        });
        m_keyNotifiers << n;
    }
}

// ── debugging aid: SIGUSR1 saves what the e-ink engine is showing ────────────
static int g_sigpipe[2];
static void on_usr1(int) { char c = 1; if (::write(g_sigpipe[1], &c, 1) < 0) {} }

int main(int argc, char **argv) {
    if (argc > 1 && QByteArray(argv[1]) == "--p2000") return runP2000Collector(argc, argv);
    if (argc > 2 && QByteArray(argv[1]) == "--article") return runArticleTest(argc, argv);
    // the vendor e-ink platform + scenegraph (xochitl sets these internally)
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "epaper");
    if (qEnvironmentVariableIsEmpty("QT_QUICK_BACKEND")) qputenv("QT_QUICK_BACKEND", "epaper");
    {   // time zone from config.json unless the environment already sets one
        const QString tz = Sys::loadConfig().value("timezone").toString();
        if (qEnvironmentVariableIsEmpty("TZ") && !tz.isEmpty()) { qputenv("TZ", tz.toUtf8()); tzset(); }
    }
    QGuiApplication app(argc, argv);
    for (const char *f : {"/usr/share/fonts/ttf/noto/NotoSans-VariableFont_wdth,wght.ttf",
                          "/usr/share/fonts/ttf/ebgaramond/EBGaramond-VariableFont_wght.ttf",
                          "/usr/share/fonts/ttf/noto/NotoSansJP-VariableFont_wght.ttf"})      // card suits
        QFontDatabase::addApplicationFont(f);
    for (const QString &f : QDir(QString(HOME) + "/fonts").entryList({"*.ttf", "*.otf"}, QDir::Files))   // extra fonts (chess pieces)
        QFontDatabase::addApplicationFont(QString(HOME) + "/fonts/" + f);

    qmlRegisterType<InkCanvas>("Rmshell", 1, 0, "InkCanvas");
    qmlRegisterType<DoomView>("Rmshell", 1, 0, "DoomView");
    Sys sys;
    Live live;
    Notes notes;
    Llm llm;
    Engine engine;
    QQuickView view;
    view.rootContext()->setContextProperty("sys", &sys);
    view.rootContext()->setContextProperty("live", &live);
    view.rootContext()->setContextProperty("notes", &notes);
    view.rootContext()->setContextProperty("llm", &llm);
    view.rootContext()->setContextProperty("engine", &engine);
    // debugging: RMSHELL_PAGE=notes|editor:<id>|… opens that page first
    view.rootContext()->setContextProperty("startPage", QString::fromLocal8Bit(qgetenv("RMSHELL_PAGE")));
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    QObject::connect(view.engine(), &QQmlEngine::quit, &app, &QGuiApplication::quit);
    const QString qml = qEnvironmentVariableIsEmpty("RMSHELL_QML") ? QString(HOME) + "/qml/Main.qml"
                                                                  : QString::fromLocal8Bit(qgetenv("RMSHELL_QML"));
    const bool paperPro = isPaperPro();
    const QUrl launcherUrl = QUrl::fromLocalFile(qml);
    if (paperPro) {
        view.rootContext()->setContextProperty("launcherUrl", launcherUrl);
        view.setSource(QUrl::fromLocalFile(QFileInfo(qml).dir().filePath("PaperPro.qml")));
    } else {
        view.setSource(launcherUrl);
    }
    if (!view.rootObject() || (paperPro && !view.rootObject()->property("launcherReady").toBool())) {
        for (const auto &e : view.errors()) fprintf(stderr, "[rmshell] %s\n", qPrintable(e.toString()));
        return 1;                       // rmshell.service → OnFailure → xochitl
    }
    view.showFullScreen();
    PenPointer pen(&view);

    if (pipe2(g_sigpipe, O_CLOEXEC | O_NONBLOCK) == 0) {
        signal(SIGUSR1, on_usr1);
        auto *n = new QSocketNotifier(g_sigpipe[0], QSocketNotifier::Read, &app);
        QObject::connect(n, &QSocketNotifier::activated, [&]() {
            char c; while (::read(g_sigpipe[0], &c, 1) == 1) {}
            QImage *t = epTarget();
            const QImage screenshot = t && !t->isNull() ? t->copy(0, 0, 954, 1696) : view.grabWindow();
            bool ok = screenshot.save("/tmp/rmshell.png");
            fprintf(stderr, "[rmshell] screenshot %s\n", ok ? "/tmp/rmshell.png" : "failed");
        });
    }
    return app.exec();
}
