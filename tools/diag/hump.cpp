#include "/Users/shorokhov.rec/Documents/deepseek-harness/default-workspace/CleanFeed/Source/DSP/FeedbackSuppressor.h"
#include <vector>
#include <cmath>
#include <cstdio>
static void feedHump(dsp::FeedbackSuppressor&s,double c,double width,double secs,double amp=0.03){
  const double fs=48000; int n=(int)(fs*secs); unsigned seed=7;
  for(int i=0;i<n;i++){ double t=i/fs, v=0;
    for(double f=c-width/2; f<=c+width/2; f+=6.0) v+=amp*std::sin(2*M_PI*f*t+(f-c));
    seed=seed*1664525u+1013904223u; v+=0.0015*((seed>>16)/65536.0-0.5);
    float x=(float)v; float* ch[1]={&x}; s.process(ch,1,1); } }
static void show(const char*tag,dsp::FeedbackSuppressor&s){
  printf("%s h=%d s=%d |",tag,s.getHardNotchCount(),s.getStaticNotchCount());
  float hf[24]; int n=s.getHardNotchFreqs(hf,24); for(int i=0;i<n;i++) printf(" %.0f",hf[i]);
  printf("\n");
}
int main(){
  { dsp::FeedbackSuppressor s; s.prepare(48000,512,1); s.setMode(2); s.setLiveMode(true); s.setCapture(true);
    s.setSoftThresholdDb(24); s.setHardThresholdDb(6.3f); s.setStaticThresholdDb(5.6f);
    feedHump(s,470,60,4.0); show("broad hump 440-500:",s); }
  { dsp::FeedbackSuppressor s; s.prepare(48000,512,1); s.setMode(2); s.setLiveMode(true); s.setCapture(true);
    s.setSoftThresholdDb(24); s.setHardThresholdDb(6.3f); s.setStaticThresholdDb(5.6f);
    feedHump(s,443,30,3.0); show("hump 443:",s);
    s.setCapture(false);                       // SHOW: lock everything
    feedHump(s,470,30,3.0); show("drift to 470 (SHOW):",s); }
  return 0;
}
