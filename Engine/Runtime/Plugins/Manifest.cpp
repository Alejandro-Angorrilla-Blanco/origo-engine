#include "Origo/Plugins/Manifest.h"

#include <charconv>
#include <cstddef>
#include <sstream>
#include <system_error>

namespace
{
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
}

// Exactamente "major.minor.patch". `out` solo se modifica si todo es válido.
bool Manifest::ParseVersion(const std::string_view text, Version& out)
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
int Manifest::Compare(const Version& a, const Version& b)
{
    if (a.major > b.major)
        return 1;
    if (a.major < b.major)
        return -1;
    // a.major == b.major
    if (a.minor > b.minor)
        return 1;
    if (a.minor < b.minor)
        return -1;
    // a.major == b.major && a.minor == b.minor
    if (a.patch > b.patch)
        return 1;
    if (a.patch < b.patch)
        return -1;
    return 0;
}
std::string Manifest::ToString(const Version& v)
{
    std::stringstream ss;
    ss << v.major << "." << v.minor << "." << v.patch;
    return ss.str();
}

// Un manifiesto
Manifest::ParseResult Manifest::Parse(std::string_view text)
{
    // Todo: Pensar en como va ha ser el manifiesto
}        // sintaxis + Validate
std::vector<std::string> Manifest::Validate(const Info& info)
{
    // [a-z0-9_-], se usa como nombre de carpeta


}
bool Manifest::IsCompatibleWithEngine(const Info& info, const Version& engine)
{

}

// Un conjunto de manifiestos
Manifest::OrderResult Manifest::ResolveLoadOrder(const std::vector<Info>& all)
{

}
std::vector<std::string> Manifest::FindOverrideConflicts(const std::vector<Info>& all)
{

}