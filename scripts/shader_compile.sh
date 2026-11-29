glslc Game/assets/shaders/test.vert -o Game/assets/shaders/test.vert.spv
glslc Game/assets/shaders/test.frag -o Game/assets/shaders/test.frag.spv

glslc Game/assets/shaders/gbuffer.vert -o Game/assets/shaders/gbuffer.vert.spv
glslc Game/assets/shaders/gbuffer.frag -o Game/assets/shaders/gbuffer.frag.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/water.vert -o Game/assets/shaders/water.vert.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/water.frag -o Game/assets/shaders/water.frag.spv
glslc Game/assets/shaders/gbuffer_debug.vert -o Game/assets/shaders/gbuffer_debug.vert.spv
glslc Game/assets/shaders/gbuffer_debug.frag -o Game/assets/shaders/gbuffer_debug.frag.spv

glslc Game/assets/shaders/lighting.vert -o Game/assets/shaders/lighting.vert.spv
glslc Game/assets/shaders/lighting.frag -o Game/assets/shaders/lighting.frag.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/light_cull.comp -o Game/assets/shaders/light_cull.comp.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/directional_shadow.vert -o Game/assets/shaders/directional_shadow.vert.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/directional_shadow.frag -o Game/assets/shaders/directional_shadow.frag.spv

glslc Game/assets/shaders/tonemap.vert -o Game/assets/shaders/tonemap.vert.spv
glslc Game/assets/shaders/tonemap.frag -o Game/assets/shaders/tonemap.frag.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/selection_mask.vert -o Game/assets/shaders/selection_mask.vert.spv
glslc --target-env=vulkan1.3 Game/assets/shaders/selection_mask.frag -o Game/assets/shaders/selection_mask.frag.spv
