// src/core/plugin_host.cpp
#include "plugin_host.h"

// PluginHost holds std::unique_ptr<PythonPluginHost> unconditionally, so its
// complete type is required regardless of SICNU_EMBED_PYTHON (a unique_ptr to
// an incomplete type cannot be destroyed). Only the pool-construction and the
// other python support headers below are gated on SICNU_EMBED_PYTHON.
#include "python/isolated/python_plugin_host.h"

#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
#include "python/isolated/python_plugin_adapter.h"
#include "app/python/sicnu_app_interface.h"
#include "app/project_context.h"
#endif

#include <QDir>
#include <QPluginLoader>
#include <QLibrary>
#include <QJsonObject>
#include <QFileInfo>
#include <QDebug>

using namespace sicnu::python::isolated;

void PluginHost::reportPluginFailure(const QString &subject, const QString &reason)
{
    // One composed line (QDebug's per-token spacing would render a stray
    // space before the colon).
    qWarning().noquote() << QStringLiteral("PluginHost: %1: %2").arg(reason, subject);
    emit pluginError(subject, reason);
}

PluginHost::PluginHost(int pythonPoolSize, QObject *parent)
    : QObject(parent)
    , m_pythonPoolSize(pythonPoolSize)
{
#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
    m_pythonHost = std::make_unique<PythonPluginHost>(m_pythonPoolSize, this);
#else
    Q_UNUSED(pythonPoolSize);
#endif
}

PluginHost::~PluginHost()
{
    unloadAll();
}

QString PluginHost::nativeModuleName(const QString &libraryPath)
{
    QString base = QFileInfo(libraryPath).fileName();
    // Strip every library suffix component (".so.1.2", ".dll", ".dylib").
    const int dot = base.indexOf(QLatin1Char('.'));
    if (dot > 0)
        base = base.left(dot);
    // Unix and MinGW prefix shared libraries with "lib"; MSVC does not.
    if (base.startsWith(QLatin1String("lib")) && base.size() > 3)
        base = base.mid(3);
    return base;
}

void PluginHost::loadPlugins(const QString &pluginDir)
{
    QDir dir(pluginDir);
    if (!dir.exists()) {
        qWarning() << "PluginHost: Plugin directory not found:" << pluginDir;
        return;
    }
    const QString canonicalDir = dir.canonicalPath();
    if (canonicalDir.isEmpty()) {
        qWarning() << "PluginHost: Plugin directory cannot be resolved:" << pluginDir;
        return;
    }
    // A plugin directory anyone can write to is not a trust boundary.
    if (QFileInfo(canonicalDir).permissions() & QFileDevice::WriteOther) {
        reportPluginFailure(canonicalDir, QStringLiteral("Plugin directory is world-writable"));
        return;
    }

    qDebug() << "PluginHost: Loading plugins from:" << canonicalDir;

    const auto insideDir = [&canonicalDir](const QString &path) {
        const QString canonical = QFileInfo(path).canonicalFilePath();
        return !canonical.isEmpty()
               && canonical.startsWith(canonicalDir + QLatin1Char('/'));
    };

    // 1. First-party C++ plugin libraries (.so / .dll) — allowlisted only.
    for (const QString &fileName : dir.entryList(QDir::Files)) {
        const QString filePath = dir.absoluteFilePath(fileName);
        if (!QLibrary::isLibrary(filePath))
            continue;
        const QString module = nativeModuleName(filePath);
        if (!m_trustedNativePlugins.contains(module)) {
            qDebug() << "PluginHost: Skipping non-allowlisted native library:" << fileName;
            continue;
        }
        if (!insideDir(filePath)) {
            reportPluginFailure(fileName, QStringLiteral("Plugin path escapes the plugin directory"));
            continue;
        }
        // swarm-review CORE-5: the world-writable test used to cover the
        // directory only. A writable library inside a locked directory is the
        // same trust break — the file, not just its parent, must be sealed.
        if (QFileInfo(filePath).permissions() & QFileDevice::WriteOther) {
            reportPluginFailure(fileName, QStringLiteral("Plugin library is world-writable"));
            continue;
        }
        loadPlugin(filePath);
    }

    // 2. Scan for Python plugin directories containing metadata.txt + __init__.py
    if (!m_pythonPluginsEnabled)
        return;
    for (const QString &subDirName : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QString subDirPath = dir.absoluteFilePath(subDirName);
        if (QFileInfo::exists(subDirPath + "/metadata.txt") && QFileInfo::exists(subDirPath + "/__init__.py")) {
            if (!insideDir(subDirPath)) {
                reportPluginFailure(subDirName, QStringLiteral("Plugin path escapes the plugin directory"));
                continue;
            }
            loadPythonPlugin(subDirPath);
        }
    }
}

bool PluginHost::loadPlugin(const QString &pluginPath)
{
    // swarm-review CORE-4: loading the same library twice used to run
    // initialize() again on the live instance and overwrite the table entry,
    // orphaning the first QPluginLoader (never unloaded, library leaked).
    // The guard is idempotent: an already-loaded module is a no-op success.
    const QString canonicalPath = QFileInfo(pluginPath).canonicalFilePath();
    if (!canonicalPath.isEmpty()) {
        for (auto it = m_plugins.constBegin(); it != m_plugins.constEnd(); ++it) {
            const PluginInfo &existing = it.value();
            if (!existing.loaded || existing.isPython || !existing.loader)
                continue;
            if (QFileInfo(existing.loader->fileName()).canonicalFilePath() == canonicalPath) {
                qDebug() << "PluginHost: Plugin already loaded, skipping:" << pluginPath;
                return true;
            }
        }
    }

    QPluginLoader *loader = new QPluginLoader(pluginPath, this);
    QJsonObject metadata = loader->metaData();

    if (metadata.isEmpty()) {
        qWarning() << "PluginHost: No metadata in plugin:" << pluginPath;
        delete loader;
        return false;
    }
    // Reading the metadata does not run library code; instance() does. Only
    // libraries that declare the SICNU plugin interface get that far — other
    // Qt plugins (e.g. SQL drivers sharing the directory) are never
    // instantiated through this host.
    if (metadata.value(QStringLiteral("IID")).toString() != QLatin1String(SicnuPluginInterface_iid)) {
        reportPluginFailure(pluginPath, QStringLiteral("Library does not declare SicnuPluginInterface"));
        delete loader;
        return false;
    }

    QObject *plugin = loader->instance();
    if (!plugin) {
        reportPluginFailure(pluginPath, loader->errorString());
        loader->unload();
        delete loader;
        return false;
    }

    SicnuPluginInterface *interface = qobject_cast<SicnuPluginInterface*>(plugin);
    if (!interface) {
        reportPluginFailure(pluginPath, QStringLiteral("Plugin does not implement SicnuPluginInterface"));
        // The root component keeps the library referenced; delete it before
        // unload(), which otherwise returns false and leaves the .so mapped.
        delete plugin;
        loader->unload();
        delete loader;
        return false;
    }

    // swarm-review CORE-4 (second gate): a *different* library declaring the
    // same plugin name would otherwise re-initialize the live instance and
    // drop its loader on the floor. Keep the first owner; release the fresh
    // instance so its library is not left mapped.
    if (isPluginLoaded(interface->name())) {
        qDebug() << "PluginHost: Plugin name already loaded, skipping:" << interface->name();
        delete plugin;
        loader->unload();
        delete loader;
        return true;
    }

    if (!interface->initialize(m_appInterface)) {
        reportPluginFailure(interface->name(), QStringLiteral("Plugin initialization failed"));
        // Deleting a QPluginLoader does NOT unload the library: the failed
        // plugin's shared object would stay mapped for the whole process.
        // unload() only succeeds once the root component is gone.
        delete plugin;
        loader->unload();
        delete loader;
        return false;
    }

    PluginInfo info;
    info.instance = interface;
    info.loader = loader;
    info.loaded = true;
    info.isPython = false;
    m_plugins[interface->name()] = info;

    qDebug() << "PluginHost: Loaded C++ plugin:" << interface->name();
    emit pluginLoaded(interface->name());

    return true;
}

bool PluginHost::loadPythonPlugin(const QString &pluginDir)
{
#if !defined( SICNU_EMBED_PYTHON ) || !SICNU_EMBED_PYTHON
    Q_UNUSED(pluginDir)
    qWarning() << "PluginHost: Python plugin support is disabled (SICNU_EMBED_PYTHON=OFF)";
    return false;
#else
    if (!m_pythonHost) {
        m_pythonHost = std::make_unique<PythonPluginHost>(m_pythonPoolSize, this);
    }

    // ADR 0044: consolidated context instead of 3 raw pointers.
    sicnu::python::isolated::PluginLoadContext context;
    if (m_appInterface) {
        context.pluginMenu = m_appInterface->pluginMenu();
        context.activeViewHost = m_appInterface->activeViewHost();
        if (m_appInterface->projectContext())
            context.dataManager = &m_appInterface->projectContext()->dataManager();
    }

    QString error;
    PythonPluginAdapter *adapter = m_pythonHost->loadPlugin(pluginDir, context, &error);
    if (!adapter) {
        reportPluginFailure(QDir(pluginDir).dirName(), error);
        return false;
    }

    // A Python plugin colliding with an already-loaded native plugin must
    // not overwrite the registry entry: the native instance would leak
    // (unique owner lost) and plugin(name) would silently rebind.
    if ( m_plugins.contains( adapter->name() ) )
    {
        // host retains ownership — the adapter is reclaimed at unloadAll()
        reportPluginFailure( QDir( pluginDir ).dirName(),
                             QStringLiteral( "plugin name '%1' already registered" ).arg( adapter->name() ) );
        return false;
    }
    PluginInfo info;
    info.instance = adapter;
    info.loader = nullptr;
    info.loaded = true;
    info.isPython = true;
    m_plugins[adapter->name()] = info;

    qDebug() << "PluginHost: Loaded Python plugin:" << adapter->name();
    emit pluginLoaded(adapter->name());

    return true;
#endif
}

void PluginHost::unloadAll()
{
    // swarm-review W5-01: the pluginUnloaded signal is emitted only AFTER the
    // iteration completes. Emitting inside the loop let a connected slot
    // re-enter unloadAll() (or otherwise mutate m_plugins), invalidating the
    // iterator the loop was still walking.
    QStringList unloadedNames;
    for (auto it = m_plugins.begin(); it != m_plugins.end(); ++it) {
        if (it.value().loaded) {
            // swarm-review CORE-3: detach the table entry BEFORE the signal and
            // before the library is unmapped. The old order kept loaded=true
            // and a stale instance pointer in m_plugins while pluginUnloaded
            // was being emitted, so a slot (or a re-entrant call into
            // plugin()/isPluginLoaded()) could hand out a pointer into
            // released memory.
            SicnuPluginInterface *instance = it.value().instance;
            QPluginLoader *loader = it.value().loader;
            const QString name = it.key();
            it.value().instance = nullptr;
            it.value().loader = nullptr;
            it.value().loaded = false;

            // DATAPY-12: plugin unload detaches view model/actions before the
            // library is unmapped, so the menu does not hold dangling vtables.
            instance->unload();
            if (loader) {
                loader->unload();
                delete loader;
            }
            unloadedNames.append(name);
        }
    }
#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
    if (m_pythonHost) {
        m_pythonHost->unloadAll();
    }
#endif
    m_plugins.clear();
    for (const QString &name : unloadedNames) {
        emit pluginUnloaded(name);
    }
}

QStringList PluginHost::loadedPlugins() const
{
    return m_plugins.keys();
}

SicnuPluginInterface* PluginHost::plugin(const QString &name) const
{
    auto it = m_plugins.find(name);
    if (it != m_plugins.end() && it.value().loaded) {
        return it.value().instance;
    }
    return nullptr;
}

bool PluginHost::isPluginLoaded(const QString &name) const
{
    auto it = m_plugins.find(name);
    return it != m_plugins.end() && it.value().loaded;
}
