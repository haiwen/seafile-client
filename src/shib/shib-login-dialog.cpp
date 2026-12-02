#include <QtGui>
#if defined(SEAFILE_USE_WEBKIT)
  #include <QWebView>
  #include <QWebSettings>
#else
  #include <QWebEngineView>
  #include <QWebEngineSettings>
  #include <QWebEnginePage>
  #include <QWebEngineProfile>
  #include <QWebEngineCookieStore>
  #include "shib-helper.h"
#endif
#include <QVBoxLayout>
#include <QList>
#include <QLineEdit>
#include <QSslError>
#include <QNetworkReply>
#include <QNetworkCookie>

#include "seafile-applet.h"
#include "utils/utils.h"
#include "utils/api-utils.h"
#include "account-mgr.h"
#include "network-mgr.h"

#include "shib-login-dialog.h"

#if defined(_MSC_VER)
#include <ciso646>
#endif

namespace {

const char *kSeahubShibCookieName = "seahub_auth";

} // namespace

ShibLoginDialog::ShibLoginDialog(const QUrl& url,
                                 const QString& computer_name,
                                 QWidget *parent)
    : QDialog(parent),
      url_(url),
      cookie_seen_(false)
{
    setWindowTitle(tr("Single Sign On"));
    setWindowIcon(QIcon(":/images/seafile.png"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    QVBoxLayout *vlayout = new QVBoxLayout();
    setLayout(vlayout);

    address_text_ = new QLineEdit;
    address_text_->setObjectName("addressText");
    address_text_->setText(url.toString());
    address_text_->setReadOnly(true);

    vlayout->addWidget(address_text_);

#if defined(SEAFILE_USE_WEBKIT)
    webview_ = new QWebView;
    webview_->page()->setPalette(palette());
    const QByteArray css = QString("html, body, input, select, textarea, button { "
                                   "background-color: %1 !important; color: %2 !important; } "
                                   "a { color: %3 !important; }")
                               .arg(palette().base().color().name(), palette().text().color().name(),
                                    palette().link().color().name()).toUtf8();
    webview_->settings()->setUserStyleSheetUrl(
        QUrl::fromEncoded("data:text/css;base64," + css.toBase64()));
    CustomCookieJar *jar = new CustomCookieJar(this);
    QNetworkAccessManager *mgr = webview_->page()->networkAccessManager();
    NetworkManager::instance()->addWatch(mgr);
    mgr->setCookieJar(jar);

    connect(mgr, SIGNAL(sslErrors(QNetworkReply*, const QList<QSslError>&)),
            this, SLOT(sslErrorHandler(QNetworkReply*, const QList<QSslError>&)));

    connect(jar, SIGNAL(newCookieCreated(const QUrl&, const QNetworkCookie&)),
            this, SLOT(onNewCookieCreated(const QUrl&, const QNetworkCookie&)));
#else
    webview_ = new QWebEngineView;

    web_engine_profile_ = new QWebEngineProfile();
    web_engine_page_ = new QWebEnginePage(web_engine_profile_);

    web_engine_page_->setBackgroundColor(palette().base().color());
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    web_engine_page_->settings()->setAttribute(QWebEngineSettings::ForceDarkMode, true);
#endif
    webview_->setPage(web_engine_page_);
    QWebEngineCookieStore *jar = webview_->page()->profile()->cookieStore();
    connect(jar, SIGNAL(cookieAdded(const QNetworkCookie&)),
            this, SLOT(onWebEngineCookieAdded(const QNetworkCookie&)));
#endif

    QUrl shib_login_url(url_);
    QString path = shib_login_url.path();
    if (!path.endsWith("/")) {
        path += "/";
    }
    path += "shib-login";
    shib_login_url.setPath(path);

    connect(webview_, SIGNAL(urlChanged(const QUrl&)),
            this, SLOT(updateAddressBar(const QUrl&)));

    vlayout->addWidget(webview_);
    webview_->load(::includeQueryParams(
                       shib_login_url, ::getSeafileLoginParams(computer_name, "shib_")));
}

#if !defined(SEAFILE_USE_WEBKIT)
ShibLoginDialog::~ShibLoginDialog()
{

    // The web_engine_page_ object must delete before web_engine_profile.
    web_engine_page_->deleteLater();
    web_engine_profile_->deleteLater();
}
#endif

void ShibLoginDialog::sslErrorHandler(QNetworkReply* reply,
                                      const QList<QSslError> & ssl_errors)
{
    reply->ignoreSslErrors();
}

void ShibLoginDialog::onNewCookieCreated(const QUrl& url, const QNetworkCookie& cookie)
{
    if (cookie_seen_) {
        return;
    }
    QString name = cookie.name();
    QString value = cookie.value();
    if (url.host() == url_.host() && name == kSeahubShibCookieName) {
        Account account = parseAccount(value);
        if (!account.isValid()) {
            qWarning("wrong account information from server");
            return;
        }
        cookie_seen_ = true;
        seafApplet->accountManager()->setCurrentAccount(account);
        accept();
    }
}

void ShibLoginDialog::updateAddressBar(const QUrl& url)
{
    address_text_->setText(url.toString());
    // Scroll to the left most.
    address_text_->home(false);
}


/**
 * The cookie value is like seahub_shib="foo@test.com@bd8cc1138", where
 * foo@test.com is username and bd8cc1138 is api token"
 */
Account ShibLoginDialog::parseAccount(const QString& cookie_value)
{
    QString txt = cookie_value;
    if (txt.startsWith("\"")) {
        txt = txt.mid(1, txt.length() - 2);
    }
    int pos = txt.lastIndexOf("@");
    QString email = txt.left(pos);
    QString token = txt.right(txt.length() - pos - 1);
    if (email.isEmpty() or token.isEmpty()) {
        return Account();
    }
    return Account(url_, email, token, 0, true);
}

void ShibLoginDialog::onWebEngineCookieAdded(const QNetworkCookie& cookie)
{
    // printf("cookie added: %s = %s\n", cookie.name().data(), cookie.value().data());
    if (cookie.name() == kSeahubShibCookieName) {
        onNewCookieCreated(url_, cookie);
    }
}


CustomCookieJar::CustomCookieJar(QObject *parent)
    : QNetworkCookieJar(parent)
{
}

bool CustomCookieJar::setCookiesFromUrl(const QList<QNetworkCookie>& cookies, const QUrl& url)
{
  if (QNetworkCookieJar::setCookiesFromUrl(cookies, url)) {
      foreach (const QNetworkCookie& cookie, cookies) {
          emit newCookieCreated(url, cookie);
      }
    return true;
  }

  return false;
}

#if !defined(SEAFILE_USE_WEBKIT)
// We create an off-the-record QWebEngineProfile here, because we don't want the
// cookie to be persisted (the seahub_auth cookie should be cleared each time
// the shib login dialog is called)
SeafileQWebEnginePage::SeafileQWebEnginePage(QObject *parent)
    : QWebEnginePage(new QWebEngineProfile(parent), parent)
{
}

bool SeafileQWebEnginePage::certificateError(
    const QWebEngineCertificateError &certificateError)
{
    return true;
}

#endif
