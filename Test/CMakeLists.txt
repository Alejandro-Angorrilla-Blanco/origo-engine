# Un test = un ejecutable que devuelve 0 si pasa. Sin framework.
# Cada test declarado con origo_test entra automáticamente en RunTests.
function(origo_test name)
    add_executable(${name} ${name}.cpp)

    target_link_libraries(${name} PRIVATE OrigoRuntime)

    # MinGW: libstdc++ como DLL usaría su propio operator new y falsearía el contador
    if(MINGW)
        target_link_options(${name} PRIVATE -static-libstdc++ -static-libgcc)
    endif()

    add_test(NAME ${name} COMMAND ${name})

    set_property(GLOBAL APPEND PROPERTY ORIGO_TESTS ${name})
endfunction()

origo_test(MemoryLick)
origo_test(Lifecycle)
origo_test(Reflection)
origo_test(ReflectionGenerator)

get_property(ORIGO_ALL_TESTS GLOBAL PROPERTY ORIGO_TESTS)

add_custom_target(RunTests
        COMMAND
        "${CMAKE_CTEST_COMMAND}"
        --test-dir "${CMAKE_BINARY_DIR}"
        -C $<CONFIG>
        --output-on-failure
        DEPENDS
        ${ORIGO_ALL_TESTS}
        OrigoCLI
        USES_TERMINAL
)