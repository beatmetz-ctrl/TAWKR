#define _USE_MATH_DEFINES
#include "../Source/TalkerCore.h"
#include <cstdio>
#include <complex>
#include <random>
using namespace talker;

static void fft(std::vector<std::complex<double>>& a){
  int n=a.size();
  for(int i=1,j=0;i<n;i++){int bit=n>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(a[i],a[j]);}
  for(int len=2;len<=n;len<<=1){double ang=-2*M_PI/len;std::complex<double> wl(cos(ang),sin(ang));
    for(int i=0;i<n;i+=len){std::complex<double> w(1);for(int j=0;j<len/2;j++){auto u=a[i+j],v=a[i+j+len/2]*w;a[i+j]=u+v;a[i+j+len/2]=u-v;w*=wl;}}}
}
// third-octave band profile (dB) of x[a..b)
static std::vector<double> profile(const std::vector<float>& x,int a,int b,double sr){
  const int N=2048; std::vector<double> P(N/2,0.0); int cnt=0;
  for(int s=a;s+N<=b;s+=N/2){
    std::vector<std::complex<double>> f(N);
    for(int i=0;i<N;i++){double w=0.5*(1-cos(2*M_PI*i/(N-1)));f[i]=x[s+i]*w;}
    fft(f); for(int i=0;i<N/2;i++)P[i]+=std::norm(f[i]); cnt++;
  }
  std::vector<double> bands;
  for(double fc=250;fc<=6400;fc*=pow(2.0,1.0/3)){
    double lo=fc/pow(2.0,1.0/6),hi=fc*pow(2.0,1.0/6),e=0;
    for(int i=0;i<N/2;i++){double fr=i*sr/N;if(fr>=lo&&fr<hi)e+=P[i];}
    bands.push_back(10*log10(e/std::max(cnt,1)+1e-20));
  }
  return bands;
}
static double corr(const std::vector<double>&a,const std::vector<double>&b){
  double ma=0,mb=0;for(size_t i=0;i<a.size();i++){ma+=a[i];mb+=b[i];}ma/=a.size();mb/=a.size();
  double sab=0,saa=0,sbb=0;for(size_t i=0;i<a.size();i++){sab+=(a[i]-ma)*(b[i]-mb);saa+=(a[i]-ma)*(a[i]-ma);sbb+=(b[i]-mb)*(b[i]-mb);}
  return sab/sqrt(saa*sbb+1e-12);
}
static double rmsDb(const std::vector<float>&x,int a,int b){double s=0;for(int i=a;i<b;i++)s+=x[i]*x[i];return 10*log10(s/(b-a)+1e-20);}

struct Res{double f,bw;};
static void formantFilter(std::vector<float>&x,double sr,const std::vector<Res>& fs){
  for(auto&r:fs){double rr=exp(-M_PI*r.bw/sr),th=2*M_PI*r.f/sr;double a1=2*rr*cos(th),a2=-rr*rr,g=1-rr;
    double y1=0,y2=0;for(auto&v:x){double y=g*v+a1*y1+a2*y2;y2=y1;y1=y;v=(float)y;}}
}

int main(int argc,char**argv){
  double sr = argc>1? atof(argv[1]) : 48000.0;
  struct Seg{const char*name;int a,b;bool vowel;};
  std::vector<Seg> segs; std::vector<float> voice;
  struct V{const char*n;std::vector<Res> f;};
  std::vector<V> vowels={{"a",{{730,90},{1090,110},{2440,160}}},{"i",{{270,60},{2290,120},{3010,180}}},
                         {"u",{{300,70},{870,90},{2240,150}}},{"e",{{530,80},{1840,110},{2480,160}}}};
  std::mt19937 rng(1); std::normal_distribution<float> nd(0,1);
  auto pushSil=[&](double sec){voice.insert(voice.end(),(int)(sec*sr),0.f);};
  for(auto&v:vowels){
    int n=(int)(0.4*sr); std::vector<float> x(n,0.f);
    double f0=120; int per=(int)(sr/f0);
    for(int i=0;i<n;i+=per)x[i]=1.f;
    Biquad lp1,lp2; lp1.lowpass(sr,900,0.7);lp2.lowpass(sr,900,0.7); for(auto&s:x)s=lp2.process(lp1.process(s));
    formantFilter(x,sr,v.f);
    double r=0;for(float s:x)r+=s*s;r=sqrt(r/n);float g=(float)(pow(10.0,-25.0/20)/r);
    for(auto&s:x)s*=g;
    int a=voice.size();voice.insert(voice.end(),x.begin(),x.end());segs.push_back({v.n,a,(int)voice.size(),true});
    pushSil(0.08);
  }
  { // /s/
    int n=(int)(0.35*sr); std::vector<float> x(n);Biquad hp;hp.highpass(sr,4500,0.7);
    for(auto&s:x)s=hp.process(nd(rng));
    double r=0;for(float s:x)r+=s*s;r=sqrt(r/n);float g=(float)(pow(10.0,-32.0/20)/r);for(auto&s:x)s*=g;
    int a=voice.size();voice.insert(voice.end(),x.begin(),x.end());segs.push_back({"s",a,(int)voice.size(),false});
    pushSil(0.1);
  }
  pushSil(0.3);
  int N=voice.size();

  auto run=[&](float formant,float cons,bool nuvo,float drive,std::vector<float>&L,std::vector<float>&R,double& nanFlag){
    Core core; core.prepare(sr); core.setParams(nuvo,cons,formant,drive);
    PolySaw saw; saw.prepare(sr); saw.noteOn(57);
    L.assign(N,0);R.assign(N,0);nanFlag=0;
    for(int i=0;i<N;i++){float cl,cr;saw.next(cl,cr);float yl,yr;core.process(voice[i],cl,cr,yl,yr);L[i]=yl;R[i]=yr;if(!std::isfinite(yl))nanFlag=1;}
  };

  for(int nuvo=0;nuvo<2;nuvo++){
    std::vector<float>L,R;double bad;run(0,0.6f,nuvo,0.2f,L,R,bad);
    printf("\n== sr %.0f mode %s (default consonants .6, drive .2) nan=%g ==\n",sr,nuvo?"NuVo":"TalkBox",bad);
    for(auto&s:segs){
      int a=s.a+(int)(0.25*(s.b-s.a)),b=s.b-(int)(0.15*(s.b-s.a));
      // output lags the voice by a few tens of ms: shift window
      int sh=(int)(0.020*sr);
      auto pv=profile(voice,a,b,sr),po=profile(L,a+sh,b+sh,sr);
      printf("seg %-2s  voice %6.1f dB  out %6.1f dB   envelope corr %.3f\n",s.name,rmsDb(voice,a,b),rmsDb(L,a+sh,b+sh),corr(pv,po));
    }
  }
  // formant shift check: dominant band of /a/ with shift 0 and +6
  for(float fsh:{0.f,6.f,-6.f}){
    std::vector<float>L,R;double bad;run(fsh,0.6f,true,0.2f,L,R,bad);
    auto&s=segs[0];int a=s.a+(int)(0.25*(s.b-s.a)),b=s.b-(int)(0.15*(s.b-s.a));int sh=(int)(0.020*sr);
    auto po=profile(L,a+sh,b+sh,sr);
    printf("formant %+.0f st: /a/ band dB:",fsh);for(double v:po)printf(" %.0f",v);printf("\n");
  }
  // silence check: no voice -> no output
  { Core core;core.prepare(sr);core.setParams(true,0.6f,0,0.2f);PolySaw saw;saw.prepare(sr);saw.noteOn(57);
    double e=0;for(int i=0;i<(int)(2*sr);i++){float cl,cr,yl,yr;saw.next(cl,cr);core.process(0.f,cl,cr,yl,yr);if(i>sr)e+=yl*yl;}
    printf("\nsilent voice -> output rms %.1f dB (want << -80)\n",10*log10(e/sr+1e-20));}
  // hidden voice compressor: quiet vs loud passages come out closer together
  { VoiceComp vc; vc.prepare (sr);
    auto level=[&](float amp){
      double e=0; int n=(int)(1.0*sr);
      for(int i=0;i<n;i++){
        float v=amp*(0.7f*sin(2*M_PI*140*i/sr)+0.5f*sin(2*M_PI*700*i/sr));
        v=vc.process(v);
        if(i>(int)(0.5*sr)) e+=v*v;
      }
      return 10*log10(e/(0.5*n)+1e-20);
    };
    double lo=level(0.03f), hi=level(0.5f);
    printf("voicecomp: quiet %.1f dB, loud %.1f dB, delta %.1f dB (voice delta ~24 dB, want < 12)\n",lo,hi,hi-lo);}
  // hidden voice gate: the compressor's raised noise floor gets muted in pauses
  { VoiceGate vg; vg.prepare (sr);
    std::mt19937 r2(5); std::normal_distribution<float> n2(0,1);
    const int half=(int)(0.5*sr), pause=(int)(1.0*sr); double inF=0,outF=0; int c2=0;
    for(int k=0;k<3;k++){
      for(int i=0;i<half;i++){ // "speech"
        float x=0.25f*(float)sin(2*M_PI*140*i/sr)+0.03f*n2(r2);
        vg.process(x);
      }
      for(int i=0;i<pause;i++){ // "pause": low-level noise floor
        float x=0.002f*n2(r2);
        float y=vg.process(x);
        if(i>(int)(0.7*pause)){inF+=x*x;outF+=y*y;++c2;}
      }
    }
    printf("voicegate: floor in %.1f dB, floor out %.1f dB, delta %.1f dB (want > 25)\n",
           10*log10(inF/c2+1e-20),10*log10(outF/c2+1e-20),10*log10(inF/(outF+1e-20)));}
  // carrier shaping: extreme drive + saturation stays finite and audible
  { Core c; c.prepare (sr); c.setParams (true, 0.6f, 0.f, 0.f); c.setCarrierShape (1.f, 1.f);
    PolySaw saw; saw.prepare (sr); saw.noteOn (57);
    double e = 0; int bad = 0;
    for (int i = 0; i < (int)(0.5*sr); ++i){
      float cl,cr,yl,yr; saw.next(cl,cr);
      c.process (0.25f*(float)sin(2*M_PI*700*i/sr), cl, cr, yl, yr);
      if (i > (int)(0.2*sr)) e += yl*yl;
      if (!std::isfinite(yl)) bad = 1;
    }
    printf("carrier shape: drive+sat extreme -> out %.1f dB, nan %d (want finite, audible)\n",
           10*log10(e/(0.3*sr)+1e-20), bad);}
  // LPC coefficient staleness: the voice formants flip /a/ <-> /i/ every 125 ms;
  // the lag between the voice's high-band energy and the output's high-band
  // energy is exactly what the carrier alignment delay must compensate.
  { Core c; c.prepare (sr); c.setParams (true, 0.6f, 0.f, 0.2f);
    PolySaw saw; saw.prepare (sr); saw.noteOn (57);
    const int N = (int) (3.0 * sr);
    std::vector<float> V ((size_t) N, 0.f), L ((size_t) N, 0.f);
    const int segN = (int) (0.125 * sr);
    std::vector<float> segA ((size_t) segN, 0.f), segI ((size_t) segN, 0.f);
    { double f0 = 120; int per = (int) (sr / f0);
      for (int i = 0; i < segN; i += per) { segA[(size_t) i] = segI[(size_t) i] = 1.f; }
      Biquad lp1, lp2; lp1.lowpass (sr, 900, 0.7); lp2.lowpass (sr, 900, 0.7);
      for (auto& s : segA) s = lp2.process (lp1.process (s));
      formantFilter (segA, sr, {{730, 90}, {1090, 110}, {2440, 160}});
      Biquad lp3, lp4; lp3.lowpass (sr, 900, 0.7); lp4.lowpass (sr, 900, 0.7);
      for (auto& s : segI) s = lp4.process (lp3.process (s));
      formantFilter (segI, sr, {{270, 60}, {2290, 120}, {3010, 180}});
      auto norm = [&] (std::vector<float>& x) { double r = 0; for (float s : x) r += s * s; r = sqrt (r / x.size());
        float g = (float) pow (10.0, -25.0 / 20) / (float) r; for (auto& s : x) s *= g; };
      norm (segA); norm (segI);
    }
    for (int i = 0; i < N; ++i) {
      auto& seg = ((i / segN) & 1) ? segI : segA;
      V[(size_t) i] = seg[(size_t) (i % segN)];
      float cl, cr; saw.next (cl, cr);
      float yl, yr; c.process (V[(size_t) i], cl, cr, yl, yr);
      L[(size_t) i] = yl;
    }
    Biquad bVH, bVL, bOH, bOL;
    bVH.bandpass (sr, 2900, 1.0); bVL.bandpass (sr, 900, 1.0);
    bOH.bandpass (sr, 2900, 1.0); bOL.bandpass (sr, 900, 1.0);
    const int w = (int) (0.030 * sr);
    auto envAt = [&] (const std::vector<float>& x, int n) {
      double e = 0; int c2 = 0;
      for (int k = 0; k < w; ++k) { int i = n - w / 2 + k; if (i < 0 || i >= N) continue; e += x[(size_t) i] * x[(size_t) i]; ++c2; }
      return e / (c2 + 1);
    };
    std::vector<double> RV ((size_t) N), RO ((size_t) N);
    double eV = 1e-12, eO = 1e-12;
    for (int i = 0; i < N; ++i) {
      float vh = bVH.process (V[(size_t) i]), vl = bVL.process (V[(size_t) i]);
      float oh = bOH.process (L[(size_t) i]), ol = bOL.process (L[(size_t) i]);
      eV = 0.8 * eV + 0.2 * (0.01 + vh * vh / (vl * vl + 1e-9));
      eO = 0.8 * eO + 0.2 * (0.01 + oh * oh / (ol * ol + 1e-9));
      RV[(size_t) i] = log (eV); RO[(size_t) i] = log (eO);
    }
    auto sm = [&] (std::vector<double>& x) { std::vector<double> y ((size_t) N, 0.0);
      for (int n = 0; n < N; ++n) { double s = 0; int c2 = 0;
        for (int k = 0; k < w; ++k) { int i = n - w / 2 + k; if (i < 0 || i >= N) continue; s += x[(size_t) i]; ++c2; }
        y[(size_t) n] = s / (c2 + 1); }
      x.swap (y); };
    sm (RV); sm (RO);
    double best = 0; int bl = 0;
    for (int lag = 0; lag < (int) (0.06 * sr); ++lag) {
      double s = 0, sv = 0, so = 0; int cnt = 0;
      for (int n = 2 * w; n < N; n += (int) (0.005 * sr)) {
        int i = n - lag; if (i < 0) continue;
        s += RV[(size_t) i] * RO[(size_t) n]; sv += RV[(size_t) i] * RV[(size_t) i]; so += RO[(size_t) n] * RO[(size_t) n]; ++cnt;
      }
      double cc = s / sqrt (sv * so + 1e-12);
      if (cc > best) { best = cc; bl = lag; }
    }
    printf ("LPC staleness: formant-flip lag %d samples = %.1f ms (corr %.3f) -> carrier align %.1f ms\n",
            bl, 1000.0 * bl / sr, best, 1000.0 * Core::kAlignSec);}
    // sibilance balance with the NuVo program specs (cons 1.0, drive 0):
    // /s/ high band (5-8 kHz) must stay clearly below the vowel mid band
    // (0.8-1.6 kHz), and vowels must not trigger the sibilance noise path.
    { std::vector<float> L, R; double bad; run (0, 1.0f, true, 0.0f, L, R, bad);
      auto band = [&] (const std::vector<float>& x, int a, int b, double f0, double f1) {
        Biquad bp; const double fc = std::sqrt (f0 * f1);
        bp.bandpass (sr, fc, fc / (f1 - f0));
        double e = 0; int n = 0;
        for (int i = a; i < b; ++i) { float v = bp.process (x[(size_t) i]); e += (double) v * v; ++n; }
        return 10.0 * std::log10 (e / n + 1e-20); };
      auto& va = segs[0]; auto& sv = segs[4]; int sh = (int) (0.020 * sr);
      double aHi  = band (L, va.a + sh, va.b + sh, 5000, 8000);
      double aMid = band (L, va.a + sh, va.b + sh, 800, 1600);
      double sHi  = band (L, sv.a + sh, sv.b + sh, 5000, 8000);
      double sMid = band (L, sv.a + sh, sv.b + sh, 800, 1600);
      printf ("sibilance: /a/ hi-mid %.1f dB, /s/ hi-mid %.1f dB, /s/ mid %.1f dB"
              " (want: /a/ hi-mid << 0, /s/ hi-mid a few dB below vowel mids)\n",
              aHi - aMid, sHi - aMid, sMid - aMid); }
    // MONO = lowest-note priority: holding C3+C4 must sound C3 only; releasing
    // C3 must bring C4 back (last-note priority would do the opposite)
    { PolySaw s; s.prepare (sr); s.setMono (true);
      s.noteOn (48); s.noteOn (60);
      const int n = (int) (0.2 * sr);
      std::vector<float> A ((size_t) n), B ((size_t) n);
      for (int i = 0; i < n; ++i) { float l, r; s.next (l, r); A[(size_t) i] = l; }
      s.noteOff (48);
      for (int i = 0; i < n; ++i) { float l, r; s.next (l, r); B[(size_t) i] = l; }
      Biquad p130, p261;
      p130.bandpass (sr, 130.81, 10.0); p261.bandpass (sr, 261.63, 10.0);
      auto band = [&] (std::vector<float>& x, Biquad& bp) {
        bp.reset(); double e = 0;
        for (float v : x) { float y = bp.process (v); e += (double) y * y; }
        return 10.0 * std::log10 (e / (double) x.size() + 1e-20); };
      printf ("mono lowest-note: C3+C4 held -> C3 %.1f dB, C4 %.1f dB (want C3 >> C4);"
              " C3 released -> C4 %.1f dB (want back up)\n",
              band (A, p130), band (A, p261), band (B, p261)); }
    // interpolation: old (uploaded) ordering vs corrected, 1 kHz sine at 16 kHz -> 48 kHz
  { double isr=16000,hsr=48000;int D=3;std::vector<double> xs(2000);for(int i=0;i<2000;i++)xs[i]=sin(2*M_PI*1000*i/isr);
    double eo=0,en=0,ref=0;int cnt=0;
    for(int n=10;n<1990;n++){ // internal sample n newest
      float h0=xs[n],h1=xs[n-1],h2=xs[n-2],h3=xs[n-3];
      for(int ph=0;ph<D;ph++){float t=(float)ph/D;
        auto cr=[&](float p0,float p1,float p2,float p3){return 0.5f*((2*p1)+t*((p2-p0)+t*((2*p0-5*p1+4*p2-p3)+t*(3*(p1-p2)+(p3-p0)))));};
        float yo=cr(h2,h1,h0,h3);            // uploaded ordering, interpolates h1->h0
        float yn=cr(h3,h2,h1,h0);            // corrected: chronological, interpolates h2->h1
        double tt=(n-1+t); double tn=(n-2+t); // true time (internal samples) of those outputs
        double so=sin(2*M_PI*1000*tt/isr),sn=sin(2*M_PI*1000*tn/isr);
        eo+=(yo-so)*(yo-so);en+=(yn-sn)*(yn-sn);ref+=so*so;cnt++;}
    }
    printf("interpolation error (1 kHz sine): uploaded order %.1f dB, corrected %.1f dB\n",10*log10(eo/ref),10*log10(en/ref));}
  // v0.8.4: VOICE knob linear -- output level follows the RAW voice (matching
  // target measured pre-comp), so equal knob steps give equal dB steps
  { auto runLevel=[&](float knob){
      Core core;core.prepare(sr);core.setParams(true,0.6f,0,0.2f);
      PolySaw saw;saw.prepare(sr);saw.noteOn(57);
      const float vGain=2.f*knob;
      auto&sv=segs[0];int a=sv.a+(int)(0.25*(sv.b-sv.a)),b=sv.b-(int)(0.15*(sv.b-sv.a)),sh=(int)(0.020*sr);
      double e=0;int cnt=0;
      for(int i=0;i<N;i++){
        float cl,cr,yl,yr;saw.next(cl,cr);
        core.process(vGain*voice[i],cl,cr,yl,yr);
        if(i>=a+sh&&i<b+sh){e+=yl*yl;++cnt;}
      }
      return 10*log10(e/(cnt+1)+1e-20);
    };
    double l0=runLevel(0.4f),l1=runLevel(0.7f),l2=runLevel(1.0f);
    printf("voice knob linear: 0.4 %.1f dB, 0.7 %.1f dB, 1.0 %.1f dB (want 20log10(knob) + const: 4.9 / 3.1 dB steps)\n",l0,l1,l2);}
  // v0.8.4: SOURCE acts across its whole travel -- the shaped carrier's
  // overtone content must grow monotonically with the source gain
  { Core c;c.prepare(sr);c.setParams(true,0.6f,0,0);c.setCarrierShape(1.f,1.f);
    const int n=(int)(0.5*sr),st=(int)(0.2*sr);
    for(float src:{0.25f,0.5f,0.75f,1.0f,1.3f}){
      PolySaw s2;s2.prepare(sr);s2.noteOn(57);
      std::vector<float> buf((size_t)n);
      double e=0;int cnt=0;
      for(int i=0;i<n;i++){
        float cl,cr;s2.next(cl,cr);cl*=4.f*src;cr*=4.f*src;
        c.shapeCarrier(cl,cr);
        buf[(size_t)i]=cl;
        if(i>st){e+=cl*cl;++cnt;}
      }
      auto goe=[&](double f){
        double re=0,im=0;
        for(int i=st;i<n;i++){double w=2*M_PI*f*i/sr;re+=buf[(size_t)i]*cos(w);im-=buf[(size_t)i]*sin(w);}
        return sqrt(re*re+im*im)/((n-st)/2);
      };
      double a1=goe(220.0),a3=goe(660.0),a5=goe(1100.0),a7=goe(1540.0);
      printf("source %.2f: shaped %.1f dB, harm3 %.1f dB, harm5 %.1f dB, harm7 %.1f dB (want clear monotonic change)\n",
             src,10*log10(e/cnt+1e-20),20*log10(a3/(a1+1e-12)+1e-12),20*log10(a5/(a1+1e-12)+1e-12),20*log10(a7/(a1+1e-12)+1e-12));
    }}
  // v0.8.4: drive overtones must be harmonic -- energy between the harmonics
  // (aliasing products) of a 220 Hz saw must stay far down
  { Core c;c.prepare(sr);c.setParams(true,0.6f,0,0);c.setCarrierShape(1.f,1.f);
    PolySaw s2;s2.prepare(sr);s2.noteOn(57);
    const int n=(int)(0.5*sr);
    std::vector<float> buf((size_t)n);
    for(int i=0;i<n;i++){float cl,cr;s2.next(cl,cr);cl*=4.f;c.shapeCarrier(cl,cr);buf[(size_t)i]=cl;}
    const int Nf=8192;std::vector<double> P(Nf/2,0.0);int wcnt=0;
    for(int s0=(int)(0.2*sr);s0+Nf<=n;s0+=Nf){
      std::vector<std::complex<double>> f(Nf);
      for(int i=0;i<Nf;i++){double w=0.5*(1-cos(2*M_PI*i/(Nf-1)));f[i]=buf[(size_t)(s0+i)]*w;}
      fft(f);for(int i=0;i<Nf/2;i++)P[(size_t)i]+=std::norm(f[i]);++wcnt;
    }
    const double f0=220.0,binHz=sr/Nf;double harm=0,inh=0;
    for(int i=1;i<Nf/2;i++){
      double fr=i*binHz,dHz=fabs(fr-round(fr/f0)*f0);
      if(dHz<5*binHz)harm+=P[(size_t)i];else inh+=P[(size_t)i];
    }
    printf("drive aliasing: inharmonic content %.1f dB below harmonics (want << -30)\n",10*log10(inh/(harm+1e-20)));}
}
