#include "realtime.h"

#include <QCoreApplication>
#include <QMouseEvent>
#include <QKeyEvent>
#include <iostream>
#include "settings.h"
#include "utils/shaderloader.h"
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <cstddef>
#include <cmath>
#include "shapes/ShapeGenerator.h"
#include <utility>
#include <QImage>

// ================== Rendering the Scene!

Realtime::Realtime(QWidget *parent)
    : QOpenGLWidget(parent)
{
    m_prev_mouse_pos = glm::vec2(size().width()/2, size().height()/2);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);

    m_keyMap[Qt::Key_W]       = false;
    m_keyMap[Qt::Key_A]       = false;
    m_keyMap[Qt::Key_S]       = false;
    m_keyMap[Qt::Key_D]       = false;
    m_keyMap[Qt::Key_Control] = false;
    m_keyMap[Qt::Key_Space]   = false;

    // If you must use this function, do not edit anything above this
}

void Realtime::finish() {
    killTimer(m_timer);
    makeCurrent();

    // Release each shared mesh
    for (MeshGPU& mesh : m_meshes) {
        if (mesh.vbo != 0) glDeleteBuffers(1, &mesh.vbo);
        if (mesh.vao != 0) glDeleteVertexArrays(1, &mesh.vao);

        mesh.vbo = 0;
        mesh.vao = 0;
        mesh.vertexCount = 0;
    }

    if (m_shaderProgram != 0) {
        glDeleteProgram(m_shaderProgram);
        m_shaderProgram = 0;
    }


    // Release uploaded textures
    for (const auto& [path, texture] : m_textures) {
        if (texture != 0) glDeleteTextures(1, &texture);
    }
    m_textures.clear();

    if (m_fallbackTexture != 0) glDeleteTextures(1, &m_fallbackTexture);
    m_fallbackTexture = 0;



    // Project 6: Release framebuffer resources
    deleteFramebuffer();

    // Release fullscreen rendering resources
    if (m_fullscreenVAO != 0) glDeleteVertexArrays(1, &m_fullscreenVAO);
    if (m_fullscreenShader != 0) glDeleteProgram(m_fullscreenShader);

    m_fullscreenVAO = 0;
    m_fullscreenShader = 0;


    // Release geometry pass shader
    if (m_geometryShader != 0) glDeleteProgram(m_geometryShader);
    m_geometryShader = 0;


    // Release deferred lighting shader
    if (m_lightingShader != 0) glDeleteProgram(m_lightingShader);
    m_lightingShader = 0;



    // Release GPU timing query
    if (m_timerQuery != 0) glDeleteQueries(1, &m_timerQuery);
    m_timerQuery = 0;



    doneCurrent();
}

void Realtime::initializeGL() {
    m_devicePixelRatio = this->devicePixelRatio();

    m_timer = startTimer(1000/60);
    m_elapsedTimer.start();

    // Initializing GL.
    // GLEW (GL Extension Wrangler) provides access to OpenGL functions.
    glewExperimental = GL_TRUE;
    GLenum err = glewInit();
    if (err != GLEW_OK) {
        std::cerr << "Error while initializing GL: " << glewGetErrorString(err) << std::endl;
    }
    std::cout << "Initialized GL: Version " << glewGetString(GLEW_VERSION) << std::endl;



    // Check GPU shader uniform capacity --> from chatgpt
    GLint maxFragmentUniforms = 0;
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &maxFragmentUniforms);

    std::cout << "Max fragment uniform components: " << maxFragmentUniforms << std::endl;




    // Allows OpenGL to draw objects appropriately on top of one another
    glEnable(GL_DEPTH_TEST);
    // Tells OpenGL to only draw the front face
    glEnable(GL_CULL_FACE);
    // Tells OpenGL how big the screen is
    glViewport(0, 0, size().width() * m_devicePixelRatio, size().height() * m_devicePixelRatio);

    // Students: anything requiring OpenGL calls when the program starts should be done here

    //each vertex contains eight floats: position (3), normal (3), and UV (2).
    //The offsetof() calls tell OpenGL where each attribute begins inside ShapeVertex.


    // Compile shaders
    m_shaderProgram = ShaderLoader::createShaderProgram(":/resources/shaders/default.vert", ":/resources/shaders/default.frag");

   cacheShaderUniforms(m_shaderProgram, m_uniforms);

    // One VAO/VBO per primitive type
    for (MeshGPU& mesh : m_meshes) {
        glGenVertexArrays(1, &mesh.vao);
        glGenBuffers(1, &mesh.vbo);

        glBindVertexArray(mesh.vao);
        glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);

        // Position: 3 floats
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ShapeVertex), reinterpret_cast<void*>(offsetof(ShapeVertex, position)));
        glEnableVertexAttribArray(0);

        // Normal: 3 floats
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ShapeVertex), reinterpret_cast<void*>(offsetof(ShapeVertex, normal)));
        glEnableVertexAttribArray(1);

        // UV: 2 floats
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ShapeVertex), reinterpret_cast<void*>(offsetof(ShapeVertex, uv)));
        glEnableVertexAttribArray(2);
    }

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    // Upload initial geometry
    rebuildMeshes();

    // Complete fallback texture for untextured objects
    unsigned char whitePixel[] = {255, 255, 255, 255};

    glGenTextures(1, &m_fallbackTexture);
    glBindTexture(GL_TEXTURE_2D, m_fallbackTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, whitePixel);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);


    // Project 6: Compile fullscreen shader
    m_fullscreenShader = ShaderLoader::createShaderProgram(":/resources/shaders/fullscreen.vert", ":/resources/shaders/fullscreen.frag");

    // Fullscreen triangle needs a VAO but no VBO
    glGenVertexArrays(1, &m_fullscreenVAO);



    // Geometry pass uses existing vertex transformations
    m_geometryShader = ShaderLoader::createShaderProgram(":/resources/shaders/default.vert", ":/resources/shaders/geometry.frag");

    if (m_geometryShader != 0) cacheShaderUniforms(m_geometryShader, m_geometryUniforms);



    // Deferred lighting uses fullscreen geometry
    m_lightingShader = ShaderLoader::createShaderProgram(":/resources/shaders/fullscreen.vert", ":/resources/shaders/lighting.frag");

    if (m_lightingShader != 0) cacheShaderUniforms(m_lightingShader, m_lightingUniforms);





    // Allocate GPU timing query //chatgpt
    if (GLEW_VERSION_3_3 || GLEW_ARB_timer_query) {
        glGenQueries(1, &m_timerQuery);
    } else {
        std::cerr << "GPU timer queries are unavailable." << std::endl;
    }

}


//chatgpt gpu benchmarking =========

void Realtime::resetBenchmark() {
    m_totalGpuTime = 0.0;
    m_benchmarkFrames = 0;
    m_warmupFrames = 0;
}

void Realtime::beginBenchmark() {
    if (!m_benchmarkEnabled || m_timerQuery == 0) return;

    glBeginQuery(GL_TIME_ELAPSED, m_timerQuery);
}

void Realtime::endBenchmark() {
    if (!m_benchmarkEnabled || m_timerQuery == 0) return;

    glEndQuery(GL_TIME_ELAPSED);

    // Retrieve GPU execution time in nanoseconds
    GLuint64 elapsed = 0;
    glGetQueryObjectui64v(m_timerQuery, GL_QUERY_RESULT, &elapsed);

    // Discard initial warmup frames
    if (m_warmupFrames < 30) {
        m_warmupFrames++;
        return;
    }

    // Convert nanoseconds to milliseconds
    double milliseconds = static_cast<double>(elapsed) / 1000000.0;

    m_totalGpuTime += milliseconds;
    m_benchmarkFrames++;

    // Report average after 120 measured frames
    if (m_benchmarkFrames >= 120) {
        double averageMs = m_totalGpuTime / m_benchmarkFrames;

        std::cout << "\n===== GPU BENCHMARK =====" << std::endl;
        std::cout << "Mode: " << (m_renderMode == 7 ? "Deferred" : "Forward") << std::endl;
        std::cout << "Lights: " << std::min(128, static_cast<int>(m_renderData.lights.size())) << std::endl;
        std::cout << "Objects: " << m_renderData.shapes.size() << std::endl;
        std::cout << "Resolution: " << m_fboWidth << " x " << m_fboHeight << std::endl;
        std::cout << "Average GPU time: " << averageMs << " ms" << std::endl;
        std::cout << "=========================\n" << std::endl;

        m_benchmarkEnabled = false;
        resetBenchmark();
    }
}



//======end of gpu benchmarking




void Realtime::cacheShaderUniforms(GLuint program, ShaderUniforms& uniforms) {
    auto getUniform = [program](const std::string& name) {
        return glGetUniformLocation(program, name.c_str());
    };

    uniforms.mvp = getUniform("mvp");
    uniforms.model = getUniform("model");
    uniforms.normalMatrix = getUniform("normalMatrix");
    uniforms.cameraPos = getUniform("cameraPos");

    uniforms.ka = getUniform("ka");
    uniforms.kd = getUniform("kd");
    uniforms.ks = getUniform("ks");

    uniforms.materialAmbient = getUniform("materialAmbient");
    uniforms.materialDiffuse = getUniform("materialDiffuse");
    uniforms.materialSpecular = getUniform("materialSpecular");
    uniforms.shininess = getUniform("shininess");

    uniforms.diffuseTexture = getUniform("diffuseTexture");
    uniforms.useTexture = getUniform("useTexture");
    uniforms.textureRepeat = getUniform("textureRepeat");
    uniforms.textureBlend = getUniform("textureBlend");

    uniforms.lightCount = getUniform("lightCount");

    for (int i = 0; i < 128; i++) {
        std::string prefix = "lights[" + std::to_string(i) + "].";
        LightUniforms& u = uniforms.lights[i];

        u.type = getUniform(prefix + "type");
        u.color = getUniform(prefix + "color");
        u.position = getUniform(prefix + "position");
        u.direction = getUniform(prefix + "direction");
        u.attenuation = getUniform(prefix + "attenuation");
        u.angle = getUniform(prefix + "angle");
        u.penumbra = getUniform(prefix + "penumbra");
    }
}





//===project 6 gear up. frame buffers

void Realtime::createFramebuffer(int width, int height) {
    deleteFramebuffer();

    m_fboWidth = width;
    m_fboHeight = height;

    // Create and bind framebuffer
    glGenFramebuffers(1, &m_sceneFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_sceneFBO);

    // Color attachment
    glGenTextures(1, &m_colorTexture);
    glBindTexture(GL_TEXTURE_2D, m_colorTexture);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_colorTexture, 0);

    // Depth attachment
    glGenTextures(1, &m_depthTexture);
    glBindTexture(GL_TEXTURE_2D, m_depthTexture);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depthTexture, 0);

    // Verify that all framebuffer attachments are valid
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Scene framebuffer is incomplete!" << std::endl;
        deleteFramebuffer();
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    // Build G-buffer using the same viewport dimensions
    if (m_sceneFBO != 0) createGBuffer();
}

void Realtime::deleteFramebuffer() {


    // Release G-buffer framebuffer
    if (m_gBufferFBO != 0) glDeleteFramebuffers(1, &m_gBufferFBO);

    // Release G-buffer color attachments
    GLuint gTextures[] = {
        m_gPosition,
        m_gNormal,
        m_gDiffuse,
        m_gAmbient,
        m_gSpecular
    };

    glDeleteTextures(5, gTextures);

    m_gBufferFBO = 0;
    m_gPosition = 0;
    m_gNormal = 0;
    m_gDiffuse = 0;
    m_gAmbient = 0;
    m_gSpecular = 0;




    if (m_colorTexture != 0) glDeleteTextures(1, &m_colorTexture);
    if (m_depthTexture != 0) glDeleteTextures(1, &m_depthTexture);
    if (m_sceneFBO != 0) glDeleteFramebuffers(1, &m_sceneFBO);

    m_colorTexture = 0;
    m_depthTexture = 0;
    m_sceneFBO = 0;

    m_fboWidth = 0;
    m_fboHeight = 0;
}

GLuint Realtime::createGBufferTexture(GLenum attachment) {
    GLuint texture = 0;

    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    // Floating-point storage preserves signed geometric data
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, m_fboWidth, m_fboHeight, 0, GL_RGBA, GL_FLOAT, nullptr);

    // Sample exact per-pixel attributes without interpolation
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D, texture, 0);

    return texture;
}

void Realtime::createGBuffer() {
    glGenFramebuffers(1, &m_gBufferFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, m_gBufferFBO);

    // Allocate geometric and material attachments
    m_gPosition = createGBufferTexture(GL_COLOR_ATTACHMENT0);
    m_gNormal = createGBufferTexture(GL_COLOR_ATTACHMENT1);
    m_gDiffuse = createGBufferTexture(GL_COLOR_ATTACHMENT2);
    m_gAmbient = createGBufferTexture(GL_COLOR_ATTACHMENT3);
    m_gSpecular = createGBufferTexture(GL_COLOR_ATTACHMENT4);

    // Reuse existing depth texture
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_depthTexture, 0);

    // Enable simultaneous writes to all five attachments
    GLenum attachments[5] = {
        GL_COLOR_ATTACHMENT0,
        GL_COLOR_ATTACHMENT1,
        GL_COLOR_ATTACHMENT2,
        GL_COLOR_ATTACHMENT3,
        GL_COLOR_ATTACHMENT4
    };

    glDrawBuffers(5, attachments);

    // Validate framebuffer configuration
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);

    if (status != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "G-buffer is incomplete: " << status << std::endl;
        glDeleteFramebuffers(1, &m_gBufferFBO);
        m_gBufferFBO = 0;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
}


void Realtime::rebuildMeshes() {
    // PrimitiveType values 0-3 correspond to Cube, Cone, Cylinder, Sphere
    for (int i = 0; i < 4; i++) {
        MeshGPU& mesh = m_meshes[i];
        PrimitiveType type = static_cast<PrimitiveType>(i);

        // Generate geometry for current tessellation parameters
        std::vector<ShapeVertex> vertices = generatePrimitiveMesh(type, settings.shapeParameter1, settings.shapeParameter2);
        mesh.vertexCount = static_cast<GLsizei>(vertices.size());

        // Reuse existing VBO
        glBindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
        glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(ShapeVertex), vertices.data(), GL_DYNAMIC_DRAW);
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);

    m_builtParam1 = settings.shapeParameter1;
    m_builtParam2 = settings.shapeParameter2;
}





/*
 * Previously, we were only sending an MVP matrix for each object.
 * Now there are three categories of data:
 * Camera and global lighting
 * light properties
 * model matrix and material
 *
 * Efficiency reminder:
 * currently uploading lights every frame, cache scene-wide uniforms and update them only when necessary maybe later..
 *
*/



void Realtime::paintGL() {
    // Preserve Qt or screenshot framebuffer
    GLint targetFBO = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &targetFBO);

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);

    int pixelWidth = viewport[2];
    int pixelHeight = viewport[3];

    if (pixelWidth <= 0 || pixelHeight <= 0) return;

    // Allocate framebuffer resources outside measured region
    if (m_sceneFBO == 0 || pixelWidth != m_fboWidth || pixelHeight != m_fboHeight) {
        createFramebuffer(pixelWidth, pixelHeight);
        resetBenchmark();
    }

    bool geometryPass = m_renderMode >= 2;
    bool deferredPass = m_renderMode == 7;

    // Forward rendering directly to destination framebuffer
    if (m_renderMode == 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);

        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);

        beginBenchmark();

        renderScene(false);

        endBenchmark();
        return;
    }

    // Validate framebuffer and shader resources
    if (m_sceneFBO == 0 || m_fullscreenShader == 0 ||
        (geometryPass && (m_gBufferFBO == 0 || m_geometryShader == 0)) ||
        (deferredPass && m_lightingShader == 0)) {

        glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
        renderScene(false);
        return;
    }

    if (deferredPass) beginBenchmark();

    // Pass 1: Render geometry or forward color
    glBindFramebuffer(GL_FRAMEBUFFER, geometryPass ? m_gBufferFBO : m_sceneFBO);
    glViewport(0, 0, pixelWidth, pixelHeight);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);

    renderScene(geometryPass);

    // Pass 2: Return to destination framebuffer
    glBindFramebuffer(GL_FRAMEBUFFER, targetFBO);
    glViewport(viewport[0], viewport[1], pixelWidth, pixelHeight);

    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (deferredPass) {
        renderLightingPass();
        endBenchmark();
    } else {
        renderFullscreen();
    }
}


void Realtime::uploadLightingUniforms(const ShaderUniforms& uniforms) {
    // Camera position for specular lighting
    glm::vec3 eye = m_camera.getPosition();
    glUniform3f(uniforms.cameraPos, eye.x, eye.y, eye.z);

    // Global lighting coefficients
    const SceneGlobalData& global = m_renderData.globalData;

    glUniform1f(uniforms.ka, global.ka);
    glUniform1f(uniforms.kd, global.kd);
    glUniform1f(uniforms.ks, global.ks);

    // Upload scene lights
    int lightCount = std::min(128, static_cast<int>(m_renderData.lights.size()));

    glUniform1i(uniforms.lightCount, lightCount);

    for (int i = 0; i < lightCount; i++) {
        const SceneLightData& light = m_renderData.lights[i];
        const LightUniforms& u = uniforms.lights[i];

        glm::vec3 dir = glm::vec3(light.dir);
        if (glm::dot(dir, dir) > 1e-12f) dir = glm::normalize(dir);

        glUniform1i(u.type, static_cast<int>(light.type));
        glUniform3f(u.color, light.color.r, light.color.g, light.color.b);
        glUniform3f(u.position, light.pos.x, light.pos.y, light.pos.z);
        glUniform3f(u.direction, dir.x, dir.y, dir.z);
        glUniform3f(u.attenuation, light.function.x, light.function.y, light.function.z);
        glUniform1f(u.angle, light.angle);
        glUniform1f(u.penumbra, light.penumbra);
    }
}


void Realtime::renderScene(bool geometryPass) {
    // Select shader program and corresponding uniform locations
    GLuint program = geometryPass ? m_geometryShader : m_shaderProgram;
    const ShaderUniforms& uniforms = geometryPass ? m_geometryUniforms : m_uniforms;





    // G-buffer alpha = 0 for background, 1 for valid geometry
    glClearColor(0.f, 0.f, 0.f, geometryPass ? 0.f : 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_sceneLoaded || program == 0) return;

    // Scene camera
    float aspect = static_cast<float>(width()) / std::max(1, height());
    glm::mat4 view = m_camera.getViewMatrix();
    glm::mat4 projection = m_camera.getProjectionMatrix(aspect, settings.nearPlane, settings.farPlane);


    glUseProgram(program);

    // Texture sampler uses texture unit 0
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(uniforms.diffuseTexture, 0);

    // Geometry pass only needs kd for diffuse material blending
    if (geometryPass) {
        glUniform1f(uniforms.kd, m_renderData.globalData.kd);
    } else {
        uploadLightingUniforms(uniforms);
    }

    // Render each object with its own CTM and material
    for (const RenderShapeData& shape : m_renderData.shapes) {
        int index = static_cast<int>(shape.primitive.type);
        if (index < 0 || index >= 4) continue;

        const MeshGPU& mesh = m_meshes[index];
        if (mesh.vertexCount == 0) continue;

        // Model, MVP, and inverse-transpose normal matrix
        glm::mat4 model = shape.ctm;
        glm::mat4 mvp = projection * view * model;
        glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(model)));

        glUniformMatrix4fv(uniforms.mvp, 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(uniforms.model, 1, GL_FALSE, glm::value_ptr(model));
        glUniformMatrix3fv(uniforms.normalMatrix, 1, GL_FALSE, glm::value_ptr(normalMatrix));

        // Object material
        const SceneMaterial& material = shape.primitive.material;

        glUniform3f(uniforms.materialAmbient, material.cAmbient.r, material.cAmbient.g, material.cAmbient.b);
        glUniform3f(uniforms.materialDiffuse, material.cDiffuse.r, material.cDiffuse.g, material.cDiffuse.b);
        glUniform3f(uniforms.materialSpecular, material.cSpecular.r, material.cSpecular.g, material.cSpecular.b);
        glUniform1f(uniforms.shininess, material.shininess);


        //extra credit 1
        // Select this object's texture if extra credit is enabled
        GLuint texture = 0;
        const SceneFileMap& map = material.textureMap;

        if (map.isUsed) {
            auto it = m_textures.find(map.filename);
            if (it != m_textures.end()) texture = it->second;
        }

        bool hasTexture = settings.extraCredit1 && map.isUsed && texture != 0;

        // Upload texture parameters
        glUniform1i(uniforms.useTexture, hasTexture ? 1 : 0);
        glUniform2f(uniforms.textureRepeat, map.repeatU, map.repeatV);
        glUniform1f(uniforms.textureBlend, std::clamp(material.blend, 0.f, 1.f));

        // Bind this object's texture
        glBindTexture(GL_TEXTURE_2D, hasTexture ? texture : m_fallbackTexture);

        // Draw shared mesh
        glBindVertexArray(mesh.vao);
        glDrawArrays(GL_TRIANGLES, 0, mesh.vertexCount);
    }

    glBindVertexArray(0);
    glUseProgram(0);
    glBindTexture(GL_TEXTURE_2D, 0);


}

void Realtime::renderFullscreen() {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    glUseProgram(m_fullscreenShader);

    // Select the attachment to visualize
    GLuint displayTexture = m_colorTexture;

    switch (m_renderMode) {
    case 2: displayTexture = m_gPosition; break;
    case 3: displayTexture = m_gNormal; break;
    case 4: displayTexture = m_gDiffuse; break;
    case 5: displayTexture = m_gAmbient; break;
    case 6: displayTexture = m_gSpecular; break;
    default: break;
    }

    // Selected color or geometry attachment
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, displayTexture);
    glUniform1i(glGetUniformLocation(m_fullscreenShader, "colorTexture"), 0);

    // Shared depth texture
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_depthTexture);
    glUniform1i(glGetUniformLocation(m_fullscreenShader, "depthTexture"), 1);

    // Visualization parameters
    glUniform1i(glGetUniformLocation(m_fullscreenShader, "renderMode"), m_renderMode);
    glUniform1f(glGetUniformLocation(m_fullscreenShader, "nearPlane"), settings.nearPlane);
    glUniform1f(glGetUniformLocation(m_fullscreenShader, "farPlane"), settings.farPlane);

    glBindVertexArray(m_fullscreenVAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glUseProgram(0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}




void Realtime::renderLightingPass() {
    // Fullscreen lighting does not require geometry depth testing
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    glUseProgram(m_lightingShader);

    // Bind G-buffer textures to separate texture units
    GLuint textures[5] = {
        m_gPosition,
        m_gNormal,
        m_gDiffuse,
        m_gAmbient,
        m_gSpecular
    };

    const char* samplerNames[5] = {
        "gPosition",
        "gNormal",
        "gDiffuse",
        "gAmbient",
        "gSpecular"
    };

    for (int i = 0; i < 5; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, textures[i]);
        glUniform1i(glGetUniformLocation(m_lightingShader, samplerNames[i]), i);
    }

    // Upload camera and scene lights
    uploadLightingUniforms(m_lightingUniforms);

    // Execute lighting shader across the screen
    glBindVertexArray(m_fullscreenVAO);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glUseProgram(0);

    // Unbind G-buffer textures
    for (int i = 0; i < 5; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    glActiveTexture(GL_TEXTURE0);

    // Restore geometry rendering state
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}





void Realtime::resizeGL(int w, int h) {
    // Tells OpenGL how big the screen is
    glViewport(0, 0, size().width() * m_devicePixelRatio, size().height() * m_devicePixelRatio);

    // Students: anything requiring OpenGL calls when the program starts should be done here
}





void Realtime::sceneChanged() {
    RenderData parsedData{};

    if (!SceneParser::parse(settings.sceneFilePath, parsedData)) {
        std::cerr << "Failed to load scene: " << settings.sceneFilePath << std::endl;
        return;
    }

    m_renderData = std::move(parsedData);


    m_camera.setData(m_renderData.cameraData);
    m_sceneLoaded = true;


    //extra credit 1
    // only upload each distinct texture once per scene load.


    // Upload unique scene textures to GPU
    makeCurrent();

    // Release textures from previous scene
    for (const auto& [path, texture] : m_textures) {
        if (texture != 0) glDeleteTextures(1, &texture);
    }
    m_textures.clear();

    for (const RenderShapeData& shape : m_renderData.shapes) {
        const SceneFileMap& map = shape.primitive.material.textureMap;
        if (!map.isUsed || m_textures.contains(map.filename)) continue;

        // Read image and convert to OpenGL-compatible RGBA
        QImage image(QString::fromStdString(map.filename));

        if (image.isNull()) {
            std::cerr << "Failed to load texture: " << map.filename << std::endl;
            m_textures[map.filename] = 0;
            continue;
        }

        QImage pixels = image.convertToFormat(QImage::Format_RGBA8888).flipped(Qt::Vertical);

        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);

        // Upload pixels and generate mipmaps
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pixels.width(), pixels.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.constBits());
        glGenerateMipmap(GL_TEXTURE_2D);

        // Repeated texture coordinates and filtered sampling
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        m_textures[map.filename] = texture;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
    doneCurrent();

    update();
}

void Realtime::settingsChanged() {
    // Only regenerate geometry when tessellation changes
    bool geometryChanged = settings.shapeParameter1 != m_builtParam1 || settings.shapeParameter2 != m_builtParam2;

    if (m_shaderProgram != 0 && geometryChanged) {
        makeCurrent();
        rebuildMeshes();
        doneCurrent();
    }

    // Also redraw for near/far plane changes
    update();
}

// ================== Camera Movement!

void Realtime::keyPressEvent(QKeyEvent *event) {
    if (event->isAutoRepeat()) return;


    // B: Benchmark current lighting pipeline ::::: chatgpt
    if (event->key() == Qt::Key_B) {
        if (m_renderMode == 0 || m_renderMode == 7) {
            if (m_timerQuery == 0 || !m_sceneLoaded) {
                std::cout << "Benchmark unavailable." << std::endl;
                return;
            }

            resetBenchmark();
            m_benchmarkEnabled = true;

            std::cout << "Starting GPU benchmark..." << std::endl;
            update();
        } else {
            std::cout << "Select forward (1) or deferred (8) first." << std::endl;
        }

        return;
    }


    // Preserve original depth toggle
    if (event->key() == Qt::Key_F) {
        m_benchmarkEnabled = false;
        resetBenchmark();

        m_renderMode = m_renderMode == 1 ? 0 : 1;
        update();
        return;
    }

    // Select framebuffer visualization
    if (event->key() >= Qt::Key_1 && event->key() <= Qt::Key_8) {
        m_benchmarkEnabled = false;
        resetBenchmark();

        m_renderMode = event->key() - Qt::Key_1;
        update();
        return;
    }

    m_keyMap[Qt::Key(event->key())] = true;
}



void Realtime::keyReleaseEvent(QKeyEvent *event) {
    if (event->isAutoRepeat()) return;
    m_keyMap[Qt::Key(event->key())] = false;
}

void Realtime::mousePressEvent(QMouseEvent *event) {
    if (event->buttons().testFlag(Qt::LeftButton)) {
        m_mouseDown = true;
        setFocus(Qt::MouseFocusReason);
        m_prev_mouse_pos = glm::vec2(event->position().x(), event->position().y());
    }
}

void Realtime::mouseReleaseEvent(QMouseEvent *event) {
    if (!event->buttons().testFlag(Qt::LeftButton)) {
        m_mouseDown = false;
    }
}

void Realtime::mouseMoveEvent(QMouseEvent *event) {
    if (!m_mouseDown || !m_sceneLoaded) return;

    // Current mouse position and displacement
    glm::vec2 currentPos(event->position().x(), event->position().y());
    glm::vec2 delta = currentPos - m_prev_mouse_pos;
    m_prev_mouse_pos = currentPos;

    // Apply yaw and pitch
    m_camera.rotate(delta.x, delta.y);

    update();
}

void Realtime::timerEvent(QTimerEvent *event) {
    int elapsedms = m_elapsedTimer.elapsed();
    float deltaTime = elapsedms * 0.001f;
    m_elapsedTimer.restart();

    if (!m_sceneLoaded) return;

    // Build camera movement direction
    glm::vec3 direction(0.f);

    // Forward and backward
    if (m_keyMap[Qt::Key_W]) direction += m_camera.getLook();
    if (m_keyMap[Qt::Key_S]) direction -= m_camera.getLook();

    // Left and right
    if (m_keyMap[Qt::Key_A]) direction -= m_camera.getRight();
    if (m_keyMap[Qt::Key_D]) direction += m_camera.getRight();

    // Vertical movement uses world Y
    if (m_keyMap[Qt::Key_Space]) direction += glm::vec3(0.f, 1.f, 0.f);
    if (m_keyMap[Qt::Key_Control]) direction -= glm::vec3(0.f, 1.f, 0.f);

    // Normalize to maintain 5 units/sec when moving diagonally
    if (glm::dot(direction, direction) > 0.f) {
        m_camera.translate(glm::normalize(direction) * 5.f * deltaTime);
    }

    update();
}










// DO NOT EDIT
void Realtime::saveViewportImage(std::string filePath) {
    // Make sure we have the right context and everything has been drawn
    makeCurrent();

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    int fixedWidth = viewport[2];
    int fixedHeight = viewport[3];

    // Create Frame Buffer
    GLuint fbo;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    // Create a color attachment texture
    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, fixedWidth, fixedHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

    // Optional: Create a depth buffer if your rendering uses depth testing
    GLuint rbo;
    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT, fixedWidth, fixedHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbo);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::cerr << "Error: Framebuffer is not complete!" << std::endl;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }

    // Render to the FBO
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, fixedWidth, fixedHeight);

    // Clear and render your scene here
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    paintGL();

    // Read pixels from framebuffer
    std::vector<unsigned char> pixels(fixedWidth * fixedHeight * 3);
    glReadPixels(0, 0, fixedWidth, fixedHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());

    // Unbind the framebuffer to return to default rendering to the screen
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    // Convert to QImage
    QImage image(pixels.data(), fixedWidth, fixedHeight, QImage::Format_RGB888);
    QImage flippedImage = image.mirrored(); // Flip the image vertically

    // Save to file using Qt
    QString qFilePath = QString::fromStdString(filePath);
    if (!flippedImage.save(qFilePath)) {
        std::cerr << "Failed to save image to " << filePath << std::endl;
    }

    // Clean up
    glDeleteTextures(1, &texture);
    glDeleteRenderbuffers(1, &rbo);
    glDeleteFramebuffers(1, &fbo);
}
