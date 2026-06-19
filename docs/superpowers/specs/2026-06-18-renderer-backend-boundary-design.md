# Renderer Backend Boundary — Design (Sub-project 1)

Date: 2026-06-18
Status: Draft for review
Branch: `feature/renderer-backend` (based on `jdolan/quetoo` `upstream/main`)

## Program context (why this exists)

The larger goal is to bring **Q2RTX's full feature set** (path-traced global
illumination, A-SVGF denoising, PBR materials, ray-traced reflections/refraction,
physical sky/sun, volumetrics, tone-mapping/bloom) to Quetoo. Quetoo's renderer is
OpenGL 4.1 core, which has no hardware ray tracing, so the end state requires a
Vulkan renderer using `VK_KHR_ray_tracing`.

**Strategy: hybrid.** Reuse Q2RTX's GPU-side pipeline near-verbatim (its GPL GLSL
path tracer, A-SVGF denoiser, tone-mapping and sky shaders — the proven, hard,
research-grade code), but write a **clean, Quetoo-native Vulkan host + adapter** for
everything engine-facing (device/swapchain, acceleration-structure building from
Quetoo geometry, material→PBR mapping, light extraction, camera, compositing).

**Decomposition (each its own spec → plan → build cycle):**

1. **Renderer backend boundary** ← *this spec*. Pure refactor, no RT. Make the
   renderer pluggable; de-GL the cgame ABI. Designed to be **upstreamable to jdolan**
   on its own merits.
2. Vulkan host + present (device, swapchain, draw existing 2D/HUD/UI under Vulkan).
3. Minimal path tracer (acceleration structures from BSP, primary rays + direct
   lighting, no denoise).
4. Q2RTX denoiser + indirect GI (port A-SVGF, indirect bounces).
5. Materials/PBR + reflections/refraction + sky/volumetrics + tone-mapping/bloom.

A prior attempt built a Vulkan backend bottom-up and tangled GL assumptions through
the engine. The lesson encoded here: **establish the boundary first, with a
guardrail that prevents GL from leaking back across it.**

## Goal

Introduce a renderer **backend abstraction** so the existing OpenGL renderer is one
implementation behind a defined interface, and a future Vulkan-RT backend can be a
second implementation — without GL types or assumptions leaking into the client or
cgame. Ship as a standalone refactor with **zero behavior change**: GL renders
exactly as today on Windows (RTX 4090) and Linux.

## Non-goals

- No Vulkan, no ray tracing, no new rendering features. (Sub-projects 2+.)
- No change to *what* the GL backend draws or how it looks.
- No gameplay, netcode, or asset changes.

## Current architecture (as found)

Two seams already exist; neither is backend-neutral.

**cgame ↔ renderer:** cgame is a loaded module that talks to the engine only through
the `cgame_import_t` table (`cgi`). **cgame makes zero direct `R_*` calls** — verified
by grep. The renderer surface exposed via `cgi` includes:

- Scene submission (backend-neutral data already): `InitView`, `AddEntity`,
  `AddLight`, `AddSprite`, `AddBeam`, `AddDecal`, `DrawPlayerModelView`,
  `CulludeBox`, `CulludeSphere`, and the shared `r_view_t *view`.
- Resources: `CreateFramebuffer`, `DestroyFramebuffer`, `LoadImage`,
  `LoadAtlasImage`, `CreateAnimation`, `LoadModel`, `WorldModel`.
- 2D: `Draw2DFill`, `Draw2DImage`, `Draw2DFramebuffer`, `Draw2DString`, `BindFont`,
  `StringWidth`.
- 3D debug: `Draw3DLines`, `Draw3DBox`.

**The coupling is in the types, not the call structure.** These signatures leak GL:
`GLint` (coordinates, sizes, font metrics), `GLenum` (`Draw3DLines` mode, documented
as `GL_LINE_STRIP`/`GL_LINES`), and doc-comments describing `r_framebuffer_t` as an
"OpenGL framebuffer". cgame includes `r_gl.h` transitively to get these.

**client ↔ renderer:** the client (`cl_*`) calls a fixed set of entry points:
`R_Init`, `R_Shutdown`, `R_UpdateContext`, `R_BeginLoading`, `R_EndLoading`,
`R_BeginFrame`, `R_DrawMainView`, `R_DrawViewDepth`, `R_DrawPost`, `R_EndFrame`,
`R_InitView`, `R_LoadImage`, `R_LoadModel`, `R_LoadSky`, `R_LoadAtlas`,
`R_LoadAtlasImage`, `R_CompileAtlas`, `R_BindFont`, `R_Screenshot`. Context/window
creation lives in `r_context.c` (SDL3 GL context).

## Design

### 1. Backend vtable: `r_backend_t`

A struct of function pointers grouping the surface above:

- **Lifecycle/context:** `CreateContext` (window + device), `UpdateContext`,
  `Init`, `Shutdown`.
- **Frame:** `BeginFrame`, `DrawMainView`, `DrawViewDepth`, `DrawPost`, `EndFrame`
  (present).
- **Resources:** image upload/free, model upload/free, framebuffer create/destroy,
  font bind + metrics, atlas compile, screenshot readback.
- **2D/3D draw:** fill, image, framebuffer blit, string, lines, box.

Scene description stays as plain data: cgame fills `r_view_t` via the `Add*`
functions (which only append to arrays); the active backend consumes the view in
`DrawMainView`. No vtable entry is needed per scene element.

The public `R_*` functions become **thin dispatchers** to `r_backend->Fn`. A global
`r_backend_t *r_backend` is selected once at init. The GL implementation is
`r_backend_gl` (the existing code, regrouped to fill the vtable; minimal logic
movement, mostly wiring).

`r_backend` is chosen by a cvar `r_backend` (values: `gl`; `vulkan` is added in
sub-project 2). Unknown/unsupported values fall back to `gl`.

### 2. De-GL the public ABI

In `cgame.h` and the shared renderer types cgame can see:

- `GLint` → `int32_t` for all coordinate/size/metric parameters
  (`Draw2D*`, `CreateFramebuffer`, `BindFont`, `StringWidth`).
- `GLenum` mode in `Draw3DLines` → a neutral enum `r_draw_arrays_mode_t`
  (`R_DRAW_LINES`, `R_DRAW_LINE_STRIP`, `R_DRAW_LINE_LOOP`), mapped to GL inside the
  GL backend.
- Re-document `r_framebuffer_t` as an opaque "render target" handle; ensure cgame
  never reads GL-specific fields. Move any GL fields of shared structs behind the
  backend (or into a backend-private extension) if cgame currently needs only a
  handle.

This is the only change that touches the cgame ABI; cgame is rebuilt against it.
Because cgame makes no direct `R_*` calls, no cgame logic changes — only type names
in signatures it consumes.

### 3. Boundary hygiene (the guardrail)

- `r_gl.h` / glad headers are included **only** by GL-backend translation units
  (`r_backend_gl*.c` and existing `r_*` GL implementation files), never by client or
  cgame headers.
- Add a lightweight build-time check (a script run in CI / a make target) that fails
  if `r_gl.h`, `glad`, or `GL_`/`GLint`/`GLenum` tokens appear in `src/cgame/**` or
  in client headers outside the renderer backend. This is what keeps the boundary
  from rotting as sub-projects 2–5 land.

## Files (anticipated)

- `src/client/renderer/r_backend.h` — new: `r_backend_t` vtable, `r_draw_arrays_mode_t`,
  the global `r_backend`, selection API.
- `src/client/renderer/r_backend_gl.c` — new: fills the vtable from existing GL
  functions; owns GL context creation moved out of `r_context.c` as needed.
- `src/client/renderer/renderer.h`, `r_main.c`, `r_context.c` — `R_*` entry points
  become dispatchers; backend selection at init.
- `src/cgame/cgame.h` — de-GL'd signatures (`int32_t`, `r_draw_arrays_mode_t`,
  opaque render target).
- `src/cgame/default/**` — only follow type renames where signatures are referenced;
  no logic change expected.
- `src/client/renderer/r_draw_3d.c` (and GL line drawing) — map
  `r_draw_arrays_mode_t` → GL enum.
- A boundary-check script + wiring into the build (`scripts/` + `Makefile.am` /
  `.github/workflows`).

## Verification

- **Builds:** `./configure && make -j` on Linux (gpuserv) with 0 new warnings; the
  Visual Studio solution builds on Windows.
- **Behavior identical:** run `omf` under GL on the 4090 and on Linux; HUD, menu
  (ObjectivelyMVC), console, 3D scene render unchanged. Spot-check via screenshots
  vs current `upstream/main`.
- **cgame ABI:** cgame rebuilt and loads (API version check passes); no `R_*` or GL
  symbols required by cgame.
- **Guardrail:** the boundary-check script passes and would fail on an intentional
  GL leak (tested).

## Upstream packaging

Designed to be PR-able to `jdolan/quetoo` on its own: it is a self-contained
improvement (pluggable renderer backend + a cleaner, backend-neutral cgame ABI) with
no new dependency and no behavior change. Follow `CONTRIBUTING.md` (2-space, braced
bodies, module prefixes) and the PR template. Split into reviewable commits:
(a) introduce `r_draw_arrays_mode_t` + de-GL the ABI; (b) introduce `r_backend_t` +
dispatchers + `r_backend_gl`; (c) boundary-hygiene guardrail. No AI attribution in
commits/PRs.

## Risks & mitigations

- **GL state assumed elsewhere:** some client code may poke GL directly outside the
  renderer. Mitigation: the guardrail grep surfaces these; address case-by-case.
- **`r_framebuffer_t` exposes GL fields cgame reads:** if cgame reads more than a
  handle, we add a tiny accessor rather than exposing GL. Mitigation: audit cgame's
  framebuffer usage during implementation.
- **ABI churn for cgame:** acceptable and intended; cgame is rebuilt in lockstep.
- **Scope creep into sub-project 2:** keep this PR free of any Vulkan code; the
  `vulkan` cvar value is added later.
