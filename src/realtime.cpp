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

    // Get shader uniform locations once after linking
    auto getUniform = [this](const std::string& name) {
        return glGetUniformLocation(m_shaderProgram, name.c_str());
    };

    m_uniforms.mvp = getUniform("mvp");
    m_uniforms.model = getUniform("model");
    m_uniforms.normalMatrix = getUniform("normalMatrix");
    m_uniforms.cameraPos = getUniform("cameraPos");

    m_uniforms.ka = getUniform("ka");
    m_uniforms.kd = getUniform("kd");
    m_uniforms.ks = getUniform("ks");

    m_uniforms.materialAmbient = getUniform("materialAmbient");
    m_uniforms.materialDiffuse = getUniform("materialDiffuse");
    m_uniforms.materialSpecular = getUniform("materialSpecular");
    m_uniforms.shininess = getUniform("shininess");

    //extra credit 1
    m_uniforms.diffuseTexture = getUniform("diffuseTexture");
    m_uniforms.useTexture = getUniform("useTexture");
    m_uniforms.textureRepeat = getUniform("textureRepeat");
    m_uniforms.textureBlend = getUniform("textureBlend");

    m_uniforms.lightCount = getUniform("lightCount");

    // Cache uniform locations for eight possible lights
    for (int i = 0; i < 8; i++) {
        std::string prefix = "lights[" + std::to_string(i) + "].";
        LightUniforms& u = m_uniforms.lights[i];

        u.type = getUniform(prefix + "type");
        u.color = getUniform(prefix + "color");
        u.position = getUniform(prefix + "position");
        u.direction = getUniform(prefix + "direction");
        u.attenuation = getUniform(prefix + "attenuation");
        u.angle = getUniform(prefix + "angle");
        u.penumbra = getUniform(prefix + "penumbra");
    }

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
    glClearColor(0.f, 0.f, 0.f, 1.f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_sceneLoaded || m_shaderProgram == 0) return;

    // Scene camera
    float aspect = static_cast<float>(width()) / std::max(1, height());
    glm::mat4 view = m_camera.getViewMatrix();
    glm::mat4 projection = m_camera.getProjectionMatrix(aspect, settings.nearPlane, settings.farPlane);
    glm::vec3 eye = m_camera.getPosition();

    glUseProgram(m_shaderProgram);

    // Texture sampler uses texture unit 0
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(m_uniforms.diffuseTexture, 0);

    // Camera position for specular lighting
    glUniform3f(m_uniforms.cameraPos, eye.x, eye.y, eye.z);

    // Global lighting coefficients
    const SceneGlobalData& global = m_renderData.globalData;
    glUniform1f(m_uniforms.ka, global.ka);
    glUniform1f(m_uniforms.kd, global.kd);
    glUniform1f(m_uniforms.ks, global.ks);

    // Maximum eight simultaneous lights
    int lightCount = std::min(8, static_cast<int>(m_renderData.lights.size()));

    glUniform1i(m_uniforms.lightCount, lightCount);

    // Upload light data once per frame
    for (int i = 0; i < lightCount; i++) {
        const SceneLightData& light = m_renderData.lights[i];
        const LightUniforms& u = m_uniforms.lights[i];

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

        glUniformMatrix4fv(m_uniforms.mvp, 1, GL_FALSE, glm::value_ptr(mvp));
        glUniformMatrix4fv(m_uniforms.model, 1, GL_FALSE, glm::value_ptr(model));
        glUniformMatrix3fv(m_uniforms.normalMatrix, 1, GL_FALSE, glm::value_ptr(normalMatrix));

        // Object material
        const SceneMaterial& material = shape.primitive.material;

        glUniform3f(m_uniforms.materialAmbient, material.cAmbient.r, material.cAmbient.g, material.cAmbient.b);
        glUniform3f(m_uniforms.materialDiffuse, material.cDiffuse.r, material.cDiffuse.g, material.cDiffuse.b);
        glUniform3f(m_uniforms.materialSpecular, material.cSpecular.r, material.cSpecular.g, material.cSpecular.b);
        glUniform1f(m_uniforms.shininess, material.shininess);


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
        glUniform1i(m_uniforms.useTexture, hasTexture ? 1 : 0);
        glUniform2f(m_uniforms.textureRepeat, map.repeatU, map.repeatV);
        glUniform1f(m_uniforms.textureBlend, std::clamp(material.blend, 0.f, 1.f));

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
