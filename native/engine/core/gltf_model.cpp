#define CGLTF_IMPLEMENTATION
#include "engine/core/cgltf.h"
#include "engine/core/gltf_model.h"
#include "engine/core/log.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>
#include <type_traits>

namespace engine {
namespace {
constexpr const char* kVertex = R"(#version 300 es
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in float aAO;
uniform mat4 uViewProj, uModel;
uniform vec3 uOffset;
out vec3 vNormal, vLocal;
out float vAO;
void main() {
    vec4 local = uModel * vec4(aPosition * 10.0, 1.0);
    // Orthogonal axes with optional nonuniform scale (spring, gases).
    mat3 m = mat3(uModel);
    vec3 squares = vec3(dot(m[0],m[0]),dot(m[1],m[1]),dot(m[2],m[2]));
    vNormal = normalize(m * (aNormal/squares));
    vLocal = local.xyz;
    vAO = aAO;
    gl_Position = uViewProj * vec4(vLocal + uOffset, 1.0);
}
)";

constexpr const char* kFragment = R"(#version 300 es
precision highp float;
in vec3 vNormal, vLocal;
in float vAO;
uniform vec3 uEye, uColor;
uniform vec2 uMaterial;
uniform vec2 uGas;     // 0 solid, 1 charge, 2 spark, 3/4 heat, 5/6 ports; signed strength
uniform vec4 uCycle;   // crank angle, gas K, heat release, electrical discharge
uniform vec2 uBoreRoof; // two-stroke bore radius and chamber roof (app units)
uniform float uSparkY;  // two-stroke electrode gap height (app units)
uniform float uBoreZ;   // this module's axial origin along the crankshaft
uniform int uTier, uEngine;
out vec4 fragColor;

vec4 gas(float facing) {
    vec3 p = vLocal - vec3(0.0, 0.0, uBoreZ);
    float strength = abs(uGas.y);
    float swirl = .5;
    if (uTier == 0 && (uGas.x < 4.5 || uGas.x == 7.)) {
        vec3 q = p*34.0;
        swirl += .27*sin(q.y+sin(q.x+uCycle.x*9.0)) + .21*sin(q.z*2.0+q.x-q.y+uCycle.x*5.0);
    }
    if (uGas.x < 1.5) {
        float hot = smoothstep(570.,1600.,uCycle.y);
        vec3 charge = mix(vec3(.11,.56,.87),vec3(.96,.42,.14),hot);
        return vec4(charge, strength*(.46+.32*swirl)*(1.-.55*uCycle.z));
    }
    if (uGas.x < 2.5) return vec4(.79,.94,1.,sqrt(strength));
    if (uGas.x < 4.5) {
        // Feather the proxy silhouette; a distinct pale kernel lights the
        // amber front. Neither the flame nor the spill exists on a misfire.
        float glow = sqrt(strength);
        float core = smoothstep(.23,1.,.72*facing+.52*swirl);
        float edge = smoothstep(.02,.58,facing+.32*(swirl-.5));
        vec3 c = mix(vec3(1.,.21,.035),vec3(1.,.78,.32),core);
        c = mix(c,vec3(1.,.98,.87),uGas.x < 3.5 ? .94 : core*core*glow);
        return vec4(c,edge*glow*(.54+.46*core));
    }
    if (uGas.x > 7.5) {
        float along = -p.y*1.2 + abs(p.z)*1.6;
        float streak = .5+.5*cos(along*49.+sign(uGas.y)*uCycle.x*14.);
        return vec4(.20,.86,.66,sqrt(strength)*(.14+.58*streak));
    }
    if (uGas.x > 6.5) {
        // Crankcase mixture: translucent volume, distinct from fresh intake and exhaust.
        return vec4(.10,.58,.95,sqrt(strength)*(.38+.28*swirl));
    }
    bool inlet = uGas.x < 5.5;
    float along;
    if (uEngine == 1) {
        // Positive reed flow and negative blowdown both travel toward +X.
        along = inlet ? -p.x : p.x;
    } else {
        along = max(abs(p.z)-.15,0.) + max(2.22-p.y,0.) * -1.;
    }
    float streak = .5+.5*cos(along*49.+sign(uGas.y)*uCycle.x*14.);
    vec3 c = inlet ? vec3(.16,.84,1.) : vec3(1.,.46,.19);
    return vec4(c,sqrt(strength)*(.15+.56*streak));
}

void main() {
    vec3 v = normalize(uEye-vLocal);
    vec3 n = normalize(vNormal);
    if (dot(v,n)<0.) n=-n;
    float facing = max(dot(v,n),0.);
    if (uGas.x > .5) {
        fragColor = gas(facing);
        return;
    }
    vec3 light = normalize(vec3(-.47,.82,.57));
    float key = max(dot(n,light),0.);
    float sky = .5+.5*n.y;
    float metal = uMaterial.x, rough = uMaterial.y;
    float ao = vAO;
    vec3 p = vLocal - vec3(0.0, 0.0, uBoreZ);
    // Soften the cavern beneath the cylinder without baking piston shadows in place.
    float wall;
    if (uEngine == 1) {
        wall = 1.-smoothstep(uBoreRoof.x-.002,uBoreRoof.x+.03,length(p.xz));
        wall *= smoothstep(1.00,1.08,p.y)*(1.-smoothstep(uBoreRoof.y-.035,uBoreRoof.y,p.y));
    } else {
        wall = 1.-smoothstep(.285,.32,length(vLocal.xz));
        wall *= smoothstep(.84,.96,vLocal.y)*(1.-smoothstep(2.04,2.11,vLocal.y));
    }
    ao *= 1.-.21*wall;
    vec3 color = uColor*(vec3(.038,.054,.080)+.13*sky+.78*key)*ao;
    if (uTier<2) {
        color *= 1.-.48*metal;
        vec3 r = reflect(-v,n);
        float rim = max(dot(n,normalize(vec3(.77,.45,-.6))),0.);
        float spec = pow(max(dot(n,normalize(v+light)),0.),mix(115.,11.,rough));
        float grazing = 1.-min(1.,facing);
        float fresnel = grazing*grazing;
        fresnel *= fresnel;
        vec3 tint = mix(vec3(1.),uColor,metal);
        color += ao*(tint*((1.-.62*rough)*spec+.33*rim*rim)+vec3(.14,.19,.28)*fresnel);
        if (uTier==0) {
            // Two long studio reflections, softened by material roughness.
            float band = abs(abs(r.x+.17*r.z)-.65);
            float strip = (1.-smoothstep(.04,.1+rough*.7,band))*(1.-rough);
            color += ao*tint*metal*(.68*strip+.34*smoothstep(.56,.97,r.y));
        }
    }
    if (uCycle.z>0.) {
        vec3 heatCenter = uEngine == 1 ? vec3(0.,uBoreRoof.y-.03,0.) : vec3(0.,2.,0.);
        vec3 d=p-heatCenter;
        color += vec3(1.,.27,.04)*uCycle.z/(1.+dot(d,d)*68.);
    }
    // The electrode gap is only 0.8 mm. Let it illuminate the plug recess
    // independently of heat release, including a flooded misfire.
    if (uCycle.w>0.) {
        vec3 sparkPoint = uEngine == 1 ? vec3(0.,uSparkY,0.) : vec3(-.178,2.15587,0.);
        vec3 d=p-sparkPoint;
        float glow = 1./(1.+dot(d,d)*310.);
        color += vec3(.52,1.55,4.)*uCycle.w*glow*glow;
    }
    fragColor = vec4(sqrt(max(color/(.91+color*.36),vec3(0.))),1.);
}
)";

struct Vertex { float position[3], normal[3], ao; };

bool ReadBatch(const cgltf_primitive& prim, std::vector<Vertex>& vertices, std::vector<uint32_t>& indices) {
    const cgltf_accessor *p=nullptr, *n=nullptr, *ao=nullptr;
    for (size_t i=0; i<prim.attributes_count; ++i) {
        const auto& attr = prim.attributes[i];
        if (attr.type==cgltf_attribute_type_position) p=attr.data;
        if (attr.type==cgltf_attribute_type_normal) n=attr.data;
        if (attr.name && std::strcmp(attr.name,"_AO")==0) ao=attr.data;
    }
    if (!prim.material || !prim.indices || !p || !n || !ao || p->count==0 ||
        n->count!=p->count || ao->count!=p->count || prim.type!=cgltf_primitive_type_triangles) return false;
    vertices.resize(p->count);
    for (size_t i=0; i<p->count; ++i) {
        auto& v=vertices[i];
        if (!cgltf_accessor_read_float(p,i,v.position,3) || !cgltf_accessor_read_float(n,i,v.normal,3) ||
            !cgltf_accessor_read_float(ao,i,&v.ao,1)) return false;
    }
    indices.resize(prim.indices->count);
    return !indices.empty() && cgltf_accessor_unpack_indices(prim.indices,indices.data(),sizeof(uint32_t),indices.size())==indices.size();
}

struct PaletteEntry { const char* name; const char* hex; float metal, rough; };
// Mirrors scripts/study/assembly.py palette appearance (linear base colour).
bool LookupPalette(const char* name, float albedo[3], float& metal, float& rough) {
    static constexpr PaletteEntry kTable[] = {
        {"crank","738097",.81f,.32f}, {"steel","cbd6dc",.79f,.24f}, {"dark","394556",.72f,.29f},
        {"bronze","db9653",.74f,.32f}, {"piston","e1e6eb",.7f,.29f}, {"fins","a5b4c0",.74f,.34f},
        {"section","e35a32",.30f,.34f}, {"casting","738499",.65f,.46f},
        {"intake","2ebcda",.48f,.29f}, {"exhaust","eb6445",.53f,.32f},
        {"ceramic","fbfaf4",.0f,.20f}, {"brass","ecbb69",.73f,.27f},
    };
    if (!name) return false;
    for (const auto& e : kTable) {
        if (std::strcmp(name, e.name) != 0) continue;
        unsigned value = 0;
        for (int i = 0; i < 6; ++i) {
            const char c = e.hex[i];
            const unsigned digit = c >= '0' && c <= '9' ? unsigned(c - '0')
                                 : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10) : 0u;
            value = (value << 4) | digit;
        }
        for (int i = 0; i < 3; ++i) {
            const double channel = ((value >> (16 - 8 * i)) & 0xff) / 255.0;
            albedo[i] = static_cast<float>(std::pow(channel, 2.2));
        }
        metal = e.metal;
        rough = e.rough;
        return true;
    }
    return false;
}
} // namespace

bool GltfModel::Load(const void* data, size_t size, int engineId) {
    if (engineId < 0 || engineId > 1) return false;
    const Binding* binding = engineId == 1 ? kBinding2T : kBinding;
    const int jointCount = engineId == 1 ? int(Joint2TCount) : int(JointCount);
    cgltf_options options{};
    cgltf_data* raw=nullptr;
    if (!data || cgltf_parse(&options,data,size,&raw)!=cgltf_result_success) return false;
    std::unique_ptr<cgltf_data,decltype(&cgltf_free)> doc(raw,cgltf_free);
    if (cgltf_load_buffers(&options,raw,nullptr)!=cgltf_result_success ||
        cgltf_validate(raw)!=cgltf_result_success || raw->animations_count!=0) return false;
    Destroy();
    engineId_ = engineId;
    bindings_ = binding;
    joints_ = jointCount;
    if (!shader_.Compile(kVertex,kFragment)) return false;
    const GLuint id=shader_.Id();
    vp_=glGetUniformLocation(id,"uViewProj");
    model_=glGetUniformLocation(id,"uModel");
    eye_=glGetUniformLocation(id,"uEye");
    material_=glGetUniformLocation(id,"uMaterial");
    color_=glGetUniformLocation(id,"uColor");
    tier_=glGetUniformLocation(id,"uTier");
    gas_=glGetUniformLocation(id,"uGas");
    cycle_=glGetUniformLocation(id,"uCycle");
    offset_=glGetUniformLocation(id,"uOffset");
    engine_=glGetUniformLocation(id,"uEngine");
    boreRoof_=glGetUniformLocation(id,"uBoreRoof");
    sparkY_=glGetUniformLocation(id,"uSparkY");
    boreZ_=glGetUniformLocation(id,"uBoreZ");
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<bool> seen(jointCount, false);
    for (size_t i=0; i<raw->meshes_count; ++i) {
        const auto& mesh=raw->meshes[i];
        int key=0;
        while (key<jointCount && mesh.name && std::strcmp(mesh.name,binding[key].name)!=0) ++key;
        if (!mesh.name || key==jointCount || mesh.primitives_count!=1 ||
            !ReadBatch(mesh.primitives[0],vertices,indices)) {
            ENGINE_LOGE("Cutaway","Invalid mesh %zu",i);
            Destroy();
            return false;
        }
        seen[key]=true;
        auto& b=meshes_.emplace_back();
        b.joint=key;
        b.gas=binding[key].gas;
        b.modes=binding[key].modes;
        const char* matName=mesh.primitives[0].material->name;
        if (matName && (std::strcmp(matName,"liner_steel")==0 || std::strcmp(matName,"liner_section")==0))
            b.tag=1;
        else if (matName && (std::strcmp(matName,"head_fins")==0 || std::strcmp(matName,"head_section")==0))
            b.tag=2;
        const auto& pbr=mesh.primitives[0].material->pbr_metallic_roughness;
        std::copy_n(pbr.base_color_factor,3,b.albedo);
        b.metal=pbr.metallic_factor;
        b.rough=pbr.roughness_factor;
        if (!CreateBatch(b,vertices.data(),vertices.size(),indices.data(),indices.size())) {
            Destroy();
            return false;
        }
    }
    // The inline chassis is generated at runtime and has no GLB batch.
    for (int j = 0; j < jointCount; ++j) {
        if (engineId == 1 && j == InlineHousing2) continue;
        if (!seen[static_cast<size_t>(j)]) {
            Destroy();
            return false;
        }
    }
    // All opaque geometry first; gas overlays use depth testing without depth writes.
    std::stable_sort(meshes_.begin(),meshes_.end(),[](const Batch& a,const Batch& b){return a.joint<b.joint;});
    return true;
}

static_assert(sizeof(Vertex) == sizeof(ProceduralVertex), "shared vertex layout");

bool GltfModel::CreateBatch(Batch& b, const void* vertices, size_t vertexCount,
                            const uint32_t* indices, size_t indexCount) {
    if (!vertices || !indices || !vertexCount || !indexCount) return false;
    b.count = static_cast<GLsizei>(indexCount);
    glGenVertexArrays(1, &b.vao);
    glBindVertexArray(b.vao);
    glGenBuffers(1, &b.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, b.vbo);
    glBufferData(GL_ARRAY_BUFFER, vertexCount * sizeof(ProceduralVertex), vertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ProceduralVertex), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ProceduralVertex),
                          reinterpret_cast<void*>(offsetof(ProceduralVertex, normal)));
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(ProceduralVertex),
                          reinterpret_cast<void*>(offsetof(ProceduralVertex, ao)));
    for (int k = 0; k < 3; ++k) glEnableVertexAttribArray(k);
    glGenBuffers(1, &b.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, b.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indexCount * sizeof(uint32_t), indices, GL_STATIC_DRAW);
    glBindVertexArray(0);
    return true;
}

void GltfModel::ReleaseProcedural() {
    for (size_t i = 0; i < meshes_.size();) {
        if (!meshes_[i].procedural) { ++i; continue; }
        auto& b = meshes_[i];
        glDeleteVertexArrays(1, &b.vao);
        glDeleteBuffers(1, &b.vbo);
        glDeleteBuffers(1, &b.ebo);
        meshes_.erase(meshes_.begin() + static_cast<long>(i));
    }
    proceduralTriangles_ = 0;
    inline_ = false;
    fullShell_ = false;
}

void GltfModel::Destroy() {
    for (auto& b:meshes_) {
        glDeleteVertexArrays(1,&b.vao);
        glDeleteBuffers(1,&b.vbo);
        glDeleteBuffers(1,&b.ebo);
    }
    meshes_.clear();
    shader_.Destroy();
    bindings_ = kBinding;
    joints_ = JointCount;
    engineId_ = 0;
    custom_ = false;
    inline_ = false;
    fullShell_ = false;
    boreRadius_ = 0.27f;
    roofY_ = 1.655f;
    sparkPosY_ = 1.615f;
    proceduralTriangles_ = 0;
}

void GltfModel::SetCustomGeometry(const Geometry2T* geometry, bool custom, int cylinders) {
    if (engineId_ != 1) return;
    ReleaseProcedural();
    custom_ = false;
    inline_ = false;
    fullShell_ = false;
    boreRadius_ = 0.27f;
    roofY_ = 1.655f;
    sparkPosY_ = 1.615f;
    if (!shader_.Id()) return;
    const auto append = [&](const std::vector<ProceduralBatch>& batches) {
        for (const auto& pb : batches) {
            if (pb.vertices.empty() || pb.indices.empty()) continue;
            Batch b;
            b.joint = pb.joint;
            b.gas = 0;
            b.tag = 0;
            b.procedural = true;
            b.pipe = pb.pipe;
            b.modes = pb.modes;
            if (!LookupPalette(pb.material, b.albedo, b.metal, b.rough)) continue;
            if (!CreateBatch(b, pb.vertices.data(), pb.vertices.size(), pb.indices.data(), pb.indices.size()))
                continue;
            proceduralTriangles_ += static_cast<int>(pb.indices.size() / 3);
            meshes_.push_back(b);
        }
    };
    if (custom && geometry && !geometry->IsStock()) {
        append(BuildParametric2T(*geometry));
        custom_ = true;
        fullShell_ = geometry->fullShell;
        boreRadius_ = static_cast<float>(geometry->bore * 0.005);
        roofY_ = static_cast<float>(geometry->chamberRoofY * 0.01);
        sparkPosY_ = std::max(1.6f, roofY_ - .0352f);
    }
    if (cylinders > 1) {
        append(BuildInline2T(cylinders, geometry ? *geometry : StockGeometry2T()));
        inline_ = true;
    }
    // The expansion chamber is always procedural so stock, custom and inline
    // engines show the exact pipe dimensions fed to the solver and audio.
    const Geometry2T& pipeGeometry = geometry ? *geometry : StockGeometry2T();
    pipePivotX_ = static_cast<float>(
        (pipeGeometry.fullShell ? pipeGeometry.barrelOuterRadius + 38.0 : 106.0) * .01);
    pipePivotY_ = static_cast<float>((pipeGeometry.fullShell
        ? (pipeGeometry.portBottomY + pipeGeometry.exhaustRoofY) * .5
        : (reed::portBottomY + reed::exhaustRoofY) * .5) * .01);
    append(BuildExpansionChamber2T(pipeGeometry));
}

void GltfModel::Draw(const Mat4& vp, const Vec3& offset, const Vec3& camera,
                     const Pose* pose, int poseCount, unsigned visible, int quality,
                     float phase, float temperature, bool assembled) {
    if (meshes_.empty() || !pose) return;
    const bool closed = engineId_ == 1 && assembled;
    const unsigned mode = closed ? kClosed : kSection;
    // No emissive spill onto closed fins or gas billboards across the shell.
    // Removing the housing deliberately reveals the running mechanism and charge.
    const bool gas = (visible & (1u << 6)) && !(closed && (visible & (1u << 3)));
    float heat = 0, spark = 0;
    for (int i = 0; gas && i < poseCount && i < joints_; ++i) {
        if (bindings_[i].gas == 4) heat = pose[i].strength;
        if (bindings_[i].gas == 2) spark = pose[i].strength;
    }
    glUseProgram(shader_.Id());
    glUniformMatrix4fv(vp_,1,GL_FALSE,vp.Ptr());
    glUniform3f(offset_,offset.x,offset.y,offset.z);
    const Vec3 eye = camera-offset;
    glUniform3f(eye_,eye.x,eye.y,eye.z);
    glUniform4f(cycle_,phase,temperature,heat,spark);
    glUniform2f(boreRoof_,boreRadius_,roofY_);
    glUniform1f(sparkY_,sparkPosY_);
    glUniform1f(boreZ_,0.f);
    glUniform1i(tier_,quality);
    glUniform1i(engine_,engineId_);
    glUniform2f(gas_,0,0);
    bool blending=false;
    for (const auto& b:meshes_) {
        if (b.procedural) {
            if (!custom_ && !b.pipe) continue;
        } else if (custom_) {
            if (fullShell_) {
                // Oversize shells are rebuilt end to end; retain only gas and shaft ends.
                if (b.gas == 0 && b.joint != CrankEndLeft2 && b.joint != CrankEndRight2)
                    continue;
            } else if (b.tag != 0 || b.joint <= Piston2) {
                // The parameterised build replaces the moving group, liner and head.
                continue;
            }
        }
        if (b.joint < 0 || b.joint >= poseCount) continue;
        const auto& joint=pose[b.joint];
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control)) ||
            (b.gas && !gas) || std::abs(joint.strength)<1e-5f) continue;
        if (b.gas != 0) {
            if (!blending) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                blending=true;
            }
            glUniform2f(gas_,float(b.gas),joint.strength);
        } else {
            glUniform3fv(color_,1,b.albedo);
            glUniform2f(material_,b.metal,b.rough);
        }
        glUniformMatrix4fv(model_,1,GL_FALSE,joint.model.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
    }
    glBindVertexArray(0);
    if (blending) {
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

void GltfModel::DrawInline(const Mat4& vp, const Vec3& offset, const Vec3& camera,
                           const Pose* poses, int cylinders, const InlineDrawInfo* info,
                           unsigned visible, int quality, float phase, bool assembled) {
    if (meshes_.empty() || !poses || !info || cylinders < 1 || engineId_ != 1) return;
    const bool closed = assembled;
    const unsigned mode = closed ? kClosed : kSection;
    const bool gas = (visible & (1u << 6)) && !(closed && (visible & (1u << 3)));
    const int J = joints_;
    glUseProgram(shader_.Id());
    glUniformMatrix4fv(vp_,1,GL_FALSE,vp.Ptr());
    glUniform3f(offset_,offset.x,offset.y,offset.z);
    const Vec3 eye = camera-offset;
    glUniform3f(eye_,eye.x,eye.y,eye.z);
    glUniform2f(boreRoof_,boreRadius_,roofY_);
    glUniform1f(sparkY_,sparkPosY_);
    glUniform1i(tier_,quality);
    glUniform1i(engine_,engineId_);
    glUniform2f(gas_,0,0);
    const auto poseAt = [&](int cyl, int joint) -> const Pose& {
        return poses[cyl * J + joint];
    };
    const auto setModule = [&](int cyl, float heat, float spark) {
        glUniform4f(cycle_,phase,info[cyl].temperatureK,heat,spark);
        glUniform1f(boreZ_,info[cyl].z);
    };
    const auto heatSpark = [&](int cyl, float& heat, float& spark) {
        heat = 0; spark = 0;
        for (int j = 0; j < J; ++j) {
            if (bindings_[j].gas == 4) heat = poseAt(cyl,j).strength;
            if (bindings_[j].gas == 2) spark = poseAt(cyl,j).strength;
        }
    };
    const auto moduleAccepts = [&](const Batch& b) {
        if (b.joint < 0 || b.joint >= J) return false;
        if (b.joint == InlineHousing2 || b.joint == CrankEndLeft2 || b.joint == CrankEndRight2)
            return false;
        if (b.procedural) {
            if (!custom_ && !b.pipe) return false;
        } else if (custom_) {
            if (fullShell_) {
                if (b.gas == 0) return false;
            } else if (b.tag != 0 || b.joint <= Piston2) {
                return false;
            }
        }
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control))) return false;
        return true;
    };
    // Opaque pass: shared chassis and outer shaft ends once, then every module.
    setModule(0, 0, 0);
    for (const auto& b : meshes_) {
        if (!b.procedural || b.joint != InlineHousing2) continue;
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control))) continue;
        glUniform3fv(color_,1,b.albedo);
        glUniform2f(material_,b.metal,b.rough);
        const Mat4 id = Mat4::Identity();
        glUniformMatrix4fv(model_,1,GL_FALSE,id.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
    }
    for (const auto& b : meshes_) {
        if (b.procedural || (b.joint != CrankEndLeft2 && b.joint != CrankEndRight2)) continue;
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control))) continue;
        glUniform3fv(color_,1,b.albedo);
        glUniform2f(material_,b.metal,b.rough);
        const float z = b.joint == CrankEndLeft2 ? info[0].z : info[cylinders - 1].z;
        const Mat4 model = Multiply(Mat4::Translate({0,0,z}), Mat4::RotateZ(phase));
        glUniformMatrix4fv(model_,1,GL_FALSE,model.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
    }
    for (int i = 0; i < cylinders; ++i) {
        float heat = 0, spark = 0;
        heatSpark(i, heat, spark);
        setModule(i, heat, spark);
        for (const auto& b : meshes_) {
            if (b.gas != 0 || !moduleAccepts(b)) continue;
            const auto& joint = poseAt(i,b.joint);
            if (std::abs(joint.strength) < 1e-5f) continue;
            Mat4 model = joint.model;
            if (b.pipe && cylinders > 1) {
                // Spread inline expansion chambers about each exhaust port so
                // neighbouring bellies do not occupy the same space.
                const float k = i - (cylinders - 1) * 0.5f;
                const float fan = -std::clamp(k * Radians(4.5f),
                                              -Radians(9.5f), Radians(9.5f));
                model = Multiply(model,
                    About({pipePivotX_, pipePivotY_, 0.f}, Mat4::RotateY(fan)));
            }
            glUniform3fv(color_,1,b.albedo);
            glUniform2f(material_,b.metal,b.rough);
            glUniformMatrix4fv(model_,1,GL_FALSE,model.Ptr());
            glBindVertexArray(b.vao);
            glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
        }
    }
    // Gas overlays last, depth-tested without writes, per module.
    if (gas) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        for (int i = 0; i < cylinders; ++i) {
            float heat = 0, spark = 0;
            heatSpark(i, heat, spark);
            setModule(i, heat, spark);
            for (const auto& b : meshes_) {
                if (b.gas == 0 || !moduleAccepts(b)) continue;
                const auto& joint = poseAt(i,b.joint);
                if (std::abs(joint.strength) < 1e-5f) continue;
                glUniform2f(gas_,float(b.gas),joint.strength);
                glUniformMatrix4fv(model_,1,GL_FALSE,joint.model.Ptr());
                glBindVertexArray(b.vao);
                glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
            }
        }
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
}
} // namespace engine
