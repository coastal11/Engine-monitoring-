#!/bin/sh
# Build the browser demo: one self-contained HTML file (web/dist/index.html).
# Needs Emscripten (apt install emscripten, or emsdk).
set -e
cd "$(dirname "$0")/.."
emcmake cmake -S . -B build/web -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build/web -j
mkdir -p web/dist
python3 - <<'PY'
tpl = open('web/demo_template.html').read()
js = open('build/web/edm_web.js').read().replace('</script', '<\\/script')
open('web/dist/index.html', 'w').write(tpl.replace('/*EDM_MODULE*/', js))
print('wrote web/dist/index.html')
PY
