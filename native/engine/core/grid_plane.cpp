#include "grid_plane.h"

namespace engine {
namespace {

const char* kFloorVertex = R"(#version 300 es
layout(location = 0) in vec2 aPos;
uniform mat4 uVP;
uniform vec3 uCenter;
uniform float uFloorY;
out vec3 vWorld;
out vec2 vRel;
void main() {
    vec3 w = vec3(uCenter.x + aPos.x, uFloorY, uCenter.z + aPos.y);
    vWorld = w;
    vRel = aPos;
    gl_Position = uVP * vec4(w, 1.0);
}
)";

const char* kFloorFragment = R"(#version 300 es
precision highp float;
in vec3 vWorld;
in vec2 vRel;
uniform vec3 uEye;
uniform vec2 uShadowR;
uniform int uTier;
out vec4 fragColor;

void main() {
    float r2 = dot(vRel, vRel);
    float fade = exp(-r2 * 0.032);
    if (fade < 0.004) discard;

    // Studio charcoal bench top with overhead pool of light.
    float pool = 0.45 + 0.55 * exp(-r2 * 0.09);
    vec3 base = vec3(0.088, 0.096, 0.108) * pool;

    // Subtle machined workbench grid (1.0 app unit = 100 mm, 0.25 = 25 mm).
    if (uTier < 2) {
        vec2 gMajor = abs(fract(vWorld.xz - 0.5) - 0.5) / max(fwidth(vWorld.xz), vec2(1e-4));
        float majorLine = 1.0 - min(min(gMajor.x, gMajor.y), 1.0);
        vec2 gMinor = abs(fract(vWorld.xz * 4.0 - 0.5) - 0.5) / max(fwidth(vWorld.xz * 4.0), vec2(1e-4));
        float minorLine = 1.0 - min(min(gMinor.x, gMinor.y), 1.0);
        float gridFade = exp(-r2 * 0.075);
        base += vec3(0.036, 0.042, 0.050) * majorLine * gridFade;
        base += vec3(0.014, 0.017, 0.021) * minorLine * gridFade * 0.7;
    }

    // Soft grounded contact AO shadow directly under the engine stand.
    vec2 q = vRel / max(uShadowR, vec2(0.25));
    float d2 = dot(q, q);
    float contact = 1.0 - 0.68 * exp(-d2 * 1.45) - 0.22 * exp(-d2 * 0.35);
    base *= clamp(contact, 0.14, 1.0);

    // Subtle grazing horizon specular sheen.
    vec3 v = normalize(uEye - vWorld);
    float grazing = pow(1.0 - max(v.y, 0.0), 3.0);
    base += vec3(0.025, 0.030, 0.038) * grazing * fade;

    vec3 bg = vec3(0.055, 0.062, 0.072);
    vec3 col = mix(bg, base, fade);
    fragColor = vec4(col, 1.0);
}
)";

}  // namespace

GridPlane::~GridPlane() {
    Destroy();
}

void GridPlane::Initialize() {
    Destroy();
    if (!shader_.Compile(kFloorVertex, kFloorFragment)) return;
    vp_ = glGetUniformLocation(shader_.Id(), "uVP");
    center_ = glGetUniformLocation(shader_.Id(), "uCenter");
    floorY_ = glGetUniformLocation(shader_.Id(), "uFloorY");
    eye_ = glGetUniformLocation(shader_.Id(), "uEye");
    shadowR_ = glGetUniformLocation(shader_.Id(), "uShadowR");
    tier_ = glGetUniformLocation(shader_.Id(), "uTier");

    constexpr float kExtent = 16.0f;
    constexpr float kVertices[] = {
        -kExtent, -kExtent,
         kExtent, -kExtent,
        -kExtent,  kExtent,
         kExtent,  kExtent,
    };

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);

    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(kVertices), kVertices, GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), reinterpret_cast<void*>(0));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GridPlane::Draw(const Mat4& vp, const Vec3& center, float floorY,
                     const Vec3& eye, float shadowRx, float shadowRz, int quality) const {
    if (!shader_.Id() || !vao_) return;
    glUseProgram(shader_.Id());
    glUniformMatrix4fv(vp_, 1, GL_FALSE, vp.Ptr());
    glUniform3f(center_, center.x, center.y, center.z);
    glUniform1f(floorY_, floorY);
    glUniform3f(eye_, eye.x, eye.y, eye.z);
    glUniform2f(shadowR_, shadowRx, shadowRz);
    glUniform1i(tier_, quality);
    glBindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
}

void GridPlane::Destroy() {
    if (vbo_ != 0) {
        glDeleteBuffers(1, &vbo_);
        vbo_ = 0;
    }
    if (vao_ != 0) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
    shader_.Destroy();
}

}  // namespace engine
