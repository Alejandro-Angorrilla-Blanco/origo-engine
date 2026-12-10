#ifndef ORIGO_PLUGIN_H
#define ORIGO_PLUGIN_H

#include "Manifest.h"

#include <filesystem>
#include <memory>
#include <string>

class Plugin
{
public:
    enum class State { Discovered, Loaded, Initialized, ShutDown };

    Plugin(Manifest::Info info, std::filesystem::path folder);
    ~Plugin(); // Shutdown() + Unload(); definido en el .cpp (pimpl)

    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;
    Plugin(Plugin&&) = delete;
    Plugin& operator=(Plugin&&) = delete;

    bool Load(std::string& error);   // abre la DLL
    bool Init(std::string& error);   // solo si Loaded
    void Shutdown();                 // idempotente
    void Unload();                   // idempotente; exige Shutdown antes

    [[nodiscard]] const Manifest::Info& Info() const { return info; }
    [[nodiscard]] const std::filesystem::path& Folder() const { return folder; }
    [[nodiscard]] State GetState() const { return state; }

private:
    struct Impl; // aquí vive el handle de la DLL; el header no incluye windows.h

    Manifest::Info info;
    std::filesystem::path folder;
    State state = State::Discovered;
    std::unique_ptr<Impl> impl;
};

class PluginManager
{
    public:
    PluginManager();
    ~PluginManager();
    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;
    PluginManager(PluginManager&&) = delete;
    PluginManager& operator=(PluginManager&&) = delete;
    private:
    std::vector<std::unique_ptr<Plugin>> plugins;
};

#endif // ORIGO_PLUGIN_H