# SP2a — Backend Seam + Neutral Resources Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make `r_image_t`/`r_framebuffer_t` backend-agnostic (opaque GL records) and extend the `r_backend_t` vtable to cover 2D drawing, image/framebuffer/font resources, and window/context creation — so SP2b/2c can add a Vulkan backend without touching client or cgame code. Zero behavior change; GL renders identically.

**Architecture:** Move all GL-specific fields out of the public renderer resource structs into GL-backend-private records hung off an opaque `void *backend` pointer; the GL renderer accesses them via a one-line local. Widen `r_backend_t` with the resource/2D/window entries the UI path needs, turning the public `R_*` functions into thin dispatchers backed by the existing GL code. Completes the `r_types.h` de-GL deferred from SP1.

**Tech Stack:** C (gnu17), OpenGL 4.1 core (glad), SDL3, autotools (Linux) + Visual Studio/ClangCL (Windows), cgame as a runtime-loaded module via `cg_import_t`.

## Global Constraints

- Code style (CONTRIBUTING.md): 2 spaces, no tabs; braces on same line; **always brace** bodies; module prefixes (`r_` renderer, `cg_` cgame, `cl_` client); match surrounding `snake_case`.
- **Zero behavior change.** GL output identical to `feature/renderer-backend` on Windows (RTX 4090) and Linux. No Vulkan code, no `r_backend vulkan` option, no ray tracing (those are SP2b/2c/SP3). No new rendering features.
- No new third-party dependency. No AI attribution in commits/PRs ([[no-ai-attribution-in-commits-prs]]).
- **Build/verify loop (Linux, gpuserv RTX 4090 box):** dependency floor is **Objectively 2.x HEAD** + **ObjectivelyMVC 2.x HEAD** (already installed: Objectively `c3552a7`, MVC `0e22ae7`). Transfer via `git bundle` → `scp` → clone (no GitHub SSH key on gpuserv). Build: `autoreconf -i && ./configure && make -j$(nproc)`; real binary is `src/main/quetoo`.
- **Build/verify loop (Windows):** MSBuild ClangCL x64 Release. Deps: sibling `..\..\Objectively` (`c3552a7`) + `..\..\ObjectivelyMVC` (`0e22ae7`) built via their `.vs15` solutions. Use `quetoo_all.sln` (not `quetoo.sln` — it has a pre-existing dangling project ref) with `/t:quetoo;cgame;game /p:PostBuildEventUseInBuild=false` (post-build `COPY_*.bat` need `QUETOO_HOME`). Windows runtime needs the **patched** `Objectively.dll` (classForName Toolhelp fix); reuse `C:\Games\Quetoo\bin\Objectively.dll` (the upstream build lacks the fix).
- **Controller-run builds:** the implementer makes code changes + runs the local guardrail + commits; the controller runs the gpuserv build and 4090 parity between implementer and reviewer (renderer needs a GPU; not subagent-drivable).
- Renderer parity is **not** unit-testable. Automated checks: the boundary guardrail + clean compilation. Behavior parity = a 4090 visual diff vs `feature/renderer-backend`.

---

### Task 1: Neutralize `r_framebuffer_t` with an opaque GL record

Warm-up for the pattern on the smaller of the two structs.

**Files:**
- Modify: `src/client/renderer/r_types.h` (the `r_framebuffer_t` struct)
- Create record type + accessors: `src/client/renderer/r_backend_gl.h` / `r_backend_gl.c`
- Modify: `src/client/renderer/r_framebuffer.c` (create/destroy/blit set/read GL fields)
- Modify: readers of framebuffer GL fields — `grep -rlnE "framebuffer[^;]*->(name|attachments|color|depth|target)" src/client/renderer` and the post pass (`r_post.c`), `r_draw_2d.c` (framebuffer draw)

**Interfaces:**
- Produces: `typedef struct { /* GL framebuffer fields moved from r_framebuffer_t */ } r_gl_framebuffer_t;` and `r_framebuffer_t` carrying neutral fields (`media`, `type`, `int32_t width,height,depth`, validity) + `void *backend`.
- The SP1 accessors `R_FramebufferIsValid/Width/Height` now read the neutral fields.

- [ ] **Step 1: Identify the framebuffer GL fields**

Run: `sed -n '/typedef struct {/,/} r_framebuffer_t;/p' src/client/renderer/r_types.h` after locating the `r_framebuffer_t` block (`grep -n r_framebuffer_t src/client/renderer/r_types.h`). List every `GL*`-typed field (e.g. `GLuint name`, attachment handles).

- [ ] **Step 2: Define `r_gl_framebuffer_t` and neutralize the struct**

In `r_backend_gl.h`, add a struct holding the GL fields found in Step 1. In `r_types.h`, replace those GL fields in `r_framebuffer_t` with `void *backend;`, change `GLint width,height,depth` → `int32_t`, and keep `media`/`type`/validity. Add a GL accessor in `r_backend_gl.h`:

```c
static inline r_gl_framebuffer_t *R_GL_Framebuffer(const r_framebuffer_t *fb) {
  return (r_gl_framebuffer_t *) fb->backend;
}
```

- [ ] **Step 3: Allocate/free the record in the GL framebuffer path**

In `r_framebuffer.c` `R_CreateFramebuffer`, `Mem_TagMalloc` an `r_gl_framebuffer_t` (tag `MEM_TAG_RENDERER`), store it in `framebuffer.backend`, and set its GL fields where the old code set `framebuffer.name` etc. In `R_DestroyFramebuffer`, free the GL resources then `Mem_Free(framebuffer->backend)` and null it. Update `R_FramebufferIsValid/Width/Height` to read the neutral fields / `R_GL_Framebuffer(fb)->name`.

- [ ] **Step 4: Convert framebuffer GL-field readers**

For each reader file from the Files list, add `r_gl_framebuffer_t *glfb = R_GL_Framebuffer(fb);` and change `fb->name`→`glfb->name`, etc. Grep to confirm none remain: `grep -rnE "framebuffer[^;]*->(name)" src/client/renderer | grep -v backend`.

- [ ] **Step 5: Build + guardrail (controller)**

Controller bundles → gpuserv → `autoreconf -i && ./configure && make -j$(nproc)`. Expected `EXIT_0`, 0 new warnings (pre-existing `sys.c` warnings excluded). Implementer runs `bash scripts/check-renderer-boundary.sh` locally (expect no new violations).

- [ ] **Step 6: Commit**

```bash
git add src/client/renderer/r_types.h src/client/renderer/r_backend_gl.h src/client/renderer/r_backend_gl.c src/client/renderer/r_framebuffer.c src/client/renderer/r_post.c src/client/renderer/r_draw_2d.c
git commit -m "renderer: move r_framebuffer_t GL fields into an opaque GL record"
```

---

### Task 2: Neutralize `r_image_t` with an opaque GL record (renderer-wide)

The big mechanical task: `r_image_t` GL fields are read in 10 files. The struct change breaks all of them at once, so they convert together.

**Files:**
- Modify: `src/client/renderer/r_types.h` (`r_image_t`)
- Modify: `src/client/renderer/r_backend_gl.h` (`r_gl_image_t` + accessor), `r_backend_gl.c` if needed
- Modify: `src/client/renderer/r_image.c` (allocate/free record; set GL fields)
- Modify the 9 other readers: `r_atlas.c`, `r_bsp_draw.c`, `r_bsp_model.c`, `r_decal.c`, `r_draw_2d.c`, `r_material.c`, `r_mesh_draw.c`, `r_sky.c`, `r_sprite.c`
- Modify: `src/client/renderer/r_types.h` — remove `#include "r_gl.h"` once GL types are gone

**Interfaces:**
- Produces:
```c
typedef struct {
  GLenum target;
  GLsizei levels;
  GLenum minify, magnify;
  GLenum internal_format, format, pixel_type;
  GLuint buffer;   // TBO when used
  GLuint texnum;
} r_gl_image_t;

static inline r_gl_image_t *R_GL_Image(const r_image_t *img) {
  return (r_gl_image_t *) img->backend;
}
```
- `r_image_t` becomes: `r_media_t media; r_image_type_t type; int32_t width, height, depth; void *backend;`
- **Layout note:** `r_atlas_image_t` embeds `r_image_t image;` as its first member (cast-compatible). Keep `r_image_t` the first member; the neutralization preserves that.

- [ ] **Step 1: Add `r_gl_image_t` + accessor**

Add the struct and `R_GL_Image` inline (above) to `r_backend_gl.h`.

- [ ] **Step 2: Neutralize `r_image_t`**

In `r_types.h`, replace `r_image_t`'s GL fields with `void *backend;`, change `GLint width,height,depth`→`int32_t`, keep `media`/`type`. Do NOT remove `#include "r_gl.h"` yet (other structs in the file may still use GL until checked in Step 6).

- [ ] **Step 3: Allocate/set/free the GL record in `r_image.c`**

In `R_SetupImage`/`R_UploadImage`/`R_UploadImageTarget` (the functions that currently set `image->target`, `image->texnum`, etc.), allocate `image->backend = Mem_TagMalloc(sizeof(r_gl_image_t), MEM_TAG_RENDERER)` once (if null), and redirect every `image->FIELD` GL write to `R_GL_Image(image)->FIELD`. In `R_FreeImage`, `glDeleteTextures`/`glDeleteBuffers` via the record, then `Mem_Free(image->backend)`. Keep `image->width/height/depth/type` as direct neutral writes.

- [ ] **Step 4: Convert the 9 reader files (one pattern, applied per function)**

In each file, at the top of any function reading image GL fields, add `r_gl_image_t *gl = R_GL_Image(image);` (use the actual image variable name) and change `image->texnum`→`gl->texnum`, `image->target`→`gl->target`, etc. Worked example (from `r_draw_2d.c`, a `glBindTexture` site):

```c
// before
glBindTexture(image->target, image->texnum);
// after
const r_gl_image_t *gl = R_GL_Image(image);
glBindTexture(gl->target, gl->texnum);
```

Convert file-by-file. After each file, optionally grep it clean: `grep -nE "\b[a-z_]+->(texnum|target|internal_format|pixel_type|minify|magnify|levels|buffer)\b" <file>` should only show `gl->...`.

- [ ] **Step 5: Verify no GL-field reads remain on images**

Run: `grep -rnE "\bimage[a-z_]*->(texnum|target|internal_format|pixel_type|minify|magnify|levels)\b" src/client/renderer | grep -v R_GL_Image`
Expected: empty.

- [ ] **Step 6: Drop `r_gl.h` from `r_types.h`**

Check `r_types.h` for any remaining `GL` token (`grep -nE "\bGL[A-Za-z]*\b|GL_" src/client/renderer/r_types.h`). If clean, remove `#include "r_gl.h"`. If a struct still needs a GL type, neutralize it the same way (record/handle) or report it as a concern. Add `#include <stdint.h>` if needed for `int32_t`.

- [ ] **Step 7: Build + parity (controller)**

Controller: gpuserv build (`EXIT_0`, 0 new warnings). Then 4090/Windows parity is run at Task 7; for now confirm compilation on Linux. Implementer runs the guardrail (expect no new violations; `r_types.h` should now pass even a tightened check).

- [ ] **Step 8: Commit**

```bash
git add src/client/renderer/r_types.h src/client/renderer/r_backend_gl.h src/client/renderer/r_image.c src/client/renderer/r_atlas.c src/client/renderer/r_bsp_draw.c src/client/renderer/r_bsp_model.c src/client/renderer/r_decal.c src/client/renderer/r_draw_2d.c src/client/renderer/r_material.c src/client/renderer/r_mesh_draw.c src/client/renderer/r_sky.c src/client/renderer/r_sprite.c
git commit -m "renderer: move r_image_t GL fields into an opaque GL record; drop r_gl.h from r_types.h"
```

---

### Task 3: Vtable — resource entries (image/framebuffer/font)

Move resource creation behind the backend.

**Files:**
- Modify: `src/client/renderer/r_backend.h` (new vtable members)
- Modify: `src/client/renderer/r_backend_gl.h`/`r_backend_gl.c` (`R_GL_*` slot fns + wiring)
- Modify: `src/client/renderer/r_image.c`, `r_framebuffer.c`, `r_draw_2d.c` (font), and their headers — public fns become dispatchers; bodies become `R_GL_*`

**Interfaces:**
- Produces vtable members (added to `r_backend_t`):
```c
void (*UploadImage)(r_image_t *image, const void *data);
void (*FreeImage)(r_image_t *image);
r_framebuffer_t (*CreateFramebuffer)(int32_t width, int32_t height, int32_t attachments);
void (*DestroyFramebuffer)(r_framebuffer_t *framebuffer);
void (*BindFont)(const char *name, int32_t *cw, int32_t *ch);
int32_t (*StringWidth)(const char *s);
```
- Consumes: `r_gl_image_t`/`r_gl_framebuffer_t` (Tasks 1–2).

- [ ] **Step 1: Add the members to `r_backend_t`**

Add the six function pointers above to `r_backend.h` (with doc-comments matching the file's style). Keep `R_UploadImageTarget` GL-internal (not a vtable member — only `R_UploadImage` is the public entry; verify callers).

- [ ] **Step 2: Rename GL bodies and fill the vtable**

Rename the existing bodies to `R_GL_UploadImage`/`R_GL_FreeImage`/`R_GL_CreateFramebuffer`/`R_GL_DestroyFramebuffer`/`R_GL_BindFont`/`R_GL_StringWidth` (declare in `r_backend_gl.h`); add them to the `r_backend_gl` initializer in `r_backend_gl.c`.

- [ ] **Step 3: Make the public entries dispatchers**

In the public TUs, replace the bodies with dispatchers, e.g.:

```c
void R_UploadImage(r_image_t *image, const void *data) { r_backend->UploadImage(image, data); }
int32_t R_StringWidth(const char *s) { return r_backend->StringWidth(s); }
```
Note `R_FreeImage` is registered into the media system as `void R_FreeImage(r_media_t *media)` — keep that public signature; the dispatcher casts/forwards to `r_backend->FreeImage`. Confirm the media-free registration still matches.

- [ ] **Step 4: Build + guardrail (controller)**; Expected `EXIT_0`, 0 new warnings, guardrail clean.

- [ ] **Step 5: Commit**

```bash
git add src/client/renderer/r_backend.h src/client/renderer/r_backend_gl.h src/client/renderer/r_backend_gl.c src/client/renderer/r_image.c src/client/renderer/r_image.h src/client/renderer/r_framebuffer.c src/client/renderer/r_framebuffer.h src/client/renderer/r_draw_2d.c src/client/renderer/r_draw_2d.h
git commit -m "renderer: dispatch image/framebuffer/font resource creation via r_backend"
```

---

### Task 4: Vtable — 2D draw entries

**Files:**
- Modify: `src/client/renderer/r_backend.h`, `r_backend_gl.h`, `r_backend_gl.c`
- Modify: `src/client/renderer/r_draw_2d.c`/`r_draw_2d.h` (public fns → dispatchers; bodies → `R_GL_*`)

**Interfaces:**
- Produces vtable members:
```c
void (*Draw2DFill)(int32_t x, int32_t y, int32_t w, int32_t h, const color_t color);
void (*Draw2DImage)(int32_t x, int32_t y, int32_t w, int32_t h, const r_image_t *image, const color_t color);
void (*Draw2DFramebuffer)(int32_t x, int32_t y, int32_t w, int32_t h, const r_framebuffer_t *fb, const color_t color);
size_t (*Draw2DString)(int32_t x, int32_t y, const char *s, const color_t color);
void (*Draw2DLines)(const int32_t *points, size_t count, const color_t color);
```
(Signatures match SP1's de-GL'd `cg_import_t`.)

- [ ] **Step 1: Add members to `r_backend_t`** (the five above, with doc-comments).

- [ ] **Step 2: Rename bodies → `R_GL_Draw2D*`, declare in `r_backend_gl.h`, add to the `r_backend_gl` initializer.**

- [ ] **Step 3: Public `R_Draw2D*` become dispatchers**, e.g.:

```c
void R_Draw2DFill(int32_t x, int32_t y, int32_t w, int32_t h, const color_t color) {
  r_backend->Draw2DFill(x, y, w, h, color);
}
```
Keep internal-only helpers (`R_Draw2DChar`, batching) inside the GL backend (not vtable members) — they're called by `R_GL_Draw2D*`.

- [ ] **Step 4: Build + parity (controller)** — HUD/console/menu text + fills must render. Expected `EXIT_0`, 0 new warnings.

- [ ] **Step 5: Commit**

```bash
git add src/client/renderer/r_backend.h src/client/renderer/r_backend_gl.h src/client/renderer/r_backend_gl.c src/client/renderer/r_draw_2d.c src/client/renderer/r_draw_2d.h
git commit -m "renderer: dispatch 2D drawing via r_backend"
```

---

### Task 5: Move window/context creation behind the backend

So SP2b can create an `SDL_WINDOW_VULKAN` window.

**Files:**
- Modify: `src/client/renderer/r_context.c` (`R_InitContext` window/context creation)
- Modify: `src/client/renderer/r_backend.h` (a `CreateContext`/window member, if a clean split needs one), `r_backend_gl.c`

**Interfaces:**
- Produces: window+context creation owned by the backend. Either a new vtable member `void (*CreateContext)(void)` the GL backend implements (creates `SDL_WINDOW_OPENGL` window + `SDL_GL_CreateContext`), or the existing `Init` continues to own it with the SDL window-flag selection factored to a backend-provided value. Pick whichever yields the smaller, clearer diff; document the choice in the report.

- [ ] **Step 1: Locate window creation**

`grep -nE "SDL_CreateWindow|SDL_WINDOW_OPENGL|SDL_GL_CreateContext|SDL_GL_SetAttribute" src/client/renderer/r_context.c`. Read `R_InitContext`.

- [ ] **Step 2: Factor GL window/context creation into the GL backend**

Move the `SDL_GL_SetAttribute` calls + `SDL_CreateWindow(... SDL_WINDOW_OPENGL ...)` + `SDL_GL_CreateContext` into a GL-backend function (e.g. `R_GL_CreateContext`), invoked from the GL backend `Init` (or via a new `CreateContext` vtable member called from `R_Init`). Keep the exact same attributes, flags, and order — behavior-identical. Resize/mode changes stay in the already-dispatched `UpdateContext`.

- [ ] **Step 3: Build + parity (controller)** — window opens, GL context valid, in-game render identical. Expected `EXIT_0`, 0 new warnings.

- [ ] **Step 4: Commit**

```bash
git add src/client/renderer/r_context.c src/client/renderer/r_backend.h src/client/renderer/r_backend_gl.c src/client/renderer/r_backend_gl.h
git commit -m "renderer: own window/context creation in the backend"
```

---

### Task 6: Tighten the boundary guardrail (r_types.h now GL-free)

**Files:**
- Modify: `scripts/check-renderer-boundary.sh`

**Interfaces:**
- Produces: a guardrail that also forbids GL tokens/includes in the renderer's *public* headers consumed across the boundary — `r_types.h` (and any header cgame transitively includes), now that they are GL-free.

- [ ] **Step 1: Add a check for GL in cgame-facing renderer headers**

Extend the script: assert `src/client/renderer/r_types.h` contains no `GL` token and no `r_gl.h` include (it is on cgame's transitive include path via `cl_types.h`). Keep checks 1 & 3 from SP1.

- [ ] **Step 2: Run green + negative test**

`bash scripts/check-renderer-boundary.sh; echo rc=$?` → `renderer boundary OK`, `rc=0`. Then temporarily re-add `#include "r_gl.h"` to `r_types.h`, confirm `rc=1`, revert.

- [ ] **Step 3: Commit**

```bash
git add scripts/check-renderer-boundary.sh
git commit -m "renderer: guardrail asserts r_types.h is GL-free"
```

---

### Task 7: Windows 4090 parity build + verification

**Files:** none (build + run).

- [ ] **Step 1: Build deps + quetoo on Windows**

Ensure siblings `..\..\Objectively` @ `c3552a7` and `..\..\ObjectivelyMVC` @ `0e22ae7` are built (MSBuild ClangCL x64 Release). Build `quetoo_all.sln /t:quetoo;cgame;game /p:Configuration=Release /p:Platform=x64 /p:PostBuildEventUseInBuild=false`. Expected: `quetoo.exe`, `cgame.dll`, `game.dll` in `Quetoo.vs15\bin\x64Release`, 0 errors.

- [ ] **Step 2: Assemble runtime + run on the 4090**

Overlay the built `quetoo.exe`/`cgame.dll`/`game.dll` into a runtime dir with the **patched** `Objectively.dll`/`ObjectivelyMVC.dll` (from `C:\Games\Quetoo\bin`) and junctioned `share`. Launch `quetoo.exe +map omf` (use `r_fullscreen 1` to avoid the windowed-resize quirk).

- [ ] **Step 3: Confirm parity**

Menu, HUD, console, fonts, framebuffer-backed UI, and the in-game world render identically to the SP1 build. Screenshot for the record. No crash.

---

## Self-Review

**Spec coverage:**
- Opaque backend records for `r_framebuffer_t` (Task 1) and `r_image_t` (Task 2). ✓
- `r_types.h` de-GL / drop `r_gl.h` (Task 2 Step 6). ✓
- Vtable extension: resources (Task 3), 2D draw (Task 4), window/context (Task 5). ✓
- GL backend as dispatchers (Tasks 3–5). ✓
- Guardrail tightened (Task 6). ✓
- Verification: builds, guardrail, 4090 parity (Task 7 + per-task). ✓

**Placeholder scan:** Step instructions cite functions/fields discovered by named greps and convert via one shown pattern (the conversion is uniform across ~10 files; transcribing every site verbatim is neither possible nor useful — the worked example + grep-clean check is the spec). New artifacts (`r_gl_image_t`, neutralized `r_image_t`, all vtable members, accessors, dispatchers) are given as complete code. No TBD/TODO.

**Type consistency:** `r_gl_image_t`/`R_GL_Image` and `r_gl_framebuffer_t`/`R_GL_Framebuffer` used consistently. Vtable signatures (Tasks 3–4) match SP1's de-GL'd public signatures (`int32_t`, `r_draw_arrays_mode_t`, `size_t` return on `Draw2DString`). `R_FreeImage(r_media_t *)` public signature preserved (Task 3 Step 3).

**Note for implementer:** line numbers drift; locate by symbol. Correctness rests on compilation + guardrail + 4090 visual parity, not unit tests (renderer needs a GPU).
