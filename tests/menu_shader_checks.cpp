#include "gt2view/menu_shader.h"
#include <array>
#include <stdexcept>
#include <iostream>

int main() {
    using namespace gt2view;
    try {
        // MenuView batches an HD background with indexed icons and solid quads.
        const std::array batch{kTextured | kExternalTexture,
            kTextured | kHdUi | kSmoothUi, kTextured | kReconstructedUi, 0u};
        for (auto flags : batch)
            if (!SupportsMenuShader(flags)) throw std::runtime_error("mixed HD menu batch fell back to general shader");
        for (auto flags : {kTextured | kExternalTexture | kModelNative,
                           kTextured | kExternalTexture | kGeneratedMipTexture,
                           kTextured | kExternalTexture | kModelBlend,
                           kTextured | kCarPaint, kTextured | kMirrorTexture})
            if (SupportsMenuShader(flags)) throw std::runtime_error("model material admitted to menu shader");
        std::cout << "menu shader checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
