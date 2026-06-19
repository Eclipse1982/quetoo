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
