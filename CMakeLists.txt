cmake_minimum_required(VERSION 3.25)

project(hertzlocker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.11.2 EXACT REQUIRED COMPONENTS Core Widgets Multimedia)

include(CTest)
include(GNUInstallDirs)

if(BUILD_TESTING)
    find_package(Qt6 6.11.2 EXACT REQUIRED COMPONENTS Test)
endif()

find_path(LAME_INCLUDE_DIR NAMES lame/lame.h lame.h)
find_library(LAME_LIBRARY NAMES mp3lame)

add_library(hertzlocker_core
    src/project.cpp
    src/audio.cpp
)
target_include_directories(hertzlocker_core PUBLIC src)
target_link_libraries(hertzlocker_core PUBLIC Qt6::Core Qt6::Multimedia)
if(LAME_INCLUDE_DIR AND LAME_LIBRARY)
    target_include_directories(hertzlocker_core PRIVATE ${LAME_INCLUDE_DIR})
    target_link_libraries(hertzlocker_core PRIVATE ${LAME_LIBRARY})
    target_compile_definitions(hertzlocker_core PRIVATE HERTZLOCKER_WITH_LAME=1)
else()
    target_compile_definitions(hertzlocker_core PRIVATE HERTZLOCKER_WITH_LAME=0)
    message(STATUS "LAME development files not found; in-process MP3 encoding will be unavailable")
endif()

set(HERTZLOCKER_SOURCES src/main.cpp src/mainwindow.cpp src/timeline.cpp)
if(APPLE)
    add_executable(hertzlocker MACOSX_BUNDLE ${HERTZLOCKER_SOURCES})
else()
    add_executable(hertzlocker ${HERTZLOCKER_SOURCES})
endif()
target_link_libraries(hertzlocker PRIVATE hertzlocker_core Qt6::Widgets)

install(TARGETS hertzlocker
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES LICENSE README.md CHANGELOG.md THIRD_PARTY_NOTICES.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/hertzlocker
)

if(BUILD_TESTING)
    add_executable(hertzlocker_project_tests tests/test_project.cpp)
    target_link_libraries(hertzlocker_project_tests PRIVATE hertzlocker_core Qt6::Test)
    add_test(NAME hertzlocker_project_tests COMMAND hertzlocker_project_tests)

    add_executable(hertzlocker_audio_tests tests/test_audio.cpp)
    target_link_libraries(hertzlocker_audio_tests PRIVATE hertzlocker_core Qt6::Test)
    add_test(NAME hertzlocker_audio_tests COMMAND hertzlocker_audio_tests)
endif()