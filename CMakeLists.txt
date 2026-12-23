cmake_minimum_required(VERSION 3.20)
project(rebuildTUI VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

if(WIN32)
    add_compile_definitions(
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _CRT_SECURE_NO_WARNINGS
    )
endif()

option(BUILD_EXAMPLES "Build examples" ${PROJECT_IS_TOP_LEVEL})
option(BUILD_LIBRARY "Build static library" ON)
option(BUILD_EXECUTABLE "Build main executable" OFF)
option(INSTALL_REBUILDTUI "Generate install targets" ${PROJECT_IS_TOP_LEVEL})
option(REBUILDTUI_ENABLE_GRADIENTS "Enable 24-bit RGB gradient text" ${PROJECT_IS_TOP_LEVEL})

set(LIB_SOURCES
    src/core/terminal.cpp
    src/core/framebuffer.cpp
    src/core/input.cpp
    src/theme/gradient.cpp
    src/theme/colors.cpp
    src/ui/navigation_input.cpp
    src/ui/navigation_render.cpp
    src/ui/navigation_builder.cpp
    src/rebuildtui.cpp
)

set(HEADERS
    include/rebuildTUI/rebuildtui.hpp
    include/rebuildTUI/core/terminal.hpp
    include/rebuildTUI/core/framebuffer.hpp
    include/rebuildTUI/core/input.hpp
    include/rebuildTUI/ui/section.hpp
    include/rebuildTUI/ui/section_builder.hpp
    include/rebuildTUI/ui/item.hpp
    include/rebuildTUI/theme/colors.hpp
    include/rebuildTUI/theme/gradient.hpp
    include/rebuildTUI/theme/text.hpp
)

if(BUILD_LIBRARY)
    add_library(rebuildTUI STATIC ${LIB_SOURCES} ${HEADERS})
    add_library(rebuildTUI::rebuildTUI ALIAS rebuildTUI)

    target_include_directories(rebuildTUI PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include/rebuildTUI>
        $<INSTALL_INTERFACE:include>
    )

    if(REBUILDTUI_ENABLE_GRADIENTS)
        target_compile_definitions(rebuildTUI PUBLIC REBUILDTUI_ENABLE_GRADIENTS)
    endif()

    set_target_properties(rebuildTUI PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
    )
endif()

if(BUILD_EXAMPLES)
    file(GLOB EXAMPLE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp")
    foreach(EXAMPLE_FILE ${EXAMPLE_FILES})
        get_filename_component(EXAMPLE_NAME ${EXAMPLE_FILE} NAME_WE)
        if(WIN32 AND EXAMPLE_NAME STREQUAL "system_info")
            continue()
        endif()

        add_executable(${EXAMPLE_NAME} ${EXAMPLE_FILE})
        target_link_libraries(${EXAMPLE_NAME} PRIVATE rebuildTUI)
        set_target_properties(${EXAMPLE_NAME} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        )
    endforeach()
endif()

if(INSTALL_REBUILDTUI)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    install(TARGETS rebuildTUI
        EXPORT rebuildTUITargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    install(DIRECTORY include/rebuildTUI
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        FILES_MATCHING PATTERN "*.hpp"
    )

    configure_package_config_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/cmake/rebuildTUIConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/rebuildTUIConfig.cmake
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rebuildTUI
    )

    write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/rebuildTUIConfigVersion.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY AnyNewerVersion
    )

    install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/rebuildTUIConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/rebuildTUIConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rebuildTUI
    )

    install(EXPORT rebuildTUITargets
        FILE rebuildTUITargets.cmake
        NAMESPACE rebuildTUI::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/rebuildTUI
    )

    export(EXPORT rebuildTUITargets
        FILE ${CMAKE_CURRENT_BINARY_DIR}/rebuildTUITargets.cmake
        NAMESPACE rebuildTUI::
    )
endif()
