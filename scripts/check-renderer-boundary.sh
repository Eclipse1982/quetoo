#!/bin/sh
# Fails if OpenGL leaks across the renderer backend boundary.
#
# Policy:
#   - cgame, client/ui, and non-renderer client code must be GL-free.
#   - Everything under src/client/renderer/ (both .c and .h) MAY use GL.
#
# Checks:
#   1. No GL tokens anywhere under src/cgame.
#   2. cgame.h public ABI must be GL-free (explicit, belt-and-suspenders).
#   3. Only files under src/client/renderer/ may #include r_gl.h or glad/.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
status=0

# 1. No GL tokens anywhere under src/cgame.
#    Match GL type names, GL_ constants, r_gl.h, and glad/ include paths.
#    Use "glad/" (not bare "glad") to avoid matching the English word.
if grep -rnE '\b(GLint|GLuint|GLenum|GLsizei|GLfloat|GL_[A-Z_]+)\b|\br_gl\.h\b|glad/' \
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

# 3. Only src/client/renderer/ files may include r_gl.h or glad/.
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

if [ "$status" -eq 0 ]; then
  echo "renderer boundary OK"
fi
exit "$status"
