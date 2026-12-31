cmake_minimum_required(VERSION 3.20)

project(Kmail
    VERSION 1.0.1
    LANGUAGES C
)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Threads REQUIRED)

add_executable(kmail
    src/main.c
    src/state.c
    src/platform.c
    src/peer.c
    src/discovery.c
    src/network.c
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
