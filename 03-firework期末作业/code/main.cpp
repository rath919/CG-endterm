// Fireworks - a compact CPU particle system with OpenGL 3.3.
//
// The show runs by itself: every few seconds it launches one to three random
// shells, each bursting into a random style.  Move the camera with left-drag
// (orbit) and the wheel (zoom); right-click launches a shell where you aim.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#define GLFW_INCLUDE_NONE
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "shaders.h"
#include "audio.h"
#include "smoke.h"
#include "sysu_emblem.h"

namespace {

// ---------------------------------------------------------------------------
// Minimal OpenGL loader: only the entry points used by this file.
// ---------------------------------------------------------------------------
#define GL_FUNCTIONS(X)                                                              \
    X(PFNGLVIEWPORTPROC, glViewport)                                                 \
    X(PFNGLCLEARCOLORPROC, glClearColor)                                             \
    X(PFNGLCLEARPROC, glClear)                                                       \
    X(PFNGLENABLEPROC, glEnable)                                                     \
    X(PFNGLDISABLEPROC, glDisable)                                                   \
    X(PFNGLDEPTHFUNCPROC, glDepthFunc)                                               \
    X(PFNGLDEPTHMASKPROC, glDepthMask)                                               \
    X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate)                               \
    X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                                   \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                                   \
    X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)                             \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)                   \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)                           \
    X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor)                           \
    X(PFNGLGENBUFFERSPROC, glGenBuffers)                                             \
    X(PFNGLBINDBUFFERPROC, glBindBuffer)                                             \
    X(PFNGLBUFFERDATAPROC, glBufferData)                                             \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                       \
    X(PFNGLDRAWARRAYSPROC, glDrawArrays)                                             \
    X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced)                           \
    X(PFNGLCREATESHADERPROC, glCreateShader)                                         \
    X(PFNGLSHADERSOURCEPROC, glShaderSource)                                         \
    X(PFNGLCOMPILESHADERPROC, glCompileShader)                                       \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                           \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                 \
    X(PFNGLDELETESHADERPROC, glDeleteShader)                                         \
    X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                       \
    X(PFNGLATTACHSHADERPROC, glAttachShader)                                         \
    X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                           \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                         \
    X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                               \
    X(PFNGLUSEPROGRAMPROC, glUseProgram)                                             \
    X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                       \
    X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                             \
    X(PFNGLUNIFORM1IPROC, glUniform1i)                                               \
    X(PFNGLUNIFORM1FPROC, glUniform1f)                                               \
    X(PFNGLUNIFORM2FPROC, glUniform2f)                                               \
    X(PFNGLUNIFORM3FPROC, glUniform3f)                                               \
    X(PFNGLUNIFORM3FVPROC, glUniform3fv)                                             \
    X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv)                                 \
    X(PFNGLGENTEXTURESPROC, glGenTextures)                                           \
    X(PFNGLBINDTEXTUREPROC, glBindTexture)                                           \
    X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                                       \
    X(PFNGLTEXIMAGE2DPROC, glTexImage2D)                                             \
    X(PFNGLTEXPARAMETERIPROC, glTexParameteri)                                       \
    X(PFNGLDELETETEXTURESPROC, glDeleteTextures)                                     \
    X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                                   \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                   \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)                         \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)                     \
    X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)                             \
    X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers)                                 \
    X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer)                                 \
    X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage)                           \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer)                   \
    X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers)

#define GL_DEFINE(type, name) type name = nullptr;
GL_FUNCTIONS(GL_DEFINE)
#undef GL_DEFINE

bool loadGL() {
#define GL_LOAD(type, name)                                                          \
    name = reinterpret_cast<type>(glfwGetProcAddress(#name));                        \
    if (!name) {                                                                     \
        std::fprintf(stderr, "missing OpenGL entry point: %s\n", #name);             \
        return false;                                                                \
    }
    GL_FUNCTIONS(GL_LOAD)
#undef GL_LOAD
    return true;
}

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
constexpr float kPi = 3.14159265358979f;
constexpr float kFov = 50.0f;
constexpr float kGroundRadius = 8000.0f;
constexpr float kRocketGravity = 14.0f;
constexpr int kMaxParticles = 20000;
constexpr int kMaxLights = 8;

std::mt19937 gRng(std::random_device{}());

float randomFloat(float a, float b) {
    return std::uniform_real_distribution<float>(a, b)(gRng);
}

int randomInt(int a, int b) {
    return std::uniform_int_distribution<int>(a, b)(gRng);
}

glm::vec3 randomDirection() {
    const float z = randomFloat(-1.0f, 1.0f);
    const float angle = randomFloat(0.0f, 2.0f * kPi);
    const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
    return glm::vec3(r * std::cos(angle), z, r * std::sin(angle));
}

// ---------------------------------------------------------------------------
// Shader helpers
// ---------------------------------------------------------------------------
GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::fprintf(stderr, "shader compile error:\n%s\n", log);
    }
    return shader;
}

GLuint createProgram(const char* vertexSource, const char* fragmentSource) {
    const GLuint vs = compileShader(GL_VERTEX_SHADER, vertexSource);
    const GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        std::fprintf(stderr, "program link error:\n%s\n", log);
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return program;
}

void setMat4(GLuint program, const char* name, const glm::mat4& value) {
    glUniformMatrix4fv(glGetUniformLocation(program, name), 1, GL_FALSE, glm::value_ptr(value));
}

void setVec3(GLuint program, const char* name, const glm::vec3& value) {
    glUniform3f(glGetUniformLocation(program, name), value.x, value.y, value.z);
}

void bindTexture(GLenum target, GLuint texture, int unit) {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
    glBindTexture(target, texture);
}

// ---------------------------------------------------------------------------
// Camera (orbit with the left mouse button, zoom with the wheel)
// ---------------------------------------------------------------------------
constexpr float kDefaultPitch = -6.0f;
constexpr float kDefaultDistance = 120.0f;
float gYaw = 0.0f;
float gPitch = kDefaultPitch;
float gDistance = kDefaultDistance;
bool gShowSmoke = true;
bool gDragging = false;
double gLastMouseX = 0.0;
double gLastMouseY = 0.0;

// Zoom from the waterfront panorama towards the centre of the bursts.
glm::vec3 cameraTarget() {
    const float wide = glm::smoothstep(45.0f, kDefaultDistance, gDistance);
    return glm::vec3(0.0f, glm::mix(35.0f, 18.0f, wide), 0.0f);
}

float minPitchDegrees() {
    const float ratio = glm::clamp((4.0f - cameraTarget().y) / gDistance, -1.0f, 1.0f);
    return std::max(glm::degrees(std::asin(ratio)), -85.0f);
}

glm::vec3 cameraPosition() {
    const float yawRad = glm::radians(gYaw);
    const float pitchRad = glm::radians(gPitch);
    const glm::vec3 offset(std::cos(pitchRad) * std::sin(yawRad), std::sin(pitchRad),
                           std::cos(pitchRad) * std::cos(yawRad));
    return cameraTarget() + offset * gDistance;
}

glm::vec3 cameraRight() {
    const glm::vec3 forward = glm::normalize(cameraTarget() - cameraPosition());
    return glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
}

// The cursor is in window coordinates, even on a HiDPI framebuffer.
bool pickBurstPoint(GLFWwindow* window, glm::vec3& out) {
    double x, y;
    int width, height, fbWidth, fbHeight;
    glfwGetCursorPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    if (width <= 0 || height <= 0 || fbWidth <= 0 || fbHeight <= 0) return false;

    const glm::vec3 target = cameraTarget();
    const glm::vec3 forward = glm::normalize(target - cameraPosition());
    const glm::vec3 right = cameraRight();
    const glm::vec3 up = glm::cross(right, forward);
    const float halfHeight = gDistance * std::tan(glm::radians(kFov * 0.5f));
    const float halfWidth = halfHeight * fbWidth / fbHeight;

    // Aim on the plane through the orbit target, parallel to the image.
    // Unlike a horizontal plane, this also works when looking along the horizon.
    const float ndcX = static_cast<float>(2.0 * x / width - 1.0);
    const float ndcY = static_cast<float>(1.0 - 2.0 * y / height);
    out = target + right * (halfWidth * ndcX) + up * (halfHeight * ndcY);

    // Keep low clicks above the water and wide-window clicks inside the skyline.
    out.y = glm::clamp(out.y, 16.0f, 76.0f);
    constexpr float kPlayRadius = 125.0f;
    const float radius = glm::length(glm::vec2(out.x, out.z));
    if (radius > kPlayRadius) {
        out.x *= kPlayRadius / radius;
        out.z *= kPlayRadius / radius;
    }
    return true;
}

void launchRocketAt(const glm::vec3& burstPos);

void mouseButtonCallback(GLFWwindow* window, int button, int action, int /*mods*/) {
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        gDragging = action == GLFW_PRESS;
        if (gDragging) {
            glfwGetCursorPos(window, &gLastMouseX, &gLastMouseY);
        }
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT && action == GLFW_PRESS) {
        glm::vec3 target;
        if (pickBurstPoint(window, target)) {
            launchRocketAt(target);
        }
    }
}

void cursorCallback(GLFWwindow* /*window*/, double x, double y) {
    if (!gDragging) {
        return;
    }
    gYaw += static_cast<float>(x - gLastMouseX) * 0.25f;
    gPitch += static_cast<float>(y - gLastMouseY) * 0.20f;
    gPitch = glm::clamp(gPitch, minPitchDegrees(), 78.0f);
    gLastMouseX = x;
    gLastMouseY = y;
}

void scrollCallback(GLFWwindow* /*window*/, double /*xoffset*/, double yoffset) {
    gDistance = glm::clamp(gDistance * std::pow(0.9f, static_cast<float>(yoffset)), 20.0f, 160.0f);
    gPitch = glm::clamp(gPitch, minPitchDegrees(), 78.0f);
}

// ---------------------------------------------------------------------------
// Render targets (HDR scene + one half-resolution bloom buffer pair)
// ---------------------------------------------------------------------------
struct Targets {
    int width = 0;
    int height = 0;
    int bloomWidth = 1;
    int bloomHeight = 1;
    GLuint fbo = 0;
    GLuint color = 0;
    GLuint depth = 0;
    GLuint bloomFbo = 0;
    GLuint bloom[2] = {0, 0};
};

Targets gTargets;

void destroyTargets() {
    if (gTargets.fbo) glDeleteFramebuffers(1, &gTargets.fbo);
    if (gTargets.bloomFbo) glDeleteFramebuffers(1, &gTargets.bloomFbo);
    if (gTargets.color) glDeleteTextures(1, &gTargets.color);
    if (gTargets.bloom[0]) glDeleteTextures(2, gTargets.bloom);
    if (gTargets.depth) glDeleteRenderbuffers(1, &gTargets.depth);
    gTargets = Targets();
}

void createTargets(int width, int height) {
    if (width == gTargets.width && height == gTargets.height && gTargets.fbo) {
        return;
    }
    destroyTargets();
    gTargets.width = width;
    gTargets.height = height;
    gTargets.bloomWidth = std::max(1, width / 2);
    gTargets.bloomHeight = std::max(1, height / 2);

    glGenFramebuffers(1, &gTargets.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gTargets.fbo);
    glGenTextures(1, &gTargets.color);
    glBindTexture(GL_TEXTURE_2D, gTargets.color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gTargets.color, 0);

    glGenRenderbuffers(1, &gTargets.depth);
    glBindRenderbuffer(GL_RENDERBUFFER, gTargets.depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, gTargets.depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        std::fprintf(stderr, "scene framebuffer is incomplete\n");
    }

    glGenFramebuffers(1, &gTargets.bloomFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, gTargets.bloomFbo);
    glGenTextures(2, gTargets.bloom);
    for (GLuint texture : gTargets.bloom) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, gTargets.bloomWidth, gTargets.bloomHeight, 0,
                     GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ---------------------------------------------------------------------------
// Night-sky cubemap, generated procedurally
// ---------------------------------------------------------------------------
uint32_t hashU32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float hash01(int x, int y, int z) {
    const uint32_t h = hashU32(static_cast<uint32_t>(x) * 73856093u ^
                               static_cast<uint32_t>(y) * 19349663u ^
                               static_cast<uint32_t>(z) * 83492791u);
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

glm::vec3 cubeDirection(int face, float u, float v) {
    switch (face) {
    case 0: return glm::vec3(1.0f, -v, -u);
    case 1: return glm::vec3(-1.0f, -v, u);
    case 2: return glm::vec3(u, 1.0f, v);
    case 3: return glm::vec3(u, -1.0f, -v);
    case 4: return glm::vec3(u, -v, 1.0f);
    default: return glm::vec3(-u, -v, -1.0f);
    }
}

GLuint createSkyTexture() {
    const int size = 512;
    std::vector<unsigned char> pixels(static_cast<size_t>(size) * size * 3 * 6);
    for (int face = 0; face < 6; ++face) {
        for (int y = 0; y < size; ++y) {
            const float v = 2.0f * (static_cast<float>(y) + 0.5f) / size - 1.0f;
            for (int x = 0; x < size; ++x) {
                const float u = 2.0f * (static_cast<float>(x) + 0.5f) / size - 1.0f;
                const glm::vec3 dir = glm::normalize(cubeDirection(face, u, v));

                glm::vec3 color(0.0f);
                const float star = hash01(static_cast<int>(std::floor(dir.x * 900.0f)),
                                          static_cast<int>(std::floor(dir.y * 900.0f)),
                                          static_cast<int>(std::floor(dir.z * 900.0f)));
                if (star > 0.998f) {
                    const float b = (star - 0.998f) / 0.002f;
                    color = glm::vec3(0.8f, 0.85f, 1.0f) * (b * b * 1.6f);
                }

                color = glm::clamp(color, glm::vec3(0.0f), glm::vec3(1.0f));
                const size_t index =
                    ((static_cast<size_t>(face) * size + y) * size + x) * 3;
                pixels[index + 0] = static_cast<unsigned char>(color.r * 255.0f);
                pixels[index + 1] = static_cast<unsigned char>(color.g * 255.0f);
                pixels[index + 2] = static_cast<unsigned char>(color.b * 255.0f);
            }
        }
    }

    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
    for (int face = 0; face < 6; ++face) {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<GLenum>(face), 0, GL_RGB8, size,
                     size, 0, GL_RGB, GL_UNSIGNED_BYTE,
                     pixels.data() + static_cast<size_t>(face) * size * size * 3);
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    return texture;
}

// ---------------------------------------------------------------------------
// Ground: the outer surface of a huge sphere
// ---------------------------------------------------------------------------
glm::vec3 groundPoint(float phi, float theta) {
    const float sinPhi = std::sin(phi);
    return glm::vec3(kGroundRadius * sinPhi * std::cos(theta),
                     kGroundRadius * (std::cos(phi) - 1.0f),
                     kGroundRadius * sinPhi * std::sin(theta));
}

GLuint createGroundMesh(GLsizei& vertexCount) {
    constexpr int kStacks = 96;
    constexpr int kSlices = 128;
    std::vector<float> vertices;
    vertices.reserve(static_cast<size_t>(kStacks) * kSlices * 18);
    for (int stack = 0; stack < kStacks; ++stack) {
        const float phi0 = kPi * static_cast<float>(stack) / kStacks;
        const float phi1 = kPi * static_cast<float>(stack + 1) / kStacks;
        for (int slice = 0; slice < kSlices; ++slice) {
            const float theta0 = 2.0f * kPi * static_cast<float>(slice) / kSlices;
            const float theta1 = 2.0f * kPi * static_cast<float>(slice + 1) / kSlices;
            const glm::vec3 p00 = groundPoint(phi0, theta0);
            const glm::vec3 p01 = groundPoint(phi0, theta1);
            const glm::vec3 p10 = groundPoint(phi1, theta0);
            const glm::vec3 p11 = groundPoint(phi1, theta1);
            const glm::vec3 corners[6] = {p00, p10, p11, p00, p11, p01};
            for (int i = 0; i < 6; ++i) {
                vertices.push_back(corners[i].x);
                vertices.push_back(corners[i].y);
                vertices.push_back(corners[i].z);
            }
        }
    }
    vertexCount = static_cast<GLsizei>(vertices.size() / 3);

    GLuint vao = 0;
    GLuint vbo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices.size() * sizeof(float)),
                 vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
    return vao;
}

// ---------------------------------------------------------------------------
// Particles, shells and lights
// ---------------------------------------------------------------------------
struct Particle {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    glm::vec3 color{1.0f};
    float size = 0.2f;
    float life = 1.0f;
    float maxLife = 1.0f;
    float drag = 0.5f;
    float gravity = 3.0f;
    float phase = 0.0f;
    uint8_t splitGen = 0; // recursive splits left; 0 = stays a normal spark
    float fuse = 0.0f;    // seconds until this spark splits in place
    uint32_t shellId = 0; // identifies which recursive shell this star belongs to
};

struct Instance {
    glm::vec3 position;
    glm::vec3 velocity;
    glm::vec3 color;
    float size;
    float life;
    float phase;
};

enum class ShellType { Peony, Willow, Ring, Chrysanthemum, Recursive, Sysu, Count };

struct Rocket {
    glm::vec3 position{0.0f};
    glm::vec3 velocity{0.0f};
    glm::vec3 color{1.0f};
    ShellType type = ShellType::Peony;
    float trailTimer = 0.0f;
};

struct PointLight {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float intensity = 0.0f;
    float baseIntensity = 1.0f;
    float life = 0.0f;
    float maxLife = 1.0f;
};

const glm::vec3 kPalette[] = {
    glm::vec3(1.00f, 0.25f, 0.15f), glm::vec3(1.00f, 0.35f, 0.75f),
    glm::vec3(0.20f, 0.75f, 1.00f), glm::vec3(0.30f, 1.00f, 0.45f),
    glm::vec3(0.70f, 0.35f, 1.00f), glm::vec3(1.00f, 0.60f, 0.15f),
    glm::vec3(0.90f, 0.95f, 1.00f),
};
constexpr int kPaletteSize = static_cast<int>(sizeof(kPalette) / sizeof(kPalette[0]));

struct PendingSplit {
    glm::vec3 position;
    glm::vec3 velocity;
    glm::vec3 color;
    uint8_t splitGen = 0;
    uint32_t shellId = 0;
};

std::vector<Particle> gParticles;
std::vector<Rocket> gRockets;
std::vector<PointLight> gLights;
std::vector<Instance> gInstances;
std::vector<PendingSplit> gPendingSplits;

struct RecursiveShellState {
    uint32_t id = 0;
    glm::vec3 center{0.0f};
    float life = 0.0f;
    bool playedFirstSplit = false;
    bool playedSecondSplit = false;
};

// Recursive shells keep their slot for a while after bursting, because their
// particles are still on screen and each recursion layer should sound once.
std::vector<RecursiveShellState> gRecursiveShells;
uint32_t gNextShellId = 1;
float gTime = 0.0f;
float gLaunchTimer = 1.2f;

Particle* addSpark(const glm::vec3& position, const glm::vec3& velocity,
                   const glm::vec3& color, float size, float life, float drag, float gravity) {
    if (static_cast<int>(gParticles.size()) >= kMaxParticles) {
        return nullptr;
    }
    Particle p;
    p.position = position;
    p.velocity = velocity;
    p.color = color;
    p.size = size;
    p.life = p.maxLife = life;
    p.drag = drag;
    p.gravity = gravity;
    p.phase = randomFloat(0.0f, 2.0f * kPi);
    gParticles.push_back(p);
    return &gParticles.back();
}

void addLight(const glm::vec3& position, const glm::vec3& color, float intensity, float life) {
    if (static_cast<int>(gLights.size()) >= kMaxLights) {
        gLights.erase(gLights.begin());
    }
    PointLight light;
    light.position = position;
    light.color = color;
    light.intensity = intensity;
    light.baseIntensity = intensity;
    light.life = light.maxLife = life;
    gLights.push_back(light);
}

// ---------------------------------------------------------------------------
// Shells
// ---------------------------------------------------------------------------
void burstSysu(const glm::vec3& position, const glm::vec3& color) {
    // Freeze the camera plane at burst time. Equal drag and gravity preserve
    // the shape as it expands and falls.
    const glm::vec3 right = cameraRight();
    const glm::vec3 up = glm::cross(right, glm::normalize(cameraTarget() - cameraPosition()));
    constexpr float center = (kEmblemSize - 1) * 0.5f;
    const int budget = std::min(kEmblemSparks, kMaxParticles - static_cast<int>(gParticles.size()));
    int accumulator = 0;
    for (int y = 0; y < kEmblemSize; ++y) {
        for (int x = 0; x < kEmblemSize; ++x) {
            if (!(kEmblemRows[y][x / 64] & (1ULL << (x % 64)))) continue;
            // Thin the entire pattern evenly if the particle pool is nearly full.
            accumulator += budget;
            if (accumulator < kEmblemSparks) continue;
            accumulator -= kEmblemSparks;
            const glm::vec3 offset = right * (x - center) + up * (center - y);
            addSpark(position, offset * (22.0f / center), color * randomFloat(1.4f, 2.0f),
                     0.32f, randomFloat(2.3f, 2.9f), 1.05f, 1.6f);
        }
    }
}

void burst(const glm::vec3& position, ShellType type, glm::vec3 color) {
    glm::vec3 ringNormal(0.0f);
    if (type == ShellType::Sysu) {
        color = glm::vec3(0.08f, 1.0f, 0.42f);
        burstSysu(position, color);
    } else if (type == ShellType::Peony) {
        const int count = randomInt(380, 520);
        for (int i = 0; i < count; ++i) {
            const glm::vec3 dir = randomDirection();
            const glm::vec3 sparkColor =
                color * randomFloat(1.2f, 2.1f) + glm::vec3(randomFloat(0.0f, 0.35f));
            addSpark(position, dir * randomFloat(9.0f, 17.0f), sparkColor,
                     randomFloat(0.35f, 0.55f), randomFloat(1.6f, 2.5f), 0.5f, 3.0f);
        }
    } else if (type == ShellType::Willow) {
        const int count = randomInt(280, 380);
        for (int i = 0; i < count; ++i) {
            const glm::vec3 dir = randomDirection();
            const glm::vec3 sparkColor =
                glm::vec3(1.0f, 0.62f, 0.20f) * randomFloat(1.0f, 1.8f);
            addSpark(position, dir * randomFloat(5.0f, 12.0f), sparkColor,
                     randomFloat(0.28f, 0.42f), randomFloat(2.8f, 4.0f), 0.08f, 7.0f);
        }
    } else if (type == ShellType::Ring) {
        const glm::vec3 normal = randomDirection();
        ringNormal = normal;
        const glm::vec3 helper =
            std::abs(normal.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        const glm::vec3 axisU = glm::normalize(glm::cross(normal, helper));
        const glm::vec3 axisV = glm::cross(normal, axisU);
        const int count = 240;
        for (int i = 0; i < count; ++i) {
            const float angle = 2.0f * kPi * static_cast<float>(i) / count +
                                randomFloat(-0.03f, 0.03f);
            const glm::vec3 dir = axisU * std::cos(angle) + axisV * std::sin(angle);
            addSpark(position, dir * randomFloat(13.0f, 17.0f), color * randomFloat(1.3f, 2.0f),
                     randomFloat(0.35f, 0.50f), randomFloat(1.8f, 2.5f), 0.4f, 3.0f);
        }
    } else if (type == ShellType::Recursive) {
        // A wide, slow sphere.  One in eight stars gets a fuse; when it burns
        // down, that star turns into its own little burst in place.
        const uint32_t shellId = gNextShellId++;
        const int count = randomInt(360, 420);
        for (int i = 0; i < count; ++i) {
            const glm::vec3 dir = randomDirection();
            Particle* spark = addSpark(
                position, dir * randomFloat(13.0f, 19.0f),
                color * randomFloat(1.1f, 1.9f) + glm::vec3(randomFloat(0.0f, 0.25f)),
                randomFloat(0.32f, 0.45f), randomFloat(2.8f, 3.8f), 0.42f, 2.0f);
            if (spark != nullptr) {
                spark->shellId = shellId;
            }
            if (spark != nullptr && i % 8 == 0) {
                // Every split leaves room for one more recursion; only some of
                // the children actually take it (see emitSplit()).
                spark->splitGen = 2;
                spark->fuse = randomFloat(0.80f, 1.10f) + glm::length(spark->velocity) * 0.01f;
            }
        }
        gRecursiveShells.push_back({shellId, position, 4.0f});
    } else {
        const glm::vec3 second = glm::mix(color, glm::vec3(1.0f) - color, 0.6f);
        const int count = randomInt(450, 620);
        for (int i = 0; i < count; ++i) {
            const glm::vec3 dir = randomDirection();
            const glm::vec3 sparkColor =
                (i % 3 == 0 ? second : color) * randomFloat(1.2f, 2.1f);
            addSpark(position, dir * randomFloat(8.0f, 15.0f), sparkColor,
                     randomFloat(0.35f, 0.50f), randomFloat(2.2f, 3.4f), 0.45f, 3.5f);
        }
    }
    addLight(position, color, 100.0f, 0.9f);
    smokeBurst(position, color, ringNormal);
    audioPlayBoom(position);
}

int activeRecursiveShells() {
    int count = static_cast<int>(gRecursiveShells.size());
    for (const Rocket& rocket : gRockets) {
        if (rocket.type == ShellType::Recursive) {
            ++count;
        }
    }
    return count;
}

void updateRecursiveShells(float dt) {
    for (size_t i = 0; i < gRecursiveShells.size();) {
        gRecursiveShells[i].life -= dt;
        if (gRecursiveShells[i].life <= 0.0f) {
            gRecursiveShells[i] = gRecursiveShells.back();
            gRecursiveShells.pop_back();
        } else {
            ++i;
        }
    }
}

RecursiveShellState* findRecursiveShell(uint32_t id) {
    for (RecursiveShellState& shell : gRecursiveShells) {
        if (shell.id == id) {
            return &shell;
        }
    }
    return nullptr;
}

ShellType pickShellType() {
    constexpr int kSysuChancePercent = 10;
    if (randomInt(1, 100) <= kSysuChancePercent) return ShellType::Sysu;

    const ShellType last = activeRecursiveShells() >= 2
        ? ShellType::Chrysanthemum : ShellType::Recursive;
    return static_cast<ShellType>(randomInt(0, static_cast<int>(last)));
}

void launchRocket() {
    Rocket rocket;
    rocket.position = glm::vec3(randomFloat(-38.0f, 38.0f), 0.0f, randomFloat(-38.0f, 38.0f));
    rocket.velocity = glm::vec3(randomFloat(-2.0f, 2.0f), randomFloat(31.0f, 37.0f),
                                randomFloat(-2.0f, 2.0f));
    rocket.type = pickShellType();
    rocket.color = kPalette[randomInt(0, kPaletteSize - 1)];
    gRockets.push_back(rocket);
}

// Launch a shell that bursts exactly at the aimed point: it rises from directly
// below that point with just enough speed to apex at the requested height.
void launchRocketAt(const glm::vec3& burstPos) {
    Rocket rocket;
    rocket.position = glm::vec3(burstPos.x, 0.0f, burstPos.z);
    rocket.velocity = glm::vec3(0.0f, std::sqrt(2.0f * kRocketGravity * burstPos.y), 0.0f);
    rocket.type = pickShellType();
    rocket.color = kPalette[randomInt(0, kPaletteSize - 1)];
    gRockets.push_back(rocket);
}

void updateRockets(float dt) {
    for (size_t i = gRockets.size(); i-- > 0;) {
        Rocket& rocket = gRockets[i];
        rocket.velocity.y -= kRocketGravity * dt;
        rocket.position += rocket.velocity * dt;

        rocket.trailTimer -= dt;
        if (rocket.trailTimer <= 0.0f) {
            rocket.trailTimer = 0.025f;
            smokeTrail(rocket.position);
            addSpark(rocket.position, glm::vec3(0.0f, -2.0f, 0.0f),
                     glm::vec3(1.0f, 0.75f, 0.35f) * randomFloat(1.2f, 2.0f),
                     randomFloat(0.10f, 0.18f), randomFloat(0.25f, 0.5f), 1.0f, 2.0f);
        }

        if (rocket.velocity.y <= 0.0f) {
            burst(rocket.position, rocket.type, rocket.color);
            gRockets[i] = gRockets.back();
            gRockets.pop_back();
        }
    }
}

void emitSplit(const PendingSplit& split) {
    smokeSplit(split.position, split.color);
    const int childGen = static_cast<int>(split.splitGen) - 1;
    const int count = randomInt(20, 28);
    const glm::vec3 gold(1.0f, 0.70f, 0.30f);
    const glm::vec3 baseColor = glm::mix(split.color, gold, 0.35f);

    for (int i = 0; i < count; ++i) {
        const glm::vec3 dir = randomDirection();
        Particle* child = addSpark(
            split.position + dir * randomFloat(0.2f, 0.6f),
            split.velocity * 0.35f + dir * randomFloat(4.0f, 8.0f),
            baseColor * randomFloat(0.70f, 1.05f) + glm::vec3(randomFloat(0.0f, 0.10f)),
            randomFloat(0.15f, 0.22f), randomFloat(0.9f, 1.4f), 0.7f, 4.5f);
        if (child == nullptr) {
            break;
        }
        child->shellId = split.shellId;
        if (childGen > 0 && randomFloat(0.0f, 1.0f) < 0.10f) {
            child->splitGen = static_cast<uint8_t>(childGen);
            child->fuse = randomFloat(0.35f, 0.70f);
        }
    }
}

void updateParticles(float dt) {
    gPendingSplits.clear();

    for (size_t i = 0; i < gParticles.size();) {
        Particle& p = gParticles[i];
        p.velocity *= std::exp(-p.drag * dt);
        p.velocity.y -= p.gravity * dt;
        p.position += p.velocity * dt;
        p.life -= dt;

        if (p.life > 0.0f && p.fuse > 0.0f) {
            p.fuse -= dt;
            if (p.fuse <= 0.0f) {
                gPendingSplits.push_back({p.position, p.velocity, p.color, p.splitGen, p.shellId});
                p.life = 0.0f; // the parent star is consumed by its own burst
            }
        }

        if (p.life <= 0.0f) {
            gParticles[i] = gParticles.back();
            gParticles.pop_back();
        } else {
            ++i;
        }
    }

    // Spawning while iterating would invalidate references and process the new
    // particles in the same frame, so splits are collected and emitted here.
    for (const PendingSplit& split : gPendingSplits) {
        emitSplit(split);

        RecursiveShellState* shell = findRecursiveShell(split.shellId);
        if (shell == nullptr) {
            continue;
        }
        // One accent per shell and layer, not one per bursting star.
        if (split.splitGen == 2 && !shell->playedFirstSplit) {
            shell->playedFirstSplit = true;
            audioPlaySplit(1, shell->center);
        } else if (split.splitGen == 1 && !shell->playedSecondSplit) {
            shell->playedSecondSplit = true;
            audioPlaySplit(2, shell->center);
        }
    }
}

void updateLights(float dt) {
    for (size_t i = 0; i < gLights.size();) {
        PointLight& light = gLights[i];
        light.life -= dt;
        if (light.life <= 0.0f) {
            gLights[i] = gLights.back();
            gLights.pop_back();
        } else {
            const float ratio = light.life / light.maxLife;
            light.intensity = light.baseIntensity * ratio * ratio;
            ++i;
        }
    }
}

void updateAutoLaunch(float dt) {
    gLaunchTimer -= dt;
    if (gLaunchTimer > 0.0f) {
        return;
    }
    int count = randomInt(1, 3);
    count = std::min(count, 5 - static_cast<int>(gRockets.size()));
    for (int i = 0; i < count; ++i) {
        launchRocket();
    }
    gLaunchTimer = randomFloat(1.4f, 2.6f);
}

// ---------------------------------------------------------------------------
// OpenGL objects
// ---------------------------------------------------------------------------
GLuint gSkyProgram = 0;
GLuint gGroundProgram = 0;
GLuint gCityProgram = 0;
GLuint gParticleProgram = 0;
GLuint gBrightProgram = 0;
GLuint gBlurProgram = 0;
GLuint gCompositeProgram = 0;

GLuint gSkyTexture = 0;
GLuint gGroundVao = 0;
GLsizei gGroundVertexCount = 0;
GLuint gFullscreenVao = 0;
GLuint gParticleVao = 0;
GLuint gParticleQuadVbo = 0;
GLuint gParticleInstanceVbo = 0;

void createParticleGeometry() {
    const float quad[] = {-1.0f, -1.0f, 1.0f, -1.0f, 1.0f, 1.0f,
                          -1.0f, -1.0f, 1.0f, 1.0f,  -1.0f, 1.0f};
    glGenVertexArrays(1, &gParticleVao);
    glGenBuffers(1, &gParticleQuadVbo);
    glGenBuffers(1, &gParticleInstanceVbo);

    glBindVertexArray(gParticleVao);
    glBindBuffer(GL_ARRAY_BUFFER, gParticleQuadVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);

    glBindBuffer(GL_ARRAY_BUFFER, gParticleInstanceVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sizeof(Instance) * kMaxParticles),
                 nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, position)));
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, velocity)));
    glVertexAttribDivisor(2, 1);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, color)));
    glVertexAttribDivisor(3, 1);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, size)));
    glVertexAttribDivisor(4, 1);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, life)));
    glVertexAttribDivisor(5, 1);
    glEnableVertexAttribArray(6);
    glVertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, phase)));
    glVertexAttribDivisor(6, 1);
    glBindVertexArray(0);
}

GLuint gSmokeProgram = 0;
GLuint gSmokeVao = 0;
GLuint gSmokeVbo = 0;
GLuint gSmokeTexture = 0;

void createSmokeGeometry() {
    glGenVertexArrays(1, &gSmokeVao);
    glBindVertexArray(gSmokeVao);
    glBindBuffer(GL_ARRAY_BUFFER, gParticleQuadVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, nullptr);
    glGenBuffers(1, &gSmokeVbo);
    glBindBuffer(GL_ARRAY_BUFFER, gSmokeVbo);
    auto attribute = [](GLuint index, GLint count, size_t offset) {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, count, GL_FLOAT, GL_FALSE, sizeof(SmokeInstance),
                              reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(index, 1);
    };
    attribute(1, 4, offsetof(SmokeInstance, centerRadius));
    attribute(2, 4, offsetof(SmokeInstance, tintOpacity));
    attribute(3, 3, offsetof(SmokeInstance, angleOffset));
    glBindVertexArray(0);

    constexpr int size = 256;
    std::vector<unsigned char> pixels(size * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const glm::vec2 uv = (glm::vec2(x, y) + 0.5f) / float(size);
            float noise = 0.0f;
            float weight = 0.52f;
            float norm = 0.0f;
            for (int octave = 0; octave < 5; ++octave) {
                const int period = 4 << octave;
                const glm::vec2 q = uv * float(period);
                const glm::ivec2 b = glm::ivec2(glm::floor(q));
                const glm::vec2 t = glm::smoothstep(glm::vec2(0.0f), glm::vec2(1.0f), glm::fract(q));
                const int x0 = ((b.x % period) + period) % period;
                const int x1 = (x0 + 1) % period;
                const int y0 = ((b.y % period) + period) % period;
                const int y1 = (y0 + 1) % period;
                const float r0 = glm::mix(hash01(x0, y0, octave), hash01(x1, y0, octave), t.x);
                const float r1 = glm::mix(hash01(x0, y1, octave), hash01(x1, y1, octave), t.x);
                noise += weight * glm::mix(r0, r1, t.y);
                norm += weight;
                weight *= 0.5f;
            }
            const float value = glm::clamp(noise / norm, 0.0f, 1.0f);
            pixels[static_cast<size_t>(y) * size + x] =
                static_cast<unsigned char>(255.0f * glm::smoothstep(0.18f, 0.84f, value));
        }
    }
    glGenTextures(1, &gSmokeTexture);
    glBindTexture(GL_TEXTURE_2D, gSmokeTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, size, size, 0, GL_RED, GL_UNSIGNED_BYTE, pixels.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

void setupGL() {
    gSmokeProgram = createProgram(kSmokeVert, kSmokeFrag);
    gSkyProgram = createProgram(kFullscreenVert, kSkyFrag);
    gGroundProgram = createProgram(kGroundVert, kGroundFrag);
    gCityProgram = createProgram(kCityVert, kCityFrag);
    gParticleProgram = createProgram(kParticleVert, kParticleFrag);
    gBrightProgram = createProgram(kFullscreenVert, kBrightFrag);
    gBlurProgram = createProgram(kFullscreenVert, kBlurFrag);
    gCompositeProgram = createProgram(kFullscreenVert, kCompositeFrag);

    gSkyTexture = createSkyTexture();
    gGroundVao = createGroundMesh(gGroundVertexCount);
    glGenVertexArrays(1, &gFullscreenVao);
    createParticleGeometry();
    createSmokeGeometry();
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
void drawFullscreen() {
    glBindVertexArray(gFullscreenVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void setLights(GLuint program) {
    const int lightCount = static_cast<int>(gLights.size());
    glUniform1i(glGetUniformLocation(program, "uLightCount"), lightCount);
    if (lightCount > 0) {
        glm::vec3 positions[kMaxLights];
        glm::vec3 colors[kMaxLights];
        for (int i = 0; i < lightCount; ++i) {
            positions[i] = gLights[static_cast<size_t>(i)].position;
            colors[i] = gLights[static_cast<size_t>(i)].color *
                        gLights[static_cast<size_t>(i)].intensity;
        }
        glUniform3fv(glGetUniformLocation(program, "uLightPos"), lightCount,
                     &positions[0].x);
        glUniform3fv(glGetUniformLocation(program, "uLightColor"), lightCount,
                     &colors[0].x);
    }
}

void drawSparks(const glm::mat4& view, const glm::mat4& projection) {
    if (gInstances.empty()) return;
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glUseProgram(gParticleProgram);
    setMat4(gParticleProgram, "uView", view);
    setMat4(gParticleProgram, "uProj", projection);
    glUniform1f(glGetUniformLocation(gParticleProgram, "uTime"), gTime);
    glBindVertexArray(gParticleVao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(gInstances.size()));
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
}

void render(GLFWwindow* window) {
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) {
        return;
    }
    createTargets(width, height);

    const glm::vec3 camera = cameraPosition();
    const glm::mat4 view = glm::lookAt(camera, cameraTarget(), glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection =
        glm::perspective(glm::radians(kFov), static_cast<float>(width) / height, 0.5f, 3000.0f);
    const glm::mat4 viewProjection = projection * view;
    const glm::mat4 invViewProjection = glm::inverse(viewProjection);

    // Upload once for both the glass reflections and the main view.
    gInstances.clear();
    for (const Particle& p : gParticles) {
        Instance instance;
        instance.position = p.position;
        instance.velocity = p.velocity;
        instance.color = p.color;
        instance.size = p.size;
        instance.life = p.maxLife > 0.0f ? glm::clamp(p.life / p.maxLife, 0.0f, 1.0f) : 0.0f;
        instance.phase = p.phase;
        gInstances.push_back(instance);
    }
    glBindBuffer(GL_ARRAY_BUFFER, gParticleInstanceVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(gInstances.size() * sizeof(Instance)),
                 gInstances.data(), GL_STREAM_DRAW);

    // Bloom has not started yet. Borrow one half-size texture for the glass.
    const glm::vec3 front = glm::normalize(glm::vec3(camera.x, 0, camera.z));
    const glm::mat4 sparkView = glm::lookAt(glm::vec3(0), -front, glm::vec3(0, 1, 0));
    const glm::mat4 sparkProj = glm::ortho(-80.0f, 80.0f, -8.0f, 82.0f, -130.0f, 130.0f);
    glBindFramebuffer(GL_FRAMEBUFFER, gTargets.bloomFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gTargets.bloom[1], 0);
    glViewport(0, 0, gTargets.bloomWidth, gTargets.bloomHeight);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    drawSparks(sparkView, sparkProj);

    glBindFramebuffer(GL_FRAMEBUFFER, gTargets.fbo);
    glViewport(0, 0, width, height);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    // Sky box.
    glDepthMask(GL_FALSE);
    glUseProgram(gSkyProgram);
    setMat4(gSkyProgram, "uInvViewProj", invViewProjection);
    setVec3(gSkyProgram, "uCam", camera);
    bindTexture(GL_TEXTURE_CUBE_MAP, gSkyTexture, 0);
    glUniform1i(glGetUniformLocation(gSkyProgram, "uSky"), 0);
    drawFullscreen();

    // Ground sphere, lit by the active firework flashes.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glUseProgram(gGroundProgram);
    setMat4(gGroundProgram, "uViewProj", viewProjection);
    setVec3(gGroundProgram, "uCam", camera);
    glUniform1f(glGetUniformLocation(gGroundProgram, "uRadius"), kGroundRadius);
    setLights(gGroundProgram);
    glBindVertexArray(gGroundVao);
    glDrawArrays(GL_TRIANGLES, 0, gGroundVertexCount);

    // Three rings of buildings, each with a smaller rooftop structure.
    constexpr int kBlocksPerRing = 88;
    glUseProgram(gCityProgram);
    setMat4(gCityProgram, "uViewProj", viewProjection);
    setVec3(gCityProgram, "uCam", camera);
    glUniform1i(glGetUniformLocation(gCityProgram, "uSky"), 0);
    glUniform1f(glGetUniformLocation(gCityProgram, "uBlocksPerRing"), kBlocksPerRing);
    setLights(gCityProgram);
    setMat4(gCityProgram, "uSparkVP", sparkProj * sparkView);
    bindTexture(GL_TEXTURE_2D, gTargets.bloom[1], 1);
    glUniform1i(glGetUniformLocation(gCityProgram, "uSparks"), 1);
    glBindVertexArray(gFullscreenVao);
    glDrawArraysInstanced(GL_TRIANGLES, 0, 2 * 5 * 6, 3 * kBlocksPerRing);

    // Preserve the water mask in scene alpha as smoke and sparks blend in.
    if (gShowSmoke) {
        const auto& smoke = smokeInstances(camera);
        if (!smoke.empty()) {
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            glUseProgram(gSmokeProgram);
            setMat4(gSmokeProgram, "uView", view);
            setMat4(gSmokeProgram, "uProj", projection);
            setVec3(gSmokeProgram, "uCam", camera);
            setLights(gSmokeProgram);
            bindTexture(GL_TEXTURE_2D, gSmokeTexture, 0);
            glUniform1i(glGetUniformLocation(gSmokeProgram, "uNoise"), 0);
            glBindBuffer(GL_ARRAY_BUFFER, gSmokeVbo);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(smoke.size() * sizeof(SmokeInstance)),
                         smoke.data(), GL_STREAM_DRAW);
            glBindVertexArray(gSmokeVao);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(smoke.size()));
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }
    }

    drawSparks(view, projection);

    // Bright pass into the half-resolution bloom buffer.
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, gTargets.bloomFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gTargets.bloom[0],
                           0);
    glViewport(0, 0, gTargets.bloomWidth, gTargets.bloomHeight);
    glUseProgram(gBrightProgram);
    bindTexture(GL_TEXTURE_2D, gTargets.color, 0);
    glUniform1i(glGetUniformLocation(gBrightProgram, "uScene"), 0);
    drawFullscreen();

    // Separable Gaussian blur.
    glUseProgram(gBlurProgram);
    glUniform1i(glGetUniformLocation(gBlurProgram, "uTex"), 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gTargets.bloom[1],
                           0);
    bindTexture(GL_TEXTURE_2D, gTargets.bloom[0], 0);
    glUniform2f(glGetUniformLocation(gBlurProgram, "uDir"),
                1.0f / static_cast<float>(gTargets.bloomWidth), 0.0f);
    drawFullscreen();

    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gTargets.bloom[0],
                           0);
    bindTexture(GL_TEXTURE_2D, gTargets.bloom[1], 0);
    glUniform2f(glGetUniformLocation(gBlurProgram, "uDir"), 0.0f,
                1.0f / static_cast<float>(gTargets.bloomHeight));
    drawFullscreen();

    // Composite to the window.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glUseProgram(gCompositeProgram);
    bindTexture(GL_TEXTURE_2D, gTargets.color, 0);
    bindTexture(GL_TEXTURE_2D, gTargets.bloom[0], 1);
    const glm::mat4 mirror = glm::scale(glm::mat4(1), glm::vec3(1, -1, 1));
    setMat4(gCompositeProgram, "uMirror", viewProjection * mirror * invViewProjection);
    glUniform1f(glGetUniformLocation(gCompositeProgram, "uTime"), gTime);
    bindTexture(GL_TEXTURE_2D, gSmokeTexture, 2);
    glUniform1i(glGetUniformLocation(gCompositeProgram, "uNoise"), 2);
    glUniform1i(glGetUniformLocation(gCompositeProgram, "uScene"), 0);
    glUniform1i(glGetUniformLocation(gCompositeProgram, "uBloom"), 1);
    drawFullscreen();

    glBindVertexArray(0);
    glUseProgram(0);
}

} // namespace

// ---------------------------------------------------------------------------
// Entry point
// ---------------------------------------------------------------------------
int main() {
    if (!glfwInit()) {
        std::fprintf(stderr, "failed to initialize GLFW\n");
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    int windowWidth = 1280;
    int windowHeight = 720;
    GLFWmonitor* monitor = glfwGetPrimaryMonitor();
    if (monitor) {
        float scaleX = 1.0f;
        float scaleY = 1.0f;
        glfwGetMonitorContentScale(monitor, &scaleX, &scaleY);
        windowWidth = static_cast<int>(std::lround(1280.0f * scaleX));
        windowHeight = static_cast<int>(std::lround(720.0f * scaleY));
    }

    GLFWwindow* window =
        glfwCreateWindow(windowWidth, windowHeight, "Fireworks", nullptr, nullptr);
    if (!window) {
        std::fprintf(stderr, "failed to create the OpenGL window\n");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    glfwSetMouseButtonCallback(window, mouseButtonCallback);
    glfwSetCursorPosCallback(window, cursorCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetKeyCallback(window, [](GLFWwindow*, int key, int, int action, int) {
        if (action != GLFW_PRESS) return;
        if (key == GLFW_KEY_S) gShowSmoke = !gShowSmoke;
        if (key == GLFW_KEY_R) {
            gYaw = 0.0f;
            gPitch = kDefaultPitch;
            gDistance = kDefaultDistance;
        }
    });

    if (!loadGL()) {
        glfwDestroyWindow(window);
        glfwTerminate();
        return 1;
    }

    setupGL();
    smokeReset();
    audioInit();

    // A small opening salvo so the first seconds are not empty.
    launchRocket();
    launchRocket();
    launchRocket();

    double previous = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::min(now - previous, 0.05));
        previous = now;
        gTime += dt;

        // Pan is computed from where the camera is looking this frame.
        audioSetListener(cameraPosition(), cameraRight());

        updateParticles(dt);
        updateRockets(dt);
        smokeUpdate(dt);
        updateLights(dt);
        updateRecursiveShells(dt);
        updateAutoLaunch(dt);
        audioUpdate();
        render(window);

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    audioShutdown();
    destroyTargets();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
