# SP2b — Vulkan Host + Present Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `quetoo +set r_backend vulkan` boots the full engine on a real Vulkan device + swapchain and presents a cleared color frame on the RTX 4090, with the OpenGL path unchanged.

**Architecture:** Finish dispatching the remaining renderer entry points through the SP1/SP2a `r_backend_t` vtable (GL keeps working); add an optional, auto-detected Vulkan backend (`r_backend_vk`) selected by the `r_backend` cvar, whose host (device/swapchain/present) is adapted from the old branch's proven `r_vk.c` and whose every non-host vtable member is a safe no-op so the engine boots under Vulkan to a cleared frame.

**Tech Stack:** C (gnu17), Vulkan (`libvulkan` + headers), SDL3 (`SDL_WINDOW_VULKAN`/`SDL_Vulkan_*`), OpenGL 4.1 (unchanged GL backend), autotools (Linux) + Visual Studio/ClangCL + LunarG Vulkan SDK (Windows).

## Global Constraints

- Code style (CONTRIBUTING.md): 2 spaces, no tabs; braces same line; **always brace** bodies; module prefixes (`r_` renderer); match surrounding `snake_case`.
- **OpenGL path is behavior-preserving.** No GL output change; GL remains the default backend. No 2D/HUD/world rendering under Vulkan (SP2c+); under Vulkan only a clear color is presented.
- **Optional, auto-detected Vulkan.** All Vulkan code is `#if BUILD_VULKAN`. With no Vulkan SDK the project builds GL-only and `r_backend_vk` does not exist; `r_backend vulkan` then falls back to GL with a warning.
- No AI attribution in commits/PRs ([[no-ai-attribution-in-commits-prs]]).
- **Build/verify loop (Linux, gpuserv RTX 4090):** deps Objectively `c3552a7`+classForName fix / MVC `0e22ae7`. gpuserv needs `libvulkan-dev` + Vulkan headers + SDL3 Vulkan support (controller verifies/installs). Transfer via `git bundle` → `scp` → clone. Build both ways: `./configure --enable-vulkan` and `./configure --disable-vulkan`; real binary `src/main/quetoo`.
- **Build/verify loop (Windows):** MSBuild ClangCL x64 Release, `quetoo_all.sln /t:quetoo;cgame;game /p:PostBuildEventUseInBuild=false`. Needs the **LunarG Vulkan SDK** (`%VULKAN_SDK%`). Runtime uses the consistent dep set (Objectively `c3552a7`+classForName fix + MVC `0e22ae7`); assemble into `C:\Games\Quetoo-parity`.
- **Controller-run builds:** implementers write code + run the local guardrail + commit; the controller runs the gpuserv builds and the Windows/4090 runtime checks (GPU not subagent-drivable).
- Verification = compile (both gating modes) + boundary guardrail + the runtime checks; renderer is not unit-testable.
- **Salvage source:** the old Vulkan plumbing is on branch `feature/vulkan-rtx`: `git show feature/vulkan-rtx:src/client/renderer/r_vk.c` (778 lines) and `:src/client/renderer/r_vk.h`. Adapt `R_Vk_Init`/`R_Vk_InitSwapchain`/`R_Vk_DrawClear`/`R_Vk_Shutdown` and the `r_vk_t` struct — reference, don't drop in wholesale.

---

### Task 1: Dispatch the remaining renderer entry points (GL, behavior-preserving)

Finish the seam so the Vulkan backend can no-op these. GL behavior unchanged.

**Files:**
- Modify: `src/client/renderer/r_backend.h` (new vtable members)
- Modify: `src/client/renderer/r_backend_gl.h`/`r_backend_gl.c` (`R_GL_*` bodies + registration)
- Modify: `src/client/renderer/r_model.c` (`R_LoadModel`), `r_sky.c` (`R_LoadSky`), `r_atlas.c` (`R_CompileAtlas`), `r_main.c` (`R_DrawPlayerModelView`), `r_image.c` (`R_Screenshot`), `r_media.c` (`R_BeginLoading`/`R_EndLoading`) + their headers — public fns become dispatchers; bodies become `R_GL_*`

**Interfaces:**
- Produces vtable members (added to `r_backend_t`), matching the current signatures:
```c
r_model_t *(*LoadModel)(const char *name);
void (*LoadSky)(void);
void (*CompileAtlas)(r_atlas_t *atlas);
void (*DrawPlayerModelView)(r_view_t *view);
void (*Screenshot)(r_view_t *view);
void (*BeginLoading)(void);
void (*EndLoading)(void);
```

- [ ] **Step 1: Audit which entry points touch GL/GPU**

Run: `grep -nE "gl[A-Z]|R_GL_Image|glCreate|glGen|glBind" src/client/renderer/r_model.c src/client/renderer/r_sky.c src/client/renderer/r_atlas.c`. Confirm `R_LoadModel`/`R_LoadSky`/`R_CompileAtlas` perform GPU uploads (so a Vulkan no-op is needed); `R_LoadAtlas`/`R_LoadAtlasImage` build CPU structures only (leave them — only `R_CompileAtlas` uploads). Note findings in the report.

- [ ] **Step 2: Add the seven members to `r_backend_t`** in `r_backend.h` (signatures above) with doc-comments in the file's style.

- [ ] **Step 3: Rename GL bodies to `R_GL_*` and register them**

For each function, rename the body to `R_GL_<Name>` (e.g. `R_GL_LoadModel`), declare in `r_backend_gl.h`, and add to the `r_backend_gl` struct initializer in `r_backend_gl.c`.

- [ ] **Step 4: Make the public entries dispatchers**, e.g.:

```c
r_model_t *R_LoadModel(const char *name) { return r_backend->LoadModel(name); }
void R_DrawPlayerModelView(r_view_t *view) { r_backend->DrawPlayerModelView(view); }
void R_BeginLoading(void) { r_backend->BeginLoading(); }
```

- [ ] **Step 5: Build + guardrail (controller)** — gpuserv `./configure && make -j` (GL-only; Vulkan not added yet). Expected `EXIT_0`, 0 new warnings; `bash scripts/check-renderer-boundary.sh` clean.

- [ ] **Step 6: Commit**

```bash
git add src/client/renderer/r_backend.h src/client/renderer/r_backend_gl.h src/client/renderer/r_backend_gl.c src/client/renderer/r_model.c src/client/renderer/r_model.h src/client/renderer/r_sky.c src/client/renderer/r_sky.h src/client/renderer/r_atlas.c src/client/renderer/r_atlas.h src/client/renderer/r_main.c src/client/renderer/r_image.c src/client/renderer/r_media.c src/client/renderer/r_media.h
git commit -m "renderer: dispatch model/sky/atlas/player-model/screenshot/loading via r_backend"
```

---

### Task 2: Build gating + selectable Vulkan backend skeleton (no present yet)

Add the optional Vulkan toolchain wiring, the `r_backend` cvar, selection with GL fallback, and an `r_backend_vk` whose `Init` creates a `VkInstance` + picks a device and logs it; every other member is a safe no-op. No swapchain/present yet (that's Task 3).

**Files:**
- Create: `src/client/renderer/r_backend_vk.h`, `src/client/renderer/r_backend_vk.c`
- Create: `src/client/renderer/r_vk_device.h`, `src/client/renderer/r_vk_device.c` (instance + physical-device pick + probe; swapchain added in Task 3)
- Modify: `configure.ac`, `src/main/Makefile.am` (or renderer `Makefile.am`)
- Modify: `Quetoo.vs15/build_settings.props`, `Quetoo.vs15/libs/librenderer.vcxproj`(`.filters`)
- Modify: `src/client/renderer/r_backend_gl.c` (`R_SelectBackend`), `src/client/renderer/r_main.c` (register `r_backend` cvar)

**Interfaces:**
- Produces (in `r_backend_vk.h`, guarded `#if BUILD_VULKAN`): `extern r_backend_t r_backend_vk;`
- Produces (in `r_vk_device.h`): `bool R_Vk_Probe(void);` (true if a usable Vulkan instance+device exists), `void R_Vk_Init(SDL_Window *window);`, `void R_Vk_Shutdown(void);`, and an `r_vk_t` state struct (adapted from the old `r_vk.h`).
- Consumes: the full `r_backend_t` member set from SP1/SP2a/Task 1.

- [ ] **Step 1: configure.ac — auto-detect Vulkan**

After the existing `PKG_CHECK_MODULES` block (~line 164), add:

```m4
AC_ARG_ENABLE([vulkan],
  [AS_HELP_STRING([--enable-vulkan], [build the Vulkan rendering backend (default: auto)])],
  [enable_vulkan=$enableval], [enable_vulkan=auto])

have_vulkan=no
AS_IF([test "x$enable_vulkan" != "xno"], [
  AC_CHECK_LIB([vulkan], [vkCreateInstance],
    [AC_CHECK_HEADER([vulkan/vulkan.h], [have_vulkan=yes], [have_vulkan=no])],
    [have_vulkan=no])
])
AS_IF([test "x$enable_vulkan" = "xyes" -a "x$have_vulkan" = "xno"],
  [AC_MSG_ERROR([--enable-vulkan given but libvulkan/headers not found])])
AS_IF([test "x$have_vulkan" = "xyes"], [
  AC_DEFINE([BUILD_VULKAN], [1], [Define to 1 to build the Vulkan rendering backend.])
  VULKAN_LIBS="-lvulkan"
  AC_SUBST([VULKAN_LIBS])
])
AM_CONDITIONAL([BUILD_VULKAN], [test "x$have_vulkan" = "xyes"])
```

- [ ] **Step 2: Makefile.am — conditional sources + link**

In the renderer sources list, add (mirroring how `r_backend_gl.c` is listed) under a conditional:

```make
if BUILD_VULKAN
librenderer_la_SOURCES += r_backend_vk.c r_backend_vk.h r_vk_device.c r_vk_device.h
endif
```
and add `$(VULKAN_LIBS)` to the renderer/client link flags (mirror where `$(OPENAL_LIBS)` etc. are added). (Find the exact automake variable names by grepping `r_backend_gl.c` and `_LDADD`/`_LIBADD` in the Makefile.am.)

- [ ] **Step 3: Windows VS — Vulkan SDK + BUILD_VULKAN**

In `Quetoo.vs15/build_settings.props`: add `<QuetooVulkanIncludePath>$(VULKAN_SDK)\Include</QuetooVulkanIncludePath>` and `<QuetooVulkanLibraryPath>$(VULKAN_SDK)\Lib</QuetooVulkanLibraryPath>`, append them to `QuetooFullIncludePath`/`QuetooFullLibraryPath`, add `BUILD_VULKAN` to `<PreprocessorDefinitions>`, and add `vulkan-1.lib` to the linker additional dependencies. Add `r_backend_vk.c`/`.h` and `r_vk_device.c`/`.h` to `librenderer.vcxproj` + `.filters`.

- [ ] **Step 4: `r_vk_device.c/.h` — instance + device + probe**

Adapt from `git show feature/vulkan-rtx:src/client/renderer/r_vk.c` (the `R_Vk_Init` instance/physical-device portions) into `r_vk_device.c`, all under `#if BUILD_VULKAN`. Implement: `R_Vk_Probe()` (try create a temporary `VkInstance`, enumerate physical devices, return true if ≥1 with graphics+present; destroy it), `R_Vk_Init(SDL_Window *)` (real `VkInstance` via `SDL_Vulkan_GetInstanceExtensions`, pick discrete/RTX-preferring device, log `Com_Print("Vulkan device: %s\n", ...)` + RTX availability, create `VkDevice`+queues), `R_Vk_Shutdown()`. Define the `r_vk_t` struct (subset of the old one: instance, physical/logical device, queues — swapchain fields added Task 3).

- [ ] **Step 5: `r_backend_vk.c/.h` — vtable instance, host Init + no-op everything else**

Under `#if BUILD_VULKAN`, define `r_backend_vk` filling EVERY `r_backend_t` member. `Init` → create the `SDL_WINDOW_VULKAN` window (see Task 3 for the window; for now `R_Vk_Init`), log device; `Shutdown` → `R_Vk_Shutdown`. Every other member is a safe no-op:

```c
static void R_VK_BeginFrame(void) {}
static void R_VK_EndFrame(void) {}                 // present added in Task 3
static void R_VK_DrawMainView(r_view_t *view) {}
static void R_VK_DrawViewDepth(r_view_t *view) {}
static void R_VK_DrawPost(const r_view_t *view) {}
static void R_VK_InitView(r_view_t *view) {}
static void R_VK_UpdateContext(void) {}
static void R_VK_Draw2DFill(int32_t x, int32_t y, int32_t w, int32_t h, const color_t c) {}
// ...all Draw2D* / DrawPlayerModelView: empty
static void R_VK_UploadImage(r_image_t *image, const void *data) {
  if (!image->backend) { image->backend = Mem_TagMalloc(1, MEM_TAG_RENDERER); } // non-NULL sentinel
}
static void R_VK_FreeImage(r_image_t *image) { if (image->backend) { Mem_Free(image->backend); image->backend = NULL; } }
static r_framebuffer_t R_VK_CreateFramebuffer(int32_t w, int32_t h, int32_t a) {
  r_framebuffer_t fb = { .width = w, .height = h };
  fb.backend = Mem_TagMalloc(1, MEM_TAG_RENDERER);
  return fb;
}
static void R_VK_DestroyFramebuffer(r_framebuffer_t *fb) { if (fb->backend) { Mem_Free(fb->backend); } }
static void R_VK_BindFont(const char *name, int32_t *cw, int32_t *ch) { if (cw) { *cw = 0; } if (ch) { *ch = 0; } }
static int32_t R_VK_StringWidth(const char *s) { return 0; }
static r_model_t *R_VK_LoadModel(const char *name) { return R_LoadModel_Shared(name); } // CPU load, skip GPU upload — see note
static void R_VK_LoadSky(void) {}
static void R_VK_CompileAtlas(r_atlas_t *atlas) {}
static void R_VK_DrawPlayerModelView(r_view_t *view) {}
static void R_VK_Screenshot(r_view_t *view) {}
static void R_VK_BeginLoading(void) {}
static void R_VK_EndLoading(void) {}
```
**Note on `LoadModel`/`LoadSky`/`CompileAtlas`:** these must still load the CPU/shared model data (so cgame/menu logic gets a valid `r_model_t`), just skip the GPU upload. Factor the existing GL body into `<shared CPU load>` + `<GL upload>`; the Vulkan version calls the shared CPU load and returns the model. The implementer factors this minimally; if the GL body can't be cleanly split, report it and the controller will advise (acceptable interim: Vulkan `LoadModel` calls the shared loader and skips upload).

- [ ] **Step 6: `R_SelectBackend` + `r_backend` cvar**

In `r_main.c` register the cvar (near the other `r_*` cvars):
```c
r_backend = Cvar_Add("r_backend", "gl", CVAR_ARCHIVE | CVAR_R_CONTEXT, "The rendering backend: \"gl\" or \"vulkan\".");
```
(declare `cvar_t *r_backend;` appropriately — note the cvar pointer name must not collide with the `r_backend_t *r_backend` backend pointer; name the cvar `r_backend_cvar` if needed and use that.) Update `R_SelectBackend` in `r_backend_gl.c`:
```c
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
```

- [ ] **Step 7: Build both gating modes (controller)**

gpuserv: confirm `libvulkan-dev` present (controller installs if missing). `./configure --enable-vulkan && make -j` → `EXIT_0`, 0 new warnings, binary links `libvulkan`. Then `./configure --disable-vulkan && make -j` → `EXIT_0` (GL-only, no vk sources). Guardrail clean.

- [ ] **Step 8: Commit**

```bash
git add configure.ac src/main/Makefile.am Quetoo.vs15 src/client/renderer/r_backend_vk.c src/client/renderer/r_backend_vk.h src/client/renderer/r_vk_device.c src/client/renderer/r_vk_device.h src/client/renderer/r_backend_gl.c src/client/renderer/r_main.c
git commit -m "renderer: optional Vulkan backend skeleton (device probe + selection), no present"
```

---

### Task 3: Vulkan swapchain + present a cleared frame

Make `r_backend_vk` actually present.

**Files:**
- Modify: `src/client/renderer/r_vk_device.c`/`.h` (window/surface/swapchain/command/sync, `R_Vk_DrawClear`)
- Modify: `src/client/renderer/r_backend_vk.c` (`Init` creates the Vulkan window+swapchain; `BeginFrame`/`EndFrame`/`UpdateContext` real)

**Interfaces:**
- Produces (in `r_vk_device.h`): `void R_Vk_InitSwapchain(SDL_Window *);`, `void R_Vk_DestroySwapchain(void);`, `void R_Vk_DrawClear(float r, float g, float b);` (acquire → clear render pass → present; recreate on out-of-date), `void R_Vk_RecreateSwapchain(void);`, and the `SDL_Window *` creation helper for `SDL_WINDOW_VULKAN`.

- [ ] **Step 1: Create the Vulkan window + surface in `Init`**

In `r_backend_vk.c` `Init`: create the SDL window with `SDL_WINDOW_VULKAN` (mirror the GL window flags/size/title logic from `R_GL_CreateContext`, swapping `SDL_WINDOW_OPENGL`→`SDL_WINDOW_VULKAN`, no `SDL_GL_*`), then `R_Vk_Init(window)` (instance/device/surface) and `R_Vk_InitSwapchain(window)`.

- [ ] **Step 2: Swapchain + present (adapt old `r_vk.c`)**

Adapt `R_Vk_InitSwapchain`/`R_Vk_DrawClear`/`R_Vk_DestroySwapchain` from `feature/vulkan-rtx:src/client/renderer/r_vk.c`: swapchain (surface format/present-mode/extent), image views, a clear render pass + framebuffers, command pool, per-frame command buffers + image-available/render-finished semaphores + in-flight fences. `R_Vk_DrawClear(r,g,b)` does acquire → (recreate on `VK_ERROR_OUT_OF_DATE_KHR`) → record clear → submit → present.

- [ ] **Step 3: Wire frame loop**

`R_VK_BeginFrame` → no-op or begin acquire bookkeeping; `R_VK_EndFrame` → `R_Vk_DrawClear(0.05f, 0.05f, 0.08f)` (the dark-slate clear color); `R_VK_UpdateContext` → `R_Vk_RecreateSwapchain()` on resize. `Shutdown` → `vkDeviceWaitIdle` + `R_Vk_DestroySwapchain` + `R_Vk_Shutdown` + destroy window.

- [ ] **Step 4: Build (controller)** — gpuserv `--enable-vulkan` `EXIT_0`, 0 new warnings; guardrail clean. (Present is verified on Windows in Task 4 — headless present is unreliable.)

- [ ] **Step 5: Commit**

```bash
git add src/client/renderer/r_vk_device.c src/client/renderer/r_vk_device.h src/client/renderer/r_backend_vk.c
git commit -m "renderer: Vulkan swapchain + present a cleared frame"
```

---

### Task 4: Boot-under-Vulkan hardening + Windows 4090 verification

**Files:** code fixes only if the boot test reveals an unguarded GL path; otherwise none.

- [ ] **Step 1: Build on Windows (controller)**

Ensure `%VULKAN_SDK%` is set (LunarG SDK installed). Build `quetoo_all.sln /t:quetoo;cgame;game /p:Configuration=Release /p:Platform=x64 /p:PostBuildEventUseInBuild=false`. Expected: 0 errors, `BUILD_VULKAN` defined, `quetoo.exe` links `vulkan-1`.

- [ ] **Step 2: Run under Vulkan on the 4090 (controller)**

Assemble the consistent runtime in `C:\Games\Quetoo-parity` (Objectively `c3552a7`+classForName fix, MVC `0e22ae7`, the new `quetoo.exe`/`cgame.dll`/`game.dll`). Launch `quetoo.exe +set r_backend vulkan +set r_fullscreen 1`. Expected: a Vulkan window opens; log shows the Vulkan device (RTX 4090) + swapchain; the engine boots to the menu state and **presents the dark-slate clear color** (no 2D/world); no crash, no dump.

- [ ] **Step 3: Trace any boot crash to its entry point**

If it crashes/dumps before presenting, parse the minidump (raw MINIDUMP streams → exception address + crash-time stack; resolve with `VC\Tools\Llvm\x64\bin\llvm-symbolizer.exe --obj=<dll> --relative-address <rva>`) to find the unguarded GL call, add it as a vtable member with a Vulkan no-op (Task 1 pattern), rebuild, retest. Repeat until it presents.

- [ ] **Step 4: Verify backend switch + GL parity**

In the running session (or relaunch), set `r_backend gl; r_restart` → the full GL renderer returns (menu/HUD/world identical). Then relaunch default (GL) and confirm the GL path (incl. the newly-dispatched entry points) renders exactly as the SP2a build. Screenshot both (Vulkan clear color; GL full render).

- [ ] **Step 5: Commit any hardening fixes**

```bash
git add -A
git commit -m "renderer: guard remaining boot-path entry points for the Vulkan backend"
```
(If no fixes were needed, skip — Task 4 is verification.)

---

## Self-Review

**Spec coverage:**
- Build gating (auto-detect, `--enable/--disable-vulkan`, Windows SDK, GL-only fallback) → Task 2. ✓
- `r_backend` cvar + selection + GL fallback → Task 2. ✓
- Vulkan host (device → Task 2; swapchain/present → Task 3). ✓
- Full-boot no-op stubs (remaining entry points dispatched → Task 1; Vulkan no-ops → Task 2; boot hardening → Task 4). ✓
- Verification (both build modes, device probe, Windows present, GL switch/parity) → Tasks 2–4. ✓

**Placeholder scan:** The heavy device/swapchain/present code is specified as "adapt these named functions from `feature/vulkan-rtx:r_vk.c`" rather than transcribed — that file is 778 lines of proven Vulkan boilerplate; naming the exact functions + the `#if BUILD_VULKAN` wrapper + the integration points is the actionable spec, and the controller build catches any adaptation error. New small artifacts (cvar, `R_SelectBackend`, vtable members, build-gating m4/make/props, the no-op skeleton) are complete code. The `R_VK_LoadModel` "see note" is resolved in Step 5's note (shared CPU load, skip GPU upload). No TBD/TODO.

**Type consistency:** vtable member signatures (Task 1) match the current public signatures and the `R_VK_*`/`R_GL_*` impls (Task 2). `r_backend_vk` (the `r_backend_t` instance) vs the `r_backend` cvar pointer name collision is explicitly flagged (use `r_backend_cvar`). `R_Vk_Init`/`R_Vk_InitSwapchain`/`R_Vk_DrawClear`/`R_Vk_Shutdown` names match the old `r_vk.c` and are used consistently across Tasks 2–3.

**Note for implementer:** line numbers drift; locate by symbol. Correctness rests on compiling in both gating modes + the boundary guardrail + the Windows/4090 runtime checks, not unit tests.
