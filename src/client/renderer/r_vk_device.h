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

/**
 * @file
 * @brief Vulkan device bring-up: instance creation, physical-device selection,
 * logical-device + queue creation, and a lightweight probe used by the backend
 * selector. The entire translation unit compiles only when `BUILD_VULKAN` is
 * defined (via the `--enable-vulkan` configure option), so default OpenGL builds
 * are unaffected. Swapchain / present arrive in a later sub-project (Task 3).
 */

#if BUILD_VULKAN

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

/**
 * @brief The Vulkan device context. Mirrors how `r_context_t` owns the OpenGL
 * context, but for the Vulkan device. Populated by `R_Vk_Init`. Swapchain and
 * per-frame fields are intentionally absent here; they are added in Task 3.
 */
typedef struct {
  /**
   * @brief The Vulkan instance.
   */
  VkInstance instance;

  /**
   * @brief The presentation surface, created from the SDL window.
   */
  VkSurfaceKHR surface;

  /**
   * @brief The selected physical device (GPU).
   */
  VkPhysicalDevice physical_device;

  /**
   * @brief Cached properties of the selected physical device.
   */
  VkPhysicalDeviceProperties physical_device_properties;

  /**
   * @brief The logical device.
   */
  VkDevice device;

  /**
   * @brief The graphics queue family index.
   */
  uint32_t graphics_queue_family;

  /**
   * @brief The presentation queue family index.
   */
  uint32_t present_queue_family;

  /**
   * @brief The graphics queue.
   */
  VkQueue graphics_queue;

  /**
   * @brief The presentation queue.
   */
  VkQueue present_queue;

  /**
   * @brief True if the selected device exposes the hardware ray tracing
   * extensions, i.e. the RTX lighting path is available on this GPU.
   */
  _Bool rtx;

  /**
   * @brief The number of frames that may be recorded concurrently.
   */
#define R_VK_MAX_FRAMES_IN_FLIGHT 2

  /**
   * @brief The presentation swapchain and its surface format / extent.
   */
  VkSwapchainKHR swapchain;
  VkFormat swapchain_format;
  VkExtent2D swapchain_extent;

  /**
   * @brief The swapchain color images and their views (one per image), and the
   * framebuffers wrapping them for the render pass.
   */
  uint32_t swapchain_image_count;
  VkImage *swapchain_images;
  VkImageView *swapchain_image_views;
  VkFramebuffer *framebuffers;

  /**
   * @brief The render pass used to clear and present a frame.
   */
  VkRenderPass render_pass;

  /**
   * @brief The command pool and per-frame primary command buffers.
   */
  VkCommandPool command_pool;
  VkCommandBuffer command_buffers[R_VK_MAX_FRAMES_IN_FLIGHT];

  /**
   * @brief Per-frame synchronization primitives.
   */
  VkSemaphore image_available[R_VK_MAX_FRAMES_IN_FLIGHT];
  VkSemaphore render_finished[R_VK_MAX_FRAMES_IN_FLIGHT];
  VkFence in_flight[R_VK_MAX_FRAMES_IN_FLIGHT];

  /**
   * @brief The frame-in-flight index, in `[0, R_VK_MAX_FRAMES_IN_FLIGHT)`.
   */
  uint32_t current_frame;

  /**
   * @brief The SDL window backing the surface and swapchain. Retained so the
   * swapchain can be recreated (on resize / out-of-date) without re-plumbing the
   * window through every call site.
   */
  SDL_Window *window;
} r_vk_t;

extern r_vk_t r_vk;

/**
 * @brief Lightweight, side-effect-free probe used by `R_SelectBackend`.
 * @return True if a usable Vulkan instance and a device with a graphics queue
 * can be created on this system. Creates and destroys a temporary instance; it
 * does not touch the global `r_vk` state.
 */
_Bool R_Vk_Probe(void);

/**
 * @brief Initializes the Vulkan device: instance, surface, physical-device
 * selection (with RTX detection), and the logical device + queues. Swapchain
 * and frame submission arrive in Task 3.
 */
void R_Vk_Init(SDL_Window *window);

/**
 * @brief Brings up the swapchain and everything required to present frames: image
 * views, render pass, framebuffers, command buffers, and synchronization. Must be
 * called after `R_Vk_Init`. The window is retained in `r_vk.window` for later
 * recreation.
 */
void R_Vk_InitSwapchain(SDL_Window *window);

/**
 * @brief Destroys the swapchain and all of its dependent resources (image views,
 * render pass, framebuffers, command pool, sync primitives). The device, surface,
 * and instance remain valid. Idempotent on partially-created state.
 */
void R_Vk_DestroySwapchain(void);

/**
 * @brief Waits for the device to idle, destroys the current swapchain, and rebuilds
 * it from the retained window's current size. Safe to call on resize or after a
 * `VK_ERROR_OUT_OF_DATE_KHR`.
 */
void R_Vk_RecreateSwapchain(void);

/**
 * @brief Records and submits a frame that clears the swapchain image to the given
 * color and presents it: acquire (recreate on out-of-date) → clear render pass →
 * submit → present (recreate on out-of-date / suboptimal).
 */
void R_Vk_DrawClear(float r, float g, float b);

/**
 * @brief Tears down the Vulkan device in reverse order of creation.
 */
void R_Vk_Shutdown(void);

#endif /* BUILD_VULKAN */
