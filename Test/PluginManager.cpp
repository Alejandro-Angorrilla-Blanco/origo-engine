#include "Origo/Plugins/PluginManager.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <ios>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

static int g_fail = 0;

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

static const Manifest::Version kEngine{0, 1, 0};

// Carpeta temporal única que se borra al salir
struct TempDir
{
    fs::path path;

    TempDir()
    {
        std::error_code ec;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path(ec) / ("origo_pm_" + std::to_string(stamp));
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

static void WriteFile(const fs::path& file, const std::string& text)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary);
    out << text;
}

static void AddPlugin(const fs::path& root, const std::string& folder, const std::string& manifest)
{
    WriteFile(root / "Plugins" / folder / "manifest.json", manifest);
}

static std::string ManifestText(const std::string& name, const std::string& deps = "",
                                const std::string& overrides = "",
                                const std::string& engine = "0.1.0")
{
    std::string text = "{\"name\":\"" + name + "\",\"version\":\"1.0.0\",\"engine\":\"" + engine +
                       "\",\"library\":\"" + name + ".dll\"";
    if (!deps.empty())
        text += ",\"dependencies\":" + deps;
    if (!overrides.empty())
        text += ",\"overrides\":" + overrides;
    return text + "}";
}

static std::string DepOn(const std::string& name)
{
    return "[{\"name\":\"" + name + "\",\"min\":\"1.0.0\"}]";
}

static bool HasText(const std::vector<std::string>& lines, const std::string& needle)
{
    for (const std::string& line : lines)
    {
        if (line.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

// Si falla, imprime los errores para saber por qué
static bool OkOrDump(const PluginManager::Result& result)
{
    for (const std::string& error : result.errors)
        std::printf("  error: %s\n", error.c_str());
    return result.Ok();
}

static std::vector<std::string> LoadOrder(const PluginManager& pm)
{
    std::vector<std::string> names;
    for (const auto& plugin : pm.Plugins())
        names.push_back(plugin->Info().name);
    return names;
}

int main()
{
    // 1. Sin Plugins/: no es un error, simplemente no hay nada instalado
    {
        TempDir tmp;
        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {}, kEngine);
        CHECK(OkOrDump(r));
        CHECK(pm.InstalledPlugins().empty() && pm.Plugins().empty());
        CHECK(r.warnings.empty());
    }

    // 2. La carpeta del proyecto no existe, o es un archivo
    {
        TempDir tmp;
        PluginManager pm;
        CHECK(!pm.Discover(tmp.path / "nope", {}, kEngine).Ok());

        WriteFile(tmp.path / "file.txt", "x");
        CHECK(!pm.Discover(tmp.path / "file.txt", {}, kEngine).Ok());
    }

    // 3. Dos plugins activos
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a"));
        AddPlugin(tmp.path, "b", ManifestText("b"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a", "b"}, kEngine);
        CHECK(OkOrDump(r));
        CHECK(pm.Plugins().size() == 2);
        CHECK(pm.InstalledPlugins().size() == 2 &&
              pm.InstalledPlugins()[0].enabled && pm.InstalledPlugins()[1].enabled);
        CHECK(pm.Find("a") != nullptr);
        CHECK(pm.Find("zzz") == nullptr);
    }

    // 4. Instalado pero no activo: se lista, no se carga
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {}, kEngine);
        CHECK(OkOrDump(r));
        CHECK(pm.InstalledPlugins().size() == 1 && !pm.InstalledPlugins()[0].enabled);
        CHECK(pm.Plugins().empty());
    }

    // 5. Activo pero eliminado: error con el nombre, y no se carga nada
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a", "ghost"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "ghost"));
        CHECK(pm.Plugins().empty());
    }

    // 6. Orden por dependencias (la carpeta "a-app" va antes que "z-base" en disco)
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a-app", ManifestText("a-app", DepOn("z-base")));
        AddPlugin(tmp.path, "z-base", ManifestText("z-base"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a-app", "z-base"}, kEngine);
        CHECK(OkOrDump(r));
        CHECK((LoadOrder(pm) == std::vector<std::string>{"z-base", "a-app"}));

        // La dependencia está instalada pero no activada
        const auto r2 = pm.Discover(tmp.path, {"a-app"}, kEngine);
        CHECK(!r2.Ok());
        CHECK(HasText(r2.errors, "installed but not enabled"));
        CHECK(pm.Plugins().empty());
    }

    // 7. Dependencia que no está instalada
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a-app", ManifestText("a-app", DepOn("ghost")));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a-app"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "not installed"));
        CHECK(pm.Plugins().empty());
    }

    // 8. Ciclo de dependencias
    {
        TempDir tmp;
        AddPlugin(tmp.path, "x", ManifestText("x", DepOn("y")));
        AddPlugin(tmp.path, "y", ManifestText("y", DepOn("x")));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"x", "y"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "Ciclo"));
        CHECK(pm.Plugins().empty());
    }

    // 9. Manifiesto roto: aviso si está desactivado, error si está activo
    {
        TempDir tmp;
        AddPlugin(tmp.path, "bad", "{ not json");

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {}, kEngine);
        CHECK(OkOrDump(r));
        CHECK(!r.warnings.empty());
        CHECK(pm.InstalledPlugins().empty());

        CHECK(!pm.Discover(tmp.path, {"bad"}, kEngine).Ok());
    }

    // 10. El nombre del manifiesto debe coincidir con el de la carpeta
    {
        TempDir tmp;
        AddPlugin(tmp.path, "x", ManifestText("y"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"y"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "does not match"));

        const auto r2 = pm.Discover(tmp.path, {}, kEngine); // desactivado: solo aviso
        CHECK(OkOrDump(r2));
        CHECK(HasText(r2.warnings, "does not match"));
    }

    // 11. Plugin hecho para otro motor
    {
        TempDir tmp;
        AddPlugin(tmp.path, "e", ManifestText("e", "", "", "2.0.0"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"e"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "was built for engine"));
        CHECK(pm.Plugins().empty());
    }

    // 12. Dos plugins activos sustituyen lo mismo
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a", "", "[\"system:Physics\"]"));
        AddPlugin(tmp.path, "b", ManifestText("b", "", "[\"system:Physics\"]"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a", "b"}, kEngine);
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "Override conflict"));
        CHECK(pm.Plugins().empty());

        CHECK(OkOrDump(pm.Discover(tmp.path, {"a"}, kEngine))); // solo uno activo: sin conflicto
    }

    // 13. Carpeta sin manifiesto, y archivos sueltos dentro de Plugins/
    {
        TempDir tmp;
        std::error_code ec;
        fs::create_directories(tmp.path / "Plugins" / "empty", ec);
        WriteFile(tmp.path / "Plugins" / "readme.txt", "hola");
        AddPlugin(tmp.path, "a", ManifestText("a"));

        PluginManager pm;
        const auto r = pm.Discover(tmp.path, {"a"}, kEngine);
        CHECK(OkOrDump(r));
        CHECK(!r.warnings.empty());                 // "empty" no tiene manifiesto
        CHECK(pm.InstalledPlugins().size() == 1);   // readme.txt se ignora

        CHECK(!pm.Discover(tmp.path, {"empty"}, kEngine).Ok()); // activo y sin manifiesto
    }

    // 14. Discover vuelve a empezar de cero cada vez
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a"));

        PluginManager pm;
        CHECK(OkOrDump(pm.Discover(tmp.path, {"a"}, kEngine)));
        CHECK(pm.Plugins().size() == 1);
        CHECK(OkOrDump(pm.Discover(tmp.path, {}, kEngine)));
        CHECK(pm.Plugins().empty());
    }

    // 15. LoadAll sin DLL: falla limpio y no queda nada a medias
    {
        TempDir tmp;
        AddPlugin(tmp.path, "a", ManifestText("a"));

        PluginManager pm;
        CHECK(OkOrDump(pm.Discover(tmp.path, {"a"}, kEngine)));

        const auto r = pm.LoadAll();
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "not found"));
        CHECK(pm.Plugins().empty());
        CHECK(!pm.IsLoaded());
    }

    // 16. Ciclo de vida del manager sin plugins
    {
        TempDir tmp;
        PluginManager pm;
        CHECK(OkOrDump(pm.Discover(tmp.path, {}, kEngine)));
        CHECK(OkOrDump(pm.LoadAll()));
        CHECK(pm.IsLoaded());

        const auto r = pm.Discover(tmp.path, {}, kEngine);   // con todo cargado, no se permite
        CHECK(!r.Ok());
        CHECK(HasText(r.errors, "already loaded"));

        pm.UnloadAll();
        CHECK(!pm.IsLoaded());
        CHECK(OkOrDump(pm.Discover(tmp.path, {}, kEngine)));
    }

    if (g_fail == 0)
        std::puts("PASS: PluginManager");
    return g_fail == 0 ? 0 : 1;
}