cmake_minimum_required(VERSION 3.20)

project(lan_chat
    VERSION 0.1.0
    LANGUAGES C
)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_executable(kmail
    main.c
)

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

# Winsock library is required on Windows.
if(WIN32)
    target_link_libraries(kmail PRIVATE ws2_32)
endif()