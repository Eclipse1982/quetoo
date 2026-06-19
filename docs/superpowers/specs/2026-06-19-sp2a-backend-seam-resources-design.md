# SP2a — Extend Backend Seam + Neutralize Resources — Design

Date: 2026-06-19
Status: Draft for review
Branch: `feature/vulkan-backend` (based on `feature/renderer-backend` = SP1)

## Program context

This is the first of three build cycles in **Sub-project 2 (Vulkan host + present)** of the
Quetoo-RTX program (bring Q2RTX's feature set to Quetoo via a Vulkan/RTX backend behind a
clean renderer boundary). SP1 (`feature/renderer-backend`) introduced the `r_backend_t`
vtable for renderer **lifecycle/frame** and de-GL'd the cgame ABI, kept as a branch to
upstream together with SP2.

SP2 decomposition (each its own spec → plan → build):
- **2a — extend the seam + neutral resource handles** ← *this spec*. Pure refactor, GL-only,
  zero behavior change. Also completes the `r_types.h` de-GL deferred from SP1.
- **2b — Vulkan host**: instance/device/swapchain; `r_backend vulkan` boots a Vulkan window
  and presents a cleared frame.
- **2c — Vulkan 2D/UI**: menu/HUD/console render under Vulkan (salvage `r_vk_image` +
  `vk_2d` shaders + the ObjectivelyMVC patch).

Per the program plan, the 3D **world** goes from GL-raster straight to Vulkan ray tracing
(SP3); there is no Vulkan raster world renderer, so under Vulkan the world is cleared/black
until SP3. Accepted.

## Goal

Widen the `r_backend_t` boundary to cover everything the 2D/UI and resource paths need, and
make `r_image_t`/`r_framebuffer_t` backend-agnostic, so SP2b/2c can add a Vulkan backend
without touching client or cgame code. **Zero behavior change**: the GL backend renders
identically on Windows (RTX 4090) and Linux.

## Non-goals

- No Vulkan code, no `r_backend vulkan` option, no ray tracing (those are 2b/2c/SP3).
- No new rendering features or visual changes.
- No 3D-scene vtable changes beyond what SP1 already dispatches.

## Current state (as found)

- `r_backend_t` (SP1) dispatches only lifecycle/frame: `Init`, `Shutdown`, `BeginFrame`,
  `DrawViewDepth`, `DrawMainView`, `DrawPost`, `EndFrame`, `InitView`, `UpdateContext`.
- 2D drawing, image upload, font binding, and framebuffer create/destroy are still
  **GL-direct** (public `R_Draw2D*`, `R_UploadImage`, `R_BindFont`, `R_CreateFramebuffer`,
  …), not behind the vtable.
- `r_image_t` (`r_types.h`) embeds GL fields directly: `width/height/depth` (`GLint`),
  `target/levels/minify/magnify/internal_format/format/pixel_type` (`GLenum`/`GLsizei`),
  `buffer`/`texnum` (`GLuint`). GL-renderer code reads `->texnum` (~31), `->target` (~33),
  `->internal_format` (~14), `->pixel_type`/`->minify`/`->magnify` (~12 each). cgame reads
  only `image->width`/`image->height` (cg_hud.c).
- `r_framebuffer_t` embeds a GL `name` (`GLuint`) + attachment fields; SP1 added neutral
  accessors `R_FramebufferIsValid/Width/Height` used by cgame.
- `r_types.h` `#include`s `r_gl.h`; cgame pulls it transitively via `cl_types.h → r_types.h`
  (the residual SP1 left as a pragmatic boundary). SDL window/GL-context creation lives in
  `r_context.c` (`R_InitContext`), called from `R_GL_Init`, hardcoding GL window flags.

## Design

### 1. Opaque backend records for resources

`r_image_t` keeps only backend-neutral fields and an opaque backend pointer:

```c
typedef struct {
  r_media_t media;
  r_image_type_t type;
  int32_t width, height, depth;
  void *backend;            // backend-owned record; GL: r_gl_image_t*
} r_image_t;
```

The GL backend defines and owns its record (in a GL-backend header/TU, not `r_types.h`):

```c
typedef struct {
  GLenum target;
  GLsizei levels;
  GLenum minify, magnify;
  GLenum internal_format, format, pixel_type;
  GLuint buffer;            // TBO, when used
  GLuint texnum;
} r_gl_image_t;
```

GL sites change from `image->texnum` to a one-line local at the top of the function:
`r_gl_image_t *gl = image->backend;` then `gl->texnum`. The GL backend allocates the record
in its image-upload path and frees it in its free-image path.

`r_framebuffer_t` gets the same treatment: neutral fields (width/height/validity) stay; GL
`name` + attachment GL handles move into a GL-private `r_gl_framebuffer_t` behind
`framebuffer->backend`. The SP1 accessors read the neutral fields.

**Consequence:** `r_types.h` no longer references GL types and drops `#include "r_gl.h"`.
cgame and client headers become transitively GL-free; the guardrail's check 3 can be
tightened (renderer *headers* no longer need a GL exemption — handled in the guardrail
update task).

### 2. Vtable extension (`r_backend_t`)

Add members, each wired to the existing GL implementation:

- **Resources:** `UploadImage(r_image_t *, byte *data, …)` / `FreeImage(r_image_t *)`;
  `CreateFramebuffer(...)` / `DestroyFramebuffer(...)`; `BindFont(name, int32_t *cw, int32_t *ch)`;
  `StringWidth(const char *) -> int32_t`.
- **2D draw:** `Draw2DFill`, `Draw2DImage`, `Draw2DFramebuffer`, `Draw2DString`,
  `Draw2DLines` (signatures as de-GL'd in SP1: `int32_t`, `r_draw_arrays_mode_t`).
- **Window/context:** move SDL window creation behind the backend — a `CreateWindow`/context
  step the GL backend implements with `SDL_WINDOW_OPENGL` flags (so 2b can implement an
  `SDL_WINDOW_VULKAN` variant). `BeginFrame`/`EndFrame`/`UpdateContext` already dispatch;
  GL `EndFrame` keeps doing `SDL_GL_SwapWindow`.

Exact member set is finalized against the code during planning; the rule: every public
renderer entry the UI/resource path uses, and that a Vulkan backend must implement
differently, becomes a vtable member.

### 3. GL backend implementation

Public `R_Draw2D*` / `R_UploadImage` / `R_FreeImage` / `R_CreateFramebuffer` /
`R_DestroyFramebuffer` / `R_BindFont` / `R_StringWidth` become thin dispatchers to
`r_backend->Fn`; their existing bodies move into the GL backend (renamed `R_GL_*`, filling
the new vtable slots), with the only edits being the `image->backend` record indirection.
No behavioral change.

### 4. Window/context creation

`R_InitContext`'s SDL window creation is factored so the window-flag/context portion is owned
by the backend (GL variant uses `SDL_WINDOW_OPENGL` + `SDL_GL_CreateContext`). Resize/mode
changes remain via the already-dispatched `UpdateContext`. This is the seam 2b needs to spawn
a Vulkan window; behavior under GL is unchanged.

## Files (anticipated)

- `src/client/renderer/r_types.h` — neutralize `r_image_t`/`r_framebuffer_t`; drop `r_gl.h`.
- `src/client/renderer/r_backend.h` — new vtable members (+ neutral signatures).
- `src/client/renderer/r_backend_gl.h` / `r_backend_gl.c` — `r_gl_image_t`/
  `r_gl_framebuffer_t`; new `R_GL_*` slot fns; vtable wiring.
- `src/client/renderer/r_image.c`, `r_draw_2d.c`, `r_framebuffer.c`, `r_context.c`,
  `r_media.c` (+ other GL TUs reading image GL fields) — `image->backend` indirection;
  bodies move behind dispatchers.
- `src/client/renderer/renderer.h` / `r_main.c` — public dispatchers for the new entries.
- `scripts/check-renderer-boundary.sh` — tighten now that `r_types.h` is GL-free.
- Build files: `src/main/Makefile.am`, `Quetoo.vs15/libs/librenderer.vcxproj(.filters)` if
  new files are added.

## Verification

- **Builds:** clean Linux (`autoreconf -i && ./configure && make -j`) and Windows
  (`quetoo_all.sln /t:quetoo;cgame;game`), 0 new warnings.
- **Guardrail:** `make check-boundary` green, now also asserting `r_types.h`/`renderer.h`
  carry no GL — negative-tested.
- **GL parity (4090):** menu, HUD, console, fonts, framebuffer-backed UI, and the in-game
  world render identically to `feature/renderer-backend`. Compare screenshots.
- Renderer remains non-unit-testable; verification = compile + guardrail + visual parity
  (per the program's agreed model).

## Risks & mitigations

- **~30+ GL call-site edits for `image->backend`:** mechanical but broad; a missed site
  fails the build (caught by controller build). Mitigation: convert per-file, build between.
- **Per-image allocation churn:** the GL record is allocated once per image at upload, freed
  at free — same lifecycle as the image; negligible.
- **`r_framebuffer_t` neutralization touching post/bloom:** the post pass reads framebuffer
  fields; route through the GL record carefully and lean on the 4090 parity test for the
  post/bloom path.
- **Window-creation factoring regressions:** keep the GL window flags/order identical;
  parity test covers it. If risky, the fallback is to leave window creation in `R_GL_Init`
  for 2a and split it in 2b.
