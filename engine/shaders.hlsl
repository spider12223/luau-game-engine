struct Light { float4 a; float4 b; float4 c; };
cbuffer Frame : register(b0)
{
	row_major float4x4 VP;
	row_major float4x4 InvVP;
	row_major float4x4 ShadowVP[3];
	row_major float4x4 ViewVP;
	float4 Cam;
	float4 Sun;
	float4 SunCol;
	float4 SkyTop;
	float4 SkyHor;
	float4 Ground;
	float4 Fog;
	float4 FogCol;
	float4 Screen;
	float4 Cascade;
	float4 Clip;
	float4 Grade0;
	float4 Grade1;
	float4 Grade2;
	float4 Wind;
	float4 Vol;
	float4 Cloud;
	float4 SkyA;
	float4 SkyB;
	float4 SkyR;
	float4 SkyT;
	float4 SkyK;
	float4 SkySh[9];
	Light Lights[24];
	float4 VolA[16];
	float4 VolB[16];
};
#define Wet max(Ground.w, 0)

Texture2DArray<float4> SkinA : register(t0);
Texture2DArray<float2> SkinN : register(t1);
Texture2DArray<float4> SkinR : register(t2);
Texture2DArray<float> ShadowT : register(t3);
Texture2D<float4> ReflT : register(t4);
Texture2D<float> AoT : register(t5);
Texture2D<float> DepthT : register(t6);
Texture2D<float4> Tex0 : register(t7);
Texture2D<float4> Tex1 : register(t8);
Texture2DArray<float4> PeopleT : register(t12);
Texture2D<float4> PictureT : register(t13);
Texture2DArray<float4> SkyPic : register(t9);
Texture2D<float4> SkyNow : register(t14);
SamplerState Wrap : register(s0);
SamplerState Edge : register(s1);
SamplerComparisonState Cmp : register(s2);

static const float PI = 3.14159265;
static const float FACADE = 9, ROAD = 11, MARK = 12, WEAR = 12, STONE = 7, LEAF = 14, BARK = 15, CHAR = 16;

float hash12(float2 p) { float3 q = frac(float3(p.xyx) * .1031); q += dot(q, q.yzx + 33.33); return frac((q.x + q.y) * q.z); }
float hash13(float3 p) { p = frac(p * .1031); p += dot(p, p.zyx + 31.32); return frac((p.x + p.y) * p.z); }
float vnoise(float2 p)
{
	float2 i = floor(p), f = frac(p);
	f = f * f * (3 - 2 * f);
	return lerp(lerp(hash12(i), hash12(i + float2(1, 0)), f.x), lerp(hash12(i + float2(0, 1)), hash12(i + float2(1, 1)), f.x), f.y);
}
float vnoise3(float3 p)
{
	float3 i = floor(p), f = frac(p);
	f = f * f * (3 - 2 * f);
	float a = lerp(lerp(hash13(i), hash13(i + float3(1, 0, 0)), f.x), lerp(hash13(i + float3(0, 1, 0)), hash13(i + float3(1, 1, 0)), f.x), f.y);
	float b = lerp(lerp(hash13(i + float3(0, 0, 1)), hash13(i + float3(1, 0, 1)), f.x), lerp(hash13(i + float3(0, 1, 1)), hash13(i + float3(1, 1, 1)), f.x), f.y);
	return lerp(a, b, f.z);
}
float fbm2(float2 p) { return vnoise(p) * .5 + vnoise(p * 2.03 + 7.1) * .27 + vnoise(p * 4.1 + 3.7) * .15 + vnoise(p * 8.3 + 1.3) * .08; }

float3 skyGrad(float3 d)
{
	float h = saturate(d.y);
	float3 c = lerp(SkyHor.rgb, SkyTop.rgb, pow(h, .42));
	float s = saturate(dot(d, Sun.xyz));
	c += SunCol.rgb * (pow(s, 6) * .10 + pow(s, 48) * .22);
	return lerp(c, Ground.rgb, saturate(-d.y * 5));
}

float3 skyTurn(float3 d) { return float3(-d.x * SkyR.x - d.z * SkyR.z, d.y, d.x * SkyR.z - d.z * SkyR.x); }
float2 skyUv(float3 d, float tall) { float3 q = skyTurn(d); return float2(atan2(q.z, q.x) / (2 * PI), clamp(acos(saturate(q.y)) * 2 / PI, .5 / tall, 1 - .5 / tall)); }
float3 skyPhoto(float3 d)
{
	float2 uv = skyUv(d, 1024);
	float w[5] = { SkyA.x, SkyA.y, SkyA.z, SkyA.w, SkyB.x }, k[5] = { SkyK.x, SkyK.y, SkyK.z, SkyK.w, SkyB.y };
	float3 c = 0;
	[loop] for (int i = 0; i < 5; i++) if (w[i] > .002) { float3 q = SkyPic.SampleLevel(Wrap, float3(uv, i), 0).rgb; c += pow(q, 2.2) * k[i] * w[i]; }
	return lerp(c * SkyT.rgb, skyGrad(d), SkyB.z);
}
float3 sky(float3 d, float lod)
{
	float3 c = SkyNow.SampleLevel(Wrap, skyUv(d, 256 / exp2(min(lod, 7))), lod).rgb;
	return lerp(c, Ground.rgb * SkyT.w, saturate(-d.y * 5));
}
float3 skyAll(float3 d) { return sky(d, 0); }
float3 skyFrom(float3 n)
{
	float3 q = skyTurn(n);
	float b[9] = { .282095, .488603 * q.y, .488603 * q.z, .488603 * q.x, 1.092548 * q.x * q.y, 1.092548 * q.y * q.z, .315392 * (3 * q.z * q.z - 1), 1.092548 * q.x * q.z, .546274 * (q.x * q.x - q.y * q.y) };
	float3 c = 0;
	[unroll] for (int i = 0; i < 9; i++) c += SkySh[i].rgb * b[i];
	return lerp(max(c, 0) * SkyT.rgb, lerp(Ground.rgb * .75, lerp(SkyHor.rgb, SkyTop.rgb, .5), n.y * .5 + .5), SkyB.z);
}

float2 spiral(int i, int n, float a) { float t = i * 2.39996 + a; return float2(cos(t), sin(t)) * sqrt((i + .5) / n); }
float shadowIn(int c, float3 wp, float3 n, float ndl, float2 at)
{
	float r = c == 0 ? 46 : c == 1 ? 170 : 640, texel = r / 1024;
	float4 q = mul(ShadowVP[c], float4(wp + n * texel * (1.6 + 2.2 * (1 - saturate(ndl))), 1));
	float2 uv = q.xy * float2(.5, -.5) + .5;
	float a = frac(52.9829189 * frac(dot(at, float2(.06711056, .00583715)))) * 6.2832, z = q.z, wide = 1.3 / 2048;
	int taps = 8;
	if (SkyHor.w > 1.5 && c < 2)
	{
		float hit = 0, sum = 0, find = max(1.1 / (2 * r), 2.5 / 2048);
		[unroll] for (int i = 0; i < 8; i++) { float p = ShadowT.SampleLevel(Edge, float3(uv + spiral(i, 8, a) * find, c), 0); if (p < z - .0006) hit++, sum += p; }
		if (hit < .5) return 1;
		wide = clamp((z - sum / hit) * 1799 * .035 / (2 * r), 1.1 / 2048, 2.4 / (2 * r));
		taps = SkyHor.w > 2.5 ? 20 : 12;
	}
	float bias = .0003 + wide * 2 * r * .00016, s = 0;
	[loop] for (int k = 0; k < taps; k++) s += ShadowT.SampleCmpLevelZero(Cmp, float3(uv + spiral(k, taps, a) * wide, c), z - bias);
	return s / taps;
}
float shadowAt(float3 wp, float3 n, float ndl, float2 at, float thin)
{
	float d = length(wp - Cam.xyz);
	if (d > Cascade.z) return 1;
	if (ndl <= 0 && thin <= 0) return 0;
	float edge = d + (hash12(at) - .5) * d * .12;
	int c = edge < Cascade.x ? 0 : edge < Cascade.y ? 1 : 2;
	return lerp(shadowIn(c, wp, n, ndl, at), 1, saturate((d - Cascade.z * .85) / (Cascade.z * .15)));
}

struct Surf { float3 albedo, n, gn, emit; float rough, metal, coat, ao, sss; };

float ggx(float3 n, float3 v, float3 l, float r, out float vh)
{
	float3 h = normalize(v + l);
	float nh = saturate(dot(n, h)), nl = saturate(dot(n, l)), nv = max(dot(n, v), .02);
	vh = saturate(dot(v, h));
	float a = max(r * r, .003), a2 = a * a;
	float d = nh * nh * (a2 - 1) + 1;
	float k = (r + 1) * (r + 1) / 8;
	return a2 / (PI * d * d) * .25 / ((nl * (1 - k) + k) * (nv * (1 - k) + k));
}

float3 lit(Surf s, float3 v, float3 l, float3 light, float shade)
{
	float nl = saturate(dot(s.n, l));
	float3 f0 = lerp(.04, s.albedo, s.metal);
	float vh;
	float spec = ggx(s.n, v, l, s.rough, vh);
	float3 f = f0 + (1 - f0) * pow(1 - vh, 5);
	float3 diff = s.albedo * (1 - s.metal) / PI;
	float3 o = (diff * (1 - f) + spec * f) * nl;
	if (s.sss > 0) o += diff * s.sss * (saturate(-dot(s.n, l)) * .55 + pow(saturate(dot(-v, l)), 4) * .5);
	if (s.coat > 0)
	{
		float ch;
		float cs = ggx(s.gn, v, l, .055, ch);
		float cf = (.04 + .96 * pow(1 - ch, 5)) * s.coat;
		o = o * (1 - cf) + cs * cf * saturate(dot(s.gn, l));
	}
	return o * light * shade;
}

float2 envBrdf(float r, float nv)
{
	float4 c0 = float4(-1, -.0275, -.572, .022), c1 = float4(1, .0425, 1.04, -.04);
	float4 q = r * c0 + c1;
	float a = min(q.x * q.x, exp2(-9.28 * nv)) * q.x + q.y;
	return float2(-1.04, 1.04) * a + q.zw;
}

float3 shade(Surf s, float3 wp, float3 v, float2 at)
{
	float nl = saturate(dot(s.gn, Sun.xyz));
	float sh = shadowAt(wp, s.gn, dot(s.gn, Sun.xyz), at, s.sss);
	float cloud = lerp(.62, 1, smoothstep(.36, .56, fbm2((wp.xz + Cloud.xy) * .0022)));
	float3 c = lit(s, v, Sun.xyz, SunCol.rgb * Sun.w, sh * cloud);
	[loop] for (int i = 0; i < (int)Wind.w; i++)
	{
		float3 to = Lights[i].a.xyz - wp;
		float d2 = dot(to, to), r = Lights[i].a.w;
		if (d2 > r * r) continue;
		float d = sqrt(d2);
		float3 l = to / max(d, .01);
		float win = saturate(1 - d2 * d2 / (r * r * r * r));
		float att = win * win / (1 + max(d2, Lights[i].b.w * 190) * .045);
		if (Lights[i].b.w > .5) att *= smoothstep(Lights[i].c.w, lerp(Lights[i].c.w, 1, .35), dot(-l, Lights[i].c.xyz));
		c += lit(s, v, l, Lights[i].b.rgb, att);
	}
	float3 up = skyFrom(s.n); up = lerp(dot(up, float3(.25, .6, .15)), up, .72);
	float3 fill = SunCol.rgb * Sun.w * saturate(Sun.y * 1.4) * Ground.rgb * float3(.42, .39, .35) * (.8 - s.n.y * .3);
	float3 amb = (up * SkyTop.w + fill) * s.ao;
	float nv = saturate(dot(s.n, v));
	float3 f0 = lerp(.04, s.albedo, s.metal);
	float2 e = envBrdf(s.rough, nv);
	float3 r = reflect(-v, s.n);
	float3 env = lerp(sky(r, 7.5 * sqrt(s.rough)), up, s.rough * s.rough) * lerp(1, s.ao, .7) * lerp(.45, 1, sh);
	c += amb * s.albedo * (1 - s.metal) + env * (f0 * e.x + e.y);
	if (s.coat > 0)
	{
		float cf = (.04 + .96 * pow(1 - saturate(dot(s.gn, v)), 5)) * s.coat;
		c = c * (1 - cf) + skyAll(reflect(-v, s.gn)) * cf * lerp(.5, 1, sh);
	}
	return c + s.emit;
}

float3 fogged(float3 c, float3 wp)
{
	float3 to = wp - Cam.xyz;
	float d = length(to);
	float3 dir = to / max(d, .001);
	float k = Fog.y;
	float hy = abs(dir.y) > .0005 ? (1 - exp(-d * dir.y * k)) / (dir.y * k) : d;
	float a = 1 - exp(-max(hy, 0) * Fog.x * exp(-max(Cam.y, 0) * k));
	a = min(a, Fog.w);
	float s = saturate(dot(dir, Sun.xyz));
	float3 fc = lerp(sky(normalize(float3(dir.x, max(dir.y, .03), dir.z)), 4), FogCol.rgb + SunCol.rgb * pow(s, 8) * FogCol.w, max(SkyB.z, .35));
	return lerp(c, fc, a);
}

struct VsIn
{
	float3 p : POSITION; float3 n : NORMAL; float4 c : COLOR;
	float4 r0 : I0; float4 r1 : I1; float4 r2 : I2; float4 ic : I3; float4 ip : I4; float4 is : I5;
};
struct VsOut
{
	float4 pos : SV_Position;
	float3 wp : W; float3 n : N; float4 c : C; float3 lp : L; nointerpolation float3 ln : M; nointerpolation float4 ip : P;
	nointerpolation float3 ax : AX; nointerpolation float3 ay : AY; nointerpolation float3 az : AZ; nointerpolation uint mat : MT; nointerpolation float2 st : ST;
	float clip : SV_ClipDistance0;
};

float3 sway(float3 wp, float h, float k)
{
	float t = Cam.w;
	float g = sin(t * 1.3 + wp.x * .06 + wp.z * .05) * .6 + sin(t * 2.7 + wp.x * .21) * .25 + sin(t * 6.1 + wp.z * .9 + wp.x * .7) * .1;
	return Wind.xyz * g * k * h * h * .0042;
}

VsOut vsMain(VsIn i)
{
	VsOut o;
	float4 p = float4(i.p, 1);
	float3 wp = float3(dot(i.r0, p), dot(i.r1, p), dot(i.r2, p));
	float3 sc = i.is.xyz;
	float3 nn = i.n / (sc * sc);
	o.n = normalize(float3(dot(i.r0.xyz, nn), dot(i.r1.xyz, nn), dot(i.r2.xyz, nn)));
	if (i.ip.w > 0) wp += sway(float3(i.r0.w, i.r1.w, i.r2.w), max(i.p.y * sc.y, 0), i.ip.w);
	o.wp = wp;
	o.lp = i.ip.z < 0 ? i.p * 8 + 4 : i.p * sc;
	o.ln = normalize(i.n / sc);
	float skinned = i.ip.x;
	o.ax = float3(i.r0.x, i.r1.x, i.r2.x) / sc.x;
	o.ay = float3(i.r0.y, i.r1.y, i.r2.y) / sc.y;
	o.az = float3(i.r0.z, i.r1.z, i.r2.z) / sc.z;
	o.c = i.ip.z < -1.5 ? float4(i.c.rgb, i.ic.a) : float4(i.c.rgb * i.c.rgb, 1) * i.ic;
	o.mat = i.ip.z < -1.5 ? 255 : (uint)(i.c.a * 255 + .5);
	bool merged = o.mat >= 160 && o.mat < 255;
	if (merged) { skinned = o.mat - 160; o.mat = 255 | 512; }
	if (abs(skinned - FACADE - .5) < .6) o.lp.y = -(merged ? length(i.n) - 1 : sc.y * (.5 - i.p.y)) / 1.35;
	if ((o.mat & 255) != 255)
	{
		float3 k = i.c.rgb * i.c.rgb;
		o.lp = i.p;
		o.c = float4(o.mat >> 4 == 7 && any(abs(i.ic.rgb - 1) > .01) ? i.ic.rgb * .07 * (.75 + dot(k, .5)) : k, 1);
	}
	o.st = i.ic.a > 1.5 ? float2(frac(dot(float3(i.r0.w, i.r1.w, i.r2.w), float3(.137, .311, .213))), i.ic.a - 2 - i.r1.w) : -1e6;
	if (skinned == CHAR) o.c.rgb = i.c.rgb * i.c.rgb;
	o.ip = float4(skinned, i.ip.yzw);
	uint fl = (uint)i.is.w;
	if (fl & 8) o.mat |= 256;
	o.pos = mul((fl & 8) ? ViewVP : VP, float4(wp, 1));
	if (fl & 8) o.pos.z = o.pos.z * .1 + o.pos.w * .9;
	o.clip = Clip.y == 0 ? 1 : (wp.y - Clip.x) * Clip.y;
	return o;
}

float3 bumpAt(float3 q) { float2 k = SkinN.Sample(Wrap, q) * 2 - 1; return float3(k, sqrt(saturate(1 - dot(k, k)))); }

float3 puddle(float3 wp, float3 n, float3 v)
{
	float3 r = reflect(-v, n), c = skyAll(r);
	if (SkyHor.w < 2.5 || Clip.y != 0) return c;
	float t = .6;
	[loop] for (int k = 0; k < 22; k++, t *= 1.24)
	{
		float4 q = mul(VP, float4(wp + r * t, 1));
		float2 uv = q.xy / q.w * float2(.5, -.5) + .5;
		if (q.w < .1 || any(abs(uv - .5) > .5)) break;
		float z = DepthT.SampleLevel(Edge, uv, 0), p = q.z / q.w;
		if (z > p && p > z * .72) { float2 e = saturate((.5 - abs(uv - .5)) * 9); return lerp(c, Tex0.SampleLevel(Edge, uv, 0).rgb, e.x * e.y); }
	}
	return c;
}
float bar(float x, float r, float w) { return saturate((r - abs(x)) / w + .5) * min(1, r * 2 / w); }
float2 lanes(float2 wp, float w)
{
	float2 id = round(wp / 48), p = wp - id * 48, m = 0;
	[unroll] for (int k = 0; k < 2; k++)
	{
		float2 q = k ? p.yx : p, at = k ? id.yx : id;
		float across = 24 - abs(q.x), end = 13.4 - abs(q.y), side = sign(q.x) * sign(q.y);
		float2 seg = float2(at.x + (q.x > 0 ? .5 : -.5), at.y) * 1.7 + k * 37.3;
		float h = hash12(seg), far = hash12(seg + sign(q.y) * 5.3 + 11);
		float dash = h < .6 ? bar(across, .26, w) * bar(abs(q.y - 9.6 * clamp(round(q.y / 9.6), -1, 1)), 2.2, w) : h < .8 ? bar(across - .42, .16, w) * bar(q.y, 11.4, w) : 0;
		float zebra = far > .34 ? bar(abs(frac(across * .5 - .1) - .25) * 2, .55, w) * step(across, 7.6) * bar(end, 1.5, w) : far > .14 && side * (k ? -1 : 1) > 0 ? bar(end, .4, w) * step(across, 7.4) * step(.5, across) : 0;
		m.x = max(m.x, max(dash, zebra));
		if (h > .72) m.y = max(m.y, bar(across - 7.1, .14, w) * bar(q.y, 11.5, w));
	}
	return m;
}
void settle(inout Surf s, float3 wp, float grain)
{
	float lying = max(-Ground.w, 0);
	[branch] if (lying < .02 || s.gn.y < .6) return;
	float deep = saturate((fbm2(wp.xz * .16 + 9) * .9 + fbm2(wp.xz * .9) * .3 + grain * .3 + lying * 1.1 - 1.12) * 3.2) * smoothstep(.6, .85, s.gn.y);
	s.albedo = lerp(s.albedo, float3(.74, .79, .86) * lerp(.9, 1.06, grain), deep);
	s.rough = lerp(s.rough, .72, deep);
	s.n = normalize(lerp(s.n, s.gn + float3(vnoise(wp.xz * 2.3) - .5, 0, vnoise(wp.xz * 2.3 + 17) - .5) * .22, deep * .9));
}
void road(inout Surf s, float3 wp, bool mark, bool grid)
{
	float2 cut = float2(wp.x * abs(s.gn.z) + wp.z * abs(s.gn.x), wp.y);
	float2 at = s.gn.y < .5 ? cut / 9 : wp.xz / 46;
	float4 a = SkinA.Sample(Wrap, float3(at, WEAR));
	float2 b = SkinN.Sample(Wrap, float3(at.yx * .37 + .31, WEAR));
	if (s.gn.y < .5)
	{
		float stone = smoothstep(.5, .66, vnoise(cut * 3.1) * .7 + vnoise(cut * 7.3) * .3);
		s.albedo = lerp(float3(.045, .041, .038), float3(.2, .18, .155), stone) * lerp(.65, 1.3, a.r);
		s.rough = .95;
		return;
	}
	float far = saturate(1.6 - length(fwidth(wp.xz)) * 5);
	float2 g = float2(wp.x + wp.z * .02, wp.z - wp.x * .02) / float2(23, 31), c = floor(g);
	float r = hash12(c + 3.7);
	float2 e = abs(frac(g) - .5 - (float2(frac(r * 17.3), frac(r * 41.9)) - .5) * .4) - float2(.1 + .16 * frac(r * 7.1), .06 + .12 * frac(r * 29.7));
	float edge = max(e.x * 23, e.y * 31), patch = r > .56 ? smoothstep(.12, -.12, edge) : 0;
	float tar = r > .56 ? smoothstep(.34, .1, abs(edge)) * far : 0;
	float crack = a.a * far * (1 - patch);
	s.albedo *= lerp(.8, 1.2, a.r) * lerp(1, .72, patch);
	s.albedo = lerp(s.albedo, float3(.016, .015, .014), saturate(crack * .8 + tar * .7) * (mark ? .5 : 1));
	s.rough = lerp(s.rough, .55, tar * .7);
	float oil = smoothstep(.78, .95, b.y) * (1 - patch);
	s.albedo *= 1 - oil * .45; s.rough -= oil * .25;
	if (grid)
	{
		float w = max(length(fwidth(wp.xz)) * .7, .02);
		float2 m = lanes(wp.xz, w) * lerp(1, smoothstep(.2, .62, vnoise(wp.xz * 5.1) * .45 + a.r * .75), .85) * (1 - patch * .8) * (1 - crack * .7);
		s.albedo = lerp(lerp(s.albedo, float3(.72, .5, .08), m.y * .9), float3(.74, .72, .66), m.x * .92);
	}
	float pool = 0;
	[branch] if (Wet > .02 && s.gn.y > .9)
	{
		pool = Wet * smoothstep(.56, .62, fbm2(wp.xz * .13 + 3) + (a.r - .5) * .16 + Wet * .05);
		float2 k = wp.xz * 5 + Cam.w * float2(3, 2);
		s.gn = normalize(s.gn + float3(vnoise(k) - .5, 0, vnoise(k + 31.7) - .5) * .05 * pool);
		[branch] if (pool > .02) { float3 v = normalize(Cam.xyz - wp); s.emit += puddle(wp, s.gn, v) * (.1 + .75 * pow(1 - saturate(dot(s.gn, v)), 3)) * pool; }
	}
	s.albedo *= lerp(1, .55, Wet * .7);
	s.rough = lerp(lerp(s.rough, .42, Wet * .8), .03, pool);
	s.n = normalize(lerp(s.n, s.gn, pool));
	if (mark && Ground.w < 0) s.gn = float3(0, 1, 0);
	settle(s, wp, a.r);
}

void weather(inout Surf s, VsOut i)
{
	float high = i.wp.y + i.st.y, seed = i.st.x * 7;
	bool flat = abs(s.gn.y) > .6;
	float2 at = flat ? i.wp.xz / 38 : float2(dot(i.wp.xz, float2(-s.gn.z, s.gn.x)) / 26 + seed, -i.wp.y / 38);
	float4 a = SkinA.Sample(Wrap, float3(at, WEAR));
	float run = SkinN.Sample(Wrap, float3(at, WEAR)).x;
	float far = saturate(1.6 - length(fwidth(at)) * 200);
	s.albedo *= lerp(.8, 1.14, a.r) * lerp(.94, 1.05, i.st.x);
	if (flat) { s.albedo *= lerp(1, .7, Wet * .6); s.rough = lerp(s.rough, .4, Wet * .6 * saturate(s.gn.y)); if (i.ip.z < .3) settle(s, i.wp, a.r); return; }
	float soil = saturate(1.05 - high / (1.6 + a.r * 4.6)) * step(0, high + 1);
	float streak = smoothstep(.56, .86, run) * smoothstep(.3, .62, a.r) * .34;
	s.albedo = lerp(s.albedo, s.albedo * float3(.4, .35, .29), saturate(streak + soil * .72));
	s.albedo = lerp(s.albedo, s.albedo * .34, a.a * far * .7 * smoothstep(.5, .72, vnoise3(i.wp / 19 + 5)));
	s.rough = lerp(s.rough, .95, soil * .6);
}

float3 lamplight(float3 wp)
{
	float2 c = floor(wp.xz / 48), d = wp.xz - (c + .5) * 48;
	return float3(1, .68, .4) * (exp(-dot(d, d) / 230) * step(.3, hash12(c + 9.1)) * saturate((length(Cam.xyz - wp) - 60) / 60) * Cascade.w * 2);
}

float crease(float3 p) { return vnoise3(p * float3(2.4, 5.6, 2.4) + 1.7) * .6 + vnoise3(p * float3(6, 13, 6)) * .28 + vnoise3(p * 34) * .12; }
Surf surface(VsOut i, bool front)
{
	Surf s;
	bool stone = false; uint made = i.mat & 255;
	if (i.ip.x == LEAF && made != 255) { stone = made == 3; if (made != 2) i.ip.w = 0; i.ip.x = made == 1 ? BARK : stone ? STONE : 0; made = 255; }
	if (i.ip.x == CHAR) { made = 255; i.ip.z = 0; }
	float3 n = normalize(i.n) * (front || i.ip.x == LEAF ? 1 : -1);
	s.gn = n; s.n = n;
	s.albedo = i.c.rgb;
	s.rough = .62; s.metal = 0; s.ao = 1; s.coat = saturate(i.ip.z); s.sss = i.ip.w > 0 ? 1 : 0;
	s.emit = i.c.rgb * max(i.ip.y, 0);
	if (i.ip.z < -1.5)
	{
		float3 t = PeopleT.Sample(Wrap, float3(i.c.rg * 255 / 256, i.ip.x)).rgb;
		s.albedo = t * t * i.c.b; s.rough = .58; s.emit = 0; s.sss = 0;
		float3 p = (i.lp - 4) / 8;
		if (i.mat & 256)
		{
			float h = crease(p), e = .04;
			float3 g = float3(crease(p + float3(e, 0, 0)), crease(p + float3(0, e, 0)), crease(p + float3(0, 0, e))) - h;
			g = i.ax * g.x + i.ay * g.y + i.az * g.z;
			s.n = normalize(n - (g - n * dot(g, n)) * 5.5); s.rough = .8; s.albedo *= .62 + h * .72;
		}
	}
	else if (i.ip.x > .5)
	{
		float3 a = abs(i.ln);
		float2 uv; float3 t, b;
		if (a.y >= a.x && a.y >= a.z) { uv = i.lp.xz; t = i.ax; b = i.az; }
		else if (a.x > a.z) { uv = float2(-i.lp.z * sign(i.ln.x), -i.lp.y); t = -i.az * sign(i.ln.x); b = -i.ay; }
		else { uv = float2(i.lp.x * sign(i.ln.z), -i.lp.y); t = i.ax * sign(i.ln.z); b = -i.ay; }
		bool aged = i.st.x >= 0, street = i.ip.x == ROAD || i.ip.x == MARK, wall = abs(i.ip.x - FACADE - .5) < .6;
		if (wall) { float2 lot = floor((i.wp.xz - n.xz + 24) / 48); uv = uv / 4 + float2(1, 0) + floor(float2(hash12(lot), hash12(lot + 71)) * 4) * 2; }
		else if (street && a.y >= a.x) uv = i.wp.xz;
		else if (aged && i.ip.z >= 0) uv = float2(dot(i.wp, t), dot(i.wp, b));
		float3 q = float3(uv / 8, i.ip.x - 1);
		float4 al, rm; float3 nm;
		if (i.ip.z < 0) { al = PictureT.Sample(Wrap, float2((q.x + q.z) * .5, q.y)); rm = float4(.3, 0, .3, 1); nm = float3(0, 0, 1); }
		else { al = SkinA.Sample(Wrap, q); rm = SkinR.Sample(Wrap, q); nm = bumpAt(q); }
		if (wall) { if (a.y >= a.x && a.y >= a.z) { al = float4(.4, .39, .37, .9); rm = float4(.9, 0, 0, 1); nm = float3(0, 0, 1); } s.emit += float3(1, .66, .34) * rm.z * rm.z * lerp(.05, 1.3, Cascade.w); rm.z = 0; }
		s.albedo = stone ? i.c.rgb * dot(al.rgb, al.rgb) * 1.5 : lerp(i.c.rgb, al.rgb * al.rgb, al.a);
		if (i.ip.x == CHAR) s.albedo = al.rgb * al.rgb * lerp(.2, 1.1, saturate(dot(i.c.rgb, .6)));
		s.rough = rm.x; s.metal = rm.y;
		s.emit += al.rgb * al.rgb * (i.ip.z < 0 ? 1.1 : rm.z * 3.2);
		s.n = normalize(t * nm.x + b * nm.y + n * max(nm.z, .2));
		s.ao = lerp(.62, 1, rm.w);
		if (street) road(s, i.wp, i.ip.x == MARK, (i.mat & 512) && i.ip.x == ROAD && n.y > .8); else if (aged) weather(s, i);
		if ((i.mat & 512) && Cascade.w > .01 && n.y > .8) s.emit += s.albedo * lamplight(i.wp);
	}
	float3 q = i.lp;
	float fine = saturate(1.3 - length(fwidth(q)) * 55);
	if (made != 255)
	{
		uint kind = made >> 4;
		float r = (made & 15) / 15.0;
		float wear = vnoise3(q * 9) * .6 + vnoise3(q * 33) * .4;
		s.albedo *= .84 + .32 * wear;
		s.metal = kind == 1 || kind == 5 || kind == 8 ? 1 : 0;
		s.rough = clamp(r + (wear - .5) * .18, .05, 1);
		if (kind == 1) { float worn = smoothstep(.66, .82, vnoise3(q * float3(17, 17, 6)) * .7 + wear * .4) * fine; s.albedo = lerp(s.albedo, s.albedo * 1.7 + .02, worn); s.rough -= worn * .1; }
		else if (kind == 2)
		{
			float3 g = cos(q * 210) * fine;
			s.n = normalize(n + float3(g.x, g.y, g.z) * .34 - n * dot(g, n) * .34);
			s.albedo *= lerp(1, .72 + .28 * sin(q.x * 210) * sin(q.y * 210) * sin(q.z * 210), fine);
		}
		else if (kind == 3)
		{
			float bend = vnoise3(q * float3(5, 5, 1.1)) * 6;
			float ring = sin(q.y * 34 + q.x * 24 + bend) * .5 + .5;
			float fibre = vnoise3(q * float3(70, 70, 4));
			s.albedo *= lerp(.52, 1.3, ring * .55 + fibre * .45);
			s.rough = clamp(r + fibre * .2, .1, 1);
		}
		else if (kind == 4) s.emit = i.c.rgb * 5;
		else if (kind == 5) { float fibre = vnoise3(q * float3(150, 150, 5)); s.albedo *= .82 + .36 * fibre; s.rough = clamp(r + (fibre - .5) * .3, .08, 1); }
		else if (kind == 6)
		{
			float2 w = sin(float2(q.z + q.x, q.y) * 190) * fine;
			s.albedo *= .8 + .2 * w.x * w.y;
			s.n = normalize(n + float3(0, w.y, w.x) * .2);
		}
		else if (kind == 7 && s.coat > .75) { s.metal = 1; s.rough = .2 + wear * .12; s.albedo *= 3.2; }
	}
	return s;
}

float3 shelves(float2 at, float seed)
{
	float2 g = float2(at.x * 1.25, at.y * .62 + .5);
	float2 f = frac(g), id = floor(g);
	float k = hash12(id + seed * 91), kind = frac(hash12(float2(id.y * 3.1, seed * 57)) * 7.7), top = .4 + k * .42;
	float3 wood = float3(.2, .14, .09), c = wood * (.55 + .5 * f.y) * (1 - .55 * smoothstep(.7, 1, f.y));
	if (f.y < .08 || at.y > 2.4) return wood * 1.9;
	float3 tint = lerp(.16 + .42 * (.5 + .5 * cos(6.283 * (k * 1.7 + float3(0, .3, .62)))), float3(.5, .46, .38), step(.66, frac(k * 9.1)) * .8);
	float x = f.x - .48, y = f.y - .08;
	if (kind < .3)
	{
		float b = floor(f.x * 6), bk = hash12(id * 7 + b + seed * 13), u = frac(f.x * 6) - .5;
		float tall = .42 + bk * .36;
		if (y < tall && bk > .1) c = (.1 + .4 * (.5 + .5 * cos(6.283 * (bk * 3 + float3(0, .22, .5))))) * (1.15 - 1.9 * u * u) * (abs(y / tall - .78) < .05 || abs(y / tall - .2) < .025 ? 1.9 : 1);
	}
	else if (kind < .72)
	{
		float r = kind < .52 ? .2 + frac(k * 5) * .1 : .15, neck = top * (kind < .52 ? .86 : .6);
		x = kind < .52 ? x : frac(f.x * 2 + .02) * .5 - .25;
		float w = y > neck ? (kind < .52 ? r * .86 : r * .4) : r;
		float e = abs(x) / w;
		if (y < top && e < 1) c = (y > neck ? (kind < .52 ? float3(.34, .32, .28) : tint * .6) : y / neck > .24 && y / neck < .66 ? lerp(float3(.62, .58, .48), tint, step(.5, frac(k * 31)) * .5) : tint) * (1.05 - .75 * e * e + .5 * smoothstep(.12, 0, abs(x / w + .4)));
	}
	else
	{
		float w = .24 + frac(k * 7) * .16;
		if (y < top && abs(x) < w)
		{
			float2 q = float2(x / w, y / top * 2 - 1);
			c = tint * (q.x > .62 ? .55 : 1);
			if (abs(q.y) < .42 && q.x < .5 && q.x > -.86) c = lerp(float3(.66, .62, .52), tint * .5, step(.5, frac(q.y * 3.2)) * step(abs(q.x + .2), .45));
		}
	}
	return c * (.7 + .3 * smoothstep(0, .16, y));
}

void room(inout Surf s, VsOut i, float3 v, bool lamp)
{
	float3 a = abs(i.ln);
	if (a.z < .9) return;
	if (i.ln.z < 0)
	{
		float3 sky = skyAll(normalize(float3(-v.x, max(-v.y, .02), -v.z))) * SkyTop.w * lerp(.85, .5, saturate(v.y * 3));
		float3 hit = i.wp - v * (46 / max(dot(v, s.gn), .04)), face = normalize(i.ax);
		float along = dot(hit, face), lot = floor(along / 52), k = hash12(float2(lot, round(dot(i.wp, s.gn) / 48)) * 3.1 + 5), k2 = frac(k * 23.7);
		float2 q = float2(frac(along / 52) * 52, hit.y - Cam.y + 5), g = float2(q.x / 6.5, q.y / 10), id = floor(g);
		float roof = 16 + floor(k2 * 5) * 10, soft = max(length(fwidth(q)) * .7, .02);
		float3 wall = lerp(lerp(float3(.4, .2, .13), float3(.55, .5, .42), step(.36, k)), float3(.34, .35, .37), step(.72, k)) * (.86 + .28 * vnoise(q * float2(.4, .9) + k * 50));
		float2 w = abs(frac(g) - float2(.5, .54)) * float2(6.5, 10) - float2(1.55, 2.4);
		float pane = saturate(.5 - max(w.x, w.y) / soft), sill = saturate(.5 - max(abs(w.x + 1.55) - 1.9, abs(frac(g.y) * 10 - 2.7) - .28) / soft);
		float lit = step(frac(hash12(id + lot * 7.7) * 13.1), .4) * Cascade.w;
		float3 day = lerp(SkyHor.rgb, SkyTop.rgb, .4) * SkyTop.w * .42 + SunCol.rgb * Sun.w * saturate(dot(s.gn, Sun.xyz)) * .3;
		float3 c = lerp(lerp(wall, .6, sill * .7) * day, lerp(SkyHor.rgb * SkyTop.w * .16, float3(1.5, 1.02, .58) * .9, lit), pane);
		c = lerp(c, SkyHor.rgb * SkyTop.w, .1);
		s.emit = lerp(sky, c * .9, saturate((roof - q.y) / soft + .5) * step(.035, k));
		s.albedo = 0; s.rough = .1; s.metal = 0; s.n = s.gn; s.coat = 0;
		return;
	}
	float3 T = normalize(i.ax), U = normalize(i.ay);
	float2 at = i.lp.xy;
	float2 cell = float2(round(at.x / 8), round(at.y / 10));
	float seed = hash12(float2(i.st.x * 977, i.st.x * 353) + cell * 7.3);
	float s2 = frac(seed * 17.31), s3 = frac(seed * 53.7);
	lamp = lamp || frac(seed * 91.7) < .34 * Cascade.w;
	float2 p = at - cell * float2(8, 10);
	float3 d = float3(dot(-v, T), dot(-v, U), max(dot(v, s.gn), .02));
	float3 inv = 1 / (abs(d) + 1e-4);
	float deep = 6 + s2 * 4;
	float tx = (4 - p.x * sign(d.x)) * inv.x, ty = (5 - p.y * sign(d.y)) * inv.y, tz = deep * inv.z;
	float t = min(tx, min(ty, tz));
	float3 h = float3(p, 0) + float3(d.xy, abs(d.z)) * t;
	float3 paint = lerp(lerp(float3(.62, .56, .46), float3(.42, .5, .46), step(.4, s2)), float3(.5, .4, .34), step(.72, s2));
	float3 c = paint;
	if (t != ty) c *= (h.y < -4.3 ? 1.5 : h.y < -1.6 ? .78 : h.y < -1.4 ? 1.4 : 1) * (.94 + .06 * step(.5, frac((t == tx ? h.z : h.x) * 1.6)));
	if (t == ty) c = d.y > 0 ? .68 : float3(.26, .17, .1) * (.8 + .2 * step(.5, frac(h.x * .9)));
	else if (t == tz)
	{
		if (s3 < .4)
		{
			if (h.y < 2.56) c = shelves(h.xy, seed);
		}
		else
		{
			float2 q = abs(h.xy - float2((s2 - .5) * 3, .8)) - float2(1.1, .8);
			float e = max(q.x, q.y);
			if (e < 0) c = e > -.14 ? float3(.12, .08, .05) : .25 + .4 * vnoise(h.xy * 1.7 + seed * 40);
			if (h.y < -1.9 && abs(h.x + (s2 - .5) * 2) < 2.2) c = float3(.24, .15, .09) * (frac(h.x * .7) < .06 ? .5 : 1);
		}
	}
	float zt = (deep * .5) * inv.z;
	if (zt < t)
	{
		float2 q = p + d.xy * zt;
		float bx = (s3 - .5) * 3;
		if (q.y < -2.2 && q.y > -2.6 && abs(q.x - bx) < 2) { c = float3(.36, .22, .12); t = zt; }
		else if (q.y < -2.6 && abs(abs(q.x - bx) - 1.7) < .16) { c = float3(.2, .12, .07); t = zt; }
		else if (s2 > .5)
		{
			float2 e = q - float2(bx + .8, -1.35);
			float leaf = vnoise(float2(atan2(e.y, e.x) * 5 + seed * 40, length(e) * 3)) ;
			if (length(e) < .34 + leaf * .5) { c = lerp(float3(.05, .13, .04), float3(.17, .36, .1), leaf * saturate(.5 + e.y)); t = zt; }
			else if (e.y < -.3 && e.y > -.86 && abs(e.x) < .3 + .16 * (e.y + .3)) { c = float3(.44, .2, .11) * (1.1 - 1.6 * e.x * e.x) * (e.y > -.42 ? 1.25 : 1); t = zt; }
		}
	}
	float z = abs(d.z) * t;
	float3 day = (lerp(SkyHor.rgb, SkyTop.rgb, .4) * SkyTop.w * .5 + SunCol.rgb * Sun.w * saturate(Sun.y) * .06) * exp(-z * .19);
	float3 bulb = lamp ? float3(1.5, 1.02, .58) * (1.25 - .07 * length(h - float3(0, 4.4, deep * .5))) : 0;
	c *= day + bulb;
	if (lamp && t == ty && d.y > 0 && length(h.xz - float2(0, deep * .5)) < .8) c = float3(4.5, 3.4, 2.1);
	float hang = 4 - (.7 + s3 * 1.1) - .12 * sin(p.y * .9 + seed * 9);
	if (s2 < .55 && abs(p.x + d.x * .3 * inv.z) > hang)
	{
		float fold = .72 + .28 * sin((p.x + d.x * .3 * inv.z) * 11);
		c = lerp(float3(.55, .5, .42), float3(.45, .16, .13), step(.5, s3)) * fold * (day * 1.5 + bulb * .55);
	}
	float far = saturate(2.2 - length(fwidth(at)) * 3);
	s.emit = lerp((day * .4 + bulb * .6) * paint, c, far) * 1.05;
	s.albedo = 0; s.rough = .07; s.metal = 0; s.n = s.gn; s.ao = 1;
}

float4 psMain(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
	Surf s = surface(i, front);
	float3 v = normalize(Cam.xyz - i.wp);
	if (i.ip.z > 1.5) room(s, i, v, i.ip.z > 2.5);
	float2 suv = i.pos.xy * Screen.zw;
	if (Clip.y == 0) s.ao *= AoT.SampleLevel(Edge, suv, 0);
	float3 c = shade(s, i.wp, v, i.pos.xy);
	if (i.mat & 256) c += lit(s, v, normalize(v + float3(0, .9, 0)), lerp(SkyHor.rgb, SkyTop.rgb, .4) * SkyTop.w * 1.5, 1);
	return float4(fogged(c, i.wp), 1);
}

float4 psGlass(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
	Surf s = surface(i, front);
	float3 v = normalize(Cam.xyz - i.wp);
	s.rough = i.ip.x > .5 ? s.rough : .06;
	float3 c = shade(s, i.wp, v, i.pos.xy);
	float fr = .06 + .94 * pow(1 - saturate(abs(dot(s.n, v))), 5);
	float a = saturate(i.c.a + fr * .8);
	return float4(fogged(c, i.wp) * a, a);
}

float4 psMirror(VsOut i) : SV_Target
{
	float3 v = normalize(Cam.xyz - i.wp);
	float t = Cam.w;
	float2 w = float2(vnoise(i.wp.xz * 1.1 + t * .7) - .5, vnoise(i.wp.zx * 1.3 - t * .6) - .5) + float2(vnoise(i.wp.xz * 3.1 - t) - .5, vnoise(i.wp.zx * 3.3 + t) - .5) * .4;
	bool still = i.ip.z > .5;
	if (still) w = float2(vnoise(i.wp.xz * .9) - .5, vnoise(i.wp.zx * 1.1) - .5) * .12;
	float3 n = normalize(float3(w.x * .05, 1, w.y * .05));
	float fr = still ? .16 + .5 * pow(1 - saturate(dot(n, v)), 3) : .1 + .9 * pow(1 - saturate(dot(n, v)), 4);
	float2 suv = i.pos.xy * Screen.zw;
	suv.x = suv.x;
	float3 r = Clip.z > .5 ? ReflT.SampleLevel(Edge, float2(suv.x, suv.y) + w * .02, 0).rgb : skyAll(reflect(-v, n));
	Surf s; s.albedo = i.c.rgb; s.n = n; s.gn = float3(0, 1, 0); s.emit = 0; s.rough = .08; s.metal = 0; s.coat = 0; s.ao = 1; s.sss = 0;
	float3 c = shade(s, i.wp, v, i.pos.xy) * .7;
	return float4(fogged(lerp(c, r, fr), i.wp), 1);
}

struct ShOut { float4 pos : SV_Position; };
ShOut vsShadow(VsIn i)
{
	ShOut o;
	float4 p = float4(i.p, 1);
	float3 wp = float3(dot(i.r0, p), dot(i.r1, p), dot(i.r2, p));
	if (i.ip.w > 0) wp += sway(float3(i.r0.w, i.r1.w, i.r2.w), max(i.p.y * i.is.y, 0), i.ip.w);
	o.pos = mul(VP, float4(wp, 1));
	return o;
}

struct TIn { float3 p : POSITION; float3 n : NORMAL; float4 a : T0; float4 b : T1; };
struct TOut { float4 pos : SV_Position; float3 wp : W; float3 n : N; float4 a : A; float4 b : B; float clip : SV_ClipDistance0; };
TOut vsTerrain(TIn i)
{
	TOut o;
	o.wp = i.p; o.n = i.n; o.a = i.a; o.b = i.b;
	o.pos = mul(VP, float4(i.p, 1));
	o.clip = Clip.y == 0 ? 1 : (i.p.y - Clip.x) * Clip.y;
	return o;
}
ShOut vsTerrainShadow(TIn i) { ShOut o; o.pos = mul(VP, float4(i.p, 1)); return o; }

static const float3 GroundCol[8] = { float3(.125, .2, .055), float3(.66, .5, .28), float3(.07, .16, .05), float3(.82, .86, .92), float3(.16, .17, .09), float3(.44, .37, .16), float3(.27, .265, .26), float3(.045, .038, .034) };

float4 psTerrain(TOut i) : SV_Target
{
	float w[8] = { i.a.x, i.a.y, i.a.z, i.a.w, i.b.x, i.b.y, i.b.z, i.b.w };
	float3 n = normalize(i.n);
	float3 a = abs(n);
	bool side = a.y < .72;
	float2 uv = !side ? i.wp.xz : a.x > a.z ? i.wp.zy : i.wp.xy;
	float macro = fbm2(i.wp.xz * .021), micro = fbm2(i.wp.xz * .17 + 9);
	float wide = saturate(length(Cam.xyz - i.wp) / 110 - .12) * .85;
	float bald = smoothstep(.56, .7, micro * .5 + macro * .5 + .06) * (1 - smoothstep(.8, .95, w[0] + w[2]) * .3);
	float steep = smoothstep(.85, .7, n.y + (micro - .5) * .3), thin = smoothstep(.54, .68, macro * .55 + micro * .45);
	w[6] += w[3] * steep * .9; w[4] += w[3] * thin * .5; w[3] *= 1 - max(steep * .9, thin * .6);
	w[5] += w[1] * thin * .55; w[6] += w[1] * steep * .4; w[1] *= 1 - max(steep * .5, thin * .5);
	w[4] += (w[0] + w[2]) * bald; w[0] *= 1 - bald * .8; w[2] *= 1 - bald * .6;
	float3 tint = lerp(float3(1.14, 1.02, .78), float3(.84, .98, 1), smoothstep(.3, .7, vnoise(i.wp.xz * .011 + 40)));
	float3 al = 0, nm = 0; float ro = 0, tot = 0, ao = 0, low = 0;
	[unroll] for (int k = 0; k < 8; k++)
	{
		[branch] if (w[k] > .02)
		{
			float3 q = float3(uv / 11, Vol.w + k);
			float4 t = lerp(SkinA.Sample(Wrap, q), SkinA.Sample(Wrap, float3(float2(uv.y * .97 + uv.x * .26, uv.x * .97 - uv.y * .26) / 47, q.z)), wide);
			float4 r = SkinR.Sample(Wrap, q);
			float ww = w[k] * (.25 + r.w * 1.4);
			ww *= ww;
			al += lerp(GroundCol[k], t.rgb * t.rgb, t.a) * lerp(.72, 1.28, macro) * lerp(.82, 1.18, micro) * (k == 3 ? 1 : k == 1 ? float3(1.05, .98, tint.z * .9 + .08) : tint) * ww;
			nm += bumpAt(q) * ww;
			ro += r.x * ww; ao += lerp(.6, 1, r.w) * ww; tot += ww;
			if (k == 7) low = smoothstep(.42, .16, r.w);
		}
	}
	tot = max(tot, .0001);
	al /= tot; nm /= tot;
	Surf s;
	s.albedo = al; s.gn = n;
	float3 t = side ? (a.x > a.z ? float3(0, 0, 1) : float3(1, 0, 0)) : float3(1, 0, 0);
	float3 b = side ? float3(0, 1, 0) : float3(0, 0, 1);
	s.n = normalize(n * max(nm.z, .3) + t * nm.x + b * nm.y);
	s.rough = ro / tot; s.metal = 0; s.emit = 0; s.coat = 0; s.sss = 0; s.ao = ao / tot;
	float soak = smoothstep(1.15, .5, i.wp.y + (micro - .5) * .9 + (macro - .5) * .8) * saturate(n.y * 3 - 2);
	s.albedo *= lerp(1, .55, soak); s.rough = lerp(s.rough, .3, soak); s.n = normalize(lerp(s.n, n, soak * .6));
	s.emit = lerp(float3(.7, .06, .01), float3(1.6, .5, .1), low) * low * low * w[7] * pow(saturate(micro * 1.9 - .98), 2) * 3.4 * saturate(sin(Cam.w * 1.7 + i.wp.x * 1.3 + i.wp.z * 1.7) * .35 + .65);
	if (Clip.y == 0) s.ao *= AoT.SampleLevel(Edge, i.pos.xy * Screen.zw, 0);
	return float4(fogged(shade(s, i.wp, normalize(Cam.xyz - i.wp), i.pos.xy), i.wp), 1);
}

struct GOut { float4 pos : SV_Position; float3 wp : W; float3 n : N; float3 c : C; float clip : SV_ClipDistance0; };
GOut vsGrass(uint id : SV_VertexID, float4 q : G0, float4 k : G1)
{
	GOut o;
	float t = id / 2 / 3.0;
	float s = (id & 1) ? 1 : -1;
	if (id == 6) { t = 1; s = 0; }
	float ang = k.x * 6.283;
	float3 side = float3(cos(ang), 0, sin(ang));
	float3 lean = float3(-side.z, 0, side.x) * (k.y * .9 + .15);
	float dist = length(q.xyz - Cam.xyz);
	float grow = saturate((Vol.x - dist) / 18);
	float h = q.w * grow;
	float gust = sin(Cam.w * 1.8 + q.x * .13 + q.z * .1) * .5 + sin(Cam.w * 4.3 + q.x * .5 + k.y * 6) * .2 + .25;
	float3 bend = (lean + Wind.xyz * gust * .13) * t * t * h * .75;
	float3 wp = q.xyz + float3(0, t * h, 0) + bend + side * s * (.075 + dist * .0011) * (1 - t * .85);
	float3 toS = wp - Cam.xyz;
	o.wp = wp;
	o.n = normalize(float3(lean.x * .4, 1, lean.z * .4) + side * s * .35);
	float3 base = lerp(float3(.055, .1, .022), float3(.26, .36, .09), t);
	float3 dry = lerp(float3(.2, .15, .06), float3(.66, .53, .24), t);
	o.c = lerp(base, dry, k.z) * (.75 + k.w * .5) * lerp(float3(1.14, 1.02, .78), float3(.84, .98, 1), smoothstep(.3, .7, vnoise(q.xz * .011 + 40)));
	o.pos = mul(VP, float4(wp, 1));
	o.clip = Clip.y == 0 ? 1 : (wp.y - Clip.x) * Clip.y;
	return o;
}
float4 psGrass(GOut i) : SV_Target
{
	Surf s;
	s.albedo = i.c; s.n = normalize(i.n); s.gn = float3(0, 1, 0); s.emit = 0; s.rough = .75; s.metal = 0; s.coat = 0; s.sss = 1; s.ao = 1;
	return float4(fogged(shade(s, i.wp, normalize(Cam.xyz - i.wp), i.pos.xy), i.wp), 1);
}

struct FS { float4 pos : SV_Position; float2 uv : U; };
FS vsFull(uint id : SV_VertexID)
{
	FS o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}

float4 psSkyNow(FS i) : SV_Target
{
	float a = i.uv.x * 2 * PI, t = i.uv.y * PI / 2;
	float3 q = float3(sin(t) * cos(a), cos(t), sin(t) * sin(a));
	return float4(skyPhoto(float3(-q.x * SkyR.x + q.z * SkyR.z, q.y, -q.x * SkyR.z - q.z * SkyR.x)), 1);
}

float3 worldAt(float2 uv, float z)
{
	float4 h = mul(InvVP, float4(uv * float2(2, -2) + float2(-1, 1), z, 1));
	return h.xyz / h.w;
}

float4 psSky(FS i) : SV_Target
{
	float3 d = normalize(worldAt(i.uv, .0001) - Cam.xyz);
	float3 c = lerp(skyPhoto(d), Ground.rgb * SkyT.w, saturate(-d.y * 5));
	float s = saturate(dot(d, Sun.xyz));
	float disc = smoothstep(.99965, .99985, s), moon = smoothstep(.6, 1, Cascade.w) * step(Sun.w, 1.6);
	if (disc > 0 && moon > 0) { float3 e = normalize(cross(Sun.xyz, float3(0, 1, 0))), u = cross(e, Sun.xyz); float2 m = float2(dot(d, e), dot(d, u)) * 58; disc *= lerp(1, .05 + .05 * smoothstep(.35, .62, fbm2(m * 2.2 + 9)), moon); }
	c += SunCol.rgb * (disc * 60 + pow(s, 900) * 1.6 + (pow(s, 90) * .3 + pow(s, 12) * .06) * (1 - SkyA.z)) * SkyB.w;
	float3 far = lerp(sky(normalize(float3(d.x, max(d.y, .03), d.z)), 4), FogCol.rgb + SunCol.rgb * pow(s, 8) * FogCol.w, max(SkyB.z, .35));
	c = lerp(c, far, saturate(1 - abs(d.y) * 12) * Fog.w);
	return float4(c, 1);
}

struct WOut { float4 pos : SV_Position; float3 wp : W; };
WOut vsWater(uint id : SV_VertexID)
{
	WOut o;
	float2 q = float2(id & 1, id >> 1) * 2 - 1;
	o.wp = float3(Cam.x + q.x * 60000, 0, Cam.z + q.y * 60000);
	o.pos = mul(VP, float4(o.wp, 1));
	return o;
}
float3 waves(float2 p, float t, float px, out float lost)
{
	float2 g = 0, w = normalize(Wind.xz + .001);
	float f = .05, a = .92, h = 0, at = .4;
	lost = 0;
	[unroll] for (int k = 0; k < 10; k++)
	{
		float2 q = float2(cos(at), sin(at)), d = float2(w.x * q.x - w.y * q.y, w.x * q.y + w.y * q.x);
		float ph = dot(d, p) * f + t * sqrt(9.8 * f) + at * 3, e = exp(sin(ph) - 1), c = e * cos(ph), slope = f * a;
		float seen = saturate(6.28 / (f * px) * .22 - .45);
		g += d * c * slope * seen; h += (e - .47) * a * seen; lost += slope * slope * (1 - seen) * .16;
		p += d * c * a * .5;
		f *= 1.58; a *= .66; at = -at * 1.21 - sign(at) * .37;
	}
	return float3(g, h);
}
float4 psWater(WOut i) : SV_Target
{
	float t = Cam.w;
	float2 suv = i.pos.xy * Screen.zw;
	float3 behind = worldAt(suv, DepthT.SampleLevel(Edge, suv, 0)), v = normalize(Cam.xyz - worldAt(suv, .5));
	i.wp = float3(Cam.x - v.x * Cam.y / v.y, 0, Cam.z - v.z * Cam.y / v.y);
	float2 p = i.wp.xz;
	float depth = max(i.wp.y - behind.y, 0), lost;
	float3 w = waves(p, t, length(fwidth(p)) + .001, lost);
	float calm = lerp(.35, 1, saturate(depth / 9)), rough = sqrt(lost + .0012) * calm;
	float3 n = normalize(float3(-w.x * calm, 1, -w.y * calm));
	float fr = .02 + .98 * pow(1 - saturate(dot(n, v)), 5 * exp(-2.69 * rough)) / (1 + 22.7 * pow(rough, 1.5));
	float3 r = reflect(-v, n);
	r = normalize(float3(r.x, abs(r.y) + rough * .6 + .01, r.z));
	float3 refl = Clip.z > .5 && Clip.w == 0 ? ReflT.SampleLevel(Edge, suv + n.xz * .12, 0).rgb : skyAll(r);
	float day = SkyTop.w * dot(SkyTop.rgb + SkyHor.rgb, float3(.3, .59, .11)) * 1.4 + saturate(Sun.y) * dot(SunCol.rgb, .33) * Sun.w * .24;
	day *= saturate(day * .85 + .1);
	float3 deep = lerp(float3(.03, .17, .18), float3(.006, .05, .085), saturate(depth / 22)) * day;
	deep += float3(.0, .085, .075) * day * saturate(w.z * .55 + .1) * (.35 + .65 * pow(saturate(dot(-v.xz, Sun.xz) * .5 + .5), 2));
	float vh, sp = ggx(n, v, Sun.xyz, .1 + rough * 1.6, vh);
	float3 c = lerp(deep, refl, fr) + SunCol.rgb * Sun.w * sp * .05 * saturate(dot(n, Sun.xyz));
	float torn = fbm2(p * .55 + t * .1), fine = fbm2(p * 1.9 - t * .16);
	float line1 = smoothstep(.62, 1, sin(depth * 2.1 + t * .85 + torn * 5)) * smoothstep(3.6, .5, depth), edge = smoothstep(.75, 0, depth + sin(t * .85 + torn * 5) * .22);
	float foam = saturate(line1 * smoothstep(.4, .62, fine) + edge * smoothstep(.3, .55, fine));
	foam = max(foam, smoothstep(1.15, 1.75, w.z) * smoothstep(.5, .66, fine) * saturate(depth / 8 - .5) * saturate(length(Wind.xz) - .5));
	c = lerp(c, float3(.85, .9, .92) * day * .95, foam * .9);
	float al = saturate(depth / 5 + .22 + fr + foam) * smoothstep(.02, .3, depth - (fbm2(p * .9 + t * .06) - .3) * .55);
	return float4(fogged(c, i.wp) * al, al);
}

struct PIn { float4 p : P0; float4 c : P1; float4 ax : P2; float4 k : P3; };
struct POut { float4 pos : SV_Position; float2 uv : U; float4 c : C; float3 wp : W; nointerpolation float4 k : K; float2 q : Q; float sh : SH; };
POut vsPart(PIn i, uint id : SV_VertexID)
{
	POut o;
	float2 q = float2(id & 1, id >> 1) * 2 - 1;
	float3 f = normalize(i.p.xyz - Cam.xyz);
	float3 wp;
	if (dot(i.ax.xyz, i.ax.xyz) > 0)
	{
		float3 s = normalize(cross(i.ax.xyz, f));
		wp = i.p.xyz + i.ax.xyz * q.y * .5 + s * q.x * i.p.w * .5;
	}
	else
	{
		float3 r = normalize(cross(f, float3(0, 1, 0))), u = cross(r, f);
		float a = i.ax.w;
		float2 z = float2(q.x * cos(a) - q.y * sin(a), q.x * sin(a) + q.y * cos(a));
		wp = i.p.xyz + (r * z.x + u * z.y) * i.p.w * .5;
	}
	o.q = q;
	o.wp = wp; o.c = i.c; o.k = i.k;
	o.uv = (q * float2(.5, -.5) + .5 + float2(floor(i.k.x), 0)) * float2(.125, 1);
	o.pos = mul(VP, float4(wp, 1));
	o.sh = 1;
	float d = length(wp - Cam.xyz);
	if (i.k.z >= 1 && d < Cascade.z)
	{
		int c = d < Cascade.x ? 0 : d < Cascade.y ? 1 : 2;
		float4 s = mul(ShadowVP[c], float4(wp, 1));
		o.sh = 0;
		for (int k = 0; k < 4; k++) o.sh += ShadowT.SampleCmpLevelZero(Cmp, float3(s.xy * float2(.5, -.5) + .5 + float2(k & 1, k >> 1) * .003 - .0015, c), s.z - .0006) * .25;
	}
	return o;
}
float4 psPart(POut i) : SV_Target
{
	float4 t = Tex0.Sample(Edge, i.uv);
	float2 suv = i.pos.xy * Screen.zw;
	float3 b = worldAt(suv, DepthT.SampleLevel(Edge, suv, 0));
	float gap = length(b - Cam.xyz) - length(i.wp - Cam.xyz);
	float soft = i.k.w > 0 ? saturate(gap / i.k.w) : saturate(gap * 20);
	float3 c = i.c.rgb;
	float2 bump = 0;
	float age = frac(i.k.x), seed = frac(i.k.z);
	int kind = (int)i.k.x;
	if (kind < 2)
	{
		float2 s = i.q * (kind ? float2(2.1, 1.5) : 1.7) + seed * 61;
		s.y -= age * (kind ? 2.4 : .7);
		float big = vnoise(s), mid = vnoise(s * 2.3 + 4.7);
		float n = big * .56 + mid * .3 + vnoise(s * 5.1 + 9.2) * .14;
		float edge = kind ? age * .86 - .24 : age * .72 - .24;
		t.a *= smoothstep(edge, edge + (kind ? .3 : .42), n + t.a * .26 - .06);
		if (kind)
		{
			float heat = saturate(t.a * 1.35 * (1.2 - age) + (n - .5) * .9);
			c *= lerp(.22, 1.75, heat * heat) * lerp(float3(1.1, .5, .3), float3(1, 1.12, 1.3), heat);
		}
		else
		{
			bump = float2(vnoise(s * 2.3 + float2(5.1, 4.7)) - mid, vnoise(s * 2.3 + float2(4.7, 5.1)) - mid) * 2.6;
			c *= .72 + n * .56;
		}
	}
	float a = t.a * i.c.a * soft * saturate((length(i.wp - Cam.xyz) - .6) / 2);
	if (i.k.z >= 1)
	{
		float3 v = normalize(Cam.xyz - i.wp);
		float3 r = normalize(cross(v, float3(0, 1, 0)));
		float3 n = normalize(r * -(i.q.x + bump.x) + float3(0, 1, 0) * (i.q.y + bump.y) + v * .8);
		float wrap = saturate(dot(n, Sun.xyz) * .5 + .5);
		float back = pow(saturate(dot(-v, Sun.xyz)), 5) * (1 - t.a) * 1.5;
		c *= t.rgb * (SunCol.rgb * Sun.w * i.sh * (wrap * wrap * .3 + back * .3) + lerp(SkyHor.rgb, SkyTop.rgb, .4) * SkyTop.w * 1.1);
		[loop] for (int j = 0; j < min((int)Wind.w, 8); j++)
		{
			float3 to = Lights[j].a.xyz - i.wp;
			float d2 = dot(to, to), rr = Lights[j].a.w;
			float3 tl = to / sqrt(d2 + .01);
			float at = saturate(1 - d2 / (rr * rr)) / (1 + d2 * .05);
			if (Lights[j].b.w > .5) at *= smoothstep(Lights[j].c.w, lerp(Lights[j].c.w, 1, .5), dot(-tl, Lights[j].c.xyz));
			c += i.c.rgb * Lights[j].b.rgb * at * (.09 + .11 * saturate(dot(n, tl)));
		}
	}
	else c *= t.rgb;
	c = lerp(c, fogged(c, i.wp), i.k.y < .5 ? 1 : .3);
	return float4(c * a, a * (1 - i.k.y));
}

float psAO(FS i) : SV_Target
{
	float z = DepthT.SampleLevel(Edge, i.uv, 0);
	if (z <= 0) return 1;
	float3 p = worldAt(i.uv, z);
	float2 e = Screen.zw * 2;
	float3 px = worldAt(i.uv + float2(e.x, 0), DepthT.SampleLevel(Edge, i.uv + float2(e.x, 0), 0)) - p, mx = p - worldAt(i.uv - float2(e.x, 0), DepthT.SampleLevel(Edge, i.uv - float2(e.x, 0), 0));
	float3 py = worldAt(i.uv + float2(0, e.y), DepthT.SampleLevel(Edge, i.uv + float2(0, e.y), 0)) - p, my = p - worldAt(i.uv - float2(0, e.y), DepthT.SampleLevel(Edge, i.uv - float2(0, e.y), 0));
	float3 dx = dot(px, px) < dot(mx, mx) ? px : mx, dy = dot(py, py) < dot(my, my) ? py : my;
	float3 n = normalize(cross(dy, dx));
	float d = length(p - Cam.xyz);
	if (dot(n, Cam.xyz - p) < 0) n = -n;
	float rot = hash12(i.pos.xy) * 6.283;
	float occ = 0;
	[unroll] for (int k = 0; k < 14; k++)
	{
		float a = rot + k * 2.4, r = (k + .5) / 14;
		float rad = r * 2.6;
		float2 uv = i.uv + float2(cos(a), sin(a) * Screen.x / Screen.y) * rad * .62 / d;
		float3 q = worldAt(uv, DepthT.SampleLevel(Edge, uv, 0)) - p;
		float l = length(q);
		occ += saturate(dot(n, q) / max(l, .01) - .09 - d * .0004) * saturate(1.4 - l / 2.8);
	}
	return pow(saturate(1 - occ / 14 * 2.1), 1.35);
}
float psAOBlur(FS i) : SV_Target
{
	float2 e = Screen.zw * 2;
	float zc = DepthT.SampleLevel(Edge, i.uv, 0);
	float s = 0, w = 0;
	[unroll] for (int x = -2; x <= 1; x++) [unroll] for (int y = -2; y <= 1; y++)
	{
		float2 uv = i.uv + (float2(x, y) + .5) * e;
		float z = DepthT.SampleLevel(Edge, uv, 0);
		float k = saturate(1 - abs(z - zc) / max(zc, 1e-6) * 14) + .001;
		s += Tex0.SampleLevel(Edge, uv, 0).r * k; w += k;
	}
	return s / w;
}

float4 psVolume(FS i) : SV_Target
{
	float z = DepthT.SampleLevel(Edge, i.uv, 0);
	float3 e = worldAt(i.uv, max(z, .00004));
	float3 dir = e - Cam.xyz;
	float len = min(length(dir), 420);
	dir = normalize(dir);
	const int N = 40;
	float j = hash12(i.pos.xy + frac(Cam.w) * 61);
	float g = dot(dir, Sun.xyz);
	float phase = .05 + .16 * pow(saturate(g * .5 + .5), 4) + .5 * pow(saturate(g), 22);
	float3 acc = 0; float trans = 1;
	float prev = 0;
	[loop] for (int k = 0; k < N; k++)
	{
		float u = (k + j) / N;
		float t = len * u * u;
		float dt = t - prev; prev = t;
		float3 p = Cam.xyz + dir * t;
		float den = Fog.z * 2.6 * exp(-max(p.y, 0) * Fog.y * 1.6) * (.55 + .9 * vnoise3(p * .035 + float3(Cam.w * .12, 0, Cam.w * .07)));
		float3 q = p - Cam.xyz;
		float d = length(q);
		int c = d < Cascade.x ? 0 : d < Cascade.y ? 1 : 2;
		float4 sp = mul(ShadowVP[c], float4(p, 1));
		float sh = ShadowT.SampleCmpLevelZero(Cmp, float3(sp.xy * float2(.5, -.5) + .5, c), sp.z - .0006);
		float3 li = SunCol.rgb * Sun.w * phase * sh * Vol.y;
		float3 glow = 0;
		[loop] for (int m = 0; m < min((int)Wind.w, 10); m++)
		{
			float3 to = Lights[m].a.xyz - p;
			float d2 = dot(to, to), r = Lights[m].a.w;
			if (d2 > r * r) continue;
			float at = saturate(1 - d2 / (r * r));
			at = at * at / (1 + d2 * .03);
			if (Lights[m].b.w > .5) at *= smoothstep(Lights[m].c.w, lerp(Lights[m].c.w, 1, .5), dot(-normalize(to), Lights[m].c.xyz)) * 3;
			li += Lights[m].b.rgb * at * .09;
		}
		float extra = 0;
		[loop] for (int v = 0; v < (int)Vol.z; v++)
		{
			float3 to = (p - VolA[v].xyz) / VolA[v].w;
			float d2 = dot(to, to);
			if (d2 > 1) continue;
			float f = (1 - d2) * (1 - d2) * smoothstep(.25, .8, vnoise3(p * (2.6 / VolA[v].w) * 1.6 - float3(0, Cam.w * 1.4, 0)) + (1 - d2) * .4);
			glow += VolB[v].rgb * f;
			extra += VolB[v].w * f;
		}
		acc += trans * ((li * den) + glow) * dt;
		trans *= exp(-(den * .35 + extra) * dt);
	}
	return float4(acc, trans);
}
float4 psVolumeUp(FS i) : SV_Target
{
	float2 e = Screen.zw * 4;
	float zc = DepthT.SampleLevel(Edge, i.uv, 0);
	float4 s = 0; float w = 0;
	[unroll] for (int x = -2; x <= 2; x++) [unroll] for (int y = -2; y <= 2; y++)
	{
		float2 uv = i.uv + float2(x, y) * e * .8;
		float z = DepthT.SampleLevel(Edge, uv, 0);
		float k = exp(-(x * x + y * y) * .22) * (saturate(1 - abs(z - zc) / max(zc, 1e-6) * 3) + .002);
		s += Tex0.SampleLevel(Edge, uv, 0) * k; w += k;
	}
	s /= w;
	return float4(s.rgb, s.a);
}

float4 psBright(FS i) : SV_Target
{
	float2 e = Clip.xy;
	float3 c = 0;
	c += Tex0.SampleLevel(Edge, i.uv + e * float2(-1, -1), 0).rgb; c += Tex0.SampleLevel(Edge, i.uv + e * float2(1, -1), 0).rgb;
	c += Tex0.SampleLevel(Edge, i.uv + e * float2(-1, 1), 0).rgb; c += Tex0.SampleLevel(Edge, i.uv + e * float2(1, 1), 0).rgb;
	c = min(c / 4, 40);
	if (Clip.z > .5) { float l = max(c.r, max(c.g, c.b)); c *= smoothstep(.9, 2.4, l); }
	return float4(c, 1);
}
float4 psBloomUp(FS i) : SV_Target
{
	float2 e = Clip.xy;
	float3 c = Tex0.SampleLevel(Edge, i.uv, 0).rgb * 4;
	c += (Tex0.SampleLevel(Edge, i.uv + e * float2(1, 0), 0) + Tex0.SampleLevel(Edge, i.uv - e * float2(1, 0), 0) + Tex0.SampleLevel(Edge, i.uv + e * float2(0, 1), 0) + Tex0.SampleLevel(Edge, i.uv - e * float2(0, 1), 0)).rgb * 2;
	c += (Tex0.SampleLevel(Edge, i.uv + e, 0) + Tex0.SampleLevel(Edge, i.uv - e, 0) + Tex0.SampleLevel(Edge, i.uv + e * float2(1, -1), 0) + Tex0.SampleLevel(Edge, i.uv + e * float2(-1, 1), 0)).rgb;
	return float4(c / 16, 1);
}

float3 aces(float3 x)
{
	x = mul(float3x3(.59719, .35458, .04823, .076, .90834, .01566, .0284, .13383, .83777), x);
	x = (x * (x + .0245786) - .000090537) / (x * (.983729 * x + .432951) + .238081);
	return saturate(mul(float3x3(1.60475, -.53108, -.07367, -.10208, 1.10813, -.00605, -.00327, -.07276, 1.07602), x));
}
float4 psTone(FS i) : SV_Target
{
	float2 q = i.uv - .5;
	float hurt = Grade2.w;
	float ca = dot(q, q) * (.0011 + hurt * .006);
	float3 c = float3(Tex0.SampleLevel(Edge, i.uv + q * ca, 0).r, Tex0.SampleLevel(Edge, i.uv, 0).g, Tex0.SampleLevel(Edge, i.uv - q * ca, 0).b);
	float bl = SunCol.w * smoothstep(.12, .62, length(q));
	if (bl > .01)
	{
		float3 b = c;
		[unroll] for (int k = 0; k < 8; k++) { float a = k * .785 + hash12(i.pos.xy) * .785; b += Tex0.SampleLevel(Edge, i.uv + float2(cos(a), sin(a) * Screen.x * Screen.w) * bl * (k & 1 ? .012 : .006), 0).rgb; }
		c = b / 9;
	}
	c += Tex1.SampleLevel(Edge, i.uv, 0).rgb * .055;
	c *= Grade0.z;
	c = aces(c);
	float l = dot(c, float3(.2126, .7152, .0722));
	c = lerp(c * lerp(Grade1.rgb, 1, smoothstep(0, .5, l)), c * Grade2.rgb, smoothstep(.35, 1, l));
	l = dot(c, float3(.2126, .7152, .0722));
	c = lerp(l, c, Grade0.x * (1 - hurt * .6));
	c = saturate(c);
	c = lerp(c, c * c * (3 - 2 * c), Grade0.y);
	float vg = saturate(dot(q, q) * 2.1);
	c *= 1 - vg * vg * Grade0.w;
	c = lerp(c, c * float3(1.1, .22, .16), saturate(vg * 1.6) * hurt);
	c = pow(max(c, 0), 1 / 2.2);
	c += (hash12(i.pos.xy + frac(Cam.w) * 97) - .5) * Grade1.w;
	return float4(c, 1);
}

struct UIn { float4 rect : U0; float4 uv : U1; float4 c : U2; float4 k : U3; };
struct UOut { float4 pos : SV_Position; float2 uv : U; float4 c : C; float2 q : Q; nointerpolation float4 k : K; };
UOut vsUI(UIn i, uint id : SV_VertexID)
{
	UOut o;
	float2 q = float2(id & 1, id >> 1);
	float2 half_ = i.rect.zw * .5;
	bool tilt = i.k.w != 0 && i.k.y != 1;
	float2 l = (q * 2 - 1) * (half_ + tilt);
	float2 r = float2(l.x * cos(i.k.w) - l.y * sin(i.k.w), l.x * sin(i.k.w) + l.y * cos(i.k.w));
	float2 p = i.rect.xy + half_ + r;
	o.pos = float4(p * Screen.zw * float2(2, -2) + float2(-1, 1), 0, 1);
	o.uv = lerp(i.uv.xy, i.uv.zw, l / max(half_ * 2, .001) + .5); o.c = i.c; o.q = l; o.k = float4(half_, tilt ? max(i.k.x, .01) : i.k.x, i.k.y);
	return o;
}
float4 psUI(UOut i) : SV_Target
{
	float4 t = Tex0.Sample(Edge, i.uv);
	float4 c = i.c;
	if (i.k.w == 1) c.a *= t.r; else if (i.k.w == 2) c *= t;
	if (i.k.z > 0 || i.k.w >= 3)
	{
		float2 d = abs(i.q) - i.k.xy + i.k.z;
		float s = length(max(d, 0)) + min(max(d.x, d.y), 0) - i.k.z;
		if (i.k.w >= 3) s = abs(s + (i.k.w - 2) * .5) - (i.k.w - 2) * .5;
		c.a *= saturate(.5 - s);
	}
	return float4(c.rgb * c.a, c.a);
}
