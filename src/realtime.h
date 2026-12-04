#pragma once

// Defined before including GLEW to suppress deprecation messages on macOS
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#endif
#include <GL/glew.h>
#include <glm/glm.hpp>

#include <unordered_map>
#include <QElapsedTimer>
#include <QOpenGLWidget>
#include <QTime>
#include <QTimer>
#include "camera/RealtimeCamera.h"
#include "utils/sceneparser.h"
#include <array>

class Realtime : public QOpenGLWidget
{
public:
    Realtime(QWidget *parent = nullptr);
    void finish();                                      // Called on program exit
    void sceneChanged();
    void settingsChanged();
    void saveViewportImage(std::string filePath);

public slots:
    void tick(QTimerEvent* event);                      // Called once per tick of m_timer

protected:
    void initializeGL() override;                       // Called once at the start of the program
    void paintGL() override;                            // Called whenever the OpenGL context changes or by an update() request
    void resizeGL(int width, int height) override;      // Called when window size changes

private:
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void timerEvent(QTimerEvent *event) override;

    void rebuildMeshes();

    // Tick Related Variables
    int m_timer;                                        // Stores timer which attempts to run ~60 times per second
    QElapsedTimer m_elapsedTimer;                       // Stores timer which keeps track of actual time between frames

    // Input Related Variables
    bool m_mouseDown = false;                           // Stores state of left mouse button
    glm::vec2 m_prev_mouse_pos;                         // Stores mouse position
    std::unordered_map<Qt::Key, bool> m_keyMap;         // Stores whether keys are pressed or not

    // Device Correction Variables
    double m_devicePixelRatio;

    struct MeshGPU {
        GLuint vao = 0;
        GLuint vbo = 0;
        GLsizei vertexCount = 0;
    };

    GLuint m_shaderProgram = 0;
    std::array<MeshGPU, 4> m_meshes{};

    int m_builtParam1 = -1;
    int m_builtParam2 = -1;

    RealtimeCamera m_camera;

    RenderData m_renderData{};
    bool m_sceneLoaded = false;



    // Cached light uniform locations
    struct LightUniforms {
        GLint type = -1;
        GLint color = -1;
        GLint position = -1;
        GLint direction = -1;
        GLint attenuation = -1;
        GLint angle = -1;
        GLint penumbra = -1;
    };

    // Cached shader uniform locations
    struct ShaderUniforms {
        GLint mvp = -1;
        GLint model = -1;
        GLint normalMatrix = -1;
        GLint cameraPos = -1;

        GLint ka = -1;
        GLint kd = -1;
        GLint ks = -1;

        GLint materialAmbient = -1;
        GLint materialDiffuse = -1;
        GLint materialSpecular = -1;
        GLint shininess = -1;

        // Texture uniforms
        //extracredit 1
        GLint diffuseTexture = -1;
        GLint useTexture = -1;
        GLint textureRepeat = -1;
        GLint textureBlend = -1;


        GLint lightCount = -1;
        std::array<LightUniforms, 128> lights{};
    };

    ShaderUniforms m_uniforms{};

    // Reuse uploaded textures across objects
    std::unordered_map<std::string, GLuint> m_textures;

    GLuint m_fallbackTexture = 0;

    //=======Project 6 gear up start:



    // Project 6: Offscreen framebuffer
    GLuint m_sceneFBO = 0;
    GLuint m_colorTexture = 0;
    GLuint m_depthTexture = 0;

    // Framebuffer dimensions in physical pixels
    int m_fboWidth = 0;
    int m_fboHeight = 0;

    // Fullscreen rendering
    GLuint m_fullscreenVAO = 0;
    GLuint m_fullscreenShader = 0;

    // 0: forward, 1: depth, 2: position, 3: normal,
    // 4: diffuse, 5: ambient, 6: specular, 7: deferred
    int m_renderMode = 0;

    void createFramebuffer(int width, int height);
    void deleteFramebuffer();
    void renderScene(bool geometryPass = false);
    void renderFullscreen();


    // Project 6: G-buffer attachments
    GLuint m_gBufferFBO = 0;

    GLuint m_gPosition = 0;
    GLuint m_gNormal = 0;
    GLuint m_gDiffuse = 0;
    GLuint m_gAmbient = 0;
    GLuint m_gSpecular = 0;

    GLuint m_geometryShader = 0;

    ShaderUniforms m_geometryUniforms{};

    void createGBuffer();
    GLuint createGBufferTexture(GLenum attachment);
    void cacheShaderUniforms(GLuint program, ShaderUniforms& uniforms);


    // Deferred lighting
    GLuint m_lightingShader = 0;
    ShaderUniforms m_lightingUniforms{};

    void renderLightingPass();
    void uploadLightingUniforms(const ShaderUniforms& uniforms);




    // GPU performance benchmarking, chatgpt recommendations
    GLuint m_timerQuery = 0;

    bool m_benchmarkEnabled = false;

    double m_totalGpuTime = 0.0;
    int m_benchmarkFrames = 0;
    int m_warmupFrames = 0;

    void beginBenchmark();
    void endBenchmark();
    void resetBenchmark();

};
