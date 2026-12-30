
cmake_minimum_required(VERSION 3.20)

project(kmail
    VERSION 0.1.0
    LANGUAGES C
)

# Use standard C17 without compiler-specific language extensions.
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Build a single native executable.
add_executable(lan-chat
    src/main.c
)

# Application header files.
target_include_directories(lan-chat
    PRIVATE
        include
)

# Compiler warnings differ between MSVC and GCC/Clang.
if(MSVC)
    target_compile_options(lan-chat PRIVATE
        /W4
    )
else()
    target_compile_options(lan-chat PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wstrict-prototypes
    )
endif()
