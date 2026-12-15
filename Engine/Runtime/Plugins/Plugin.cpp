#include "Origo/Plugins/Plugin.h"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <dlfcn.h>
#endif

namespace fs = std::filesystem;

struct Plugin::Impl
{
#if defined(_WIN32)
    HMODULE handle = nullptr;
#else
    void* handle = nullptr;
#endif
};

namespace
{
    // true si `path` está estrictamente dentro de `base` (ambos ya canónicos)
    bool IsInside(const fs::path& base, const fs::path& path)
    {
        const auto [baseEnd, pathIt] = std::mismatch(base.begin(), base.end(),
                                                      path.begin(), path.end());
        return baseEnd == base.end() && pathIt != path.end();
    }
}

Plugin::Plugin(Manifest::Info infoIn, fs::path folderIn)
    : info(std::move(infoIn))
    , folder(std::move(folderIn))
    , impl(std::make_unique<Impl>())
{
}

Plugin::~Plugin()
{
    Unload(); // llama antes a Shutdown()
}

bool Plugin::Load(std::string& error)
{
    if (state != State::Discovered)
    {
        error = "Plugin '" + info.name + "' is already loaded or shut down";
        return false;
    }

    // Sin excepciones: todas las llamadas de filesystem usan error_code
    std::error_code ec;

    fs::path base = fs::weakly_canonical(folder, ec);
    if (ec)
    {
        error = "Plugin folder of '" + info.name + "' is not valid";
        return false;
    }
    if (base.filename().empty())
        base = base.parent_path(); // quita la barra final

    // Resuelve symlinks y ".." antes de comprobar: si acaba fuera de la carpeta, se rechaza
    const fs::path target = fs::weakly_canonical(base / info.library, ec);
    if (ec || !IsInside(base, target))
    {
        error = "Library of '" + info.name + "' resolves outside its plugin folder";
        return false;
    }

    if (!fs::is_regular_file(target, ec))
    {
        error = "Library file of '" + info.name + "' was not found";
        return false;
    }

    // Aquí se ejecutan los inicializadores estáticos de la DLL (el auto-registro)
#if defined(_WIN32)
    // Solo busca dependencias en la carpeta de la DLL y en las del sistema
    impl->handle = LoadLibraryExW(target.c_str(), nullptr,
                                  LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!impl->handle)
    {
        error = "LoadLibrary failed for plugin '" + info.name + "' (error " +
                std::to_string(GetLastError()) + ")";
        return false;
    }
#else
    impl->handle = dlopen(target.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!impl->handle)
    {
        const char* message = dlerror();
        error = "dlopen failed for plugin '" + info.name + "': " +
                (message ? message : "unknown error");
        return false;
    }
#endif

    state = State::Loaded;
    return true;
}

// De momento solo cambia de estado: aún no hemos definido qué código propio ejecuta un plugin
bool Plugin::Init(std::string& error)
{
    if (state != State::Loaded)
    {
        error = "Plugin '" + info.name + "' must be loaded before Init";
        return false;
    }

    state = State::Initialized;
    return true;
}

void Plugin::Shutdown()
{
    if (state != State::Initialized)
        return;

    state = State::ShutDown;
}

void Plugin::Unload()
{
    Shutdown(); // por seguridad: nunca se descarga un plugin que sigue inicializado

    if (!impl || !impl->handle)
        return;

#if defined(_WIN32)
    FreeLibrary(impl->handle);
#else
    dlclose(impl->handle);
#endif

    impl->handle = nullptr;
    state = State::ShutDown;
}

