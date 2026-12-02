#include <QApplication>
#include <QPalette>
#include <QWindow>
#include <QStyleFactory>
#include <QStyleOptionTab>

#include "proxy-style.h"

#if defined(Q_OS_WIN)
#include <QLibrary>
#include <windows.h>
#elif defined(HAVE_X11_THEME_VARIANT)
#include <X11/Xlib.h>
#undef Expose
#endif

SeafileProxyStyle::SeafileProxyStyle()
    : QProxyStyle(QStyleFactory::create("Fusion"))
{
#if defined(Q_OS_WIN) || defined(HAVE_X11_THEME_VARIANT)
    qApp->installEventFilter(this);
#endif
}

QPalette SeafileProxyStyle::standardPalette() const
{
    QPalette palette = QProxyStyle::standardPalette();
    const QColor text("#e6e9ed");
    const QColor muted("#b4bec9");
    const QColor disabled("#88929e");
    palette.setColor(QPalette::Window, QColor("#25292f"));
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, QColor("#1d2025"));
    palette.setColor(QPalette::AlternateBase, QColor("#292e35"));
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::Button, QColor("#353b43"));
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::Light, QColor("#58626e"));
    palette.setColor(QPalette::Midlight, QColor("#48515c"));
    palette.setColor(QPalette::Mid, QColor("#414953"));
    palette.setColor(QPalette::Dark, QColor("#191c20"));
    palette.setColor(QPalette::Shadow, QColor("#111316"));
    palette.setColor(QPalette::BrightText, Qt::white);
    palette.setColor(QPalette::Highlight, QColor("#68472e"));
    palette.setColor(QPalette::HighlightedText, QColor("#fff3e8"));
    palette.setColor(QPalette::Link, QColor("#ffb36c"));
    palette.setColor(QPalette::LinkVisited, QColor("#e9a7c5"));
    palette.setColor(QPalette::ToolTipBase, QColor("#343a42"));
    palette.setColor(QPalette::ToolTipText, text);
    palette.setColor(QPalette::PlaceholderText, muted);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                      QPalette::PlaceholderText}) {
        palette.setColor(QPalette::Disabled, role, disabled);
    }
    return palette;
}

void SeafileProxyStyle::drawControl(ControlElement element,
                                    const QStyleOption * option,
                                    QPainter * painter,
                                    const QWidget * widget) const
{

    if (element == CE_TabBarTabLabel) {
        // printf ("[draw tab label] name is %s\n", widget->objectName().toUtf8().data());
        if (const QStyleOptionTab *tb = qstyleoption_cast<const QStyleOptionTab *>(option)) {
            if (tb->state & State_HasFocus) {
                QStyleOptionTab t(*tb);
                t.state = t.state ^ State_HasFocus;
                QProxyStyle::drawControl(element, &t, painter, widget);
                return;
            }
        }
    }

    if (element == CE_TabBarTab) {
        // printf ("[draw tab] name is %s\n", widget->objectName().toUtf8().data());
    }

    QProxyStyle::drawControl(element, option, painter, widget);
}

#if defined(Q_OS_WIN) || defined(HAVE_X11_THEME_VARIANT)
namespace {

void setDarkWindowFrame(WId id)
{
#ifdef Q_OS_WIN
    using SetAttribute = HRESULT (WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    static auto setAttribute = reinterpret_cast<SetAttribute>(
        QLibrary::resolve("dwmapi", "DwmSetWindowAttribute"));
    const BOOL dark = TRUE;
    // DWMWA_USE_IMMERSIVE_DARK_MODE was attribute 19 before Windows 10 20H1.
    if (setAttribute && FAILED(setAttribute(reinterpret_cast<HWND>(id), 20, &dark, sizeof(dark)))) {
        setAttribute(reinterpret_cast<HWND>(id), 19, &dark, sizeof(dark));
    }
#else
    if (QGuiApplication::platformName() != "xcb")
        return;

    if (Display *display = XOpenDisplay(nullptr)) {
        XChangeProperty(display, id, XInternAtom(display, "_GTK_THEME_VARIANT", False),
                        XInternAtom(display, "UTF8_STRING", False), 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>("dark"), 4);
        XCloseDisplay(display);
    }
#endif
}

} // namespace
#endif

bool SeafileProxyStyle::eventFilter(QObject *object, QEvent *event)
{
#if defined(Q_OS_WIN) || defined(HAVE_X11_THEME_VARIANT)
    // Wait for a mapped native window and apply the hint once per handle.
    if (event->type() == QEvent::Expose) {
        auto *window = qobject_cast<QWindow *>(object);
        if (window && window->isExposed() &&
            (window->type() == Qt::Window || window->type() == Qt::Dialog) &&
            window->property("seafileDarkFrame").toULongLong() != window->winId()) {
            setDarkWindowFrame(window->winId());
            window->setProperty("seafileDarkFrame", qulonglong(window->winId()));
        }
    }
#endif
    return QProxyStyle::eventFilter(object, event);
}
