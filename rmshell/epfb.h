// The vendor e-ink engine in libqsgepaper.so (reverse engineered; see port/README.md).
#pragma once
#include <QRect>
#include <QFlags>
#include <QImage>
#include <QGuiApplication>

inline bool isPaperPro() {
    return qgetenv("RMSHELL_DEVICE") == "paper-pro";
}

enum EPScreenMode : int { EPPen = 0, EPMono = 1, EPAnimation = 2, EPUI = 3, EPContent = 4 };
class EPFramebuffer {
public:
    enum UpdateFlag { NoFlag = 0 };
    static EPFramebuffer *instance();
    void swapBuffers(QRect, EPScreenMode, QFlags<UpdateFlag>);
};
// The Move's private framebuffer layout. Paper Pro and desktop use Qt painting.
inline QImage *epTarget() {
    if (isPaperPro() || QGuiApplication::platformName() != "epaper") return nullptr;
    EPFramebuffer *fb = EPFramebuffer::instance();
    return fb ? *(QImage **)((char *)fb + 0xb0) : nullptr;
}
