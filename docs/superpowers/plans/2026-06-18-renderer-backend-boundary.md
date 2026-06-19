# Renderer Backend Boundary Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make Quetoo's renderer pluggable behind a backend interface and remove all OpenGL types from the cgame ABI, with zero behavior change, so a Vulkan-RT backend can be added later.

**Architecture:** Introduce a backend-neutral draw-mode enum and de-GL the `cg_import_t` renderer surface; introduce an `r_backend_t` vtable that the existing GL renderer fills, with the public `R_*` lifecycle/frame entry points dispatching through it; add a build-time guardrail that fails if GL leaks into client/cgame headers. This is sub-project 1 of the Quetoo-RTX program (see `docs/superpowers/specs/2026-06-18-renderer-backend-boundary-design.md`).

**Tech Stack:** C (gnu17), OpenGL 4.1 core (glad), SDL3, autotools (Linux) + Visual Studio/ClangCL (Windows), libcheck for unit tests, cgame as a runtime-loaded module via `cg_import_t`/`cg_export_t`.

## Global Constraints

- Code style (CONTRIBUTING.md): 2 spaces, no tabs; braces on same line; **always brace** `if`/`for`/`while` bodies even one-liners; module prefixes (`r_` renderer, `cg_` cgame, `cl_` client); match surrounding `snake_case` for members/cvars.
- **Zero behavior change.** GL output must be visually identical to `upstream/main` on Windows (RTX 4090) and Linux. No new rendering features, no Vulkan, no ray tracing in this plan.
- No new third-party dependency.
- No AI attribution in commits or PRs ([[no-ai-attribution-in-commits-prs]]).
- Build/verify loop (Linux): on `gpuserv` (RTX 4090 box). **Dependency floor: Objectively 2.x.** This branch is based on `upstream/main` ≥ `8907f727e` ("update for Objectively 2.x (collapse Mutable* classes) (#874)"), so it requires Objectively `4add0e3` (2.x) + ObjectivelyMVC `0e22ae7` (2.x). gpuserv currently has the *pre-2.x* pair installed (from earlier work) — **re-checkout/build/install the 2.x pair before the first build**: `cd /tmp/Objectively && git checkout 4add0e3 && git clean -fdx && ./configure && make -j && sudo make install`; same for `/tmp/ObjectivelyMVC` at `0e22ae7`; then `sudo ldconfig`. Transfer Quetoo via `git bundle` → `scp` → clone (gpuserv has no GitHub SSH key). Build: `autoreconf -i && ./configure && make -j$(nproc)`. The real binary is `src/main/quetoo` (not `.libs/`).
- Known pre-existing `make check` link failure (`check_master` / `Net_HttpPostAsync`) is unrelated — don't chase it; build specific test targets directly.
- Renderer parity is **not** unit-testable (needs a GPU/context). Automated tests in this plan are: (1) the boundary-guardrail script, (2) successful compilation. Behavior parity is verified by a smoke run + screenshot compare against `upstream/main`.

---

### Task 0: Boundary guardrail script (the automated test we TDD)

This is the project's regression anchor: a script that fails if OpenGL tokens appear in cgame or in client headers outside the GL backend. We write it first and watch it FAIL against today's tree (documenting the current leaks); later tasks make it PASS.

**Files:**
- Create: `scripts/check-renderer-boundary.sh`
- Modify: `.github/workflows/build.yml` (add a step that runs it) — wired in Task 5.

**Interfaces:**
- Produces: an executable `scripts/check-renderer-boundary.sh` returning non-zero on any GL leak, zero when clean.

- [ ] **Step 1: Write the guardrail script**

Create `scripts/check-renderer-boundary.sh`:

```bash
#!/bin/sh
# Fails if OpenGL leaks across the renderer backend boundary.
# - cgame must never reference GL types/headers.
# - client headers outside the GL backend must not include r_gl.h / glad.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
status=0

# 1. No GL tokens anywhere under src/cgame.
if grep -rnE '\b(GLint|GLuint|GLenum|GLsizei|GLfloat|GL_[A-Z_]+)\b|\br_gl\.h\b|glad' \
     "$root/src/cgame" 2>/dev/null; then
  echo "BOUNDARY VIOLATION: OpenGL tokens found under src/cgame" >&2
  status=1
fi

# 2. cgame.h public ABI must be GL-free.
if grep -nE '\b(GLint|GLuint|GLenum|GLsizei|GLfloat|GL_[A-Z_]+)\b' \
     "$root/src/cgame/cgame.h" 2>/dev/null; then
  echo "BOUNDARY VIOLATION: OpenGL tokens in cgame.h public ABI" >&2
  status=1
fi

# 3. Only GL-backend translation units may include r_gl.h / glad.
#    Allowed: files matching r_gl* or r_backend_gl* and the GL impl .c files.
gl_includers="$(grep -rlE '#\s*include\s*[<"](.*glad.*|r_gl\.h)[>"]' \
     "$root/src/client" 2>/dev/null || true)"
for f in $gl_includers; do
  base="$(basename "$f")"
  case "$base" in
    r_gl.h|r_gl.c|r_backend_gl*.c|r_backend_gl*.h) : ;;
    *)
      # Permit existing GL implementation .c files in the renderer dir,
      # but never headers consumed outside the backend, and never client/*.c.
      case "$f" in
        */src/client/renderer/*.c) : ;;
        *) echo "BOUNDARY VIOLATION: $f includes GL headers outside the GL backend" >&2
           status=1 ;;
      esac ;;
  esac
done

if [ "$status" -eq 0 ]; then
  echo "renderer boundary OK"
fi
exit "$status"
```

- [ ] **Step 2: Make it executable and run it — expect FAIL**

Run:
```bash
chmod +x scripts/check-renderer-boundary.sh
./scripts/check-renderer-boundary.sh; echo "rc=$?"
```
Expected: prints `BOUNDARY VIOLATION` lines for `src/cgame/cgame.h` (the `GLint`/`GLenum` in `Draw2D*`/`Draw3DLines`/`StringWidth`) and `rc=1`. This confirms the script detects the real leaks we are about to fix.

- [ ] **Step 3: Commit**

```bash
git add scripts/check-renderer-boundary.sh
git commit -m "renderer: add backend-boundary guardrail script"
```

---

### Task 1: Backend-neutral 3D draw mode (`r_draw_arrays_mode_t`)

De-GL `R_Draw3DLines` / `cgi->Draw3DLines`: replace the `GLenum mode` with a neutral enum, mapping to GL only where `glDrawArrays` is issued.

**Files:**
- Modify: `src/client/renderer/r_types.h` (add the enum — confirm this is the header `cgame.h` already pulls for `r_view_t`/`r_image_t`; if not, add the enum to whichever shared renderer-types header cgame includes)
- Modify: `src/client/renderer/r_draw_3d.h` and `src/client/renderer/r_draw_3d.c:134` (`R_Draw3DLines` signature + internal `.mode`)
- Modify: `src/client/renderer/r_draw_3d.c:164,172` and `src/client/renderer/r_bsp_draw.c:115,118,121,170` (call sites passing `GL_LINES`/`GL_LINE_STRIP`)
- Modify: GL submission point where `r_draw_3d_arrays_t.mode` is passed to `glDrawArrays` (grep `glDrawArrays` in `r_draw_3d.c`) — map neutral→GL there
- Modify: `src/cgame/cgame.h:936` (`Draw3DLines` ABI) and `src/cgame/default/**` call sites passing the mode

**Interfaces:**
- Produces: `typedef enum { R_DRAW_LINES, R_DRAW_LINE_STRIP, R_DRAW_LINE_LOOP } r_draw_arrays_mode_t;`
- Produces: `void R_Draw3DLines(r_draw_arrays_mode_t mode, const vec3_t *points, size_t count, const color_t color, bool depth_test);`

- [ ] **Step 1: Add the enum to the shared renderer types header**

In `src/client/renderer/r_types.h`, add near the other public draw types:

```c
/**
 * @brief Backend-neutral primitive modes for R_Draw3DLines.
 */
typedef enum {
  R_DRAW_LINES,
  R_DRAW_LINE_STRIP,
  R_DRAW_LINE_LOOP
} r_draw_arrays_mode_t;
```

- [ ] **Step 2: Change the API signature and internal storage**

In `src/client/renderer/r_draw_3d.h`, update the `R_Draw3DLines` declaration to use `r_draw_arrays_mode_t mode`.

In `src/client/renderer/r_draw_3d.c:134`, change the signature to `r_draw_arrays_mode_t mode`. Keep `.mode = mode` in the `r_draw_3d_arrays_t` initializer but change that struct's `mode` field type (in `r_draw_3d.h` or wherever `r_draw_3d_arrays_t` is defined) to `r_draw_arrays_mode_t`.

- [ ] **Step 3: Map neutral→GL at the glDrawArrays submission**

Find the submission (`grep -n glDrawArrays src/client/renderer/r_draw_3d.c`). Replace the use of `draw->mode` with a mapping helper added at the top of `r_draw_3d.c`:

```c
static GLenum R_GLDrawMode(r_draw_arrays_mode_t mode) {
  switch (mode) {
    case R_DRAW_LINES:      return GL_LINES;
    case R_DRAW_LINE_STRIP: return GL_LINE_STRIP;
    case R_DRAW_LINE_LOOP:  return GL_LINE_LOOP;
    default:                return GL_LINES;
  }
}
```
and call `glDrawArrays(R_GLDrawMode(draw->mode), ...)`.

- [ ] **Step 4: Update internal call sites**

`r_draw_3d.c:164,172`: `GL_LINE_STRIP` → `R_DRAW_LINE_STRIP`.
`r_bsp_draw.c:115,118,121,170`: `GL_LINES` → `R_DRAW_LINES`.

- [ ] **Step 5: Update the cgame ABI and call sites**

`src/cgame/cgame.h:936`: change `void (*Draw3DLines)(GLenum mode, ...)` to `r_draw_arrays_mode_t mode`; fix the doc-comment (`e.g. R_DRAW_LINE_STRIP`). Update any `cgi->Draw3DLines(GL_..., ...)` in `src/cgame/default/**` (grep) to the `R_DRAW_*` values.

- [ ] **Step 6: Build (Linux on gpuserv) — expect success, 0 new warnings**

```bash
git bundle create /tmp/rb.bundle feature/renderer-backend
scp /tmp/rb.bundle gpuserv:/tmp/rb.bundle
ssh gpuserv 'rm -rf /tmp/rb && git clone -q -b feature/renderer-backend /tmp/rb.bundle /tmp/rb && cd /tmp/rb && autoreconf -i >/tmp/rb-auto.log 2>&1 && ./configure >/tmp/rb-conf.log 2>&1 && make -j$(nproc) >/tmp/rb-build.log 2>&1; echo EXIT_$?; grep -ciE "warning:|error:" /tmp/rb-build.log'
```
Expected: `EXIT_0` and count `0`.

- [ ] **Step 7: Run the guardrail — Draw3DLines violation should be gone**

```bash
./scripts/check-renderer-boundary.sh; echo "rc=$?"
```
Expected: no `Draw3DLines`/`GLenum` violation from `cgame.h` (other 2D `GLint` violations may remain until Task 2).

- [ ] **Step 8: Commit**

```bash
git add src/client/renderer/r_types.h src/client/renderer/r_draw_3d.h src/client/renderer/r_draw_3d.c src/client/renderer/r_bsp_draw.c src/cgame/cgame.h src/cgame/default
git commit -m "renderer: backend-neutral 3D draw mode; remove GLenum from cgame ABI"
```

---

### Task 2: De-GL the 2D draw ABI (`GLint` → `int32_t`)

**Files:**
- Modify: `src/cgame/cgame.h` (`Draw2DFill`:887, `Draw2DImage`:898, `Draw2DFramebuffer`:911, `Draw2DString`:921, `StringWidth`:926, `BindFont` and `CreateFramebuffer` signatures — grep `GLint` in `cgame.h`)
- Modify: `src/client/renderer/r_draw_2d.c` (`R_Draw2DFill`:505, `R_Draw2DString`:291, `R_BindFont`:368, and the rest — grep `GLint` in `r_draw_2d.c`/`.h`)
- Modify: `src/client/renderer/r_draw_2d.h`
- Modify: `src/client/cl_cgame.c` (the assignments wiring `R_*` into the `cg_import_t` — types must match)
- Modify: `src/client/cl_screen.c`, `src/client/ui/QuetooRenderer.c` (call sites if they declare `GLint` locals for these calls)

**Interfaces:**
- Produces: 2D draw + font functions taking/returning `int32_t` instead of `GLint`. `GLint` is `int32_t` on all targets, so this is ABI-compatible at the bit level — purely a type-name de-coupling.

- [ ] **Step 1: Change the public ABI in cgame.h**

Replace every `GLint` with `int32_t` in the `cg_import_t` entries: `Draw2DFill`, `Draw2DImage`, `Draw2DFramebuffer`, `Draw2DString`, `StringWidth`, `BindFont` (the `GLint *cw, *ch` out-params → `int32_t *`), and `CreateFramebuffer(GLint width, GLint height, ...)`. Update doc-comments that say "OpenGL framebuffer" → "render target".

- [ ] **Step 2: Change the implementations to match**

In `src/client/renderer/r_draw_2d.{c,h}`, change the corresponding `R_Draw2DFill`/`R_Draw2DImage`/`R_Draw2DFramebuffer`/`R_Draw2DString`/`R_StringWidth`/`R_BindFont` signatures `GLint`→`int32_t`. Internal GL calls are unaffected (values are ints).

- [ ] **Step 3: Update framebuffer creation signature**

Find `R_CreateFramebuffer` (`grep -rn "R_CreateFramebuffer" src/client/renderer`) and change `GLint width, GLint height` → `int32_t width, int32_t height` in declaration + definition.

- [ ] **Step 4: Fix wiring and call sites**

In `src/client/cl_cgame.c`, the import-table assignments are by function pointer; ensure no explicit `GLint` casts remain. In `src/client/cl_screen.c` and `src/client/ui/QuetooRenderer.c`, replace any `GLint` locals used solely to feed these calls with `int32_t` (grep `GLint` in those files).

- [ ] **Step 5: Build (gpuserv) — expect success, 0 new warnings**

Use the Task 1 Step 6 bundle/scp/build command. Expected `EXIT_0`, warning/error count `0`.

- [ ] **Step 6: Run the guardrail — cgame.h must now be GL-free**

```bash
./scripts/check-renderer-boundary.sh; echo "rc=$?"
```
Expected: no violations from `src/cgame/cgame.h`. (Include-path violations under client may still appear until Task 5.)

- [ ] **Step 7: Commit**

```bash
git add src/cgame/cgame.h src/client/renderer/r_draw_2d.c src/client/renderer/r_draw_2d.h src/client/cl_cgame.c src/client/cl_screen.c src/client/ui/QuetooRenderer.c
git commit -m "renderer: remove GLint from cgame 2D draw ABI (use int32_t)"
```

---

### Task 3: Make `r_framebuffer_t` opaque to cgame

Ensure cgame treats framebuffers as handles, reading no GL-specific fields.

**Files:**
- Read/audit: `src/client/renderer/r_framebuffer.h` (struct definition), all `src/cgame/**` uses of `r_framebuffer_t` (grep)
- Modify (only if cgame reads a GL field): add an accessor in `r_framebuffer.h`/`.c`; update cgame to use it

**Interfaces:**
- Produces: confirmation that `r_framebuffer_t` carries no GL field that cgame dereferences; if it did, a new accessor (e.g. `int32_t R_FramebufferWidth(const r_framebuffer_t *)`).

- [ ] **Step 1: Audit cgame's framebuffer field access**

Run:
```bash
grep -rnE "r_framebuffer_t|->(name|texture|fbo|color|depth|target)\b" src/cgame | grep -i framebuffer
grep -rn "framebuffer" src/cgame
```
Identify whether cgame reads any GL-specific member (e.g. a GL texture name) vs. just passing the pointer to `Draw2DFramebuffer`/`DestroyFramebuffer`.

- [ ] **Step 2: If no GL field is read — document and skip to commit**

If cgame only passes the handle (expected), add a one-line comment above `r_framebuffer_t` in `r_framebuffer.h`: `/* Opaque to cgame; backends own the underlying resources. */` No further change.

- [ ] **Step 3: If a GL field IS read — add an accessor**

Add to `r_framebuffer.h`/`.c` the minimal accessor cgame needs (e.g. width/height) and replace the direct field read in cgame with the accessor call. Keep GL fields out of any path cgame compiles.

- [ ] **Step 4: Build (gpuserv) + guardrail**

Run the Task 1 Step 6 build (expect `EXIT_0`, `0`) and `./scripts/check-renderer-boundary.sh` (expect no new cgame violations).

- [ ] **Step 5: Commit**

```bash
git add src/client/renderer/r_framebuffer.h src/client/renderer/r_framebuffer.c src/cgame
git commit -m "renderer: treat r_framebuffer_t as opaque across the cgame boundary"
```

---

### Task 4: Introduce the `r_backend_t` vtable and dispatch lifecycle/frame entry points

Add the backend interface, a GL implementation that fills it, and convert the public lifecycle/frame `R_*` functions to dispatch through the active backend. No behavior change: there is exactly one backend (`gl`).

**Files:**
- Create: `src/client/renderer/r_backend.h` (the `r_backend_t` struct, `extern r_backend_t *r_backend;`, selection API)
- Create: `src/client/renderer/r_backend_gl.c` (the GL backend instance + `R_SelectBackend`)
- Modify: `src/client/renderer/r_main.c` (`R_Init`:dispatch + select backend; `R_BeginFrame`/`R_EndFrame`/`R_DrawMainView`/`R_DrawViewDepth`/`R_InitView` become dispatchers), `src/client/renderer/r_main.h`
- Modify: `src/client/renderer/r_context.c` (context create/update routed via backend), `src/client/renderer/r_post.c` (`R_DrawPost`)
- Modify: `src/main/Makefile.am` / `Quetoo.vs15/libs/librenderer.vcxproj(.filters)` (add new sources)

**Interfaces:**
- Consumes: existing GL implementations of `R_Init`/`R_BeginFrame`/`R_EndFrame`/`R_DrawMainView`/`R_DrawViewDepth`/`R_DrawPost`/`R_InitView`/`R_UpdateContext` (renamed to `R_GL_*`).
- Produces:
```c
typedef struct r_backend_s {
  const char *name;                 // "gl"
  void (*Init)(void);
  void (*Shutdown)(void);
  void (*BeginFrame)(void);
  void (*DrawViewDepth)(r_view_t *view);
  void (*DrawMainView)(r_view_t *view);
  void (*DrawPost)(void);
  void (*EndFrame)(void);
  void (*InitView)(r_view_t *view);
  void (*UpdateContext)(void);
} r_backend_t;

extern r_backend_t *r_backend;     // active backend, never NULL after R_SelectBackend
void R_SelectBackend(void);        // reads cvar r_backend; defaults to gl
```

- [ ] **Step 1: Create `r_backend.h`**

Create the header with the struct and declarations exactly as in Interfaces above (include guard, `r_types.h` include for `r_view_t`).

- [ ] **Step 2: Rename existing GL entry points to `R_GL_*`**

In `r_main.c`/`r_context.c`/`r_post.c`, rename the bodies of `R_BeginFrame`→`R_GL_BeginFrame`, `R_EndFrame`→`R_GL_EndFrame`, `R_DrawMainView`→`R_GL_DrawMainView`, `R_DrawViewDepth`→`R_GL_DrawViewDepth`, `R_DrawPost`→`R_GL_DrawPost`, `R_InitView`→`R_GL_InitView`, `R_UpdateContext`→`R_GL_UpdateContext`. Add `static`/declarations as needed in a new `r_backend_gl.h` or extern in `r_backend_gl.c`. Keep `R_Init`/`R_Shutdown` bodies but factor the GL-specific portions into `R_GL_Init`/`R_GL_Shutdown`.

- [ ] **Step 3: Create `r_backend_gl.c`**

```c
#include "r_local.h"
#include "r_backend.h"

// Declared in the renderer GL TUs (Step 2).
extern void R_GL_Init(void);
extern void R_GL_Shutdown(void);
extern void R_GL_BeginFrame(void);
extern void R_GL_DrawViewDepth(r_view_t *view);
extern void R_GL_DrawMainView(r_view_t *view);
extern void R_GL_DrawPost(void);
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
```

- [ ] **Step 4: Convert the public entry points to dispatchers**

In `r_main.c` add thin public functions:

```c
void R_BeginFrame(void) { r_backend->BeginFrame(); }
void R_EndFrame(void) { r_backend->EndFrame(); }
void R_DrawMainView(r_view_t *view) { r_backend->DrawMainView(view); }
void R_DrawViewDepth(r_view_t *view) { r_backend->DrawViewDepth(view); }
void R_InitView(r_view_t *view) { r_backend->InitView(view); }
```
`R_DrawPost` (in `r_post.c`) → `r_backend->DrawPost();`. `R_UpdateContext` (in `r_context.c`) → `r_backend->UpdateContext();`. In `R_Init`, call `R_SelectBackend();` before using the backend, then `r_backend->Init();` for the GL-specific init.

- [ ] **Step 5: Register new sources in the build**

Add `r_backend.h`, `r_backend_gl.c` to the Linux automake renderer sources (grep `r_main.c` in `src/main/Makefile.am` or the renderer `Makefile.am`) and to `Quetoo.vs15/libs/librenderer.vcxproj` + `.filters`.

- [ ] **Step 6: Build (gpuserv) — expect success, 0 new warnings**

Run the Task 1 Step 6 build. Expected `EXIT_0`, count `0`.

- [ ] **Step 7: Smoke run (parity) on the RTX 4090 (Linux/gpuserv headless)**

```bash
ssh gpuserv 'cd /tmp/rb && sudo make install >/tmp/rb-inst.log 2>&1; echo inst_$?; \
  export DISPLAY=:88; pkill -9 Xvfb 2>/dev/null; rm -f /tmp/.X88-lock; \
  Xvfb :88 -screen 0 1280x720x24 >/tmp/xvfb88.log 2>&1 & sleep 3; \
  timeout 30 quetoo +set r_fullscreen 0 +map omf </dev/null >/tmp/rb-run.log 2>&1 & sleep 22; \
  import -window root /tmp/rb-omf.png; kill %1 2>/dev/null; \
  grep -aiE "error|fail|OpenGL" /tmp/rb-run.log | tail -10'
scp gpuserv:/tmp/rb-omf.png "/c/Users/James/Desktop/rb-omf.png"
```
Expected: `omf` loads and renders under GL; screenshot shows the map + HUD; no new errors. Compare visually to an `upstream/main` capture — must be identical.

- [ ] **Step 8: Commit**

```bash
git add src/client/renderer/r_backend.h src/client/renderer/r_backend_gl.c src/client/renderer/r_main.c src/client/renderer/r_main.h src/client/renderer/r_context.c src/client/renderer/r_post.c src/main/Makefile.am "Quetoo.vs15/libs/librenderer.vcxproj" "Quetoo.vs15/libs/librenderer.vcxproj.filters"
git commit -m "renderer: introduce r_backend_t vtable; dispatch lifecycle/frame via active backend"
```

---

### Task 5: Lock the boundary (include hygiene + CI)

Restrict GL headers to GL-backend translation units and wire the guardrail into the build so regressions fail CI.

**Files:**
- Modify: any client/cgame header that transitively pulls `r_gl.h`/glad outside the GL backend (found via the guardrail)
- Modify: `.github/workflows/build.yml` (run the guardrail before the build)
- Optionally: `Makefile.am` (a `check-boundary` target)

**Interfaces:**
- Produces: a green `./scripts/check-renderer-boundary.sh` and a CI step that runs it.

- [ ] **Step 1: Run the guardrail, list remaining include violations**

```bash
./scripts/check-renderer-boundary.sh; echo "rc=$?"
```
For each reported header outside the GL backend that includes `r_gl.h`/glad, move that include into the `.c` GL-backend TUs that need it, or replace the header's need with forward declarations / `r_types.h`.

- [ ] **Step 2: Fix the include leaks**

Apply the moves/forward-declares until the script reports `renderer boundary OK`.

- [ ] **Step 3: Add a Makefile target**

In the top-level `Makefile.am`, add:

```make
check-boundary:
	$(top_srcdir)/scripts/check-renderer-boundary.sh
```

- [ ] **Step 4: Wire into CI**

In `.github/workflows/build.yml`, add a step early in the Linux job (before the Objectively/MVC checkout/build), e.g.:

```yaml
    - name: Check renderer boundary
      run: ./scripts/check-renderer-boundary.sh
```

- [ ] **Step 5: Build (gpuserv) + guardrail green**

Run the Task 1 Step 6 build (expect `EXIT_0`, `0`) and `./scripts/check-renderer-boundary.sh` (expect `renderer boundary OK`, `rc=0`).

- [ ] **Step 6: Negative test the guardrail**

Temporarily add `#include "r_gl.h"` to `src/cgame/cgame.h`, run the script (expect `rc=1` with a violation), then revert. Confirms the guardrail actually catches leaks.

- [ ] **Step 7: Commit**

```bash
git add scripts/check-renderer-boundary.sh .github/workflows/build.yml Makefile.am src/client src/cgame
git commit -m "renderer: enforce GL/backend boundary in build + CI"
```

---

### Task 6: Windows parity build + upstream packaging

**Files:**
- Modify: `Quetoo.vs15/**` only if new sources need registering (done in Task 4); verify the solution builds.
- Create: `docs/superpowers/pr/renderer-backend-pr-body.md` (PR text)

**Interfaces:**
- Produces: a verified Windows build + a PR to `jdolan/quetoo`.

- [ ] **Step 1: Build the Visual Studio solution (Windows, ClangCL x64 Release)**

Open `Quetoo.vs15/quetoo.sln` (or `quetoo_all.sln`) and build `x64 Release`. Requires sibling `..\..\Objectively` and `..\..\ObjectivelyMVC` checked out at the pre-2.x commits (Objectively `476286b`, ObjectivelyMVC `4947d7c`). Expected: builds `quetoo.exe`, `cgame.dll`, `game.dll` with no new errors.

- [ ] **Step 2: Run on the RTX 4090 (GL) and confirm parity**

Assemble runtime (copy built `quetoo.exe`/`cgame.dll`/`game.dll` over a `C:\Games\Quetoo` install; back up the launcher's modules first). Launch `quetoo.exe +map omf`. Expected: menu, HUD, console, and the 3D scene render exactly as the stock GL build. No crash.

- [ ] **Step 3: Write the PR body**

Create `docs/superpowers/pr/renderer-backend-pr-body.md` following `.github/PULL_REQUEST_TEMPLATE.md` (Summary / Changes / Testing / Notes). Summary: "Pluggable renderer backend + backend-neutral cgame ABI (no behavior change)." Tick only verified Testing boxes. No issue number exists — state so. No AI attribution.

- [ ] **Step 4: Push and open the PR**

```bash
git push -u origin feature/renderer-backend
gh pr create --repo jdolan/quetoo --base main --head Eclipse1982:feature/renderer-backend \
  --title "renderer: pluggable backend boundary + backend-neutral cgame ABI" \
  --body-file docs/superpowers/pr/renderer-backend-pr-body.md
```
Expected: PR URL printed.

---

## Self-Review

**Spec coverage:**
- Backend vtable (`r_backend_t`) → Task 4. ✓
- De-GL ABI: `GLenum`→enum → Task 1; `GLint`→`int32_t` → Task 2; opaque framebuffer → Task 3. ✓
- Boundary hygiene + guardrail → Task 0 (script) + Task 5 (enforce/CI). ✓
- Verification (build, parity, guardrail) → in each task; Windows parity → Task 6. ✓
- Upstream packaging → Task 6. ✓

**Placeholder scan:** Conditional work in Task 3 (accessor only if a GL field is read) is bounded with explicit both-branches instructions, not a placeholder. Task 1 references the `glDrawArrays` site and `r_draw_3d_arrays_t.mode` field discovered by grep — exact code shown for the mapping helper. No TBD/TODO remain.

**Type consistency:** `r_draw_arrays_mode_t` (Task 1) used consistently in `R_Draw3DLines` and `cgi->Draw3DLines`. `r_backend_t` member names (Task 4) match the dispatcher calls in Step 4. `R_GL_*` rename targets match the `extern` declarations in `r_backend_gl.c`.

**Note for implementer:** exact line numbers cite `upstream/main` at branch creation; if drift is found, locate by symbol name. This refactor's correctness rests on *compilation + boundary guardrail + visual parity*, not unit tests (renderer needs a GPU).
