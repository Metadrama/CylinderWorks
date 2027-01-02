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
uniform vec4 uClipPlane; // xyz normal, w offset; zero normal disables
uniform float uSelected, uGroup; // exact part highlight / fainter group siblings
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
    bool clipped = dot(uClipPlane.xyz, uClipPlane.xyz) > 0.001;
    if (clipped && dot(vLocal, uClipPlane.xyz) + uClipPlane.w < 0.0) discard;
    vec3 v = normalize(uEye-vLocal);
    vec3 n = normalize(vNormal);
    if (dot(v,n)<0.) n=-n;
    float facing = max(dot(v,n),0.);
    if (uGas.x > .5) {
        fragColor = gas(facing);
        return;
    }
    vec3 baseColor = (clipped && !gl_FrontFacing) ? vec3(.40, .30, .25) : uColor;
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
    vec3 color = baseColor*(vec3(.038,.054,.080)+.13*sky+.78*key)*ao;
    if (uTier<2) {
        color *= 1.-.48*metal;
        vec3 r = reflect(-v,n);
        float rim = max(dot(n,normalize(vec3(.77,.45,-.6))),0.);
        float spec = pow(max(dot(n,normalize(v+light)),0.),mix(115.,11.,rough));
        float grazing = 1.-min(1.,facing);
        float fresnel = grazing*grazing;
        fresnel *= fresnel;
        vec3 tint = mix(vec3(1.),baseColor,metal);
        color += ao*(tint*((1.-.62*rough)*spec+.33*rim*rim)+vec3(.14,.19,.28)*fresnel);
        // Thin machined-edge catch: smooth metal picks up a crisp grazing glint.
        color += ao*tint*(1.-rough)*0.25*pow(1.-facing,6.);
        if (uTier==0) {
            // Two long studio reflections, softened by material roughness.
            float band = abs(abs(r.x+.17*r.z)-.65);
            float strip = (1.-smoothstep(.04,.1+rough*.7,band))*(1.-rough);
            color += ao*tint*metal*(.68*strip+.34*smoothstep(.56,.97,r.y));
        }
    }
    if (uCycle.z>0.) {
        vec3 heatCenter = uEngine == 1 ? vec3(0.,uBoreRoof.y-.03,0.) : vec3(0.,2.,0.);
        vec3 d = p - heatCenter;
        float dist2 = dot(d, d);
        vec3 toHeat = d * inversesqrt(max(dist2, 1e-6));
        float facingHeat = max(dot(n, -toHeat), 0.);
        float boreLim = uEngine == 1 ? uBoreRoof.x : .30;
        float roofLim = uEngine == 1 ? uBoreRoof.y : 2.12;
        float inBore = (1. - smoothstep(boreLim - .01, boreLim + .035, length(p.xz))) *
                       smoothstep(.70, .95, p.y) *
                       (1. - smoothstep(roofLim + .01, roofLim + .05, p.y));
        color += vec3(1., .32, .06) * (.45 * uCycle.z * facingHeat * inBore * ao) / (1. + dist2 * 180.);
    }
    // The electrode gap is only 0.8 mm. Let it illuminate the plug recess
    // independently of heat release, including a flooded misfire.
    if (uCycle.w>0.) {
        vec3 sparkPoint = uEngine == 1 ? vec3(0.,uSparkY,0.) : vec3(-.178,2.15587,0.);
        vec3 d=p-sparkPoint;
        float glow = 1./(1.+dot(d,d)*310.);
        color += vec3(.52,1.55,4.)*uCycle.w*glow*glow;
    }
    // Amber silhouette edge on the selected part (faint fill only, no wash);
    // group siblings get the same edge at reduced strength.
    float sel = max(uSelected, uGroup);
    if (sel > 0.) {
        vec3 amber = vec3(1., .71, .33);
        color += sel*amber*(0.6*pow(1.-facing,3.)+0.10);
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
    // Cast surfaces (casting/fins) read dull and rough; machined surfaces
    // (steel/piston/crank) read bright and smooth. Ceramic is a dielectric.
    // "section" is a calm warm-gray cut finish, not a saturated orange wash.
    static constexpr PaletteEntry kTable[] = {
        {"crank","738097",.84f,.26f}, {"steel","cbd6dc",.85f,.18f}, {"dark","394556",.72f,.29f},
        {"bronze","db9653",.74f,.32f}, {"piston","e1e6eb",.78f,.22f}, {"fins","a5b4c0",.58f,.55f},
        {"section","8f6a55",.22f,.58f}, {"casting","738499",.52f,.62f},
        {"intake","2ebcda",.48f,.29f}, {"exhaust","eb6445",.53f,.32f},
        {"ceramic","fbfaf4",.0f,.16f}, {"brass","ecbb69",.73f,.27f},
        {"iron","68788a",.78f,.32f},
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
    clipPlane_=glGetUniformLocation(id,"uClipPlane");
    selected_=glGetUniformLocation(id,"uSelected");
    group_=glGetUniformLocation(id,"uGroup");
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
        // Cut faces read as a calm warm-gray machined section, not the asset's
        // saturated orange wash; saturated colour is reserved for selection/faults.
        if (matName && (std::strstr(matName,"section") || std::strcmp(matName,"cut2t")==0)) {
            b.albedo[0]=0.276f; b.albedo[1]=0.143f; b.albedo[2]=0.088f;
            b.metal=0.22f; b.rough=0.58f;
        }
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
    if (b.gas == 0 && !b.stand) {
        const auto* verts = static_cast<const ProceduralVertex*>(vertices);
        b.cpuPos.resize(vertexCount * 3);
        b.cpuIdx.assign(indices, indices + indexCount);
        b.aabbMin[0] = b.aabbMin[1] = b.aabbMin[2] = 1e9f;
        b.aabbMax[0] = b.aabbMax[1] = b.aabbMax[2] = -1e9f;
        for (size_t i = 0; i < vertexCount; ++i) {
            for (int k = 0; k < 3; ++k) {
                const float c = verts[i].position[k] * 10.0f;
                b.cpuPos[i * 3 + k] = c;
                if (c < b.aabbMin[k]) b.aabbMin[k] = c;
                if (c > b.aabbMax[k]) b.aabbMax[k] = c;
            }
        }
    }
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

void GltfModel::Append(const std::vector<ProceduralBatch>& batches, bool bench) {
    for (const auto& pb : batches) {
        if (pb.vertices.empty() || pb.indices.empty()) continue;
        Batch b;
        b.joint = pb.joint;
        b.procedural = true;
        b.bench = bench;
        b.part = pb.part;
        b.pipe = pb.pipe;
        b.stand = pb.stand;
        b.modes = pb.modes;
        if (!LookupPalette(pb.material, b.albedo, b.metal, b.rough)) continue;
        if (!CreateBatch(b, pb.vertices.data(), pb.vertices.size(), pb.indices.data(), pb.indices.size()))
            continue;
        proceduralTriangles_ += static_cast<int>(pb.indices.size() / 3);
        meshes_.push_back(std::move(b));
    }
}

void GltfModel::ReleaseProcedural(bool benchOnly) {
    meshes_.erase(std::remove_if(meshes_.begin(), meshes_.end(), [&](Batch& b) {
        if (!b.procedural || (benchOnly && !b.bench)) return false;
        glDeleteVertexArrays(1, &b.vao);
        glDeleteBuffers(1, &b.vbo);
        glDeleteBuffers(1, &b.ebo);
        proceduralTriangles_ -= b.count/3;
        return true;
    }), meshes_.end());
    benchKey_ = {};
    stage_ = -1;
    if (!benchOnly) {
        inline_ = false;
        fullShell_ = false;
    }
}

void GltfModel::Destroy() {
    for (auto& b:meshes_) {
        glDeleteVertexArrays(1,&b.vao);
        glDeleteBuffers(1,&b.vbo);
        glDeleteBuffers(1,&b.ebo);
    }
    meshes_.clear();
    stage_ = -1;
    benchKey_ = {};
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
    selectedPart_ = -1;
    selectedCylinder_ = 0;
    groupMask_ = 0;
    ringRadiusMm_ = 27.;
    ringGapMm_ = 0;
    ringCount_ = 2;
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
    if (custom && geometry && !geometry->IsStock()) {
        Append(BuildParametric2T(*geometry));
        custom_ = true;
        fullShell_ = geometry->fullShell;
        boreRadius_ = static_cast<float>(geometry->bore * 0.005);
        roofY_ = static_cast<float>(geometry->chamberRoofY * 0.01);
        sparkPosY_ = std::max(1.6f, roofY_ - .0352f);
    }
    if (cylinders > 1) {
        Append(BuildInline2T(cylinders, geometry ? *geometry : StockGeometry2T()));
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
    Append(BuildExpansionChamber2T(pipeGeometry));
    Append(BuildBenchStand2T(cylinders, pipeGeometry));
}

void GltfModel::SetWorkbench(const Geometry2T& g, const EngineAssemblySpec& spec,
                             int stage, int cylinder, double wear) {
    if (engineId_ != 1 || !shader_.Id()) return;
    if (stage < 0) {
        if (stage_ >= 0) ReleaseProcedural(true);
        return;
    }
    // SetCustomGeometry invalidates this cache. Spec-only changes need not
    // churn the pipe/chassis or re-upload meshes for every pose or wear tick.
    const auto t = spec.topEnd.Clamped();
    const auto s = spec.gaskets.Clamped();
    const TopEndLayout2T layout(g,spec);
    const std::array<double,16> key = {g.bore,g.stroke,g.pinY,g.chamberRoofY,g.exhaustRoofY,
        g.transferRoofY,s.baseGasketMm,s.headGasketMm,double(s.baseMaterial),double(s.headMaterial),
        t.coldClearanceMm,double(t.ringCount),double(t.ringProfile),double(t.ringCoating),
        layout.gap,g.portBottomY};
    if (key != benchKey_) {
        ReleaseProcedural(true);
        Append(BuildWorkbench2T(g,spec),true);
        benchKey_ = key;
    }
    stage_ = std::min(stage,4);
    cylinder_ = std::clamp(cylinder,0,EngineConfig::kCylindersMax-1);
    wear_ = std::isfinite(wear) ? float(std::clamp(wear,0.,1.)) : 0.f;
    crownY_ = g.crownY;
    deckDelta_ = s.BaseDeltaMm();
    ringRadiusMm_ = g.bore*.5;
    ringGapMm_ = layout.gap;
    ringCount_ = t.ringCount;
}

namespace {
bool Ring(int part) { return part == TopRing2 || part == SecondRing2; }

// Lift the liner skirt (43 mm at rest) clear of even a TDC piston. Once
// squared in the bore, rings follow the liner, not the connecting rod.
Mat4 ServicePose(const Pose* poses, int joint, int part, int stage, double crown, double delta) {
    const bool loose = stage >= 3 && Ring(part);
    Mat4 model = poses ? poses[loose ? Housing2 : joint].model : Mat4::Identity();
    if (stage <= 0) return model;
    const double lift = stage >= 2 ? crown-43.+16. : 0.;
    double dy = 0;
    if (loose) dy = lift+delta;
    else if (part == Barrel2 || part == Liner2 || part == kBinding2T[Ports2].control) dy = lift;
    else if (part == BaseGasket2 && stage >= 2) dy = 26.;
    else if (part == HeadGasket2) dy = lift+18.;
    else if (part == Head2 || part == Plug2) dy = lift+40.;
    else if (part == Fasteners2) dy = lift+85.;
    model.data[13] += float(dy*.01);
    return model;
}
} // namespace

GltfModel::Bounds GltfModel::WorkbenchBounds(const Geometry2T& g, const EngineAssemblySpec& spec,
                                              int stage, int cylinder, int part, const Pose* poses) {
    const TopEndLayout2T d(g,spec);
    const double r = g.bore*.5;
    const double flange = g.barrelOuterRadius+4.;
    const double lip = std::max(flange,r+16.);
    const double baseH = spec.gaskets.Clamped().baseGasketMm;
    const bool bank = cylinder > 0 || (poses && poses[Housing2].model.data[14] != 0.f);
    const auto box = [&](int id, double radius, double bottom, double top, float pitch = 15.f) {
        const int joint = id >= PistonBody2 && id <= SecondRing2 ? Piston2 : Housing2;
        const auto m = ServicePose(poses,joint,id,stage,g.crownY,d.deck-g.crownY);
        // Housing and piston are translation-only joints including the bank offset.
        const Vec3 p{m.data[12],m.data[13],m.data[14]};
        const float a = float(radius*.01);
        const float yaw = bank ? -48.f : -23.f;
        return Bounds{p+Vec3{-a,float(bottom*.01),-a},p+Vec3{a,float(top*.01),a},yaw,pitch};
    };
    const auto component = [&](int id) -> Bounds {
        switch (id) {
        case Head2: return box(id,r+21,d.headBase,d.headBase+27);
        case Plug2: return box(id,9.6*std::clamp(r/27.,1.,1.35),g.chamberRoofY-3.2,d.headBase+65,7);
        case Fasteners2: return box(id,d.stud+6.3,d.headBase-8,d.headBase+32,37);
        case HeadGasket2: return box(id,lip+.4,d.deck,d.headBase,26);
        case Barrel2: return box(id,std::max(lip,r+20),d.base+baseH,d.deck);
        case Liner2: return box(id,g.linerOuterRadius,43,d.deck,24);
        case BaseGasket2: return box(id,flange+.5,d.base,d.base+baseH,26);
        case WristPin2: {
            auto b = box(id,d.pinHalf,g.pinY-9.45,g.pinY+9.45,5);
            b.min.x += float((d.pinHalf-9.45)*.01);
            b.max.x -= float((d.pinHalf-9.45)*.01);
            b.yaw = bank ? -42.f : -11.f;
            return b;
        }
        case TopRing2: case SecondRing2: {
            const double y = g.crownY-d.RingOffset(id);
            auto b = box(id,r,y-d.ringHeight*.5,y+d.ringHeight*.5,6);
            if (stage < 3) return b;
            // Look from inside the bore at the two filed ends. Both splits
            // face the retained half of the liner in section view.
            const double a = d.GapAngle(id);
            const double mid = r-d.ringDepth*.5;
            const double cut = d.gap < 2*(r-d.ringDepth) ? std::asin(d.gap/(2*mid)) : d.gap/(2*r);
            const float radius = float(mid*std::cos(cut)*.01);
            const Vec3 center = (b.min+b.max)*.5f + Vec3{float(std::cos(a)),0,float(std::sin(a))}*radius;
            const float w = float(std::max(3.,r*std::sin(cut)+1.7)*.01);
            const Vec3 half{w,.016f,w};
            return {center-half,center+half,id == TopRing2 ? 45.f : -45.f,34.f};
        }
        default: return box(PistonBody2,d.pistonRadius,g.crownY-g.pistonHeight,g.crownY,10);
        }
    };
    if (part == SecondRing2 && spec.topEnd.ringCount == 1) part = TopRing2;
    if (part >= Head2 && part <= BaseGasket2) return component(part);
    auto all = component(Head2);
    for (int id : {Plug2,Fasteners2,Barrel2,Liner2,BaseGasket2,PistonBody2}) {
        const auto b = component(id);
        all.min = {std::min(all.min.x,b.min.x),std::min(all.min.y,b.min.y),std::min(all.min.z,b.min.z)};
        all.max = {std::max(all.max.x,b.max.x),std::max(all.max.y,b.max.y),std::max(all.max.z,b.max.z)};
    }
    return all;
}

void GltfModel::SetSelection(int part, int cylinder, unsigned groupMask) {
    selectedPart_ = part;
    selectedCylinder_ = cylinder;
    groupMask_ = groupMask;
}

bool GltfModel::RingGapEndpoints(int cylinder, Vec3& a, Vec3& b) const {
    if (engineId_ != 1 || stage_ < 3 || cylinder != cylinder_) return false;
    int part = Ring(selectedPart_) ? selectedPart_ : TopRing2;
    if (part == SecondRing2 && ringCount_ <= 1) part = TopRing2;
    const double radius = ringRadiusMm_, gap = ringGapMm_;
    if (!(radius > TopEndLayout2T::ringDepth) || !std::isfinite(gap) || gap < 0) return false;
    // Same filed-end construction as AddSplitRing: parallel cuts whose chord
    // at every radius equals the gap, evaluated at the mid-depth of the ring.
    const double inner = radius - TopEndLayout2T::ringDepth;
    const double mid = radius - TopEndLayout2T::ringDepth * .5;
    const double cut = gap < 2*inner ? std::asin(std::min(1., gap/(2*mid))) : gap/(2*radius);
    const double angle = TopEndLayout2T::GapAngle(part);
    // Loose rings follow the removed liner (ServicePose, stage >= 3).
    const double y = (crownY_ - TopEndLayout2T::RingOffset(part)
                      + crownY_ - 43. + 16. + deckDelta_) * .01;
    const float r = float(mid * .01);
    a = {r*float(std::cos(angle+cut)), float(y), r*float(std::sin(angle+cut))};
    b = {r*float(std::cos(angle-cut)), float(y), r*float(std::sin(angle-cut))};
    return std::isfinite(a.x+a.y+a.z+b.x+b.y+b.z);
}

bool GltfModel::Active(const Batch& b) const {
    if (b.stand) return false;
    if (b.bench) return stage_ >= 0;
    if (stage_ >= 0 && !b.pipe && !b.gas && b.joint != InlineHousing2) {
        const int control = bindings_[b.joint].control;
        if (control == 2 || control == 3 || control == 5) return false;
    }
    if (b.procedural) return custom_ || b.pipe;
    if (!custom_) return true;
    if (fullShell_) return b.gas || b.joint == CrankEndLeft2 || b.joint == CrankEndRight2;
    return !b.tag && b.joint > Piston2;
}

Mat4 GltfModel::Model(const Batch& b, const Pose* poses, int cylinder, int count) const {
    if (b.bench && cylinder == cylinder_)
        return ServicePose(poses,b.joint,b.part,stage_,crownY_,deckDelta_);
    Mat4 m = poses[b.joint].model;
    if (b.pipe && count > 1) {
        const float k = cylinder-(count-1)*.5f;
        const float fan = -std::clamp(k*Radians(4.5f),-Radians(9.5f),Radians(9.5f));
        m = Multiply(m,About({pipePivotX_,pipePivotY_,0},Mat4::RotateY(fan)));
    }
    return m;
}

void GltfModel::Material(const Batch& b, int cylinder) const {
    // One scalar for the entire selected ring pack, not a spatial damage map.
    const float wear = cylinder == cylinder_ && Ring(b.part) ? wear_ : 0.f;
    const float shade = stage_ >= 0 && cylinder != cylinder_ ? .38f : 1.f-.55f*wear;
    glUniform3f(color_,shade*b.albedo[0],shade*b.albedo[1],shade*b.albedo[2]);
    glUniform2f(material_,b.metal,b.rough+.45f*wear);
    const bool part = b.part >= 0 && b.part < 32;
    const bool selected = part && b.part == selectedPart_ &&
        (selectedCylinder_ < 0 || cylinder == selectedCylinder_);
    const bool sibling = part && (groupMask_ & (1u << b.part));
    glUniform1f(selected_,selected ? 1.f : 0.f);
    glUniform1f(group_,sibling ? .4f : 0.f);
}

void GltfModel::Draw(const Mat4& vp, const Vec3& offset, const Vec3& camera,
                     const Pose* pose, int poseCount, unsigned visible, int quality,
                     float phase, float temperature, bool assembled, float clipZ) {
    if (meshes_.empty() || !pose) return;
    const bool closed = engineId_ == 1 && assembled;
    const unsigned mode = closed ? kClosed : kSection;
    // No emissive spill onto closed fins or gas billboards across the shell.
    // Removing the housing deliberately reveals the running mechanism and charge.
    const bool gas = stage_ <= 0 && (visible & (1u << 6)) && !(closed && (visible & (1u << 3)));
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
    // Stand and gas passes never call Material(); keep selection off them.
    glUniform1f(selected_,0.f);
    glUniform1f(group_,0.f);
    const bool useClip = clipZ < 1.9f;
    const auto setClip = [&](bool enable) {
        if (enable && useClip) glUniform4f(clipPlane_, 0.f, 0.f, -1.f, clipZ);
        else glUniform4f(clipPlane_, 0.f, 0.f, 0.f, 0.f);
    };
    // Always draw the grounded bench stand unclipped underneath the engine.
    setClip(false);
    for (const auto& b : meshes_) {
        if (!b.stand) continue;
        glUniform3fv(color_, 1, b.albedo);
        glUniform2f(material_, b.metal, b.rough);
        const Mat4 id = Mat4::Identity();
        glUniformMatrix4fv(model_, 1, GL_FALSE, id.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr);
    }
    setClip(true);
    const auto accepts = [&](const Batch& b) -> bool {
        if (b.joint < 0 || b.joint >= poseCount || !Active(b)) return false;
        const auto& joint = pose[b.joint];
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control)) ||
            (b.gas && !gas) || std::abs(joint.strength) < 1e-5f) return false;
        return true;
    };
    // Explicit opaque pass first so procedural solid meshes (e.g. expansion
    // chamber) appended after GLB gas batches never inherit gas shading/blend.
    for (const auto& b : meshes_) {
        if (b.gas != 0 || !accepts(b)) continue;
        Material(b,0);
        const auto model = Model(b,pose,0,1);
        glUniformMatrix4fv(model_, 1, GL_FALSE, model.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr);
    }
    bool blending = false;
    if (gas) {
        glUniform1f(selected_,0.f);
        glUniform1f(group_,0.f);
        for (const auto& b : meshes_) {
            if (b.gas == 0 || !accepts(b)) continue;
            const auto& joint = pose[b.joint];
            if (!blending) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                blending = true;
            }
            glUniform2f(gas_, float(b.gas), joint.strength);
            glUniformMatrix4fv(model_, 1, GL_FALSE, joint.model.Ptr());
            glBindVertexArray(b.vao);
            glDrawElements(GL_TRIANGLES, b.count, GL_UNSIGNED_INT, nullptr);
        }
    }
    glUniform2f(gas_, 0, 0);
    glBindVertexArray(0);
    if (blending) {
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
}

void GltfModel::DrawInline(const Mat4& vp, const Vec3& offset, const Vec3& camera,
                           const Pose* poses, int cylinders, const InlineDrawInfo* info,
                           unsigned visible, int quality, float phase, bool assembled,
                           float clipZ) {
    if (meshes_.empty() || !poses || !info || cylinders < 1 || engineId_ != 1) return;
    const bool closed = assembled;
    const unsigned mode = closed ? kClosed : kSection;
    const bool gas = stage_ <= 0 && (visible & (1u << 6)) && !(closed && (visible & (1u << 3)));
    const int J = joints_;
    const bool useClip = clipZ < 1.9f;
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
    // Stand, chassis and shaft-end passes never call Material(); no selection.
    glUniform1f(selected_,0.f);
    glUniform1f(group_,0.f);
    glUniform4f(clipPlane_, 0.f, 0.f, 0.f, 0.f);
    const auto poseAt = [&](int cyl, int joint) -> const Pose& {
        return poses[cyl * J + joint];
    };
    const auto setModule = [&](int cyl, float heat, float spark) {
        glUniform4f(cycle_,phase,info[cyl].temperatureK,heat,spark);
        glUniform1f(boreZ_,info[cyl].z);
    };
    const auto heatSpark = [&](int cyl, float& heat, float& spark) {
        heat = 0; spark = 0;
        if (!gas) return;
        for (int j = 0; j < J; ++j) {
            if (bindings_[j].gas == 4) heat = poseAt(cyl,j).strength;
            if (bindings_[j].gas == 2) spark = poseAt(cyl,j).strength;
        }
    };
    const auto moduleAccepts = [&](const Batch& b) {
        if (b.joint < 0 || b.joint >= J) return false;
        if (b.joint == InlineHousing2 || b.joint == CrankEndLeft2 || b.joint == CrankEndRight2)
            return false;
        if (!Active(b)) return false;
        const auto& binding = bindings_[b.joint];
        if (!(b.modes & mode) || !(visible & (1u << binding.control))) return false;
        return true;
    };
    // Opaque pass: bench stand unclipped, then chassis, shaft ends, and every module.
    setModule(0, 0, 0);
    for (const auto& b : meshes_) {
        if (!b.stand) continue;
        glUniform3fv(color_,1,b.albedo);
        glUniform2f(material_,b.metal,b.rough);
        const Mat4 id = Mat4::Identity();
        glUniformMatrix4fv(model_,1,GL_FALSE,id.Ptr());
        glBindVertexArray(b.vao);
        glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
    }
    if (useClip) glUniform4f(clipPlane_, 0.f, 0.f, -1.f, clipZ);
    for (const auto& b : meshes_) {
        if (!b.procedural || b.stand || b.joint != InlineHousing2) continue;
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
            const Mat4 model = Model(b,poses+i*J,i,cylinders);
            Material(b,i);
            glUniformMatrix4fv(model_,1,GL_FALSE,model.Ptr());
            glBindVertexArray(b.vao);
            glDrawElements(GL_TRIANGLES,b.count,GL_UNSIGNED_INT,nullptr);
        }
    }
    // Gas overlays last, depth-tested without writes, per module.
    if (gas) {
        glUniform1f(selected_,0.f);
        glUniform1f(group_,0.f);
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

namespace {
// Transform world-local ray (after subtracting assembly offset) into joint-local
// coordinates for orthogonal + optional scale Mat4.
bool InverseTransformRay(const Mat4& m, const Vec3& ro, const Vec3& rd,
                         Vec3& lo, Vec3& ld) {
    const float* a = m.data.data();
    const Vec3 c0{a[0], a[1], a[2]};
    const Vec3 c1{a[4], a[5], a[6]};
    const Vec3 c2{a[8], a[9], a[10]};
    const float s0 = Dot(c0, c0), s1 = Dot(c1, c1), s2 = Dot(c2, c2);
    if (s0 < 1e-9f || s1 < 1e-9f || s2 < 1e-9f) return false;
    const Vec3 rel{ro.x - a[12], ro.y - a[13], ro.z - a[14]};
    lo = {Dot(rel, c0) / s0, Dot(rel, c1) / s1, Dot(rel, c2) / s2};
    ld = {Dot(rd, c0) / s0, Dot(rd, c1) / s1, Dot(rd, c2) / s2};
    return true;
}

bool RayAabb(const Vec3& o, const Vec3& d, const float bmin[3], const float bmax[3], float maxT) {
    float tmin = 0.0f, tmax = maxT;
    const float ro[3] = {o.x, o.y, o.z};
    const float rd[3] = {d.x, d.y, d.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(rd[i]) < 1e-8f) {
            if (ro[i] < bmin[i] || ro[i] > bmax[i]) return false;
        } else {
            float inv = 1.0f / rd[i];
            float t0 = (bmin[i] - ro[i]) * inv;
            float t1 = (bmax[i] - ro[i]) * inv;
            if (t0 > t1) std::swap(t0, t1);
            if (t0 > tmin) tmin = t0;
            if (t1 < tmax) tmax = t1;
            if (tmax < tmin) return false;
        }
    }
    return true;
}

bool RayTriangle(const Vec3& o, const Vec3& d, const Vec3& v0, const Vec3& v1, const Vec3& v2, float& tOut) {
    const Vec3 e1 = v1 - v0;
    const Vec3 e2 = v2 - v0;
    const Vec3 p = Cross(d, e2);
    const float det = Dot(e1, p);
    if (std::abs(det) < 1e-8f) return false;
    const float invDet = 1.0f / det;
    const Vec3 s = o - v0;
    const float u = Dot(s, p) * invDet;
    if (u < 0.0f || u > 1.0f) return false;
    const Vec3 q = Cross(s, e1);
    const float v = Dot(d, q) * invDet;
    if (v < 0.0f || u + v > 1.0f) return false;
    const float t = Dot(e2, q) * invDet;
    if (t <= 1e-4f) return false;
    tOut = t;
    return true;
}
} // namespace

int GltfModel::Pick(const Vec3& rayOrigin, const Vec3& rayDir, const Vec3& offset,
                    const Pose* pose, int poseCount, unsigned visible,
                    bool assembled, float clipZ) const {
    if (meshes_.empty() || !pose) return -1;
    const bool closed = engineId_ == 1 && assembled;
    const unsigned mode = closed ? kClosed : kSection;
    return PickModules(rayOrigin-offset,rayDir,pose,poseCount,1,visible,mode,clipZ);
}

int GltfModel::PickInline(const Vec3& rayOrigin, const Vec3& rayDir, const Vec3& offset,
                          const Pose* poses, int cylinders, unsigned visible,
                          bool assembled, float clipZ) const {
    if (meshes_.empty() || !poses || cylinders < 1 || engineId_ != 1) return -1;
    return PickModules(rayOrigin-offset,rayDir,poses,joints_,cylinders,visible,
                       assembled ? kClosed : kSection,clipZ);
}

int GltfModel::PickModules(const Vec3& ro, const Vec3& rayDir, const Pose* poses,
                           int J, int cylinders, unsigned visible, unsigned mode, float clipZ) const {
    const bool useClip = clipZ < 1.9f;
    float bestT = 1e9f;
    int bestPart = -1;
    for (int i = 0; i < cylinders; ++i) {
        for (const auto& b : meshes_) {
            if (b.gas != 0 || b.stand || b.cpuIdx.empty()) continue;
            if (b.joint < 0 || b.joint >= J || !Active(b)) continue;
            if (cylinders > 1 && (b.joint == InlineHousing2 || b.joint == CrankEndLeft2 ||
                                  b.joint == CrankEndRight2)) continue;
            const auto& binding = bindings_[b.joint];
            if (!(b.modes & mode) || !(visible & (1u << binding.control))) continue;
            const auto& joint = poses[i * J + b.joint];
            if (std::abs(joint.strength) < 1e-5f) continue;
            const auto model = Model(b,poses+i*J,i,cylinders);
            Vec3 lo, ld;
            if (!InverseTransformRay(model, ro, rayDir, lo, ld)) continue;
            if (!RayAabb(lo, ld, b.aabbMin, b.aabbMax, bestT)) continue;
            const float* pos = b.cpuPos.data();
            const size_t n = b.cpuIdx.size();
            for (size_t k = 0; k + 2 < n; k += 3) {
                const uint32_t i0 = b.cpuIdx[k] * 3, i1 = b.cpuIdx[k + 1] * 3, i2 = b.cpuIdx[k + 2] * 3;
                const Vec3 v0{pos[i0], pos[i0 + 1], pos[i0 + 2]};
                const Vec3 v1{pos[i1], pos[i1 + 1], pos[i1 + 2]};
                const Vec3 v2{pos[i2], pos[i2 + 1], pos[i2 + 2]};
                float t = 0.0f;
                if (RayTriangle(lo, ld, v0, v1, v2, t) && t < bestT) {
                    if (useClip) {
                        const Vec3 hitW = ro + rayDir * t;
                        if (hitW.z > clipZ) continue;
                    }
                    bestT = t;
                    const int id = b.part >= 0 ? b.part : binding.control;
                    bestPart = stage_ < 0 ? binding.control : (i+1)*100+id;
                }
            }
        }
    }
    return bestPart;
}
} // namespace engine
