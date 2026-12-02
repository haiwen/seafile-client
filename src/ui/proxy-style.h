#ifndef SEAFILE_CLEINT_PROXY_STYLE
#define SEAFILE_CLEINT_PROXY_STYLE

#include <QProxyStyle>

class QStyleOption;
class QPainter;
class QWidget;

class SeafileProxyStyle: public QProxyStyle {
public:
    SeafileProxyStyle();
    QPalette standardPalette() const override;
    virtual void drawControl (ControlElement element, const QStyleOption * option,
                              QPainter * painter, const QWidget * widget = 0) const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
};

#endif // SEAFILE_CLEINT_PROXY_STYLE
