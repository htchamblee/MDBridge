// `mdbridge` (console: the command line, `mdbridge gui` and `mdbridge rnado`) and, on Windows,
// `mdbridge-gui` (no console window: the interface, RNAdo since milestone 9 wave R; the one launcher
// since milestone 9 D15, which removed `rnado-gui`).
#include "cli.hpp"
#include "mdbridge/render/panels/vulkan_stage.hpp"

int main(int argc, char** argv) {
    // The structure view's 3D layer (figures, video frames, previews) on the GPU when Vulkan can run
    // here, else the built-in software renderer (render/panels/vulkan_stage.hpp). The device opens
    // on first use only, and is released when main returns, before static destruction.
    const auto gpu = mdbridge::render::panels::installGpuStageRenderers();
#if defined(MDBRIDGE_GUI_ENTRY)
    return mdbridge::app::guiEntryMain(argc, argv);
#else
    return mdbridge::app::cliMain(argc, argv);
#endif
}
