# SP2b — Vulkan Host + Present — Design

Date: 2026-06-19
Status: Draft for review
Branch: `feature/vulkan-backend` (continues SP2a)

## Program context

Second of three build cycles in **Sub-project 2 (Vulkan host + present)** of the Quetoo-RTX
program. SP1 added the `r_backend_t` vtable + de-GL'd the cgame ABI; SP2a extended the seam
(2D draw, image/framebuffer/font resources) and neutralized `r_image_t`/`r_framebuffer_t`.
SP2b adds the **first real Vulkan backend**: a Vulkan device/swapchain that boots the engine
under `r_backend vulkan` and presents a cleared frame. SP2c will make the 2D/UI draw under
Vulkan; SP3+ bring the ray-traced world.

The hybrid strategy stands: adapt the old branch's proven Vulkan plumbing (`feature/vulkan-rtx`
`r_vk.c`, 778 lines: `R_Vk_Init`/`R_Vk_InitSwapchain`/`R_Vk_DrawClear`/`R_Vk_Shutdown`) into a
clean backend behind the SP2a seam — reference, don't drop in wholesale.

## Goal

`quetoo +set r_backend vulkan` boots the full engine on a real Vulkan device + swapchain and
**presents a cleared color frame**, on Windows (RTX 4090). Switching back to `r_backend gl`
(+ `r_restart`) returns to the unchanged GL renderer. The GL path is behavior-preserving.

## Non-goals

- No 2D/HUD/menu rendering under Vulkan (SP2c). Under Vulkan you see a solid clear color.
- No 3D world, no ray tracing (SP3+). RTX capability is detected and logged but unused.
- No new visual features on the GL path.

## Current state (as found)

- `r_backend_t` (SP1+SP2a) dispatches lifecycle/frame + 2D draw + image/framebuffer/font
  resources + window/context creation. The GL backend (`r_backend_gl`) implements all of it;
  `R_SelectBackend` is a stub that always picks GL.
- **Not yet behind the vtable** (still GL-direct, called during boot): `R_LoadModel`,
  `R_LoadSky`, `R_LoadAtlas`/`R_CompileAtlas`, `R_DrawPlayerModelView`, `R_Screenshot`,
  `R_BeginLoading`/`R_EndLoading`. These run during engine init / menu load, so they must be
  dispatched (with safe Vulkan no-ops) for the engine to boot under Vulkan.
- The branch (off upstream main) has **no Vulkan build support**: `configure.ac` has no
  `vulkan` handling; `Quetoo.vs15/build_settings.props` has no Vulkan SDK path. The old
  `r_vk.c`/`r_vk.h` exist only on `feature/vulkan-rtx`.

## Design

### 1. Build gating — optional, auto-detect

- `configure.ac`: detect the Vulkan loader (`AC_CHECK_LIB([vulkan], [vkCreateInstance])` /
  `PKG_CHECK_MODULES`), default the backend ON when present, honor `--enable-vulkan` /
  `--disable-vulkan`. On enable, `AC_DEFINE([BUILD_VULKAN], 1, ...)` and an
  `AM_CONDITIONAL([BUILD_VULKAN], ...)`.
- `Makefile.am`: under `if BUILD_VULKAN`, compile `r_backend_vk.c` + `r_vk_device.c` and add
  `-lvulkan` to the link.
- Windows (`Quetoo.vs15/build_settings.props`): add a `VulkanSDK` include/lib path (from the
  `VULKAN_SDK` env var / a property) and `BUILD_VULKAN` to the preprocessor defs; add the VK
  sources to `librenderer.vcxproj`.
- All Vulkan code is wrapped `#if BUILD_VULKAN`; with no SDK, Quetoo builds GL-only and
  `r_backend_vk` does not exist.

### 2. Backend selection

- Register cvar `r_backend` (string, archived, `CVAR_R_CONTEXT`), values `gl` (default) |
  `vulkan`.
- `R_SelectBackend()` (replacing the SP1 stub):
  - default `r_backend = &r_backend_gl`;
  - `#if BUILD_VULKAN`, if the cvar is `vulkan` and a Vulkan instance/physical device probes
    available, set `r_backend = &r_backend_vk`; if `vulkan` requested but unavailable, keep GL
    and `Com_Warn("Vulkan requested but unavailable; using OpenGL\n")`.
- Switching backends is via the existing `r_restart` path (`CVAR_R_CONTEXT` triggers
  context teardown + re-init through the selected backend's `Init`/`Shutdown`).

### 3. Vulkan host

- `src/client/renderer/r_vk_device.c` / `.h` — adapted from `feature/vulkan-rtx` `r_vk.c`:
  `VkInstance` (extensions via `SDL_Vulkan_GetInstanceExtensions`), physical-device selection
  preferring a discrete/RTX-capable GPU (log device name + RTX availability), `VkDevice` +
  graphics/present queues, `SDL_WINDOW_VULKAN` window + `VkSurfaceKHR`, swapchain
  (format/present-mode/extent), image views, command pool, per-frame command buffers +
  semaphores/fences. A `R_Vk_Probe()` returns whether a usable device exists (for selection).
- `src/client/renderer/r_backend_vk.c` / `.h` — the `r_backend_vk` vtable instance:
  - `Init` → create window+device+swapchain (via `r_vk_device`);
  - `BeginFrame` → acquire next swapchain image (recreate on out-of-date);
  - `EndFrame` → record a clear-to-color render pass and `vkQueuePresentKHR`;
  - `Shutdown` → idle + destroy swapchain/device/instance;
  - `UpdateContext` → recreate swapchain on resize.
  Clear color: a recognizable dark slate (e.g. `0.05, 0.05, 0.08`) so "Vulkan is presenting"
  is unmistakable.

### 4. Full-boot no-op stubs

- Add the remaining renderer entry points to `r_backend_t`: `LoadModel`, `LoadSky`,
  `CompileAtlas`, `DrawPlayerModelView`, `Screenshot`, `BeginLoading`, `EndLoading`
  (match current signatures). Public `R_*` become dispatchers; GL bodies become `R_GL_*`.
- The Vulkan backend implements every non-host member as a **safe no-op** that keeps engine
  state valid without GL/GPU work:
  - `UploadImage`/`CreateFramebuffer`/`BindFont`/`StringWidth`: allocate/return neutral
    handles, sane sizes (e.g. font metrics 0), no GPU upload; `FreeImage`/`DestroyFramebuffer`
    free the neutral record.
  - `Draw2D*`/`DrawMainView`/`DrawViewDepth`/`DrawPost`/`DrawPlayerModelView`: no-ops.
  - `LoadModel`/`LoadSky`/`CompileAtlas`: load CPU data as usual (shared, not GL), skip GPU
    upload; `Screenshot`: no-op; `BeginLoading`/`EndLoading`: no-ops.
- Goal: `R_Init` → media/cgame init → menu state all complete under Vulkan with no GL call,
  and the frame loop presents the clear color.

### 5. Files (anticipated)

- Create: `src/client/renderer/r_vk_device.c` / `.h`, `src/client/renderer/r_backend_vk.c` / `.h`.
- Modify: `r_backend.h` (new vtable members), `r_backend_gl.c`/`.h` (GL impls of the new
  members), `r_main.c`/`r_context.c`/`renderer.h` (dispatchers; `R_SelectBackend`; `r_backend`
  cvar), `r_main.h`.
- Build: `configure.ac`, `src/main/Makefile.am` (or the renderer `Makefile.am`),
  `Quetoo.vs15/build_settings.props` + `librenderer.vcxproj`(`.filters`).
- The boundary guardrail is unaffected (Vulkan code lives in renderer backend TUs).

## Verification

- **Builds:** Linux gpuserv with `--enable-vulkan` (libvulkan + headers present): 0 new
  warnings; and `--disable-vulkan` builds GL-only. Windows VS with Vulkan SDK: builds
  `quetoo`/`cgame`/`game`.
- **Device probe (Linux):** log shows Vulkan instance + physical device (RTX 4090 / device
  name) + RTX availability when `r_backend vulkan` is selected. (Swapchain *present* is not
  reliably testable headless, so present is verified on Windows.)
- **Present (Windows 4090):** `quetoo +set r_backend vulkan` opens a Vulkan window, logs the
  device + swapchain, boots the engine to the menu state, and **presents the clear color** (no
  2D/world), with no crash. A screenshot shows the solid clear color.
- **Backend switch + GL parity:** from the Vulkan session, `r_backend gl; r_restart` returns
  to the full GL render (menu/HUD/world identical to before). The GL path (incl. the
  newly-dispatched model/sky/atlas/player-model entry points) is behavior-preserving — verified
  by the existing 4090 GL parity.
- Renderer remains non-unit-testable; verification = compile + guardrail + the runtime checks
  above.

## Risks & mitigations

- **Unguarded GL on the boot path:** an entry point not yet dispatched would crash under
  Vulkan. Mitigation: enumerate the renderer entry points called during init (grep
  `renderer.h` + cgi usage) and ensure each is a vtable member with a Vulkan no-op; the
  Windows boot test surfaces any missed one as a crash to trace.
- **Swapchain recreation / resize:** out-of-date/suboptimal swapchain must be recreated in
  `BeginFrame`/`UpdateContext`; mishandling hangs or validation-errors. Mitigation: follow the
  old `r_vk.c` recreation path; test windowed resize + fullscreen toggle on the 4090.
- **Selection fallback correctness:** requesting `vulkan` on a box without a device must fall
  back to GL cleanly (not a half-init crash). Mitigation: probe device availability in
  `R_SelectBackend` *before* committing to the Vulkan backend.
- **Windows Vulkan SDK in VS build:** the VS project must find the SDK (`VULKAN_SDK` env).
  Mitigation: drive include/lib off `$(VULKAN_SDK)`; document the dependency; fail clearly if
  unset.
- **Scope creep into SP2c:** keep all Vulkan draw paths as no-ops here; no 2D/world rendering.
