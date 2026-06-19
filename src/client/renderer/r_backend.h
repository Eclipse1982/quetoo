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
 * @brief The rendering backend interface.
 * @details Covers the renderer's lifecycle and per-frame entry points. Exactly
 * one backend exists today (`gl`); a Vulkan backend is added in a later
 * sub-project. The public `R_*` lifecycle/frame functions dispatch through the
 * active backend (`r_backend`).
 */
typedef struct r_backend_s {

  /**
   * @brief The backend name, e.g. "gl".
   */
  const char *name;

  /**
   * @brief Initializes the backend (creates the context and all backend state).
   */
  void (*Init)(void);

  /**
   * @brief Shuts down the backend, freeing all of its resources.
   */
  void (*Shutdown)(void);

  /**
   * @brief Called at the beginning of each render frame.
   */
  void (*BeginFrame)(void);

  /**
   * @brief Renders the view depth pre-pass.
   */
  void (*DrawViewDepth)(r_view_t *view);

  /**
   * @brief Entry point for drawing the main view.
   */
  void (*DrawMainView)(r_view_t *view);

  /**
   * @brief Runs the post-processing pass for the given view.
   */
  void (*DrawPost)(const r_view_t *view);

  /**
   * @brief Called at the end of each render frame.
   */
  void (*EndFrame)(void);

  /**
   * @brief Initializes the view, preparing it for a new frame.
   */
  void (*InitView)(r_view_t *view);

  /**
   * @brief Updates the backend context to reflect the current window state.
   */
  void (*UpdateContext)(void);

  /**
   * @brief Uploads pixel data to the GPU texture backing the given image.
   */
  void (*UploadImage)(r_image_t *image, const void *data);

  /**
   * @brief Frees the GPU resources associated with the given image.
   * @details The public dispatcher preserves the `r_media_t *` signature
   * required by the media system's free callback.
   */
  void (*FreeImage)(r_image_t *image);

  /**
   * @brief Allocates a framebuffer object with the given dimensions and attachment mask.
   */
  r_framebuffer_t (*CreateFramebuffer)(int32_t width, int32_t height, int32_t attachments);

  /**
   * @brief Destroys a framebuffer object and all of its GPU attachments.
   */
  void (*DestroyFramebuffer)(r_framebuffer_t *framebuffer);

  /**
   * @brief Binds the named font as the active font, returning its character dimensions.
   */
  void (*BindFont)(const char *name, int32_t *cw, int32_t *ch);

  /**
   * @brief Returns the rendered pixel width of the string using the active font.
   */
  int32_t (*StringWidth)(const char *s);

  /**
   * @brief Draws a solid color rectangle at the specified screen position.
   */
  void (*Draw2DFill)(int32_t x, int32_t y, int32_t w, int32_t h, const color_t color);

  /**
   * @brief Draws a 2D image or atlas image at the specified screen rectangle.
   */
  void (*Draw2DImage)(int32_t x, int32_t y, int32_t w, int32_t h, const r_image_t *image, const color_t color);

  /**
   * @brief Draws a framebuffer color attachment as a 2D image at the specified screen rectangle.
   */
  void (*Draw2DFramebuffer)(int32_t x, int32_t y, int32_t w, int32_t h, const r_framebuffer_t *framebuffer, const color_t color);

  /**
   * @brief Draws a null-terminated string at the specified screen position.
   */
  size_t (*Draw2DString)(int32_t x, int32_t y, const char *s, const color_t color);

  /**
   * @brief Draws a polyline through the given screen-space point list.
   */
  void (*Draw2DLines)(const int32_t *points, size_t count, const color_t color);

  /**
   * @brief Loads (or returns a cached) model by name.
   */
  r_model_t *(*LoadModel)(const char *name);

  /**
   * @brief Loads the sky cubemap specified in worldspawn.
   */
  void (*LoadSky)(void);

  /**
   * @brief Uploads the atlas image to the GPU and generates mipmaps.
   */
  void (*CompileAtlas)(r_atlas_t *atlas);

  /**
   * @brief Draws the player model preview into its off-screen framebuffer.
   */
  void (*DrawPlayerModelView)(r_view_t *view);

  /**
   * @brief Captures a screenshot to the user's directory, if requested.
   */
  void (*Screenshot)(r_view_t *view);

  /**
   * @brief Prepares the media subsystem for a new loading pass.
   */
  void (*BeginLoading)(void);

  /**
   * @brief Frees stale media that was not retained during the loading pass.
   */
  void (*EndLoading)(void);
} r_backend_t;

/**
 * @brief The active rendering backend. Never NULL after `R_SelectBackend`.
 */
extern r_backend_t *r_backend;

/**
 * @brief Selects the active rendering backend.
 * @details Only the OpenGL backend exists today; a cvar-driven selector will
 * be added alongside the second backend.
 */
void R_SelectBackend(void);
