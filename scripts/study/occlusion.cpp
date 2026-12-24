// Reuse the offline triangle BVH, never shipped to the phone.
#include "render.cpp"

extern "C" void bake(const Vertex* vertices, int count, const int* indices,
                     int faces, float* occlusion) {
    BVH bvh;
    for (int i=0; i<faces; ++i) {
        V a=vertices[indices[3*i]].p, b=vertices[indices[3*i+1]].p, c=vertices[indices[3*i+2]].p;
        bvh.tris.push_back({a,b-a,c-a,(a+b+c)*(1.f/3)});
    }
    bvh.build(0,faces);
    #pragma omp parallel for schedule(dynamic, 64)
    for (int i=0; i<count; ++i) {
        V n=vertices[i].n;
        V u=norm(cross(n,fabsf(n.z)<.95f ? V{0,0,1} : V{0,1,0}));
        V v=cross(n,u);
        float total=0;
        constexpr int samples=48;
        for(int j=0; j<samples; ++j) {
            float r2=(j+.5f)/samples, a=j*2.39996323f;
            V dir=n*sqrtf(1-r2)+(u*cosf(a)+v*sinf(a))*sqrtf(r2);
            float distance=bvh.trace<false>(vertices[i].p+n*.075f,dir,22.f);
            total+=sq(1-distance/22.f);
        }
        occlusion[i]=1-.85f*total/samples;
    }
}
