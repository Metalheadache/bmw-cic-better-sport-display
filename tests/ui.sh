#!/bin/sh
# Requires a native LVGL build using the exact CFW configuration.
set -eu
cd "$(dirname "$0")/.."
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
: "${LVGL_LIB:?Set LVGL_LIB to the CFW host LVGL 8 shared library}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp app/src/render.c "$tmp/render.c"
cat >> "$tmp/render.c" <<'HOOK'
int port_layout(void){return layout;}
const char *port_label(void){return Q(state)->textContent;}
int port_hot_lamp(void){return Q(b_hot)->opacity==1;}
void port_blank_label(void){
    Style initial={"#000","start",1,1,16};
    Q(state)->textContent="";
    paint_retained(color(background),initial);
}
void port_repaint(void){
    plutovg_color_t bg=color(background);
    plutovg_surface_clear(screen,&bg);
    Style initial={"#000","start",1,1,16};
    draw(nodes,initial);
}
HOOK
cp app/app.c "$tmp/app.c"
cat >> "$tmp/app.c" <<'HOOK'
int port_worker(void){return work.busy;}
int port_ready(void){return work.ready;}
int port_restart(void){return restart||first;}
HOOK
for unit in "$tmp/app.c" app/src/damage.c "$tmp/render.c" app/vendor/plutovg-*.c; do
    clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -Os -fPIC -std=gnu99 -ffreestanding -nostdinc -isystem "$SDK/include-app/libc" \
        -isystem "$(clang -print-resource-dir)/include" -Iapp -Iapp/src -I"$SDK/include" \
        -DLV_CONF_INCLUDE_SIMPLE -c "$unit" -o "$tmp/$(basename "$unit").o"
done
clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -O2 -std=gnu99 -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -Iapp/src \
    tests/controller.c tests/files.c app/live/*.c app/src/telemetry.c "$tmp"/*.o "$LVGL_LIB" -lm -o "$tmp/ui"
"$tmp/ui"
