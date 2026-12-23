// Offline, native 320x240 battle leaf. Build with g++ -std=c++17 -O2.
// Input is the original indexed handbook panorama (unpacked XYZ).
// Keep the original deckle. The two folds and the grain are baked offline.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
using namespace std;
namespace {
double hash2(int x,int y) {
  uint32_t z=uint32_t(x)*0x9e3779b1u + uint32_t(y)*0x85ebca6bu;
  z=(z^(z>>16))*0x7feb352dU;
  z=(z^(z>>15))*0x846ca68bU;
  return double(z^(z>>16))/2147483648.-1.;
}
double mix(double a,double b,double u){return a+(b-a)*u;}
double noise(double x,double y) {
  int i=int(floor(x)),j=int(floor(y));
  double a=x-i,b=y-j;
  a=a*a*(3-2*a); b=b*b*(3-2*b);
  return mix(mix(hash2(i,j),hash2(i+1,j),a),mix(hash2(i,j+1),hash2(i+1,j+1),a),b);
}
}
int main(int argc,char **argv) {
  if(argc!=3)return 1;
  FILE *in=fopen(argv[1],"rb"), *out=fopen(argv[2],"wb");
  unsigned char src[320*240], edge[320*240];
  if(!in || !out || fread(src,1,sizeof src,in)!=sizeof edge)return 2;
  // Sample only the outermost ten pixels. Printed matter never enters the mask.
  for(int j=0;j<240;j++)for(int i=0;i<320;i++) {
    int at=j*320+i;
    int margin=min({i,319-i,j,239-j});
    edge[at]=(margin<10 && src[at]==src[0])?0:32;
    if(i>0 && j>0) edge[at]=min<int>(edge[at],1+min(edge[at-1],edge[at-320]));
  }
  for(int j=238;j>=0;j--)for(int i=318;i>=0;i--){
    int at=j*320+i;
    edge[at]=min<int>(edge[at],1+min(edge[at+1],edge[at+320]));
  }
  fprintf(out,"P6\n320 240\n255\n");
  for(int y=0;y<240;y++)for(int x=0;x<320;x++) {
    int u=min(x,319-x),v=min(y,239-y);
    double e=edge[y*320+x], fleck=hash2(x,y);
    double n=8*noise(x/33.,y/26.)+4*noise(x/11.,y/9.)+3*noise(x/3.5,y/3.);
    double fiber=3*noise((x+7*y)/14.,y*.95+.3*sin(x*.22))+4*fleck;
    double margin=min(u,v);
    double shade=10*exp(-margin/16.)+9*exp(-e/4.);
    // A scuffed, uneven cut edge. Only the exposed fibres catch the light.
    double rim=0;
    if(e>0) {
      rim=(64+23*fleck+21*noise(x/11.,y/10.))*exp(-1.3*(e-1));
      rim+=15*exp(-abs(v-7.+noise(x/18.,v*.08))*.65);
      rim+=4*noise(x*.04,y*.25)*exp(-e*.07);
    }
    double value=44+n+fiber*.70-shade;
    if(!e)value=15+fleck*2;
    for(double c:{value+6+rim,value*.94+2+rim*.82,value*.86+rim*.62})
      fputc(clamp(int(round(c)),0,255),out);
  }
  return fclose(out)!=0;
}
