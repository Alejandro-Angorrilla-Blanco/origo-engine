//
// Created by aangb on 14/12/2026.
//
#include "Origo/Plugins/Manifest.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

static int g_fail = 0;

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

using Manifest::Version;

static Version V(const int a, const int b, const int c)
{
    return Version{a, b, c};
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

// Manifiesto mínimo válido con nombre "p"; `extra` añade campos (empieza por coma)
static std::string Json(const std::string& library, const std::string& extra = "")
{
    return "{\"name\":\"p\",\"engine\":\"0.1.0\",\"library\":\"" + library + "\"" + extra + "}";
}

static std::string Named(const std::string& name)
{
    return "{\"name\":\"" + name + "\",\"engine\":\"0.1.0\",\"library\":\"p.dll\"}";
}

static bool Fails(const std::string& text)
{
    return !Manifest::Parse(text).Ok();
}

static Manifest::Info MakeInfo(const std::string& name, const Version version = V(1, 0, 0),
                               const std::vector<Manifest::Dependency>& deps = {})
{
    Manifest::Info info;
    info.name = name;
    info.version = version;
    info.dependencies = deps;
    return info;
}

int main()
{
    // ---- Versiones ----
    {
        Version v;
        CHECK(Manifest::ParseVersion("1.2.3", v));
        CHECK(v == V(1, 2, 3));
        CHECK(Manifest::ParseVersion("0.0.0", v) && v == V(0, 0, 0));
        CHECK(Manifest::ParseVersion("10.20.30", v) && v == V(10, 20, 30));
    }

    for (const char* bad : {"", "1.2", "1.2.3.4", "1..3", "a.b.c", "1.2.-3", "1.2.3x",
                            " 1.2.3", "1.2.3 ", "99999999999.0.0", ".."})
    {
        Version keep = V(7, 8, 9);
        CHECK(!Manifest::ParseVersion(bad, keep));
        CHECK(keep == V(7, 8, 9)); // si falla, no se toca la salida
    }

    CHECK(Manifest::ToString(V(1, 2, 3)) == "1.2.3");
    CHECK(V(1, 2, 3) < V(1, 2, 4));
    CHECK(V(1, 2, 9) < V(1, 3, 0));
    CHECK(V(1, 9, 9) < V(2, 0, 0));
    CHECK(V(2, 0, 0) > V(1, 99, 99));
    CHECK(V(1, 0, 0) == V(1, 0, 0));

    // ---- Compatibilidad con el motor: mismo major y el plugin no pide uno más nuevo ----
    {
        const auto compatible = [](const Version& built, const Version& running)
        {
            Manifest::Info info;
            info.engine = built;
            return Manifest::IsCompatibleWithEngine(info, running);
        };

        CHECK(compatible(V(0, 2, 0), V(0, 2, 0)));
        CHECK(compatible(V(0, 1, 0), V(0, 2, 0)));
        CHECK(compatible(V(0, 2, 0), V(0, 2, 5)));
        CHECK(!compatible(V(0, 3, 0), V(0, 2, 0)));
        CHECK(!compatible(V(0, 2, 6), V(0, 2, 5)));
        CHECK(!compatible(V(1, 0, 0), V(2, 0, 0)));
        CHECK(!compatible(V(2, 0, 0), V(1, 0, 0)));
    }

    // ---- Parse: un manifiesto completo ----
    {
        const auto r = Manifest::Parse(R"cpp({
  "name": "physics-extra",
  "version": "1.2.3",
  "engine": "0.1.0",
  "library": "bin/physics_extra.dll",
  "description": "texto que se ignora",
  "dependencies": [ { "name": "core-math", "min": "1.0.0" } ],
  "overrides": [ "system:Game::Physics", "file:Shaders/default.glsl" ]
})cpp");

        CHECK(r.Ok());
        CHECK(r.info.name == "physics-extra");
        CHECK(r.info.version == V(1, 2, 3));
        CHECK(r.info.engine == V(0, 1, 0));
        CHECK(r.info.library == "bin/physics_extra.dll");
        CHECK(r.info.dependencies.size() == 1 && r.info.dependencies[0].name == "core-math");
        CHECK(r.info.dependencies.size() == 1 && r.info.dependencies[0].min == V(1, 0, 0));
        CHECK(r.info.overrides.size() == 2);
    }

    CHECK(!Fails(Json("p.dll")));
    CHECK(!Fails(Json("bin/p.dll")));

    // ---- Parse: estructura y límites ----
    CHECK(Fails(""));
    CHECK(Fails("{"));
    CHECK(Fails("[]"));
    CHECK(Fails("{\"name\":\"p\",\"library\":\"p.dll\"}"));                       // sin engine
    CHECK(Fails("{\"name\":1,\"engine\":\"0.1.0\",\"library\":\"p.dll\"}"));      // name no es texto
    CHECK(Fails(Json("p.dll", ",\"dependecies\":[]")));                           // clave con typo
    CHECK(Fails(Json("p.dll", ",\"version\":3")));
    CHECK(Fails(Json("p.dll", ",\"version\":\"1.2\"")));
    CHECK(Fails(Json("p.dll") + std::string(70 * 1024, ' ')));                    // más de 64 KiB

    // ---- Parse: library no puede escapar de la carpeta del plugin ----
    for (const char* bad : {"", "../p.dll", "/p.dll", "C:\\\\p.dll", "a\\\\b.dll", "a//b.dll",
                            "a/../b.dll", "a/./b.dll", "p.dll/", "p.", "a\\u0000b.dll"})
        CHECK(Fails(Json(bad)));

    // ---- Parse: nombres ----
    CHECK(!Fails(Named("a")));
    CHECK(!Fails(Named("my-plugin_2")));
    CHECK(!Fails(Named(std::string(64, 'a'))));
    {
        const std::vector<std::string> badNames = {"", "Upper", "has space", "a/b", "..",
                                                   std::string(65, 'a')};
        for (const std::string& bad : badNames)
            CHECK(Fails(Named(bad)));
    }

    // ---- Parse: overrides ----
    CHECK(!Fails(Json("p.dll", ",\"overrides\":[\"system:Physics\",\"file:a/b.glsl\"]")));
    for (const char* bad : {"file:../x", "file:/x", "system:", ":x", "other:x", "nocolon",
                            "system:bad name"})
        CHECK(Fails(Json("p.dll", std::string(",\"overrides\":[\"") + bad + "\"]")));

    // ---- Parse: dependencias ----
    CHECK(!Fails(Json("p.dll", ",\"dependencies\":[{\"name\":\"d\",\"min\":\"1.0.0\"}]")));
    CHECK(Fails(Json("p.dll", ",\"dependencies\":[{\"name\":\"p\"}]")));          // de sí mismo
    CHECK(Fails(Json("p.dll", ",\"dependencies\":[{}]")));
    CHECK(Fails(Json("p.dll", ",\"dependencies\":[{\"name\":\"Bad Name\"}]")));
    CHECK(Fails(Json("p.dll", ",\"dependencies\":[{\"name\":\"d\",\"mim\":\"1.0.0\"}]"))); // typo
    CHECK(Fails(Json("p.dll", ",\"dependencies\":{}")));
    CHECK(Fails(Json("p.dll", ",\"dependencies\":[1]")));
    {
        std::string deps = ",\"dependencies\":[";
        for (int i = 0; i < 257; ++i)
        {
            if (i > 0)
                deps += ',';
            deps += "{\"name\":\"d\"}";
        }
        deps += ']';
        CHECK(Fails(Json("p.dll", deps)));                                        // más de 256
    }

    // ---- Orden de carga ----
    {
        const auto r = Manifest::ResolveLoadOrder({});
        CHECK(r.Ok() && r.order.empty());
    }
    {
        // c necesita b, b necesita a: debe cargar a, b, c aunque lleguen al revés
        const std::vector<Manifest::Info> all = {
            MakeInfo("c", V(1, 0, 0), {Manifest::Dependency{"b", V(1, 0, 0)}}),
            MakeInfo("b", V(1, 0, 0), {Manifest::Dependency{"a", V(1, 0, 0)}}),
            MakeInfo("a"),
        };
        const auto r = Manifest::ResolveLoadOrder(all);
        CHECK(r.Ok());
        CHECK((r.order == std::vector<size_t>{2, 1, 0}));
    }
    {
        // sin dependencias: se conserva el orden de entrada (determinista)
        const std::vector<Manifest::Info> all = {MakeInfo("x"), MakeInfo("y"), MakeInfo("z")};
        const auto r = Manifest::ResolveLoadOrder(all);
        CHECK(r.Ok());
        CHECK((r.order == std::vector<size_t>{0, 1, 2}));
    }
    {
        const std::vector<Manifest::Info> all = {
            MakeInfo("a", V(1, 0, 0), {Manifest::Dependency{"zzz", V(1, 0, 0)}}),
        };
        const auto r = Manifest::ResolveLoadOrder(all);
        CHECK(!r.Ok() && r.order.empty());
        CHECK(HasText(r.errors, "zzz"));
    }
    {
        // versión de la dependencia demasiado baja
        const std::vector<Manifest::Info> low = {
            MakeInfo("a", V(1, 0, 0)),
            MakeInfo("b", V(1, 0, 0), {Manifest::Dependency{"a", V(2, 0, 0)}}),
        };
        CHECK(!Manifest::ResolveLoadOrder(low).Ok());

        const std::vector<Manifest::Info> fine = {
            MakeInfo("a", V(2, 1, 0)),
            MakeInfo("b", V(1, 0, 0), {Manifest::Dependency{"a", V(2, 0, 0)}}),
        };
        CHECK(Manifest::ResolveLoadOrder(fine).Ok());
    }
    {
        const std::vector<Manifest::Info> all = {
            MakeInfo("a", V(1, 0, 0), {Manifest::Dependency{"b", V(1, 0, 0)}}),
            MakeInfo("b", V(1, 0, 0), {Manifest::Dependency{"a", V(1, 0, 0)}}),
        };
        const auto r = Manifest::ResolveLoadOrder(all);
        CHECK(!r.Ok() && r.order.empty());
        CHECK(HasText(r.errors, "Ciclo"));
    }
    {
        const std::vector<Manifest::Info> all = {MakeInfo("a"), MakeInfo("a")};
        const auto r = Manifest::ResolveLoadOrder(all);
        CHECK(!r.Ok() && r.order.empty());
        CHECK(HasText(r.errors, "duplicado"));
    }

    // ---- Conflictos de override ----
    {
        Manifest::Info a = MakeInfo("a");
        Manifest::Info b = MakeInfo("b");

        a.overrides = {"system:Physics", "file:x/y"};
        b.overrides = {"system:Physics"};
        CHECK(Manifest::FindOverrideConflicts({a, b}).size() == 1);

        b.overrides = {"system:Render"};
        CHECK(Manifest::FindOverrideConflicts({a, b}).empty());

        // el mismo plugin repitiendo un override no es un conflicto
        a.overrides = {"system:P", "system:P"};
        CHECK(Manifest::FindOverrideConflicts({a}).empty());
    }

    if (g_fail == 0)
        std::puts("PASS: Manifest");
    return g_fail == 0 ? 0 : 1;
}