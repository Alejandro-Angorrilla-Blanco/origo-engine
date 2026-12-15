cmake_minimum_required(VERSION 3.25)

project(Origo
        VERSION 0.1.0
        DESCRIPTION "Origo Game Engine"
        LANGUAGES CXX
)

# C++ standard
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ORIGO_SANITIZE "Enable ASan + UBSan" OFF)
option(ORIGO_TSAN "Enable ThreadSanitizer (exclusive with ORIGO_SANITIZE)" OFF)

include(FetchContent)

# SYSTEM: sus headers no pasan por tus -Werror
FetchContent_Declare(
        json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.12.0
        GIT_SHALLOW TRUE
        SYSTEM
)

FetchContent_MakeAvailable(json)


# ---- Safety / hardening (se propaga a todo lo que enlace con origo_hardening) ----
add_library(origo_hardening INTERFACE)

if(MSVC)
    target_compile_options(origo_hardening INTERFACE
            /W4 /WX /permissive- /sdl /GS /guard:cf)
    target_link_options(origo_hardening INTERFACE
            /DYNAMICBASE /NXCOMPAT /GUARD:CF)
    if(ORIGO_SANITIZE)
        target_compile_options(origo_hardening INTERFACE /fsanitize=address)
    endif()

elseif(MINGW)
    # GCC/Clang en Windows (PE): sin -pie, sin -z, sin sanitizers de GCC
    target_compile_options(origo_hardening INTERFACE
            -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
            -ftrivial-auto-var-init=zero)
    target_compile_definitions(origo_hardening INTERFACE
            _GLIBCXX_ASSERTIONS)
    target_link_options(origo_hardening INTERFACE
            -Wl,--dynamicbase,--nxcompat,--high-entropy-va)
    if(ORIGO_SANITIZE OR ORIGO_TSAN)
        message(WARNING "Sanitizers no disponibles con MinGW. Usa el generador de Visual Studio (MSVC) o clang-cl.")
    endif()

else()
    # Linux / macOS (ELF / Mach-O)
    target_compile_options(origo_hardening INTERFACE
            -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
            -fstack-protector-strong -ftrivial-auto-var-init=zero
            -fPIE)
    target_compile_definitions(origo_hardening INTERFACE
            $<$<NOT:$<CONFIG:Debug>>:_FORTIFY_SOURCE=3>
            _GLIBCXX_ASSERTIONS)
    target_link_options(origo_hardening INTERFACE
            -pie -Wl,-z,relro,-z,now)

    if(ORIGO_SANITIZE)
        target_compile_options(origo_hardening INTERFACE
                -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(origo_hardening INTERFACE -fsanitize=address,undefined)
    elseif(ORIGO_TSAN)
        target_compile_options(origo_hardening INTERFACE -fsanitize=thread)
        target_link_options(origo_hardening INTERFACE -fsanitize=thread)
    endif()
endif()

# ---- OrigoRuntime (librería) ----
file(GLOB_RECURSE ORIGO_RUNTIME_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Engine/Runtime/*.cpp")

add_library(OrigoRuntime STATIC ${ORIGO_RUNTIME_SOURCES})
target_include_directories(OrigoRuntime PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/Engine/Public")
target_link_libraries(OrigoRuntime
        PUBLIC origo_hardening
        PRIVATE nlohmann_json::nlohmann_json
)

# ---- OrigoCLI (ejecutable) ----
file(GLOB_RECURSE ORIGO_CLI_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Engine/CLI/*.cpp")

add_executable(OrigoCLI ${ORIGO_CLI_SOURCES})
target_link_libraries(OrigoCLI PRIVATE OrigoRuntime)

# ---- OrigoEditor (ejecutable) ----
file(GLOB_RECURSE ORIGO_EDITOR_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/Engine/Editor/*.cpp")

add_executable(OrigoEditor ${ORIGO_EDITOR_SOURCES})
target_link_libraries(OrigoEditor PRIVATE OrigoRuntime)

# ---- Tests ----
enable_testing()
add_subdirectory(Test)