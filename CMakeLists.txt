cmake_minimum_required(VERSION 3.20)

project(Kmail VERSION 1.0.2 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(kmail
    src/main.c
    src/app/app.c
    src/presentation/cli.c
    src/network/state.c
    src/network/platform.c
    src/network/network.c
    src/network/discovery.c
    src/network/peer.c
)

target_include_directories(kmail PRIVATE include)
target_link_libraries(kmail PRIVATE Threads::Threads)

if(WIN32)
    target_link_libraries(kmail PRIVATE ws2_32)
endif()

if(MSVC)
    target_compile_options(kmail PRIVATE /W4)
else()
    target_compile_options(kmail PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wstrict-prototypes
    )
endif()
