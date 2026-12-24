cmake_minimum_required(VERSION 3.21)
project(drafter LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB drafter_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM drafter_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(drafter_core STATIC ${drafter_sources})
target_include_directories(drafter_core PUBLIC src)
target_link_libraries(drafter_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(drafter_core PUBLIC -Wall -Wextra)

add_executable(drafter src/main.cpp src/resources.qrc)
target_link_libraries(drafter PRIVATE drafter_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(drafter_tests tests/drafter_tests.cpp src/resources.qrc)
target_link_libraries(drafter_tests PRIVATE drafter_core Qt6::Test)
add_test(NAME drafter_tests COMMAND drafter_tests)
set_tests_properties(drafter_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS drafter RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/drafter.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/drafter.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/drafter)
