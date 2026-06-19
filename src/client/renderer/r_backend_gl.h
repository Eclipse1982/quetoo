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

#pragma once

#include "r_types.h"

/**
 * @brief GL-private image fields, allocated per r_image_t.
 *
 * The parent r_image_t carries only backend-neutral fields (media, type,
 * width, height, depth) and a void *backend pointing at this record.
 */
typedef struct {

  /**
   * @brief The texture target (e.g. GL_TEXTURE_2D, GL_TEXTURE_CUBE_MAP).
   */
  GLenum target;

  /**
   * @brief The number of mipmap levels.
   */
  GLsizei levels;

  /**
   * @brief The minification and magnification filters.
   */
  GLenum minify, magnify;

  /**
   * @brief The internal pixel format.
   */
  GLenum internal_format;

  /**
   * @brief The pixel format.
   */
  GLenum format;

  /**
   * @brief The pixel data type.
   */
  GLenum pixel_type;

  /**
   * @brief The buffer object name, for GL_TEXTURE_BUFFER (TBO).
   */
  GLuint buffer;

  /**
   * @brief The texture name.
   */
  GLuint texnum;

} r_gl_image_t;

/**
 * @brief Returns the GL-private image record for the given image.
 */
static inline r_gl_image_t *R_GL_Image(const r_image_t *img) {
  return (r_gl_image_t *) img->backend;
}

/**
 * @brief GL-private framebuffer fields, allocated per r_framebuffer_t.
 *
 * The parent r_framebuffer_t carries only backend-neutral fields (width,
 * height, attachments) and a void *backend pointing at this record.
 */
typedef struct {

  /**
   * @brief The OpenGL framebuffer object name.
   */
  GLuint name;

  /**
   * @brief The color attachment texture name.
   */
  GLuint color_attachment;

  /**
   * @brief The depth attachment texture name.
   */
  GLuint depth_attachment;

  /**
   * @brief The depth attachment copy texture name.
   */
  GLuint depth_attachment_copy;

  /**
   * @brief The post-processing composite attachment texture name.
   */
  GLuint post_attachment;

  /**
   * @brief MSAA state (all zero when MSAA is disabled).
   */
  struct {
    /**
     * @brief The MSAA renderbuffer FBO.
     */
    GLuint fbo;

    /**
     * @brief The MSAA color attachment (GL_R11F_G11F_B10F renderbuffer, multisampled).
     */
    GLuint color_attachment;

    /**
     * @brief The MSAA depth attachment (GL_TEXTURE_2D_MULTISAMPLE, GL_DEPTH_COMPONENT32F).
     */
    GLuint depth_attachment;

    /**
     * @brief The actual sample count after clamping to GL_MAX_SAMPLES.
     */
    int32_t samples;
  } msaa;

} r_gl_framebuffer_t;

/**
 * @brief Returns the GL-private framebuffer record for the given framebuffer.
 */
static inline r_gl_framebuffer_t *R_GL_Framebuffer(const r_framebuffer_t *fb) {
  return (r_gl_framebuffer_t *) fb->backend;
}

/**
 * @brief OpenGL backend entry points. Defined across r_main.c, r_post.c, and
 * r_context.c; wired into the r_backend_t vtable in r_backend_gl.c.
 */

void R_GL_CreateContext(void);
void R_GL_Init(void);
void R_GL_Shutdown(void);
void R_GL_BeginFrame(void);
void R_GL_DrawViewDepth(r_view_t *view);
void R_GL_DrawMainView(r_view_t *view);
void R_GL_DrawPost(const r_view_t *view);
void R_GL_EndFrame(void);
void R_GL_InitView(r_view_t *view);
void R_GL_UpdateContext(void);

void R_GL_UploadImage(r_image_t *image, const void *data);
void R_GL_FreeImage(r_image_t *image);
r_framebuffer_t R_GL_CreateFramebuffer(int32_t width, int32_t height, int32_t attachments);
void R_GL_DestroyFramebuffer(r_framebuffer_t *framebuffer);
void R_GL_BindFont(const char *name, int32_t *cw, int32_t *ch);
int32_t R_GL_StringWidth(const char *s);
void R_GL_Draw2DFill(int32_t x, int32_t y, int32_t w, int32_t h, const color_t color);
void R_GL_Draw2DImage(int32_t x, int32_t y, int32_t w, int32_t h, const r_image_t *image, const color_t color);
void R_GL_Draw2DFramebuffer(int32_t x, int32_t y, int32_t w, int32_t h, const r_framebuffer_t *framebuffer, const color_t color);
size_t R_GL_Draw2DString(int32_t x, int32_t y, const char *s, const color_t color);
void R_GL_Draw2DLines(const int32_t *points, size_t count, const color_t color);

r_model_t *R_GL_LoadModel(const char *name);
void R_GL_LoadSky(void);
void R_GL_CompileAtlas(r_atlas_t *atlas);
void R_GL_DrawPlayerModelView(r_view_t *view);
void R_GL_Screenshot(r_view_t *view);
void R_GL_BeginLoading(void);
void R_GL_EndLoading(void);
