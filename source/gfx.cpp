#include <unordered_map>
#include "gfx.hpp"
#include "bridge.hpp"
#include <functional>
#include <algorithm>
#include <string>
#include <vector>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>
#include <cstdio>
#include <SDL_image.h>
#include <glad/glad.h>
#include <EGL/egl.h>
#include "sys.hpp"
#define NANOVG_GL3_IMPLEMENTATION
#include "nanovg/nanovg_gl.h"
#include <cmath>
#include <cstring>
#include <cstdio>

namespace gfx {

NVGcontext* vg = nullptr;
static SDL_Window* window = nullptr;
static SDL_GLContext glctx = nullptr;
static bool docked = false, resizePending = true;
static int pixelW = W, pixelH = H;
void setDocked(bool value) {
    if (value != docked) { docked = value; resizePending = true; }
}
static bool resizeSurface(int w, int h) {
    SDL_SetWindowSize(window, w, h);
    EGLDisplay display = eglGetCurrentDisplay();
    EGLSurface surface = eglGetCurrentSurface(EGL_DRAW);
    EGLint x=0, y=0;
    if (surface == EGL_NO_SURFACE || !eglQuerySurface(display,surface,EGL_WIDTH,&x) ||
        !eglQuerySurface(display,surface,EGL_HEIGHT,&y) || x<=0 || y<=0) return false;
    pixelW=x; pixelH=y;
    SDL_GL_SetSwapInterval(1);
    sys::log("UI surface %dx%d requested %dx%d", x,y,w,h);
    return x==w && y==h;
}
static int fonts[3] = { -1, -1, -1 };

static inline NVGcolor C(Color c) { return nvgRGBA(c.r, c.g, c.b, c.a); }

static bool tryContext(int major, int minor) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
    glctx = SDL_GL_CreateContext(window);
    return glctx != nullptr;
}

// Відео-частина: вікно, контекст OpenGL, NanoVG, шрифти. Окремо — щоб зняти її перед Альбомом і підняти після.
static bool initVideo() {
    // повторна спроба після невдалої: прибрати те, що встигло створитися
    if (vg) { nvgDeleteGL3(vg); vg = nullptr; }
    if (glctx) { SDL_GL_DeleteContext(glctx); glctx = nullptr; }
    if (window) { SDL_DestroyWindow(window); window = nullptr; }
    // повні 8 біт на канал (без цього бувають смуги й «зерно» на темних кольорах) + трафарет для NanoVG
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    window = SDL_CreateWindow("onyxshell", 0, 0, W, H, SDL_WINDOW_OPENGL);
    if (!window) return false;
    if (!tryContext(4, 3) && !tryContext(3, 3)) return false;
    SDL_GL_MakeCurrent(window, glctx);
    SDL_GL_SetSwapInterval(1);
    if (!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) return false;
    sys::startupMark("gl");                                   // старт меню по кроках: вікно й контекст OpenGL
    resizePending = true;
    glDisable(GL_DITHER);   // змішування кольорів «шумом»: на 16-бітному буфері дає саме таке зерно
    vg = nvgCreateGL3(NVG_ANTIALIAS | NVG_STENCIL_STROKES);
    if (!vg) return false;
    sys::startupMark("nanovg");                               // NanoVG: компіляція його шейдерів
    fonts[Regular] = nvgCreateFont(vg, "regular", NXS_RES "fonts/Onest-Regular.ttf");
    fonts[Medium]  = nvgCreateFont(vg, "medium",  NXS_RES "fonts/Onest-Medium.ttf");
    fonts[Semi]    = nvgCreateFont(vg, "semi",    NXS_RES "fonts/Onest-SemiBold.ttf");
    return fonts[Regular] >= 0;
}

bool init() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) return false;
    IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP);
    return initVideo();
}

void shutdown() {
    if (vg) nvgDeleteGL3(vg);
    vg = nullptr;
    if (glctx) SDL_GL_DeleteContext(glctx);
    if (window) SDL_DestroyWindow(window);
    IMG_Quit();
    SDL_Quit();
}

static std::function<void()> g_underlay;
static bool g_underlayHidden = false;
void setUnderlay(std::function<void()> f) { g_underlay = std::move(f); }
void hideUnderlay(bool on) { g_underlayHidden = on; }

void beginFrame() {
    if (resizePending) {
        resizePending=false;
        if (!docked || !resizeSurface(1920,1080)) resizeSurface(W,H);
    }
    glViewport(0, 0, pixelW, pixelH);
    glClearColor(0, 0, 0, 1);
    glDisable(GL_DITHER);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    if (g_underlay && !g_underlayHidden) g_underlay();                             // шар під інтерфейсом (шейдерний фон) — до NanoVG
    nvgBeginFrame(vg, W, H, float(pixelW)/W);
}

// ---------- фон «Топографія» шейдером ----------
// Ізолінії з шуму, що повільно змінюється в часі, і нечастий розсип крапок. Усе рахує відеокарта.
// Дорогий тут лише шум, а він гладкий і міняється повільно. Тому «карту висот» рахуємо рідко (раз на TOPO_STEP) і в половинній
// роздільності, та ще й смужками по кілька рядків за кадр — без сплесків. На екран щокадру йде дешевий шейдер: дві вибірки
// з текстур (попередня й наступна карта), плавний перехід між ними і самі лінії. Лінії рухаються з кожним кадром, а не 12 разів на секунду.
static GLuint topoField = 0, topoProg = 0, topoVao = 0, topoFbo = 0, topoTex[3] = {};
static GLint fieldT = -1, progT = -1, progK = -1, progA = -1, progB = -1, progScale = -1;
static bool topoFailed = false;
constexpr int FW = 640, FH = 360;                         // карта висот
constexpr float TOPO_STEP = .5f;
static int topoA = 0, topoB = 1, topoN = 2, topoRows = 0;   // показуємо перехід A → B, тим часом рядок за рядком готуємо N
static float topoT0 = -1e9f;                              // час карти A; B — на TOPO_STEP пізніше, N — на два

static GLuint compileShader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0; glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { glDeleteShader(sh); return 0; }
    return sh;
}

static const char* TOPO_VS =
    "#version 150 core\n"
    "out vec2 uv;\n"
    "void main(){ vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
#define TOPO_HASH "float h(vec3 p){ p = fract(p * 0.3183099 + 0.1); p *= 17.0; return fract(p.x * p.y * p.z * (p.x + p.y + p.z)); }\n"
// Карта висот, зсунута до нуля: у 16-бітному float біля нуля точність найвища
static const char* TOPO_FIELD_FS =
    "#version 150 core\n"
    "in vec2 uv; out vec4 o; uniform float t;\n"
    TOPO_HASH
    "float n(vec3 x){ vec3 i = floor(x), f = fract(x); f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(mix(h(i), h(i + vec3(1,0,0)), f.x), mix(h(i + vec3(0,1,0)), h(i + vec3(1,1,0)), f.x), f.y),\n"
    "             mix(mix(h(i + vec3(0,0,1)), h(i + vec3(1,0,1)), f.x), mix(h(i + vec3(0,1,1)), h(i + vec3(1,1,1)), f.x), f.y), f.z); }\n"
    "void main(){\n"
    "  vec2 px = vec2(uv.x * 1280.0, (1.0 - uv.y) * 720.0);\n"
    "  float z = t * 0.035;\n"
    "  float v = n(vec3(px / 330.0, z)) * 0.62 + n(vec3(px / 150.0, z * 1.3 + 5.0)) * 0.28 + n(vec3(px / 70.0, z * 1.7 + 9.0)) * 0.10;\n"
    "  o = vec4(v - 0.5, 0.0, 0.0, 1.0);\n"
    "}\n";
static const char* TOPO_LINES_FS =
    "#version 150 core\n"
    "in vec2 uv; out vec4 o; uniform float t, k, scale; uniform sampler2D a, b;\n"
    TOPO_HASH
    "void main(){\n"
    "  vec2 px = vec2(uv.x * 1280.0, (1.0 - uv.y) * 720.0);\n"
    "  float f = (mix(texture(a, uv).r, texture(b, uv).r, k) + 0.5) * 14.0, d = abs(fract(f - 0.5) - 0.5), w = fwidth(f) * scale;\n"
    "  float line = (1.0 - smoothstep(0.0, 1.3 * w, d)) * 0.30;\n"
    "  vec2 c = (px - vec2(640.0, 360.0)) / vec2(640.0, 360.0);\n"
    "  float vig = clamp(1.0 - 0.35 * (c.x * c.x * 0.6 + c.y * c.y), 0.55, 1.0);\n"
    "  float br = (0.92 + 0.08 * (1.0 - px.y / 720.0)) * vig;\n"
    "  vec3 col = mix(vec3(19.0, 33.0, 45.0) / 255.0 * br, vec3(159.0, 179.0, 189.0) / 255.0, line);\n"
    "  vec2 cell = floor(px / 90.0);\n"
    "  if (h(vec3(cell, 3.0)) > 0.78) {\n"
    "    vec2 dp = (cell + 0.15 + 0.7 * vec2(h(vec3(cell, 1.0)), h(vec3(cell, 2.0)))) * 90.0;\n"
    "    float rad = 0.9 + 1.2 * h(vec3(cell, 4.0));\n"
    "    float al = clamp(rad + 0.5 - length(px - dp), 0.0, 1.0) * (0.25 + 0.2 * sin(t * 0.8 + h(vec3(cell, 5.0)) * 6.2832));\n"
    "    col = mix(col, vec3(200.0, 212.0, 218.0) / 255.0, al);\n"
    "  }\n"
    "  o = vec4(col, 1.0);\n"
    "}\n";

static GLuint linkTopo(const char* fs) {
    const GLuint v = compileShader(GL_VERTEX_SHADER, TOPO_VS), f = compileShader(GL_FRAGMENT_SHADER, fs);
    GLuint p = 0;
    if (v && f) {
        p = glCreateProgram();
        glAttachShader(p, v); glAttachShader(p, f);
        glBindFragDataLocation(p, 0, "o");
        glLinkProgram(p);
        GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { glDeleteProgram(p); p = 0; }
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    return p;
}

static void dropTopo() {
    if (topoField) glDeleteProgram(topoField);
    if (topoProg) glDeleteProgram(topoProg);
    if (topoVao) glDeleteVertexArrays(1, &topoVao);
    if (topoFbo) glDeleteFramebuffers(1, &topoFbo);
    if (topoTex[0]) glDeleteTextures(3, topoTex);
    topoField = topoProg = topoVao = topoFbo = 0;
    topoTex[0] = topoTex[1] = topoTex[2] = 0;
}

static bool topoInit() {
    if (topoFailed) return false;
    if (topoProg) return true;
    topoField = linkTopo(TOPO_FIELD_FS);
    topoProg = linkTopo(TOPO_LINES_FS);
    glGenVertexArrays(1, &topoVao);
    glGenTextures(3, topoTex);
    for (GLuint tex : topoTex) {
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R16F, FW, FH, 0, GL_RED, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    GLint was = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    glGenFramebuffers(1, &topoFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, topoFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, topoTex[0], 0);
    const bool ok = topoField && topoProg && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(was));
    if (!ok) { dropTopo(); topoFailed = true; return false; }   // фон тоді — суцільний колір (bg.cpp)
    fieldT = glGetUniformLocation(topoField, "t");
    progT = glGetUniformLocation(topoProg, "t"); progK = glGetUniformLocation(topoProg, "k"); progScale = glGetUniformLocation(topoProg, "scale");
    progA = glGetUniformLocation(topoProg, "a"); progB = glGetUniformLocation(topoProg, "b");
    topoT0 = -1e9f;
    return true;
}

static void topoState() {
    glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
}

// Порахувати рядки [from, to) карти висот на мить t; кадровий буфер і область малювання лишаються, як були
static void fieldRows(int tex, float t, int from, int to) {
    if (from >= to) return;
    GLint was = 0, view[4]; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was); glGetIntegerv(GL_VIEWPORT, view);
    glBindFramebuffer(GL_FRAMEBUFFER, topoFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, topoTex[tex], 0);
    glViewport(0, 0, FW, FH);
    glEnable(GL_SCISSOR_TEST); glScissor(0, from, FW, to - from);
    glUseProgram(topoField);
    glUniform1f(fieldT, t);
    glBindVertexArray(topoVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(was));
    glViewport(view[0], view[1], view[2], view[3]);
}

static void topoLines(float t, float k, float scale) {
    glUseProgram(topoProg);
    glUniform1f(progT, t); glUniform1f(progK, k); glUniform1f(progScale, scale);
    glUniform1i(progA, 0); glUniform1i(progB, 1);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, topoTex[topoB]);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, topoTex[topoA]);
    glBindVertexArray(topoVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

// Один нерухомий кадр у поточний кадровий буфер (мініатюра у виборі фону)
void drawTopoRaw(float t) {
    if (!topoInit()) return;
    topoState();
    fieldRows(topoA, t, 0, FH);
    topoLines(t, 0, 1);
    topoT0 = -1e9f;                                       // карту зайняли — живий фон порахує свої заново
}

void drawTopo(float t) {
    if (!topoInit()) return;
    topoState();
    if (t < topoT0 || t >= topoT0 + 2 * TOPO_STEP) {      // перший кадр або стрибок часу
        topoT0 = t; topoRows = 0;
        fieldRows(topoA, t, 0, FH);
        fieldRows(topoB, t + TOPO_STEP, 0, FH);
    } else if (t >= topoT0 + TOPO_STEP) {                 // дійшли до B: далі перехід B → N
        fieldRows(topoN, topoT0 + 2 * TOPO_STEP, topoRows, FH);
        const int free = topoA;
        topoA = topoB; topoB = topoN; topoN = free;
        topoT0 += TOPO_STEP; topoRows = 0;
    }
    const float k = std::clamp((t - topoT0) / TOPO_STEP, 0.f, 1.f);
    const int rows = std::min(FH, int(std::ceil(k * 1.1f * FH)));   // трохи з випередженням, щоб у мить переходу нічого не дораховувати
    fieldRows(topoN, topoT0 + 2 * TOPO_STEP, topoRows, rows);
    topoRows = std::max(topoRows, rows);
    topoLines(t, k, pixelH / float(H));                   // на телевізорі в 1080p лінії тієї самої товщини, що й на консолі
}
bool topoAvailable() { return !topoFailed; }

bool ready() { return vg != nullptr; }

static void readFrame(uint8_t* out) {
    if (pixelW==W && pixelH==H) { glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,out); return; }
    std::vector<uint8_t> frame(size_t(pixelW)*pixelH*4);
    glReadPixels(0,0,pixelW,pixelH,GL_RGBA,GL_UNSIGNED_BYTE,frame.data());
    for (int y=0;y<H;++y) {
        auto row=frame.data()+4*pixelW*((2*y+1)*pixelH/(2*H));
        for (int x=0;x<W;++x)
            memcpy(out+4*(y*W+x),row+4*((2*x+1)*pixelW/(2*W)),4);
    }
}

void endHidden(std::vector<uint8_t>& rgba) {
    nvgEndFrame(vg);
    rgba.resize(size_t(W)*H*4);
    readFrame(rgba.data());
}

void endFrame(bool capture) {
    nvgEndFrame(vg);
    if (capture) {
        bridge::Bytes pixels(W * H * 4);
        readFrame(pixels.data());                 // Bridge expects a fixed-size bottom-up RGBA image.
        bridge::screenshot(std::move(pixels));
    }
    SDL_GL_SwapWindow(window);
}

// ---------- текст ----------
static void setFont(int size, Weight w) {
    nvgFontFaceId(vg, fonts[w] >= 0 ? fonts[w] : fonts[Regular]);
    nvgFontSize(vg, float(size));
}

int textWidth(const std::string& s, int size, Weight w) {
    if (s.empty()) return 0;
    setFont(size, w);
    return int(std::ceil(nvgTextBounds(vg, 0, 0, s.c_str(), nullptr, nullptr)));
}

static std::string ellipsizeRaw(const std::string& s, int size, Weight w, int maxw) {
    if (maxw <= 0 || textWidth(s, size, w) <= maxw) return s;
    // Найдовший початок, що вміщається разом із трикрапкою: двійковий пошук за межами символів UTF-8
    std::vector<size_t> ends;
    for (size_t i = 1; i < s.size(); i++) if ((Uint8(s[i]) & 0xC0) != 0x80) ends.push_back(i);
    auto cut = [&](size_t end) { while (end > 0 && s[end - 1] == ' ') end--; return s.substr(0, end) + "…"; };
    size_t lo = 0, hi = ends.size();                          // lo початків точно вміщаються
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (textWidth(cut(ends[mid - 1]), size, w) <= maxw) lo = mid; else hi = mid - 1;
    }
    return lo ? cut(ends[lo - 1]) : "…";
}

// Підписи з обмеженням ширини малюються щокадру: результат запам'ятовуємо (рядок, розмір, вага, ширина → що малювати),
// щоб не міряти текст 60 разів на секунду. Кеш невеликий і просто очищається, коли розростається.
std::string ellipsize(const std::string& s, int size, Weight w, int maxw) {
    if (maxw <= 0) return s;
    static std::unordered_map<std::string, std::string> cache;
    std::string key = s;
    key += '\x1f'; key += char(size); key += char(int(w)); key += std::to_string(maxw);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    if (cache.size() > 1024) cache.clear();
    return cache.emplace(std::move(key), ellipsizeRaw(s, size, w, maxw)).first->second;
}

void text(const std::string& s0, int size, Weight w, float x, float y, Color c, Align a, int maxw) {
    if (s0.empty() || c.a == 0) return;
    const std::string s = maxw > 0 ? ellipsize(s0, size, w, maxw) : s0;
    setFont(size, w);
    int al = NVG_ALIGN_TOP | (a == Center ? NVG_ALIGN_CENTER : a == Right ? NVG_ALIGN_RIGHT : NVG_ALIGN_LEFT);
    nvgTextAlign(vg, al);
    nvgFillColor(vg, C(c));
    nvgText(vg, std::round(x), std::round(y), s.c_str(), nullptr);
}

// Текст, вирівняний по вертикалі за центром великих літер (cap height Onest = 0.707 em),
// а не за верхом рядка — тоді підписи стоять рівно по центру іконок і кнопок.
void textMid(const std::string& s0, int size, Weight w, float x, float cy, Color c, Align a, int maxw) {
    if (s0.empty() || c.a == 0) return;
    const std::string s = maxw > 0 ? ellipsize(s0, size, w, maxw) : s0;
    setFont(size, w);
    nvgTextAlign(vg, NVG_ALIGN_BASELINE | (a == Center ? NVG_ALIGN_CENTER : a == Right ? NVG_ALIGN_RIGHT : NVG_ALIGN_LEFT));
    nvgFillColor(vg, C(c));
    nvgText(vg, std::round(x), std::round(cy + size * 0.3535f), s.c_str(), nullptr);
}

// Центр за висотою великих літер (0.707 em в Onest): межі рядка NanoVG включають простір під хвостики,
// тому центрування за ними піднімало літеру вище кружка.
void textCentered(const std::string& s, int size, Weight w, float cx, float cy, Color c) {
    // перевірено на знімку з консолі: за висотою великих літер гліф стає по центру з точністю до пів пікселя
    textMid(s, size, w, cx, cy, c, Center, 0);
}

// ---------- фігури ----------
void fillRect(float x, float y, float w, float h, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg); nvgRect(vg, x, y, w, h); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void fillRound(float x, float y, float w, float h, float r, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg); nvgRoundedRect(vg, x, y, w, h, std::min(r, std::min(w, h) / 2)); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void strokeRound(float x, float y, float w, float h, float r, float t, Color c) {
    if (w <= 0 || h <= 0 || c.a == 0) return;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, x + t / 2, y + t / 2, w - t, h - t, std::max(0.f, std::min(r - t / 2, std::min(w - t, h - t) / 2)));
    nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void fillCircle(float cx, float cy, float r, Color c) {
    if (c.a == 0) return;
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void strokeCircle(float cx, float cy, float r, float t, Color c) {
    if (c.a == 0) return;
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r - t / 2); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void line(float x1, float y1, float x2, float y2, float t, Color c) {
    nvgBeginPath(vg); nvgMoveTo(vg, x1, y1); nvgLineTo(vg, x2, y2);
    nvgLineCap(vg, NVG_ROUND); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void polyline(const float* xy, int n, float t, Color c) {
    if (n < 2) return;
    nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
    for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
    nvgLineJoin(vg, NVG_ROUND); nvgStrokeWidth(vg, t); nvgStrokeColor(vg, C(c)); nvgStroke(vg);
}

void polygon(const float* xy, int n, Color c) {
    if (n < 3) return;
    nvgBeginPath(vg); nvgMoveTo(vg, xy[0], xy[1]);
    for (int i = 1; i < n; i++) nvgLineTo(vg, xy[2 * i], xy[2 * i + 1]);
    nvgClosePath(vg); nvgFillColor(vg, C(c)); nvgFill(vg);
}

void radial(float cx, float cy, float r, Color inner, bool additive) {
    if (additive) nvgGlobalCompositeOperation(vg, NVG_LIGHTER);
    Color outer = inner; outer.a = 0;
    NVGpaint p = nvgRadialGradient(vg, cx, cy, 0, r, C(inner), C(outer));
    nvgBeginPath(vg); nvgCircle(vg, cx, cy, r); nvgFillPaint(vg, p); nvgFill(vg);
    if (additive) nvgGlobalCompositeOperation(vg, NVG_SOURCE_OVER);
}

void scissor(float x, float y, float w, float h) { nvgScissor(vg, x, y, w, h); }
void resetScissor() { nvgResetScissor(vg); }

// ---------- картинки ----------
Image imageRGBA(int w, int h, const uint8_t* rgba, bool nearest) {
    Image img;
    img.id = nvgCreateImageRGBA(vg, w, h, nearest ? NVG_IMAGE_NEAREST : 0, rgba);
    img.w = w; img.h = h;
    if (!img.id) img = {};
    return img;
}

void updateImage(const Image& img, const uint8_t* rgba) { if (img.id) nvgUpdateImage(vg, img.id, rgba); }
void freeImage(Image& img) { if (img.id) nvgDeleteImage(vg, img.id); img = {}; }

// Колір картинки для акценту: середнє з вагою за насиченістю, потім підняти яскравість і насиченість,
// щоб колір годився для рамки фокуса на чорному тлі.
static uint32_t vividTone(const uint8_t* px, int w, int h) {
    double r = 0, g = 0, b = 0, wsum = 0;
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 4) {
            const uint8_t* p = px + (size_t(y) * w + x) * 4;
            int mx = std::max({ p[0], p[1], p[2] }), mn = std::min({ p[0], p[1], p[2] });
            double sat = mx ? double(mx - mn) / mx : 0, wt = sat * sat * (mx / 255.0) + 1e-4;
            r += p[0] * wt; g += p[1] * wt; b += p[2] * wt; wsum += wt;
        }
    if (wsum <= 0) return 0xece8e1;
    r /= wsum; g /= wsum; b /= wsum;
    double mx = std::max({ r, g, b }), mn = std::min({ r, g, b });
    if (mx < 1) return 0xece8e1;
    double sat = (mx - mn) / mx;
    if (sat < .18) return 0xece8e1;                           // майже сіра картинка — нейтральний світлий
    double s = std::max(sat, .55), v = 235;                   // насиченість не нижче 55 %, яскравість висока
    auto ch = [&](double c) { double t = (c - mn) / (mx - mn + 1e-6); return int(v * (1 - s) + v * s * t); };
    return uint32_t(ch(r)) << 16 | uint32_t(ch(g)) << 8 | uint32_t(ch(b));
}

static Image fromSurface(SDL_Surface* src, bool nearest) {
    if (!src) return {};
    SDL_Surface* s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(src);
    if (!s) return {};
    Image img;
    if (s->pitch == s->w * 4) { img = imageRGBA(s->w, s->h, (const uint8_t*)s->pixels, nearest); img.tone = vividTone((const uint8_t*)s->pixels, s->w, s->h); }
    else {
        std::string buf(size_t(s->w) * s->h * 4, '\0');
        for (int y = 0; y < s->h; y++) memcpy(&buf[size_t(y) * s->w * 4], (Uint8*)s->pixels + y * s->pitch, size_t(s->w) * 4);
        img = imageRGBA(s->w, s->h, (const uint8_t*)buf.data(), nearest);
        img.tone = vividTone((const uint8_t*)buf.data(), s->w, s->h);
    }
    SDL_FreeSurface(s);
    return img;
}

bool decodeCover(const void* data, size_t size, int& w, int& h, std::vector<uint8_t>& px, uint32_t& tone) {
    SDL_RWops* rw = SDL_RWFromConstMem(data, int(size));
    SDL_Surface* src = rw ? IMG_Load_RW(rw, 1) : nullptr;
    SDL_Surface* s = src ? SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0) : nullptr;
    if (src) SDL_FreeSurface(src);
    if (!s) return false;
    w = s->w; h = s->h;
    px.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; y++) memcpy(&px[size_t(y) * w * 4], (const uint8_t*)s->pixels + size_t(y) * s->pitch, size_t(w) * 4);
    SDL_FreeSurface(s);
    tone = vividTone(px.data(), w, h);
    return true;
}

Image imageFromMemory(const void* data, size_t size, bool nearest) {
    SDL_RWops* rw = SDL_RWFromConstMem(data, int(size));
    return rw ? fromSurface(IMG_Load_RW(rw, 1), nearest) : Image{};
}

Image imageFromFile(const char* path, bool nearest) { return fromSurface(IMG_Load(path), nearest); }

void image(const Image& img, float x, float y, float w, float h, float radius, float alpha) {
    if (!img.id || w <= 0 || h <= 0) return;
    NVGpaint p = nvgImagePattern(vg, x, y, w, h, 0, img.id, std::clamp(alpha, 0.f, 1.f));
    nvgBeginPath(vg);
    if (radius > 0) nvgRoundedRect(vg, x, y, w, h, radius); else nvgRect(vg, x, y, w, h);
    nvgFillPaint(vg, p); nvgFill(vg);
}

void imageFill(const Image& img, float x, float y, float w, float h, float radius, float alpha) {
    if (!img.id || img.w <= 0 || img.h <= 0 || w <= 0 || h <= 0) return;
    const float s = std::max(w / img.w, h / img.h), dw = img.w * s, dh = img.h * s;
    NVGpaint p = nvgImagePattern(vg, x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, 0, img.id, std::clamp(alpha, 0.f, 1.f));
    nvgBeginPath(vg);
    if (radius > 0) nvgRoundedRect(vg, x, y, w, h, radius); else nvgRect(vg, x, y, w, h);
    nvgFillPaint(vg, p); nvgFill(vg);
}

Image renderThumb(int tw, int th, const std::function<void()>& under, const std::function<void()>& draw) {
    if (!vg || tw <= 0 || th <= 0) return {};
    GLuint tex = 0, rb = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenRenderbuffers(1, &rb);                                // трафарет — NanoVG без нього не заповнить складні контури
    glBindRenderbuffer(GL_RENDERBUFFER, rb);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, tw, th);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rb);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glViewport(0, 0, tw, th);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        if (under) under();
        nvgBeginFrame(vg, float(tw), float(th), 1.f);
        nvgScale(vg, float(tw) / W, float(th) / H);
        if (draw) draw();
        nvgEndFrame(vg);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rb);
    glViewport(0, 0, pixelW, pixelH);
    if (!ok) { glDeleteTextures(1, &tex); return {}; }
    glBindTexture(GL_TEXTURE_2D, tex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    Image img;
    img.id = nvglCreateImageFromHandleGL3(vg, tex, tw, th, NVG_IMAGE_FLIPY);   // кадровий буфер лежить «догори дном»
    img.w = tw; img.h = th;
    if (!img.id) { glDeleteTextures(1, &tex); return {}; }
    return img;
}

void imageCover(const Image& img, float alpha) {
    if (!img.id || img.w <= 0 || img.h <= 0) return;
    float s = std::max(float(W) / img.w, float(H) / img.h), dw = img.w * s, dh = img.h * s;
    NVGpaint p = nvgImagePattern(vg, (W - dw) / 2, (H - dh) / 2, dw, dh, 0, img.id, std::clamp(alpha, 0.f, 1.f));
    nvgBeginPath(vg); nvgRect(vg, 0, 0, W, H); nvgFillPaint(vg, p); nvgFill(vg);
}

} // namespace gfx
