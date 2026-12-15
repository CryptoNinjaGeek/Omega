#include <geometry/PortalRenderer.h>
#include <geometry/Portal.h>
#include <geometry/PortalSurface.h>
#include <geometry/Scene.h>
#include <render/Camera.h>
#include <render/PortalFramebuffer.h>
#include <render/PortalCamera.h>
#include <render/PortalViewCamera.h>
#include <algorithm>
#include <cmath>
#include <render/Shader.h>
#include <render/Texture.h>
#include <system/Log.h>
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

using namespace omega::geometry;
using namespace omega::render;

PortalRenderer::PortalRenderer() = default;

namespace {

// Screen-space bounds (NDC minX, minY, maxX, maxY) of a portal as `camera`
// sees it. Conservative: if a corner is behind the eye the whole screen.
glm::vec4 portalScreenRect(const Portal& portal, const Camera& camera) {
  const glm::mat4 viewProj = camera.projectionMatrix() * camera.viewMatrix();
  glm::vec3 corners[4];
  portal.getCorners(corners);
  glm::vec2 lo(1.0f), hi(-1.0f);
  for (const auto& corner : corners) {
    const glm::vec4 clip = viewProj * glm::vec4(corner, 1.0f);
    if (clip.w <= 1e-4f) return glm::vec4(-1.0f, -1.0f, 1.0f, 1.0f);
    const glm::vec2 ndc = glm::vec2(clip) / clip.w;
    lo = glm::min(lo, ndc);
    hi = glm::max(hi, ndc);
  }
  return glm::vec4(glm::max(lo, glm::vec2(-1.0f)), glm::min(hi, glm::vec2(1.0f)));
}

// Intersection of two NDC rects; false if empty.
bool intersectRects(const glm::vec4& a, const glm::vec4& b, glm::vec4& out) {
  out = glm::vec4(std::max(a.x, b.x), std::max(a.y, b.y),
                  std::min(a.z, b.z), std::min(a.w, b.w));
  return out.x < out.z && out.y < out.w;
}

// Limit drawing (and clears) to `rect` of a width x height target, with a
// pixel of slack so edges never crack.
void scissorTo(const glm::vec4& rect, int width, int height) {
  const int x0 = std::max(0, static_cast<int>(std::floor((rect.x + 1.0f) * 0.5f * width)) - 1);
  const int y0 = std::max(0, static_cast<int>(std::floor((rect.y + 1.0f) * 0.5f * height)) - 1);
  const int x1 = std::min(width, static_cast<int>(std::ceil((rect.z + 1.0f) * 0.5f * width)) + 1);
  const int y1 = std::min(height, static_cast<int>(std::ceil((rect.w + 1.0f) * 0.5f * height)) + 1);
  glEnable(GL_SCISSOR_TEST);
  glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
}

}  // namespace

std::shared_ptr<Shader> PortalRenderer::ensurePortalShader() {
  if (portalShader_ && portalShader_->isValid()) {
    return portalShader_;
  }

  // Try paths in priority order. The first successful *and valid* load wins.
  // Priority: resource zip (preferred, ships with the app) → disk relative to
  // CWD (dev convenience when running from bin/) → resources/ subdir (older
  // layout still used by some demos).
  //
  // Shader::fromFile always returns a non-null shared_ptr even on failure,
  // so we must check isValid() (which verifies GL_LINK_STATUS) rather than
  // just the pointer.
  static const std::pair<const char *, const char *> kCandidates[] = {
      {":/shaders/portal.vs", ":/shaders/portal.fs"},
      {"portal.vs", "portal.fs"},
      {"resources/shaders/portal.vs", "resources/shaders/portal.fs"},
  };

  for (const auto &[vs, fs] : kCandidates) {
    std::shared_ptr<Shader> candidate;
    try {
      candidate = Shader::fromFile(3, 3, vs, fs);
    } catch (const std::exception &e) {
      OMEGA_LOG_WARN("portal", "Portal shader load threw for {}+{}: {}", vs,
                     fs, e.what());
      continue;
    }
    if (candidate && candidate->isValid()) {
      OMEGA_LOG_INFO("portal", "Loaded portal shader from {} + {}", vs, fs);
      portalShader_ = candidate;
      return portalShader_;
    }
  }

  OMEGA_LOG_ERROR(
      "portal",
      "Portal shader could not be loaded from any candidate path "
      "(tried :/shaders/portal.{{vs,fs}}, portal.{{vs,fs}}, "
      "resources/shaders/portal.{{vs,fs}})");
  portalShader_.reset();
  return portalShader_;
}

void PortalRenderer::addPortal(std::shared_ptr<Portal> portal) {
  if (portal) {
    portals_.push_back(portal);
  }
}

void PortalRenderer::clearPortals() {
  portals_.clear();
  activePortals_.clear();
}

void PortalRenderer::renderPortals(std::shared_ptr<Scene> scene,
                                   std::shared_ptr<Camera> playerCamera,
                                   std::shared_ptr<Shader> portalShader) {
  if (!enabled_ || !scene || !playerCamera) {
    return;
  }

  // Clear active portals tracking for this frame
  activePortals_.clear();
  beginFrame(scene, playerCamera);

  // Phase 1: Render portal views (back rendering) - BEFORE main scene
  // This happens BEFORE the main scene so we can use the framebuffers when
  // rendering surfaces. Each portal carries its own `destination_`; mirrors
  // (dest == self) and doorways are both handled by `renderPortalViewRecursive`
  // via `PortalCamera::calculatePortalViewUnified`.
  //
  // Screens aren't rendered here: their pictures don't depend on the
  // viewer, so each is rendered once, the first time a view draws it (see
  // ensureScreenRendered) — whether directly, in a mirror or on the far
  // side of a doorway.
  for (auto& portal : portals_) {
    if (!portal || portal->isScreen()) {
      continue;
    }
    // A closed door shows black (as it does seen through other portals),
    // not whatever its framebuffer held when it was last open.
    if (!portal->isOpen() && portal->isEnabled() && portal->getFramebuffer() &&
        PortalCamera::isPortalVisible(*portal, *playerCamera) &&
        PortalCamera::isInViewFrustum(*portal, *playerCamera)) {
      portal->getFramebuffer()->bind();
      portal->getFramebuffer()->clear(0.0f, 0.0f, 0.0f, 1.0f);
      portal->getFramebuffer()->unbind();
      continue;
    }
    if (!shouldRenderPortal(portal, playerCamera, 0)) {
      continue;
    }
    renderPortalViewRecursive(portal, scene, playerCamera, 0);
  }
  glDisable(GL_SCISSOR_TEST);
  
  // Ensure viewport is restored to window size after portal view rendering
  GLFWwindow* currentWindow = glfwGetCurrentContext();
  if (currentWindow) {
    int width, height;
    glfwGetFramebufferSize(currentWindow, &width, &height);
    glViewport(0, 0, width, height);
  }
}

void PortalRenderer::renderPortalSurfaces(std::shared_ptr<Camera> playerCamera,
                                          std::shared_ptr<Shader> portalShader) {
  if (!enabled_ || !playerCamera) {
    return;
  }

  // Phase 2: Render portal surfaces (forward rendering) - AFTER main scene
  // Render portal surfaces AFTER the main scene so they appear on top.
  for (auto& portal : portals_) {
    // Portals are one-sided: from behind, a wall doorway is outside its
    // room and a free-standing mirror shows its frame's back. This also
    // hides the doorway you just stepped out of after a traversal.
    if (portal && portal->isVisible() && portal->isEnabled() &&
        portal->isPointInFront(playerCamera->position())) {
      if (portal->isScreen()) {
        if (!portal->isOpen() ||
            !PortalCamera::isInViewFrustum(*portal, *playerCamera)) {
          continue;
        }
        ensureScreenRendered(portal);
      }
      renderPortalSurface(portal, playerCamera, portalShader);
    }
  }
}

void PortalRenderer::renderPortalView(std::shared_ptr<Portal> sourcePortal,
                                     std::shared_ptr<Portal> destPortal,
                                     std::shared_ptr<Scene> scene,
                                     std::shared_ptr<Camera> playerCamera,
                                     int recursionDepth,
                                     PortalFramebuffer* target,
                                     const glm::vec4& screenRect) {
  if (!sourcePortal || !destPortal || !scene || !playerCamera) {
    return;
  }

  // Prevent infinite recursion
  if (recursionDepth >= maxRecursionDepth_) {
    return;
  }

  PortalFramebuffer* framebuffer = target;
  if (!framebuffer) {
    framebuffer = sourcePortal->getFramebuffer().get();
  }
  if (!framebuffer || !framebuffer->isComplete()) {
    return;
  }

  // The portal surface samples this texture in screen space (portal.fs), so
  // it must have the window's shape — not the fixed size the scene file
  // asked for, which would be stretched to fit. Resolution is capped: every
  // portal owns a framebuffer, and full Retina size (~30 MB each with depth)
  // adds up fast across dozens of doors.
  GLFWwindow* window = target ? nullptr : glfwGetCurrentContext();
  if (window) {
    int fbWidth = 0, fbHeight = 0;
    glfwGetFramebufferSize(window, &fbWidth, &fbHeight);
    if (fbWidth > 0 && fbHeight > 0) {
      constexpr int kMaxPortalWidth = 1280;
      if (fbWidth > kMaxPortalWidth) {
        fbHeight = std::max(1, fbHeight * kMaxPortalWidth / fbWidth);
        fbWidth = kMaxPortalWidth;
      }
      if (framebuffer->getWidth() != fbWidth ||
          framebuffer->getHeight() != fbHeight) {
        framebuffer->resize(fbWidth, fbHeight);
      }
    }
  }

  // Bind portal framebuffer
  framebuffer->bind();
  scissorTo(screenRect, framebuffer->getWidth(), framebuffer->getHeight());
  // Clear the portal FBO to black with zero alpha so anything not covered
  // by scene geometry composites cleanly onto the portal surface (and, for
  // debugging, pixels that should have been filled stand out as obvious
  // holes rather than a deceptive blue-green that used to be a wiring test).
  framebuffer->clear(0.0f, 0.0f, 0.0f, 0.0f);

  // Calculate portal camera view matrix. All portals now carry their own
  // destination_ (possibly == self for mirrors); the unified entry point
  // handles both cases.
  const glm::mat4 portalView =
      PortalCamera::calculatePortalViewUnified(*playerCamera, *sourcePortal);

  // Create temporary camera with portal view
  auto portalCamera = std::make_shared<PortalViewCamera>(playerCamera, portalView);

  // Use the player's exact projection (FOV, aspect, near/far). The portal
  // surface looks this texture up by screen position, so a pixel here must
  // land where the same ray hits the screen in the main view.
  portalCamera->setPerspective(
      playerCamera->fov(),
      playerCamera->aspectRatio(),
      1.0f,
      playerCamera->nearPlane(),
      playerCamera->farPlane());

  // Render scene from portal perspective.
  // Note: This renders scene objects only. Nested portal recursion is handled
  // by renderPortalViewRecursive calling back into renderPortalView.
  {
    const glm::vec3 camPos = portalCamera->position();
    const glm::vec3 playerPos = playerCamera->position();
    const glm::vec3 sourcePos = sourcePortal->getPosition();
    const glm::vec3 destPos = destPortal->getPosition();
    OMEGA_LOG_TRACE("portal",
                    "renderPortalView: player=({},{},{}) src=({},{},{}) "
                    "dst=({},{},{}) portalCam=({},{},{}) fb={}x{}",
                    playerPos.x, playerPos.y, playerPos.z, sourcePos.x,
                    sourcePos.y, sourcePos.z, destPos.x, destPos.y, destPos.z,
                    camPos.x, camPos.y, camPos.z, framebuffer->getWidth(),
                    framebuffer->getHeight());
  }

  OMEGA_GL_CHECK("portal/renderPortalView: before scene render");

  GLenum fbStatus = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (fbStatus != GL_FRAMEBUFFER_COMPLETE) {
    OMEGA_LOG_ERROR("portal",
                    "Framebuffer not complete! Status: 0x{:x}",
                    static_cast<unsigned>(fbStatus));
  }

  // Enable oblique clipping against the destination portal's plane so that
  // geometry on the *camera* side of the destination (i.e. between the
  // portal camera and the destination surface) is discarded — only the
  // half-space "behind" the destination portal, the room we're peering into,
  // should fill the FBO. See core.vs for the exact equation and
  // Portal::getClippingPlane for the encoding.
  //
  // Scene::render() toggles GL_CLIP_DISTANCE0 based on this state and pushes
  // (clippingPlane, enableClipping) into every object's shader as it walks
  // the tree.
  const glm::vec4 destPlane = destPortal->getClippingPlane();
  scene->setActiveClippingPlane(destPlane, true);
  // (Mirror views wind triangles the other way; Scene::render handles it.)
  scene->render(portalCamera);
  drawScreensInto(portalCamera, destPortal.get());
  scene->setActiveClippingPlane(glm::vec4(0.0f, 1.0f, 0.0f, 0.0f), false);

  // Doors and mirrors visible in this view, one level deeper.
  if (recursionDepth + 1 < maxRecursionDepth_) {
    drawNestedPortals(portalCamera, destPortal.get(), *framebuffer,
                      screenRect, recursionDepth + 1, scene);
  }

  OMEGA_GL_CHECK("portal/renderPortalView: after scene render");

  framebuffer->unbind();
}

void PortalRenderer::beginFrame(std::shared_ptr<Scene> scene,
                                std::shared_ptr<Camera> playerCamera) {
  frameScene_ = std::move(scene);
  framePlayer_ = std::move(playerCamera);
  screensRendered_.clear();
}

void PortalRenderer::ensureScreenRendered(
    const std::shared_ptr<Portal>& screen) {
  if (!screen || !frameScene_ || !framePlayer_ ||
      !screensRendered_.insert(screen.get()).second) {
    return;  // already done this frame (or being done: a screen in its
             // own picture shows what it has so far)
  }
  GLint fbo = 0, viewport[4] = {0, 0, 0, 0}, scissorBox[4] = {0, 0, 0, 0};
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
  glGetIntegerv(GL_VIEWPORT, viewport);
  glGetIntegerv(GL_SCISSOR_BOX, scissorBox);
  const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
  const GLboolean stencil = glIsEnabled(GL_STENCIL_TEST);
  glDisable(GL_STENCIL_TEST);
  GLint frontFace = GL_CCW;
  glGetIntegerv(GL_FRONT_FACE, &frontFace);
  const glm::vec4 clipPlane = frameScene_->activeClippingPlane();
  const bool clipping = frameScene_->isClippingEnabled();

  glFrontFace(GL_CCW);
  renderScreenView(screen, frameScene_, framePlayer_);

  frameScene_->setActiveClippingPlane(clipPlane, clipping);
  glFrontFace(frontFace);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
  glScissor(scissorBox[0], scissorBox[1], scissorBox[2], scissorBox[3]);
  if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
  if (stencil) glEnable(GL_STENCIL_TEST);
}

PortalFramebuffer& PortalRenderer::nestedFramebuffer(int level, int width,
                                                     int height) {
  auto& fb = nestedPool_[{level, width, height}];
  if (!fb) {
    fb = std::make_unique<PortalFramebuffer>(width, height);
  }
  return *fb;
}

void PortalRenderer::drawNestedPortals(std::shared_ptr<Camera> viewCamera,
                                       const Portal* clipPortal,
                                       const PortalFramebuffer& parent,
                                       const glm::vec4& parentRect, int level,
                                       std::shared_ptr<Scene> scene) {
  // Nested views have the parent view's projection and framebuffer size,
  // so the screen-space lookup in portal.fs lines up at every depth.
  const bool mirrored = isMirroredView(viewCamera->viewMatrix());
  for (const auto& portal : portals_) {
    if (!portal || portal->isScreen() || portal.get() == clipPortal ||
        !portal->isVisible() || !portal->isEnabled()) {
      continue;
    }
    auto dest = portal->getDestination();
    if (!dest) {
      continue;
    }
    // Only portals on the far side of the one we're looking through, facing
    // the viewer, on screen, and within the parent portal's outline.
    if (clipPortal && !clipPortal->isPointInFront(portal->getPosition())) {
      continue;
    }
    if (!portal->isPointInFront(viewCamera->position()) ||
        !PortalCamera::isInViewFrustum(*portal, *viewCamera)) {
      continue;
    }
    glm::vec4 rect;
    if (!intersectRects(portalScreenRect(*portal, *viewCamera), parentRect,
                        rect)) {
      continue;
    }

    PortalFramebuffer& child =
        nestedFramebuffer(level, parent.getWidth(), parent.getHeight());
    if (portal->isOpen()) {
      renderPortalView(portal, dest, scene, viewCamera, level, &child, rect);
    } else {
      child.bind();
      scissorTo(rect, child.getWidth(), child.getHeight());
      child.clear(0.0f, 0.0f, 0.0f, 1.0f);
      child.unbind();
    }

    // Back to the parent view (the child's unbind restored its viewport).
    glBindFramebuffer(GL_FRAMEBUFFER, parent.getFBO());
    glViewport(0, 0, parent.getWidth(), parent.getHeight());
    scissorTo(parentRect, parent.getWidth(), parent.getHeight());
    if (mirrored) glFrontFace(GL_CW);
    renderPortalSurface(portal, viewCamera, nullptr, child.getColorTexture());
    if (mirrored) glFrontFace(GL_CCW);
  }
}

void PortalRenderer::renderScreenView(std::shared_ptr<Portal> screen,
                                      std::shared_ptr<Scene> scene,
                                      std::shared_ptr<Camera> playerCamera) {
  auto framebuffer = screen->getFramebuffer();
  if (!framebuffer || !framebuffer->isComplete() || !scene || !playerCamera) {
    return;
  }

  // The screen shows its own camera's picture mapped onto its face (UV
  // sampling in portal.fs), so render at the framebuffer's own shape — the
  // scene file sizes it to match the screen.
  const ScreenCamera& cam = screen->getScreenCamera();
  const glm::mat4 view =
      glm::lookAt(cam.position, cam.target, glm::vec3(0.0f, 1.0f, 0.0f));
  auto screenCamera = std::make_shared<PortalViewCamera>(playerCamera, view);
  screenCamera->setPerspective(cam.fov,
                               static_cast<float>(framebuffer->getWidth()),
                               static_cast<float>(framebuffer->getHeight()),
                               cam.nearPlane, cam.farPlane);

  framebuffer->bind();
  glDisable(GL_SCISSOR_TEST);
  framebuffer->clear(0.0f, 0.0f, 0.0f, 1.0f);
  scene->setActiveClippingPlane(glm::vec4(0.0f, 1.0f, 0.0f, 0.0f), false);
  scene->render(screenCamera);
  // Doorways and mirrors in the camera's view.
  if (maxRecursionDepth_ > 1) {
    drawNestedPortals(screenCamera, nullptr, *framebuffer,
                      glm::vec4(-1.0f, -1.0f, 1.0f, 1.0f), 1, scene);
  }
  glDisable(GL_SCISSOR_TEST);
  OMEGA_GL_CHECK("portal/renderScreenView: after scene render");
  framebuffer->unbind();
}

void PortalRenderer::drawScreensInto(std::shared_ptr<Camera> viewCamera,
                                     const Portal* clipPortal) {
  // Draw screen surfaces into the view being rendered (a mirror or doorway
  // view), so a monitor shows its live picture in a reflection too. Only
  // screens are safe here: a doorway's or mirror's texture is aligned to
  // the player's own view, but a screen's picture is mapped onto its face.
  const bool mirrored = isMirroredView(viewCamera->viewMatrix());
  for (const auto& screen : portals_) {
    if (!screen || !screen->isScreen() || !screen->isVisible() ||
        !screen->isEnabled() || !screen->isOpen()) {
      continue;
    }
    // Skip screens behind the view's clip plane (the portal's own back
    // side) or facing away from the viewer.
    if (clipPortal && !clipPortal->isPointInFront(screen->getPosition())) {
      continue;
    }
    if (!screen->isPointInFront(viewCamera->position()) ||
        !PortalCamera::isInViewFrustum(*screen, *viewCamera)) {
      continue;
    }
    ensureScreenRendered(screen);
    if (mirrored) glFrontFace(GL_CW);
    renderPortalSurface(screen, viewCamera, nullptr);
    if (mirrored) glFrontFace(GL_CCW);
  }
}

std::shared_ptr<Portal> PortalRenderer::carryThroughPortals(
    Camera& camera, const glm::vec3& previousPosition) const {
  const glm::vec3 current = camera.currentPosition();
  // Trigger while the whole near-plane rectangle is still in front of the
  // portal: its corners reach sqrt(1 + tan^2(fovy/2) * (1 + aspect^2))
  // near-distances from the eye. Any closer and, approaching at an angle,
  // the near plane would cut the portal surface and flash what's behind it.
  const float t = std::tan(glm::radians(camera.fov()) * 0.5f);
  const float aspect = camera.aspectRatio();
  const float margin =
      camera.nearPlane() * std::sqrt(1.0f + t * t * (1.0f + aspect * aspect));
  for (const auto& portal : portals_) {
    if (!portal || !portal->isEnabled() ||
        !portal->didCross(previousPosition, current, margin)) {
      continue;
    }
    auto dest = portal->getDestination();
    const bool walkable = dest && !portal->isMirror() && !portal->isScreen() &&
                          portal->isOpen() && portal->isPassable();
    if (walkable) {
      camera.applyRigidTransform(
          PortalCamera::doorwayTransform(*portal, *dest));
      return portal;
    }
    // Closed doors, mirrors and screens are solid: put the camera back on
    // the trigger plane. Walls behind wall-mounted ones may have a
    // collision hole for their doorway, and free-standing mirrors have no
    // collider of their own.
    // (1 mm beyond it, so next frame's movement starts strictly in front
    // and pushing on keeps being caught.)
    const float depth = margin + 0.001f -
        glm::dot(current - portal->getPosition(), portal->getNormal());
    camera.applyRigidTransform(
        glm::translate(glm::mat4(1.0f), portal->getNormal() * depth));
    return nullptr;
  }
  return nullptr;
}

void PortalRenderer::renderPortalSurface(std::shared_ptr<Portal> portal,
                                        std::shared_ptr<Camera> playerCamera,
                                        std::shared_ptr<Shader> portalShader,
                                        unsigned int textureOverride) {
  if (!portal || !playerCamera) {
    return;
  }

  auto framebuffer = portal->getFramebuffer();
  if (!framebuffer || !framebuffer->isComplete()) {
    return;
  }

  // Use the portal shader owned by the renderer (lazy-loaded on first use).
  // The passed-in portalShader argument is ignored — the renderer owns its own
  // shader so consumers don't need to load it themselves.
  if (!ensurePortalShader()) {
    return;  // error already logged by ensurePortalShader()
  }
  portalShader = portalShader_;

  // Get or create portal surface object
  std::shared_ptr<Object> portalSurface;
  auto it = portalSurfaces_.find(portal);
  if (it == portalSurfaces_.end()) {
    // Create portal surface mesh
    portalSurface = PortalSurface::createSurface(portal, portalShader);
    if (portalSurface) {
      portalSurfaces_[portal] = portalSurface;
    } else {
      return;
    }
  } else {
    portalSurface = it->second;
  }

  if (!portalSurface) {
    return;
  }

  // Render portal surface directly (bypass Object::render() which expects lighting shader)
  // Get the portal surface's VAO and count
  unsigned int vao = portalSurface->getVAO();
  unsigned int count = portalSurface->getCount();
  ObjectType type = portalSurface->getType();
  
  OMEGA_LOG_TRACE("portal",
                  "renderPortalSurface: vao={} count={} texId={} pos=({},{},{})",
                  vao, count, framebuffer->getColorTexture(),
                  portal->getPosition().x, portal->getPosition().y,
                  portal->getPosition().z);

  if (vao == 0 || count == 0) {
    OMEGA_LOG_ERROR("portal", "Invalid VAO={} or count={}", vao, count);
    return;
  }

  const unsigned int textureId =
      textureOverride ? textureOverride : framebuffer->getColorTexture();
  if (textureId == 0) {
    OMEGA_LOG_ERROR("portal", "Framebuffer texture ID is 0");
    return;
  }

  portalShader->use();
  OMEGA_GL_CHECK("portal/renderPortalSurface: after shader use");

  GLint currentProgram = 0;
  glGetIntegerv(GL_CURRENT_PROGRAM, &currentProgram);
  if (currentProgram == 0) {
    OMEGA_LOG_ERROR("portal", "No shader program active after use()");
    return;
  }

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, textureId);
  const GLint texLoc = glGetUniformLocation(currentProgram, "portalTexture");
  if (texLoc >= 0) {
    glUniform1i(texLoc, 0);
  } else {
    OMEGA_LOG_WARN("portal", "portalTexture uniform not found in shader");
  }

  const glm::mat4 projection = playerCamera->projectionMatrix();
  const glm::mat4 view = playerCamera->viewMatrix();
  const glm::mat4 model = portalSurface->getModel();

  const GLint projLoc = glGetUniformLocation(currentProgram, "projection");
  const GLint viewLoc = glGetUniformLocation(currentProgram, "view");
  const GLint modelLoc = glGetUniformLocation(currentProgram, "model");

  if (projLoc >= 0) {
    glUniformMatrix4fv(projLoc, 1, GL_FALSE, &projection[0][0]);
  } else {
    OMEGA_LOG_WARN("portal", "projection uniform not found");
  }
  if (viewLoc >= 0) {
    glUniformMatrix4fv(viewLoc, 1, GL_FALSE, &view[0][0]);
  } else {
    OMEGA_LOG_WARN("portal", "view uniform not found");
  }
  if (modelLoc >= 0) {
    glUniformMatrix4fv(modelLoc, 1, GL_FALSE, &model[0][0]);
  } else {
    OMEGA_LOG_WARN("portal", "model uniform not found");
  }

  // portal.fs samples the portal texture at gl_FragCoord / screenSize, so it
  // needs the size of the viewport this surface is being drawn into.
  GLint viewport[4] = {0, 0, 1, 1};
  glGetIntegerv(GL_VIEWPORT, viewport);
  const GLint screenSizeLoc = glGetUniformLocation(currentProgram, "screenSize");
  if (screenSizeLoc >= 0) {
    glUniform2f(screenSizeLoc, static_cast<float>(viewport[2]),
                static_cast<float>(viewport[3]));
  }

  // Phase 1.5: push mirror-overlay parameters from the Portal into the
  // shader. Uniforms are looked up via glGetUniformLocation rather than
  // Shader::setX so that older portal.fs files (without these uniforms)
  // simply skip the upload instead of logging a warning per frame.
  const GLint mirrorEnabledLoc =
      glGetUniformLocation(currentProgram, "hasMirrorOverlay");
  if (mirrorEnabledLoc >= 0) {
    glUniform1i(mirrorEnabledLoc, portal->hasMirrorOverlay() ? 1 : 0);
  }
  const GLint mirrorIntensityLoc =
      glGetUniformLocation(currentProgram, "mirrorIntensity");
  if (mirrorIntensityLoc >= 0) {
    glUniform1f(mirrorIntensityLoc, portal->getMirrorIntensity());
  }
  const GLint mirrorTintLoc =
      glGetUniformLocation(currentProgram, "mirrorTint");
  if (mirrorTintLoc >= 0) {
    const glm::vec3 tint = portal->getMirrorTint();
    glUniform3f(mirrorTintLoc, tint.x, tint.y, tint.z);
  }

  // Screens show their camera's picture on their face (surface UVs);
  // doorways and mirrors are windows (screen-space lookup).
  const GLint overlayOnlyLoc = glGetUniformLocation(currentProgram, "overlayOnly");
  if (overlayOnlyLoc >= 0) glUniform1i(overlayOnlyLoc, 0);
  const GLint surfaceUvLoc = glGetUniformLocation(currentProgram, "useSurfaceUV");
  if (surfaceUvLoc >= 0) {
    glUniform1i(surfaceUvLoc, portal->isScreen() ? 1 : 0);
  }

  // Optional image overlay (cracked / dirty glass), on texture unit 1.
  const auto overlay = portal->getOverlayTexture();
  const GLint hasOverlayLoc = glGetUniformLocation(currentProgram, "hasOverlay");
  if (hasOverlayLoc >= 0) {
    glUniform1i(hasOverlayLoc, overlay ? 1 : 0);
  }
  // The sampler always names a unit with a texture bound (unit 0 when
  // there's no overlay) so drivers don't flag an unloadable texture.
  const GLint overlayTexLoc =
      glGetUniformLocation(currentProgram, "overlayTexture");
  if (overlayTexLoc >= 0) glUniform1i(overlayTexLoc, overlay ? 1 : 0);
  if (overlay) {
    overlay->activate(1);
    const GLint overlayOpacityLoc =
        glGetUniformLocation(currentProgram, "overlayOpacity");
    if (overlayOpacityLoc >= 0) {
      glUniform1f(overlayOpacityLoc, portal->getOverlayOpacity());
    }
    glActiveTexture(GL_TEXTURE0);
  }

  OMEGA_GL_CHECK("portal/renderPortalSurface: after setting uniforms");

  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_TRUE);

  glBindVertexArray(vao);
  OMEGA_GL_CHECK("portal/renderPortalSurface: after bind VAO");

  if (type == ObjectType::Elements) {
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, 0);
  } else {
    glDrawArrays(GL_TRIANGLES, 0, count);
  }
  glBindVertexArray(0);
  OMEGA_GL_CHECK("portal/renderPortalSurface: after draw");

  if (overlay) {
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
  }
  glBindTexture(GL_TEXTURE_2D, 0);
}

bool PortalRenderer::isPortalVisible(std::shared_ptr<Portal> portal,
                                    std::shared_ptr<Camera> camera) const {
  if (!portal || !camera) {
    return false;
  }

  // Use PortalCamera's visibility check (includes facing check and distance)
  return PortalCamera::isPortalVisible(*portal, *camera);
}

bool PortalRenderer::shouldRenderPortal(std::shared_ptr<Portal> portal,
                                       std::shared_ptr<Camera> camera,
                                       int recursionDepth) const {
  if (!portal || !camera) {
    return false;
  }

  // Check if portal is closed
  if (!portal->isOpen()) {
    return false;
  }

  // Check if portal is enabled
  if (!portal->isEnabled()) {
    return false;
  }

  // Check if portal is visible from camera
  if (!PortalCamera::isPortalVisible(*portal, *camera)) {
    return false;
  }

  // Check if portal is in view frustum
  if (!PortalCamera::isInViewFrustum(*portal, *camera)) {
    return false;
  }

  // Check recursion limit
  if (recursionDepth >= maxRecursionDepth_) {
    return false;
  }

  // Check for infinite loops (portal already being rendered)
  if (activePortals_.count(portal) > 0) {
    return false;
  }

  return true;
}

// ---------------------------------------------------------------------------
// Stencil-based nested portal rendering (Phase 1.4 option B).
// ---------------------------------------------------------------------------
//
// The high-level shape of the algorithm is documented on
// `PortalRenderer::renderWithStencil` in the header. These helpers are
// intentionally small: each phase (increment, recurse, decrement, clear depth,
// render world) maps to one contiguous GL state change + one draw call so the
// state machine stays readable when debugging in a frame capture.

void PortalRenderer::ensureStencilResources() {
  if (!stencilOnlyShader_ || !stencilOnlyShader_->isValid()) {
    // Minimal vertex shader: transform portal quad vertices by MVP. The
    // fragment shader is empty — color writes are expected to be masked
    // off by the caller, so we don't bother emitting a fragment.
    const std::string vs =
        "#version 330 core\n"
        "layout (location = 0) in vec3 aPos;\n"
        "uniform mat4 model;\n"
        "uniform mat4 view;\n"
        "uniform mat4 projection;\n"
        "void main() {\n"
        "  gl_Position = projection * view * model * vec4(aPos, 1.0);\n"
        "}\n";
    const std::string fs =
        "#version 330 core\n"
        "void main() {}\n";
    stencilOnlyShader_ = Shader::fromString(3, 3, vs, fs);
    if (!stencilOnlyShader_ || !stencilOnlyShader_->isValid()) {
      OMEGA_LOG_ERROR("portal", "Failed to compile stencil-only shader");
      stencilOnlyShader_.reset();
    }
  }

  if (!depthClearShader_ || !depthClearShader_->isValid()) {
    // Fullscreen NDC quad at z=1 (far plane). Used inside the stencil mask
    // to reset depth before rendering the level-L scene over the level-N
    // render we produced during recursion.
    const std::string vs =
        "#version 330 core\n"
        "layout (location = 0) in vec2 aPos;\n"
        "void main() {\n"
        "  gl_Position = vec4(aPos, 1.0, 1.0);\n"
        "}\n";
    const std::string fs =
        "#version 330 core\n"
        "void main() {}\n";
    depthClearShader_ = Shader::fromString(3, 3, vs, fs);
    if (!depthClearShader_ || !depthClearShader_->isValid()) {
      OMEGA_LOG_ERROR("portal", "Failed to compile depth-clear shader");
      depthClearShader_.reset();
    }
  }

  if (fullscreenQuadVAO_ == 0) {
    // Triangle strip covering NDC [-1,1]^2. Drawn with GL_TRIANGLE_STRIP
    // over four vertices.
    const float quad[] = {
      -1.0f, -1.0f,
       1.0f, -1.0f,
      -1.0f,  1.0f,
       1.0f,  1.0f,
    };
    glGenVertexArrays(1, &fullscreenQuadVAO_);
    glGenBuffers(1, &fullscreenQuadVBO_);
    glBindVertexArray(fullscreenQuadVAO_);
    glBindBuffer(GL_ARRAY_BUFFER, fullscreenQuadVBO_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float),
                          (void *)0);
    glBindVertexArray(0);
  }
}

std::shared_ptr<Object> PortalRenderer::ensurePortalQuadObject(
    std::shared_ptr<Portal> portal) {
  if (!portal) return nullptr;
  auto it = portalSurfaces_.find(portal);
  if (it != portalSurfaces_.end()) return it->second;
  // PortalSurface::createSurface emits a position/normal/uv vertex stream;
  // attrib 0 is position which is the only one we read in the stencil-only
  // shader. We pass nullptr for the shader because the Object here is only
  // used as a VAO container — rendering goes through our own shader path.
  auto obj = PortalSurface::createSurface(portal, nullptr);
  if (obj) portalSurfaces_[portal] = obj;
  return obj;
}

void PortalRenderer::drawPortalQuadStencilOnly(
    std::shared_ptr<Portal> portal, std::shared_ptr<Camera> camera) {
  if (!portal || !camera || !stencilOnlyShader_) return;

  auto surfaceObj = ensurePortalQuadObject(portal);
  if (!surfaceObj) return;

  const unsigned int vao = surfaceObj->getVAO();
  const unsigned int count = surfaceObj->getCount();
  const ObjectType type = surfaceObj->getType();
  if (vao == 0 || count == 0) return;

  stencilOnlyShader_->use();
  // Portal quad vertices are baked in world space by PortalSurface, so the
  // model matrix is effectively the object's `model_` (identity by default,
  // but we forward it for correctness in case a future pass starts
  // transforming portal objects).
  glm::mat4 projection = camera->projectionMatrix();
  glm::mat4 view = camera->viewMatrix();
  glm::mat4 model = surfaceObj->getModel();
  stencilOnlyShader_->setMat4fv("projection", projection);
  stencilOnlyShader_->setMat4fv("view", view);
  stencilOnlyShader_->setMat4fv("model", model);
  // Shader::setMat4fv unbinds the program when it's done; bind it again
  // or the draw below runs with no program and GL drops it
  // (GL_INVALID_OPERATION) — which left every stencil portal empty.
  stencilOnlyShader_->use();

  // Seen through a mirror, the quad winds the other way (see Scene::render).
  const bool mirrored = isMirroredView(view);
  if (mirrored) glFrontFace(GL_CW);
  glBindVertexArray(vao);
  if (type == ObjectType::Elements) {
    glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, 0);
  } else {
    glDrawArrays(GL_TRIANGLES, 0, count);
  }
  glBindVertexArray(0);
  if (mirrored) glFrontFace(GL_CCW);
}

void PortalRenderer::drawDepthClearFullscreenQuad() {
  if (!depthClearShader_ || fullscreenQuadVAO_ == 0) return;
  depthClearShader_->use();
  glBindVertexArray(fullscreenQuadVAO_);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);
}

std::vector<std::shared_ptr<Portal>> PortalRenderer::gatherVisiblePortals(
    std::shared_ptr<Camera> camera,
    std::shared_ptr<Portal> peerPortal) const {
  std::vector<std::shared_ptr<Portal>> out;
  if (!camera) return out;

  auto consider = [&](const std::shared_ptr<Portal> &portal) {
    if (!portal) return;
    // Don't stencil the pair we just came through — that would immediately
    // recurse back into the current level on the next step.
    if (portal == peerPortal) return;
    if (peerPortal && portal == peerPortal->getDestination()) return;
    // Closed doors are stencilled but not entered: they show black, as in
    // the FBO pipeline.
    if (!portal->isEnabled()) return;
    // Screens have no destination to recurse into; the stencil pipeline
    // only does doorways and mirrors.
    if (portal->isScreen()) return;
    if (!PortalCamera::isPortalVisible(*portal, *camera)) return;
    if (!PortalCamera::isInViewFrustum(*portal, *camera)) return;
    // activePortals_ is updated by the recursive caller so nested calls
    // skip anything already in-flight higher up the stack.
    if (activePortals_.count(portal) > 0) return;
    out.push_back(portal);
  };

  for (auto &portal : portals_) consider(portal);
  return out;
}

void PortalRenderer::renderWithStencil(std::shared_ptr<Scene> scene,
                                       std::shared_ptr<Camera> camera) {
  if (!enabled_ || !scene || !camera) return;

  activePortals_.clear();
  beginFrame(scene, camera);
  ensureStencilResources();
  if (!stencilOnlyShader_ || !depthClearShader_ || fullscreenQuadVAO_ == 0) {
    OMEGA_LOG_ERROR(
        "portal",
        "Stencil resources failed to initialise; skipping portal pass");
    return;
  }

  // Clear the whole target (color + depth + stencil) for the recursion
  // frame. We do this here rather than relying on the caller because the
  // stencil algorithm needs a known zero-value starting point for its
  // reference-level counting.
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClearStencil(0);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

  glEnable(GL_STENCIL_TEST);
  // Ensure stencil writes are unmasked by default — individual phases below
  // tighten or slacken this, but we want a clean baseline in case the last
  // frame left some other mask in place.
  glStencilMask(0xFF);

  drawPortalsStencil(scene, camera, 0, nullptr);

  glDisable(GL_STENCIL_TEST);
  glStencilMask(0xFF);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDepthMask(GL_TRUE);
}

void PortalRenderer::drawPortalsStencil(std::shared_ptr<Scene> scene,
                                        std::shared_ptr<Camera> camera,
                                        int level,
                                        std::shared_ptr<Portal> peerPortal) {
  if (!scene || !camera) return;

  // Collect the portals we can see from this camera at this level.
  // peerPortal excludes itself + its destination to block immediate A↔B
  // loops; activePortals_ blocks deeper cycles.
  // At the depth limit, portals are just part of the wall (as in the FBO
  // pipeline) rather than black openings.
  const auto visiblePortals = level < maxRecursionDepth_
      ? gatherVisiblePortals(camera, peerPortal)
      : std::vector<std::shared_ptr<Portal>>{};

  // --- Phase 1: for each visible portal, stencil-mask it, recurse, unmask.
  for (auto &portal : visiblePortals) {
    activePortals_.insert(portal);

    // 1a. Increment stencil inside the portal quad where it currently
    // equals `level`. Color and depth are frozen.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilFunc(GL_EQUAL, level, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glStencilMask(0xFF);
    drawPortalQuadStencilOnly(portal, camera);

    // 1b. Recurse into the destination if we still have depth budget.
    // Same depth meaning as the FBO pipeline: up to maxRecursionDepth_
    // portal views deep (level 0 is the player's own view).
    {
      auto dest = portal->isOpen() ? portal->getDestination() : nullptr;
      if (dest) {
        // All portals now carry their own destination_. The unified helper
        // handles mirror (dest == self) and doorway (dest != self) cases.
        const glm::mat4 virtualView =
            PortalCamera::calculatePortalViewUnified(*camera, *portal);
        // PortalViewCamera inherits the base camera's projection matrix
        // (which already has the correct window aspect ratio baked in) —
        // no `setPerspective` needed when rendering into the main
        // framebuffer.
        auto virtualCam =
            std::make_shared<PortalViewCamera>(camera, virtualView);
        drawPortalsStencil(scene, virtualCam, level + 1, dest);
      }
    }

    // 1c. Decrement the stencil so sibling portals (and the parent level)
    // see the counter at `level` again. The DECR is gated on (stencil ==
    // level+1) to only touch pixels we just incremented — sibling portals
    // that overlapped us would have their own increments preserved.
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask(GL_FALSE);
    glStencilFunc(GL_EQUAL, level + 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_DECR);
    glStencilMask(0xFF);
    drawPortalQuadStencilOnly(portal, camera);

    activePortals_.erase(portal);
  }

  // --- Phase 2: reset depth inside the level-L mask.
  // After all the recursive renders above, the depth buffer inside the
  // portal quads holds fragments from the deepest level we drew. We need
  // the level-L scene render in phase 3 to occlude those, so we force the
  // depth back to 1.0 (far plane) in the level-L mask.
  glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
  glDepthMask(GL_TRUE);
  glStencilFunc(GL_EQUAL, level, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  glStencilMask(0x00);  // don't touch stencil during the depth clear
  glDepthFunc(GL_ALWAYS);
  drawDepthClearFullscreenQuad();
  glDepthFunc(GL_LESS);

  // Seal each portal's opening in the depth buffer (at the portal's own
  // depth) so this level's scene only draws where it's in front of the
  // portal. Without this, everything behind a portal plane — the wall a
  // doorway is cut into, a free-standing mirror's back board — painted over
  // the deeper view.
  glDepthMask(GL_TRUE);
  glDepthFunc(GL_ALWAYS);
  for (auto &portal : visiblePortals) {
    drawPortalQuadStencilOnly(portal, camera);
  }
  glDepthFunc(GL_LESS);

  // --- Phase 3: render the scene at this level, constrained by stencil.
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  glDepthMask(GL_TRUE);
  glStencilFunc(GL_EQUAL, level, 0xFF);
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  glStencilMask(0x00);

  if (peerPortal) {
    // Level > 0: clip to the destination portal's half-space so geometry
    // on the "camera side" of the destination doesn't peek through.
    scene->setActiveClippingPlane(peerPortal->getClippingPlane(), true);
  }
  scene->render(camera);
  if (peerPortal) {
    scene->setActiveClippingPlane(glm::vec4(0.0f, 1.0f, 0.0f, 0.0f), false);
  }
  // Glass overlays on this level's doorways and mirrors, then its screens,
  // all inside this level's stencil mask. Screens' own views render into
  // their framebuffers on first use (stencil off there).
  drawOverlaysStencil(visiblePortals, camera);
  drawScreensInto(camera, peerPortal.get());
}

void PortalRenderer::drawOverlaysStencil(
    const std::vector<std::shared_ptr<Portal>>& portals,
    std::shared_ptr<Camera> camera) {
  bool any = false;
  for (const auto& p : portals) {
    any = any || (p && (p->getOverlayTexture() || p->hasMirrorOverlay()));
  }
  if (!any || !ensurePortalShader()) return;

  portalShader_->use();
  GLint currentProgram = 0;
  glGetIntegerv(GL_CURRENT_PROGRAM, &currentProgram);
  const GLuint program = static_cast<GLuint>(currentProgram);
  auto loc = [&](const char* name) {
    return glGetUniformLocation(program, name);
  };
  const glm::mat4 projection = camera->projectionMatrix();
  const glm::mat4 view = camera->viewMatrix();
  glUniformMatrix4fv(loc("projection"), 1, GL_FALSE, &projection[0][0]);
  glUniformMatrix4fv(loc("view"), 1, GL_FALSE, &view[0][0]);
  glUniform1i(loc("overlayOnly"), 1);
  glUniform1i(loc("hasOverlay"), 1);
  glUniform1i(loc("hasMirrorOverlay"), 0);
  glUniform1i(loc("overlayTexture"), 1);
  glUniform1i(loc("portalTexture"), 1);

  // The overlay lies on the portal plane, which the depth seal just wrote.
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_FALSE);
  glDepthFunc(GL_LEQUAL);
  const bool mirrored = isMirroredView(view);
  if (mirrored) glFrontFace(GL_CW);
  for (const auto& portal : portals) {
    const auto overlay = portal ? portal->getOverlayTexture() : nullptr;
    const bool tint = portal && portal->hasMirrorOverlay();
    auto quad = (overlay || tint) ? ensurePortalQuadObject(portal) : nullptr;
    if (!quad || quad->getVAO() == 0) continue;
    const glm::mat4 model = quad->getModel();
    glUniformMatrix4fv(loc("model"), 1, GL_FALSE, &model[0][0]);
    auto draw = [&] {
      glBindVertexArray(quad->getVAO());
      if (quad->getType() == ObjectType::Elements) {
        glDrawElements(GL_TRIANGLES, quad->getCount(), GL_UNSIGNED_INT, 0);
      } else {
        glDrawArrays(GL_TRIANGLES, 0, quad->getCount());
      }
      glBindVertexArray(0);
    };
    // Tint first, then the overlay on top — the order portal.fs uses.
    if (tint) {
      const glm::vec3 t = portal->getMirrorTint();
      glUniform1i(loc("tintOnly"), 1);
      glUniform3f(loc("mirrorTint"), t.x, t.y, t.z);
      glUniform1f(loc("mirrorIntensity"), portal->getMirrorIntensity());
      glBlendFunc(GL_DST_COLOR, GL_ZERO);
      draw();
      glUniform1i(loc("tintOnly"), 0);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    if (overlay) {
      glUniform1f(loc("overlayOpacity"), portal->getOverlayOpacity());
      overlay->activate(1);
      draw();
    }
  }
  if (mirrored) glFrontFace(GL_CCW);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, 0);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(loc("overlayOnly"), 0);
  glDepthFunc(GL_LESS);
  glDepthMask(GL_TRUE);
  glDisable(GL_BLEND);
}

void PortalRenderer::renderPortalViewRecursive(std::shared_ptr<Portal> portal,
                                              std::shared_ptr<Scene> scene,
                                              std::shared_ptr<Camera> playerCamera,
                                              int recursionDepth) {
  if (!portal || !scene || !playerCamera) {
    return;
  }

  // Mark portal as being rendered
  activePortals_.insert(portal);

  // Get destination portal (may be self for mirrors, or null for portals
  // that are enabled but never linked — in which case skip).
  auto dest = portal->getDestination();
  if (!dest) {
    activePortals_.erase(portal);
    return;
  }

  // Render portal view. Doors and mirrors inside it are rendered by
  // renderPortalView itself (drawNestedPortals), into scratch framebuffers:
  // a portal's own framebuffer holds the picture the main view needs.
  renderPortalView(portal, dest, scene, playerCamera, recursionDepth, nullptr,
                   portalScreenRect(*portal, *playerCamera));

  // Unmark portal
  activePortals_.erase(portal);
}

