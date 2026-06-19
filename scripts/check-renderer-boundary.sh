#!/bin/sh
# Fails if OpenGL leaks across the renderer backend boundary.
#
# Policy:
#   - cgame, client/ui, and non-renderer client code must be GL-free.
#   - Everything under src/client/renderer/ (both .c and .h) MAY use GL.
#
# Checks:
#   1. No GL tokens anywhere under src/cgame.
#   2. Only files under src/client/renderer/ may #include r_gl.h or glad/.
#   3. The neutralized resource structs r_image_t and r_framebuffer_t in
#      r_types.h must stay GL-free (backend-neutral). These are the structs
#      whose GL fields were moved to opaque void *backend pointers so that
#      cgame and future non-GL backends can use them without GL coupling.
#      NOTE: r_types.h still #includes r_gl.h for other 3D-renderer structs
#      (r_bsp_model_t, r_occlusion_query_t, r_context_t, etc.) — that is
#      intentional and expected. Full r_types.h de-GL is deferred to a later
#      sub-project (3D-under-Vulkan). Only r_image_t and r_framebuffer_t are
#      guarded here.
#
# Scope note: GL token scanning is enforced for src/cgame only. Non-renderer
# client .c/.h files (src/client/*.c, src/client/ui/**) legitimately call into
# the renderer via its public API and are intentionally not scanned here;
# tightening that boundary is future work.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
status=0

# 1. No GL tokens anywhere under src/cgame.
#    Match GL type names, GL_ constants, r_gl.h, and glad/ include paths.
#    Use "glad/" (not bare "glad") to avoid matching the English word.
if grep -rnE '\b(GLint|GLuint|GLenum|GLsizei|GLfloat|GLboolean|GLdouble|GLclampf|GLclampd|GLbitfield|GLsizeiptr|GLintptr|GLchar|GLshort|GLushort|GLbyte|GLubyte|GLvoid|GL_[A-Z_]+)\b|\br_gl\.h\b|glad/' \
     "$root/src/cgame" 2>/dev/null; then
  echo "BOUNDARY VIOLATION: OpenGL tokens found under src/cgame" >&2
  status=1
fi

# 2. Only src/client/renderer/ files may include r_gl.h or glad/.
#    Flag any match outside that directory tree:
#      - src/cgame/**
#      - src/client/ui/**
#      - src/client/*.c  (non-renderer client sources)
gl_includers="$(grep -rlE '#\s*include\s*[<"](glad/[^">]+|r_gl\.h)[>"]' \
     "$root/src/client" "$root/src/cgame" 2>/dev/null || true)"
for f in $gl_includers; do
  case "$f" in
    */src/client/renderer/*) : ;;   # renderer subsystem — allowed
    *)
      echo "BOUNDARY VIOLATION: $f includes GL headers outside the renderer subsystem" >&2
      status=1 ;;
  esac
done

# 3. r_image_t and r_framebuffer_t struct bodies must be GL-free.
#    Isolate each typedef struct block ending in "} r_image_t;" (resp.
#    r_framebuffer_t;) via awk, then grep the extracted body for GL tokens.
r_types="$root/src/client/renderer/r_types.h"
for struct_name in r_image_t r_framebuffer_t; do
  body="$(awk "/^typedef struct[^;]*\{/{buf=\$0; next} buf!=\"\"{buf=buf\"\n\"\$0} /^\} ${struct_name};/{print buf; buf=\"\"; next}" "$r_types")"
  if [ -z "$body" ]; then
    echo "BOUNDARY VIOLATION: could not locate ${struct_name} struct body in $r_types" >&2
    status=1
  elif echo "$body" | grep -qE '\b(GLint|GLuint|GLenum|GLsizei|GLfloat|GLboolean|GLdouble|GLclampf|GLclampd|GLbitfield|GLsizeiptr|GLintptr|GLchar|GLshort|GLushort|GLbyte|GLubyte|GLvoid|GL_[A-Z_]+)\b'; then
    echo "BOUNDARY VIOLATION: ${struct_name} must stay GL-free (backend-neutral)" >&2
    status=1
  fi
done

if [ "$status" -eq 0 ]; then
  echo "renderer boundary OK"
fi
exit "$status"
