# Project 6: Final Project Gear Up

The project handout can be found [here](https://cs1230.graphics/projects/final/gear-up).

## Implemented Features

| Feature | Points |
|---|---:|
| Depth Buffers | 20 |
| G-Buffers | 40 |
| Deferred Lighting | 60 |
| Total | 120 |

## Controls

| Key | Function |
|---|---|
| 1 | Forward rendering |
| 2 | Depth buffer |
| 3 | World position buffer |
| 4 | World normal buffer |
| 5 | Diffuse buffer |
| 6 | Ambient buffer |
| 7 | Specular buffer |
| 8 | Deferred lighting |
| F | Toggle depth visualization |
| B | Benchmark current lighting pipeline |

## Test Cases

# Feature 1: Depth Buffers (20 points)

### D1: Depth ordering and linearization

Scene: `depth_of_field.json`

I tested the depth buffer using three different far plane values while keeping the camera stationary and the near plane at 0.1.

Objects closer to the camera appear darker, while objects farther away appear lighter. Decreasing the far plane increases the normalized depth values of objects within the viewing volume, making the differences in depth more apparent.

| Forward Rendering | Far Plane = 20 |
|---|---|
| <img src="tests/DepthBufferTests/D1_forward.jpg" width="400"> | <img src="tests/DepthBufferTests/D1_depth_far20.jpg" width="400"> |

| Far Plane = 50 | Far Plane = 100 |
|---|---|
| <img src="tests/DepthBufferTests/D1_depth_far50.jpg" width="400"> | <img src="tests/DepthBufferTests/D1_depth_far100.jpg" width="400"> |

### D2: Occlusion, camera movement, and resizing

Scene: `chess.json`

I chose this scene because it contains 411 primitives, with many overlapping objects at different distances from the camera.

The gradient across the chessboard demonstrates how depth varies across a continuous surface. The depth buffer also correctly updates when the camera moves and when the window is resized.

| Forward Rendering | Depth Buffer |
|---|---|
| <img src="tests/DepthBufferTests/D2_chess_forward.jpg" width="400"> | <img src="tests/DepthBufferTests/D2_chess_depth.jpg" width="400"> |

| Camera Moved | Window Resized |
|---|---|
| <img src="tests/DepthBufferTests/D2_chess_moved.jpg" width="400"> | <img src="tests/DepthBufferTests/D2_chess_resized.jpg" width="400"> |

### Testing Summary

I believe these tests sufficiently demonstrate the depth buffer feature because they cover different depth values, varying far plane parameters, overlapping geometry, camera movement, and changes in framebuffer resolution. They also demonstrate that the depth information is accessible from a separate fragment shader rather than only being used internally by OpenGL for depth testing.

---

# Feature 2: G-Buffers (40 points)

### G1: Visualization of individual G-buffer attachments

Scene: `primitive_salad_1.json`

I chose this scene because it contains all four primitive types with various rotations, translations, scales, and material properties.

I visualized each attachment independently to make sure it stores the correct type of information.

| Forward Rendering | Depth |
|---|---|
| <img src="tests/GbufferTests/G1_salad_forward.jpg" width="400"> | <img src="tests/GbufferTests/G1_salad_depth.jpg" width="400"> |

| World Position | World Normal |
|---|---|
| <img src="tests/GbufferTests/G1_salad_position.jpg" width="400"> | <img src="tests/GbufferTests/G1_salad_normal.jpg" width="400"> |

| Diffuse | Ambient | Specular |
|---|---|---|
| <img src="tests/GbufferTests/G1_salad_diffuse.jpg" width="270"> | <img src="tests/GbufferTests/G1_salad_ambient.jpg" width="270"> | <img src="tests/GbufferTests/G1_salad_specular.jpg" width="270"> |

The position buffer displays variations in world coordinates. The normal buffer displays smooth gradients on curved surfaces and constant colors on flat faces.

The diffuse buffer displays material colors without lighting. The ambient buffer appears black because the scene does not explicitly define ambient material colors and the materials default to zero ambient. The specular buffer displays white silhouettes because the objects have white specular material properties.

### G2: Material property accuracy

Scene: `phong_total.json`

I chose this scene because its ambient, diffuse, and specular material values are explicitly defined.

The global diffuse coefficient is 0.5, and the ambient material colors are exactly half the diffuse material colors. Therefore, the ambient and diffuse buffers should appear identical in my implementation.

The specular buffer should display white silhouettes because all objects have specular material values of (1, 1, 1).

| Forward Rendering | Diffuse |
|---|---|
| <img src="tests/GbufferTests/G2_phong_forward.jpg" width="400"> | <img src="tests/GbufferTests/G2_phong_diffuse.jpg" width="400"> |

| Ambient | Specular |
|---|---|
| <img src="tests/GbufferTests/G2_phong_ambient.jpg" width="400"> | <img src="tests/GbufferTests/G2_phong_specular.jpg" width="400"> |

### G3: World-space transformations

Scene: `parse_matrix.json`

I chose this scene to test whether the G-buffer correctly stores transformed positions and normals in world space.

I also rotated the camera to verify that the encoded world-space normals of corresponding surface points remain consistent even when viewed from a different angle.

| Forward Rendering | World Position |
|---|---|
| <img src="tests/GbufferTests/G3_matrix_forward.jpg" width="400"> | <img src="tests/GbufferTests/G3_matrix_position.jpg" width="400"> |

| World Normal | World Normal After Camera Rotation |
|---|---|
| <img src="tests/GbufferTests/G3_matrix_normal.jpg" width="400"> | <img src="tests/GbufferTests/G3_matrix_normal_rotated.jpg" width="400"> |

### G4: Texture mapping and blending

Scene: `texture_cube.json`

I tested whether the diffuse G-buffer correctly stores texture information from my Project 5 texture mapping implementation.

I first tested the texture with Extra Credit 1 enabled and disabled. I then modified copies of the JSON scene to test blend values of 0, 0.5, and 1.

| Texture Disabled | Texture Enabled |
|---|---|
| <img src="tests/GbufferTests/G4_texture_disabled.jpg" width="400"> | <img src="tests/GbufferTests/G4_texture_enabled.jpg" width="400"> |

| Blend = 0 | Blend = 0.5 | Blend = 1 |
|---|---|---|
| <img src="tests/GbufferTests/G4_blend0.jpg" width="270"> | <img src="tests/GbufferTests/G4_blend05.jpg" width="270"> | <img src="tests/GbufferTests/G4_blend1.jpg" width="270"> |

At a blend value of 0, the diffuse buffer contains only the material's diffuse contribution. At 1, it contains only the sampled texture color. At 0.5, the two contributions are equally blended.

These tests cover both endpoints of the blending equation and an intermediate value.

### G5: Complex geometry and nonuniform scaling

Scene: `chess.json`

I reused the chess scene to test the G-buffer with more complex hierarchical transformations, nonuniform scaling, and overlapping objects.

I also resized the window while displaying the normal buffer to make sure all the framebuffer attachments are correctly reallocated.

| World Position | World Normal |
|---|---|
| <img src="tests/GbufferTests/G5_chess_position.jpg" width="400"> | <img src="tests/GbufferTests/G5_chess_normal.jpg" width="400"> |

| Diffuse | Resized Normal Buffer |
|---|---|
| <img src="tests/GbufferTests/G5_chess_diffuse.jpg" width="400"> | <img src="tests/GbufferTests/G5_chess_resized_normals.jpg" width="400"> |

### Testing Summary

I believe these tests provide sufficient coverage of the G-buffer implementation because they independently visualize each color attachment and test all four primitive types, different material values, texture blending, world-space transformations, nonuniform scaling, occlusion, and framebuffer resizing.

Rather than only testing whether the G-buffer produces an image, I chose scenes where I could predict what the stored geometric and material information should look like.

Shininess is also stored in the alpha channel of the specular buffer, although I did not independently visualize that channel in these tests.

---

# Feature 3: Deferred Lighting (60 points)

### Test 1: Forward vs. deferred lighting

I preserved my original Project 5 forward renderer so that I could use it as a reference for the deferred renderer.

I rendered ten different scenes using both pipelines while keeping the camera and rendering settings unchanged between each pair. The scenes cover different light types, material properties, textures, and geometry complexity.

#### Phong Total

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/phong_total_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/phong_total_8.png" width="400"> |

#### Directional Light 1

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/directional_light_1_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/directional_light_1_8.png" width="400"> |

#### Directional Light 2

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/directional_light_2_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/directional_light_2_8.png" width="400"> |

#### Point Light 1

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/point_light_1_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/point_light_1_8.png" width="400"> |

#### Point Light 2

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/point_light_2_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/point_light_2_8.png" width="400"> |

#### Spot Light 1

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/spot_light_1_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/spot_light_1_8.png" width="400"> |

#### Spot Light 2

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/spot_light_2_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/spot_light_2_8.png" width="400"> |

#### Texture Cube

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/texture_cube_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/texture_cube_8.png" width="400"> |

#### Primitive Salad

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/primitive_salad_1_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/primitive_salad_1_8.png" width="400"> |

#### Chess

| Forward | Deferred |
|---|---|
| <img src="tests/DeferredLightingTests/Images/chess_1.png" width="400"> | <img src="tests/DeferredLightingTests/Images/chess_8.png" width="400"> |

### Test 2: Quantitative image comparison

To further validate the correctness of my deferred lighting implementation, I used a Python script generated with ChatGPT to compare the actual pixel values of the forward and deferred renders.

The script calculates mean absolute error (MAE), root mean squared error (RMSE), maximum RGB channel error, and the percentage of identical pixels.

All images have a resolution of 1092 x 818, and the error measurements use an RGB intensity scale of 0 to 255.

The comparison scripts and results are located in:

[Deferred Comparison Scripts](tests/DeferredLightingTests/deferred_comparison_script/)

| Scene | MAE | RMSE | Max Error | Identical Pixels |
|---|---:|---:|---:|---:|
| Phong Total | 0.00268 | 0.05173 | 1 | 99.55% |
| Directional Light 1 | 0.01308 | 0.11438 | 1 | 98.02% |
| Directional Light 2 | 0.00150 | 0.03872 | 1 | 99.56% |
| Point Light 1 | 0.00303 | 0.05500 | 1 | 99.31% |
| Point Light 2 | 0.00556 | 0.07460 | 1 | 98.36% |
| Spot Light 1 | 0.09996 | 1.81039 | 101 | 89.85% |
| Spot Light 2 | 0.00370 | 0.06080 | 1 | 98.93% |
| Texture Cube | 0.00036 | 0.01906 | 1 | 99.93% |
| Primitive Salad | 0.48483 | 5.61354 | 253 | 80.81% |
| Chess | 0.00273 | 0.05228 | 1 | 99.73% |

Eight of the ten scenes exhibited a maximum RGB channel difference of only 1 on a 0-255 intensity scale.

The remaining two scenes exhibited larger localized discrepancies, primarily around geometry boundaries and highlights, while maintaining low average errors.

### Test 3: Light scalability performance

I generated several versions of the chess scene using a Python script, keeping the geometry and camera constant while varying the number of lights.

The generated scenes and benchmarking scripts are located in:

[Performance Tests](tests/DeferredLightingTests/performance/)

I added a GPU benchmarking function with the help of ChatGPT. Pressing B while in either forward or deferred rendering mode measures GPU rendering time using OpenGL timer queries.

Each benchmark discards the first 30 warmup frames and averages the GPU rendering time across the following 120 frames. The deferred benchmark includes both the geometry and lighting passes.

| Number of Lights | Forward (ms) | Deferred (ms) | Speedup |
|---:|---:|---:|---:|
| 1 | 1.95219 | 1.85864 | 1.05x |
| 8 | 2.01616 | 1.57550 | 1.28x |
| 16 | 2.18982 | 2.03286 | 1.08x |
| 32 | 2.70389 | 1.98139 | 1.36x |
| 64 | 3.89495 | 2.19334 | 1.78x |
| 128 | 4.29596 | 2.87507 | 1.49x |


The results demonstrate that deferred lighting generally scales better as the number of lights increases in this scene.

---

## Design Choices


### G-Buffer Organization

I chose to store world positions, normals, diffuse colors, ambient colors, and specular properties in five separate floating-point textures.

I stored shininess in the alpha channel of the specular texture and used the alpha channel of the position texture to distinguish geometry from background pixels.

I could have packed more information into fewer textures or reconstructed world positions from the depth buffer. However, I found that having separate textures made the implementation easier for me to understand and debug.

Reconstructing positions from depth would have saved memory but introduced additional coordinate transformations that I did not think were necessary for the scope of this assignment.

### Floating-Point Texture Format

I chose GL_RGBA16F for the G-buffer attachments because positions and normals can contain negative values, and properties such as shininess can exceed 1.

I could have used GL_RGBA32F for greater precision, but that would have doubled the memory required by the G-buffer color attachments.

I decided that half-precision floating-point textures were a reasonable compromise between precision and memory usage for this assignment.


### World-Space Lighting

I chose to store positions and normals in world space because my Project 5 Phong implementation already performed lighting calculations in world space.

This allowed me to reuse the existing lighting mathematics without introducing additional transformations for the camera and lights.

### Texture Blending in the Geometry Pass

I chose to perform texture sampling and diffuse material blending during the geometry pass.

This allows the lighting pass to retrieve the final diffuse base color without needing access to the original material texture or UV coordinates.

It also allowed me to preserve the existing texture mapping behavior from my Project 5 extra credit implementation.

### Fullscreen Triangle

I chose to use a fullscreen triangle instead of a fullscreen quad for the visualization and lighting passes.

The triangle's vertices are generated directly in the vertex shader using gl_VertexID, so I did not need to allocate an additional VBO.

this approach required less setup code.

### Shader and Rendering Code Reuse

I reused my original vertex shader for the geometry pass because the model, view, projection, and normal transformations did not change.

I also chose to use the same scene rendering function for both the forward and geometry passes, selecting the appropriate shader program and cached uniform locations.

This avoided duplicating the entire object rendering loop and made the implementation easier to maintain.

### Light Storage

I increased the maximum supported light count from 8 to 128.

More scalable alternatives would have been uniform buffer objects or texture buffer objects. However, those would have required me to introduce additional GPU data storage mechanisms that I was less familiar with.

The fixed-size uniform array was easier to integrate with my existing implementation and supported enough lights to demonstrate a noticeable performance difference.

### Debugging and Benchmarking Controls

I chose to use keyboard shortcuts instead of adding more Qt interface elements because it was simpler to implement and allowed me to quickly switch between different rendering modes without changing the camera.

I also added a benchmarking shortcut so that I could measure GPU rendering time rather than relying on FPS, which is affected by the application's timer and refresh rate.

---

## Collaboration/References

- Project 5 realtime renderer and previous CS1230 OpenGL labs.
- [LearnOpenGL Deferred Shading Tutorial](https://learnopengl.com/Advanced-Lighting/Deferred-Shading)
- [Project 6 Recommended Technical Features](https://cs1230.graphics/projects/final/final-features)
- ChatGPT was used throughout the implementation process for explanations of OpenGL concepts, implementation guidance, debugging, and architectural decisions.
- ChatGPT was most used to generate the GPU benchmarking functionality triggered by pressing B, Python scene generation scripts, Python image comparison scripts, test case designs, and performance analysis.

## Known Bugs / Limitations
- The renderer currently supports a maximum of 128 lights.
- The deferred lighting implementation evaluates every scene light for every visible geometry pixel rather than using light volumes or tiled light culling.


## Extra Credit

My implemented features have a combined value of 120 points:

- Depth Buffers: 20 points
- G-Buffers: 40 points
- Deferred Lighting: 60 points

The assignment requires 100 feature points. According to the handout, additional feature points beyond the required 100 are halved when calculating extra credit.

Therefore, my additional 20 feature points qualify for up to 10 extra credit points, subject to implementation and testing grades.