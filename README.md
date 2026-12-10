# Origo Engine — Documento técnico de diseño
> Borrador 0.2 · 5 de diciembre de 2026 · Origo Games
## 1. Resumen y principios
Origo Engine es un motor de videojuegos 2D y 3D en C++20 con editor propio, CLI (origo) y un runtime compartido (OrigoRuntime). Este documento describe el diseño completo hasta la versión 1.0, indica qué existe hoy, qué falta y qué decisiones siguen abiertas (sección 19).
### Objetivos
- Un proyecto general, como Unity, cuyas escenas y prefabs son 2D o 3D por separado, como en Godot. Así cada editor de escena se especializa en su dimensión.
- ECS completo sobre EnTT: componentes descritos en un registro, serializables, editables en el Inspector y accesibles desde scripts.
- Simulación controlada y determinista, con pasos fijos, fases y sistemas sustituibles por nombre, para 2D y 3D.
- Renderizado 2D y 3D completos sobre una sola API gráfica (SDL_GPU).
- Motor modificable: si un bug es del motor, el proyecto lo corrige sin esperar (sustituir sistemas, Overrides/, detach).
- Seguridad: nada de un proyecto ajeno se ejecuta sin autorización, y todo archivo del usuario se valida y falla sin dañar el estado.
- Herramientas de equipo: Git integrado y SQLite local.
Fuera de alcance por ahora: red y multijugador, editor visual de shaders, consolas, tienda de assets.
### Principios
1.  Datos antes que UI: lo que hace el editor pasa por el core y tiene test.
2.  Lo mínimo que funcione; se añade cuando hay un caso real.
3.  Licencias permisivas (MIT, zlib, BSD, dominio público). Nada de GPL ni LGPL.
4.  Una carga que falla deja el estado como estaba.
5.  Rutas en UTF-8 de extremo a extremo (Utf8Path.h).
6.  Todo singleton vive en OrigoRuntime, nunca en un plugin ni en un ejecutable; si no, cada módulo vería una copia distinta.
### Estado actual
|Área|Hecho|Pendiente|
|---|---|---|
|ECS|`Id`, `Name`, `Transform`, `Transform2D`, `UnknownXml`; creación según la dimensión|Registro por nombre, `Parent`, componentes de render, física y UI|
|Escenas|XML con `SceneIO`, dimensión por escena, ids estables|Extensión `.scene`, referencias a assets por GUID, prefabs|
|Proyectos|`*.project`, plantillas 3D, 2D y Empty|Tipo de proyecto, dependencias, Git|
|Simulación|`Simulation` con paso fijo; `Systems` sustituibles por nombre|Fases, físicas, entrada, audio, varias escenas
|Plugins|DLL con auto-registro; carpeta `Plugins/` del proyecto; `Overrides/`|SDK, versión de ABI, componentes desde plugins
|Render|Dibujo de la UI con SDL_Renderer|Render2D y Render3D sobre SDL_GPU
|CLI|`templates`, `new`, `scenes`, `play`|`build`, `export`, `detach`, `git`, paquetes
|Editor|Hub, Jerarquía, Inspector, Consola|Scene Viewer, assets, Play real, deshacer
|Pruebas|13 tests con `RunTests`|Imágenes de referencia, CI
## 2. Arquitectura

```mermaid
flowchart TB
    CLI["origo (CLI)"]
    EDITOR["OrigoEditor"]
    GAME["juego exportado"]

    RUNTIME["OrigoRuntime<br/>(una sola DLL)"]

    CLI --> RUNTIME
    EDITOR --> RUNTIME
    GAME --> RUNTIME

    subgraph MODULES["OrigoRuntime"]
        direction LR
        CORE["Core"]
        SCENE["Scene"]
        SIM["Sim"]
        RENDER["Render"]
        ASSETS["Assets"]
        SCRIPT["Script"]
        DATA["Data"]
        VCS["Vcs"]
    end

    RUNTIME --> MODULES

    MODULES --> EXT["Plugins del proyecto (DLL)<br/>y scripts en lenguajes habilitados"]

    style RUNTIME fill:#2563eb,color:#fff,stroke:#1d4ed8
    style MODULES fill:#1e293b,color:#fff,stroke:#475569
    style EXT fill:#166534,color:#fff,stroke:#15803d
```

|Módulo|Responsabilidad|Depende de|
|---|---|---|
|Core|Proyectos, plantillas, plugins, `Systems`, rutas, log|—|
|Scene|Componentes, `ComponentRegistry`, `SceneIO`, prefabs|Core|
|Sim|`Simulation`, fases, físicas, entrada, tiempo, audio|Scene|
|Render|`RenderDevice`, `Renderer2D`, `Renderer3D`, recursos de GPU|Scene, Assets|
|Assets|Importadores, GUID, caché, carga asíncrona|Core|
|Script|API común de scripting y conexión con los plugins de lenguaje|Sim, Scene|
|Data|SQLite|Core|
|Vcs|Git y proveedores|Core|
|Editor|Paneles, Scene Viewer, deshacer (solo en `OrigoEditor`)|Todos|
### Reglas
- `OrigoRuntime` es una DLL compartida. Hoy exporta todos los símbolos; antes de la 1.0 solo exportará la API del SDK, marcada con `ORIGO_API` y versionada.
- El editor edita datos y nunca ejecuta el código de un juego. Play lanza `origo play` como proceso aparte (el `origo` compilado con el motor local del proyecto si usa `Engine/`).
- Un plugin, el editor y el juego deben compilarse con el mismo compilador, la misma configuración (Debug o Release) y la misma versión de `OrigoRuntime`. Es lo que permite pasar `std::string` o `std::vector` entre módulos. La versión se comprueba al cargar (sección 8).
- Hilos: el principal tiene la ventana, la entrada y el envío de render; los trabajadores hacen assets, importación, Git y base de datos. El `entt::registry` no es seguro entre hilos: solo lo toca el hilo de simulación y los demás se comunican por colas.
## 3. Proyectos y formatos de archivo
```
MiJuego/
  MiJuego.project     nombre, tipo, versión del motor y escena inicial
  Plugins/            plugins habilitados para este proyecto
  Engine/             solo si se ejecuta `origo detach`; código fuente local del motor
  Overrides/          solo si se usa `origo override`; sustituciones por ruta relativa
  .origo/             caché y ajustes locales: assets.db, trust.xml (no se versiona)
  .gitignore  .gitattributes

`Scenes/`, `Prefabs/`, `Scripts/` y `Assets/` son convenciones recomendadas, no carpetas obligatorias ni creadas automáticamente. El desarrollador puede organizar escenas, prefabs, scripts y assets en cualquier ubicación dentro del proyecto. Origo reconoce los archivos por su extensión y por los metadatos de importación, no por el nombre de la carpeta.
```
**Tipos de archivo**. El contenido es XML (pugixml) y la raíz identifica el tipo. La extensión elige el importador; si extensión y raíz no coinciden, es un error.
|Tipo|Extensión|Raíz|Nota|
|------|-----------|------|------|
|Proyecto|.project|<Project>|MiJuego.project|
|Escena|.scene|<Scene>|2D o 3D|
|Prefab|.entity|<Prefab>|un árbol de entidades|
|Material|.material|<Material>|shader y parámetros|
|Metadatos|.<archivo>.meta|<Meta guid>|GUID y ajustes de importación|
|Mapa de entrada|.inputmap|<InputMap>|acciones y teclas|
|Plantilla|.template.origo|<Template>|dentro de una carpeta|
|Script|Extensión propia del lenguaje (`.c`, `.cpp`, `.rs`, `.py`, etc.)|-|código fuente gestionado por el plugin de lenguaje correspondiente|
|Base de datos|.db|-|SQLite|

### Extensión de archivos

**Por qué `.scene` y no `.scene.xml`.**

Una extensión propia deja claro el tipo y evita nombres largos.

El coste es que los editores de texto no resaltan XML; se compensa asociando `*.scene` a XML en la configuración del editor (se genera un `.editorconfig` y una nota para VS Code).

La migración es mecánica:

1. `kSceneExtension` cambia a `.scene`.
2. `ListScenes` acepta las dos extensiones durante una versión.
3. `origo migrate` renombra los archivos.
4. Las plantillas y los tests se actualizan.

### Modificación del motor desde el proyecto

El proyecto puede modificar el motor de dos formas, según el alcance del cambio.

#### `Overrides/`: sustituir archivos concretos

`Overrides/` no se crea automáticamente. Se crea cuando el desarrollador solicita extraer un archivo concreto del motor mediante el CLI:

```bash
origo override Runtime/Render/Render3D.rs
```

El CLI localiza ese archivo en el código fuente de la versión del motor utilizada y copia una versión editable a:

```text
Overrides/
  Runtime/
    Render/
      Render3D.rs
```

La ruta relativa se conserva. Durante la compilación, el archivo de `Overrides/` sustituye al archivo original correspondiente. No es necesario copiar el resto del motor.

#### `Engine/`: copia local del motor

`Engine/` tampoco se crea automáticamente. Se prepara mediante:

```bash
origo detach
```

La operación desancla el motor del proyecto y coloca una copia local de su código fuente en `Engine/`. A partir de ese momento, el desarrollador puede modificar directamente el motor y compilar el proyecto contra esa versión local.

`Overrides/` está pensado para cambios selectivos; `Engine/`, para desarrollar una variante propia del motor.

### Versionado

Cada formato lleva una propiedad `version` entera.

Una versión anterior se migra por una cadena de funciones (1 a 2, 2 a 3); una versión posterior se rechaza con un mensaje claro.

Toda escritura es atómica: se escribe a un `.tmp` y se renombra, para que un fallo no deje un archivo a medias.

### Identidad

- Las entidades tienen un `Id` u64 estable por escena (el mayor más uno, nunca reutilizado dentro de una sesión).
- Los assets tienen un GUID de 128 bits guardado en su `.meta`.
- Los componentes lo referencian como `guid:...` y la ruta solo es informativa.
- Mover un asset desde el editor mantiene su GUID.

### Prefabs

Un prefab es un archivo con un árbol de entidades de una sola dimensión.

Una instancia en una escena es la entidad raíz con un componente:

```cpp
PrefabInstance {
    prefab,
    rootLocalId
}
```

Además, contiene una lista de sobrescrituras:

```text
(idLocal, componente, campo) -> valor
```

#### Instanciación y actualización

1. Al instanciar, los IDs locales se reasignan con un mapa.
2. Al cambiar el prefab se reaplican las sobrescrituras.
3. Se pueden revertir las sobrescrituras o desvincular la instancia.

Un prefab 2D solo se instancia en escenas 2D, salvo los de UI.

### Plantillas

Una carpeta con `template.origo` más los archivos del proyecto.

Se sustituyen las siguientes variables (con escape de XML):

- `{{name}}`
- `{{guid}}`
- `{{engineVersion}}`

#### Plantillas disponibles

- Plantillas de juego:
  - 3D.
  - 2D.
  - Empty.
  - VR (cuando exista soporte XR).
- Plantilla de plugin (sección 8).
- Acción «guardar este proyecto como plantilla».

Cualquiera puede añadir una carpeta a `Templates/`.

---

## 4. ECS y sistema de componentes

### Entidades

`entt::entity` en tiempo de ejecución e `Id` estable para guardar y para referenciar desde scripts y archivos.

#### Componentes de base

Todas las entidades tienen los siguientes componentes:

| Componente | Descripción |
|---|---|
| `Id` | Identificador estable de la entidad. |
| `Name` | Nombre de la entidad. |
| `Enabled` | Excluye la entidad de los sistemas cuando está deshabilitada. |
| `Parent` | Relación con la entidad padre. La lista de hijos se deriva y conserva el orden. |
| `Layer` | Capa de la entidad. |
| `UnknownXml` | Conserva tal cual lo que el motor no conoce. |

#### Regla de jerarquía

- Una entidad 2D solo cuelga de otra entidad 2D.
- Una entidad 3D solo cuelga de otra entidad 3D.
- Una raíz 2D dentro de una escena 3D es la UI.

### Catálogo de componentes

| Grupo | Componentes |
|---|---|
| **3D** | `Transform`, `GlobalTransform` (calculado), `Camera`, `MeshRenderer`, `Light`, `RigidBody3D`, `Collider3D`, `CharacterController3D` |
| **2D** | `Transform2D`, `GlobalTransform2D`, `Camera2D`, `Sprite`, `SpriteAnimator`, `TileMap`, `RigidBody2D`, `Collider2D`, `Text2D` |
| **UI (2D)** | `UIRect` (anclas, pivote, desplazamiento), `UIImage`, `UIText`, `UIButton`, `UILayout` |
| **Comunes** | `AudioSource`, `AudioListener`, `Animator`, `Script`, `PrefabInstance` |

### ComponentRegistry

**`ComponentRegistry`.** Vive en `OrigoRuntime`. Cada componente se registra con un nombre único, una dimensión (2D, 3D o cualquiera), una tabla de campos y funciones para crear, obtener, comprobar y quitar:

```cpp
struct FieldInfo {
    std::string name;
    FieldType type;      // Bool, Int, Float, String, Vec2, Vec3, Color, Enum, AssetRef, EntityRef
    std::size_t offset;  // dentro del struct
    FieldFlags flags;    // Hidden, ReadOnly, Range(min, max), Tooltip
};

struct ComponentInfo {
    std::string name;                 // clave en XML, scripts y Inspector
    Dimension dimension;
    std::vector<FieldInfo> fields;
    std::vector<std::string> requires;
    void* (*emplace)(entt::registry&, entt::entity);
    void* (*get)(entt::registry&, entt::entity);
    bool  (*has)(const entt::registry&, entt::entity);
    void  (*remove)(entt::registry&, entt::entity);
};
```

A partir de la tabla de campos, y sin código extra, se obtienen:

- Lectura y escritura XML.
- Inspector.
- Sobrescrituras de prefab.
- Scripts (leer y escribir campos por nombre).
- Comandos de deshacer.

Un componente con estructura compleja puede aportar sus propias funciones de guardar y cargar.

Si dos componentes usan el mismo nombre, se conserva el primero y se registra un error. Los plugins usan un prefijo (`Acme.Health`).

#### Reflexión

Se usan tablas de campos propias y no `entt::meta`: son sencillas y no dependen de contextos globales por DLL, que son un problema conocido de `entt::meta`.

Si más adelante se migra, la API del registro no cambia.

#### Eventos

Un `entt::dispatcher` por simulación para eventos de juego:

- Colisión.
- Escena cargada.
- Entidad destruida.

Los observadores `on_construct` y `on_destroy` del registro mantienen cuentas internas, por ejemplo, crear y destruir los cuerpos de física.

#### Reglas para quien escriba componentes

- Datos simples y movibles.
- Sin punteros a otras entidades (usar `EntityRef`, que guarda el `Id`).
- No asumir que un `entt::entity` sigue vivo entre fotogramas sin comprobarlo con `valid()`.

## 5. Simulación

### Mundo

`Simulation` tiene un `World`:

- El `entt::registry`.
- La información de la escena.
- Los recursos compartidos en `registry.ctx()`:
  - `Time`.
  - `Input`.
  - El mundo de física.
  - El audio.
  - Un generador aleatorio con semilla.

La dimensión de la escena elige los motores:

| Dimensión | Física | Renderizado |
|---|---|---|
| 2D | Box2D | `Renderer2D` |
| 3D | Jolt | `Renderer3D` |

Las entidades de UI se simulan y dibujan en una capa propia sobre cualquiera de las dos.

Más adelante habrá escenas aditivas, cada una con su registro, para cargar por trozos.

### Bucle

Paso fijo de 1/60 s por defecto (se configura en `Project.origo`), con un máximo de cinco pasos de recuperación por fotograma:

```text
fotograma:
  leer eventos de SDL -> instantánea de entrada
  acumulador += tiempo real * escala de tiempo

  mientras acumulador >= paso fijo (hasta el máximo):
      FixedPre   scripts OnFixedUpdate, fuerzas, controladores
      Physics    avanzar Box2D o Jolt y copiar transformadas
      FixedPost  eventos de colisión

  Update         scripts OnUpdate, animación, IA, juego
  Late           cámaras que siguen, layout de UI
  Prepare        GlobalTransform, listas de visibilidad
  Render(alfa)   interpola entre los dos últimos estados fijos
```

### Sistemas

Cada sistema se registra con:

- Nombre.
- Fase.
- Restricciones `before` y `after` por nombre.

El orden se calcula por orden topológico y los empates se resuelven por nombre, así que es siempre el mismo.

Registrar otro sistema con el mismo nombre lo sustituye y conserva su fase y sus restricciones. Es el mecanismo para corregir un bug del motor o acelerarlo desde un plugin.

Se ampliará `Systems` (hoy `Set` y `Run`) con:

```cpp
Add(nombre, fase, función, restricciones)
```

#### Sistemas del motor

Todos sustituibles:

- `Hierarchy`
- `Transform`
- `Physics2D`
- `Physics3D`
- `Scripts`
- `Animation`
- `Audio`
- `UILayout`
- `Culling`

### Control

Operaciones disponibles:

```cpp
Step(dt);
Pause();
Resume();
StepOnce();
SetTimeScale();
Reset();
```

Cambiar de escena, crear y destruir entidades se hacen mediante un buffer de órdenes que se aplica en los límites de fase, para no invalidar iteradores.

Los sistemas pueden declarar que solo se ejecutan en una dimensión.

### Determinismo

Se aplican las siguientes reglas:

- Paso fijo.
- Un generador aleatorio por mundo con semilla.
- Ningún reloj de pared dentro de los sistemas.
- Entidades creadas y cargadas en orden de `Id`.
- Configuración determinista de las bibliotecas de física.

Con la misma entrada grabada se obtiene el mismo resultado en la misma plataforma. La física entre plataformas distintas solo se garantiza con Jolt en modo determinista.

### Entrada

SDL entrega teclado, ratón, gamepad y táctil a un `InputState`.

Las acciones con nombre (`Jump`, `Horizontal`) se definen en `.inputmap` con:

- Teclas.
- Botones.
- Ejes.
- Zonas muertas.

Se puede grabar y reproducir la entrada para tests de extremo a extremo.

### Tiempo y audio

`Time` contiene:

- `dt`
- `fixedDt`
- `elapsed`
- `frame`
- `scale`

El audio usa SDL3_mixer: `AudioSource` y `AudioListener`, con atenuación por distancia y panorámica en 3D, sin espacialización en 2D.

### Errores

Una excepción de un sistema o un error de script se registra con el nombre del sistema y no cierra el juego.

Tras N fallos consecutivos (configurable), el sistema se desactiva y se avisa en la Consola.

Las comprobaciones internas (`assert`) detienen el programa en Debug.

### Sin ventana

`origo play --frames N` ejecuta el mismo bucle con un `RenderDevice` nulo.

Es lo que usan los tests y la integración continua.

---

## 6. Renderizado

### API

SDL_GPU (SDL3): una sola interfaz sobre Vulkan, D3D12 y Metal.

Capas:

1. **`RenderDevice`:** buffers, texturas, pipelines y buffers de comandos. Hay una versión nula para tests.
2. **`Renderer2D` y `Renderer3D`:** cada uno dibuja una escena en un `RenderTarget`.
3. **`UiRenderer`:** la capa de UI, dibujada al final sobre cualquiera de los dos.
4. **Presentación:** en la ventana o en el panel del Scene Viewer.

### Recursos

Los recursos se gestionan mediante:

- `TextureCache`
- `MeshCache`
- `MaterialCache`

Están indexados por GUID, con conteo de referencias, descarga diferida y subida a GPU por una cola de copia.

### Render2D

- **Cámara:** `Camera2D` ortográfica con zoom y `pixelsPerUnit`.
- **Sprites:** agrupados por lotes. Se ordenan por (capa, orden, material, textura) y se escriben en un buffer dinámico de quads, con un dibujo por lote. Los atlas se empaquetan al importar.
- **Propiedades:** un sprite tiene color, volteo, pivote y rectángulo de origen.
- **TileMap:** organizado por trozos.
- **Texto:** glifos de SDL3_ttf en un atlas de glifos.
- **Pixel-perfect:** opción de ajuste a píxel y escala entera.

Las luces y partículas 2D se incorporarán en hitos posteriores.

### Render3D

- **Renderer:** hacia delante con cámara perspectiva u ortográfica.
- **Materiales:** PBR metálico-rugoso (color, metálico, rugosidad, normal, emisivo, oclusión).
- **Iluminación:**
  - Luz direccional (con sombras en cascadas).
  - Luz puntual.
  - Luz focal.
  - Iluminación por imagen con un cubemap.
- **Optimización:**
  - Descarte por frustum con AABB.
  - Opacos de cerca a lejos.
  - Transparentes de lejos a cerca.
  - Instancing por (malla, material).
- **Otros:** skybox y MSAA.

#### Funcionalidades posteriores

- Tonemapping y bloom.
- Animación esquelética.

#### Importación de modelos

Modelos glTF 2.0 importados a un formato binario interno (`.omesh`) en la caché, no editable.

### Shaders

HLSL en `Engine/Shaders/`, compilado a SPIR-V, DXIL y MSL con SDL_shadercross durante el build de CMake y embebido con CMRC.

Los materiales eligen el shader por nombre y las variantes por palabras clave.

### Integración con el editor

El Scene Viewer renderiza la escena en un `RenderTarget` y lo muestra en su panel.

#### Problema

Una ventana de SDL no puede mezclar `SDL_Renderer` y SDL_GPU, y hoy la UI del editor usa `SDL_Renderer`.

#### Opciones

**(a)** Crear el renderer sobre el dispositivo GPU con `SDL_CreateGPURenderer` y compartir texturas (disponible en SDL 3.4, hay que verificarlo).

**(b)** Pasar la UI del editor a SDL_GPU con un pintor propio.

**(c)** Mostrar el juego solo en su propia ventana.

#### Recomendación

Un spike de un día con (a) y, si no funciona, (b).

### Gizmos y selección

- **Gizmos:** pipeline de líneas para gizmos y rejilla.
- **Selección:** una pasada que escribe el `Id` en un buffer; para empezar, un rayo contra los AABB.

### Pruebas

La ordenación, el descarte y el agrupado por lotes son funciones puras con tests.

El resultado completo se compara con imágenes de referencia, renderizadas fuera de pantalla con un backend por software en CI y con tolerancia.


---

## 7. Scripting y lenguajes

### Objetivo

El desarrollador puede escribir la lógica del juego en cualquiera de los lenguajes compatibles y mezclar varios lenguajes dentro del mismo proyecto. No existe un lenguaje principal obligatorio.

Origo no obliga a crear un sistema de módulos separado para los scripts. Los lenguajes se integran mediante plugins: todo mecanismo que amplía el motor o incorpora soporte para una tecnología se trata como plugin.

El objetivo es que el desarrollador escriba sus archivos de código y que Origo gestione su detección, compilación o ejecución y conexión con la API del motor. No debe tener que crear un manifiesto `module.origo` ni configurar manualmente los puentes entre el lenguaje y ECS.

### Plugins de lenguaje

Los lenguajes se proporcionan mediante plugins. Origo distribuye oficialmente plugins para estas familias:

- **Familia C:** C y C++.
- **Rust.**
- **Python.**

Estos plugins oficiales se incluyen y mantienen con Origo, pero siguen el mismo modelo de integración que los demás plugins. El desarrollador habilita únicamente los lenguajes que vaya a utilizar. Si necesita otro lenguaje, puede añadir un plugin que proporcione su integración.

La presencia de un plugin de lenguaje habilitado permite a Origo reconocer y gestionar los archivos de ese lenguaje dentro del proyecto.

### Mezcla de lenguajes

Un mismo juego puede utilizar varios lenguajes a la vez. Por ejemplo:

```text
MiJuego/
  MiJuego.project
  Gameplay/
    Player.cpp
    Enemy.rs
    Inventory.py
  World/
    Main.scene
  Resources/
    Textures/
    Audio/
  Plugins/
```

Las carpetas del ejemplo son convenciones elegidas por el desarrollador. No son requisitos del motor.

Los scripts escritos en distintos lenguajes pueden trabajar sobre el mismo mundo ECS y acceder a las capacidades que exponga la API de Origo. El lenguaje de un archivo se identifica por su extensión y por el plugin que lo gestiona.

### API común de Origo

Origo define una API común a nivel conceptual. Cada plugin de lenguaje proporciona la adaptación correspondiente a las convenciones y capacidades de ese lenguaje.

La API debe ofrecer, como mínimo, acceso coherente a:

- Entidades.
- Lectura y escritura de componentes registrados en `ComponentRegistry`.
- Creación y destrucción de entidades mediante las órdenes seguras de la simulación.
- Eventos del juego.
- Entrada y acciones definidas en `.inputmap`.
- Tiempo y fases de simulación.
- Carga y cambio de escenas.
- Referencias a assets.

Los nombres, tipos y convenciones idiomáticas pueden variar entre lenguajes, pero las operaciones disponibles y su significado deben mantenerse coherentes.

No se exige que todos los lenguajes tengan idéntico rendimiento ni idénticas capacidades internas. Cada plugin es responsable de resolver las diferencias de compilación, ejecución, representación de datos y comunicación con el runtime.

### Descubrimiento y organización de archivos

No existe una carpeta `Scripts/` obligatoria. Puede utilizarse como convención, pero los archivos de código pueden estar en cualquier carpeta del proyecto.

Origo descubre los archivos compatibles por su extensión y consulta al plugin de lenguaje correspondiente. La estructura de carpetas no determina el lenguaje ni el modo de ejecución.

El desarrollador no tiene que declarar individualmente cada archivo en un manifiesto. La configuración necesaria para un lenguaje debe resolverse desde su plugin y las opciones generales del proyecto, evitando exigir un archivo `module.origo` por módulo o script.

### Compilación y ejecución

Cada plugin de lenguaje se encarga de las particularidades de su lenguaje:

- Detectar los archivos que le corresponden.
- Preparar el entorno de compilación o ejecución.
- Compilar cuando el lenguaje lo requiera.
- Cargar o ejecutar el código en el runtime.
- Exponer la API de Origo.
- Traducir y comunicar errores al motor y a la Consola.

Los detalles concretos de los entornos, procesos, sandbox y formatos de artefactos quedan definidos por cada plugin y por las decisiones de implementación de su SDK.

### Integración con ECS y simulación

Los scripts participan en las fases de simulación ya definidas en la sección 5. Las operaciones de actualización fija y actualización por fotograma deben respetar el orden del bucle:

- `OnFixedUpdate`: lógica que debe ejecutarse en el paso fijo.
- `OnUpdate`: lógica que se ejecuta en la actualización normal.
- `OnDestroy`: limpieza cuando se destruye o se retira la instancia del script, cuando corresponda.

El componente `Script` representa la vinculación de lógica ejecutable a una entidad. Su representación serializada debe identificar el archivo o recurso de script y los datos editables asociados, sin asumir que todos los lenguajes comparten el mismo formato de propiedades.

Los scripts acceden a los componentes mediante la API común y el `ComponentRegistry`; no deben manipular directamente el almacenamiento interno de EnTT desde otros hilos.

### Errores y aislamiento

Los errores de compilación, carga o ejecución se comunican mediante el sistema de log y la Consola, identificando el lenguaje, el archivo y, cuando sea posible, la línea del error.

Un error de script no debe cerrar el juego. Se aplican las reglas de tolerancia a fallos descritas en la sección 5. Los límites de permisos y aislamiento dependen del tipo de plugin y de su entorno de ejecución, conforme a la política de seguridad de plugins.

### Configuración del proyecto

El proyecto solo necesita habilitar los plugins de lenguaje que utiliza. No se crea un manifiesto independiente para cada script ni para cada módulo de código.

Los plugins de lenguaje pueden aportar opciones de configuración cuando sean necesarias, pero la configuración común del proyecto debe permanecer centralizada en `MiJuego.project` o en los ajustes propios del plugin.

### Decisiones pendientes

- Definir el formato exacto del componente `Script` y cómo representa las propiedades editables de cada lenguaje.
- Definir el mecanismo de generación y distribución de bindings para la API común.
- Definir qué lenguajes se ejecutan dentro del proceso y cuáles pueden utilizar un proceso o runtime separado.
- Definir la estrategia de depuración, recarga en caliente y gestión de estado al recompilar.
- Definir los límites de seguridad y permisos de cada entorno.
- Definir cómo se resuelven dependencias externas de cada lenguaje sin exigir configuración manual innecesaria.
