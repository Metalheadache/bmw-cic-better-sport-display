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
cat > "$tmp/app.c" <<'HOOK'
#define live_turbo test_subscription
#define live_reset_peak test_reset
#define live_status test_status
HOOK
cat app/app.c >> "$tmp/app.c"
cat >> "$tmp/app.c" <<'HOOK'
int port_worker(void){return work.busy;}
int port_ready(void){return work.ready;}
int port_restart(void){return restart||first||prefs.open||prefs.panel;}
int port_menu(void){return !!prefs.panel;}
int port_diagnostics(void){return prefs.diagnostics ? 1+prefs.held : 0;}
const char *port_heading(void){return page.heading;}
const char *port_connection(void){return page.detail[LINK_ROW].value;}
const char *port_channel(unsigned i){return page.channel[i].value;}
int port_save_error(void){return prefs.error;}
unsigned port_view(void){return view;}
unsigned port_stored(void){return read_preferences();}
unsigned port_edit(void){return prefs.edit;}
#undef live_turbo
#undef live_reset_peak
#undef live_status
extern void live_status(LiveStatus *);
static int override_link;
static const char *link_label;
void port_transport(const char *s){override_link=1;link_label=s;}
void test_status(LiveStatus *s){
    live_status(s);
    if(override_link)s->transport=link_label;
}
extern void live_turbo(int);
extern void live_reset_peak(void);
int subscribed,peak_resets;
void test_subscription(int enabled){subscribed=enabled;live_turbo(enabled);}
void test_reset(void){++peak_resets;live_reset_peak();}
HOOK
for unit in "$tmp/app.c" app/src/damage.c "$tmp/render.c" app/vendor/plutovg-*.c; do
    clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -Os -fPIC -std=gnu99 -ffreestanding -nostdinc -isystem "$SDK/include-app/libc" \
        -isystem "$(clang -print-resource-dir)/include" -Iapp -Iapp/src -I"$SDK/include" \
        -DLV_CONF_INCLUDE_SIMPLE -c "$unit" -o "$tmp/$(basename "$unit").o"
done
build_ui_test() {
    clang ${SANITIZE:+-fsanitize=address -fno-omit-frame-pointer} -O2 -std=gnu99 -DLV_CONF_INCLUDE_SIMPLE -I"$SDK/include" -Iapp/src \
        "tests/$1.c" tests/files.c app/live/*.c app/src/telemetry.c "$tmp"/*.o "$LVGL_LIB" -lm -o "$tmp/$1"
}
build_ui_test startup
for mode in normal queued mid-fade diagnosis resume hidden owned-release owned-timeout switch-timeout slow-tick irregular refused early-loss; do
    "$tmp/startup" "$mode"
done
build_ui_test controller
"$tmp/controller"
