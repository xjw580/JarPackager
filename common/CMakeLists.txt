project(common)

find_jni()

my_add_target(${PROJECT_NAME} STATIC false)

link_jni()

target_link_libraries(${PROJECT_NAME} PUBLIC
        imagehlp
        shlwapi
)

if(BUILD_TESTING)
    add_executable(jarcommon_test tests/jarcommon_test.cpp)
    target_link_libraries(jarcommon_test PRIVATE common)
    add_test(NAME jarcommon_test COMMAND jarcommon_test)

    add_executable(packagedexe_test tests/packagedexe_test.cpp)
    target_link_libraries(packagedexe_test PRIVATE common)
    add_test(NAME packagedexe_test COMMAND packagedexe_test)
endif()