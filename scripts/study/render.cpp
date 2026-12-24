// Camera-space orthographic rasterizer, triangle BVH and studio shader for render.py.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
using std::min;
using std::max;

namespace {
struct V {
    float x, y, z;
    V operator+(V b) const { return {x+b.x, y+b.y, z+b.z}; }
    V operator-(V b) const { return {x-b.x, y-b.y, z-b.z}; }
    V operator*(V b) const { return {x*b.x, y*b.y, z*b.z}; }
    V operator*(float b) const { return {x*b, y*b, z*b}; }
    float axis(int i) const { return i==0 ? x : i==1 ? y : z; }
};
float dot(V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V cross(V a,V b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
V norm(V a) { return a*(1.f/sqrtf(max(dot(a,a), 1.e-30f))); }
V low(V a,V b) { return {min(a.x,b.x),min(a.y,b.y),min(a.z,b.z)}; }
V high(V a,V b) { return {max(a.x,b.x),max(a.y,b.y),max(a.z,b.z)}; }
float sat(float a) { return min(1.f,max(a,0.f)); }
float sq(float a) { return a*a; }
constexpr V white{1,1,1};
struct Vertex { V p,n; };
struct Face { int a,b,c,material; };
struct Material { V base; float metal,rough; V emission; };
struct Tri { V a,e,f,center; };
struct Box {
    V lo{1e20f,1e20f,1e20f}, hi{-1e20f,-1e20f,-1e20f};
    int start=0,count=0,right=0,axis=0;
    void add(V p) { lo=low(lo,p); hi=high(hi,p); }
    bool intersects(V origin, V inv, float limit) const {
        V a=(lo-origin)*inv, b=(hi-origin)*inv, near=low(a,b), far=high(a,b);
        return max(max(0.f,near.x),max(near.y,near.z)) <= min(min(limit,far.x),min(far.y,far.z));
    }
};

struct BVH {
    std::vector<Tri> tris;
    std::vector<Box> boxes;
    int build(int begin,int end,int depth=0) {
        int idx=boxes.size();
        boxes.emplace_back();
        Box box, centers;
        for(int i=begin;i<end;i++) {
            auto &t=tris[i];
            box.add(t.a); box.add(t.a+t.e); box.add(t.a+t.f); centers.add(t.center);
        }
        if(end-begin<=5 || depth>=48) {
            box.start=begin; box.count=end-begin;
        } else {
            V d=centers.hi-centers.lo;
            int axis=box.axis=d.x>d.y ? (d.x>d.z?0:2) : (d.y>d.z?1:2);
            float split=(centers.hi+centers.lo).axis(axis)*.5f;
            int mid=std::partition(tris.begin()+begin,tris.begin()+end,[&](const Tri &t){
                return t.center.axis(axis)<split;
            })-tris.begin();
            if(mid==begin || mid==end) mid=(begin+end)/2;
            build(begin,mid,depth+1);
            box.right=build(mid,end,depth+1);
        }
        boxes[idx]=box;
        return idx;
    }
    // Any hit for light visibility, closest hit for distance-weighted occlusion.
    template<bool any> float trace(V o,V dir,float limit) const {
        auto reciprocal=[](float f){return f==0.f ? 1e30f : 1.f/f;};
        V inv{reciprocal(dir.x),reciprocal(dir.y),reciprocal(dir.z)};
        int todo[52]={0}, size=1;
        while(size) {
            int k=todo[--size];
            auto &box=boxes[k];
            if(!box.intersects(o,inv,limit)) continue;
            if(!box.count) {
                bool reverse=dir.axis(box.axis)<0;
                todo[size++]=reverse ? k+1 : box.right;
                todo[size++]=reverse ? box.right : k+1;
                continue;
            }
            for(int j=box.start;j<box.start+box.count;j++) {
                auto &tri=tris[j];
                V p=cross(dir,tri.f), s=o-tri.a;
                float det=dot(tri.e,p);
                if(fabsf(det)<1.e-16f) continue;
                float id=1.f/det, u=dot(s,p)*id;
                if(u<0 || u>1) continue;
                V q=cross(s,tri.e);
                float v=dot(dir,q)*id;
                if(v<0 || u+v>1) continue;
                float t=dot(tri.f,q)*id;
                if(t>1.e-7f && t<limit) {
                    if(any) return 0;
                    limit=t;
                }
            }
        }
        return limit;
    }
};

struct Pixel { float z=-1e20f; V n{}; int mat=-1; float ao=0,light=0; };
struct Film {
    int w,h;
    float pitch;
    std::vector<Pixel> pixels;
    V project(V p) const { return {p.x/pitch+(w-1)*.5f,(h-1)*.5f-p.y/pitch,p.z}; }
    V world(int x,int y,float z) const { return {(x-(w-1)*.5f)*pitch,((h-1)*.5f-y)*pitch,z}; }
    void draw(Vertex a,Vertex b,Vertex c,int mat) {
        V p=project(a.p), q=project(b.p), r=project(c.p);
        V lo=low(p,low(q,r)), hi=high(p,high(q,r));
        int x0=max(0,(int)ceilf(lo.x)), x1=min(w-1,(int)floorf(hi.x));
        int y0=max(0,(int)ceilf(lo.y)), y1=min(h-1,(int)floorf(hi.y));
        if(x0>x1 || y0>y1) return;
        V e=q-p,f=r-p;
        double det=double(e.x)*f.y-double(e.y)*f.x;
        if(fabs(det)<1e-12) return;
        double ux=f.y/det,uy=-f.x/det,vx=-e.y/det,vy=e.x/det;
        for(int y=y0;y<=y1;y++) for(int x=x0;x<=x1;x++) {
            float u=(x-p.x)*ux+(y-p.y)*uy, v=(x-p.x)*vx+(y-p.y)*vy;
            if(u<-.000001f || v<-.000001f || u+v>1.000001f) continue;
            Pixel &hit=pixels[y*w+x];
            float z=p.z+e.z*u+f.z*v;
            if(z<=hit.z) continue;
            V n=norm(a.n*(1-u-v)+b.n*u+c.n*v);
            if(dot(n,n)<.5f) n=norm(cross(b.p-a.p,c.p-a.p));
            hit.z=z; hit.n=n.z<0 ? n*(-1) : n; hit.mat=mat;
        }
    }
};

float random01(uint32_t i) {
    i^=i>>16; i*=0x7feb352d; i^=i>>15; i*=0x846ca68b; i^=i>>16;
    return (i>>8)*(1.f/16777216.f);
}
const V key=norm({-.68f,.86f,.74f});
const V side=norm(cross({0,1,0},key)), vertical=cross(key,side);

void visibility(Film &film,const BVH &tree,int samples,float radius) {
    // A golden-angle disk, rotated per pixel but fixed between frames.
    std::vector<V> disk;
    for(int i=0;i<samples;i++) {
        float r=sqrtf((i+.5f)/samples), a=i*2.39996323f;
        disk.push_back({r*cosf(a),r*sinf(a),sqrtf(1-r*r)});
    }
    #pragma omp parallel for schedule(dynamic, 2)
    for(int y=0;y<film.h;y++) for(int x=0;x<film.w;x++) {
        int k=y*film.w+x;
        Pixel &p=film.pixels[k];
        if(p.mat<0) continue;
        V n=p.n, tangent=norm(cross(fabsf(n.y)<.95f? V{0,1,0} : V{1,0,0},n));
        V bitangent=cross(n,tangent);
        V o=film.world(x,y,p.z)+n*max(.000002f,film.pitch*.042f);
        float angle=random01(k)*6.2831853f, c=cosf(angle),s=sinf(angle);
        float ao=0,light=0;
        for(V d:disk) {
            float u=c*d.x-s*d.y, v=s*d.x+c*d.y;
            V ray=tangent*u+bitangent*v+n*d.z;
            float t=tree.trace<false>(o,ray,radius)/radius;
            ao+=t*(2-t);
            V l=key+side*(.38f*u)+vertical*(.30f*v);
            float cosine=dot(n,l);
            if(cosine>0 && tree.trace<true>(o,l,1e6f)>0) light+=cosine;
        }
        p.ao=ao/samples; p.light=light/samples;
    }
}

// Rectangular studio softboxes in the reflected direction. Widen edges and
// conserve approximate projected energy as microsurface roughness increases.
struct Card {
    V front,right,up,color;
    float w,h;
    Card(V dir,float width,float height,V rgb): front(norm(dir)),color(rgb),w(width),h(height) {
        right=norm(cross({0,1,0},front)); up=cross(front,right);
    }
    V eval(V pos,V r,float blur) const {
        float z=dot(r,front);
        if(z<=0) return {};
        // Ray-plane intersection gives a gradual sweep across flat machined faces.
        V hit=pos+r*((1-dot(pos,front))/z);
        float u=fabsf(dot(hit,right)), v=fabsf(dot(hit,up));
        auto edge=[blur](float x,float width){
            float a=sat(.5f+(width-x)/blur);
            return a*a*(3-2*a)*min(1.f,2*width/blur);
        };
        return color*(edge(u,w)*edge(v,h));
    }
};
const Card cards[]={
    {key,.52f,.68f,{3.8f,3.45f,3.08f}},
    {{-.95f,.06f,-.38f},.18f,1.45f,{2.8f,3.25f,3.85f}},
    {{.85f,.15f,.53f},.22f,1.35f,{1.8f,2.18f,2.60f}},
    {{.60f,.46f,-.90f},.38f,1.1f,{3.8f,4.3f,5.1f}},
    {{.03f,.87f,-.39f},1.55f,.28f,{1.8f,1.90f,2.1f}},
    {{.0f,-.88f,.28f},1.4f,.18f,{1.05f,.98f,.89f}}
};

V shade(V pos,V n,Material m,float ao,float light) {
    float r=max(.045f,m.rough), fresnel=powf(1-n.z,5.f)*(1-.65f*r);
    V f0=m.base*m.metal+white*(.04f*(1-m.metal));
    V f=f0+(white-f0)*fresnel;
    V reflection=n*(2*n.z)-V{0,0,1};
    float sky=.5f+.5f*reflection.y;
    float fill=sat(.5f+.5f*n.y), rim=sat(dot(n,{.67f,.61f,-.43f}));
    float shadow=sat((light+.07f)/(sat(dot(n,key))+.07f));
    float occ=.055f+.945f*powf(ao,1.65f);
    V diffuse=V{.24f,.28f,.36f}*(.56f+fill*.94f)+V{.51f,.69f,.94f}*rim;
    V env=V{.066f,.081f,.113f}*(.52f+1.4f*sky)+white*(.015f+.12f*r);
    float blur=.045f+1.75f*r*r;
    for(int i=0;i<6;i++) {
        V card=cards[i].eval(pos,reflection,blur);
        env=env+card*((i==0 ? .08f+.92f*shadow : 1.f)*(1-.60f*r));
    }
    // Broad key spill prevents front-facing machined flats going mirror-black.
    V keyTint{1.0f,.935f,.84f};
    float falloff=1.f/max(.5f,1.f-.95f*dot(pos,key));
    light*=falloff;
    env=env+keyTint*(light*(.22f+.5f*r))+V{.33f,.45f,.64f}*rim;
    diffuse=diffuse*occ+keyTint*(light*1.32f*(.40f+.60f*ao));
    V spec=env*f*occ;
    return diffuse*m.base*(1-m.metal)+spec+m.emission;
}

unsigned char encode(float c,float noise) {
    // Filmic shoulder followed by an approximate sRGB transfer.
    c=max(0.f,c);
    float mapped=sat(c*(2.51f*c+.03f)/(c*(2.43f*c+.59f)+.14f));
    return (unsigned char)min(255.f,powf(mapped,1/2.2f)*255+noise);
}

void resolve(const Film &film,const Material *mats,unsigned char *out,int samples,float exposure) {
    int w=film.w,h=film.h;
    int radius=samples>=48?1:samples>=12?2:3;
    #pragma omp parallel for schedule(dynamic, 8)
    for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
        int k=y*w+x;
        auto &p=film.pixels[k];
        float noise=random01(k+9301);
        unsigned char *rgb=out+3*k;
        if(p.mat<0) {
            float glow=expf(-3.2f*(sq((x-.47f*w)/w)+sq((y-.35f*h)/h)));
            rgb[0]=9+14*glow+noise; rgb[1]=12+17*glow+noise; rgb[2]=18+22*glow+noise;
            continue;
        }
        // Filter visibility only, rejecting creases and foreground silhouettes.
        float sum=0,ao=0,light=0;
        for(int j=max(0,y-radius);j<=min(h-1,y+radius);j++)
        for(int i=max(0,x-radius);i<=min(w-1,x+radius);i++) {
            auto &q=film.pixels[j*w+i];
            if(q.mat!=p.mat) continue;
            V delta{float(i-x),float(y-j),(q.z-p.z)/film.pitch};
            float weight=1/(1+.35f*(sq(delta.x)+sq(delta.y))+12*sq(dot(delta,p.n))
                            +80*max(0.f,1-dot(p.n,q.n)));
            sum+=weight; ao+=weight*q.ao; light+=weight*q.light;
        }
        V pos=film.world(x,y,p.z)*(.36f/(film.pitch*h));
        V c=shade(pos,p.n,mats[p.mat],sat(ao/sum),light/sum)*exposure;
        rgb[0]=encode(c.x,noise); rgb[1]=encode(c.y,noise); rgb[2]=encode(c.z,noise);
    }
}
} // namespace

extern "C" void render(Vertex *verts,const Face *faces,const Material *mats,unsigned char *out,
                       int nv,int nf,int w,int h,int samples,float height,float aoRadius,float exposure) {
    Film film{w,h,height/h,std::vector<Pixel>(size_t(w)*h)};
    BVH tree;
    tree.tris.reserve(nf);
    for(int i=0;i<nv;i++) verts[i].n=norm(verts[i].n);
    for(int i=0;i<nf;i++) {
        Face face=faces[i];
        Vertex a=verts[face.a],b=verts[face.b],c=verts[face.c];
        film.draw(a,b,c,face.material);
        tree.tris.push_back({a.p,b.p-a.p,c.p-a.p,(a.p+b.p+c.p)*(1.f/3)});
    }
    tree.build(0,nf);
    visibility(film,tree,samples,aoRadius);
    resolve(film,mats,out,samples,exposure);
}
