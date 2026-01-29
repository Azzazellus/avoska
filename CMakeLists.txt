cmake_minimum_required(VERSION 3.20)
project(Avoska)

set(CMAKE_CXX_STANDARD 20)

# GLFW
add_subdirectory(glfw)

add_executable(Avoska
        main.cpp
        serial.cpp
        imgui/imgui.cpp
        imgui/imgui_draw.cpp
        imgui/imgui_widgets.cpp
        imgui/imgui_tables.cpp
        imgui/backends/imgui_impl_glfw.cpp
        imgui/backends/imgui_impl_opengl3.cpp
)

target_include_directories(Avoska PRIVATE
        imgui
        imgui/backends
        glfw/include
)

target_link_libraries(Avoska
        glfw
        opengl32
        setupapi
)
set(CMAKE_EXE_LINKER_FLAGS "-static -static-libgcc -static-libstdc++")