#define CGLTF_IMPLEMENTATION
#include "engine/core/cgltf.h"
#include "engine/core/gltf_model.h"
#include "engine/core/log.h"

#include <algorithm>

namespace engine {

namespace {
constexpr const char* kTag = "GltfModel";

const char* kDefaultVertexShader = R"(#version 300 es
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec3 vNormal;
out vec3 vWorldPos;
void main() {
    vec4 worldPos = uModel * vec4(aPosition, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = mat3(uModel) * aNormal;
    gl_Position = uViewProj * worldPos;
}
)";

const char* kDefaultFragmentShader = R"(#version 300 es
precision mediump float;
in vec3 vNormal;
in vec3 vWorldPos;
uniform vec3 uCameraPos;
uniform vec3 uBaseColor;
out vec4 fragColor;
void main() {
    vec3 N = normalize(vNormal);
    vec3 L = normalize(vec3(0.6, 0.9, 0.6));   // key light
    vec3 L2 = normalize(vec3(-0.7, 0.35, -0.5)); // fill light
    vec3 V = normalize(uCameraPos - vWorldPos);
    vec3 H = normalize(L + V);

    // Two-sided lighting: the meshes are not guaranteed to be wound front-facing,
    // and back faces were previously rendered with N flipped (near-black).
    float diff = max(abs(dot(N, L)), 0.0);
    float fill = max(abs(dot(N, L2)), 0.0);
    float spec = pow(max(abs(dot(N, H)), 0.0), 32.0);

    // Albedo comes from the glTF material (baseColorFactor), so each part shows
    // its CAD appearance instead of one flat grey.
    vec3 ambient = vec3(0.14, 0.15, 0.17);
    vec3 diffuse = uBaseColor * diff;
    vec3 fillTerm = uBaseColor * 0.22 * fill;
    vec3 specular = vec3(0.20, 0.20, 0.20) * spec;

    fragColor = vec4(clamp(ambient + diffuse + fillTerm + specular, 0.0, 1.0), 1.0);
}
)";

} // namespace

ShaderProgram GltfModel::shader_;
int GltfModel::shaderRefCount_ = 0;

GltfModel::GltfModel() {
    // NOTE: the GL context is not necessarily current when models are
    // constructed (EngineCore is built before the EGL surface exists), so the
    // shader is compiled lazily on first Draw() instead of here.
    shaderRefCount_++;
}

GltfModel::~GltfModel() {
    Destroy();
    ReleaseShader();
}

void GltfModel::InitializeShader() {
    if (shaderRefCount_ == 0) {
        if (!shader_.Compile(kDefaultVertexShader, kDefaultFragmentShader)) {
            ENGINE_LOGE(kTag, "Failed to compile GLTF shader");
        }
    }
    shaderRefCount_++;
}

void GltfModel::ReleaseShader() {
    shaderRefCount_--;
    if (shaderRefCount_ == 0) {
        shader_.Destroy();
    }
}

bool GltfModel::Load(const void* data, size_t size) {
    cgltf_options options = {};
    cgltf_data* gltf_data = nullptr;
    cgltf_result result = cgltf_parse(&options, data, size, &gltf_data);

    if (result != cgltf_result_success) {
        ENGINE_LOGE(kTag, "Failed to parse GLTF data: %d", (int)result);
        return false;
    }

    result = cgltf_load_buffers(&options, gltf_data, nullptr);
    if (result != cgltf_result_success) {
        ENGINE_LOGE(kTag, "Failed to load GLTF buffers: %d", (int)result);
        cgltf_free(gltf_data);
        return false;
    }

    for (cgltf_size i = 0; i < gltf_data->meshes_count; ++i) {
        const cgltf_mesh& mesh = gltf_data->meshes[i];
        for (cgltf_size j = 0; j < mesh.primitives_count; ++j) {
            const cgltf_primitive& prim = mesh.primitives[j];

            GltfMesh glMesh;
            glGenVertexArrays(1, &glMesh.vao);
            glBindVertexArray(glMesh.vao);

            // Position
            cgltf_accessor* posAttr = nullptr;
            for (cgltf_size k = 0; k < prim.attributes_count; ++k) {
                if (prim.attributes[k].type == cgltf_attribute_type_position) {
                    posAttr = prim.attributes[k].data;
                    break;
                }
            }

            if (posAttr) {
                GLuint vbo;
                glGenBuffers(1, &vbo);
                glBindBuffer(GL_ARRAY_BUFFER, vbo);
                
                size_t posSize = posAttr->count * sizeof(float) * 3;
                std::vector<float> posData(posAttr->count * 3);
                for (cgltf_size k = 0; k < posAttr->count; ++k) {
                    cgltf_accessor_read_float(posAttr, k, &posData[k * 3], 3);
                }
                glBufferData(GL_ARRAY_BUFFER, posSize, posData.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
                glMesh.vbos.push_back(vbo);

                // Accumulate the model bounds so the camera can frame whatever
                // parts happen to be loaded (the assembly is much taller than
                // the crankshaft alone).
                for (size_t k = 0; k + 2 < posData.size(); k += 3) {
                    const float x = posData[k], y = posData[k + 1], z = posData[k + 2];
                    if (!hasBounds_) {
                        boundsMin_ = Vec3{x, y, z};
                        boundsMax_ = Vec3{x, y, z};
                        hasBounds_ = true;
                    } else {
                        boundsMin_.x = std::min(boundsMin_.x, x);
                        boundsMin_.y = std::min(boundsMin_.y, y);
                        boundsMin_.z = std::min(boundsMin_.z, z);
                        boundsMax_.x = std::max(boundsMax_.x, x);
                        boundsMax_.y = std::max(boundsMax_.y, y);
                        boundsMax_.z = std::max(boundsMax_.z, z);
                    }
                }
            }

            // Normals
            cgltf_accessor* normAttr = nullptr;
            for (cgltf_size k = 0; k < prim.attributes_count; ++k) {
                if (prim.attributes[k].type == cgltf_attribute_type_normal) {
                    normAttr = prim.attributes[k].data;
                    break;
                }
            }

            if (normAttr) {
                GLuint vbo;
                glGenBuffers(1, &vbo);
                glBindBuffer(GL_ARRAY_BUFFER, vbo);
                size_t normSize = normAttr->count * sizeof(float) * 3;
                std::vector<float> normData(normAttr->count * 3);
                for (cgltf_size k = 0; k < normAttr->count; ++k) {
                    cgltf_accessor_read_float(normAttr, k, &normData[k * 3], 3);
                }
                glBufferData(GL_ARRAY_BUFFER, normSize, normData.data(), GL_STATIC_DRAW);
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
                glMesh.vbos.push_back(vbo);
            }

            // Indices
            if (prim.indices) {
                glGenBuffers(1, &glMesh.ebo);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, glMesh.ebo);
                glMesh.count = (GLsizei)prim.indices->count;
                
                size_t indexSize = prim.indices->count * sizeof(uint32_t);
                std::vector<uint32_t> indexData(prim.indices->count);
                for (cgltf_size k = 0; k < prim.indices->count; ++k) {
                    indexData[k] = (uint32_t)cgltf_accessor_read_index(prim.indices, k);
                }
                glBufferData(GL_ELEMENT_ARRAY_BUFFER, indexSize, indexData.data(), GL_STATIC_DRAW);
            } else {
                glMesh.count = (GLsizei)posAttr->count;
            }

            // Material base colour: the GLBs carry a glTF material
            // (pbrMetallicRoughness.baseColorFactor); use its RGB as albedo.
            if (prim.material) {
                const cgltf_float* c = prim.material->pbr_metallic_roughness.base_color_factor;
                glMesh.baseColor[0] = c[0];
                glMesh.baseColor[1] = c[1];
                glMesh.baseColor[2] = c[2];
            }

            meshes_.push_back(glMesh);
            glBindVertexArray(0);
        }
    }

    cgltf_free(gltf_data);
    isLoaded_ = true;
    return true;
}

void GltfModel::Destroy() {
    for (auto& mesh : meshes_) {
        glDeleteVertexArrays(1, &mesh.vao);
        for (auto vbo : mesh.vbos) {
            glDeleteBuffers(1, &vbo);
        }
        if (mesh.ebo) {
            glDeleteBuffers(1, &mesh.ebo);
        }
    }
    meshes_.clear();
    isLoaded_ = false;
}

void GltfModel::Draw(const Mat4& viewProj, const Mat4& model, const Vec3& cameraPos) {
    if (!isLoaded_) return;

    // Lazy shader compile: the GL context is only guaranteed current here.
    if (shader_.Id() == 0) {
        if (!shader_.Compile(kDefaultVertexShader, kDefaultFragmentShader)) {
            ENGINE_LOGE(kTag, "Failed to compile GLTF shader");
            return;
        }
    }

    glUseProgram(shader_.Id());
    
    GLint uViewProj = glGetUniformLocation(shader_.Id(), "uViewProj");
    GLint uModel = glGetUniformLocation(shader_.Id(), "uModel");
    GLint uCameraPos = glGetUniformLocation(shader_.Id(), "uCameraPos");
    GLint uBaseColor = glGetUniformLocation(shader_.Id(), "uBaseColor");

    glUniformMatrix4fv(uViewProj, 1, GL_FALSE, viewProj.Ptr());
    glUniformMatrix4fv(uModel, 1, GL_FALSE, model.Ptr());
    glUniform3f(uCameraPos, cameraPos.x, cameraPos.y, cameraPos.z);

    for (const auto& mesh : meshes_) {
        glUniform3f(uBaseColor, mesh.baseColor[0], mesh.baseColor[1], mesh.baseColor[2]);
        glBindVertexArray(mesh.vao);
        if (mesh.ebo) {
            glDrawElements(GL_TRIANGLES, mesh.count, GL_UNSIGNED_INT, nullptr);
        } else {
            glDrawArrays(GL_TRIANGLES, 0, mesh.count);
        }
    }
    glBindVertexArray(0);
}

} // namespace engine
