#include "Origo/Core/Scheduler.h"

#include <algorithm>
#include <cstdio>
#include <string>

static int g_fail = 0;
static std::string g_log; // A=OnAttach E=OnEnable D=OnDisable T=OnDetach

#define CHECK(cond) \
    do { if (!(cond)) { std::printf("FAIL l.%d: %s\n", __LINE__, #cond); ++g_fail; } } while (0)

static int Count(const char ch)
{
    return static_cast<int>(std::count(g_log.begin(), g_log.end(), ch));
}

struct Probe : Behavior
{
protected:
    void OnAttach() override { g_log += 'A'; }
    void OnEnable() override { g_log += 'E'; }
    void OnDisable() override { g_log += 'D'; }
    void OnDetach() override { g_log += 'T'; }
};

// Muta la escena desde dentro de Update (el caso que antes era use-after-free)
struct Spawner : Behavior
{
    Scene* scene = nullptr;
    UUID victim;
    int updates = 0;

private:
    void Update(float) override
    {
        ++updates;
        if (updates != 1)
            return;

        Entity& child = scene->CreateEntity("Hijo");
        child.AddComponent<Probe>();
        scene->DestroyEntity(victim);
        GetEntity()->AddComponent<Probe>();
    }
};

int main()
{
    // 1. Hooks y SetActive fuera de fase (inmediato)
    g_log.clear();
    {
        Scene sceneA;
        Entity& ent = sceneA.CreateEntity("e");
        ent.AddComponent<Probe>();
        CHECK(g_log == "AE");
        ent.SetActive(false);
        CHECK(g_log == "AED");
        ent.SetActive(true);
        CHECK(g_log == "AEDE");
        CHECK(ent.RemoveComponent<Probe>());
        CHECK(g_log == "AEDEDT");
        CHECK(!ent.HasComponent<Probe>());
    }

    // 2. Destruir la escena ejecuta OnDisable + OnDetach
    g_log.clear();
    {
        Scene sceneB;
        sceneB.CreateEntity("x").AddComponent<Probe>();
    }
    CHECK(g_log == "AEDT");

    // 3. Crear/destruir/añadir dentro de Update: nada cambia hasta SystemUpdate
    g_log.clear();
    {
        Scene sceneC;
        Entity& victimEnt = sceneC.CreateEntity("V");
        victimEnt.AddComponent<Probe>();
        const UUID victimId = victimEnt.GetUUID();

        Spawner& spawner = sceneC.CreateEntity("S").AddComponent<Spawner>();
        spawner.scene = &sceneC;
        spawner.victim = victimId;

        Scheduler::Script(sceneC, 0.016f);
        CHECK(sceneC.GetEntities().size() == 2); // V marcada, Hijo pendiente
        CHECK(Count('A') == 1);

        Scheduler::SystemUpdate(sceneC, 0.016f);
        CHECK(sceneC.GetEntities().size() == 2); // S + Hijo
        CHECK(sceneC.FindEntityByUUID(victimId) == nullptr);
        CHECK(sceneC.FindEntity("Hijo") != nullptr);
        CHECK(Count('A') == 3 && Count('E') == 3);
        CHECK(Count('D') == 1 && Count('T') == 1);

        Scheduler::Script(sceneC, 0.016f);
        Scheduler::SystemUpdate(sceneC, 0.016f);
        CHECK(spawner.updates == 2);
    }

    if (g_fail == 0)
        std::puts("PASS: ciclo de vida");
    return g_fail == 0 ? 0 : 1;
}