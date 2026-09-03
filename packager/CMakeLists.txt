project(packager VERSION 1.0.0 LANGUAGES CXX)

set(PACKAGER_CORE_SOURCES
        src/nativepackageconfig.cpp
        src/exeparametereditor.cpp
        src/packagercore.cpp
        src/exeparametercli.cpp
        src/wicimage.cpp
)

add_library(packager_core STATIC ${PACKAGER_CORE_SOURCES})
target_include_directories(packager_core PUBLIC "include")
target_link_libraries(packager_core PUBLIC
        common
        ole32
        windowscodecs
)

add_executable(packager_cli
        src/exeparametercli_main.cpp
        app.rc
)
target_link_libraries(packager_cli PRIVATE
        packager_core
        std_lib
)
set_target_properties(packager_cli PROPERTIES OUTPUT_NAME "packager-cli")
add_dependencies(packager_cli launcher attacher)
add_custom_command(TARGET packager_cli POST_BUILD
        COMMAND $<TARGET_FILE:attacher> $<TARGET_FILE:packager_cli> $<TARGET_FILE:launcher>
        COMMENT "为纯CLI程序附加启动器"
        VERBATIM
)

if(BUILD_PACKAGER_GUI)
    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core Gui Widgets)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets)

    add_executable(${PROJECT_NAME}
            src/main.cpp
            src/jarpackager.cpp
            src/packageradapter.cpp
            src/packageconfig.cpp
            include/jarpackager.h
            include/packageconfig.h
            ui/jarpackager.ui
            app.rc
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE
            Qt${QT_VERSION_MAJOR}::Core
            Qt${QT_VERSION_MAJOR}::Gui
            Qt${QT_VERSION_MAJOR}::Widgets
            packager_core
            std_lib
            shell32
    )
    target_include_directories(${PROJECT_NAME} PRIVATE
            "include"
            ${CMAKE_CURRENT_BINARY_DIR}
    )
    set_target_properties(${PROJECT_NAME} PROPERTIES
            AUTOMOC ON
            AUTORCC ON
            AUTOUIC ON
            AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui"
            MACOSX_BUNDLE TRUE
            WIN32_EXECUTABLE TRUE
            VERSION ${PROJECT_VERSION}
    )
    add_dependencies(${PROJECT_NAME} launcher attacher)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND $<TARGET_FILE:attacher> $<TARGET_FILE:${PROJECT_NAME}> $<TARGET_FILE:launcher>
            COMMENT "为GUI程序附加启动器"
            VERBATIM
    )

    if(WIN32 AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
        set(DEBUG_SUFFIX)
        if(MSVC AND CMAKE_BUILD_TYPE MATCHES "Debug")
            set(DEBUG_SUFFIX "d")
        endif()

        if(NOT EXISTS "${QT_INSTALL_PATH}/bin")
            set(QT_INSTALL_PATH "${QT_INSTALL_PATH}/..")
            if(NOT EXISTS "${QT_INSTALL_PATH}/bin")
                set(QT_INSTALL_PATH "${QT_INSTALL_PATH}/..")
            endif()
        endif()

        if(EXISTS "${QT_INSTALL_PATH}/plugins/platforms/qwindows${DEBUG_SUFFIX}.dll")
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/platforms/")
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy
                    "${QT_INSTALL_PATH}/plugins/platforms/qwindows${DEBUG_SUFFIX}.dll"
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/platforms/")
        endif()

        if(EXISTS "${QT_INSTALL_PATH}/plugins/styles")
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/styles/")
            file(GLOB STYLE_DLLS "${QT_INSTALL_PATH}/plugins/styles/*${DEBUG_SUFFIX}.dll")
            foreach(STYLE_DLL ${STYLE_DLLS})
                add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                         COMMAND ${CMAKE_COMMAND} -E copy
                         "${STYLE_DLL}"
                         "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/styles/")
            endforeach()
        endif()

        if(EXISTS "${QT_INSTALL_PATH}/plugins/imageformats")
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/imageformats/")
            file(GLOB IMAGE_DLLS "${QT_INSTALL_PATH}/plugins/imageformats/*${DEBUG_SUFFIX}.dll")
            foreach(IMAGE_DLL ${IMAGE_DLLS})
                add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                         COMMAND ${CMAKE_COMMAND} -E copy
                         "${IMAGE_DLL}"
                         "$<TARGET_FILE_DIR:${PROJECT_NAME}>/plugins/imageformats/")
            endforeach()
        endif()

        foreach(QT_LIB Core Gui Widgets)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${QT_INSTALL_PATH}/bin/Qt${QT_VERSION_MAJOR}${QT_LIB}${DEBUG_SUFFIX}.dll"
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>")
        endforeach()
    endif()
endif()

if(BUILD_TESTING)
    add_executable(nativepackageconfig_test tests/nativepackageconfig_test.cpp)
    target_link_libraries(nativepackageconfig_test PRIVATE packager_core)
    add_test(NAME nativepackageconfig_test COMMAND nativepackageconfig_test)

    add_executable(packager_cli_test tests/packager_cli_test.cpp)
    target_link_libraries(packager_cli_test PRIVATE
            packager_core
            std_lib
    )
    add_dependencies(packager_cli_test packager_cli)
    add_test(NAME packager_pure_cli_test COMMAND packager_cli_test $<TARGET_FILE:packager_cli>)

    add_executable(wicimage_test tests/wicimage_test.cpp)
    target_link_libraries(wicimage_test PRIVATE packager_core)
    add_test(NAME wicimage_test COMMAND wicimage_test)

    if(BUILD_PACKAGER_GUI)
        add_executable(temporaryexe_test tests/temporaryexe_test.cpp)
        target_link_libraries(temporaryexe_test PRIVATE
                Qt${QT_VERSION_MAJOR}::Core
                common
        )
        add_test(NAME temporaryexe_test COMMAND temporaryexe_test)

        add_executable(packager_cancel_test
                tests/packager_cancel_test.cpp
                src/jarpackager.cpp
                src/packageradapter.cpp
                src/packageconfig.cpp
                include/jarpackager.h
                ui/jarpackager.ui
        )
        set_target_properties(packager_cancel_test PROPERTIES
                AUTOMOC ON
                AUTORCC ON
                AUTOUIC ON
                AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui"
        )
        target_link_libraries(packager_cancel_test PRIVATE
                Qt${QT_VERSION_MAJOR}::Core
                Qt${QT_VERSION_MAJOR}::Gui
                Qt${QT_VERSION_MAJOR}::Widgets
                packager_core
                std_lib
        )
        target_include_directories(packager_cancel_test PRIVATE
                "include"
                ${CMAKE_CURRENT_BINARY_DIR}
        )
        add_dependencies(packager_cancel_test launcher attacher)
        add_custom_command(TARGET packager_cancel_test POST_BUILD
                COMMAND $<TARGET_FILE:attacher> $<TARGET_FILE:packager_cancel_test> $<TARGET_FILE:launcher>
                COMMENT "为取消测试附加启动器"
                VERBATIM
        )
        add_test(NAME packager_cancel_test
                COMMAND packager_cancel_test "${CMAKE_CURRENT_SOURCE_DIR}/favicon.ico")

        add_dependencies(packager_cli_test packager)
        add_test(NAME packager_gui_cli_test COMMAND packager_cli_test $<TARGET_FILE:packager>)
    endif()
endif()
