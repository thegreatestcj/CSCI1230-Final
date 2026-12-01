# Hardware ray tracing module. Depends only on Vulkan, VMA and glm.
add_library(raytracing STATIC
        rt_types.h
        rt_vk.h
        rt_vk.cpp
        rt_accel.h
        rt_accel.cpp
        rt_raytracer.h
        rt_raytracer.cpp
)

set_property(TARGET raytracing PROPERTY CXX_STANDARD 20)
target_include_directories(raytracing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(raytracing PUBLIC vma glm Vulkan::Vulkan)

# Ray tracing stages need SPIR-V 1.4, so they are compiled apart from the other shaders.
find_program(GLSL_VALIDATOR glslangValidator HINTS /usr/bin /usr/local/bin $ENV{VULKAN_SDK}/Bin/ $ENV{VULKAN_SDK}/Bin32/)

set(RT_SHADER_DIR ${PROJECT_SOURCE_DIR}/shaders/rt)
file(GLOB RT_SHADER_SOURCES
        "${RT_SHADER_DIR}/*.rgen"
        "${RT_SHADER_DIR}/*.rchit"
        "${RT_SHADER_DIR}/*.rahit"
        "${RT_SHADER_DIR}/*.rmiss"
)
file(GLOB RT_SHADER_INCLUDES "${RT_SHADER_DIR}/*.glsl")

foreach(GLSL ${RT_SHADER_SOURCES})
    get_filename_component(FILE_NAME ${GLSL} NAME)
    set(SPIRV "${RT_SHADER_DIR}/${FILE_NAME}.spv")
    add_custom_command(
            OUTPUT ${SPIRV}
            COMMAND ${GLSL_VALIDATOR} -V --target-env vulkan1.3 ${GLSL} -o ${SPIRV}
            DEPENDS ${GLSL} ${RT_SHADER_INCLUDES})
    list(APPEND RT_SPIRV_FILES ${SPIRV})
endforeach()

add_custom_target(RtShaders DEPENDS ${RT_SPIRV_FILES})
add_dependencies(raytracing RtShaders)
