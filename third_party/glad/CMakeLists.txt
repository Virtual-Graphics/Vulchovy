add_library(vulchovy_glad STATIC
    src/glad.c
)

add_library(vulchovy::glad ALIAS vulchovy_glad)

target_include_directories(vulchovy_glad
    SYSTEM PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
