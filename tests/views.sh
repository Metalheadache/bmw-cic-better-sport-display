#!/bin/sh
# Set PREVIEWS to export native 1280x480 PNGs. No screenshots or vehicle needed.
set -eu
cd "$(dirname "$0")/.."
: "${SDK:?Set SDK to the extracted CFW SDK directory}"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp app/src/render.c "$tmp/render.c"
cat >> "$tmp/render.c" <<'HOOK'
const char *port_readout(int slot){
    if(slot==SPEED)return m.speed;
    if(slot==RPM)return m.rpm;
    if(slot==BOOST && layout==1)return Q(gear)->textContent;
    return m.text[slot];
}
void port_repaint(void){
    Style initial={"#000","start",1,1,16};
    plutovg_color_t bg=color(background);
    plutovg_surface_clear(screen,&bg);
    /* The drive backdrop already includes part of the M Track foreground.
       A full reference repaint must start without either glow bank. */
    if(layout==6 && drive_base){
        unsigned *save=backdrop,*other=other_backdrop;
        int ready=back_ready,hatch=hatch_mode;
        float glow=cached_glow;
        backdrop=other_backdrop=NULL;
        back_ready=0;
        draw(nodes,initial);
        free(backdrop);
        backdrop=save;other_backdrop=other;
        back_ready=ready;cached_glow=glow;hatch_mode=hatch;
    }else draw(nodes,initial);
}
int port_physics(void){
    return m.state==READY && m.r==6270 && m.limit==8000 && !m.low &&
           m.n[OIL]==102 && m.n[CLT]==89 && (layout!=6 || fabs(m.pk-62./110)<.0001);
}
HOOK
for unit in app/src/damage.c "$tmp/render.c" app/vendor/plutovg-*.c; do
    clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -Os -std=gnu99 -ffreestanding -nostdinc \
        -isystem "$SDK/include-app/libc" -isystem "$(clang -print-resource-dir)/include" \
        -Iapp -Iapp/src -I"$SDK/include" -DLV_CONF_INCLUDE_SIMPLE \
        -c "$unit" -o "$tmp/$(basename "$unit").o"
done
clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -O2 -std=gnu99 -Iapp/src \
    tests/views.c tests/files.c app/src/telemetry.c "$tmp"/*.o -lm -lz -o "$tmp/views"
"$tmp/views"
