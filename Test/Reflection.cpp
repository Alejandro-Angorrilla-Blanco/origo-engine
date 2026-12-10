#include "Origo/Core/ComponentKinds.h"
#include "Origo/Core/Reflection.h"
#include "Origo/Core/Scene.h"

#include <cstdio>
#include <string>

static int g_fail = 0;

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

struct Health : Data
{
    int hp = 100;
    float speed = 1.5f;
    bool alive = true;
    std::string label = "x";
};

static const PropertyInfo* FindProp(const TypeInfo& info, const std::string& name)
{
    for (const auto& p : info.properties)
        if (p.name == name)
            return &p;
    return nullptr;
}

int main()
{
    TypeRegistry reg;
    reg.Add<Health>("Health");
    CHECK(reg.Prop<Health>("Health", "hp", &Health::hp));
    CHECK(reg.Prop<Health>("Health", "speed", &Health::speed));
    CHECK(reg.Prop<Health>("Health", "alive", &Health::alive));
    CHECK(reg.Prop<Health>("Health", "label", &Health::label));
    CHECK(!reg.Prop<Health>("NoExiste", "hp", &Health::hp));

    CHECK(reg.Create("NoExiste") == nullptr);

    auto comp = reg.Create("Health");
    CHECK(comp != nullptr);
    if (!comp)
        return 1;

    const TypeInfo* info = reg.Find("Health");
    CHECK(info != nullptr);
    if (!info)
        return 1;

    const PropertyInfo* hp = FindProp(*info, "hp");
    const PropertyInfo* speed = FindProp(*info, "speed");
    const PropertyInfo* alive = FindProp(*info, "alive");
    const PropertyInfo* label = FindProp(*info, "label");
    CHECK(hp && speed && alive && label);
    if (!(hp && speed && alive && label))
        return 1;

    // Lectura
    CHECK(hp->get(*comp) == "100");
    CHECK(alive->get(*comp) == "true");
    CHECK(label->get(*comp) == "x");

    // Escritura válida
    CHECK(hp->set(*comp, "42"));
    CHECK(speed->set(*comp, "2.5"));
    CHECK(alive->set(*comp, "false"));
    CHECK(label->set(*comp, "hola"));

    auto& h = static_cast<Health&>(*comp);
    CHECK(h.hp == 42);
    CHECK(h.speed == 2.5f);
    CHECK(!h.alive);
    CHECK(h.label == "hola");

    // Escritura inválida: devuelve false y no toca el valor
    CHECK(!hp->set(*comp, "abc"));
    CHECK(!hp->set(*comp, "12x"));
    CHECK(!hp->set(*comp, ""));
    CHECK(!alive->set(*comp, "yes"));
    CHECK(h.hp == 42);
    CHECK(!h.alive);

    // Entra en una entidad por la sobrecarga con unique_ptr
    Scene scene;
    Entity& e = scene.CreateEntity("e");
    e.AddComponent(std::move(comp));
    CHECK(e.HasComponent<Health>());
    CHECK(e.GetComponent<Health>()->hp == 42);

    if (g_fail == 0)
        std::puts("PASS: reflexión");
    return g_fail == 0 ? 0 : 1;
}