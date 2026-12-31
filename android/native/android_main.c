/*
 * android_main.c - SDL3 entry on Android for Watch_Dogs (Disrupt Engine, Win64, DX11).
 * SDLActivity calls SDL_main on its SDLThread with <game dir> <user dir>.
 */
#define _GNU_SOURCE
#include "w64.h"
#include <SDL3/SDL.h>
#include <android/log.h>
#include <android/native_window.h>
#include <dlfcn.h>
#include <jni.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <ucontext.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *hp_wsi_set_window(ANativeWindow *window);
int hp_wsi_has_window(void);
void hp_wsi_set_screen(uint32_t w, uint32_t h);
void hp_wsi_pause(int paused, int wait_ms);
void hp_dxvk_save_pipeline_cache(void) __attribute__((weak));
void wdLoadCustomVulkanDriver(const char *tempDir);
const char *wdGetVulkanDriverSummary(void);
const char *wdGetDetectedGpu(void);
void w64_user32_set_screen(int w, int h);
void w64_user32_post_input(uint32_t msg, uint64_t wp, uint64_t lp);
void w64_user32_key_state(int vk, int down);
void w64_user32_mouse_pos(int x, int y);
void w64_user32_raw_mouse(int dx, int dy, uint16_t buttons, int16_t wheel);
void w64_user32_key(int vk, int down);
void w64_user32_click(int x, int y);
void w64_user32_hold_frames(int n);
unsigned long hp_present_count(void);
void w64_xinput_set(int idx, int connected, uint16_t buttons, uint8_t lt, uint8_t rt,
                    int16_t lx, int16_t ly, int16_t rx, int16_t ry);

extern __thread uint8_t *w64_teb;
CPU *w64_cpu(void);
const char *w64_current_hostfn(void);
int w64_user32_mode(int i, int *w, int *h);

static void on_fault(int sig, siginfo_t *si, void *uc)
{
    void *hpc = NULL;
    unsigned long long lr = 0, sp = 0;
#if defined(__aarch64__)
    if (uc) {
        const mcontext_t *mc = &((ucontext_t *)uc)->uc_mcontext;
        hpc = (void *)(uintptr_t)mc->pc;
        lr = (unsigned long long)mc->regs[30];
        sp = (unsigned long long)mc->sp;
    }
#elif defined(__x86_64__)
    if (uc) hpc = (void *)((ucontext_t *)uc)->uc_mcontext.gregs[REG_RIP];
#endif
    Dl_info dli;
    memset(&dli, 0, sizeof dli);
    const char *hsym = (hpc && dladdr(hpc, &dli) && dli.dli_sname) ? dli.dli_sname : "?";
    const char *hobj = (hpc && dli.dli_fname) ? dli.dli_fname : "?";
    uint64_t gva = 0;
    size_t goff = 0;
#ifdef W64_LAZY_JIT
    extern uint64_t w64_jit_lookup_host_pc(size_t host_pc, size_t *off_out);
    if (hpc) gva = w64_jit_lookup_host_pc((size_t)(uintptr_t)hpc, &goff);
#endif
    w64_log("[CRASH] signal %d addr=%p host_pc=%p (%s in %s) lr=%#llx sp=%#llx guest_fn=%#llx+%#zx last_hostfn=%s",
            sig, si ? si->si_addr : NULL, hpc, hsym, hobj, lr, sp,
            (unsigned long long)gva, goff, w64_current_hostfn());
#ifdef W64_LAZY_JIT
    { void w64_jit_sync_fault(CPU *c); if (w64_teb) w64_jit_sync_fault(w64_cpu()); }
#endif
    if (w64_teb) w64_backtrace(w64_cpu());
    fflush(stderr);
    _exit(128 + sig);
}

void w64_shutdown(int code)
{
    w64_log("[android] exit %d", code);
    _exit(code);
}

static void env_from_property(void)
{
    char v[PROP_VALUE_MAX] = "";
    __system_property_get("debug.wdrecomp.env", v);
    if (!v[0]) return;
    char *save = NULL;
    for (char *t = strtok_r(v, ";", &save); t; t = strtok_r(NULL, ";", &save)) {
        char *eq = strchr(t, '=');
        if (!eq) continue;
        *eq = 0;
        setenv(t, eq + 1, 1);
        __android_log_print(ANDROID_LOG_INFO, "WDRecomp", "env %s=%s", t, eq + 1);
    }
}

static int g_rc = -1;
static void *game_thread(void *arg)
{
    (void)arg;
    if (w64_load(w64_gamedir)) { w64_log("[android] cannot load the game from %s", w64_gamedir); g_rc = 2; return NULL; }
    g_rc = w64_run_entry();
    w64_log("[android] game returned %d", g_rc);
    w64_shutdown(g_rc);
    return NULL;
}

static SDL_Window *g_win;
static SDL_AudioStream *g_astream;
static int g_ach = 2;
static pthread_mutex_t g_audio_mu = PTHREAD_MUTEX_INITIALIZER;

static void attach_surface(void)
{
    ANativeWindow *nw = SDL_GetPointerProperty(SDL_GetWindowProperties(g_win), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, NULL);
    hp_wsi_set_window(nw);
    w64_log("[android] surface %p", (void *)nw);
}

#define WM_ACTIVATEAPP 0x001C

static bool SDLCALL app_lifecycle_watch(void *userdata, SDL_Event *e)
{
    (void)userdata;
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        if (g_astream) {
            SDL_PauseAudioStreamDevice(g_astream);
            SDL_ClearAudioStream(g_astream);
        }
        w64_user32_post_input(WM_ACTIVATEAPP, 0, 0);
        hp_wsi_pause(1, 2000);
        hp_wsi_set_window(NULL);
        if (hp_dxvk_save_pipeline_cache) hp_dxvk_save_pipeline_cache();
        w64_log("[android] paused (surface detached)");
    } else if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        attach_surface();
        hp_wsi_pause(0, 0);
        if (g_astream) SDL_ResumeAudioStreamDevice(g_astream);
        w64_user32_post_input(WM_ACTIVATEAPP, 1, 0);
    }
    return true;
}

/* ---- audio: WASAPI -> single smooth SDL3 stereo float stream ---- */
static int g_dev_frames = 1024;
int w64_audio_sink_open(int rate, int channels)
{
    pthread_mutex_lock(&g_audio_mu);
    if (g_astream) {
        pthread_mutex_unlock(&g_audio_mu);
        return 0;
    }
    const char *ll_env = getenv("W64_AUDIO_LL");
    int low_latency = (ll_env && *ll_env) ? atoi(ll_env) : 1;
    SDL_SetHint(SDL_HINT_ANDROID_LOW_LATENCY_AUDIO, low_latency ? "1" : "0");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, low_latency ? "512" : "1024");
    SDL_AudioSpec spec = { SDL_AUDIO_F32, channels, rate };
    g_astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    if (!g_astream && low_latency) {
        low_latency = 0;
        SDL_SetHint(SDL_HINT_ANDROID_LOW_LATENCY_AUDIO, "0");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "1024");
        g_astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
    }
    if (!g_astream) {
        w64_log("[android] audio: %s", SDL_GetError());
        pthread_mutex_unlock(&g_audio_mu);
        return -1;
    }
    g_ach = channels;
    SDL_AudioSpec dev_spec = { 0 };
    int dev_frames = 0;
    SDL_AudioDeviceID dev_id = SDL_GetAudioStreamDevice(g_astream);
    if (dev_id && SDL_GetAudioDeviceFormat(dev_id, &dev_spec, &dev_frames) && dev_frames > 0)
        g_dev_frames = dev_frames;
    w64_log("[android] audio opened: driver=%s dev=%dHz %dch frames=%d (req=%dHz %dch) ll=%d",
            SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?",
            dev_spec.freq, dev_spec.channels, g_dev_frames, rate, channels, low_latency);
    SDL_ResumeAudioStreamDevice(g_astream);
    pthread_mutex_unlock(&g_audio_mu);
    return 0;
}
void w64_audio_sink_write(const float *frames, int n) { if (g_astream) SDL_PutAudioStreamData(g_astream, frames, n * g_ach * (int)sizeof(float)); }
int w64_audio_sink_queued(void) { return g_astream ? SDL_GetAudioStreamQueued(g_astream) / (g_ach * (int)sizeof(float)) : 0; }
int w64_audio_sink_dev_frames(void) { return g_dev_frames; }

/* ---- gamepads -> XInput pad 0 (SDL hardware gamepad + on-screen PadView) ---- */
static SDL_Gamepad *g_pad;
static struct { uint16_t buttons; uint8_t lt, rt; int16_t lx, ly, rx, ry; } g_hw, g_vpad;
static pthread_mutex_t g_pad_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_sw, g_sh;

static void pad_publish(void)
{
    pthread_mutex_lock(&g_pad_mu);
    #define PICK(f) (g_vpad.f ? g_vpad.f : g_hw.f)
    w64_xinput_set(0, 1, g_hw.buttons | g_vpad.buttons,
                   g_hw.lt > g_vpad.lt ? g_hw.lt : g_vpad.lt,
                   g_hw.rt > g_vpad.rt ? g_hw.rt : g_vpad.rt,
                   PICK(lx), PICK(ly), PICK(rx), PICK(ry));
    #undef PICK
    pthread_mutex_unlock(&g_pad_mu);
}

static uint16_t xbutton(int b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return 0x1000; case SDL_GAMEPAD_BUTTON_EAST: return 0x2000;
    case SDL_GAMEPAD_BUTTON_WEST: return 0x4000; case SDL_GAMEPAD_BUTTON_NORTH: return 0x8000;
    case SDL_GAMEPAD_BUTTON_BACK: return 0x20; case SDL_GAMEPAD_BUTTON_START: return 0x10;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: return 0x40; case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return 0x80;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return 0x100; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return 0x200;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return 0x1; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return 0x2;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return 0x4; case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return 0x8;
    }
    return 0;
}

static int16_t inv(int16_t v) { return v == -32768 ? 32767 : (int16_t)-v; }

static void gamepad_event(const SDL_Event *e)
{
    switch (e->type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (!g_pad) { g_pad = SDL_OpenGamepad(e->gdevice.which); w64_log("[android] gamepad %s", g_pad ? SDL_GetGamepadName(g_pad) : "?"); }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (g_pad && SDL_GetGamepadID(g_pad) == e->gdevice.which) { SDL_CloseGamepad(g_pad); g_pad = NULL; memset(&g_hw, 0, sizeof g_hw); }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        uint16_t m = xbutton(e->gbutton.button);
        if (e->gbutton.down) g_hw.buttons |= m; else g_hw.buttons &= (uint16_t)~m;
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int16_t v = e->gaxis.value;
        switch (e->gaxis.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX: g_hw.lx = v; break;
        case SDL_GAMEPAD_AXIS_LEFTY: g_hw.ly = inv(v); break;
        case SDL_GAMEPAD_AXIS_RIGHTX: g_hw.rx = v; break;
        case SDL_GAMEPAD_AXIS_RIGHTY: g_hw.ry = inv(v); break;
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: g_hw.lt = (uint8_t)(v > 0 ? v >> 7 : 0); break;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: g_hw.rt = (uint8_t)(v > 0 ? v >> 7 : 0); break;
        }
        break;
    }
    default: return;
    }
    pad_publish();
}

JNIEXPORT void JNICALL Java_ch_plum_wdrecomp_WdActivity_nativeSetPad(JNIEnv *env, jclass cls, jint buttons, jint lt, jint rt,
                                                                       jint lx, jint ly, jint rx, jint ry)
{
    (void)env; (void)cls;
    pthread_mutex_lock(&g_pad_mu);
    g_vpad.buttons = (uint16_t)buttons; g_vpad.lt = (uint8_t)lt; g_vpad.rt = (uint8_t)rt;
    g_vpad.lx = (int16_t)lx; g_vpad.ly = (int16_t)ly; g_vpad.rx = (int16_t)rx; g_vpad.ry = (int16_t)ry;
    pthread_mutex_unlock(&g_pad_mu);
    pad_publish();
}

static void *tap_thread(void *arg)
{
    uint64_t packed = (uint64_t)(uintptr_t)arg;
    int px = (int)(uint32_t)(packed & 0xFFFFFFFFu);
    int py = (int)(uint32_t)(packed >> 32);
    w64_user32_click(px, py);
    return NULL;
}

JNIEXPORT void JNICALL Java_ch_plum_wdrecomp_WdActivity_nativeTap(JNIEnv *env, jclass cls, jfloat x, jfloat y)
{
    (void)env; (void)cls;
    int px = (int)(x * (float)(g_sw > 0 ? g_sw : 1280));
    int py = (int)(y * (float)(g_sh > 0 ? g_sh : 720));
    uint64_t packed = (uint64_t)(uint32_t)px | ((uint64_t)(uint32_t)py << 32);
    pthread_t th;
    if (pthread_create(&th, NULL, tap_thread, (void *)(uintptr_t)packed) == 0) pthread_detach(th);
}

JNIEXPORT void JNICALL Java_ch_plum_wdrecomp_WdActivity_nativeLook(JNIEnv *env, jclass cls, jfloat dx, jfloat dy)
{
    (void)env; (void)cls;
    int mx = (int)(dx * (float)(g_sw > 0 ? g_sw : 1280) * 1.2f);
    int my = (int)(dy * (float)(g_sh > 0 ? g_sh : 720) * 1.2f);
    if (mx || my) w64_user32_raw_mouse(mx, my, 0, 0);
}

extern void w64_jit_stats(uint64_t *compiled_out, uint64_t *cached_out) __attribute__((weak));
extern uint64_t hp_native_present_count(void) __attribute__((weak));

JNIEXPORT jlongArray JNICALL Java_ch_plum_wdrecomp_WdActivity_nativeBootStats(JNIEnv *env, jclass cls)
{
    (void)cls;
    uint64_t comp = 0, cached = 0;
    if (w64_jit_stats) w64_jit_stats(&comp, &cached);
    uint64_t presents = hp_native_present_count ? hp_native_present_count() : 0;
    jlong vals[3] = { (jlong)comp, (jlong)cached, (jlong)presents };
    jlongArray out = (*env)->NewLongArray(env, 3);
    if (out) (*env)->SetLongArrayRegion(env, out, 0, 3, vals);
    return out;
}

JNIEXPORT void JNICALL Java_ch_plum_wdrecomp_WdActivity_nativeKey(JNIEnv *env, jclass cls, jint vk, jboolean down)
{
    (void)env; (void)cls;
    if (vk) w64_user32_key((int)vk, down ? 1 : 0);
}

static int vk_from_scancode(int sc)
{
    if (sc >= 4 && sc <= 29) return 'A' + (sc - 4);
    if (sc >= 30 && sc <= 38) return '1' + (sc - 30);
    if (sc == 39) return '0';
    if (sc >= 58 && sc <= 69) return 0x70 + (sc - 58);
    switch (sc) {
    case 40: return 0x0D; case 41: return 0x1B; case 42: return 0x08; case 43: return 0x09; case 44: return 0x20;
    case 45: return 0xBD; case 46: return 0xBB; case 47: return 0xDB; case 48: return 0xDD; case 49: return 0xDC;
    case 51: return 0xBA; case 52: return 0xDE; case 53: return 0xC0; case 54: return 0xBC; case 55: return 0xBE;
    case 56: return 0xBF; case 57: return 0x14;
    case 73: return 0x2D; case 74: return 0x24; case 75: return 0x21; case 76: return 0x2E; case 77: return 0x23;
    case 78: return 0x22; case 79: return 0x27; case 80: return 0x25; case 81: return 0x28; case 82: return 0x26;
    case 224: case 228: return 0x11;
    case 225: case 229: return 0x10;
    case 226: case 230: return 0x12;
    }
    return 0;
}

static void key(const SDL_KeyboardEvent *k)
{
    int vk = vk_from_scancode(k->scancode);
    if (vk) w64_user32_key(vk, k->type == SDL_EVENT_KEY_DOWN);
}

static void mkdirs(const char *path)
{
    char buf[1400];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') { *p = '\0'; mkdir(buf, 0777); *p = '/'; }
    }
    mkdir(buf, 0777);
}


static int wd_percent_from_env(const char *name)
{
    const char *s = getenv(name);
    int value = (s && *s) ? atoi(s) : 100;
    if (value < 25) value = 25;
    if (value > 100) value = 100;
    return 25 + ((value - 25 + 2) / 5) * 5;
}

static const char *wd_lod_from_percent(int percent)
{
    if (percent < 50) return "low";
    if (percent <= 75) return "medium";
    return "high";
}

/* Update one XML opening-tag attribute without replacing unrelated profile data.
 * insert_missing=0 is used for unverified CrowdDensity/Density fields: change them
 * only if the user's existing profile already contains those attribute names. */
static int wd_xml_set_attr(char *xml, size_t capacity,
                           const char *tag, const char *attribute,
                           const char *value, int insert_missing)
{
    char needle[96];
    snprintf(needle, sizeof(needle), "<%s", tag);
    char *start = strstr(xml, needle);
    if (!start) return 0;

    char after = start[strlen(needle)];
    if (after != ' ' && after != '\t' && after != '\r' &&
        after != '\n' && after != '>' && after != '/') return 0;

    char *end = start + strlen(needle);
    char quote = 0;
    while (*end) {
        if (quote) {
            if (*end == quote) quote = 0;
        } else if (*end == '"' || *end == '\'') {
            quote = *end;
        } else if (*end == '>') {
            break;
        }
        ++end;
    }
    if (!*end) return 0;

    size_t attr_len = strlen(attribute);
    char *a = start;
    while ((a = strstr(a, attribute)) != NULL && a < end) {
        int boundary = a == start || a[-1] == ' ' || a[-1] == '\t'
                || a[-1] == '\r' || a[-1] == '\n';
        char *eq = a + attr_len;
        if (boundary && eq < end && *eq == '=') {
            char q = eq[1];
            if (q != '"' && q != '\'') return 0;
            char *v = eq + 2;
            char *close = strchr(v, q);
            if (!close || close > end) return 0;

            size_t old_len = (size_t)(close - v);
            size_t new_len = strlen(value);
            size_t total_len = strlen(xml);
            if (new_len > old_len &&
                total_len + (new_len - old_len) + 1 > capacity) return 0;

            memmove(v + new_len, close, total_len - (size_t)(close - xml) + 1);
            memcpy(v, value, new_len);
            return 1;
        }
        a += attr_len;
    }

    if (!insert_missing) return 0;

    size_t position = (size_t)(end - xml);
    if (position > 0 && xml[position - 1] == '/') --position;

    size_t value_len = strlen(value);
    size_t add_len = 1 + attr_len + 2 + value_len + 1;
    size_t total_len = strlen(xml);
    if (total_len + add_len + 1 > capacity) return 0;

    memmove(xml + position + add_len, xml + position, total_len - position + 1);
    char *out = xml + position;
    *out++ = ' ';
    memcpy(out, attribute, attr_len);
    out += attr_len;
    *out++ = '=';
    *out++ = '"';
    memcpy(out, value, value_len);
    out += value_len;
    *out = '"';
    return 1;
}

static int wd_patch_profile_xml(const char *path, int sw, int sh,
                                const char *texture, const char *aa,
                                const char *qlevel, const char *environment_level,
                                const char *geometry_level, const char *shadow_level,
                                const char *reflection_level, const char *ssao_level,
                                int pedestrian_pct, int traffic_pct)
{
    FILE *in = fopen(path, "rb");
    if (!in) return 0;
    if (fseek(in, 0, SEEK_END) != 0) { fclose(in); return 0; }
    long file_len = ftell(in);
    if (file_len < 1 || file_len > (8 * 1024 * 1024)) { fclose(in); return 0; }
    rewind(in);

    size_t capacity = (size_t)file_len + 8192;
    char *xml = (char *)malloc(capacity);
    if (!xml) { fclose(in); return 0; }
    size_t bytes = fread(xml, 1, (size_t)file_len, in);
    fclose(in);
    if (bytes != (size_t)file_len) { free(xml); return 0; }
    xml[bytes] = '\0';

    if (!strstr(xml, "<RenderProfile") || !strstr(xml, "<quality")) {
        w64_log("[config] GamerProfile.xml missing expected RenderProfile/quality tags; left unchanged");
        free(xml);
        return 0;
    }

    char sx[24], sy[24], ped[16], traffic[16];
    snprintf(sx, sizeof(sx), "%d", sw);
    snprintf(sy, sizeof(sy), "%d", sh);
    snprintf(ped, sizeof(ped), "%.2f", pedestrian_pct / 100.0);
    snprintf(traffic, sizeof(traffic), "%.2f", traffic_pct / 100.0);

    int updates = 0;
    updates += wd_xml_set_attr(xml, capacity, "RenderProfile", "ResolutionX", sx, 1);
    updates += wd_xml_set_attr(xml, capacity, "RenderProfile", "ResolutionY", sy, 1);
    updates += wd_xml_set_attr(xml, capacity, "RenderProfile", "PCCustomTextureQuality", texture, 1);
    updates += wd_xml_set_attr(xml, capacity, "RenderProfile", "PCCustomAntialiasingQuality", aa, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ResolutionX", sx, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ResolutionY", sy, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "EnvironmentQuality", environment_level, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "GeometryQuality", geometry_level, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "TerrainQuality", "low", 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ShadowQuality", shadow_level, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ParaboloidReflectionQuality", reflection_level, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "SSAOQuality", ssao_level, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "PostFxQuality", qlevel, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "WaterQuality", qlevel, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "VegetationQuality", qlevel, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ShadingQuality", qlevel, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "ParticlesQuality", qlevel, 1);
    updates += wd_xml_set_attr(xml, capacity, "quality", "AntiAliasingQuality", aa, 1);

    /* These two fields are not present in all GamerProfile.xml variants.
     * Never invent them: update them only where the file already defines them. */
    int crowd_found = 0;
    crowd_found += wd_xml_set_attr(xml, capacity, "RenderProfile", "CrowdDensity", ped, 0);
    crowd_found += wd_xml_set_attr(xml, capacity, "GameProfile", "CrowdDensity", ped, 0);
    int density_found = 0;
    density_found += wd_xml_set_attr(xml, capacity, "RenderProfile", "Density", traffic, 0);
    density_found += wd_xml_set_attr(xml, capacity, "GameProfile", "Density", traffic, 0);
    if (!crowd_found || !density_found) {
        w64_log("[config] optional density attrs found: CrowdDensity=%d Density=%d",
                crowd_found, density_found);
    }

    char temporary[1700];
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    FILE *out = fopen(temporary, "wb");
    if (!out) { free(xml); return 0; }
    size_t output_len = strlen(xml);
    int ok = fwrite(xml, 1, output_len, out) == output_len;
    if (fclose(out) != 0) ok = 0;

    if (ok && rename(temporary, path) == 0) {
        w64_log("[config] patched GamerProfile.xml (%d attrs)", updates);
    } else {
        unlink(temporary);
        w64_log("[config] failed to atomically replace patched GamerProfile.xml");
        ok = 0;
    }

    free(xml);
    return ok;
}

/* Seed a Watch_Dogs GamerProfile.xml using its CustomQuality profile format.
 * Avoid TextureResolutionQuality: NVIDIA's Watch_Dogs guide reports that editing it crashes.
 * Use the documented PCCustomTextureQuality, reflection, LOD, post-FX and AA controls instead. */
static void seed_wd_config(const char *userdir, int sw, int sh, int fps_cap, const char *preset)
{
    char dir[1400], p[1500], mp[1500];
    snprintf(dir, sizeof dir, "%s/C/Users/Player/Documents/My Games/Watch_Dogs/00000000-0000-0000-0000-000000000001", userdir);
    mkdirs(dir);
    snprintf(p, sizeof p, "%s/GamerProfile.xml", dir);
    snprintf(mp, sizeof mp, "%s/.cfg_wd_v2", userdir);

    long pages = sysconf(_SC_PHYS_PAGES), ps = sysconf(_SC_PAGESIZE);
    uint64_t ram = (pages > 0 && ps > 0) ? (uint64_t)pages * (uint64_t)ps : (8ull << 30);
    int low_ram = (ram <= (9ull << 30));
    int is_low = (preset && strcmp(preset, "low") == 0);
    int is_high = (preset && strcmp(preset, "high") == 0);

    int pedestrian_pct = wd_percent_from_env("W64_PEDESTRIAN_DENSITY");
    int traffic_pct = wd_percent_from_env("W64_TRAFFIC_DENSITY");
    int props_pct = wd_percent_from_env("W64_PROPS_DENSITY");
    int environment_pct = pedestrian_pct < traffic_pct ? pedestrian_pct : traffic_pct;

    const char *qlevel = is_low ? "low" : (is_high ? "high" : "medium");
    const char *texq = is_low ? "low" : (is_high ? (low_ram ? "medium" : "high") : "medium");
    const char *aa = is_low ? "off" : "temporalsmaa";
    const char *postfxq = is_low ? "low" : qlevel;
    const char *waterq = is_low ? "low" : qlevel;
    const char *reflectionq = is_low ? "low" : qlevel;
    const char *environment_level = wd_lod_from_percent(environment_pct);
    const char *geometry_level = wd_lod_from_percent(props_pct);

    const char *shadows_env = getenv("W64_SHADOWS_ON");
    int shadows_on = shadows_env ? (atoi(shadows_env) != 0) : !is_low;
    /* The supported minimum is "low"; "off" is not a known ShadowQuality value. */
    const char *shadow_level = shadows_on ? qlevel : "low";
    const char *reflection_level = shadows_on ? reflectionq : "low";
    const char *ssao_level = shadows_on ? "hbao+_low" : "off";

    char want_sig[256];
    snprintf(want_sig, sizeof want_sig,
             "%s:%d:%dx%d:r%d:s%d:p%d:t%d:w%d\n",
             preset ? preset : "balanced", fps_cap, sw, sh, low_ram,
             shadows_on, pedestrian_pct, traffic_pct, props_pct);

    if (access(p, F_OK) != 0) {
        FILE *f = fopen(p, "wb");
        if (!f) return;
        fprintf(f,
        "<GamerProfile bFirstUplayBoot=\"0\" bFirstMPBoot=\"0\" bNeverShowUplayFlow=\"1\" bAskAgainLaterToS=\"0\" NbTimesUserWasAskedForPremiumMembership=\"0\">\r\n"
        "\t<SoundProfile />\r\n"
        "\t<RenderProfile "
        "PCCustomTextureQuality=\"%s\" "
        "PCCustomAntialiasingQuality=\"%s\" "
        "AlphaToCoverage=\"0\" "
        "ResolutionX=\"%d\" ResolutionY=\"%d\" "
        "Quality=\"_runtime\" QualityEditor=\"pc_editor\" "
        "WindowMode=\"0\" WindowPosX=\"-1\" WindowPosY=\"-1\" "
        "Force16_9=\"0\" ForceWidescreen=\"0\" WidescreenFOV=\"0\" "
        "OutputScalingFactor=\"1\" AspectRatio=\"0\" VSync=\"0\" "
        "MaxPrerenderedFrames=\"1\" RefreshRate=\"60\" "
        "MaxDriverBufferedFrames=\"1\" ShowFPS=\"0\" "
        "IsCalibrationSetup=\"1\" ClustersZPassMaxLOD=\"1\" "
        "NewBrightness=\"1\" Contrast_v3=\"1\" NewGammaRamp=\"1\" "
        "GammaRampR=\"1\" GammaRampG=\"1\" GammaRampB=\"1\" "
        "AllowAsynchShaderLoading=\"1\">\r\n"
        "\t\t<CustomQuality>\r\n"
        "\t\t\t<quality "
        "ResolutionX=\"%d\" ResolutionY=\"%d\" "
        "EnvironmentQuality=\"%s\" AntiPortalQuality=\"default\" "
        "PostFxQuality=\"%s\" TextureQuality=\"pc\" "
        "WaterQuality=\"%s\" ParaboloidReflectionQuality=\"%s\" "
        "DepthPassQuality=\"console\" VegetationQuality=\"%s\" "
        "TerrainQuality=\"%s\" GeometryQuality=\"%s\" "
        "LodDitheringQuality=\"console\" ShadowQuality=\"%s\" "
        "ShadingQuality=\"%s\" RoadQuality=\"console\" "
        "EditorQuality=\"console\" ParticlesQuality=\"%s\" "
        "DeferredFxQuality=\"console\" HDR=\"1\" SuperSampling=\"0\" "
        "HighPrecisionNormal=\"1\" RenderSplashes=\"0\" RenderRain=\"0\" "
        "MotionBlurQuality=\"off\" SSAOQuality=\"off\" "
        "DepthOfFieldQuality=\"off\" AntiAliasingQuality=\"%s\" "
        "id=\"_runtime\" />\r\n"
        "\t\t</CustomQuality>\r\n"
        "\t</RenderProfile>\r\n"
        "\t<NetworkProfile />\r\n"
        "\t<GameProfile />\r\n"
        "\t<RealTreeProfile />\r\n"
        "\t<EngineProfile />\r\n"
        "\t<ControlMapProfile />\r\n"
        "\t<AlternateControlMapProfile />\r\n"
        "</GamerProfile>\r\n",
        texq, aa, sw, sh,
        sw, sh, qlevel, postfxq, waterq, reflectionq,
        qlevel, qlevel, qlevel, qlevel, qlevel, qlevel, qlevel, aa);
    fclose(f);
    }

    if (!wd_patch_profile_xml(p, sw, sh, texq, aa, qlevel,
            environment_level, geometry_level, shadow_level,
            reflection_level, ssao_level, pedestrian_pct, traffic_pct)) {
        w64_log("[config] GamerProfile.xml not patched; existing content preserved");
        return;
    }

    FILE *mf = fopen(mp, "wb");
    if (mf) { fputs(want_sig, mf); fclose(mf); }
    w64_log("[android] GamerProfile updated: preset=%s res=%dx%d fps=%d shadows=%s "
            "ped=%d%% traffic=%d%% props=%d%% env=%s geometry=%s terrain=low",
            preset ? preset : "balanced", sw, sh, fps_cap,
            shadows_on ? "on" : "minimum", pedestrian_pct, traffic_pct,
            props_pct, environment_level, geometry_level);
}

__attribute__((visibility("default"))) int SDL_main(int argc, char *argv[])
{
    env_from_property();
    snprintf(w64_gamedir, sizeof w64_gamedir, "%s", argc > 1 ? argv[1] : "/sdcard/Android/data/ch.plum.wdrecomp/files/game");
    snprintf(w64_userdir, sizeof w64_userdir, "%s", argc > 2 ? argv[2] : "/sdcard/Android/data/ch.plum.wdrecomp/files/user");
    mkdir(w64_userdir, 0777);
    setenv("DXVK_STATE_CACHE_PATH", w64_userdir, 0);
    setenv("DXVK_LOG_PATH", w64_userdir, 0);
    /* Enable live frame-rate/frame-time HUD unless a custom HUD is already selected. */
    if (!getenv("DXVK_HUD") || !*getenv("DXVK_HUD"))
        setenv("DXVK_HUD", "fps,frametimes", 0);
    {
        const char *mcache_env = getenv("WD_MESA_CACHE_DIR");
        char mcache[1200];
        if (mcache_env && *mcache_env)
            snprintf(mcache, sizeof mcache, "%s", mcache_env);
        else
            snprintf(mcache, sizeof mcache, "%s/mesa_cache", w64_userdir);
        mkdirs(mcache);
        setenv("MESA_SHADER_CACHE_DIR", mcache, 0);
        setenv("XDG_CACHE_HOME", mcache, 0);
    }
    /* Enable hardware robustBufferAccess/robustness2 for D3D11 out-of-bounds read safety.
     * Keep full DXVK render-pass barriers & store ops (disable RE2-specific RP_OPT/TBDR_OPT
     * shortcuts) so Disrupt Engine's deferred/shadow/readback passes never corrupt GMEM tiles. */
    setenv("HP_DXVK_NO_ROBUST", "0", 0);
    setenv("HP_DXVK_RP_OPT", "0", 0);
    setenv("HP_DXVK_TBDR_OPT", "0", 0);
    setenv("HP_DXVK_NO_INVPOS", "0", 0);
    {
        char errp[1200];
        snprintf(errp, sizeof errp, "%s/stderr.log", w64_userdir);
        if (freopen(errp, "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    }
    {
        static uint8_t altstack[1 << 16];
        stack_t ss = { .ss_sp = altstack, .ss_size = sizeof altstack };
        sigaltstack(&ss, NULL);
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_fault;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGILL, &sa, NULL);
        sigaction(SIGFPE, &sa, NULL);
        sigaction(SIGABRT, &sa, NULL);
    }
    if (!getenv("DXVK_CONFIG_FILE")) {
        const char *fe0 = getenv("W64_FPS_CAP");
        int fcap0 = (fe0 && atoi(fe0) == 30) ? 30 : 60;
        char confp[1200];
        snprintf(confp, sizeof confp, "%s/dxvk.conf", w64_userdir);
        FILE *cf = fopen(confp, "w");
        if (cf) {
            fprintf(cf,
                "d3d11.disableMsaa = True\n"
                "d3d11.relaxedBarriers = False\n"
                "d3d11.floatControls = False\n"
                "dxvk.hud = fps,frametimes\n"
                "dxvk.numCompilerThreads = %d\n"
                "dxgi.maxFrameLatency = %d\n",
                (fcap0 <= 30) ? 2 : 3,
                (fcap0 <= 30) ? 2 : 3);
            fclose(cf);
            setenv("DXVK_CONFIG_FILE", confp, 0);
        }
    }
    char logp[1200];
    snprintf(logp, sizeof logp, "%s/runtime.log", w64_userdir);
    unlink(logp);
    setenv("W64_LOGFILE", logp, 0);
    if (getenv("W64_TRACE")) w64_trace = atoi(getenv("W64_TRACE"));
    { extern int g_eh_trace; if (getenv("W64_EH_TRACE")) g_eh_trace = 1; }
    if (chdir(w64_gamedir)) {}

    /* Load selected Vulkan driver (Auto Adreno-6xx/legacy-7xx Turnip / System / Custom user .zip/.so) BEFORE DXVK init. */
    const char *vk_tmp = getenv("WD_VK_TEMP_DIR");
    wdLoadCustomVulkanDriver(vk_tmp ? vk_tmp : w64_userdir);

    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) { w64_log("[android] SDL_Init: %s", SDL_GetError()); return 1; }
    g_win = SDL_CreateWindow("Watch_Dogs", 0, 0, SDL_WINDOW_FULLSCREEN);
    if (!g_win) { w64_log("[android] SDL_CreateWindow: %s", SDL_GetError()); return 1; }
    SDL_GetWindowSizeInPixels(g_win, &g_sw, &g_sh);
    const char *rs = getenv("W64_RENDER_SIZE");
    if (rs) sscanf(rs, "%dx%d", &g_sw, &g_sh);
    if (g_sw < g_sh) { int t = g_sw; g_sw = g_sh; g_sh = t; }
    const char *fps_env = getenv("W64_FPS_CAP");
    int fps_cap = (fps_env && atoi(fps_env) == 30) ? 30 : 60;
    const char *preset = getenv("W64_GFX_PRESET");
    if (!preset || !*preset) preset = "balanced";
    /* The ARM64 default in arm_tso_mode() is strict mode 3 when no override is set. */
    const char *tso_mode = getenv("SE64_JIT_TSO");
    if (!tso_mode || !*tso_mode) tso_mode = "3";
    w64_user32_set_screen(g_sw, g_sh);
    hp_wsi_set_screen((uint32_t)g_sw, (uint32_t)g_sh);
    char scr[32];
    snprintf(scr, sizeof scr, "%dx%d", g_sw, g_sh);
    setenv("W64_SCREEN", scr, 1);
    seed_wd_config(w64_userdir, g_sw, g_sh, fps_cap, preset);

    /* Self-describing startup diagnostic header (also persisted for 1-Tap Copy Log). */
    w64_log("[diag] GPU: %s", wdGetDetectedGpu());
    w64_log("[diag] %s", wdGetVulkanDriverSummary());
    w64_log("[diag] Render: %dx%d | Preset: %s | FPS cap: %d | tso=%s | JIT: wdjit-v1",
            g_sw, g_sh, preset, fps_cap, tso_mode);
    w64_log("[diag] Game: %s | User: %s | Saves: %s", w64_gamedir, w64_userdir,
            getenv("W64_SAVEDIR") ? getenv("W64_SAVEDIR") : "(default)");
    {
        char diagp[1200];
        snprintf(diagp, sizeof diagp, "%s/last_diag.txt", w64_userdir);
        FILE *df = fopen(diagp, "w");
        if (df) {
            fprintf(df, "GPU: %s\n%s\nRender: %dx%d | Preset: %s | FPS: %d | tso=%s | JIT: wdjit-v1\n",
                    wdGetDetectedGpu(), wdGetVulkanDriverSummary(), g_sw, g_sh, preset, fps_cap, tso_mode);
            fclose(df);
        }
    }
    attach_surface();
    SDL_AddEventWatch(app_lifecycle_watch, NULL);
    pad_publish();

    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 64u << 20);
    pthread_t th;
    if (pthread_create(&th, &at, game_thread, NULL)) { w64_log("[android] pthread_create failed"); return 1; }

    for (;;) {
        SDL_Event e;
        if (!SDL_WaitEvent(&e)) break;
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
            key(&e.key);
            break;
        case SDL_EVENT_GAMEPAD_ADDED: case SDL_EVENT_GAMEPAD_REMOVED: case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            gamepad_event(&e);
            break;
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_EXPOSED:
            if (!hp_wsi_has_window()) {
                attach_surface();
                if (hp_wsi_has_window()) {
                    hp_wsi_pause(0, 0);
                    w64_user32_post_input(WM_ACTIVATEAPP, 1, 0);
                }
            }
            break;
        case SDL_EVENT_TERMINATING:
        case SDL_EVENT_QUIT:
            w64_shutdown(0);
            break;
        default:
            break;
        }
    }
    return 0;
}
