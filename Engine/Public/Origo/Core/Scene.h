#ifndef ORIGO_SCENE_H
#define ORIGO_SCENE_H

#include "ECS.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class Scene
{
public:
    Scene() = default;

    ~Scene()
    {
        // Los hooks pueden tocar la escena: todo lo que encolen se descarta aquí
        ++deferState.depth;
        entities.clear();
        while (!pendingEntities.empty())
        {
            auto batch = std::move(pendingEntities);
            pendingEntities.clear();
        }
    }

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // Entity creation (dentro de una fase queda pendiente hasta el flush)

    Entity& CreateEntity(std::string name = "Entity")
    {
        auto entity = std::make_unique<Entity>(std::move(name));
        entity->defer = &deferState;
        Entity& reference = *entity;

        if (deferState.depth > 0)
            pendingEntities.push_back(std::move(entity));
        else
            entities.push_back(std::move(entity));

        return reference;
    }

    // Entity destruction (dentro de una fase solo marca)

    bool DestroyEntity(const UUID& uuid)
    {
        auto find = [&uuid](auto& list) -> Entity*
        {
            for (const auto& entity : list)
            {
                if (entity->GetUUID() == uuid)
                    return entity.get();
            }
            return nullptr;
        };

        Entity* target = find(entities);
        if (!target)
            target = find(pendingEntities);

        if (!target || target->IsDestroyed())
            return false;

        target->MarkDestroyed();
        Flush(); // no-op si estamos dentro de una fase
        return true;
    }

    // Aplica altas/bajas pendientes. Lo llama Scheduler::SystemUpdate.
    void Flush()
    {
        if (deferState.depth > 0)
            return;

        for (int pass = 0; pass < kMaxFlushPasses; ++pass)
        {
            if (!FlushPass())
                break;
        }
    }

    // Entity search

    Entity* FindEntity(const std::string& name) const
    {
        return FindIf([&name](const Entity& entity) { return entity.GetName() == name; });
    }

    Entity* FindEntityByUUID(const UUID& uuid) const
    {
        return FindIf([&uuid](const Entity& entity) { return entity.GetUUID() == uuid; });
    }

    std::vector<Entity*> FindEntities(const std::string& name) const
    {
        std::vector<Entity*> result;

        for (const auto& entity : entities)
        {
            if (!entity->IsDestroyed() && entity->GetName() == name)
                result.push_back(entity.get());
        }

        return result;
    }

    // Component search

    template<typename T>
    T* FindComponent()
    {
        for (const auto& entity : entities)
        {
            if (entity->IsDestroyed())
                continue;
            if (auto* component = entity->GetComponent<T>())
                return component;
        }

        return nullptr;
    }

    template<typename T>
    std::vector<T*> FindComponents()
    {
        std::vector<T*> result;

        for (const auto& entity : entities)
        {
            if (entity->IsDestroyed())
                continue;
            auto found = entity->GetComponents<T>();
            result.insert(result.end(), found.begin(), found.end());
        }

        return result;
    }

    template<typename T>
    Entity* FindEntityWithComponent() const
    {
        return FindIf([](const Entity& entity) { return entity.HasComponent<T>(); });
    }

    // Scene access (incluye entidades marcadas para borrar hasta el flush)

    const std::vector<std::unique_ptr<Entity>>& GetEntities() const
    {
        return entities;
    }

private:
    friend class Scheduler;

    static constexpr int kMaxFlushPasses = 64;

    template<typename F>
    Entity* FindIf(F&& pred) const
    {
        for (const auto& entity : entities)
        {
            if (!entity->IsDestroyed() && pred(*entity))
                return entity.get();
        }

        return nullptr;
    }

    bool FlushPass()
    {
        bool work = false;
        DeferGuard guard(&deferState);

        if (!pendingEntities.empty())
        {
            for (auto& entity : pendingEntities)
                entities.push_back(std::move(entity));
            pendingEntities.clear();
            work = true;
        }

        for (size_t i = 0; i < entities.size(); ++i)
        {
            if (!entities[i]->IsDestroyed() && entities[i]->FlushPending())
                work = true;
        }

        std::vector<std::unique_ptr<Entity>> dead;
        for (auto& entity : entities)
        {
            if (entity->IsDestroyed())
                dead.push_back(std::move(entity));
        }

        if (!dead.empty())
        {
            std::erase_if(entities, [](const std::unique_ptr<Entity>& entity)
            {
                return !entity;
            });
            work = true;
        }

        dead.clear(); // aquí corren OnDisable/OnDetach de las entidades borradas

        return work;
    }

    DeferState deferState;
    std::vector<std::unique_ptr<Entity>> entities;
    std::vector<std::unique_ptr<Entity>> pendingEntities;
};

#endif // ORIGO_SCENE_H