#ifndef ORIGO_SCHEDULER_H
#define ORIGO_SCHEDULER_H

#include "ComponentKinds.h"
#include "Scene.h"

class Scheduler
{
public:
    // Una fase = recorrer solo su categoría. Dentro de una fase las
    // mutaciones de la escena se encolan; se aplican en SystemUpdate.
    static void Script(Scene& scene, const float dt)
    {
        DeferGuard guard(&scene.deferState);

        ForEach<Behavior>(scene, ComponentKind::Script, [&](Behavior& c)
        {
            if (!c.started) { c.started = true; c.Start(); }
            c.Update(dt);
        });
        ForEach<Behavior>(scene, ComponentKind::Script,
            [&](Behavior& c) { c.LateUpdate(dt); });
        ForEachSystem(scene, SystemPhase::Script, dt,
            [](System& c, const float dt1) { c.ScriptUpdate(dt1); });
    }

    static void Physics(Scene& scene, const float fixedDt)
    {
        DeferGuard guard(&scene.deferState);

        ForEach<Body>(scene, ComponentKind::Physics, [&](Body& c)
        {
            if (!c.started) { c.started = true; c.PhysicsStart(); }
            c.FixedUpdate(fixedDt);
        });
        ForEachSystem(scene, SystemPhase::Physics, fixedDt,
            [](System& c, const float dt) { c.PhysicsUpdate(dt); });
    }

    static void Render(Scene& scene)
    {
        DeferGuard guard(&scene.deferState);

        ForEach<Renderer>(scene, ComponentKind::Render,
            [](Renderer& c) { c.PreRender(); });
        ForEach<Renderer>(scene, ComponentKind::Render,
            [](Renderer& c) { c.Render(); });
        ForEach<Renderer>(scene, ComponentKind::Render,
            [](Renderer& c) { c.PostRender(); });
        ForEachSystem(scene, SystemPhase::Render, 0.0f,
            [](System& c, const float df) { c.RenderUpdate(df); });
    }

    static void SystemUpdate(Scene& scene, const float dt)
    {
        {
            DeferGuard guard(&scene.deferState);
            ForEachSystem(scene, SystemPhase::System, dt,
                [](System& c, const float dt1) { c.SystemTick(dt1); });
        }

        scene.Flush(); // altas y bajas diferidas
    }

private:
    template<typename T, typename F>
    static void ForEach(Scene& scene, const ComponentKind kind, F&& fn)
    {
        for (const auto& entity : scene.GetEntities())
        {
            if (entity->IsDestroyed() || !entity->IsActive())
                continue;

            for (const auto& comp : entity->GetAllComponents())
            {
                if (comp->enabled && !comp->removed && comp->Kind() == kind)
                    fn(static_cast<T&>(*comp));
            }
        }
    }

    template<typename F>
    static void ForEachSystem(Scene& scene, SystemPhase phase, float dt, F&& fn)
    {
        ForEach<System>(scene, ComponentKind::System, [&](System& c)
        {
            if (!HasPhase(c.Phases(), phase))
                return;

            if (!c.started)
            {
                c.started = true;
                c.SystemInit();
            }

            fn(c, dt);
        });
    }
};

#endif // ORIGO_SCHEDULER_H