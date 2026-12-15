#include "Origo/Plugins/Plugin.h"

#include <cstdio>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

static int g_fail = 0;

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

namespace
{
    struct TempDir
    {
        fs::path path;

        TempDir()
        {
            std::error_code ec;
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            path = fs::temp_directory_path(ec) / ("origo_plugin_" + std::to_string(stamp));
            fs::create_directories(path, ec);
        }

        ~TempDir()
        {
            std::error_code ec;
            fs::remove_all(path, ec);
        }

        TempDir(const TempDir&) = delete;
        TempDir& operator=(const TempDir&) = delete;
    };

    // La DLL deja sus marcas en el directorio actual: se cambia a la carpeta temporal
    // y se restaura al salir (antes de que TempDir intente borrarla).
    struct CwdGuard
    {
        fs::path old;

        explicit CwdGuard(const fs::path& to)
        {
            std::error_code ec;
            old = fs::current_path(ec);
            fs::current_path(to, ec);
        }

        ~CwdGuard()
        {
            std::error_code ec;
            fs::current_path(old, ec);
        }

        CwdGuard(const CwdGuard&) = delete;
        CwdGuard& operator=(const CwdGuard&) = delete;
    };
}

static std::string Utf8(const fs::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

static Manifest::Info MakeInfo(const std::string& library)
{
    Manifest::Info info;
    info.name = "test-plugin";
    info.library = library;
    return info;
}

static bool Has(const std::string& text, const std::string& needle)
{
    return text.find(needle) != std::string::npos;
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::puts("usage: Plugin <path to the TestPlugin library>");
        return 1;
    }

    std::error_code ec;
    const fs::path library = fs::absolute(argv[1], ec);
    if (!fs::is_regular_file(library, ec))
    {
        std::puts("FAIL: TestPlugin library not found");
        return 1;
    }

    // Plugins/plugin-a/<dll>, y otra copia fuera de esa carpeta para probar el escape
    TempDir tmp;
    const fs::path pluginDir = tmp.path / "plugin-a";
    const std::string fileName = Utf8(library.filename());
    fs::create_directories(pluginDir / "adir", ec);
    fs::copy_file(library, pluginDir / fileName, fs::copy_options::overwrite_existing, ec);
    fs::copy_file(library, tmp.path / "outside.dll", fs::copy_options::overwrite_existing, ec);

    CwdGuard cwd(tmp.path);

    const fs::path loadedMarker = tmp.path / "origo_testplugin_loaded.marker";
    const fs::path unloadedMarker = tmp.path / "origo_testplugin_unloaded.marker";

    const auto exists = [](const fs::path& path)
    {
        std::error_code e;
        return fs::exists(path, e);
    };
    const auto clearMarkers = [&]()
    {
        std::error_code e;
        fs::remove(loadedMarker, e);
        fs::remove(unloadedMarker, e);
    };

    // 1. Ciclo de vida completo y operaciones repetidas
    clearMarkers();
    {
        Plugin plugin(MakeInfo(fileName), pluginDir);
        std::string error;

        CHECK(plugin.GetState() == Plugin::State::Discovered);
        CHECK(plugin.Info().name == "test-plugin");
        CHECK(!exists(loadedMarker));

        CHECK(!plugin.Init(error)); // Init antes de Load
        CHECK(!error.empty());
        CHECK(plugin.GetState() == Plugin::State::Discovered);

        CHECK(plugin.Load(error));
        CHECK(plugin.GetState() == Plugin::State::Loaded);
        CHECK(exists(loadedMarker)); // la DLL ejecutó su inicializador estático

        std::string again;
        CHECK(!plugin.Load(again)); // cargar dos veces
        CHECK(!again.empty());
        CHECK(plugin.GetState() == Plugin::State::Loaded);

        CHECK(plugin.Init(error));
        CHECK(plugin.GetState() == Plugin::State::Initialized);
        CHECK(!plugin.Init(again)); // Init dos veces

        plugin.Shutdown();
        CHECK(plugin.GetState() == Plugin::State::ShutDown);
        plugin.Shutdown(); // idempotente
        CHECK(plugin.GetState() == Plugin::State::ShutDown);
        CHECK(!exists(unloadedMarker)); // todavía cargada

        plugin.Unload();
        CHECK(exists(unloadedMarker)); // la DLL ejecutó su destructor
        plugin.Unload();               // idempotente
    }

    // 2. Si se destruye sin llamar a Shutdown/Unload, el destructor lo hace
    clearMarkers();
    {
        Plugin plugin(MakeInfo(fileName), pluginDir);
        std::string error;
        CHECK(plugin.Load(error) && plugin.Init(error));
        CHECK(exists(loadedMarker));
        CHECK(!exists(unloadedMarker));
    }
    CHECK(exists(unloadedMarker));

    // 3. Una library que apunta fuera de la carpeta se rechaza SIN cargar la DLL
    clearMarkers();
    {
        std::string error;

        Plugin relative(MakeInfo("../outside.dll"), pluginDir);
        CHECK(!relative.Load(error));
        CHECK(Has(error, "outside"));
        CHECK(relative.GetState() == Plugin::State::Discovered);

        Plugin absolute(MakeInfo(Utf8(tmp.path / "outside.dll")), pluginDir);
        error.clear();
        CHECK(!absolute.Load(error));
        CHECK(Has(error, "outside"));

        CHECK(!exists(loadedMarker)); // el código de la DLL nunca llegó a ejecutarse
    }

    // 4. Archivo que no existe, directorio en lugar de archivo, carpeta inexistente
    {
        std::string error;

        Plugin missing(MakeInfo("missing.dll"), pluginDir);
        CHECK(!missing.Load(error));
        CHECK(Has(error, "not found"));

        Plugin directory(MakeInfo("adir"), pluginDir);
        error.clear();
        CHECK(!directory.Load(error));
        CHECK(Has(error, "not found"));

        Plugin noFolder(MakeInfo(fileName), tmp.path / "nope");
        error.clear();
        CHECK(!noFolder.Load(error));
        CHECK(!error.empty());
    }

    if (g_fail == 0)
        std::puts("PASS: Plugin");
    return g_fail == 0 ? 0 : 1;
}