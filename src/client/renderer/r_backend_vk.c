/*
 * Copyright(c) 1997-2001 id Software, Inc.
 * Copyright(c) 2002 The Quakeforge Project.
 * Copyright(c) 2006 Quetoo.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.
 */

#include "r_local.h"
#include "r_backend_vk.h"

#if BUILD_VULKAN

#include "r_vk_device.h"

/**
 * @brief The SDL window owned by the Vulkan backend. At this stage the Vulkan
 * backend manages its own window (it cannot share the GL context window); the
 * GL `r_context` window machinery is GL-specific. A real, fully-featured window
 * (fullscreen modes, icon, etc.) arrives with presentation in Task 3.
 */
static SDL_Window *r_vk_window;

/**
 * @brief Initializes the Vulkan backend: creates a Vulkan-capable window, brings up
 * the device (instance / surface / device), and the swapchain + present machinery.
 * The window flags / size mirror `R_GL_CreateContext`, swapping `SDL_WINDOW_OPENGL`
 * for `SDL_WINDOW_VULKAN` and dropping all `SDL_GL_*` attribute / context setup.
 * Logging of the selected GPU happens in `R_Vk_Init`.
 */
static void R_VK_Init(void) {

  Com_Print("Vulkan video initialization...\n");

  // initialize the neutral SDL video subsystem (the GL backend does this via
  // R_InitContext before creating its window). Without it, SDL_GetPrimaryDisplay
  // and SDL_GetDisplayUsableBounds fail and leave garbage geometry, producing an
  // off-screen, invisible window.
  R_InitContext();

  // mirror R_GL_CreateContext window-size / flag logic on the primary display
  const SDL_DisplayID display = SDL_GetPrimaryDisplay();

  SDL_Rect bounds;
  if (!SDL_GetDisplayUsableBounds(display, &bounds)) {
    Com_Error(ERROR_FATAL, "SDL_GetDisplayUsableBounds: %s\n", SDL_GetError());
  }

  int32_t w = bounds.w;
  int32_t h = bounds.h;

  SDL_WindowFlags window_flags = SDL_WINDOW_VULKAN | SDL_WINDOW_HIGH_PIXEL_DENSITY;

  switch (r_fullscreen->integer) {
    case 0:
      window_flags |= SDL_WINDOW_RESIZABLE;
      w = r_window_width->integer ?: w;
      h = r_window_height->integer ?: h;
      break;
    case 1:
      window_flags |= SDL_WINDOW_BORDERLESS;
      break;
    case 2:
      window_flags |= SDL_WINDOW_FULLSCREEN;
      w = r_fullscreen_width->integer ?: w;
      h = r_fullscreen_height->integer ?: h;
      break;
  }

  r_vk_window = SDL_CreateWindow(PACKAGE_STRING, w, h, window_flags);
  if (r_vk_window == NULL) {
    Com_Error(ERROR_FATAL, "Failed to create Vulkan window: %s\n", SDL_GetError());
  }

  SDL_SyncWindow(r_vk_window);

  R_Vk_Init(r_vk_window);

  // Pump SDL and sync the window once more before swapchain creation so the
  // Vulkan surface is fully realized on the compositor/driver side. This
  // reduces the race where vkGetPhysicalDeviceSurfaceCapabilitiesKHR returns
  // a not-yet-ready (garbage) currentExtent under fullscreen.
  SDL_PumpEvents();
  SDL_SyncWindow(r_vk_window);

  R_Vk_InitSwapchain(r_vk_window);
}

/**
 * @brief Shuts down the Vulkan backend, tearing down the swapchain, device and
 * window. `vkDeviceWaitIdle` ensures no frame is in flight before destruction.
 */
static void R_VK_Shutdown(void) {

  if (r_vk.device) {
    vkDeviceWaitIdle(r_vk.device);
  }

  R_Vk_DestroySwapchain();
  R_Vk_Shutdown();

  if (r_vk_window) {
    SDL_DestroyWindow(r_vk_window);
    r_vk_window = NULL;
  }
}

// Per-frame entry points. The clear/present cycle lives entirely in EndFrame via
// R_Vk_DrawClear (acquire → clear render pass → submit → present); BeginFrame and
// the view-draw hooks are no-ops until real geometry recording lands.

static void R_VK_BeginFrame(void) {}

static void R_VK_DrawViewDepth(r_view_t *view) {}

static void R_VK_DrawMainView(r_view_t *view) {}

static void R_VK_DrawPost(const r_view_t *view) {}

/**
 * @brief Presents a single dark-slate cleared frame.
 */
static void R_VK_EndFrame(void) {
  R_Vk_DrawClear(0.05f, 0.05f, 0.08f);
}

static void R_VK_InitView(r_view_t *view) {}

/**
 * @brief Rebuilds the swapchain to match the current window size (e.g. on resize).
 */
static void R_VK_UpdateContext(void) {
  R_Vk_RecreateSwapchain();
}

// Resource entry points. The resource ones allocate a non-NULL `backend`
// sentinel so the engine does not NULL-deref on the opaque handle.

static void R_VK_UploadImage(r_image_t *image, const void *data) {
  if (!image->backend) {
    image->backend = Mem_TagMalloc(1, MEM_TAG_RENDERER);
  }
}

static void R_VK_FreeImage(r_image_t *image) {
  if (image->backend) {
    Mem_Free(image->backend);
    image->backend = NULL;
  }
}

static r_framebuffer_t R_VK_CreateFramebuffer(int32_t width, int32_t height, int32_t attachments) {
  r_framebuffer_t fb = { .width = width, .height = height };
  fb.backend = Mem_TagMalloc(1, MEM_TAG_RENDERER);
  return fb;
}

static void R_VK_DestroyFramebuffer(r_framebuffer_t *framebuffer) {
  if (framebuffer->backend) {
    Mem_Free(framebuffer->backend);
    framebuffer->backend = NULL;
  }
}

static void R_VK_BindFont(const char *name, int32_t *cw, int32_t *ch) {
  if (cw) {
    *cw = 0;
  }
  if (ch) {
    *ch = 0;
  }
}

static int32_t R_VK_StringWidth(const char *s) {
  return 0;
}

// 2D drawing entry points: no-ops.

static void R_VK_Draw2DFill(int32_t x, int32_t y, int32_t w, int32_t h, const color_t color) {}

static void R_VK_Draw2DImage(int32_t x, int32_t y, int32_t w, int32_t h, const r_image_t *image, const color_t color) {}

static void R_VK_Draw2DFramebuffer(int32_t x, int32_t y, int32_t w, int32_t h, const r_framebuffer_t *framebuffer, const color_t color) {}

static size_t R_VK_Draw2DString(int32_t x, int32_t y, const char *s, const color_t color) {
  return 0;
}

static void R_VK_Draw2DLines(const int32_t *points, size_t count, const color_t color) {}

/**
 * @brief Minimal model-load stub. Returns NULL for now; boot-survivable model
 * loading (shared CPU load without GPU upload) is hardened in Task 4.
 */
static r_model_t *R_VK_LoadModel(const char *name) {
  return NULL;
}

static void R_VK_LoadSky(void) {}

static void R_VK_CompileAtlas(r_atlas_t *atlas) {}

static void R_VK_DrawPlayerModelView(r_view_t *view) {}

static void R_VK_Screenshot(r_view_t *view) {}

static void R_VK_BeginLoading(void) {}

static void R_VK_EndLoading(void) {}

r_backend_t r_backend_vk = {
  .name = "vulkan",
  .Init = R_VK_Init,
  .Shutdown = R_VK_Shutdown,
  .BeginFrame = R_VK_BeginFrame,
  .DrawViewDepth = R_VK_DrawViewDepth,
  .DrawMainView = R_VK_DrawMainView,
  .DrawPost = R_VK_DrawPost,
  .EndFrame = R_VK_EndFrame,
  .InitView = R_VK_InitView,
  .UpdateContext = R_VK_UpdateContext,
  .UploadImage = R_VK_UploadImage,
  .FreeImage = R_VK_FreeImage,
  .CreateFramebuffer = R_VK_CreateFramebuffer,
  .DestroyFramebuffer = R_VK_DestroyFramebuffer,
  .BindFont = R_VK_BindFont,
  .StringWidth = R_VK_StringWidth,
  .Draw2DFill = R_VK_Draw2DFill,
  .Draw2DImage = R_VK_Draw2DImage,
  .Draw2DFramebuffer = R_VK_Draw2DFramebuffer,
  .Draw2DString = R_VK_Draw2DString,
  .Draw2DLines = R_VK_Draw2DLines,
  .LoadModel = R_VK_LoadModel,
  .LoadSky = R_VK_LoadSky,
  .CompileAtlas = R_VK_CompileAtlas,
  .DrawPlayerModelView = R_VK_DrawPlayerModelView,
  .Screenshot = R_VK_Screenshot,
  .BeginLoading = R_VK_BeginLoading,
  .EndLoading = R_VK_EndLoading,
};

#endif /* BUILD_VULKAN */
