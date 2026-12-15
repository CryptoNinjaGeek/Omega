// Castle demo entry point. The real logic lives in CastleWindow so the
// same class can be smoke-tested from a unit harness without spinning up
// GLFW/GLAD main loop machinery.

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>

#include "CastleWindow.h"

#include <render/Window.h>
#include <system/System.h>

using omega::render::Window;
using omega::system::OSystem;
using omega::demo::castle::CastleWindow;

int main(int argc, char *argv[]) {
  OSystem::init();

  bool useStencilPortals = false;
  int initialDepth = 2;
  std::string explicitScenePath;
  CastleWindow::Capture capture;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--stencil-portals" || a == "-s") {
      useStencilPortals = true;
    } else if (a == "--fbo-portals") {
      useStencilPortals = false;
    } else if (a == "--scene" && i + 1 < argc) {
      explicitScenePath = argv[++i];
    } else if (a == "--depth" && i + 1 < argc) {
      initialDepth = std::max(1, std::atoi(argv[++i]));
    } else if (a == "--capture" && i + 1 < argc) {
      capture.path = argv[++i];
    } else if (a == "--pose" && i + 1 < argc) {
      // x,y,z,yaw,pitch
      float v[5] = {capture.position.x, capture.position.y,
                    capture.position.z, capture.yaw, capture.pitch};
      std::sscanf(argv[++i], "%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4]);
      capture.position = {v[0], v[1], v[2]};
      capture.yaw = v[3];
      capture.pitch = v[4];
    } else if (a == "--walk" && i + 1 < argc) {
      capture.walkSeconds = static_cast<float>(std::atof(argv[++i]));
    } else if (a == "--help" || a == "-h") {
      std::cout << "Usage: CastleDemo [--stencil-portals|-s] [--fbo-portals] "
                   "[--scene <path>] [--depth N]\n"
                   "       [--capture out.tga [--pose x,y,z,yaw,pitch] "
                   "[--walk seconds]]\n"
                   "--capture renders from the pose (optionally walking "
                   "forward first), saves the frame and quits.\n"
                   "Hotkeys print on startup; press H or F1 in-game.\n";
      return 0;
    }
  }

  auto window = std::make_shared<CastleWindow>(useStencilPortals,
                                               initialDepth,
                                               explicitScenePath);
  Window::setInstance(window);
  if (!capture.path.empty()) {
    window->setCapture(capture);
  }

  while (window->isRuning()) {
    window->process();
    window->clear();
    window->render();
    window->swap();
  }

  return 0;
}
