#include "Origo/Plugins/PluginManager.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr std::uintmax_t kMaxManifestBytes = 64 * 1024;

    enum class Kind { Missing, Directory, File, Symlink, Other, Error };

    // "No existe" no es un error. Un error real (permisos...) queda en `ec`.
    // Evita depender de cómo deja `ec` cada librería estándar cuando no existe la ruta.
    Kind Classify(const fs::file_status st, std::error_code& ec)
    {
        if (st.type() == fs::file_type::not_found)
        {
            ec.clear();
            return Kind::Missing;
        }
        if (ec)
            return Kind::Error;

        switch (st.type())
        {
            case fs::file_type::directory: return Kind::Directory;
            case fs::file_type::regular:   return Kind::File;
            case fs::file_type::symlink:   return Kind::Symlink;
            default:                       return Kind::Other;
        }
    }

    // path::string() puede lanzar excepción en Windows con nombres no ASCII; u8string no
    std::string Display(const fs::path& path)
    {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    // Comprueba el tamaño ANTES de leer
    bool ReadSmallFile(const fs::path& path, std::string& out, std::string& error)
    {
        std::error_code ec;
        const std::uintmax_t size = fs::file_size(path, ec);
        if (ec)
        {
            error = "cannot read the size of manifest.json: " + ec.message();
            return false;
        }
        if (size > kMaxManifestBytes)
        {
            error = "manifest.json is too large (max 64 KiB)";
            return false;
        }

        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            error = "cannot open manifest.json";
            return false;
        }

        out.resize(static_cast<size_t>(size));
        file.read(out.data(), static_cast<std::streamsize>(size));
        if (file.gcount() != static_cast<std::streamsize>(size))
        {
            error = "cannot read manifest.json completely";
            return false;
        }

        return true;
    }
}

PluginManager::PluginManager() = default;

PluginManager::~PluginManager()
{
    UnloadAll();
}

PluginManager::Result PluginManager::Discover(
    const fs::path& root,
    const std::vector<std::string>& enabled,
    const Manifest::Version& engine)
{
    Result result;

    if (loaded)
    {
        result.errors.emplace_back("Plugins are already loaded; call UnloadAll() before Discover()");
        return result;
    }

    installed.clear();
    plugins.clear();

    // 1. La carpeta del proyecto
    std::error_code ec;
    const Kind rootKind = Classify(fs::status(root, ec), ec);
    if (rootKind == Kind::Error)
    {
        result.errors.push_back("Cannot access the project folder: " + ec.message());
        return result;
    }
    if (rootKind != Kind::Directory)
    {
        result.errors.emplace_back("The project folder does not exist or is not a directory");
        return result;
    }

    // 2. Plugins/ (que no exista no es un error: simplemente no hay plugins instalados)
    const fs::path pluginsDir = root / fs::path(kPluginsDirectory);
    std::vector<fs::path> folders;

    const Kind dirKind = Classify(fs::status(pluginsDir, ec), ec);
    if (dirKind == Kind::Error)
    {
        result.errors.push_back("Cannot access Plugins/: " + ec.message());
        return result;
    }
    if (dirKind != Kind::Missing && dirKind != Kind::Directory)
    {
        result.errors.emplace_back("Plugins exists but is not a directory");
        return result;
    }

    if (dirKind == Kind::Directory)
    {
        std::error_code iterEc;
        for (fs::directory_iterator it(pluginsDir, iterEc), end; !iterEc && it != end; it.increment(iterEc))
        {
            std::error_code entryEc;

            if (const Kind kind = Classify(it->symlink_status(entryEc), entryEc); kind == Kind::Directory)
                folders.push_back(it->path());
            else if (kind == Kind::Symlink)
                result.warnings.push_back("Ignored a link inside Plugins/: " + Display(it->path().filename()));
            else if (kind == Kind::Error)
                result.warnings.push_back("Cannot inspect an entry of Plugins/: " + entryEc.message());
        }

        if (iterEc)
        {
            result.errors.push_back("Cannot list Plugins/: " + iterEc.message());
            return result;
        }

        // El orden del disco no está garantizado: se ordena para que sea determinista
        std::ranges::sort(folders);
    }

    // 3. Leer el manifiesto de cada carpeta.
    // Un problema es error si el plugin está activo y solo aviso si no lo está.
    const std::set<std::string> enabledNames(enabled.begin(), enabled.end());
    std::set<std::string> broken; // activos cuyo manifiesto no se pudo leer

    const auto problem = [&](const std::string& name, const std::string& message)
    {
        if (enabledNames.contains(name))
        {
            result.errors.push_back(message);
            broken.insert(name);
        }
        else
        {
            result.warnings.push_back(message);
        }
    };

    struct Found
    {
        Manifest::Info info;
        fs::path folder;
    };
    std::vector<Found> found;

    for (const fs::path& folder : folders)
    {
        const std::string folderName = Display(folder.filename());
        const fs::path manifestPath = folder / fs::path(kManifestFile);

        const Kind manifestKind = Classify(fs::symlink_status(manifestPath, ec), ec);
        if (manifestKind == Kind::Missing)
        {
            // Una carpeta sin manifiesto no es un plugin; solo molesta si estaba activo
            problem(folderName, "Plugin folder '" + folderName + "' has no manifest.json");
            continue;
        }
        if (manifestKind == Kind::Error)
        {
            problem(folderName, "Cannot inspect the manifest of '" + folderName + "': " + ec.message());
            continue;
        }
        if (manifestKind != Kind::File)
        {
            problem(folderName, "The manifest of '" + folderName + "' is not a regular file");
            continue;
        }

        std::string text;
        if (std::string readError; !ReadSmallFile(manifestPath, text, readError))
        {
            problem(folderName, "Plugin '" + folderName + "': " + readError);
            continue;
        }

        const Manifest::ParseResult parsed = Manifest::Parse(text);
        if (!parsed.Ok())
        {
            for (const std::string& error : parsed.errors)
                problem(folderName, "Plugin '" + folderName + "': " + error);
            continue;
        }

        const Manifest::Info& info = parsed.info;
        if (folder.filename() != fs::path(info.name))
        {
            problem(enabledNames.contains(info.name) ? info.name : folderName,
                    "Plugin folder '" + folderName + "' does not match its manifest name '" + info.name + "'");
            continue;
        }

        found.push_back({.info = info, .folder = folder});
    }

    // 4. Todo lo que hay instalado (activo o no)
    std::set<std::string> installedNames;
    for (const auto& [info, folder] : found)
    {
        Installed item;
        item.info = info;
        item.folder = folder;
        item.enabled = enabledNames.contains(info.name);
        installed.push_back(std::move(item));
        installedNames.insert(info.name);
    }

    // 5. Un plugin activo tiene que estar instalado
    for (const std::string& name : enabledNames)
    {
        if (!installedNames.contains(name) && !broken.contains(name))
            result.errors.push_back("Plugin '" + name + "' is enabled but not installed in Plugins/ "
                                    "(disable it with 'origo plugin disable " + name + "')");
    }

    // 6. Solo los activos, en orden de carpeta (los índices de cada vector van en paralelo)
    std::vector<Manifest::Info> active;
    std::vector<fs::path> activeFolders;
    std::set<std::string> activeNames;
    for (const Installed& item : installed)
    {
        if (!item.enabled)
            continue;
        active.push_back(item.info);
        activeFolders.push_back(item.folder);
        activeNames.insert(item.info.name);
    }

    for (const Manifest::Info& info : active)
    {
        if (!Manifest::IsCompatibleWithEngine(info, engine))
            result.errors.push_back("Plugin '" + info.name + "' was built for engine " +
                                    Manifest::ToString(info.engine) + " but this is " +
                                    Manifest::ToString(engine));
    }

    // Dependencia que falta: se distingue "no instalada" de "instalada pero desactivada"
    bool missingDependency = false;
    for (const Manifest::Info& info : active)
    {
        for (const auto& [name, min] : info.dependencies)
        {
            if (activeNames.contains(name))
                continue;

            missingDependency = true;
            const bool isInstalled = installedNames.contains(name);
            result.errors.push_back("Plugin '" + info.name + "' requires '" + name + "', which is " +
                                    (isInstalled ? "installed but not enabled" : "not installed"));
        }
    }

    for (const std::string& conflict : Manifest::FindOverrideConflicts(active))
        result.errors.push_back("Override conflict: " + conflict);

    // 7. Orden de carga (si ya faltan dependencias, el aviso saldría duplicado)
    if (!missingDependency)
    {
        const auto [order, errors] = Manifest::ResolveLoadOrder(active);
        for (const std::string& error : errors)
            result.errors.push_back(error);

        // Con cualquier error no se crea ningún Plugin
        if (result.errors.empty())
        {
            for (const size_t index : order)
                plugins.push_back(std::make_unique<Plugin>(active[index], activeFolders[index]));
        }
    }

    return result;
}

PluginManager::Result PluginManager::LoadAll()
{
    Result result;

    if (loaded)
    {
        result.errors.emplace_back("Plugins are already loaded");
        return result;
    }

    for (const auto& plugin : plugins)
    {
        if (std::string error; !plugin->Load(error) || !plugin->Init(error))
        {
            result.errors.push_back(error);
            UnloadAll(); // todo o nada
            return result;
        }
    }

    loaded = true;
    return result;
}

void PluginManager::UnloadAll()
{
    for (auto it = plugins.rbegin(); it != plugins.rend(); ++it)
    {
        (*it)->Shutdown();
        (*it)->Unload();
    }

    plugins.clear();
    loaded = false;
}

const Plugin* PluginManager::Find(const std::string_view name) const
{
    for (const auto& plugin : plugins)
    {
        if (plugin->Info().name == name)
            return plugin.get();
    }

    return nullptr;
}