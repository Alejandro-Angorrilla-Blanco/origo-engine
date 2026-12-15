//
// Created by aangb on 14/12/2026.
//
// DLL mínima para probar Plugin. Solo usa <cstdio>: así no depende de ninguna DLL del compilador.
#include <cstdio>

#if defined(_WIN32)
    #define ORIGO_TEST_EXPORT __declspec(dllexport)
#else
    #define ORIGO_TEST_EXPORT __attribute__((visibility("default")))
#endif

namespace
{
    void Touch(const char* name)
    {
        std::FILE* file = nullptr;
#if defined(_MSC_VER)
        if (fopen_s(&file, name, "wb") != 0)
            return;
#else
        file = std::fopen(name, "wb");
#endif
        if (file)
            std::fclose(file);
    }

    struct Marker
    {
        Marker() { Touch("origo_testplugin_loaded.marker"); }
        ~Marker() { Touch("origo_testplugin_unloaded.marker"); }
    };

    const Marker marker; // constructor al cargar la DLL, destructor al descargarla
}

extern "C" ORIGO_TEST_EXPORT int OrigoTestPluginPing()
{
    return 42;
}