#include <android/log.h>
#include <android/input.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

#define LOG_TAG "SpeedworldNative"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

struct GameState {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0;
    GLint positionLocation = -1;
    GLint colorLocation = -1;
    int width = 1;
    int height = 1;
    bool animating = false;
    bool throttle = false;
    bool brake = false;
    float steering = 0.0f;
    float carOffset = 0.0f;
    float speed = 0.0f;
    float roadScroll = 0.0f;
    std::chrono::steady_clock::time_point previousFrame;
};

struct Vertex {
    float x, y, r, g, b, a;
};

void pushVertex(std::vector<float>& vertices, float x, float y,
                float r, float g, float b, float a = 1.0f) {
    vertices.insert(vertices.end(), {x, y, r, g, b, a});
}

void addTriangle(std::vector<float>& v,
                 float x0, float y0, float x1, float y1, float x2, float y2,
                 float r, float g, float b, float a = 1.0f) {
    pushVertex(v, x0, y0, r, g, b, a);
    pushVertex(v, x1, y1, r, g, b, a);
    pushVertex(v, x2, y2, r, g, b, a);
}

void addRect(std::vector<float>& v, float x0, float y0, float x1, float y1,
             float r, float g, float b, float a = 1.0f) {
    addTriangle(v, x0, y0, x1, y0, x1, y1, r, g, b, a);
    addTriangle(v, x0, y0, x1, y1, x0, y1, r, g, b, a);
}

GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE) {
        GLint length = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(std::max(1, length)));
        glGetShaderInfoLog(shader, length, nullptr, log.data());
        LOGE("Shader compilation failed: %s", log.data());
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint createProgram() {
    static const char* vertexSource =
        "attribute vec2 aPosition;\n"
        "attribute vec4 aColor;\n"
        "varying vec4 vColor;\n"
        "void main() { gl_Position = vec4(aPosition, 0.0, 1.0); vColor = aColor; }\n";

    static const char* fragmentSource =
        "precision mediump float;\n"
        "varying vec4 vColor;\n"
        "void main() { gl_FragColor = vColor; }\n";

    const GLuint vertex = compileShader(GL_VERTEX_SHADER, vertexSource);
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (!vertex || !fragment) {
        if (vertex) glDeleteShader(vertex);
        if (fragment) glDeleteShader(fragment);
        return 0;
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertex);
    glAttachShader(program, fragment);
    glLinkProgram(program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE) {
        GLint length = 0;
        glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
        std::vector<char> log(static_cast<size_t>(std::max(1, length)));
        glGetProgramInfoLog(program, length, nullptr, log.data());
        LOGE("Program link failed: %s", log.data());
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

bool initialiseDisplay(GameState& game, ANativeWindow* window) {
    game.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (game.display == EGL_NO_DISPLAY) {
        LOGE("Unable to get EGL display");
        return false;
    }

    if (eglInitialize(game.display, nullptr, nullptr) != EGL_TRUE) {
        LOGE("Unable to initialise EGL");
        game.display = EGL_NO_DISPLAY;
        return false;
    }

    const EGLint configAttributes[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_NONE
    };

    EGLConfig config = nullptr;
    EGLint configCount = 0;
    if (eglChooseConfig(game.display, configAttributes, &config, 1, &configCount) != EGL_TRUE ||
        configCount == 0) {
        LOGE("No compatible EGL configuration");
        return false;
    }

    EGLint format = 0;
    eglGetConfigAttrib(game.display, config, EGL_NATIVE_VISUAL_ID, &format);
    ANativeWindow_setBuffersGeometry(window, 0, 0, format);

    game.surface = eglCreateWindowSurface(game.display, config, window, nullptr);
    if (game.surface == EGL_NO_SURFACE) {
        LOGE("Unable to create EGL surface: 0x%x", eglGetError());
        return false;
    }

    const EGLint contextAttributes[] = {
        EGL_CONTEXT_CLIENT_VERSION, 2,
        EGL_NONE
    };
    game.context = eglCreateContext(game.display, config, EGL_NO_CONTEXT, contextAttributes);
    if (game.context == EGL_NO_CONTEXT ||
        eglMakeCurrent(game.display, game.surface, game.surface, game.context) != EGL_TRUE) {
        LOGE("Unable to create or activate GLES2 context");
        return false;
    }

    game.width = ANativeWindow_getWidth(window);
    game.height = ANativeWindow_getHeight(window);
    game.program = createProgram();
    if (!game.program) return false;

    game.positionLocation = glGetAttribLocation(game.program, "aPosition");
    game.colorLocation = glGetAttribLocation(game.program, "aColor");
    glViewport(0, 0, game.width, game.height);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    game.previousFrame = std::chrono::steady_clock::now();
    LOGI("OpenGL ES2 renderer initialised: %dx%d", game.width, game.height);
    return true;
}

void shutdownDisplay(GameState& game) {
    if (game.display != EGL_NO_DISPLAY) {
        eglMakeCurrent(game.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (game.program) glDeleteProgram(game.program);
        if (game.context != EGL_NO_CONTEXT) eglDestroyContext(game.display, game.context);
        if (game.surface != EGL_NO_SURFACE) eglDestroySurface(game.display, game.surface);
        eglTerminate(game.display);
    }
    game.display = EGL_NO_DISPLAY;
    game.surface = EGL_NO_SURFACE;
    game.context = EGL_NO_CONTEXT;
    game.program = 0;
}

void updateGame(GameState& game) {
    const auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - game.previousFrame).count();
    game.previousFrame = now;
    dt = std::clamp(dt, 0.0f, 0.05f);

    if (game.throttle && !game.brake) {
        game.speed = std::min(180.0f, game.speed + 58.0f * dt);
    } else if (game.brake) {
        game.speed = std::max(0.0f, game.speed - 115.0f * dt);
    } else {
        game.speed = std::max(0.0f, game.speed - 13.0f * dt);
    }

    game.carOffset = std::clamp(game.carOffset + game.steering * dt * (0.75f + game.speed * 0.003f),
                                -0.62f, 0.62f);
    game.roadScroll = std::fmod(game.roadScroll + game.speed * dt * 0.004f, 1.0f);
}

void drawGame(GameState& game) {
    if (!game.program) return;

    std::vector<float> vertices;
    vertices.reserve(1800);

    // A simple sky, grass verge and perspective road.
    addRect(vertices, -1.0f, -1.0f, 1.0f, 0.18f, 0.18f, 0.43f, 0.23f);
    addRect(vertices, -1.0f, 0.18f, 1.0f, 1.0f, 0.40f, 0.69f, 0.88f);

    addTriangle(vertices, -0.27f, 0.19f, 0.27f, 0.19f, 0.96f, -1.0f, 0.18f, 0.19f, 0.22f);
    addTriangle(vertices, -0.27f, 0.19f, 0.96f, -1.0f, -0.96f, -1.0f, 0.18f, 0.19f, 0.22f);

    // Road shoulders and edge lines.
    addTriangle(vertices, -0.30f, 0.19f, -0.27f, 0.19f, -0.96f, -1.0f, 0.88f, 0.83f, 0.66f);
    addTriangle(vertices, 0.27f, 0.19f, 0.30f, 0.19f, 0.96f, -1.0f, 0.88f, 0.83f, 0.66f);

    // Stylised roadside trees.
    for (int i = 0; i < 5; ++i) {
        const float y = 0.12f - static_cast<float>(i) * 0.22f;
        const float scale = 1.0f - static_cast<float>(i) * 0.12f;
        const float leftX = -0.48f - static_cast<float>(i) * 0.095f;
        const float rightX = -leftX;
        const float trunkW = 0.025f * scale;
        addRect(vertices, leftX - trunkW, y - 0.18f * scale, leftX + trunkW, y,
                0.30f, 0.18f, 0.09f);
        addTriangle(vertices, leftX - 0.10f * scale, y - 0.01f,
                    leftX, y + 0.19f * scale, leftX + 0.10f * scale, y - 0.01f,
                    0.06f, 0.31f, 0.15f);
        addRect(vertices, rightX - trunkW, y - 0.18f * scale, rightX + trunkW, y,
                0.30f, 0.18f, 0.09f);
        addTriangle(vertices, rightX - 0.10f * scale, y - 0.01f,
                    rightX, y + 0.19f * scale, rightX + 0.10f * scale, y - 0.01f,
                    0.06f, 0.31f, 0.15f);
    }

    // Moving dashed centre line gives a basic sense of forward motion.
    for (int i = 0; i < 7; ++i) {
        float t = std::fmod(static_cast<float>(i) / 7.0f + game.roadScroll, 1.0f);
        float y = 0.17f - t * 1.12f;
        float halfWidth = 0.006f + t * 0.018f;
        float dashHeight = 0.018f + t * 0.050f;
        addRect(vertices, -halfWidth, y - dashHeight, halfWidth, y,
                0.94f, 0.93f, 0.83f);
    }

    // Player vehicle: wheels, body, cabin and highlights.
    const float cx = game.carOffset;
    addRect(vertices, cx - 0.145f, -0.88f, cx - 0.085f, -0.59f, 0.035f, 0.04f, 0.05f);
    addRect(vertices, cx + 0.085f, -0.88f, cx + 0.145f, -0.59f, 0.035f, 0.04f, 0.05f);
    addRect(vertices, cx - 0.125f, -0.89f, cx + 0.125f, -0.55f, 0.72f, 0.08f, 0.10f);
    addTriangle(vertices, cx - 0.105f, -0.64f, cx + 0.105f, -0.64f,
                cx + 0.078f, -0.51f, 0.12f, 0.21f, 0.29f);
    addTriangle(vertices, cx - 0.105f, -0.64f, cx + 0.078f, -0.51f,
                cx - 0.078f, -0.51f, 0.12f, 0.21f, 0.29f);
    addRect(vertices, cx - 0.095f, -0.88f, cx - 0.045f, -0.84f, 1.0f, 0.78f, 0.30f);
    addRect(vertices, cx + 0.045f, -0.88f, cx + 0.095f, -0.84f, 1.0f, 0.78f, 0.30f);

    // Minimal HUD: speed bar and touch-control zones.
    addRect(vertices, -0.94f, 0.83f, -0.58f, 0.91f, 0.04f, 0.06f, 0.08f, 0.70f);
    addRect(vertices, -0.93f, 0.845f, -0.93f + 0.34f * (game.speed / 180.0f), 0.895f,
            0.20f, 0.82f, 0.97f, 0.95f);

    addRect(vertices, -0.96f, -0.96f, -0.70f, -0.73f,
            0.12f, 0.18f, 0.24f, 0.50f);
    addRect(vertices, -0.28f, -0.96f, 0.28f, -0.73f,
            game.throttle ? 0.08f : 0.12f, game.throttle ? 0.54f : 0.18f,
            game.throttle ? 0.27f : 0.24f, 0.62f);
    addRect(vertices, 0.70f, -0.96f, 0.96f, -0.73f,
            0.12f, 0.18f, 0.24f, 0.50f);
    addRect(vertices, 0.76f, 0.76f, 0.96f, 0.92f,
            game.brake ? 0.85f : 0.35f, 0.12f, 0.12f, 0.65f);

    glViewport(0, 0, game.width, game.height);
    glClearColor(0.40f, 0.69f, 0.88f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(game.program);

    glEnableVertexAttribArray(static_cast<GLuint>(game.positionLocation));
    glEnableVertexAttribArray(static_cast<GLuint>(game.colorLocation));
    constexpr GLsizei stride = static_cast<GLsizei>(6 * sizeof(float));
    glVertexAttribPointer(static_cast<GLuint>(game.positionLocation), 2, GL_FLOAT, GL_FALSE,
                          stride, vertices.data());
    glVertexAttribPointer(static_cast<GLuint>(game.colorLocation), 4, GL_FLOAT, GL_FALSE,
                          stride, vertices.data() + 2);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size() / 6));
    glDisableVertexAttribArray(static_cast<GLuint>(game.positionLocation));
    glDisableVertexAttribArray(static_cast<GLuint>(game.colorLocation));
}

void handleCommand(android_app* app, int32_t command) {
    auto* game = static_cast<GameState*>(app->userData);
    if (!game) return;

    switch (command) {
        case APP_CMD_INIT_WINDOW:
            if (app->window && initialiseDisplay(*game, app->window)) {
                game->animating = true;
            } else {
                LOGE("Window initialisation failed");
            }
            break;
        case APP_CMD_TERM_WINDOW:
            game->animating = false;
            shutdownDisplay(*game);
            break;
        case APP_CMD_GAINED_FOCUS:
            game->animating = app->window != nullptr && game->display != EGL_NO_DISPLAY;
            break;
        case APP_CMD_LOST_FOCUS:
            game->animating = false;
            break;
        default:
            break;
    }
}

int32_t handleInput(android_app* app, AInputEvent* event) {
    auto* game = static_cast<GameState*>(app->userData);
    if (!game || AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION) return 0;

    const int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
    if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_CANCEL) {
        game->steering = 0.0f;
        game->throttle = false;
        game->brake = false;
        return 1;
    }

    if (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_MOVE ||
        action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        const float x = AMotionEvent_getX(event, 0);
        const float y = AMotionEvent_getY(event, 0);
        const float xRatio = x / static_cast<float>(std::max(1, game->width));
        const float yRatio = y / static_cast<float>(std::max(1, game->height));

        game->steering = xRatio < 0.32f ? -1.0f : (xRatio > 0.68f ? 1.0f : 0.0f);
        game->throttle = yRatio > 0.58f && xRatio >= 0.32f && xRatio <= 0.68f;
        game->brake = xRatio > 0.72f && yRatio < 0.28f;
        return 1;
    }
    return 0;
}

} // namespace

void android_main(android_app* app) {
    app_dummy();

    GameState game;
    app->userData = &game;
    app->onAppCmd = handleCommand;
    app->onInputEvent = handleInput;

    LOGI("Speedworld native C++ test started");

    while (!app->destroyRequested) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int timeout = game.animating ? 0 : -1;

        while (ALooper_pollAll(timeout, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) break;
            if (timeout == 0) break;
        }

        if (game.animating && game.display != EGL_NO_DISPLAY) {
            updateGame(game);
            drawGame(game);
            if (eglSwapBuffers(game.display, game.surface) != EGL_TRUE) {
                LOGE("eglSwapBuffers failed: 0x%x", eglGetError());
                game.animating = false;
            }
        }
    }

    shutdownDisplay(game);
    LOGI("Speedworld native C++ test stopped");
}
