// ACID MACHINE(HTML版)のドラムの音の作り方を、そのままC++にしたもの。
// 波形(正弦波・三角波・矩形波)と、ノイズ+フィルターの組み合わせ。WebAudioのBiquadFilterと同じ式を使っている。
#pragma once
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace drumsynth
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kNumDrums = 11;
static const char* const kNames[kNumDrums] = { "BD","SD","LT","MT","HT","RS","CP","CH","OH","CC","RC" };
constexpr float kBake = 0.5f;   // 全体の音量（HTML版のミキサーの音量に合わせた）

struct Biquad
{
    double b0=1,b1=0,b2=0,a1=0,a2=0,x1=0,x2=0,y1=0,y2=0;
    // hp=true: ハイパス(Qはdb単位。WebAudioと同じ) / false: バンドパス(Qは普通の値)
    void set (bool hp, double f, double q, double sr)
    {
        const double w = 2*kPi*f/sr, c = std::cos (w), s = std::sin (w);
        double a0, al;
        if (hp) { al = s/(2*std::pow (10.0, q/20)); b0=(1+c)/2; b1=-(1+c); b2=(1+c)/2; }
        else    { al = s/(2*q); b0=al; b1=0; b2=-al; }
        a0 = 1+al; a1 = -2*c; a2 = 1-al;
        b0/=a0; b1/=a0; b2/=a0; a1/=a0; a2/=a0;
    }
    double process (double x)
    {
        const double y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
        x2=x1; x1=x; y2=y1; y1=y; return y;
    }
};

struct Rng { uint32_t s; float next() { s ^= s<<13; s ^= s>>17; s ^= s<<5; return (float) ((double) s / 2147483648.0 - 1.0); } };

// 音量の形: 0 → l まで a 秒でまっすぐ上がり、そのあと d 秒で .001 まで指数で下がる
inline double envAt (double t, double a, double d, double l)
{
    if (t < 0) return 0;
    if (t < a) return l*t/a;
    if (t < a+d) return l*std::pow (.001/l, (t-a)/d);
    return .001;   // 元の作りと同じ：音を止めるまでの約0.05秒は、-60dBで残る
}

enum Wave { Sine, Tri, Sqr };

struct Builder
{
    double sr; std::vector<float> buf; Rng rng;

    void osc (Wave w, double f0, double f1, double t, double d, double l)
    {
        const int i0 = (int) std::lround (t*sr), n = (int) ((d+.05)*sr);
        double ph = 0;
        for (int k = 0; k < n && i0+k < (int) buf.size(); ++k)
        {
            const double tau = k/sr, h = d*.5;
            const double f = tau < h ? f0*std::pow (f1/f0, tau/h) : f1;
            ph += 2*kPi*f/sr;
            double v = w==Sine ? std::sin (ph) : w==Tri ? (2/kPi)*std::asin (std::sin (ph)) : (std::sin (ph) >= 0 ? 1.0 : -1.0);
            buf[(size_t) (i0+k)] += (float) (v*envAt (tau, .002, d, l));
        }
    }
    void noise (bool hp, double f, double q, double t, double d, double l)
    {
        Biquad b; b.set (hp, f, q, sr);
        const int i0 = (int) std::lround (t*sr), n = (int) ((d+.05)*sr);
        for (int k = 0; k < n && i0+k < (int) buf.size(); ++k)
            buf[(size_t) (i0+k)] += (float) (b.process (rng.next())*envAt (k/sr, .001, d, l));
    }
};

inline std::vector<float> render (int drum, double sr)
{
    static const double len[kNumDrums] = { .52,.27,.42,.37,.32,.12,.29,.12,.42,1.17,.77 };
    Builder b { sr, std::vector<float> ((size_t) std::ceil (len[drum]*sr), 0.f), Rng { 2463534242u + (uint32_t) drum*7919u } };
    switch (drum)
    {
        case 0: b.osc (Sine,160,45,0,.45,1.2); b.osc (Tri,900,60,0,.03,.4); break;
        case 1: b.osc (Tri,220,160,0,.12,.7); b.noise (true,1500,.7,0,.2,.8); break;
        case 2: b.osc (Sine,130,80,0,.35,1); break;
        case 3: b.osc (Sine,190,120,0,.3,1); break;
        case 4: b.osc (Sine,280,180,0,.25,1); break;
        case 5: b.osc (Sqr,480,470,0,.05,.35); b.noise (false,1800,2,0,.04,.6); break;
        case 6: for (int k = 0; k < 3; ++k) b.noise (false,1200,1.5,k*.011,.015,.9);
                b.noise (false,1200,1.5,.033,.18,.8); break;
        case 7: b.noise (true,7500,.7,0,.05,.5); break;
        case 8: b.noise (true,7000,.7,0,.35,.5); break;
        case 9: b.noise (true,5000,.7,0,1.1,.6); break;
        default: b.noise (false,9000,.8,0,.7,.45); break;
    }
    const int fade = (int) (.003*sr), N = (int) b.buf.size();
    for (int i = 0; i < N; ++i)
    {
        float g = kBake;
        if (i > N-fade) g *= (float) (N-i)/fade;
        b.buf[(size_t) i] *= g;
    }
    return b.buf;
}
}
