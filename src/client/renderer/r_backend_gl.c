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
#include "r_backend.h"
#include "r_backend_gl.h"

#if BUILD_VULKAN
#include "r_backend_vk.h"
#include "r_vk_device.h"
#endif

static r_backend_t r_backend_gl = {
  .name = "gl",
  .Init = R_GL_Init,
  .Shutdown = R_GL_Shutdown,
  .BeginFrame = R_GL_BeginFrame,
  .DrawViewDepth = R_GL_DrawViewDepth,
  .DrawMainView = R_GL_DrawMainView,
  .DrawPost = R_GL_DrawPost,
  .EndFrame = R_GL_EndFrame,
  .InitView = R_GL_InitView,
  .UpdateContext = R_GL_UpdateContext,
  .UploadImage = R_GL_UploadImage,
  .FreeImage = R_GL_FreeImage,
  .CreateFramebuffer = R_GL_CreateFramebuffer,
  .DestroyFramebuffer = R_GL_DestroyFramebuffer,
  .BindFont = R_GL_BindFont,
  .StringWidth = R_GL_StringWidth,
  .Draw2DFill = R_GL_Draw2DFill,
  .Draw2DImage = R_GL_Draw2DImage,
  .Draw2DFramebuffer = R_GL_Draw2DFramebuffer,
  .Draw2DString = R_GL_Draw2DString,
  .Draw2DLines = R_GL_Draw2DLines,
  .LoadModel = R_GL_LoadModel,
  .LoadSky = R_GL_LoadSky,
  .CompileAtlas = R_GL_CompileAtlas,
  .DrawPlayerModelView = R_GL_DrawPlayerModelView,
  .Screenshot = R_GL_Screenshot,
  .BeginLoading = R_GL_BeginLoading,
  .EndLoading = R_GL_EndLoading,
};

r_backend_t *r_backend = &r_backend_gl;

/**
 * @brief Selects the active rendering backend.
 * @details Defaults to OpenGL. When the Vulkan backend is compiled in and the
 * `r_backend` cvar requests it, the Vulkan backend is probed and selected if a
 * usable device exists; otherwise OpenGL is used and a warning is logged.
 */
void R_SelectBackend(void) {
  r_backend = &r_backend_gl;
#if BUILD_VULKAN
  if (!g_strcmp0(r_backend_cvar->string, "vulkan")) {
    if (R_Vk_Probe()) {
      r_backend = &r_backend_vk;
    } else {
      Com_Warn("Vulkan requested but unavailable; using OpenGL\n");
    }
  }
#endif
}
