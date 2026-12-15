#include "gt2view/vk_scene_renderer.h"
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <cstring>

namespace gt2view {
// Private benchmark captures contain game assets; write only to the user's chosen path.
// Version 10 adds mirror-view flags and bounded dynamic storage.
// Version 9 also replays the three per-frame native reflection views.
// Version 8 preserves native car attributes, materials and lighting.
// Version 7 appends compact course source images; version 6 appends course lighting for reproducible offscreen stereo checks.
// Version 5 adds course coverage and draw state; earlier versions remain readable.
static_assert(sizeof(SceneVertex) == 48 && sizeof(DrawItem) == 148 && offsetof(DrawItem,cabinDepth)==112 && offsetof(DrawItem,softParticle)==116);
void VkSceneRenderer::SaveCapture(const std::string& path, const std::vector<DrawItem>& items, size_t sceneItems) {
    WaitFrame();
    FlushFrameUploads();
    uint32_t vertices = 0;
    for (const auto& item : items) {
        if (uint64_t(item.firstVertex) + item.vertexCount > kMaxVertices) throw std::runtime_error("capture: invalid draw range");
        vertices = std::max(vertices, item.firstVertex + item.vertexCount);
    }
    for(const auto& face:nativeEnvironmentFaces_)for(const auto& item:face){
        if(uint64_t(item.firstVertex)+item.vertexCount>kMaxVertices)throw std::runtime_error("capture: invalid environment range");
        vertices=std::max(vertices,item.firstVertex+item.vertexCount);
    }
    std::ofstream out(path, std::ios::binary);
    const uint32_t header[] = {0x43543247, 10, vertices, kVramWidth * kVramRows, uint32_t(externalBuffer_.size/4), uint32_t(items.size()), uint32_t(sceneItems)};
    auto write = [&](const void* data, size_t bytes) { out.write(static_cast<const char*>(data), std::streamsize(bytes)); };
    write(header, sizeof(header)); write(clearColor, sizeof(clearColor));
    // Captures store portable external-texture addresses, never atlas offsets
    // belonging to this renderer instance. Replay can promote them again.
    // The arena itself is packed; a capture keeps the dense virtual range, so fill the gaps with zeros.
    std::vector<SceneVertex> dense(vertices);
    for (const auto& [first, run] : vertexRuns_)
        if (first < vertices) {
            const uint32_t end = std::min(run.end, vertices);
            std::copy_n(static_cast<const SceneVertex*>(vertexBuffer_.mapped) + run.physical,
                        size_t(end - first), dense.data() + first);
        }
    const uint32_t prefix=std::min(vertices,kModelSetVertexBase);
    write(dense.data(), size_t(prefix) * sizeof(SceneVertex));
    std::vector<SceneVertex> models(dense.begin() + prefix, dense.end());
    for (auto& vertex:models) if (vertex.flags & kModelAtlasTexture) {
        uint32_t source=0;
        if (!modelAtlas_.Source(vertex.page,source)) throw std::runtime_error("capture: missing model atlas source");
        vertex.page=source;vertex.flags&=~kModelAtlasTexture;
    }
    write(models.data(), models.size()*sizeof(SceneVertex));
    write(textureBuffer_.mapped, size_t(header[3]) * sizeof(uint32_t));
    write(externalBuffer_.mapped, size_t(header[4]) * sizeof(uint32_t));
    write(items.data(), items.size() * sizeof(DrawItem));
    write(static_cast<const char*>(nativeEnvironmentViews_.mapped)+3*64+16+sizeof(NativeSceneLighting),48);
    const uint32_t compactCount=uint32_t(compactCourseImages_.size());write(&compactCount,4);
    for(const auto& [base,img]:compactCourseImages_){const uint32_t info[3]={base,img.width,img.height};write(info,sizeof(info));write(img.rgba.data(),img.rgba.size()*4);}
    const uint32_t nativeSizes[]{uint32_t(nativeVertexBuffer_.size),uint32_t(nativeMaterialBuffer_.size),uint32_t(nativeEnvironmentViews_.size)};
    write(nativeSizes,sizeof(nativeSizes));write(nativeVertexBuffer_.mapped,nativeSizes[0]);
    write(nativeMaterialBuffer_.mapped,nativeSizes[1]);write(nativeEnvironmentViews_.mapped,nativeSizes[2]);
    for(const auto& face:nativeEnvironmentFaces_){const uint32_t count=uint32_t(face.size());write(&count,4);write(face.data(),face.size()*sizeof(DrawItem));}
    if (!out) throw std::runtime_error("cannot write render capture: " + path);
}
void VkSceneRenderer::LoadCapture(const std::string& path, std::vector<DrawItem>& items, size_t& sceneItems) {
    WaitFrame();
    FlushFrameUploads();
    std::ifstream in(path, std::ios::binary);
    auto read = [&](void* data, size_t bytes) {
        if (!in.read(static_cast<char*>(data), std::streamsize(bytes))) throw std::runtime_error("truncated render capture: " + path);
    };
    uint32_t h[7]{}; read(h, sizeof(h));
    if (h[0] != 0x43543247 || (h[1] < 1 || h[1] > 10) || h[2] > kMaxVertices || (h[3] > kVramWidth * kVramRows || h[3] < kVramWidth * 2048) ||
        (h[1]>=10 ? (!h[4] || h[4]>kExternalTexels) : (h[4] != kExternalTexels && h[4] != kVrHandTexelBase)) || h[5] > 100000 || h[6] > h[5]) throw std::runtime_error("invalid render capture header");
    // The release branch also used v5, with 44-byte vertices and a mirror flag.
    const bool releaseV5=h[1]==5 && std::filesystem::file_size(path)==40ull+uint64_t(h[2])*44+uint64_t(h[3])*4+uint64_t(h[4])*4+uint64_t(h[5])*140;
    auto readItem=[&](DrawItem& item){
        const size_t bytes=h[1]==1?112:h[1]==2?116:h[1]==3?120:h[1]==4?136:releaseV5?136:h[1]<10?144:sizeof(DrawItem);
        read(&item,bytes);if(releaseV5)read(&item.mirrorView,4);
    };
    read(clearColor, sizeof(clearColor));
    std::vector<SceneVertex> vertices(h[2]); for(auto& vertex:vertices)read(&vertex,(h[1]<5 || releaseV5)?44:sizeof(SceneVertex));
    std::vector<uint32_t> textureWords(h[3]);
    read(textureWords.data(), textureWords.size() * sizeof(uint32_t));
    std::memcpy(textureBuffer_.mapped, textureWords.data(), textureWords.size() * sizeof(uint32_t));
    // Keep CPU palette decoding consistent with the restored GPU contents.
    // Older captures can contain fewer rows than the current renderer.
    for (size_t i = 0; i < textureWords.size(); ++i)
        vramShadow_[i] = uint16_t(textureWords[i]);
    EnsureExternalCapacity(h[4]);
    read(externalBuffer_.mapped, size_t(h[4]) * sizeof(uint32_t));
    modelSourcePixels_.clear();modelAtlas_=ModelTextureAtlas{};
    const auto* external=static_cast<const uint32_t*>(externalBuffer_.mapped);
    for (size_t i=kModelSetVertexBase;i<std::min(vertices.size(),size_t(kPaintProbeVertexBase));++i) {
        const auto& vertex=vertices[i];
        if (!(vertex.flags & kExternalTexture) || vertex.page<kModelSetTexelBase) continue;
        const uint64_t count=uint64_t(vertex.clut&65535u)*(vertex.clut>>16);
        if (uint64_t(vertex.page)+count>h[4]) throw std::runtime_error("capture: model texture out of range");
        if (!modelSourcePixels_.count(vertex.page))
            modelSourcePixels_[vertex.page].assign(external+vertex.page,external+vertex.page+size_t(count));
    }
    items.assign(h[5],DrawItem{});
    for(auto& item:items)readItem(item);
    if(h[1]>=6) {
        std::array<std::array<float,4>,3> lighting{};read(lighting.data(),sizeof(lighting));
        SetCourseLighting(lighting[0],lighting[1],lighting[2]);
    } else SetCourseLighting({0,1,0,0},{0,0,0,0},{0,0,0,0});
    if(h[1]>=7) {
        uint32_t count=0;read(&count,4);if(count>10000)throw std::runtime_error("capture: compact texture count");
        for(uint32_t i=0;i<count;++i){uint32_t info[3];read(info,sizeof(info));const uint64_t texels=uint64_t(info[1])*info[2];
            if(!texels || texels>16u*1024*1024 || uint64_t(info[0])+11>h[4])throw std::runtime_error("capture: compact texture bounds");
            std::vector<uint32_t> pixels(size_t(texels),0);read(pixels.data(),pixels.size()*4);UploadCompactCourseTexture(info[0],info[1],info[2],pixels.data());}
    }
    if(h[1]>=8) {
        uint32_t sizes[3]{};read(sizes,sizeof(sizes));
        if(!sizes[0] || sizes[0]%sizeof(NativeModelVertex) || !sizes[1] || sizes[1]%sizeof(NativeModelMaterial) || sizes[2]!=nativeEnvironmentViews_.size)throw std::runtime_error("capture: incompatible native model layout");
        EnsureNativeCapacity(nativeVertexBuffer_,nativeVertexCapacity_,sizes[0]/sizeof(NativeModelVertex),kRaceCarSlots*kModelSetVertexStride,sizeof(NativeModelVertex),16384,10);
        EnsureNativeCapacity(nativeMaterialBuffer_,nativeMaterialCapacity_,sizes[1]/sizeof(NativeModelMaterial),kRaceCarSlots*kNativeMaterialsPerSlot,sizeof(NativeModelMaterial),2048,11);
        read(nativeVertexBuffer_.mapped,sizes[0]);read(nativeMaterialBuffer_.mapped,sizes[1]);read(nativeEnvironmentViews_.mapped,sizes[2]);
    } else std::printf("Capture predates native car materials; not a complete GT4-car workload.\n");
    captureEnvironmentReplay_=false;nativeEnvironmentPending_=false;nativeCameraActive_=false;
    for(auto& face:nativeEnvironmentFaces_)face.clear();
    if(h[1]>=9) {
        for(auto& face:nativeEnvironmentFaces_){
            uint32_t count=0;read(&count,4);if(count>100000)throw std::runtime_error("capture: environment item count");
            face.resize(count);for(auto& item:face)readItem(item);
            for(const auto& item:face)if(uint64_t(item.firstVertex)+item.vertexCount>vertices.size())throw std::runtime_error("capture: environment vertex range");
            captureEnvironmentReplay_|=!face.empty();
        }
        nativeEnvironmentPending_=captureEnvironmentReplay_;
        const auto* enabled=reinterpret_cast<const float*>(static_cast<const char*>(nativeEnvironmentViews_.mapped)+3*64);
        nativeCameraActive_=enabled[0]!=0;
        std::printf("Captured reflection views: %zu / %zu / %zu draws per frame\n",nativeEnvironmentFaces_[0].size(),nativeEnvironmentFaces_[1].size(),nativeEnvironmentFaces_[2].size());
    }
    sceneItems = h[6];
    for (const auto& item : items)
        if (uint64_t(item.firstVertex) + item.vertexCount > vertices.size()) throw std::runtime_error("invalid capture draw range");
    decoded_.Invalidate(0, kVramRows);
    vramKnown_.clear(); // capture loading bypasses the ordinary VRAM upload API
    // Upload only the ranges the draws use: the arena then holds the capture's content, not its virtual span.
    // Dynamic ranges can start at any vertex offset; each draw's own `first` keeps its original triangle alignment.
    for (const auto& item : items) {
        std::vector<SceneVertex> range(vertices.begin() + item.firstVertex,
                                       vertices.begin() + item.firstVertex + item.vertexCount);
        SetVertices(item.firstVertex, range);
    }
    for(const auto& face:nativeEnvironmentFaces_)for(const auto& item:face){
        std::vector<SceneVertex> range(vertices.begin()+item.firstVertex,vertices.begin()+item.firstVertex+item.vertexCount);
        SetVertices(item.firstVertex,range);
    }
}
}
