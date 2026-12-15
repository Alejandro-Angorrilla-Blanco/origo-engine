#ifndef ORIGO_PLUGIN_MANAGER_H
#define ORIGO_PLUGIN_MANAGER_H

#include "Manifest.h"
#include "Plugin.h"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class PluginManager
{
public:
    struct Result
    {
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        [[nodiscard]] bool Ok() const { return errors.empty(); }
    };

    // Un plugin que existe en disco, esté o no activo
    struct Installed
    {
        Manifest::Info info;
        std::filesystem::path folder;
        bool enabled = false;
    };

    static constexpr std::string_view kPluginsDirectory = "Plugins";
    static constexpr std::string_view kManifestFile = "manifest.json";

    PluginManager();
    ~PluginManager(); // UnloadAll(): Shutdown + Unload en orden inverso

    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;
    PluginManager(PluginManager&&) = delete;
    PluginManager& operator=(PluginManager&&) = delete;

    // Fase 1: solo lee el disco, no ejecuta código de ningún plugin.
    // Escanea <root>/Plugins/*/manifest.json y rellena InstalledPlugins().
    // Sobre los de `enabled` comprueba (error si falla): que existan y su manifiesto
    // sea válido, que el nombre coincida con el de la carpeta, que la versión del motor
    // sea compatible, dependencias presentes y activas, sin ciclos ni overrides en conflicto.
    // Si hay errores, Plugins() queda vacío. Falla si ya hay plugins cargados.
    [[nodiscard]] Result Discover(const std::filesystem::path& root,
                                  const std::vector<std::string>& enabled,
                                  const Manifest::Version& engine);

    // Fase 2: Load + Init de los activos en orden de dependencias.
    // Todo o nada: si uno falla, descarga los ya cargados y vacía Plugins()
    // (hay que volver a llamar a Discover).
    [[nodiscard]] Result LoadAll();

    // Shutdown + Unload en orden inverso al de carga y vacía Plugins(). Idempotente.
    // Antes hay que destruir las escenas: ningún componente de una DLL puede seguir vivo.
    void UnloadAll();

    [[nodiscard]] bool IsLoaded() const { return loaded; }
    [[nodiscard]] const Plugin* Find(std::string_view name) const;

    // Todo lo que hay en disco, para listarlo
    [[nodiscard]] const std::vector<Installed>& InstalledPlugins() const { return installed; }

    // Solo los activos, en orden de carga
    [[nodiscard]] const std::vector<std::unique_ptr<Plugin>>& Plugins() const { return plugins; }

private:
    std::vector<Installed> installed;
    std::vector<std::unique_ptr<Plugin>> plugins;
    bool loaded = false;
};

#endif // ORIGO_PLUGIN_MANAGER_H