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

#include "r_backend.h"

/**
 * @file
 * @brief The optional Vulkan rendering backend. Compiled only when `BUILD_VULKAN`
 * is defined. At this stage it brings up a `VkInstance` + device and logs the
 * selected GPU; every per-frame and resource entry point is a safe no-op. No
 * swapchain or presentation yet (that arrives in Task 3).
 */

#if BUILD_VULKAN

/**
 * @brief The Vulkan rendering backend vtable.
 */
extern r_backend_t r_backend_vk;

#endif /* BUILD_VULKAN */
