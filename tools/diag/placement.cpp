#include "/Users/shorokhov.rec/Documents/deepseek-harness/default-workspace/CleanFeed/Source/DSP/FeedbackSuppressor.h"
#include <vector>
#include <cmath>
#include <cstdio>
static void feed(dsp::FeedbackSuppressor&s,double f,double secs,double amp=0.05){
  const double fs=48000; int n=(int)(fs*secs);
  for(int i=0;i<n;i++){double t=i/fs; float x=(float)(amp*sin(2*M_PI*f*t)); float* ch[1]={&x}; s.process(ch,1,1);} }
int main(){
  const double fs=48000;
  const double tones[]={110,130,150,180,200,220,250,300,350,400,470,550,700,900,1100,1500,2200,3000,5000,8000};
  printf("tone   notch   err(Hz)  err(bins)\n");
  for(double f:tones){
    dsp::FeedbackSuppressor s; s.prepare(fs,512,1); s.setMode(2); s.setLiveMode(true); s.setCapture(true);
    s.setSoftThresholdDb(24.0f); s.setHardThresholdDb(6.3f); s.setStaticThresholdDb(5.6f);
    feed(s,f,2.0);
    float hf[24]; int n=s.getHardNotchFreqs(hf,24);
    if(n==0){ printf("%6.0f   —      (none)\n",f); continue; }
    // closest notch
    double best=hf[0]; for(int i=1;i<n;i++) if(std::abs(hf[i]-f)<std::abs(best-f)) best=hf[i];
    printf("%6.0f  %6.0f   %+6.1f   %+5.2f\n", f, best, best-f, (best-f)/(fs/4096.0));
  }
  return 0;
}
