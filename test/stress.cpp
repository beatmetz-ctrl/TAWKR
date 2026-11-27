#define _USE_MATH_DEFINES
#include "../Source/TalkerCore.h"
#include <cstdio>
#include <random>
using namespace talker;
int main(){
  std::mt19937 rng(5); std::normal_distribution<float> nd(0,1);
  for(double sr:{22050.0,44100.0,48000.0,96000.0,192000.0})
  for(int nuvo=0;nuvo<3;nuvo++)
  for(float fm:{-7.f,0.f,7.f})
  for(float cons:{0.f,1.f}){
    Core c;c.prepare(sr);c.setParams(nuvo,cons,fm,1.0f);
    PolySaw s;s.prepare(sr);s.noteOn(36);s.noteOn(48);s.noteOn(55);
    double pk=0;bool bad=false;int N=(int)(3*sr);
    for(int i=0;i<N;i++){
      double t=i/sr; float amp=(i<N/3)?0.5f:(i<2*N/3?0.001f:0.05f);          // loud, whisper, mid
      float v=amp*(0.7f*sin(2*M_PI*140*t)+0.5f*sin(2*M_PI*700*t)+0.3f*nd(rng));
      float cl,cr;s.next(cl,cr);float yl,yr;c.process(v,cl,cr,yl,yr);
      if(!std::isfinite(yl)||!std::isfinite(yr))bad=true; pk=std::max(pk,(double)std::max(fabs(yl),fabs(yr)));
    }
    if(bad||pk>1.5) printf("PROBLEM sr %.0f nuvo %d fm %+.0f cons %.0f: bad=%d peak=%.2f\n",sr,nuvo,fm,cons,bad,pk);
  }
  puts("stress done");
}
