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

// Declared in the renderer GL TUs (r_main.c, r_post.c, r_context.c).
extern void R_GL_Init(void);
extern void R_GL_Shutdown(void);
extern void R_GL_BeginFrame(void);
extern void R_GL_DrawViewDepth(r_view_t *view);
extern void R_GL_DrawMainView(r_view_t *view);
extern void R_GL_DrawPost(const r_view_t *view);
extern void R_GL_EndFrame(void);
extern void R_GL_InitView(r_view_t *view);
extern void R_GL_UpdateContext(void);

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
};

r_backend_t *r_backend = &r_backend_gl;

/**
 * @brief Selects the active rendering backend from the `r_backend` cvar.
 */
void R_SelectBackend(void) {
  // Only "gl" exists today; Vulkan is added in a later sub-project.
  r_backend = &r_backend_gl;
}
