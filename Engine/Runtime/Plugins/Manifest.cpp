#include "Origo/Plugins/Manifest.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

using json = nlohmann::json;
namespace Manifest
{
    namespace
    {
        constexpr size_t kMaxManifestBytes = 64 * 1024;
        constexpr size_t kMaxNameLength = 64;
        constexpr size_t kMaxPathLength = 260;
        constexpr size_t kMaxEntries = 256;

        // Lee un campo opcional de tipo string; devuelve false si no es string.
        bool ReadString(const json& j, const char* key, std::string& out, std::vector<std::string>& errors, bool required)
        {
            auto it = j.find(key);
            if (it == j.end())
            {
                if (required)
                    errors.push_back(std::string("Field '") + key + "' is missing in manifest");
                return false;
            }
            if (!it->is_string())
            {
                errors.push_back(std::string("Field '") + key + "' must be a string");
                return false;
            }
            out = it->get<std::string>();
            return true;
        }

        // Parsea una versión y añade error si no es válida.
        void ReadVersion(const json& j, const char* key, Version& out, std::vector<std::string>& errors, bool required)
        {
            std::string text;
            if (!ReadString(j, key, text, errors, required))
                return;
            if (!ParseVersion(text, out))
                errors.push_back(std::string("Invalid version in '") + key + "': " + text);
        }

        // Un typo en una clave no debe ignorarse en silencio.
        void CheckKeys(const json& j, std::initializer_list<const char*> known,
                       const std::string& where, std::vector<std::string>& errors)
        {
            for (auto it = j.begin(); it != j.end(); ++it)
            {
                bool ok = false;
                for (const char* key : known)
                {
                    if (it.key() == key)
                    {
                        ok = true;
                        break;
                    }
                }
                if (!ok)
                    errors.push_back(where + ": unknown field '" + it.key() + "'");
            }
        }

        // Entero >= 0 sin espacios ni basura al final ("12x" -> false)
        bool ParsePart(const std::string_view text, int& out)
        {
            if (text.empty())
                return false;

            int value = 0;
            const char* first = text.data();
            const char* last = first + text.size();

            if (const auto [ptr, ec] = std::from_chars(first, last, value); ec != std::errc{} || ptr != last || value < 0)
                return false;

            out = value;
            return true;
        }

        bool IsNameChar(const char c)
        {
            return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
        }

        bool IsValidName(const std::string& name)
        {
            return !name.empty() && name.size() <= kMaxNameLength &&
                   std::ranges::all_of(name, IsNameChar);
        }

        // Ruta relativa con '/', sin "..", sin rutas absolutas, sin unidades (C:), sin '\'.
        bool IsSafeRelativePath(const std::string_view path)
        {
            if (path.empty() || path.size() > kMaxPathLength)
                return false;

            for (const char c : path)
            {
                const auto u = static_cast<unsigned char>(c);
                if (u < 0x20 || u == 0x7F || c == '\\' || c == ':' || c == '*' ||
                    c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                    return false;
            }

            size_t start = 0;
            while (start <= path.size())
            {
                size_t end = path.find('/', start);
                if (end == std::string_view::npos)
                    end = path.size();

                const std::string_view part = path.substr(start, end - start);
                if (part.empty() || part == "." || part == ".." ||
                    part.back() == '.' || part.back() == ' ')
                    return false;

                start = end + 1;
            }

            return true;
        }

        // "system:Nombre" o "file:ruta/relativa"
        bool IsValidOverride(const std::string& text)
        {
            const size_t colon = text.find(':');
            if (colon == std::string::npos || colon == 0 || colon + 1 >= text.size())
                return false;

            const std::string_view view(text);
            const std::string_view type = view.substr(0, colon);
            const std::string_view target = view.substr(colon + 1);

            if (type == "file")
                return IsSafeRelativePath(target);

            if (type == "system")
            {
                return std::ranges::all_of(target, [](const char c)
                {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '_' || c == ':' ||
                           c == '.' || c == '-';
                });
            }

            return false;
        }
    }

    // Exactamente "major.minor.patch". `out` solo se modifica si todo es válido.
    bool ParseVersion(const std::string_view text, Version& out)
    {
        const size_t dot1 = text.find('.');
        if (dot1 == std::string_view::npos)
            return false;

        const size_t dot2 = text.find('.', dot1 + 1);
        if (dot2 == std::string_view::npos)
            return false;

        Version result;
        if (!ParsePart(text.substr(0, dot1), result.major) ||
            !ParsePart(text.substr(dot1 + 1, dot2 - dot1 - 1), result.minor) ||
            !ParsePart(text.substr(dot2 + 1), result.patch))
            return false;

        out = result;
        return true;
    }

    std::string ToString(const Version& v)
    {
        std::stringstream ss;
        ss << v.major << "." << v.minor << "." << v.patch;
        return ss.str();
    }

    // Un manifiesto
    ParseResult Parse(std::string_view text)
    {
        ParseResult r;

        if (text.size() > kMaxManifestBytes)
        {
            r.errors.emplace_back("Manifest is too large (max 64 KiB)");
            return r;
        }

        json j;
        try
        {
            j = json::parse(text);
        }
        catch (const json::parse_error& e)
        {
            r.errors.push_back(std::string("JSON syntax error: ") + e.what());
            return r;
        }

        if (!j.is_object())
        {
            r.errors.emplace_back("Manifest root must be a JSON object");
            return r;
        }

        CheckKeys(j, {"name", "library", "version", "engine", "dependencies", "overrides", "description"},
                  "manifest", r.errors);

        ReadString(j, "name", r.info.name, r.errors, true);
        ReadString(j, "library", r.info.library, r.errors, true);
        ReadVersion(j, "version", r.info.version, r.errors, false);
        ReadVersion(j, "engine", r.info.engine, r.errors, true);

        // Dependencias (opcional)
        if (auto it = j.find("dependencies"); it != j.end())
        {
            if (!it->is_array())
            {
                r.errors.emplace_back("'dependencies' must be an array");
            }
            else if (it->size() > kMaxEntries)
            {
                r.errors.emplace_back("Too many dependencies (max 256)");
            }
            else
            {
                for (const auto& d : *it)
                {
                    Dependency dep;
                    if (!d.is_object())
                    {
                        r.errors.emplace_back("Each dependency must be an object");
                        continue;
                    }
                    CheckKeys(d, {"name", "min"}, "dependency", r.errors);
                    ReadString(d, "name", dep.name, r.errors, true);
                    ReadVersion(d, "min", dep.min, r.errors, false);
                    r.info.dependencies.push_back(std::move(dep));
                }
            }
        }

        // Overrides (opcional)
        if (auto it = j.find("overrides"); it != j.end())
        {
            if (!it->is_array())
            {
                r.errors.emplace_back("'overrides' must be an array of strings");
            }
            else if (it->size() > kMaxEntries)
            {
                r.errors.emplace_back("Too many overrides (max 256)");
            }
            else
            {
                for (const auto& o : *it)
                {
                    if (o.is_string())
                        r.info.overrides.push_back(o.get<std::string>());
                    else
                        r.errors.emplace_back("Each override must be a string");
                }
            }
        }

        // Validación semántica solo si la sintaxis está bien
        if (r.errors.empty())
            r.errors = Validate(r.info);

        return r;
    }

    std::vector<std::string> Validate(const Info& info)
    {
        std::vector<std::string> errors;

        if (info.name.empty())
            errors.emplace_back("Name is not defined in manifest");
        else if (!IsValidName(info.name))
            errors.push_back("Name '" + info.name + "' must match [a-z0-9_-] and be at most 64 characters");

        if (info.library.empty())
            errors.emplace_back("Library is not defined in manifest");
        else if (!IsSafeRelativePath(info.library))
            errors.push_back("Library '" + info.library +
                             "' must be a relative path inside the plugin folder (no '..', no absolute paths)");

        for (const auto& dep : info.dependencies)
        {
            if (dep.name.empty())
                errors.push_back("Dependency without name in '" + info.name + "'");
            else if (!IsValidName(dep.name))
                errors.push_back("Dependency name '" + dep.name + "' must match [a-z0-9_-]");
            if (dep.name == info.name)
                errors.push_back("Plugin '" + info.name + "' depends on itself");
        }

        for (const auto& o : info.overrides)
        {
            if (!IsValidOverride(o))
                errors.push_back("Invalid override '" + o +
                                 "', expected 'system:Name' or 'file:relative/path'");
        }

        return errors;
    }

    // Mismo major y el plugin no pide un motor más nuevo que el actual
    bool IsCompatibleWithEngine(const Info& info, const Version& engine)
    {
        return info.engine.major == engine.major && info.engine <= engine;
    }

    // Un conjunto de manifiestos. Si hay errores, `order` queda vacío.
    OrderResult ResolveLoadOrder(const std::vector<Info>& all)
    {
        OrderResult result;
        const size_t n = all.size();

        // 1. Índice por nombre; los duplicados son error
        std::unordered_map<std::string, size_t> indexByName;
        for (size_t i = 0; i < n; ++i)
        {
            auto [it, inserted] = indexByName.emplace(all[i].name, i);
            if (!inserted)
                result.errors.push_back("Nombre duplicado: '" + all[i].name + "'");
        }

        if (!result.errors.empty())
            return result;

        // 2. Grafo: dependents[j] = manifiestos que necesitan a j
        std::vector<std::vector<size_t>> dependents(n);
        std::vector<size_t> pending(n, 0);      // dependencias aún no cargadas

        for (size_t i = 0; i < n; ++i)
        {
            for (const Dependency& dep : all[i].dependencies)
            {
                auto it = indexByName.find(dep.name);
                if (it == indexByName.end())
                {
                    result.errors.push_back(all[i].name + " requiere '" + dep.name +
                                            "', que no está presente");
                    continue;
                }

                const size_t j = it->second;
                if (all[j].version < dep.min)
                {
                    result.errors.push_back(all[i].name + " requiere " + dep.name + " >= " +
                                            ToString(dep.min) + ", pero hay " +
                                            ToString(all[j].version));
                    continue;
                }

                dependents[j].push_back(i);
                ++pending[i];
            }
        }

        // 3. Kahn: un std::set da un orden determinista (primero el índice menor)
        std::set<size_t> ready;
        for (size_t i = 0; i < n; ++i)
            if (pending[i] == 0)
                ready.insert(i);

        while (!ready.empty())
        {
            const size_t i = *ready.begin();
            ready.erase(ready.begin());
            result.order.push_back(i);

            for (size_t k : dependents[i])
                if (--pending[k] == 0)
                    ready.insert(k);
        }

        // 4. Lo que queda con pendientes está bloqueado por un ciclo
        if (result.order.size() < n)
        {
            std::string names;
            for (size_t i = 0; i < n; ++i)
            {
                if (pending[i] > 0)
                {
                    if (!names.empty()) names += ", ";
                    names += all[i].name;
                }
            }
            result.errors.push_back("Ciclo de dependencias (afecta a: " + names + ")");
        }

        if (!result.errors.empty())
            result.order.clear();

        return result;
    }

    std::vector<std::string> FindOverrideConflicts(const std::vector<Info>& all)
    {
        // Override -> conjunto de manifiestos que lo reclaman
        // (std::set evita contar dos veces un override repetido dentro del mismo manifiesto)
        std::map<std::string, std::set<std::string>> owners;

        for (const Info& info : all)
            for (const std::string& ov : info.overrides)
                owners[ov].insert(info.name);

        std::vector<std::string> conflicts;
        for (const auto& [target, names] : owners)
        {
            if (names.size() > 1)
            {
                std::string list;
                for (const std::string& name : names)
                {
                    if (!list.empty()) list += ", ";
                    list += name;
                }
                std::string conflictMsg;
                conflictMsg.append("'").append(target).append("' sobrescrito por: ").append(list);
                conflicts.push_back(std::move(conflictMsg));
            }
        }

        return conflicts;
    }

}