#include "offscreen_car_audit.h"
#include "gt2export/car_mesh.h"
#include "gt2export/png_writer.h"
#include "gt2vfs/gtfs.h"
#include <filesystem>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    try {
        if (argc < 3) throw std::runtime_error("stock car coverage audit disc output [car ids ...]");
        gt2::DiscImage disc(argv[1]);
        gt2::GtfsVolume volume(disc);
        const std::filesystem::path output = argv[2];
        std::filesystem::create_directories(output);
        Device device;
        gt2view::VkContext context(device.existing);
        constexpr uint32_t size = 512;
        gt2view::VkSceneRenderer renderer(context, {size,size}, VK_FORMAT_R8G8B8A8_UNORM);
        renderer.CreateStereoTarget({size,size}, VK_FORMAT_R8G8B8A8_UNORM, true);
        renderer.clearColor[0] = renderer.clearColor[2] = 1;
        renderer.clearColor[1] = 0;
        std::ofstream report(output / "coverage.csv");
        report << "model,angle,interior_pixels,lost_pixels\n";
        const int shardCount = std::getenv("GT2_AUDIT_SHARDS") ? std::atoi(std::getenv("GT2_AUDIT_SHARDS")) : 1;
        const int shard = std::getenv("GT2_AUDIT_SHARD") ? std::atoi(std::getenv("GT2_AUDIT_SHARD")) : 0;
        if (shardCount < 1 || shard < 0 || shard >= shardCount) throw std::runtime_error("invalid shard");
        size_t models = 0, failed = 0, index = 0;
        for (const auto& file : volume.Files()) {
            if (!file.path.starts_with("carobj/") || file.path.find(".cdo") == std::string::npos) continue;
            const auto id = file.path.substr(7, file.path.find(".cdo")-7);
            bool selected = argc == 3;
            for (int a = 3; a < argc; ++a) selected |= id == argv[a];
            if (!selected) continue;
            if (index++ % size_t(shardCount) != size_t(shard)) continue;
            const auto model = gt2::ParseCarModel(volume.Read(file));
            if (model.lods.empty()) throw std::runtime_error("no LOD: " + id);
            const auto offsets = gt2::CarDecalOutsets(model.lods.front());
            gt2::CarMeshOptions options;
            options.wheels = false;
            options.reverseDrawOrder = true;
            options.surfaceOutset = true;
            std::array<std::vector<gt2view::SceneVertex>,2> meshes;
            for (size_t pass = 0; pass < 2; ++pass) {
                options.polygonOffsets = pass ? &offsets : nullptr;
                for (const auto& v : gt2::BuildCarMesh(model, options)) {
                    gt2view::SceneVertex vertex{};
                    std::copy_n(v.pos, 3, vertex.pos);
                    vertex.color[1] = 1;
                    vertex.flags = (v.cullBack ? gt2view::kCullBack : 0u) | gt2view::kCarNear | (uint32_t(v.nearTier)<<gt2view::kNearTierShift) | (v.decalNear?gt2view::kStockDecalNear:0u);
                    meshes[pass].push_back(vertex);
                }
            }
            bool modelFailed = false;
            size_t totalInterior = 0;
            for(size_t i=0;i<meshes[0].size();++i)
                for(size_t axis=0;axis<3;++axis)
                    if(meshes[0][i].pos[axis] != meshes[1][i].pos[axis]) modelFailed = true;
            for (int angle = 0; angle < 360; angle += 45) {
                const float radians = float(angle)*3.14159265f/180.f;
                const auto vp = View({-3.0f*std::sin(radians),1.5f,3.0f*std::cos(radians)},float(angle),-12);
                gt2view::StereoViews views;
                for (int eye = 0; eye < 2; ++eye) std::copy(vp.begin(), vp.end(), views.worldVP[eye]);
                renderer.SetStereoViews(views);
                gt2view::DrawItem item;
                item.space = gt2view::kSpaceWorld;
                item.mvp[0] = item.mvp[5] = item.mvp[10] = item.mvp[15] = 1;
                std::array<std::vector<uint8_t>,2> images;
                for (size_t pass = 0; pass < 2; ++pass) {
                    renderer.SetVertices(0, meshes[pass]);
                    item.vertexCount = uint32_t(meshes[pass].size());
                    images[pass] = renderer.CaptureStereoForAudit({item},1);
                }
                const auto green = [&](size_t pass, size_t p) {
                    return images[pass][p*4+1] > 200 && images[pass][p*4] < 30 && images[pass][p*4+2] < 30;
                };
                size_t interior = 0, lost = 0;
                for (size_t y = 1; y+1 < size; ++y) for (size_t x = 1; x+1 < size; ++x) {
                    const size_t p = y*size+x;
                    // Ignore silhouette movement and subpixel rasterization at existing edges.
                    if (!green(0,p) || !green(0,p-1) || !green(0,p+1) || !green(0,p-size) || !green(0,p+size)) continue;
                    ++interior;
                    if (!green(1,p)) ++lost;
                }
                report << id << ',' << angle << ',' << interior << ',' << lost << '\n';
                totalInterior += interior;
                if (lost > 4) modelFailed = true;
                if (lost > 4 || argc > 3) {
                    for (size_t pass = 0; pass < 2; ++pass)
                        gt2::WritePngRgba((output/(id+"-"+std::to_string(angle)+(pass?"-actual.png":"-reference.png"))).string(),size,size,
                            std::span<const uint8_t>(images[pass].data(),size*size*4));
                }
            }
            // Flat logo/helper models have no surface coverage when viewed edge-on.
            modelFailed |= totalInterior < 100;
            ++models;
            failed += modelFailed;
            if (modelFailed || models%50 == 0) std::cout << id << " models=" << models << " failed=" << failed << std::endl;
        }
        std::cout << "models=" << models << " failed=" << failed << std::endl;
        return models && !failed ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 2;
    }
}
