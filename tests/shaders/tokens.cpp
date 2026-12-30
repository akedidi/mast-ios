// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// tokens.exe [all] [PART OF A NAME | #NUMBER]: what Direct3D 9 draws with shaders of the models 1.1 to 3.0 whose instructions no
// compiler of today writes: games before 2006 have them ready made. Each case is written as the assembly of Microsoft's
// reference, made into tokens here, drawn into 8 by 8 pixels of floats, and every pixel has to have what the reference
// says of the instruction. Everything but texture coordinate 7 is the same at each corner. With `all` each result is said.
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
using std::string; using std::vector;

// ---- the assembler ----
static vector<string> split(const string &s, char by) {
  vector<string> r; string one;
  for (char c : s) if (c == by) { r.push_back(one); one.clear(); } else one += c;
  r.push_back(one);
  for (auto &t : r) { size_t a = t.find_first_not_of(" \n"), b = t.find_last_not_of(" \n"); t = a == string::npos ? "" : t.substr(a, b - a + 1); }
  return r;
}
static bool starts(const string &s, const char *with) { return !s.compare(0, strlen(with), with); }
static bool cut(string &s, const char *end) { size_t n = strlen(end); if (s.size() < n || s.compare(s.size() - n, n, end)) return false; s.resize(s.size() - n); return true; }
[[noreturn]] static void bad(const string &what) { printf("cannot assemble: %s\n", what.c_str()); exit(2); }
static DWORD number(float f) { DWORD d; memcpy(&d, &f, 4); return d; }

static const std::map<string, DWORD> names = {
  {"nop", D3DSIO_NOP}, {"mov", D3DSIO_MOV}, {"add", D3DSIO_ADD}, {"sub", D3DSIO_SUB}, {"mad", D3DSIO_MAD}, {"mul", D3DSIO_MUL}, {"rcp", D3DSIO_RCP}, {"rsq", D3DSIO_RSQ},
  {"dp3", D3DSIO_DP3}, {"dp4", D3DSIO_DP4}, {"min", D3DSIO_MIN}, {"max", D3DSIO_MAX}, {"slt", D3DSIO_SLT}, {"sge", D3DSIO_SGE}, {"exp", D3DSIO_EXP}, {"log", D3DSIO_LOG},
  {"lit", D3DSIO_LIT}, {"dst", D3DSIO_DST}, {"lrp", D3DSIO_LRP}, {"frc", D3DSIO_FRC}, {"m4x4", D3DSIO_M4x4}, {"m4x3", D3DSIO_M4x3}, {"m3x4", D3DSIO_M3x4}, {"m3x3", D3DSIO_M3x3},
  {"m3x2", D3DSIO_M3x2}, {"call", D3DSIO_CALL}, {"callnz", D3DSIO_CALLNZ}, {"loop", D3DSIO_LOOP}, {"ret", D3DSIO_RET}, {"endloop", D3DSIO_ENDLOOP}, {"label", D3DSIO_LABEL}, {"dcl", D3DSIO_DCL},
  {"pow", D3DSIO_POW}, {"crs", D3DSIO_CRS}, {"sgn", D3DSIO_SGN}, {"abs", D3DSIO_ABS}, {"nrm", D3DSIO_NRM}, {"sincos", D3DSIO_SINCOS}, {"rep", D3DSIO_REP}, {"endrep", D3DSIO_ENDREP},
  {"if", D3DSIO_IF}, {"ifc", D3DSIO_IFC}, {"else", D3DSIO_ELSE}, {"endif", D3DSIO_ENDIF}, {"break", D3DSIO_BREAK}, {"breakc", D3DSIO_BREAKC}, {"mova", D3DSIO_MOVA}, {"defb", D3DSIO_DEFB},
  {"defi", D3DSIO_DEFI}, {"texcoord", D3DSIO_TEXCOORD}, {"texcrd", D3DSIO_TEXCOORD}, {"texkill", D3DSIO_TEXKILL}, {"tex", D3DSIO_TEX}, {"texld", D3DSIO_TEX}, {"texbem", D3DSIO_TEXBEM},
  {"texbeml", D3DSIO_TEXBEML}, {"texreg2ar", D3DSIO_TEXREG2AR}, {"texreg2gb", D3DSIO_TEXREG2GB}, {"texm3x2pad", D3DSIO_TEXM3x2PAD}, {"texm3x2tex", D3DSIO_TEXM3x2TEX},
  {"texm3x3pad", D3DSIO_TEXM3x3PAD}, {"texm3x3tex", D3DSIO_TEXM3x3TEX}, {"texm3x3spec", D3DSIO_TEXM3x3SPEC}, {"texm3x3vspec", D3DSIO_TEXM3x3VSPEC}, {"expp", D3DSIO_EXPP},
  {"logp", D3DSIO_LOGP}, {"cnd", D3DSIO_CND}, {"def", D3DSIO_DEF}, {"texreg2rgb", D3DSIO_TEXREG2RGB}, {"texdp3tex", D3DSIO_TEXDP3TEX}, {"texm3x2depth", D3DSIO_TEXM3x2DEPTH},
  {"texdp3", D3DSIO_TEXDP3}, {"texm3x3", D3DSIO_TEXM3x3}, {"texdepth", D3DSIO_TEXDEPTH}, {"cmp", D3DSIO_CMP}, {"bem", D3DSIO_BEM}, {"dp2add", D3DSIO_DP2ADD}, {"dsx", D3DSIO_DSX},
  {"dsy", D3DSIO_DSY}, {"texldd", D3DSIO_TEXLDD}, {"setp", D3DSIO_SETP}, {"texldl", D3DSIO_TEXLDL}, {"breakp", D3DSIO_BREAKP}, {"phase", D3DSIO_PHASE},
};
static const std::map<string, DWORD> usages = {
  {"position", 0}, {"blendweight", 1}, {"blendindices", 2}, {"normal", 3}, {"psize", 4}, {"texcoord", 5}, {"tangent", 6}, {"binormal", 7}, {"tessfactor", 8}, {"positiont", 9},
  {"color", 10}, {"fog", 11}, {"depth", 12}, {"sample", 13},
};
static const std::map<string, DWORD> compares = {{"gt", 1}, {"eq", 2}, {"ge", 3}, {"lt", 4}, {"ne", 5}, {"le", 6}};

struct Assembler {
  vector<DWORD> out; bool pixel = false; int major = 1, minor = 1;
  // a register without what is around it: r3, oT1, c[a0.x+3], c3[aL], oPos ...
  DWORD named(string s, string *relative) {
    static const struct { const char *name; DWORD type, index; bool whole; } kinds[] = {
      {"oPos", 4, 0, true}, {"oFog", 4, 1, true}, {"oPts", 4, 2, true}, {"oDepth", 9, 0, true}, {"vPos", 17, 0, true}, {"vFace", 17, 1, true}, {"aL", 15, 0, true},
      {"oD", 5, 0}, {"oT", 6, 0}, {"oC", 8, 0}, {"o", 6, 0}, {"r", 0, 0}, {"v", 1, 0}, {"c", 2, 0}, {"a", 3, 0}, {"t", 3, 0}, {"i", 7, 0}, {"s", 10, 0}, {"b", 14, 0}, {"l", 18, 0}, {"p", 19, 0}};
    DWORD add = 0, bits = 0; size_t open = s.find('[');
    if (open != string::npos) {
      string in = s.substr(open + 1, s.find(']') - open - 1); s = s.substr(0, open);
      size_t plus = in.find('+'); if (plus != string::npos) { add = atoi(in.c_str() + plus + 1); in = split(in.substr(0, plus), ' ')[0]; }
      if (relative) *relative = in; bits = D3DSHADER_ADDRMODE_RELATIVE;
    }
    for (auto &k : kinds) if (k.whole ? s == k.name : starts(s, k.name)) {
      DWORD index = k.whole ? k.index : atoi(s.c_str() + strlen(k.name)) + add;
      return 0x80000000u | (k.type & 7) << 28 | (k.type & 0x18) << 8 | bits | index;
    }
    bad(s);
  }
  static int component(char c) { const char *at = strchr("xyzwrgba", c); if (!at || !c) bad(string("component ") + c); return int(at - "xyzwrgba") & 3; }
  static string after_dot(string &s) { size_t close = s.find(']'), dot = s.find('.', close == string::npos ? 0 : close); if (dot == string::npos) return ""; string r = s.substr(dot + 1); s = s.substr(0, dot); return r; }
  void destination(string s, DWORD modifiers) {
    string mask = after_dot(s), relative; DWORD bits = 0;
    for (char c : mask) bits |= 1u << component(c);
    out.push_back(named(s, &relative) | (mask.empty() ? 15 : bits) << 16 | modifiers);
    if (!relative.empty()) source(relative);
  }
  void source(string s) {
    bool negate = false, one = false, no = false;
    if (starts(s, "1-")) { one = true; s = s.substr(2); } else if (s[0] == '-') { negate = true; s = s.substr(1); } else if (s[0] == '!') { no = true; s = s.substr(1); }
    string swizzle = after_dot(s), relative; DWORD modifier = one ? 6 : no ? 13 : negate ? 1 : 0;
    // the reference writes r0_bx2.a and also t0_dw.xyw
    if (cut(s, "_bias")) modifier = negate ? 3 : 2; else if (cut(s, "_bx2")) modifier = negate ? 5 : 4; else if (cut(s, "_x2")) modifier = negate ? 8 : 7;
    else if (cut(s, "_dz")) modifier = 9; else if (cut(s, "_dw")) modifier = 10; else if (cut(s, "_abs")) modifier = negate ? 12 : 11;
    DWORD bits = 0; if (swizzle.empty()) bits = 0xE4; else for (int i = 0; i < 4; i++) bits |= component(swizzle[std::min<size_t>(i, swizzle.size() - 1)]) << 2 * i;
    out.push_back(named(s, &relative) | bits << 16 | modifier << 24);
    if (!relative.empty() && major >= 2) source(relative);
  }
  void line(string s) {
    if (s.empty()) return;
    if (starts(s, "ps_") || starts(s, "vs_")) { pixel = s[0] == 'p'; major = s[3] - '0'; minor = s[5] == 'x' ? 1 : s[5] - '0'; out = {(pixel ? 0xFFFF0000u : 0xFFFE0000u) | major << 8 | minor}; return; }
    DWORD first = 0; string predicate;
    if (s[0] == '+') { first |= 1u << 30; s = split(s.substr(1), ';')[0]; }
    if (s[0] == '(') { predicate = s.substr(1, s.find(')') - 1); s = split(s.substr(s.find(')') + 1), ';')[0]; first |= D3DSHADER_INSTRUCTION_PREDICATED; }
    size_t space = s.find(' '); string name = s.substr(0, space); vector<string> on; if (space != string::npos) on = split(s.substr(space), ',');
    size_t at = out.size(); out.push_back(0);
    if (starts(name, "dcl")) {
      vector<string> parts = split(name, '_'); size_t i = 1; DWORD what = 0x80000000u, modifiers = 0;
      for (; i < parts.size(); i++) {
        if (parts[i] == "centroid") modifiers |= 4u << 20; else if (parts[i] == "pp") modifiers |= 2u << 20;
        else if (parts[i] == "2d") what |= 2u << 27; else if (parts[i] == "cube") what |= 3u << 27; else if (parts[i] == "volume") what |= 4u << 27;
        else { size_t n = parts[i].find_last_not_of("0123456789") + 1; auto u = usages.find(parts[i].substr(0, n)); if (u == usages.end()) bad(s); what |= u->second | DWORD(atoi(parts[i].c_str() + n)) << 16; }
      }
      out.push_back(what); destination(on[0], modifiers); out[at] = D3DSIO_DCL | (major >= 2 ? DWORD(out.size() - at - 1) << 24 : 0); return;
    }
    DWORD modifiers = 0, op; vector<string> parts = split(name, '_');
    for (size_t i = 1; i < parts.size(); i++) {
      const string &p = parts[i]; auto compare = compares.find(p);
      if (compare != compares.end()) first |= compare->second << 16;
      else if (p == "sat") modifiers |= 1u << 20; else if (p == "pp") modifiers |= 2u << 20; else if (p == "x2") modifiers |= 1u << 24; else if (p == "x4") modifiers |= 2u << 24; else if (p == "x8") modifiers |= 3u << 24;
      else if (p == "d2") modifiers |= 15u << 24; else if (p == "d4") modifiers |= 14u << 24; else if (p == "d8") modifiers |= 13u << 24; else bad(s);
      if (compare != compares.end() && (parts[0] == "if" || parts[0] == "break")) parts[0] += "c";
    }
    if (parts[0] == "texldp" || parts[0] == "texldb") { first |= parts[0] == "texldp" ? 1u << 16 : 2u << 16; op = D3DSIO_TEX; }
    else { auto n = names.find(parts[0]); if (n == names.end()) bad(s); op = n->second; }
    static const char *const without[] = {"if", "ifc", "break", "breakc", "breakp", "call", "callnz", "loop", "rep", "label"};
    bool writes = std::none_of(std::begin(without), std::end(without), [&](const char *w) { return parts[0] == w; });
    for (size_t i = 0; i < on.size(); i++) {
      if (i && op == D3DSIO_DEF) out.push_back(number(float(atof(on[i].c_str()))));
      else if (i && (op == D3DSIO_DEFI)) out.push_back(DWORD(atoi(on[i].c_str())));
      else if (i && op == D3DSIO_DEFB) out.push_back(on[i] == "true");
      else if (!i && writes) { destination(on[0], modifiers); if (!predicate.empty()) source(predicate); }
      else source(on[i]);
    }
    out[at] = first | op | (major >= 2 ? DWORD(out.size() - at - 1) << 24 : 0);
  }
  static vector<DWORD> make(const string &text) { Assembler a; for (auto &l : split(text, ';')) a.line(l); a.out.push_back(0xFFFF); return a.out; }
};

// ---- what is drawn with ----
struct Four { double v[4]; };
static Four four(double a, double b, double c, double d) { return {{a, b, c, d}}; }
static Four four(double a) { return {{a, a, a, a}}; }
static Four operator*(Four a, double b) { for (double &x : a.v) x *= b; return a; }
static const Four T[7] = {four(.25, .5, .75, 1), four(.5, .25, .125, 1), four(.125, .5, .25, .5), four(.75, .125, .5, .25), four(.3, .6, -.5, 2), four(-1.5, .5, 2, .5), four(.6, .3, 1, 0)};
static const Four D = four(.2, .4, .6, .8), S = four(.6, .2, .8, .4);  // the two colours
static const double Nx = .5, Ny = -.25, Nz = .75;                      // the normal, which is not one long
static const float K[4] = {.5f, -1.25f, 2, 3.5f};                      // c10
static const float M[4][4] = {{1, 2, 3, 4}, {.5f, -1, .25f, 2}, {3, 0, -2, 1}, {0, 1, .5f, -.5f}};             // c11 to c14
static const float A[4][4] = {{1, 2, 3, 4}, {5, 6, 7, 8}, {-1, -2, -3, -4}, {.5f, .25f, .125f, 0}};           // c15 to c18
static const int I[2][4] = {{3, 1, 2, 0}, {2, 0, 1, 0}};
static const BOOL B[2] = {TRUE, FALSE};
// The textures, a letter for each stage: n, one normal; q, v, x and l, one texel of each signed kind; f, plane whose
// colour is where it is read; w, a volume with the same; c, a cube whose colour is the direction; m, whose levels differ.
static const Four NORMAL = four(.8, .4, .2, .6);
static const Four SIGNED = four(64 / 127., -32 / 127., 96 / 127., 1);
static double within(double x, double edge) { return std::min(std::max(x, .5 / edge), 1 - .5 / edge); }
static Four plane(double u, double v) { return four(within(u, 16), within(v, 16), .4, .8); }
static Four volume(double u, double v, double w) { return four(within(u, 8), within(v, 8), within(w, 8), .8); }
static Four cube(double x, double y, double z) { double m = std::max(fabs(x), std::max(fabs(y), fabs(z))) * 2; return four(x / m + .5, y / m + .5, z / m + .5, .8); }
// The matrix of a stage: 00, 01, 10, 11, and then the luminance's scale and offset.
static double bump(int stage, int what) { static const double b[6] = {.5, .25, -.25, .125, .5, .125}; return what < 4 ? b[what] * (stage + 1) / 2 : b[what]; }
static double lift(double t, int stage, bool v, Four by) { return t + bump(stage, v) * by.v[0] + bump(stage, 2 + v) * by.v[1]; }
static double dot3(Four a, Four b) { return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2]; }
static double dot4(const float *a, Four b) { return a[0] * b.v[0] + a[1] * b.v[1] + a[2] * b.v[2] + a[3] * b.v[3]; }
static double dot3(const float *a, Four b) { return a[0] * b.v[0] + a[1] * b.v[1] + a[2] * b.v[2]; }
static Four signed2(Four a) { for (double &x : a.v) x = 2 * x - 1; return a; }

struct Case { string name, textures, vertex, pixel; Four want; int parts = 15; double close = .004; float z = 1; };
static const Four NOTHING = four(-9);
static vector<Case> cases;
static void add(const char *name, const char *textures, const string &vertex, const string &pixel, Four want, int parts = 15, double close = .004, float z = 1) { cases.push_back({name, textures, vertex, pixel, want, parts, close, z}); }

// "1_1|..." gets the version, what each program declares, and the position. Without a program the fixed pipeline does it.
static string whole(const Case &c, bool pixel) {
  const string &s = pixel ? c.pixel : c.vertex; if (s.empty() || s[0] == 'v' || s[0] == 'p') return s;
  string r = (pixel ? "ps_" : "vs_") + s.substr(0, 3) + ";"; char line[64]; const char *kind = "";
  if (!pixel) {
    r += "dcl_position v0; dcl_normal v1; dcl_color0 v2; dcl_color1 v3;";
    for (int i = 0; i < 8; i++) { sprintf(line, "dcl_texcoord%d v%d;", i, 4 + i); r += line; }
    if (s[0] == '3') { r += "dcl_position o0; dcl_color0 o9; dcl_color1 o10;"; for (int i = 0; i < 8; i++) { sprintf(line, "dcl_texcoord%d o%d;", i, 1 + i); r += line; } }
    r += s[0] == '3' ? "mov o0, v0;" : "mov oPos, v0;";
  } else if (s[0] != '1') {
    for (int i = 0; i < 8; i++) { sprintf(line, s[0] == '3' ? "dcl_texcoord%d v%d;" : "dcl t%d;", i, i); r += line; }
    r += s[0] == '3' ? "dcl_color0 v8; dcl_color1 v9;" : "dcl v0; dcl v1;";
    for (size_t i = 0; i < c.textures.size(); i++) { kind = strchr("c", c.textures[i]) ? "cube" : c.textures[i] == 'w' ? "volume" : "2d"; sprintf(line, "dcl_%s s%d;", kind, int(i)); r += line; }
  }
  return r + s.substr(4);
}
static const string PASS1 = "1_1|mov oD0, v2; mov oD1, v3; mov oT0, v4; mov oT1, v5; mov oT2, v6; mov oT3, v7; mov oT4, v8; mov oT5, v9; mov oT6, v10; mov oT7, v11";
static const string PASS3 = "3_0|mov o9, v2; mov o10, v3; mov o1, v4; mov o2, v5; mov o3, v6; mov o4, v7; mov o5, v8; mov o6, v9; mov o7, v10; mov o8, v11";
static const string SHOW2 = "2_0|mov oC0, t0", SHOW3 = "3_0|mov oC0, v0";

static void write_cases() {
  auto p1 = [](const char *name, const char *textures, const char *pixel, Four want, int parts = 15, double close = .004) { add(name, textures, PASS1, pixel, want, parts, close); };
  auto p3 = [](const char *name, const char *textures, const char *pixel, Four want, int parts = 15, double close = .004) { add(name, textures, PASS3, pixel, want, parts, close); };
  auto v1 = [](const char *name, const string &vertex, Four want, int parts = 15, double close = .004) { add(name, "", vertex, SHOW2, want, parts, close); };
  auto v3 = [](const char *name, const string &vertex, Four want, int parts = 15, double close = .004) { add(name, "", vertex, SHOW3, want, parts, close); };
  const Four n = NORMAL, q = SIGNED, bx = signed2(n);
#include "tokens-cases.h"
}

#define MUST(x) do { HRESULT r_ = (x); if (FAILED(r_)) { printf("line %d: 0x%08lX\n", __LINE__, r_); fflush(stdout); exit(1); } } while (0)
struct Vertex { float at[3], normal[3]; DWORD colour, second; float t[8][4]; };
static WORD half(double f) { if (f == 0) return 0; int e; double m = frexp(fabs(f), &e); int bits = int(m * 2048 + .5), x = e + 14; return WORD((f < 0 ? 0x8000 : 0) | ((x << 10) + (bits - 1024))); }

int main(int count, char **words) {
  bool all = count > 1 && !strcmp(words[1], "all"); const char *part = count > 1 + all ? words[1 + all] : "";
  write_cases();
  WNDCLASSA kind = {}; kind.lpfnWndProc = DefWindowProcA; kind.lpszClassName = "tokens"; RegisterClassA(&kind);
  HWND window = CreateWindowA("tokens", "", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
  IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION); if (!d3d) { printf("no Direct3D 9\n"); return 1; }
  D3DPRESENT_PARAMETERS p = {}; p.Windowed = TRUE; p.SwapEffect = D3DSWAPEFFECT_DISCARD; p.BackBufferWidth = p.BackBufferHeight = 64; p.BackBufferFormat = D3DFMT_X8R8G8B8; p.hDeviceWindow = window;
  IDirect3DDevice9 *d; MUST(d3d->CreateDevice(0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &p, &d));
  const int EDGE = 8;
  IDirect3DTexture9 *target; IDirect3DSurface9 *surface, *copy, *depth;
  MUST(d->CreateTexture(EDGE, EDGE, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A32B32G32R32F, D3DPOOL_DEFAULT, &target, nullptr)); MUST(target->GetSurfaceLevel(0, &surface));
  MUST(d->CreateOffscreenPlainSurface(EDGE, EDGE, D3DFMT_A32B32G32R32F, D3DPOOL_SYSTEMMEM, &copy, nullptr));
  MUST(d->CreateDepthStencilSurface(EDGE, EDGE, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &depth, nullptr));
  std::map<char, IDirect3DBaseTexture9 *> textures; D3DLOCKED_RECT r; IDirect3DTexture9 *t; char line[4096];
  auto small = [&](char letter, D3DFORMAT format, const void *bytes, int size) {
    if (FAILED(d3d->CheckDeviceFormat(0, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, 0, D3DRTYPE_TEXTURE, format))) { printf("no textures of format %d\n", int(format)); return; }
    MUST(d->CreateTexture(1, 1, 1, 0, format, D3DPOOL_MANAGED, &t, nullptr)); MUST(t->LockRect(0, &r, nullptr, 0)); memcpy(r.pBits, bytes, size); MUST(t->UnlockRect(0)); textures[letter] = t;
  };
  const DWORD normal = 0x99CC6633; const signed char q8[4] = {64, -32, 96, 127}; const unsigned char x8[4] = {64, 0xE0, 191, 0}; const WORD l6 = 47 << 10 | (-4 & 31) << 5 | 8; const DWORD w10 = 3u << 30 | 383u << 20 | (-128u & 1023) << 10 | 256;
  small('n', D3DFMT_A8R8G8B8, &normal, 4); small('q', D3DFMT_Q8W8V8U8, q8, 4); small('v', D3DFMT_V8U8, q8, 2); small('x', D3DFMT_X8L8V8U8, x8, 4); small('l', D3DFMT_L6V5U5, &l6, 2); small('W', D3DFMT_A2W10V10U10, &w10, 4);
  MUST(d->CreateTexture(16, 16, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED, &t, nullptr)); MUST(t->LockRect(0, &r, nullptr, 0));
  for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) { Four f = four((x + .5) / 16, (y + .5) / 16, .4, .8); for (int i = 0; i < 4; i++) ((WORD *)((char *)r.pBits + y * r.Pitch))[4 * x + i] = half(f.v[i]); }
  MUST(t->UnlockRect(0)); textures['f'] = t;
  MUST(d->CreateTexture(8, 8, 4, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr));
  for (int l = 0; l < 4; l++) { MUST(t->LockRect(l, &r, nullptr, 0)); for (int y = 0; y < 8 >> l; y++) for (int x = 0; x < 8 >> l; x++) ((DWORD *)((char *)r.pBits + y * r.Pitch))[x] = 0xFF000000u | (51 * l) << 16; MUST(t->UnlockRect(l)); }
  textures['m'] = t;
  IDirect3DVolumeTexture9 *w; D3DLOCKED_BOX box; MUST(d->CreateVolumeTexture(8, 8, 8, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED, &w, nullptr)); MUST(w->LockBox(0, &box, nullptr, 0));
  for (int z = 0; z < 8; z++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { Four f = four((x + .5) / 8, (y + .5) / 8, (z + .5) / 8, .8); for (int i = 0; i < 4; i++) ((WORD *)((char *)box.pBits + z * box.SlicePitch + y * box.RowPitch))[4 * x + i] = half(f.v[i]); }
  MUST(w->UnlockBox(0)); textures['w'] = w;
  IDirect3DCubeTexture9 *c; MUST(d->CreateCubeTexture(32, 1, 0, D3DFMT_A16B16G16R16F, D3DPOOL_MANAGED, &c, nullptr));
  for (int face = 0; face < 6; face++) {
    MUST(c->LockRect(D3DCUBEMAP_FACES(face), 0, &r, nullptr, 0));
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
      double a = (x + .5) / 16 - 1, b = (y + .5) / 16 - 1; const double at[6][3] = {{1, -b, -a}, {-1, -b, a}, {a, 1, b}, {a, -1, -b}, {a, -b, 1}, {-a, -b, -1}};
      for (int i = 0; i < 4; i++) ((WORD *)((char *)r.pBits + y * r.Pitch))[4 * x + i] = half(i < 3 ? at[face][i] / 2 + .5 : .8);
    }
    MUST(c->UnlockRect(D3DCUBEMAP_FACES(face), 0));
  }
  textures['c'] = c;
  const D3DVERTEXELEMENT9 has[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_NORMAL, 0}, {0, 24, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0}, {0, 28, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 1},
    {0, 32, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 0}, {0, 48, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 1}, {0, 64, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 2}, {0, 80, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 3},
    {0, 96, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 4}, {0, 112, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 5}, {0, 128, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 6}, {0, 144, D3DDECLTYPE_FLOAT4, 0, D3DDECLUSAGE_TEXCOORD, 7}, D3DDECL_END()};
  const D3DVERTEXELEMENT9 few[] = {has[0], has[2], has[4], D3DDECL_END()};
  IDirect3DVertexDeclaration9 *full, *thin; MUST(d->CreateVertexDeclaration(has, &full)); MUST(d->CreateVertexDeclaration(few, &thin));
  Vertex corners[4]; const float at[4][2] = {{-1, 1}, {1, 1}, {-1, -1}, {1, -1}};
  for (int i = 0; i < 4; i++) {
    Vertex &v = corners[i]; v = {{at[i][0], at[i][1], .5f}, {float(Nx), float(Ny), float(Nz)}, 0xCC336699, 0x669933CC, {}};
    for (int j = 0; j < 7; j++) for (int k = 0; k < 4; k++) v.t[j][k] = float(T[j].v[k]);
    v.t[7][0] = (at[i][0] + 1) / 2; v.t[7][1] = (1 - at[i][1]) / 2; v.t[7][2] = 0; v.t[7][3] = 1;
  }
  int wrong = 0, drawn = 0;
  for (auto &one : cases) {
    if (*part == '#' ? &one - cases.data() != atoi(part + 1) : one.name.find(part) == string::npos) continue;
    bool missing = false; for (char l : one.textures) missing |= l != '-' && !textures.count(l);
    if (missing) { printf("%s: not drawn, its texture cannot be made\n", one.name.c_str()); continue; }
    drawn++;
    IDirect3DVertexShader9 *a = nullptr; IDirect3DPixelShader9 *b = nullptr; HRESULT made = S_OK; string vertex = whole(one, false), pixel = whole(one, true);
    if (!vertex.empty()) made = d->CreateVertexShader(Assembler::make(vertex).data(), &a);
    if (!pixel.empty() && SUCCEEDED(made)) made = d->CreatePixelShader(Assembler::make(pixel).data(), &b);
    if (FAILED(made)) { printf("%s: a shader is refused, 0x%08lX\n", one.name.c_str(), made); wrong++; continue; }
    MUST(d->SetRenderTarget(0, surface)); MUST(d->SetDepthStencilSurface(depth)); D3DVIEWPORT9 view = {0, 0, DWORD(EDGE), DWORD(EDGE), 0, 1}; MUST(d->SetViewport(&view));
    MUST(d->SetVertexDeclaration(starts(one.name, "few") ? thin : full)); MUST(d->SetVertexShader(a)); MUST(d->SetPixelShader(b));
    MUST(d->SetVertexShaderConstantF(10, K, 1)); MUST(d->SetVertexShaderConstantF(11, M[0], 4)); MUST(d->SetVertexShaderConstantF(15, A[0], 4)); MUST(d->SetVertexShaderConstantI(0, I[0], 2)); MUST(d->SetVertexShaderConstantB(0, B, 2));
    MUST(d->SetPixelShaderConstantF(10, K, 1)); MUST(d->SetPixelShaderConstantF(11, M[0], 4)); MUST(d->SetPixelShaderConstantF(15, A[0], 4)); MUST(d->SetPixelShaderConstantI(0, I[0], 2)); MUST(d->SetPixelShaderConstantB(0, B, 2));
    MUST(d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE)); MUST(d->SetRenderState(D3DRS_LIGHTING, FALSE)); MUST(d->SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE)); MUST(d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESS)); MUST(d->SetRenderState(D3DRS_SPECULARENABLE, FALSE));
    for (int s = 0; s < 8; s++) {
      char l = s < int(one.textures.size()) ? one.textures[s] : '-'; MUST(d->SetTexture(s, l == '-' ? nullptr : textures[l]));
      DWORD filter = l == 'f' || l == 'w' || l == 'c' ? D3DTEXF_LINEAR : D3DTEXF_POINT; d->SetSamplerState(s, D3DSAMP_MINFILTER, filter); d->SetSamplerState(s, D3DSAMP_MAGFILTER, filter); d->SetSamplerState(s, D3DSAMP_MIPFILTER, l == 'm' ? D3DTEXF_POINT : D3DTEXF_NONE);
      for (auto address : {D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV, D3DSAMP_ADDRESSW}) d->SetSamplerState(s, address, D3DTADDRESS_CLAMP);
      static const D3DTEXTURESTAGESTATETYPE states[6] = {D3DTSS_BUMPENVMAT00, D3DTSS_BUMPENVMAT01, D3DTSS_BUMPENVMAT10, D3DTSS_BUMPENVMAT11, D3DTSS_BUMPENVLSCALE, D3DTSS_BUMPENVLOFFSET};
      for (int i = 0; i < 6; i++) d->SetTextureStageState(s, states[i], number(float(bump(s, i))));
      // without a pixel shader: the texture of a stage, or the first colour, times the second colour in stage 1
      d->SetTextureStageState(s, D3DTSS_COLOROP, !s ? D3DTOP_SELECTARG1 : s == 1 ? D3DTOP_MODULATE : D3DTOP_DISABLE); d->SetTextureStageState(s, D3DTSS_COLORARG1, l != '-' ? D3DTA_TEXTURE : s ? D3DTA_SPECULAR : D3DTA_DIFFUSE); d->SetTextureStageState(s, D3DTSS_COLORARG2, D3DTA_CURRENT);
      d->SetTextureStageState(s, D3DTSS_ALPHAOP, !s ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE); d->SetTextureStageState(s, D3DTSS_ALPHAARG1, l != '-' ? D3DTA_TEXTURE : D3DTA_DIFFUSE);
    }
    MUST(d->BeginScene());
    // -9 is what stays where nothing is drawn; a clear cannot say it
    IDirect3DPixelShader9 *nine; static const auto code = Assembler::make("ps_2_0; def c0, -9, -9, -9, -9; mov oC0, c0"); MUST(d->CreatePixelShader(code.data(), &nine));
    MUST(d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1, 0)); MUST(d->SetPixelShader(nine)); MUST(d->SetVertexShader(nullptr)); MUST(d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE)); MUST(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners, sizeof(Vertex)));
    MUST(d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE)); MUST(d->SetVertexShader(a)); MUST(d->SetPixelShader(b)); MUST(d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, one.z, 0));
    HRESULT draw = d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, corners, sizeof(Vertex)); MUST(d->EndScene());
    MUST(d->GetRenderTargetData(surface, copy)); MUST(copy->LockRect(&r, nullptr, D3DLOCK_READONLY));
    bool good = SUCCEEDED(draw); int bx = 4, by = 4;
    for (int y = 0; y < EDGE; y++) for (int x = 0; x < EDGE; x++) for (int i = 0; i < 4; i++) if (one.parts >> i & 1) {
      double got = ((float *)((char *)r.pBits + y * r.Pitch))[4 * x + i], least = one.close * std::max(1., fabs(one.want.v[i]));
      if (!(fabs(got - one.want.v[i]) <= least)) { if (good) bx = x, by = y; good = false; }
    }
    const float *got = (const float *)((char *)r.pBits + by * r.Pitch) + 4 * bx;
    if (!good || all) { sprintf(line, "%s: %s%g %g %g %g instead of", one.name.c_str(), good ? "right, " : FAILED(draw) ? "the draw failed, " : "", got[0], got[1], got[2], got[3]); printf("%s", line); for (int i = 0; i < 4; i++) if (one.parts >> i & 1) printf(" %g", one.want.v[i]); else printf(" -"); printf("\n"); fflush(stdout); }
    MUST(copy->UnlockRect()); wrong += !good;
    d->SetVertexShader(nullptr); d->SetPixelShader(nullptr); nine->Release(); if (a) a->Release(); if (b) b->Release();
  }
  printf("tokens: %d shaders, %d wrong: done\n", drawn, wrong);
}
