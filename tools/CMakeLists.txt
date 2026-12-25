add_executable(gx gx.cpp)
target_link_libraries(gx PRIVATE gx_dsp gx_flags)
target_compile_definitions(gx PRIVATE GX_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
