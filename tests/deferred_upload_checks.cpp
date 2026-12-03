#include "offscreen_car_audit.h"
#include <iostream>

int main() {
    try {
        Device device;
        gt2view::VkContext context(device.existing);
        gt2view::VkSceneRenderer renderer(context,{32,32},VK_FORMAT_R8G8B8A8_UNORM);
        renderer.SetVerticesForAudit(0,std::vector<gt2view::SceneVertex>(40000));
        for(unsigned frame=0;frame<4;++frame){
            renderer.BeginFrameUploads();
            renderer.SetVerticesForAudit(880000,std::vector<gt2view::SceneVertex>(6));
            renderer.Draw({}, {}, 0);
            renderer.WaitFrame();
            // Reuse the same queue slots for small non-vertex buffers next frame.
            renderer.BeginFrameUploads();
            renderer.SetNativeModelMaterials(0,std::vector<gt2view::NativeModelMaterial>(2));
            renderer.Draw({}, {}, 0);
            renderer.WaitFrame();
        }
        std::cout << "deferred vertex/material queue reuse passed\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
