// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
//
// The cases of tokens.cpp: name, a texture for each stage, assembly, and what the reference says that comes out of it.
// p1 draws with a vertex shader 1.1 and p3 with one of 3.0 that hand on everything; v1 and v3 show a vertex shader's oT0.

// ---- pixel shaders 1.1 to 1.3: texture instructions ----
p1("tex", "f", "1_1|tex t0; mov r0, t0", plane(.25, .5));
p1("texcoord keeps to 0 to 1", "", "1_1|texcoord t3; mov r0, t3", four(.75, .125, .5, 1), 7);
p1("texkill keeps", "", "1_1|texkill t2; mov r0, v0", D);
add("texkill kills", "", "1_1|mov oD0, v2; add oT2, v4, -v5", "1_1|texkill t2; mov r0, v0", NOTHING);
p1("texbem", "qf", "1_1|tex t0; texbem t1, t0; mov r0, t1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)));
p1("texbem from two channels", "vf", "1_1|tex t0; texbem t1, t0; mov r0, t1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)));
p1("texbem in a later stage", "-qf", "1_1|tex t1; texbem t2, t1; mov r0, t2", plane(lift(.125, 2, 0, q), lift(.5, 2, 1, q)));
p1("texbem twice from one", "qff", "1_1|tex t0; texbem t1, t0; texbem t2, t0; add r0, t1, t2", four(plane(lift(.5, 1, 0, q), 0).v[0] + plane(lift(.125, 2, 0, q), 0).v[0], plane(0, lift(.25, 1, 1, q)).v[1] + plane(0, lift(.5, 2, 1, q)).v[1], .8, 1.6));
p1("texbeml", "qf", "1_1|tex t0; texbeml t1, t0; mov r0, t1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)) * (q.v[2] * .5 + .125));
p1("texbeml from X8L8V8U8", "xf", "1_1|tex t0; texbeml t1, t0; mov r0, t1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)) * (191 / 255. * .5 + .125));
p1("X8L8V8U8", "x", "1_1|tex t0; mov r0, t0", four(64 / 127., -32 / 127., 191 / 255., 1));
p1("L6V5U5", "l", "1_1|tex t0; mov r0, t0", four(8 / 15., -4 / 15., 47 / 63., 1));
p1("A2W10V10U10", "W", "1_1|tex t0; mov r0, t0", four(256 / 511., -128 / 511., 383 / 511., 1));
p1("Q8W8V8U8", "q", "1_1|tex t0; mov r0, t0", q);
p1("V8U8", "v", "1_1|tex t0; mov r0, t0", four(q.v[0], q.v[1], 1, 1));
p1("texm3x2tex", "n-f", "1_1|tex t0; texm3x2pad t1, t0; texm3x2tex t2, t0; mov r0, t2", plane(dot3(T[1], n), dot3(T[2], n)));
p1("texm3x2tex of a signed normal", "n--f", "1_1|tex t0; texm3x2pad t2, t0_bx2; texm3x2tex t3, t0_bx2; mov r0, t3", plane(dot3(T[2], bx), dot3(T[3], bx)));
p1("texm3x3tex of a cube", "n--c", "1_1|tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3tex t3, t0; mov r0, t3", cube(dot3(T[1], n), dot3(T[2], n), dot3(T[3], n)), 15, .01);
p1("texm3x3tex of a volume", "n--w", "1_1|tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3tex t3, t0; mov r0, t3", volume(dot3(T[1], n), dot3(T[2], n), dot3(T[3], n)));
p1("texm3x3", "n", "1_2|tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3 t3, t0; mov r0, t3", four(dot3(T[1], n), dot3(T[2], n), dot3(T[3], n), 1));
auto mirrored = [&](double x, double y, double z) {
  double m[3] = {dot3(T[1], n), dot3(T[2], n), dot3(T[3], n)}, k = 2 * (m[0] * x + m[1] * y + m[2] * z) / (m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
  return cube(k * m[0] - x, k * m[1] - y, k * m[2] - z);
};
p1("texm3x3spec", "n--c", "1_1|def c3, 0.5, -0.5, 0.25, 0; tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3spec t3, t0, c3; mov r0, t3", mirrored(.5, -.5, .25), 15, .01);
p1("texm3x3vspec", "n--c", "1_1|tex t0; texm3x3pad t1, t0; texm3x3pad t2, t0; texm3x3vspec t3, t0; mov r0, t3", mirrored(1, .5, .25), 15, .01);
p1("texreg2ar", "nf", "1_1|tex t0; texreg2ar t1, t0; mov r0, t1", plane(n.v[3], n.v[0]));
p1("texreg2gb", "nf", "1_1|tex t0; texreg2gb t1, t0; mov r0, t1", plane(n.v[1], n.v[2]));
p1("texreg2rgb of a plane", "nf", "1_2|tex t0; texreg2rgb t1, t0; mov r0, t1", plane(n.v[0], n.v[1]));
p1("texreg2rgb of a volume", "nw", "1_2|tex t0; texreg2rgb t1, t0; mov r0, t1", volume(n.v[0], n.v[1], n.v[2]));
p1("texreg2rgb of a cube", "nc", "1_2|tex t0; texreg2rgb t1, t0; mov r0, t1", cube(n.v[0], n.v[1], n.v[2]), 15, .01);
p1("texdp3", "n", "1_2|tex t0; texdp3 t1, t0; mov r0, t1", four(dot3(T[1], n)));
p1("texdp3tex", "nf", "1_2|tex t0; texdp3tex t1, t0; mov r0, t1", plane(dot3(T[1], n), 0));
add("texm3x2depth in front", "n", PASS1, "1_3|tex t0; texm3x2pad t2, t0; texm3x2depth t3, t0; mov r0, v0", D, 15, .004, .48f);
add("texm3x2depth behind", "n", PASS1, "1_3|tex t0; texm3x2pad t2, t0; texm3x2depth t3, t0; mov r0, v0", NOTHING, 15, .004, .45f);

// ---- pixel shaders 1.1 to 1.3: arithmetic ----
p1("constants of its own", "", "1_1|def c0, 0.5, 0.25, -0.75, 1; def c7, 1, -1, 0.125, 0.5; add r0, c0, c7", four(1.5, -.75, -.625, 1.5));
p1("add sub mul mad", "", "1_1|add r0, v0, v1; sub r1, r0, v1; mul r0, r0, v0; mad r0, r0, v1, r1", four(.8 * .2 * .6 + .2, .6 * .4 * .2 + .4, 1.4 * .6 * .8 + .6, 1.2 * .8 * .4 + .8));
p1("dp3 to one part", "", "1_1|mov r0, v0; dp3 r0.a, v0, v1", four(.2, .4, .6, .12 + .08 + .48));
p1("dp3 to all parts", "", "1_1|dp3 r0, v0, v1", four(.68));
p1("dp4", "", "1_2|dp4 r0, v0, v1", four(1));
p1("lrp", "", "1_1|lrp r0, v0, v1, c1; def c1, 0, 0, 1, 1", four(.12, .08, .48 + .4, .32 + .2));
p1("cnd by alpha", "", "1_1|mov r0, v0; cnd r0, r0.a, v0, v1", D);
p1("cnd by a low alpha", "", "1_1|mov r0, v1; cnd r0, r0.a, v0, v1", S);
p1("cmp", "", "1_2|def c0, -0.1, 0, 0.1, -1; cmp r0, c0, v0, v1", four(.6, .4, .6, .4));
p1("result times two, four and halved", "", "1_1|add_x2 r0.rgb, v0, v1; +mov_x4 r0.a, v0; mov_d2 r1, r0; add r0, r1, v0", four(.8 + .2, .6 + .4, 1.4 + .6, 1.6 + .8));
p1("result kept to 0 to 1", "", "1_1|def c0, -1, 1, 0.5, 1; add_x2_sat r0, v0, c0", four(0, 1, 1, 1));
p1("source: 1- and negated", "", "1_1|add r0, 1-v0, -v1", four(.2, .4, -.4, -.2));
p1("source: _bias, _bx2", "", "1_1|add r0, v0_bias, v1_bx2", four(-.3 + .2, -.1 - .6, .1 + .6, .3 - .2));
p1("source: -_bias, -_bx2", "", "1_1|add r0, -v0_bias, -v1_bx2", four(.1, .7, -.7, -.1));
p1("source: .a and .b", "", "1_1|mov r1, v0; mul r0.rgb, r1.a, v1; +mov r0.a, v1.b", four(.48, .16, .64, .8));
p1("source: _bx2.a", "", "1_1|mul r0, v0_bx2.a, v1", S * .6);
p1("a pair reads what was before it", "", "1_1|mov r0, v0; mov r0.rgb, v1; +mov r0.a, r0.b", four(.6, .2, .8, .6));
p1("a texture register as a place to keep", "", "1_1|mov t0, v0; mov t1.rgb, v1; +mov t1.a, t0.b; add r0, t0, t1", four(.8, .6, 1.4, 1.4));
p1("a pair with dp3", "", "1_1|mov r0, v0; dp3 r0.rgb, r0, v1; +mul r0.a, r0.b, v1.b", four(.68, .68, .68, .48));

// ---- pixel shaders 1.4 ----
p1("texld", "-f", "1_4|texld r1, t0; mov r0, r1", plane(.25, .5));
p1("texld of another coordinate", "f", "1_4|texld r0, t3", plane(.75, .125));
p1("texld with xyw", "w", "1_4|texld r0, t2.xyw", volume(.125, .5, .5));
p1("texld by w", "f", "1_4|texld r0, t2_dw.xyw", plane(.25, 1));
p1("texld by z", "f", "1_4|texld r0, t6_dz.xyz", plane(.6, .3));
p1("texcrd", "", "1_4|texcrd r0.rgb, t5; mov r0.a, c0; def c0, 1, 1, 1, 0.5", four(-1.5, .5, 2, .5));
p1("texcrd with xyw", "", "1_4|texcrd r0.rgb, t2.xyw; mov r0.a, c0; def c0, 1, 1, 1, 0.5", four(.125, .5, .5, .5));
p1("texcrd by w", "", "1_4|def c0, 1, 1, 0.25, 0.5; texcrd r1.rg, t2_dw.xyw; mov r0, c0; mov r0.rg, r1", four(.25, 1, .25, .5));
p1("two phases", "ff", "1_4|texld r0, t0; texcrd r1.rgb, t3; add r1.rgb, r1, r0; mul r1.rgb, r1, c0; def c0, 0.5, 0.5, 0.5, 0.5; phase; texld r1, r1; mov r0, r1", plane(.5, .3125));
p1("colours in the second phase", "", "1_4|texcrd r1.rgb, t0; phase; mov r0, v0; add r0.rgb, r0, r1", four(.45, .9, 1.35, .8));
p1("texld by z of a register", "-f", "1_4|texcrd r1.rgb, t6; phase; texld r1, r1_dz; mov r0, r1", plane(.6, .3));
p1("bem", "", "1_4|def c0, 0, 0, 0, 1; texcrd r1.rgb, t1; texcrd r2.rgb, t0; mov r0, c0; bem r1.rg, r2, r1; phase; mov r0, c0; mov r0.rg, r1", four(lift(.25, 1, 0, T[1]), lift(.5, 1, 1, T[1]), 0, 1));
p1("bem and a read by it", "qf", "1_4|texld r0, t0; texcrd r1.rgb, t1; bem r1.rg, r1, r0; phase; texld r1, r1; mov r0, r1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)));
p1("cnd of each part", "", "1_4|mov r1, v0; cnd r0, r1, v0, v1", four(.6, .2, .6, .8));
p1("source: _x2, -_x2", "", "1_4|add r0, v0_x2, -v1_x2", four(-.8, .4, -.4, .8));
p1("result times eight and an eighth", "", "1_4|mul_x8 r0, v0, v1; mov_d8 r0.a, v0; mov_d4 r0.r, v1", four(.15, .64, 3.84, .1));
add("texdepth in front", "", PASS1, "1_4|def c0, 0.2, 0.8, 0, 0; mov r5, c0; phase; texdepth r5; mov r0, v0", D, 15, .004, .26f);
add("texdepth behind", "", PASS1, "1_4|def c0, 0.2, 0.8, 0, 0; mov r5, c0; phase; texdepth r5; mov r0, v0", NOTHING, 15, .004, .24f);
add("texkill in 1.4", "", PASS1, "1_4|texkill t5; mov r0, v0", NOTHING);

// ---- pixel shaders 2.0 and 2.x ----
p1("texld 2.0", "f", "2_0|texld r0, t0, s0; mov oC0, r0", plane(.25, .5));
p1("texldp", "f", "2_0|texldp r0, t2, s0; mov oC0, r0", plane(.25, 1));
p1("texldb", "m", "2_0|mov r0, t7; texldb r0, r0, s0; mov oC0, r0", four(.2, 0, 0, 1));
p1("texldb by two", "m", "2_0|def c0, 0, 0, 0, 1; add r0, t7, c0; texldb r0, r0, s0; mov oC0, r0", four(.4, 0, 0, 1));
p1("texldd", "m", "2_x|def c0, 0.25, 0, 0, 0; texldd r0, t7, s0, c0, c0; mov oC0, r0", four(.2, 0, 0, 1));
p1("dp2add", "", "2_0|dp2add r0, v0, v1, v1.b; mov oC0, r0", four(.12 + .08 + .8));
p1("cmp 2.0", "", "2_0|def c0, -0.1, 0, 0.1, -1; cmp r0, c0, v0, v1; mov oC0, r0", four(.6, .4, .6, .4));
p1("cross, length one, power", "", "2_0|crs r0.xyz, v0, v1; nrm r1.xyz, v0; pow r0.w, v0.w, v1.x; mov r2, r0; mad r2.xyz, r0, c17.x, r1; mov oC0, r2", four(-(.4 * .8 - .6 * .2) + .2 / sqrt(.56), -(.6 * .6 - .2 * .8) + .4 / sqrt(.56), -(.2 * .2 - .4 * .6) + .6 / sqrt(.56), pow(.8, .6)));
p1("sincos 2.0", "", "2_0|def c0, -1.5500992e-6, -2.1701389e-5, 0.0026041667, 0.00026041668; def c1, -0.020833334, -0.125, 1, 0.5; mov r0, v0; sincos r0.xy, v1.x, c0, c1; mov r0.z, c0.x; mov oC0, r0", four(cos(.6), sin(.6), 0, .8));
p1("frc abs min max rcp rsq", "", "2_0|frc r0, t5; abs r1, t5; min r2, r1, t0; max r0, r0, r2; rcp r0.z, v0.x; rsq r0.w, -v0.y; mov oC0, r0", four(.5, .5, 5, 1 / sqrt(.4)));
p1("exp and log", "", "2_0|exp r0.x, v0.x; log r0.y, v0.y; mov r0.zw, v0; mov oC0, r0", four(exp2(.2), log2(.4), .6, .8));
p1("m3x3 m3x2", "", "2_0|m3x3 r0.xyz, v0, c11; m3x2 r1.xy, v0, c12; mov r0.w, r1.y; mov oC0, r0", four(dot3(M[0], D), dot3(M[1], D), dot3(M[2], D), dot3(M[2], D)));
p1("m4x4 m4x3", "", "2_0|m4x4 r0, v0, c11; m4x3 r1.xyz, v0, c12; add r0.xyz, r0, r1; mov oC0, r0", four(dot4(M[0], D) + dot4(M[1], D), dot4(M[1], D) + dot4(M[2], D), dot4(M[2], D) + dot4(M[3], D), dot4(M[3], D)));
p1("m3x4", "", "2_0|m3x4 r0, v0, c11; mov oC0, r0", four(dot3(M[0], D), dot3(M[1], D), dot3(M[2], D), dot3(M[3], D)));
p1("a matrix over its own source", "", "2_0|mov r0, v0; m4x4 r0, r0, c11; mov oC0, r0", four(dot4(M[0], D), dot4(M[1], D), dot4(M[2], D), dot4(M[3], D)));
p1("two colours out", "", "2_0|mov oC0, v0; mov oC1, v1", D);
p1("setp for each part", "", "2_x|mov r0, v1; setp_gt p0, v0, v1; (p0) mov r0, v0; mov oC0, r0", four(.6, .4, .8, .8));
p1("setp, the opposite", "", "2_x|mov r0, v1; setp_gt p0, v0, v1; (!p0) mov r0, v0; mov oC0, r0", four(.2, .2, .6, .4));
p1("a predicate of one part", "", "2_x|mov r0, v1; setp_gt p0, v0, v1; (p0.w) mov r0.xy, v0; (!p0.y) add r0.zw, r0, v0; mov oC0, r0", four(.2, .4, .8, .4));
p1("setp writes what its mask names", "", "2_x|mov r0, v1; setp_gt p0, v0, v1; setp_lt p0.x, v0, v1; (p0) mov r0, v0; mov oC0, r0", four(.2, .4, .8, .8));
p1("a predicate and a sum kept to 0 to 1", "", "2_x|mov r0, v1; setp_ge p0, v0, v1; (p0) add_sat r0, v0, v1; mov oC0, r0", four(.6, .6, .8, 1));
p1("if of a predicate", "", "2_x|mov r0, v0; setp_gt p0, v0, v1; if p0.x; mov r0.x, c10.x; else; mov r0.x, c10.w; endif; if !p0.x; mov r0.y, c10.x; endif; if p0.w; mov r0.z, c10.z; endif; mov oC0, r0", four(3.5, .5, 2, .8));
p1("leaving a loop by a predicate", "", "2_x|mov r0, v0; rep i0; add r0, r0, v1; setp_gt p0, r0.x, c10.z; breakp p0.x; endrep; mov oC0, r0", four(.2 + 1.8, 1, .6 + 2.4, 2));
p1("a loop left by a comparison", "", "2_x|mov r0, v0; rep i0; add r0, r0, v1; break_gt r0.x, c17.w; break_gt r0.x, c10.x; endrep; mov oC0, r0", four(.8, .6, 1.4, 1.2));
p1("calls 2.x", "", "2_x|mov r0, v0; call l0; callnz l1, b0; callnz l1, b1; mov oC0, r0; ret; label l0; add r0, r0, v1; ret; label l1; mul r0, r0, c10.z; ret", four(1.6, 1.2, 2.8, 2.4));
p1("a call by a predicate", "", "2_x|mov r0, v0; setp_gt p0, v0, v1; callnz l0, p0.y; callnz l0, p0.x; callnz l0, !p0.z; mov oC0, r0; ret; label l0; add r0, r0, v1; ret", four(1.4, .8, 2.2, 1.6));

// ---- pixel shaders 3.0 ----
p3("inputs by loop counter", "", "3_0|mov r0, c18.w; loop aL, i0; add r0, r0, v[aL]; endloop; mov oC0, r0", four(.5 + .75 - 1.5, .25 + .125 + .5, .125 + .5 + 2, 1 + .25 + .5));
p3("a sampler's order of parts", "f", "3_0|texld r0, v0, s0.wzyx; mov oC0, r0", four(.8, .4, .5, .25));
p3("texldl", "m", "3_0|def c0, 0, 0, 0, 2; mov r0, v7; mov r0.w, c0.w; texldl r0, r0, s0; mov oC0, r0", four(.4, 0, 0, 1));
p3("abs of a source", "", "3_0|add r0, v5_abs, -v4_abs; mov oC0, r0", four(1.2, -.1, 1.5, -1.5));
p3("slopes", "", "3_0|dsx r0, v7; dsy r1, v7; mov r0.y, r1.y; mov oC0, r0", four(.125, .125, 0, 0));
p3("rep in loop keeps the counter", "", "3_0|mov r0, c18.w; loop aL, i1; rep i1; add r0, r0, v[aL]; endrep; endloop; mov oC0, r0", four(2 * .75, 2 * .75, 2 * .875, 2 * 2));
p3("loop in loop", "", "3_0|mov r0, c18.w; loop aL, i1; loop aL, i0; add r0, r0, v[aL]; endloop; endloop; mov oC0, r0", four(2 * -.25, 2 * .875, 2 * 2.625, 2 * 1.75));
p3("no colour limits in 3.0", "", "3_0|mov oC0, v5", T[5]);

// ---- vertex shaders 1.1 ----
v1("vs constants of its own", "1_1|def c0, 0.5, -1.25, 2, 1; def c1, 1, 2, 3, 4; add oT0, c0, c1", four(1.5, .75, 5, 5));
v1("vs add sub mul mad", "1_1|sub r0, v4, v5; mul r0, r0, c10; mad oT0, r0, v6, v7", four(-.25 * .5 * .125 + .75, .25 * -1.25 * .5 + .125, .625 * 2 * .25 + .5, .25));
v1("vs dst", "1_1|dst oT0, v4, v5", four(1, .125, .75, 1));
v1("vs lit", "1_1|def c0, 0.5, 0.25, 9, 2; lit oT0, c0", four(1, .5, .0625, 1));
v1("vs lit turned away", "1_1|def c0, -0.5, 0.25, 9, 2; lit oT0, c0", four(1, 0, 0, 1));
v1("vs lit without a highlight", "1_1|def c0, 0.5, -0.25, 9, 2; lit oT0, c0", four(1, .5, 0, 1));
v1("vs lit to the power of nothing", "1_1|def c0, 0.5, 0.25, 9, 0; lit oT0, c0", four(1, .5, 1, 1));
v1("vs lit over its own source", "1_1|def c0, 0.5, 0.25, 9, 2; mov r0, c0; lit r0, r0; mov oT0, r0", four(1, .5, .0625, 1));
v1("vs expp", "1_1|def c0, 2.5, 0, 0, 0; expp oT0, c0.x", four(4, .5, exp2(2.5), 1), 15, .01);
v1("vs expp below zero", "1_1|def c0, 0, -1.25, 0, 0; expp oT0, c0.y", four(.25, .75, exp2(-1.25), 1), 15, .01);
v1("vs expp of its own part", "1_1|def c0, 2.5, 0, 0, 0; mov r0, c0; expp r0, r0.x; mov oT0, r0", four(4, .5, exp2(2.5), 1), 15, .01);
v1("vs logp", "1_1|logp oT0, -v5.y", four(-2), 15, .01);
v1("vs exp log", "1_1|exp r0, v4.x; log r1, v5.y; mov r0.zw, r1; mov oT0, r0", four(exp2(.25), exp2(.25), -2, -2));
v1("vs rcp rsq", "1_1|rcp r0.xy, v5.x; rsq r0.zw, -v5.y; mov oT0, r0", four(2));
v1("vs sge slt min max", "1_1|sge r0, v4, v5; slt r1, v4, v5; add r0, r0, r1; min r1, v4, v5; max r2, v4, v5; add r0, r0, r1; add oT0, r0, r2", four(1.75, 1.75, 1.875, 3));
v1("vs m4x4", "1_1|m4x4 oT0, v5, c11", four(dot4(M[0], T[1]), dot4(M[1], T[1]), dot4(M[2], T[1]), dot4(M[3], T[1])));
v1("vs m4x3 m3x2", "1_1|m4x3 r0.xyz, v5, c11; m3x2 r1.xy, v5, c11; mov r0.w, r1.y; mov oT0, r0", four(dot4(M[0], T[1]), dot4(M[1], T[1]), dot4(M[2], T[1]), dot3(M[1], T[1])));
v1("vs m3x4", "1_1|m3x4 oT0, v5, c11", four(dot3(M[0], T[1]), dot3(M[1], T[1]), dot3(M[2], T[1]), dot3(M[3], T[1])));
v1("vs m3x3 over its own source", "1_1|mov r0, v5; m3x3 r0.xyz, r0, c11; mov oT0, r0", four(dot3(M[0], T[1]), dot3(M[1], T[1]), dot3(M[2], T[1]), 1));
v1("vs relative constants", "1_1|def c0, 2, 0, 0, 0; mov a0.x, c0.x; add oT0, c[a0.x+13], c[a0.x+11]", four(4, 2, 1, 5));
v1("vs lit of a relative constant", "1_1|def c0, 1, 0, 0, 0; mov a0.x, c0.x; lit oT0, c[a0.x+9]", four(1, .5, 0, 1));
v1("vs a matrix found by address", "1_1|def c0, 1, 0, 0, 0; mov a0.x, c0.x; m4x4 oT0, v5, c[a0.x+10]", four(dot4(M[0], T[1]), dot4(M[1], T[1]), dot4(M[2], T[1]), dot4(M[3], T[1])));
v1("vs frc", "1_1|frc r0.xy, v9; mov r0.zw, v9; mov oT0, r0", four(.5, .5, 2, .5));

// ---- vertex shaders 2.0 and 2.x ----
v1("vs 2.0 constants", "2_0|def c0, 0.5, -1.25, 2, 1; add oT0, c0, v4", four(.75, -.75, 2.75, 2));
v1("vs 2.0 expp", "2_0|expp oT0, v4.x", four(exp2(.25)), 15, .01);
v1("vs 2.0 mova", "2_0|def c0, 1.6, 3.4, -0.6, 0; mova a0, c0; mov r0, c11[a0.x]; add r0, r0, c11[a0.y]; add oT0, r0, c12[a0.z]", four(4, 3, 1.5, 4.5));
v1("vs 2.0 sgn abs crs", "2_0|sgn r0, v9, r1, r2; abs r1, v9; add r0, r0, r1; crs r2.xyz, v4, v5; add r0.xyz, r0, r2; mov oT0, r0", four(.5 + (.5 * .125 - .75 * .25), 1.5 + (.75 * .5 - .25 * .125), 3 + (.25 * .25 - .5 * .5), 1.5));
v1("vs 2.0 crs of relative constants", "2_0|def c0, 1, 2, 0, 0; mova a0, c0; crs r0.xyz, c11[a0.x], c11[a0.y]; mov r0.w, c10.x; mov oT0, r0", four(-1 * -2 - .25 * 0, .25 * 3 - .5 * -2, .5 * 0 - -1 * 3, .5));
v1("vs 2.0 lit of a relative constant", "2_0|def c0, 5, 0, 0, 0; mova a0, c0; lit oT0, c11[a0.x]", four(1, 5, pow(6, 8), 1), 15, .01);
v1("vs 2.0 m4x4 by address", "2_0|def c0, 1, 0, 0, 0; mova a0, c0; m4x4 oT0, v5, c10[a0.x]", four(dot4(M[0], T[1]), dot4(M[1], T[1]), dot4(M[2], T[1]), dot4(M[3], T[1])));
v1("vs 2.0 nrm pow lrp", "2_0|nrm r0.xyz, v1; pow r0.w, v4.y, v4.x; lrp oT0, v5, r0, v4", four(.5 * .5 / sqrt(.875) + .125, .25 * -.25 / sqrt(.875) + .375, .125 * .75 / sqrt(.875) + .875 * .75, pow(.5, .25)));
v1("vs 2.0 sincos", "2_0|def c0, -1.5500992e-6, -2.1701389e-5, 0.0026041667, 0.00026041668; def c1, -0.020833334, -0.125, 1, 0.5; mov r0, v4; sincos r0.xy, v4.x, c0, c1; mov r0.z, v4.z; mov oT0, r0", four(cos(.25), sin(.25), .75, 1));
v1("vs 2.0 loop", "2_0|mov r0, c18.w; loop aL, i0; add r0, r0, c10[aL]; endloop; mov oT0, r0", four(4 + 1, 2 + 2 + 2, 2 + 3, 5 + 4) , 1);
v1("vs 2.0 rep if else", "2_0|mov r0, v4; rep i0; add r0, r0, v5; endrep; if b1; mov r0.x, c10.x; else; mov r0.y, c10.y; endif; if b0; mov r0.z, c10.z; endif; mov oT0, r0", four(1.75, -1.25, 2, 4));
v1("vs 2.0 calls", "2_0|mov r0, v4; call l0; callnz l1, b0; callnz l1, b1; callnz l1, !b1; mov oT0, r0; ret; label l0; add r0, r0, v5; ret; label l1; mul r0, r0, c10.z; ret", four(3, 3, 3.5, 8));
v1("vs 2.x if_lt break_gt", "2_x|mov r0, v4; if_lt v4.x, v4.y; rep i0; add r0, r0, v5; break_gt r0.x, c10.x; endrep; endif; mov oT0, r0", four(.75, .75, .875, 2));
v1("vs 2.x predicate", "2_x|mov r0, v4; setp_gt p0, v4, v5; (p0) mov r0, c10; (!p0.y) mov r0.x, c10.w; (!p0.x) add r0.w, r0, v4; mov oT0, r0", four(.25, -1.25, 2, 2));
v1("vs 2.x if of a predicate", "2_x|mov r0, v4; setp_gt p0, v4, v5; if p0.x; mov r0.x, c10.x; endif; if p0.z; mov r0.z, c10.z; endif; rep i0; add r0.w, r0, v4; breakp p0.y; endrep; mov oT0, r0", four(.25, .5, 2, 2));

// ---- vertex shaders 3.0 ----
v3("vs 3.0", "3_0|add o1, v4, v5", four(.75, .75, .875, 2));
v3("vs 3.0 outputs by loop counter", "3_0|loop aL, i0; mov o0[aL], c10; endloop", four(.5, -1.25, 2, 3.5));
v3("vs 3.0 outputs by a0", "3_0|def c0, 1, 0, 0, 0; mova a0, c0; mov o0[a0.x], c10", four(.5, -1.25, 2, 3.5));
v3("vs 3.0 result kept to 0 to 1", "3_0|add_sat o1, v9, v5; mov r0, v4", four(0, .75, 1, 1));
v3("vs 3.0 abs of a source", "3_0|mov o1, -v9_abs", four(-1.5, -.5, -2, -.5));

// ---- how the two shaders meet ----
add("fixed vertices, 1.1", "", "", "1_1|texcoord t0; add r0, t0, v0", four(.45, .9, 1.35, 1.8));
add("fixed vertices, 1.1, four coordinates", "f", "", "1_1|tex t0; texcoord t1; texcoord t2; texcoord t3; add r0, t0, t1; add r0, r0, t2; add r0, r0, t3", four(.25 + .5 + .125 + .75, .5 + .25 + .5 + .125, .4 + .125 + .25 + .5, .8 + 3), 7);
add("fixed vertices, texbem", "qf", "", "1_1|tex t0; texbem t1, t0; mov r0, t1", plane(lift(.5, 1, 0, q), lift(.25, 1, 1, q)));
add("fixed vertices, 1.4", "f", "", "1_4|texld r0, t3; mov r0.a, v0", four(.75, .125, .4, .8));
add("fixed vertices, 2.0", "f", "", "2_0|texld r0, t5, s0; add r0, r0, v1; mov oC0, r0", four(1 / 32. + .6, .5 + .2, 1.2, 1.2));
add("fixed vertices, 3.0", "", "", "3_0|add r0, v2, v9; mov oC0, r0", four(.725, .7, 1.05, .9));
add("few parts, fixed vertices, 1.1 reads four", "", "", "1_1|def c0, 0, 0, 0, 0; texcoord t1; texcoord t2; texcoord t3; add r0, t1, t2; add r0, r0, t3; mad r0, r0, c0, v0", D);
add("few parts, fixed vertices, 1.1 reads a second colour", "", "", "1_1|def c0, 0, 0, 0, 0; mad r0, v1, c0, v0", D);
add("few parts, 1.1 reads a normal that is not there", "", "1_1|def c0, 0, 0, 0, 0; mad oT0, v1, c0.x, v4", SHOW2, T[0]);
add("1.1 without pixel shader", "", PASS1, "", four(.12, .08, .48, .8));
add("1.1 without pixel shader, a texture", "f", PASS1, "", four(.25 * .6, .5 * .2, .4 * .8, .8));
add("1.1 without pixel shader, one coordinate", "f-", "1_1|mov oT0.xy, v4; mov oD1, v3", "", four(.25 * .6, .5 * .2, .4 * .8, .8));
add("1.1 without pixel shader, nothing but a position", "", "1_1|mov r0, v0", "", four(0), 0);
add("3.0 without pixel shader", "f", PASS3, "", four(.25 * .6, .5 * .2, .4 * .8, .8));
add("a coordinate nobody writes, 1.1", "", "1_1|mov oD0, v2", "1_1|def c0, 0, 0, 0, 0; texcoord t0; mad r0, t0, c0, v0", D);
add("four coordinates nobody writes, 1.1", "ffff", "1_1|mov oD0, v2", "1_1|def c0, 0, 0, 0, 0; tex t0; tex t1; tex t2; tex t3; add r0, t0, t1; add r0, r0, t2; add r0, r0, t3; mad r0, r0, c0, v0", D);
add("a colour nobody writes, 1.1", "", "1_1|mov oT0, v4", "1_1|def c0, 0, 0, 0, 0; texcoord t0; mad r0, v0, c0, t0", four(.25, .5, .75, 1));
add("half a coordinate, 1.1", "", "1_1|mov oT0.xy, v4; mov oD0, v2", "1_1|def c0, 1, 1, 0, 0; texcoord t0; mul r0, t0, c0", four(.25, .5, 0, 0));
add("half a coordinate, 2.0", "f", "1_1|mov oT0.x, v4.x; mov oT0.y, v4.y", "2_0|texld r0, t0, s0; mov oC0, r0", plane(.25, .5));
add("a coordinate nobody writes, 2.0", "", "1_1|mov oD0, v2", "2_0|mul r0, t5, c18.w; add r0, r0, v0; mov oC0, r0", D);
add("a coordinate nobody writes, 3.0", "", "3_0|mov o9, v2", "ps_3_0; def c0, 0, 0, 0, 0; dcl_texcoord3 v0; dcl_normal1 v1; dcl_color0 v2; mul r0, v0, c0; mad r0, v1, c0, r0; add r0, r0, v2; mov oC0, r0", D);
add("1.1 and 3.0 together", "", PASS1, "3_0|add r0, v2, v9; mov oC0, r0", four(.725, .7, 1.05, .9));
const string many = "vs_3_0; dcl_position v0; dcl_texcoord0 v1; dcl_texcoord1 v2; dcl_position o0; mov o0, v0;";
add("usages of every kind", "", many + "dcl_tangent o1; dcl_binormal o2; dcl_blendweight o3; dcl_normal o4; dcl_depth o5; dcl_texcoord7 o6; mov o1, v1; mov o2, v2; mov o3, v1; mov o4, v2; mov o5, v1; mov o6, v2", "ps_3_0; dcl_binormal v0; dcl_depth v1; dcl_tangent v2; dcl_normal v3; dcl_blendweight v4; dcl_texcoord7 v5; add r0, v0, v1; add r0, r0, v2; add r0, r0, v3; add r0, r0, v4; add r0, r0, v5; mov oC0, r0", four(3 * .75, 3 * .75, 3 * .875, 6));
add("high numbers of usages", "", many + "dcl_texcoord9 o1; dcl_texcoord15 o2; dcl_color2 o3; dcl_color7 o4; mov o1, v1; mov o2, v2; mov o3, v1; mov o4, v2", "ps_3_0; dcl_color7 v0; dcl_texcoord15 v1; dcl_texcoord9 v2; dcl_color2 v3; mad r0, v2, c10.z, v1; mad r0, v0, c10.z, r0; add r0, r0, v3; mov oC0, r0", four(2.25, 2.25, 2.625, 6));
add("two usages in one register", "", many + "dcl_texcoord0 o1.xy; dcl_texcoord1 o1.zw; dcl_texcoord2 o2.xyz; dcl_fog o2.w; mov o1, v1; mov o2, v2", "ps_3_0; dcl_texcoord2 v0.xyz; dcl_fog v0.w; dcl_texcoord1 v1.zw; dcl_texcoord0 v1.xy; add r0, v0, v1; mov oC0, r0", four(.75, .75, .875, 2));
