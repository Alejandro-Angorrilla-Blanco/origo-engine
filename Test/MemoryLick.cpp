#include "Origo/Core/ComponentKinds.h"
#include "Origo/Core/Scene.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>

// ---- Contador global de allocs vivos ----
static std::atomic<long> g_live{0};

void* operator new(std::size_t n)
{
    if (void* p = std::malloc(n ? n : 1))
    {
        ++g_live;
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept
{
    if (p)
    {
        --g_live;
        std::free(p);
    }
}

void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete[](void* p) noexcept { operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { operator delete(p); }

// ---- Componentes de prueba ----
struct Health : Data { int hp = 100; };
struct Tag : Data {};

int main()
{
    generate_guid_v4(); // calienta thread_local / random_device antes de medir

    const long base = g_live.load();
    long during = 0;

    {
        Scene scene;

        for (int i = 0; i < 1000; ++i)
        {
            Entity& e = scene.CreateEntity("E" + std::to_string(i));
            e.AddComponent<Health>();
            e.AddComponent<Tag>();
            if (i % 3 == 0)
                e.RemoveComponent<Tag>();
        }

        auto all = scene.FindComponents<Health>();
        if (all.size() != 1000)
        {
            std::puts("FAIL: FindComponents<Health> != 1000");
            return 1;
        }

        std::vector<UUID> ids;
        for (const auto& e : scene.GetEntities())
            if (ids.size() < 500)
                ids.push_back(e->GetUUID());
        for (const auto& id : ids)
            scene.DestroyEntity(id);

        if (scene.GetEntities().size() != 500)
        {
            std::puts("FAIL: DestroyEntity no eliminó 500 entidades");
            return 1;
        }

        during = g_live.load();
    } // Scene destruida aquí

    const long after = g_live.load();

    if (during <= base)
    {
        std::puts("FAIL: el contador no está midiendo (hook de operator new inactivo)");
        return 1;
    }

    if (after != base)
    {
        std::printf("FAIL: leak de %ld allocs\n", after - base);
        return 1;
    }

    std::puts("PASS: sin leaks");
    return 0;
}