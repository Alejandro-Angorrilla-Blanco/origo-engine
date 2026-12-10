//
// Created by aangb on 08/12/2026.
//
int main(int /*argc*/, char* /*argv*/[])
{
    return 0;
}

/**
*Convenciones (las pocas que cubren el 95 %)

*1. Cero new/delete en código normal.
*   Usa std::make_unique y, solo si hay propiedad compartida real, std::make_shared.
*2. Un dueño, muchos observadores. unique_ptr es el dueño.
*   Quien solo usa el objeto recibe T& o T* sin propiedad (nunca delete sobre ellos).
*3. Contenedores en vez de arrays crudos. std::vector, std::array, std::string.
*   Pasa std::span a las funciones.
*4. RAII para todo recurso, no solo memoria: archivos, handles de Windows, DLLs, mutex.
*   Si tienes LoadLibrary/FreeLibrary en tu PluginLoader, envuélvelo:

*5. Regla del cero.
*   Si tus miembros ya son RAII, no escribas destructor ni constructor de copia/movimiento.
*6. Si una clase tiene destructor propio,
*   aplica la regla de cinco (o = delete la copia).
*7. Destructor virtual en toda clase base con
*   polimorfismo (plugins, componentes ECS).
*8. Ciclos con shared_ptr = leak. Rompe el ciclo con weak_ptr
*   (padre → hijo shared/unique, hijo → padre weak o puntero crudo).
*9. Pools/arenas para datos del ECS en vez de alloc individual.
*
 */