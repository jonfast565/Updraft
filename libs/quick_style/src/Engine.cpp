#include "updraft/quick_style/Engine.h"

#include "updraft/quick_style/Graphics.h"

#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlNetworkAccessManagerFactory>

#include <algorithm>

// In Qt's library: naming it keeps the library linked. Windows' linker drops one that nothing is called from.
void qml_register_types_QtQuick_Templates();

namespace updraft::quick_style
{

namespace
{

class NoNetwork : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& r, QIODevice* data) override
    {
        if (Engine::compiledIn(r.url()))
        {
            return QNetworkAccessManager::createRequest(op, r, data);
        }

        return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(QUrl(QStringLiteral("qrc:/refused"))),
                                                    nullptr);
    }
};

} // namespace

class Engine::Guard : public QQmlAbstractUrlInterceptor, public QQmlNetworkAccessManagerFactory
{
public:
    // qmldir files of Qt's own modules are on the disk; pictures and other files never are.
    QUrl intercept(const QUrl& url, DataType type) override
    {
        return compiledIn(url) || (type != UrlString && url.isLocalFile()) ? url : QUrl();
    }

    QNetworkAccessManager* create(QObject* parent) override { return new NoNetwork(parent); }
};

bool Engine::compiledIn(const QUrl& url)
{
    return url.isEmpty() || url.isRelative() || url.scheme() == u"qrc" || url.scheme() == u"image";
}

bool Engine::asking()
{
    const auto open = [](const QObject* o)
    {
        return o->inherits("QQuickDialog") && o->property("visible").toBool();
    };

    const auto windows = QGuiApplication::topLevelWindows();
    return std::any_of(windows.begin(), windows.end(),
                       [&open](const QWindow* w)
                       {
                           const auto parts = w->findChildren<QObject*>();
                           return std::any_of(parts.begin(), parts.end(), open);
                       });
}

Engine::Engine(QObject* parent)
    : QQmlEngine(parent),
      m_guard(new Guard)
{
    static const volatile auto templates = &qml_register_types_QtQuick_Templates;
    Q_UNUSED(templates)
    addImportPath(QStringLiteral(":/updraft/modules")); // first, so before Qt's own
    addUrlInterceptor(m_guard.get());
    setNetworkAccessManagerFactory(m_guard.get());
}

Engine& Engine::shared()
{
    static QPointer<Engine> engine;

    if (!engine)
    {
        engine = new Engine(qApp);
    }

    return *engine;
}

Engine::~Engine()
{
    removeUrlInterceptor(m_guard.get());
    setNetworkAccessManagerFactory(nullptr);
}

std::unique_ptr<QQuickWindow> Engine::window(const char* module, const char* type, const QVariantMap& properties)
{
    QQmlComponent c(this);
    c.loadFromModule(module, type);
    QObject* made = c.createWithInitialProperties(properties);
    auto* w = qobject_cast<QQuickWindow*>(made);

    if (!w)
    {
        qFatal("%s.%s: %s", module, type, qPrintable(c.errorString()));
    }

    QQmlEngine::setObjectOwnership(w, QQmlEngine::CppOwnership);
    Graphics::watch(w);
    return std::unique_ptr<QQuickWindow>(w);
}

} // namespace updraft::quick_style
