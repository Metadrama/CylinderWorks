#define CGLTF_IMPLEMENTATION
#include "engine/core/cgltf.h"
#include "engine/core/gltf_model.h"
#include "engine/core/log.h"

#include <algorithm>
#include <cstring>
#include <memory>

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
uniform int uTier;
out vec4 fragColor;

vec4 gas(float facing) {
    float strength = abs(uGas.y);
    float swirl = .5;
    if (uTier == 0) {
        vec3 q = vLocal*34.0;
        swirl += .27*sin(q.y+sin(q.x+uCycle.x*9.0)) + .21*sin(q.z*2.0+q.x-q.y+uCycle.x*5.0);
    }
    if (uGas.x < 1.5) {
        float hot = smoothstep(570.,1600.,uCycle.y);
        vec3 charge = mix(vec3(.13,.68,1.),vec3(1.,.55,.19),hot);
        return vec4(charge, strength*(.65+.45*swirl));
    }
    if (uGas.x < 2.5) return vec4(.82,.96,1.,.75+.25*strength);
    if (uGas.x < 4.5) {
        float center = smoothstep(.0,.97,facing*.78+swirl*.66);
        float edge = smoothstep(.03,.6,facing + .54*swirl);
        vec3 c = mix(vec3(1.,.23,.025),vec3(1.,.98,.72),center*sqrt(strength));
        return vec4(c,edge*sqrt(strength)*(.45+.55*center));
    }
    bool inlet = uGas.x < 5.5;
    float along = max(abs(vLocal.z)-.15,0.) + max(2.22-vLocal.y,0.) * -1.;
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
    // Soften the cavern beneath the cylinder without baking piston shadows in place.
    float wall = 1.-smoothstep(.285,.32,length(vLocal.xz));
    wall *= smoothstep(.84,.96,vLocal.y)*(1.-smoothstep(2.04,2.11,vLocal.y));
    ao *= 1.-.21*wall;
    vec3 color = uColor*(vec3(.07,.10,.16)+.17*sky+.82*key)*ao;
    if (uTier<2) {
        color *= 1.-.48*metal;
        vec3 r = reflect(-v,n);
        float rim = max(dot(n,normalize(vec3(.77,.45,-.6))),0.);
        float spec = pow(max(dot(n,normalize(v+light)),0.),mix(115.,11.,rough));
        float fresnel = pow(1.-min(1.,facing),4.);
        vec3 tint = mix(vec3(1.),uColor,metal);
        color += ao*(tint*(.96*spec+.46*rim*rim)+vec3(.18,.23,.31)*fresnel);
        if (uTier==0) {
            // Two long studio reflections, softened by material roughness.
            float band = abs(abs(r.x+.17*r.z)-.65);
            float strip = (1.-smoothstep(.04,.1+rough*.7,band))*(1.-rough);
            color += ao*tint*metal*(.92*strip+.51*smoothstep(.56,.97,r.y));
        }
    }
    if (uCycle.z>0.) {
        vec3 d=vLocal-vec3(0.,2.,0.);
        color += vec3(1.,.27,.04)*uCycle.z/(1.+dot(d,d)*68.);
    }
    // The electrode gap is only 0.8 mm. Let it illuminate the plug recess
    // independently of heat release, including a flooded misfire.
    if (uCycle.w>0.) {
        vec3 d=vLocal-vec3(-.178,2.15587,0.);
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
} // namespace

bool GltfModel::Load(const void* data, size_t size) {
    cgltf_options options{};
    cgltf_data* raw=nullptr;
    if (!data || cgltf_parse(&options,data,size,&raw)!=cgltf_result_success) return false;
    std::unique_ptr<cgltf_data,decltype(&cgltf_free)> doc(raw,cgltf_free);
    if (cgltf_load_buffers(&options,raw,nullptr)!=cgltf_result_success ||
        cgltf_validate(raw)!=cgltf_result_success || raw->animations_count!=0) return false;
    Destroy();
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
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::array<bool,JointCount> seen{};
    for (size_t i=0; i<raw->meshes_count; ++i) {
        const auto& mesh=raw->meshes[i];
        int key=0;
        while (key<JointCount && mesh.name && std::strcmp(mesh.name,kBinding[key].name)!=0) ++key;
        if (!mesh.name || key==JointCount || mesh.primitives_count!=1 ||
            !ReadBatch(mesh.primitives[0],vertices,indices)) {
            ENGINE_LOGE("Cutaway","Invalid mesh %zu",i);
            Destroy();
            return false;
        }
        seen[key]=true;
        auto& b=meshes_.emplace_back();
        b.joint=key;
        b.count=static_cast<GLsizei>(indices.size());
        const auto& pbr=mesh.primitives[0].material->pbr_metallic_roughness;
        std::copy_n(pbr.base_color_factor,3,b.albedo);
        b.metal=pbr.metallic_factor;
        b.rough=pbr.roughness_factor;
        glGenVertexArrays(1,&b.vao);
        glBindVertexArray(b.vao);
        glGenBuffers(1,&b.vbo);
        glBindBuffer(GL_ARRAY_BUFFER,b.vbo);
        glBufferData(GL_ARRAY_BUFFER,vertices.size()*sizeof(Vertex),vertices.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,normal)));
        glVertexAttribPointer(2,1,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<void*>(offsetof(Vertex,ao)));
        for (int k=0; k<3; ++k) glEnableVertexAttribArray(k);
        glGenBuffers(1,&b.ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,b.ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,indices.size()*sizeof(uint32_t),indices.data(),GL_STATIC_DRAW);
        glBindVertexArray(0);
    }
    if (std::find(seen.begin(),seen.end(),false)!=seen.end()) {
        Destroy();
        return false;
    }
    // All opaque geometry first; gas overlays use depth testing without depth writes.
    std::stable_sort(meshes_.begin(),meshes_.end(),[](const Batch& a,const Batch& b){return a.joint<b.joint;});
    return true;
}

void GltfModel::Destroy() {
    for (auto& b:meshes_) {
        glDeleteVertexArrays(1,&b.vao);
        glDeleteBuffers(1,&b.vbo);
        glDeleteBuffers(1,&b.ebo);
    }
    meshes_.clear();
    shader_.Destroy();
}

void GltfModel::Draw(const Mat4& vp, const Vec3& offset, const Vec3& camera,
                     const Mechanism& pose, unsigned visible, int quality, float phase, float temperature) {
    if (meshes_.empty()) return;
    glUseProgram(shader_.Id());
    glUniformMatrix4fv(vp_,1,GL_FALSE,vp.Ptr());
    glUniform3f(offset_,offset.x,offset.y,offset.z);
    const Vec3 eye = camera-offset;
    glUniform3f(eye_,eye.x,eye.y,eye.z);
    glUniform4f(cycle_,phase,temperature,pose[Flame].strength,pose[Spark].strength);
    glUniform1i(tier_,quality);
    glUniform2f(gas_,0,0);
    bool blending=false;
    for (const auto& b:meshes_) {
        const auto& joint=pose[b.joint];
        if (!(visible & (1u<<kBinding[b.joint].control)) || std::abs(joint.strength)<1e-5f) continue;
        if (b.joint>=Charge) {
            if (!blending) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
                glDepthMask(GL_FALSE);
                glEnable(GL_CULL_FACE);
                glCullFace(GL_BACK);
                blending=true;
            }
            glUniform2f(gas_,float(b.joint-Charge+1),joint.strength);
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
} // namespace engine
