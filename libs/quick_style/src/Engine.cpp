#include "updraft/quick_style/Engine.h"

#include "NoNetwork.h"
#include "updraft/quick_style/Graphics.h"

#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>
#include <QWindow>

#include <algorithm>

// In Qt's library: naming it keeps the library linked. Windows' linker drops one that nothing is called from.
void qml_register_types_QtQuick_Templates();

namespace updraft::quick_style
{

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

    const auto matches = [&open](const QWindow* w)
    {
        const auto parts = w->findChildren<QObject*>();

        return std::ranges::any_of(parts, open);
    };

    return std::ranges::any_of(windows, matches);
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
    QQmlComponent component(this);

    component.loadFromModule(module, type);

    QObject* made = component.createWithInitialProperties(properties);
    auto* window = qobject_cast<QQuickWindow*>(made);

    if (!window)
    {
        qFatal("%s.%s: %s", module, type, qPrintable(component.errorString()));
    }

    QQmlEngine::setObjectOwnership(window, QQmlEngine::CppOwnership);
    Graphics::watch(window);
    return std::unique_ptr<QQuickWindow>(window);
}

} // namespace updraft::quick_style
