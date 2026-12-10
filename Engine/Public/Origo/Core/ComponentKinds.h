#ifndef ORIGO_COMPONENT_KINDS_H
#define ORIGO_COMPONENT_KINDS_H

#include "ECS.h"

class Behavior : public Component
{
public:
    [[nodiscard]] ComponentKind Kind() const final { return ComponentKind::Script; }

private:
    friend class Scheduler;
    virtual void Start() {}
    virtual void Update(float) {}
    virtual void LateUpdate(float) {}
};

class Body : public Component
{
public:
    [[nodiscard]] ComponentKind Kind() const final { return ComponentKind::Physics; }

private:
    friend class Scheduler;
    virtual void PhysicsStart() {}
    virtual void FixedUpdate(float) {}
};

class Renderer : public Component
{
public:
    [[nodiscard]] ComponentKind Kind() const final { return ComponentKind::Render; }

private:
    friend class Scheduler;
    virtual void PreRender() {}
    virtual void Render() {}
    virtual void PostRender() {}
};
enum class SystemPhase : uint8_t
{
    None    = 0,
    Physics = 1 << 0,
    Script  = 1 << 1,
    Render  = 1 << 2,
    System  = 1 << 3
};
constexpr SystemPhase operator|(SystemPhase a, SystemPhase b)
{
    return static_cast<SystemPhase>(
        static_cast<uint8_t>(a) | static_cast<uint8_t>(b)
    );
}

constexpr SystemPhase operator&(SystemPhase a, SystemPhase b)
{
    return static_cast<SystemPhase>(
        static_cast<uint8_t>(a) & static_cast<uint8_t>(b)
    );
}
constexpr bool HasPhase(SystemPhase phases, SystemPhase phase)
{
    return (phases & phase) != SystemPhase::None;
}
class System : public Component
{
public:
    [[nodiscard]] ComponentKind Kind() const final
    {
        return ComponentKind::System;
    }

private:
    friend class Scheduler;

    virtual void SystemInit() {}
    virtual void PhysicsUpdate(float) {}
    virtual void ScriptUpdate(float) {}
    virtual void RenderUpdate(float) {}
    virtual void SystemTick(float) {}
    virtual void SystemShutdown() {}
    [[nodiscard]] virtual SystemPhase Phases() const = 0;
};

class Infrastructure : public Component
{
    public:
    [[nodiscard]] ComponentKind Kind() const final { return ComponentKind::Infrastructure; }
};

class Data : public Component
{
    public:
    [[nodiscard]] ComponentKind Kind() const final { return ComponentKind::Data; }
};
#endif // ORIGO_COMPONENT_KINDS_H