if(NOT DEFINED LOAF_NO_PCH)
    option(LOAF_NO_PCH "Disable precompiled headers" OFF)
endif()

if(LOAF_ENABLE_ANALYZER)
    set(LOAF_NO_PCH ON)
endif()

if(NOT LOAF_NO_PCH)
    file(GENERATE
        OUTPUT "${CMAKE_BINARY_DIR}/pchstub.cpp"
        CONTENT "// intentionally empty\n"
    )
endif()

function(loaf_add_pchset arg_SETNAME)
    if(LOAF_NO_PCH)
        return()
    endif()

    cmake_parse_arguments(PARSE_ARGV 1 arg "" "" "HEADERS;DEPENDENCIES;LIBRARIES;DEFINITIONS")

    set(LIBNAME "loaf-pchset-${arg_SETNAME}")

    add_library(${LIBNAME} STATIC EXCLUDE_FROM_ALL "${CMAKE_BINARY_DIR}/pchstub.cpp")
    set_target_properties(${LIBNAME} PROPERTIES AUTOMOC OFF)
    target_link_libraries(${LIBNAME} PRIVATE ${arg_LIBRARIES})
    if(arg_DEFINITIONS)
        target_compile_definitions(${LIBNAME} PRIVATE ${arg_DEFINITIONS})
    endif()
    foreach(dep IN LISTS arg_DEPENDENCIES)
        target_include_directories(${LIBNAME} SYSTEM PUBLIC
            $<TARGET_PROPERTY:${dep},INTERFACE_INCLUDE_DIRECTORIES>
        )
    endforeach()
    target_precompile_headers(${LIBNAME} PUBLIC ${arg_HEADERS})
endfunction()

function(loaf_pch arg_TARGET)
    if(LOAF_NO_PCH)
        return()
    endif()

    cmake_parse_arguments(PARSE_ARGV 1 arg "" "SET" "")

    set(PCH_TARGET "loaf-pchset-common")
    if(arg_SET AND TARGET "loaf-pchset-${arg_SET}")
        set(PCH_TARGET "loaf-pchset-${arg_SET}")
    endif()

    target_include_directories(${arg_TARGET} SYSTEM PRIVATE
        $<TARGET_PROPERTY:${PCH_TARGET},INTERFACE_INCLUDE_DIRECTORIES>
    )
    target_precompile_headers(${arg_TARGET} REUSE_FROM "${PCH_TARGET}")
endfunction()

loaf_add_pchset(common
    DEPENDENCIES
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::DBus
        Qt6::Network
        Qt6::Concurrent
    LIBRARIES
        loaf_compile_options
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::DBus
        Qt6::Network
        Qt6::Concurrent
    HEADERS
        "${CMAKE_SOURCE_DIR}/cpp/pch/loaf_pch.hpp"
)

loaf_add_pchset(qml
    DEPENDENCIES
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
    LIBRARIES
        loaf_compile_options
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
    HEADERS
        "${CMAKE_SOURCE_DIR}/cpp/pch/loaf_qml_pch.hpp"
)

loaf_add_pchset(qtplugin
    DEPENDENCIES
        Qt6::Core
        Qt6::Qml
    LIBRARIES
        Qt6::Core
        Qt6::Qml
    DEFINITIONS
        QT_DEPRECATED_WARNINGS
        QT_PLUGIN
        QT_STATICPLUGIN
    HEADERS
        "${CMAKE_SOURCE_DIR}/cpp/pch/loaf_plugin_pch.hpp"
)

loaf_add_pchset(m3shapes
    DEPENDENCIES
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
    LIBRARIES
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
    HEADERS
        "${CMAKE_SOURCE_DIR}/cpp/pch/loaf_m3shapes_pch.hpp"
)
