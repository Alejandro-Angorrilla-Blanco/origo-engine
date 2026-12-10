#ifndef ORIGO_ECS_H
#define ORIGO_ECS_H

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using UUID = std::string;

inline UUID generate_guid_v4()
{
    thread_local std::mt19937_64 gen{std::random_device{}()};
    std::uniform_int_distribution<uint32_t> dis(0, 255);

    unsigned char bytes[16];

    for (unsigned char & byte : bytes)
        byte = static_cast<unsigned char>(dis(gen));

    bytes[6] = (bytes[6] & 0x0F) | 0x40;
    bytes[8] = (bytes[8] & 0x3F) | 0x80;

    std::stringstream ss;

    for (int i = 0; i < 16; ++i)
    {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            ss << '-';

        ss << std::hex << std::setfill('0')
           << std::setw(2) << static_cast<int>(bytes[i]);
    }

    return ss.str();
}

// depth > 0 => estamos dentro de una fase: las mutaciones se encolan
struct DeferState
{
    int depth = 0;
};

class DeferGuard
{
public:
    explicit DeferGuard(DeferState* state) : target(state)
    {
        if (target) ++target->depth;
    }
    ~DeferGuard()
    {
        if (target) --target->depth;
    }

    DeferGuard(const DeferGuard&) = delete;
    DeferGuard& operator=(const DeferGuard&) = delete;

private:
    DeferState* target;
};

class Entity;

enum class ComponentKind { Script, Physics, Render, System, Data, Infrastructure };

class Component
{
public:
    Component() = default;
    virtual ~Component() = default;

    Component(const Component&) = delete;
    Component& operator=(const Component&) = delete;

    [[nodiscard]] Entity* GetEntity() const { return entity; }
    [[nodiscard]] const UUID& GetUUID() const { return uuid; }
    [[nodiscard]] virtual ComponentKind Kind() const = 0;

protected:
    virtual void OnAttach() {}
    virtual void OnEnable() {}
    virtual void OnDisable() {}
    virtual void OnDetach() {}

private:
    friend class Entity;
    friend class Scheduler;

    Entity* entity = nullptr;
    UUID uuid = generate_guid_v4();
    bool started = false;
    bool enabled = false;   // OnEnable llamado y OnDisable pendiente
    bool removed = false;   // marcado para borrar en el próximo flush
};

class Entity
{
public:
    Entity() = default;

    explicit Entity(std::string newName)
        : name(std::move(newName))
    {
    }

    ~Entity() { Shutdown(); }

    Entity(const Entity&) = delete;
    Entity& operator=(const Entity&) = delete;
    Entity(Entity&&) = delete;
    Entity& operator=(Entity&&) = delete;

    template<typename T, typename... Args>
    T& AddComponent(Args&&... args)
    {
        static_assert(std::is_base_of_v<Component, T>);
        return static_cast<T&>(AddComponent(std::make_unique<T>(std::forward<Args>(args)...)));
    }

    // Para fábricas (TypeRegistry). El puntero no puede ser nulo.
    Component& AddComponent(std::unique_ptr<Component> component)
    {
        assert(component);
        Component& ref = *component;
        ref.entity = this;

        if (Deferred())
            pendingAdd.push_back(std::move(component));
        else
            Attach(std::move(component));

        return ref;
    }

    template<typename T>
    T* GetComponent()
    {
        static_assert(std::is_base_of_v<Component, T>);

        for (auto& component : components)
        {
            if (component->removed)
                continue;
            if (auto* result = dynamic_cast<T*>(component.get()))
                return result;
        }

        return nullptr;
    }

    template<typename T>
    std::vector<T*> GetComponents()
    {
        static_assert(std::is_base_of_v<Component, T>);

        std::vector<T*> result;

        for (auto& component : components)
        {
            if (component->removed)
                continue;
            if (auto* casted = dynamic_cast<T*>(component.get()))
                result.push_back(casted);
        }

        return result;
    }

    template<typename T>
    bool TryGetComponent(T*& result)
    {
        result = GetComponent<T>();
        return result != nullptr;
    }

    template<typename T>
    [[nodiscard]] bool HasComponent() const
    {
        static_assert(std::is_base_of_v<Component, T>);
        return std::ranges::any_of(components, [](const std::unique_ptr<Component>& component)
        {
            return !component->removed && dynamic_cast<const T*>(component.get()) != nullptr;
        });
    }

    // Dentro de una fase solo marca; el borrado real ocurre en el flush.
    template<typename T>
    bool RemoveComponent()
    {
        static_assert(std::is_base_of_v<Component, T>);

        for (auto& component : components)
        {
            if (!component->removed && dynamic_cast<T*>(component.get()) != nullptr)
            {
                component->removed = true;
                if (!Deferred())
                    FlushPending();
                return true;
            }
        }

        return false;
    }

    void SetName(std::string newName)
    {
        name = std::move(newName);
    }

    [[nodiscard]] const std::string& GetName() const
    {
        return name;
    }

    [[nodiscard]] const UUID& GetUUID() const
    {
        return id;
    }

    void SetActive(const bool value)
    {
        if (value == active)
            return;

        active = value;

        {
            DeferGuard guard(defer);
            for (size_t i = 0; i < components.size(); ++i)
            {
                Component& current = *components[i];
                if (current.removed)
                    continue;

                if (active && !current.enabled)
                {
                    current.enabled = true;
                    current.OnEnable();
                }
                else if (!active && current.enabled)
                {
                    current.enabled = false;
                    current.OnDisable();
                }
            }
        }

        if (!Deferred())
            FlushPending();
    }

    [[nodiscard]] bool IsActive() const
    {
        return active;
    }

    [[nodiscard]] bool IsDestroyed() const
    {
        return destroyed;
    }

    [[nodiscard]] const std::vector<std::unique_ptr<Component>>& GetAllComponents() const
    {
        return components;
    }

private:
    friend class Scene;

    [[nodiscard]] bool Deferred() const
    {
        return shuttingDown || (defer != nullptr && defer->depth > 0);
    }

    void Attach(std::unique_ptr<Component> component)
    {
        Component& ref = *component;
        components.push_back(std::move(component));

        ref.OnAttach();

        if (active && !ref.removed)
        {
            ref.enabled = true;
            ref.OnEnable();
        }
    }

    // Aplica bajas y altas pendientes. Devuelve true si hizo algo.
    bool FlushPending()
    {
        bool work = false;

        std::vector<std::unique_ptr<Component>> dead;
        for (auto& component : components)
        {
            if (component->removed)
                dead.push_back(std::move(component));
        }

        if (!dead.empty())
        {
            std::erase_if(components, [](const std::unique_ptr<Component>& component)
            {
                return !component;
            });
            work = true;
        }

        for (auto it = dead.rbegin(); it != dead.rend(); ++it)
        {
            Component& current = **it;
            if (current.enabled)
            {
                current.enabled = false;
                current.OnDisable();
            }
            current.OnDetach();
        }

        if (!pendingAdd.empty())
        {
            auto adds = std::move(pendingAdd);
            pendingAdd.clear();
            work = true;

            for (auto& component : adds)
                Attach(std::move(component));
        }

        return work;
    }

    // Idempotente. OnDisable + OnDetach en orden inverso de creación.
    void Shutdown()
    {
        if (shuttingDown)
            return;
        shuttingDown = true;

        for (size_t i = components.size(); i-- > 0;)
        {
            Component& current = *components[i];
            if (current.enabled)
            {
                current.enabled = false;
                current.OnDisable();
            }
            current.OnDetach();
        }

        pendingAdd.clear();
    }

    void MarkDestroyed() { destroyed = true; }

    bool active = true;
    bool destroyed = false;
    bool shuttingDown = false;
    UUID id = generate_guid_v4();
    std::string name = "Entity";
    DeferState* defer = nullptr;

    std::vector<std::unique_ptr<Component>> components;
    std::vector<std::unique_ptr<Component>> pendingAdd;
};

#endif // ORIGO_ECS_H