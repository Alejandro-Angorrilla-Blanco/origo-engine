#ifndef ORIGO_MANIFEST_H
#define ORIGO_MANIFEST_H

#include <compare>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Manifest
{
    struct Version
    {
        int major = 0;
        int minor = 0;
        int patch = 0;

        // Genera <, <=, >, >=, == y != comparando major, minor y patch por orden
        auto operator<=>(const Version&) const = default;
    };

    struct Dependency
    {
        std::string name;
        Version min;
    };

    // Lo que dice el archivo. Sin punteros ni estado.
    struct Info
    {
        std::string name;                       // [a-z0-9_-], se usa como nombre de carpeta
        Version version;
        Version engine;                         // versión del motor para la que se compiló
        std::string library;                    // DLL relativa a la carpeta del plugin
        std::vector<Dependency> dependencies;
        std::vector<std::string> overrides;     // "system:Physics", "file:Shaders/default.glsl"
    };

    struct ParseResult
    {
        Info info;
        std::vector<std::string> errors;
        [[nodiscard]] bool Ok() const { return errors.empty(); }
    };

    struct OrderResult
    {
        std::vector<size_t> order;              // índices de la entrada, en orden de carga; vacío si hay errores
        std::vector<std::string> errors;        // falta dependencia, versión baja, ciclo
        [[nodiscard]] bool Ok() const { return errors.empty(); }
    };

    // Versiones
    bool ParseVersion(std::string_view text, Version& out);
    std::string ToString(const Version& v);

    // Un manifiesto
    ParseResult Parse(std::string_view text);        // sintaxis + Validate
    std::vector<std::string> Validate(const Info& info);
    bool IsCompatibleWithEngine(const Info& info, const Version& engine);

    // Un conjunto de manifiestos
    OrderResult ResolveLoadOrder(const std::vector<Info>& all);
    std::vector<std::string> FindOverrideConflicts(const std::vector<Info>& all);
}

#endif // ORIGO_MANIFEST_H