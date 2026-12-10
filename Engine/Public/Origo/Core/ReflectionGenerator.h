#ifndef ORIGO_REFLECTION_GENERATOR_H
#define ORIGO_REFLECTION_GENERATOR_H

#include <set>
#include <string>
#include <utility>
#include <vector>

struct SourceFile
{
    std::string includePath; // como se incluye: "Game/Player.h"
    std::string text;
};

struct GeneratorResult
{
    std::string code;                 // vacío si hay errores
    std::vector<std::string> errors;

    [[nodiscard]] bool Ok() const { return errors.empty(); }
};

namespace reflection_detail
{
    struct Member
    {
        std::string type;
        std::string name;
    };

    struct ClassInfo
    {
        std::string qualified;
        std::string simple;
        std::string file;
        std::vector<std::string> bases;
        std::vector<Member> exposed;
        bool isComponent = false;
    };

    enum class ScopeKind { Namespace, Class, Other };

    struct Scope
    {
        ScopeKind kind = ScopeKind::Other;
        std::string name;
        bool isPublic = false;
        size_t classIndex = 0;
    };

    inline bool IsIdentChar(const char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_';
    }

    inline bool IsIdent(const std::string& tok)
    {
        return !tok.empty() && IsIdentChar(tok[0]);
    }

    // Blanquea comentarios y contenido de literales, conservando longitud.
    inline std::string Strip(const std::string& in)
    {
        std::string out = in;
        const size_t n = in.size();
        size_t i = 0;

        while (i < n)
        {
            if (in[i] == '/' && i + 1 < n && in[i + 1] == '/')
            {
                while (i < n && in[i] != '\n')
                    out[i++] = ' ';
            }
            else if (in[i] == '/' && i + 1 < n && in[i + 1] == '*')
            {
                out[i] = ' ';
                out[i + 1] = ' ';
                i += 2;
                while (i < n && !(in[i] == '*' && i + 1 < n && in[i + 1] == '/'))
                {
                    if (in[i] != '\n')
                        out[i] = ' ';
                    ++i;
                }
                if (i < n) { out[i] = ' '; ++i; }
                if (i < n) { out[i] = ' '; ++i; }
            }
            else if (in[i] == '"' || in[i] == '\'')
            {
                const char quote = in[i];
                ++i;
                while (i < n && in[i] != quote && in[i] != '\n')
                {
                    if (in[i] == '\\' && i + 1 < n)
                    {
                        out[i] = ' ';
                        ++i;
                    }
                    out[i] = ' ';
                    ++i;
                }
                if (i < n && in[i] == quote)
                    ++i;
            }
            else
            {
                ++i;
            }
        }

        return out;
    }

    inline std::vector<std::string> Tokenize(const std::string& text)
    {
        std::vector<std::string> tokens;
        const size_t n = text.size();
        size_t i = 0;

        while (i < n)
        {
            const char c = text[i];

            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            {
                ++i;
                continue;
            }

            if (IsIdentChar(c))
            {
                size_t j = i;
                while (j < n && IsIdentChar(text[j]))
                    ++j;
                tokens.push_back(text.substr(i, j - i));
                i = j;
                continue;
            }

            if (i + 1 < n)
            {
                const std::string two = text.substr(i, 2);
                if (two == "::" || two == "[[" || two == "]]")
                {
                    tokens.push_back(two);
                    i += 2;
                    continue;
                }
            }

            tokens.emplace_back(1, c);
            ++i;
        }

        return tokens;
    }

    inline std::string Qualify(const std::vector<Scope>& stack, const std::string& name)
    {
        std::string result;
        for (const Scope& scope : stack)
        {
            if (scope.kind != ScopeKind::Other && !scope.name.empty())
                result += scope.name + "::";
        }
        return result + name;
    }

    inline bool IsSupportedType(const std::string& type)
    {
        return type == "int" || type == "float" || type == "double" ||
               type == "bool" || type == "std::string";
    }

    inline void ParseFile(const SourceFile& file,
                          std::vector<ClassInfo>& classes,
                          std::vector<std::string>& errors)
    {
        const std::vector<std::string> t = Tokenize(Strip(file.text));
        const std::string where = file.includePath + ": ";
        std::vector<Scope> stack;

        for (size_t i = 0; i < t.size(); ++i)
        {
            const std::string& tok = t[i];
            const std::string before = i > 0 ? t[i - 1] : std::string();

            // namespace A::B {
            if (tok == "namespace")
            {
                std::string name;
                size_t j = i + 1;
                while (j < t.size() && t[j] != "{" && t[j] != ";" && t[j] != "=")
                {
                    name += t[j];
                    ++j;
                }
                if (j < t.size() && t[j] == "{")
                {
                    Scope scope;
                    scope.kind = ScopeKind::Namespace;
                    scope.name = name;
                    stack.push_back(scope);
                    i = j;
                }
                continue;
            }

            // struct/class Name [final] [: bases] {
            if ((tok == "struct" || tok == "class") && before != "enum" && before != "friend")
            {
                size_t k = i + 1;
                std::string name;
                bool valid = true;

                while (k < t.size() && t[k] != ":" && t[k] != "{" && t[k] != ";")
                {
                    if (!IsIdent(t[k]))
                    {
                        valid = false;
                        break;
                    }
                    if (t[k] != "final")
                        name = t[k];
                    ++k;
                }

                if (valid && k < t.size() && t[k] != ";" && !name.empty())
                {
                    std::vector<std::string> bases;

                    if (t[k] == ":")
                    {
                        ++k;
                        std::string current;
                        bool templated = false;

                        auto flush = [&]()
                        {
                            if (!current.empty() && !templated)
                                bases.push_back(current);
                            current.clear();
                            templated = false;
                        };

                        while (k < t.size() && t[k] != "{" && t[k] != ";")
                        {
                            if (t[k] == ",")
                                flush();
                            else if (t[k] == "<")
                                templated = true;
                            else if (IsIdent(t[k]) && t[k] != "public" && t[k] != "private" &&
                                     t[k] != "protected" && t[k] != "virtual")
                                current = t[k];
                            ++k;
                        }
                        flush();
                    }

                    if (k < t.size() && t[k] == "{")
                    {
                        ClassInfo info;
                        info.qualified = Qualify(stack, name);
                        info.simple = name;
                        info.file = file.includePath;
                        info.bases = bases;
                        classes.push_back(info);

                        Scope scope;
                        scope.kind = ScopeKind::Class;
                        scope.name = name;
                        scope.isPublic = (tok == "struct");
                        scope.classIndex = classes.size() - 1;
                        stack.push_back(scope);

                        i = k;
                        continue;
                    }
                }
            }

            if (tok == "{")
            {
                stack.push_back(Scope{});
                continue;
            }

            if (tok == "}")
            {
                if (!stack.empty())
                    stack.pop_back();
                continue;
            }

            if (stack.empty() || stack.back().kind != ScopeKind::Class)
                continue;

            Scope& top = stack.back();

            // public: / private: / protected:
            if ((tok == "public" || tok == "private" || tok == "protected") &&
                i + 1 < t.size() && t[i + 1] == ":")
            {
                top.isPublic = (tok == "public");
                ++i;
                continue;
            }

            // [[ ... expose ... ]] <declaración>
            if (tok == "[[")
            {
                size_t j = i + 1;
                bool expose = false;
                while (j < t.size() && t[j] != "]]")
                {
                    if (t[j] == "expose")
                        expose = true;
                    ++j;
                }

                if (!expose)
                {
                    i = j;
                    continue;
                }

                size_t k = j + 1;
                std::vector<std::string> decl;
                while (k < t.size() && t[k] != "=" && t[k] != ";" && t[k] != "{" && t[k] != "(")
                {
                    decl.push_back(t[k]);
                    ++k;
                }

                const std::string stop = k < t.size() ? t[k] : std::string();
                const std::string memberName = decl.empty() ? std::string("?") : decl.back();

                std::string type;
                for (size_t m = 0; m + 1 < decl.size(); ++m)
                {
                    if (!type.empty() && type.back() != ':' && decl[m] != "::")
                        type += ' ';
                    type += decl[m];
                }

                if (stop == "(")
                    errors.push_back(where + "[[expose]] solo vale en miembros de datos ('" +
                                     memberName + "' es una función)");
                else if (decl.size() < 2)
                    errors.push_back(where + "[[expose]] sin una declaración de miembro válida");
                else if (!IsSupportedType(type))
                    errors.push_back(where + "tipo no soportado en '" + memberName + "': " + type +
                                     " (vale int, float, double, bool, std::string)");
                else if (!top.isPublic)
                    errors.push_back(where + "el miembro '" + memberName + "' debe ser público");
                else
                    classes[top.classIndex].exposed.push_back({type, memberName});

                i = j;
            }
        }
    }

    // Un componente es toda clase que hereda (directa o indirectamente) de una categoría.
    inline void ResolveComponents(std::vector<ClassInfo>& classes)
    {
        std::set<std::string> known = {"Behavior", "Body", "Renderer",
                                       "System", "Data", "Infrastructure"};
        bool changed = true;

        while (changed)
        {
            changed = false;
            for (ClassInfo& info : classes)
            {
                if (info.isComponent)
                    continue;

                for (const std::string& base : info.bases)
                {
                    if (known.contains(base))
                    {
                        info.isComponent = true;
                        known.insert(info.simple);
                        changed = true;
                        break;
                    }
                }
            }
        }
    }
}

// Entrada: cabeceras del proyecto. Salida: el .cpp con OrigoRegister.
inline GeneratorResult GenerateRegistration(const std::vector<SourceFile>& files)
{
    using namespace reflection_detail;

    GeneratorResult result;
    std::vector<ClassInfo> classes;

    for (const SourceFile& file : files)
        ParseFile(file, classes, result.errors);

    ResolveComponents(classes);

    for (const ClassInfo& info : classes)
    {
        if (!info.exposed.empty() && !info.isComponent)
            result.errors.push_back(info.file + ": [[expose]] en '" + info.qualified +
                                    "', que no es un componente");
    }

    if (!result.errors.empty())
        return result; // nunca se emite código a medias

    std::set<std::string> includes;
    for (const ClassInfo& info : classes)
    {
        if (info.isComponent)
            includes.insert(info.file);
    }

    std::string& out = result.code;
    out += "// AUTO-GENERADO por ReflectionGenerator. No editar.\n";
    out += "#include \"Origo/Core/Reflection.h\"\n";
    for (const std::string& include : includes)
        out += "#include \"" + include + "\"\n";

    out += "\n#if defined(_WIN32)\n";
    out += "#define ORIGO_EXPORT __declspec(dllexport)\n";
    out += "#else\n";
    out += "#define ORIGO_EXPORT __attribute__((visibility(\"default\")))\n";
    out += "#endif\n\n";
    out += "extern \"C\" ORIGO_EXPORT void OrigoRegister(TypeRegistry& reg)\n{\n";

    for (const ClassInfo& info : classes)
    {
        if (!info.isComponent)
            continue;

        out += "    reg.Add<" + info.qualified + ">(\"" + info.qualified + "\");\n";
        for (const Member& member : info.exposed)
        {
            out += "    reg.Prop<" + info.qualified + ">(\"" + info.qualified + "\", \"" +
                   member.name + "\", &" + info.qualified + "::" + member.name + ");\n";
        }
    }

    out += "}\n";
    return result;
}

#endif // ORIGO_REFLECTION_GENERATOR_H