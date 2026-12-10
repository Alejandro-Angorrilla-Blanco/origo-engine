#ifndef ORIGO_REFLECTION_H
#define ORIGO_REFLECTION_H

#include "ECS.h"

#include <charconv>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace detail
{
    template<typename V>
    inline constexpr bool kReflectable =
        std::is_same_v<V, std::string> || std::is_same_v<V, bool> ||
        std::is_same_v<V, int> || std::is_same_v<V, float> || std::is_same_v<V, double>;

    template<typename V>
    std::string ToStr(const V& v)
    {
        if constexpr (std::is_same_v<V, std::string>) return v;
        else if constexpr (std::is_same_v<V, bool>)   return v ? "true" : "false";
        else                                          return std::to_string(v);
    }

    template<typename V>
    bool FromStr(const std::string& s, V& out)
    {
        if constexpr (std::is_same_v<V, std::string>)
        {
            out = s;
            return true;
        }
        else if constexpr (std::is_same_v<V, bool>)
        {
            if (s == "true")  { out = true;  return true; }
            if (s == "false") { out = false; return true; }
            return false;
        }
        else
        {
            V tmp{};
            const char* first = s.data();
            const char* last = s.data() + s.size();
            auto [p, ec] = std::from_chars(first, last, tmp);
            if (ec != std::errc{} || p != last)
                return false;
            out = tmp;
            return true;
        }
    }
}

struct PropertyInfo
{
    std::string name;
    std::function<std::string(const Component&)> get;
    std::function<bool(Component&, const std::string&)> set;
};

struct TypeInfo
{
    std::string name;
    std::function<std::unique_ptr<Component>()> create;
    std::vector<PropertyInfo> properties;
};

// Un único registro, creado por el motor y pasado a las DLL.
class TypeRegistry
{
public:
    template<typename T>
    void Add(std::string name)
    {
        static_assert(std::is_base_of_v<Component, T>);
        static_assert(std::is_default_constructible_v<T>);

        TypeInfo& info = types[name];
        info.name = std::move(name);
        info.create = [] { return std::make_unique<T>(); };
    }

    // Solo miembros públicos de tipo int, float, double, bool o std::string.
    // false si el tipo no está registrado.
    template<typename T, typename V>
    bool Prop(const std::string& type, std::string name, V T::* member)
    {
        static_assert(detail::kReflectable<V>,
                      "Tipo de propiedad no soportado (int, float, double, bool, std::string)");

        auto it = types.find(type);
        if (it == types.end())
            return false;

        it->second.properties.push_back({
            std::move(name),
            [member](const Component& c)
            {
                return detail::ToStr(static_cast<const T&>(c).*member);
            },
            [member](Component& c, const std::string& s)
            {
                return detail::FromStr(s, static_cast<T&>(c).*member);
            }
        });
        return true;
    }

    [[nodiscard]] const TypeInfo* Find(const std::string& name) const
    {
        auto it = types.find(name);
        return it == types.end() ? nullptr : &it->second;
    }

    // nullptr si el tipo no existe (XML desconocido no debe crashear)
    [[nodiscard]] std::unique_ptr<Component> Create(const std::string& name) const
    {
        const TypeInfo* info = Find(name);
        return info ? info->create() : nullptr;
    }

private:
    std::unordered_map<std::string, TypeInfo> types;
};

#endif // ORIGO_REFLECTION_H