#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <dshow.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d3dcompiler.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <stdio.h>
#include <string>
#include <atomic>
#include <thread>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <algorithm>
using namespace std;
using namespace Gdiplus;

const wchar_t title[]=L"Trevor's Ultimate App for Screen Sharing His PS5";
HWND win,view;
constexpr int W=1920,H=1080,N=W*H*2;
template<class T>void drop(T*& p){if(p)p->Release();p=nullptr;}
#include "Cards.h"
wstring dir,notice;
ULONGLONG until;
void toast(wstring s){notice=s;until=GetTickCount64()+3700;InvalidateRect(win,NULL,FALSE);}
wstring stamp(){
 SYSTEMTIME t;GetLocalTime(&t);wchar_t b[100];
 swprintf(b,100,L"PS5 %04d-%02d-%02d %02d-%02d-%02d-%03d",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);return dir+L"\\"+b;
}
wstring q(wstring s){return L"\""+s+L"\"";}
HANDLE launch(wstring args,HANDLE input=NULL){
 wchar_t exe[MAX_PATH];wchar_t env[32768];if(!GetEnvironmentVariableW(L"PATH",env,32768)||!SearchPathW(env,L"ffmpeg.exe",NULL,MAX_PATH,exe,NULL))return NULL;
 STARTUPINFOW si={sizeof(si)};PROCESS_INFORMATION pi={};
 SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
 HANDLE nul=CreateFileW(L"NUL",GENERIC_WRITE|GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,NULL);
 si.dwFlags=STARTF_USESTDHANDLES;si.hStdInput=input?input:nul;si.hStdOutput=si.hStdError=nul;
 wstring cmd=q(exe)+L" -loglevel error -nostdin "+args;
 BOOL ok=CreateProcessW(exe,&cmd[0],NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi);
 CloseHandle(nul);if(!ok)return NULL;CloseHandle(pi.hThread);return pi.hProcess;
}
bool done(HANDLE p){if(!p)return false;WaitForSingleObject(p,INFINITE);DWORD code=1;GetExitCodeProcess(p,&code);CloseHandle(p);return !code;}
atomic<int> played(0),rec(0),volume(60),peak(0),audioState(0);
atomic<bool> quit(false);
int rate=48000;
mutex rm;
condition_variable cv;
struct Packet{vector<BYTE> data;int index;};
deque<Packet> packets;
ULONGLONG startTime;
thread writer;
void enqueue(BYTE* b,int n,bool video){
 if(rec!=1)return;
 lock_guard<mutex> l(rm);
 if(rec!=1||(video&&packets.size()>100))return;
 int index=video?int(((GetTickCount64()-startTime)*60+8)/1000):-1;
 packets.push_back({vector<BYTE>(b,b+n),index});cv.notify_one();
}
void record(){
 if(rec==2)return;
 if(rec==1){lock_guard<mutex> l(rm);rec=2;cv.notify_one();return;}
 if(writer.joinable())writer.join();
 HANDLE read,write;SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
 if(!CreatePipe(&read,&write,&sa,N))return;
 SetHandleInformation(write,HANDLE_FLAG_INHERIT,0);
 wstring base=stamp(),vid=base+L".video.mp4",pcm=base+L".pcm",out=base+L".mp4";
 HANDLE p=launch(L"-f rawvideo -pixel_format yuyv422 -video_size 1920x1080 -framerate 60 -i pipe:0 -pix_fmt yuv420p -c:v h264_amf -quality speed -b:v 24M -colorspace bt709 -movflags +faststart "+q(vid),read);
 CloseHandle(read);if(!p){CloseHandle(write);toast(L"Could not start FFmpeg");return;}
 startTime=GetTickCount64();rec=1;
 writer=thread([=]{
 FILE* f=_wfopen(pcm.c_str(),L"wb");int frames=0;bool sound=false,ok=true;
 while(ok){
  unique_lock<mutex> l(rm);cv.wait(l,[]{return !packets.empty()||rec!=1;});
  if(packets.empty())break;
  Packet a=std::move(packets.front());packets.pop_front();l.unlock();
  if(a.index<0){if(f)sound=fwrite(a.data.data(),1,a.data.size(),f)==a.data.size();continue;}
  while(frames<=a.index){DWORD written;if(!WriteFile(write,a.data.data(),N,&written,NULL)||written!=N){ok=false;break;}frames++;}
 }
 {lock_guard<mutex> l(rm);rec=2;packets.clear();}
 if(f)fclose(f);CloseHandle(write);
 ok=done(p)&&ok&&frames>0;
 if(ok&&sound){
 ok=done(launch(L"-i "+q(vid)+L" -f s16le -ar "+to_wstring(rate)+L" -ac 2 -i "+q(pcm)+L" -c:v copy -c:a aac -b:a 192k -movflags +faststart "+q(out)));
 if(ok)DeleteFileW(vid.c_str());
 }else if(ok)ok=MoveFileW(vid.c_str(),out.c_str());
 if(ok||!sound)DeleteFileW(pcm.c_str());
 rec=0;PostMessage(win,WM_APP+2,ok,sound);
 });
}
void monitor(Model model){
 WAVEINCAPSW caps;UINT id=0;
 for(;id<waveInGetNumDevs();id++)if(!waveInGetDevCapsW(id,&caps,sizeof caps)&&identify(caps.szPname)==model)break;
 if(id==waveInGetNumDevs()){audioState=-1;return;}
 HANDLE ev=CreateEvent(NULL,FALSE,FALSE,NULL);
 HWAVEIN in=NULL;HWAVEOUT out=NULL;
 WAVEFORMATEX fmt={WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
 if(waveInOpen(&in,id,&fmt,(DWORD_PTR)ev,0,CALLBACK_EVENT)){
 fmt.nSamplesPerSec=44100;fmt.nAvgBytesPerSec=176400;
 if(waveInOpen(&in,id,&fmt,(DWORD_PTR)ev,0,CALLBACK_EVENT)){CloseHandle(ev);audioState=-1;return;}
 }
 rate=fmt.nSamplesPerSec;
 waveOutOpen(&out,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL);
 WAVEHDR a[16]={},b[4]={};short x[16][960],y[4][960];
 for(int i=0;i<16;i++){a[i].lpData=(char*)x[i];a[i].dwBufferLength=rate/100*4;waveInPrepareHeader(in,a+i,sizeof(WAVEHDR));waveInAddBuffer(in,a+i,sizeof(WAVEHDR));}
 if(out)for(int i=0;i<4;i++){b[i].lpData=(char*)y[i];b[i].dwBufferLength=rate/100*4;waveOutPrepareHeader(out,b+i,sizeof(WAVEHDR));}
 waveInStart(in);audioState=out?1:-2;
 int i=0,j=0;
 while(!quit){
 WaitForSingleObject(ev,40);
 while(a[i].dwFlags&WHDR_DONE){
 int n=a[i].dwBytesRecorded/2,m=0,v=volume;
 enqueue((BYTE*)x[i],n*2,false);
 bool play=out&&!(b[j].dwFlags&WHDR_INQUEUE)&&v;
 for(int k=0;k<n;k++){m=max(m,abs((int)x[i][k]));if(play)y[j][k]=x[i][k]*v/100;}
 peak=max(peak.load(),m);
 if(play){b[j].dwBufferLength=n*2;if(waveOutWrite(out,b+j,sizeof(WAVEHDR))==MMSYSERR_NOERROR)played++;else audioState=-2;j=(j+1)%4;}
 waveInAddBuffer(in,a+i,sizeof(WAVEHDR));i=(i+1)%16;
 }}
 waveInReset(in);for(auto& h:a)waveInUnprepareHeader(in,&h,sizeof h);waveInClose(in);CloseHandle(ev);
 if(out){waveOutReset(out);for(auto& h:b)waveOutUnprepareHeader(out,&h,sizeof h);waveOutClose(out);}
}


ID3D11Device* dev;ID3D11DeviceContext* ctx;IDXGISwapChain1* chain;
ID3D11Texture2D* tex;ID3D11RenderTargetView* target;
ID3D11ShaderResourceView* srv;ID3D11VertexShader* vs;ID3D11PixelShader* ps;
int vw,vh;
int saturation=100,contrastPct=100,slider=-1,generated=0,genRate=0;
int frameGen=0;
bool kira=false,adjust=false,haveLast=false,duplicate=false;
ULONGLONG musicStart;
int topSize(){return adjust?128:64;}
ID3D11Texture2D* oldTex;ID3D11RenderTargetView* motionTarget;
ID3D11ShaderResourceView *oldSRV,*motionSRV;
ID3D11PixelShader* motionPS;ID3D11Buffer* settings;
vector<BYTE> lastLuma(1920*1080/64);
// Compare sparse luma samples across the frame. One coherent pan estimate
// avoids independent search results on repetitive scenery.
bool benchmark=false;
int panX=0,panY=0;
int cameraMotion(const BYTE* src,bool search){
 static int position[320]={};static BYTE prior[320]={};
 if(!position[0])for(int i=0;i<320;i++){
  int x=48+(i%20)*90+(i*37%64),y=48+(i/20)*61+(i*29%48);
  position[i]=2*(y*W+x);
 }
 auto error=[&](int x,int y,int bound){
  int cost=abs(x)+abs(y),off=4*(x+y*W);
  for(int i=0;i<320;i++){
   cost+=min(64,abs(int(src[position[i]+off])-prior[i]));
   if(cost>=bound)break;
  }
  return cost;
 };
 int best=error(0,0,100000);panX=panY=0;
 if(search&&best>320){
  int initial=best;
  for(int y=-16;y<=16;y++)for(int x=-20;x<=20;x++){
   int e=error(x,y,best);
   if(e<best){best=e;panX=x;panY=y;}
  }
  if(best*10>initial*9){panX=panY=0;best=initial;}
 }
 for(int i=0;i<320;i++)prior[i]=src[position[i]];
 return best;
}
bool interpolate(BYTE* src){
 static int pairs=0;static bool lastChange=false;
 static LARGE_INTEGER last={},frequency={};
 if(!frameGen){haveLast=false;return false;}
 if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
 LARGE_INTEGER now;QueryPerformanceCounter(&now);
 if(!benchmark&&(now.QuadPart-last.QuadPart)*1000>frequency.QuadPart*45)haveLast=false;
 last=now;
 if(!haveLast){duplicate=false;lastChange=false;pairs=0;}
 int changed=0,k=0;
 for(int y=3;y<H;y+=8)for(int x=3;x<W;x+=8){
  BYTE v=src[(y*W+x)*2];
  changed+=abs(v-lastLuma[k])>3;lastLuma[k++]=v;
 }
 bool same=haveLast&&changed<32;
 if(!same&&haveLast){
  if(duplicate)pairs=min(3,pairs+1);
  else if(lastChange)pairs=0;
 }
 bool mid=haveLast&&duplicate&&!same&&pairs>=2;
 int residual=cameraMotion(src,mid&&(frameGen==1||changed>18000));
 if(mid&&changed>18000&&residual>320*23){mid=false;pairs=0;}
 lastChange=haveLast&&!same;duplicate=same;haveLast=true;return mid;
}
#define CHECK(a) if(FAILED(a))return false
bool gpu(){
 CHECK(D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,0,NULL,0,D3D11_SDK_VERSION,&dev,NULL,&ctx));
 IDXGIDevice1* dx;CHECK(dev->QueryInterface(IID_PPV_ARGS(&dx)));dx->SetMaximumFrameLatency(1);
 IDXGIAdapter* ad;CHECK(dx->GetAdapter(&ad));IDXGIFactory2* fac;CHECK(ad->GetParent(IID_PPV_ARGS(&fac)));
 DXGI_SWAP_CHAIN_DESC1 sd={};sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM;sd.SampleDesc.Count=1;sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;sd.BufferCount=2;sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
 CHECK(fac->CreateSwapChainForHwnd(dev,view,&sd,NULL,NULL,&chain));fac->MakeWindowAssociation(win,DXGI_MWA_NO_ALT_ENTER);drop(fac);drop(ad);drop(dx);
 D3D11_TEXTURE2D_DESC t={};t.Width=W/2;t.Height=H;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;t.Format=sd.Format;t.Usage=D3D11_USAGE_DYNAMIC;t.BindFlags=D3D11_BIND_SHADER_RESOURCE;t.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
 CHECK(dev->CreateTexture2D(&t,NULL,&tex));CHECK(dev->CreateShaderResourceView(tex,NULL,&srv));
 CHECK(dev->CreateTexture2D(&t,NULL,&oldTex));CHECK(dev->CreateShaderResourceView(oldTex,NULL,&oldSRV));
 t.Width=120;t.Height=68;t.Usage=D3D11_USAGE_DEFAULT;t.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;t.CPUAccessFlags=0;t.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
 ID3D11Texture2D* field;CHECK(dev->CreateTexture2D(&t,NULL,&field));
 CHECK(dev->CreateRenderTargetView(field,NULL,&motionTarget));CHECK(dev->CreateShaderResourceView(field,NULL,&motionSRV));drop(field);
 D3D11_BUFFER_DESC bd={};bd.ByteWidth=32;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
 CHECK(dev->CreateBuffer(&bd,NULL,&settings));
 const char* code=R"(
 struct V{float4 pos:SV_POSITION;float2 uv:TEXCOORD;};
 V vert(uint i:SV_VertexID){V o;o.uv=float2((i<<1)&2,i&2);o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);return o;}
 Texture2D src:register(t0);
 Texture2D prev:register(t1);
Texture2D flow:register(t2);
cbuffer Params:register(b0){float sat,contrast,generate,party;float2 camera;float2 pad;};
float luma(Texture2D img,int2 p){
 p=clamp(p,int2(0,0),int2(1919,1079));
 float4 a=img.Load(int3(p.x/2,p.y,0));return (p.x&1)?a.b:a.r;
}
float cost(int2 c,int2 d){
 float err=0;
 [unroll]for(int i=0;i<16;++i){
 int2 p=c+int2(i%4,i/4)*4-6;
 err+=abs(luma(prev,p-d)-luma(src,p+d));}
 return err+dot(float2(d)-camera,float2(d)-camera)*.00018;
}
float4 motion(V i):SV_TARGET{
 int2 c=int2(i.pos.xy)*16+8;
 int2 best=int2(camera);float baseline=cost(c,0),score=cost(c,best);
 if(baseline<score){score=baseline;best=0;}
 if(score>.05){
 [loop]for(int stepSize=4;stepSize>=1;stepSize/=2){
 int2 origin=best;
 [loop]for(int y=-2;y<=2;y++)[loop]for(int x=-2;x<=2;x++){
 int2 d=origin+int2(x,y)*stepSize;
 float e=cost(c,d);if(e<score){best=d;score=e;}
 }}
 }
 return float4(best,score,baseline);
}
float3 sampleColor(Texture2D img,int2 p){
 p=clamp(p,int2(0,0),int2(1919,1079));
 float4 a=img.Load(int3(p.x/2,p.y,0))*255;
 float y=(((p.x&1)==0?a.r:a.b)-16)/219;
 float u=(a.g-128)/224,v=(a.a-128)/224;
 return float3(y+1.5748*v,y-0.187324*u-0.468124*v,y+1.8556*u);
}
float3 filtered(Texture2D img,int2 a,float2 b){
 return lerp(lerp(sampleColor(img,a),sampleColor(img,a+int2(1,0)),b.x),
             lerp(sampleColor(img,a+int2(0,1)),sampleColor(img,a+1),b.x),b.y);
}
float4 frag(V i):SV_TARGET{
 float2 p=i.uv*float2(1920,1080)-0.5;int2 a=int2(floor(p));float2 b=frac(p);
 float3 col=filtered(src,a,b);
 [branch]if(generate>0.5){
  float3 last=filtered(prev,a,b);
  float3 blend=(last+col)*.5;
  [branch]if(generate>1.5)col=blend;
  else{
   // Bilateral overlap: join estimates from four nearby tile centers
   // using spatial weight, matching quality and local color agreement.
   float2 grid=(p+.5)/16-.5;
   int2 tile=int2(floor(grid));float2 t=smoothstep(0,1,frac(grid));
   float3 sum=0;float weights=0;
   [unroll]for(int j=0;j<4;j++){
    int2 off=int2(j&1,j>>1);
    float4 f=flow.Load(int3(clamp(tile+off,int2(0,0),int2(119,67)),0));
    int2 d=int2(round(f.xy));
    float3 before=filtered(prev,a-d,b),after=filtered(src,a+d,b);
    float mismatch=dot(abs(before-after),float3(.25,.55,.2));
    float2 w=lerp(1-t,t,float2(off));
    float trust=1/(1+f.z*f.z*1.6+mismatch*mismatch*100);
    float weight=w.x*w.y*trust;
    sum+=weight*(before+after)*.5;weights+=weight;
   }
   col=lerp(blend,sum/max(weights,.00001),smoothstep(.025,.26,weights));
  }
 }
 float grey=dot(col,float3(.2126,.7152,.0722));col=(lerp(grey.xxx,col,sat)-.5)*contrast+.5;
 if(party>=0){
 float2 e=min(i.uv,1-i.uv)*float2(1.77778,1);
 float edge=min(e.x,e.y);
 float3 rainbow=.55+.45*cos(6.283185*(float3(0,.667,.333)+i.uv.x*.68+i.uv.y*.35-party*.22));
 float beat=.72+.18*sin(6.283185*party);
 col=lerp(col,rainbow,beat*(.6*exp(-edge*43)+.4*(1-smoothstep(.003,.006,edge))));
 }
 return float4(col,1);
}
 )";
 ID3DBlob* blob;
 CHECK(D3DCompile(code,strlen(code),NULL,NULL,NULL,"vert","vs_5_0",0,0,&blob,NULL));
 CHECK(dev->CreateVertexShader(blob->GetBufferPointer(),blob->GetBufferSize(),NULL,&vs));drop(blob);
 CHECK(D3DCompile(code,strlen(code),NULL,NULL,NULL,"frag","ps_5_0",0,0,&blob,NULL));
 CHECK(dev->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),NULL,&ps));drop(blob);
 CHECK(D3DCompile(code,strlen(code),NULL,NULL,NULL,"motion","ps_5_0",0,0,&blob,NULL));CHECK(dev->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),NULL,&motionPS));drop(blob);
 ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->VSSetShader(vs,NULL,0);ctx->PSSetShader(ps,NULL,0);return true;
}
#include "MotionTest.h"
bool render(BYTE* src){
 RECT r;GetClientRect(view,&r);
 if(!r.right||!r.bottom)return false;
 if(vw!=r.right||vh!=r.bottom||!target){
 ctx->OMSetRenderTargets(0,NULL,NULL);drop(target);
 CHECK(chain->ResizeBuffers(0,r.right,r.bottom,DXGI_FORMAT_UNKNOWN,0));vw=r.right;vh=r.bottom;
 ID3D11Texture2D* buf;CHECK(chain->GetBuffer(0,IID_PPV_ARGS(&buf)));CHECK(dev->CreateRenderTargetView(buf,NULL,&target));drop(buf);
 D3D11_VIEWPORT vp={0,0,(float)vw,(float)vh,0,1};ctx->RSSetViewports(1,&vp);
 }
 bool mid=interpolate(src);D3D11_MAPPED_SUBRESOURCE map;
 CHECK(ctx->Map(tex,0,D3D11_MAP_WRITE_DISCARD,0,&map));
 if(map.RowPitch==W*2)memcpy(map.pData,src,N);else for(int i=0;i<H;i++)memcpy((BYTE*)map.pData+i*map.RowPitch,src+i*W*2,W*2);
 ctx->Unmap(tex,0);
 ID3D11ShaderResourceView* inputs[]={srv,oldSRV,NULL};
 ctx->PSSetShaderResources(0,3,inputs);
 float params[]={saturation*.01f,contrastPct*.01f,mid?float(frameGen):0.f,kira?float((GetTickCount64()-musicStart)%120000)/1000.f:-1.f,float(panX),float(panY),0,0};
 ctx->UpdateSubresource(settings,0,NULL,params,0,0);ctx->PSSetConstantBuffers(0,1,&settings);
 if(mid&&frameGen==1){
 D3D11_VIEWPORT small={0,0,120,68,0,1};ctx->RSSetViewports(1,&small);
 ctx->OMSetRenderTargets(1,&motionTarget,NULL);ctx->PSSetShader(motionPS,NULL,0);ctx->Draw(3,0);
 }
 if(mid)generated++;
 D3D11_VIEWPORT full={0,0,(float)vw,(float)vh,0,1};ctx->RSSetViewports(1,&full);
 ctx->OMSetRenderTargets(1,&target,NULL);ctx->PSSetShaderResources(2,1,&motionSRV);
 ctx->PSSetShader(ps,NULL,0);ctx->Draw(3,0);
 if(sampleOutput&&!readBack())return false;
 std::swap(tex,oldTex);std::swap(srv,oldSRV);
 return SUCCEEDED(chain->Present(frameGen?1:0,0));
}
mutex fm;vector<BYTE> nextFrame(N),current(N);bool ready=false;
atomic<int> received(0);int shown=0;
struct Callback: IUnknown{
 virtual HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample*)=0;
 virtual HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long)=0;
};
struct Grabber:IUnknown{
 virtual HRESULT STDMETHODCALLTYPE SetOneShot(BOOL)=0;
 virtual HRESULT STDMETHODCALLTYPE SetMediaType(const AM_MEDIA_TYPE*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetConnectedMediaType(AM_MEDIA_TYPE*)=0;
 virtual HRESULT STDMETHODCALLTYPE SetBufferSamples(BOOL)=0;
 virtual HRESULT STDMETHODCALLTYPE GetCurrentBuffer(long*,long*)=0;
 virtual HRESULT STDMETHODCALLTYPE GetCurrentSample(IMediaSample**)=0;
 virtual HRESULT STDMETHODCALLTYPE SetCallback(Callback*,long)=0;
};
GUID grabID={0xc1f400a0,0x3f08,0x11d3,{0x9f,0x0b,0,0x60,0x08,0x03,0x9e,0x37}},nullID={0xc1f400a4,0x3f08,0x11d3,{0x9f,0x0b,0,0x60,0x08,0x03,0x9e,0x37}};
GUID igID={0x6b652fff,0x11fe,0x4fce,{0x92,0xad,0x02,0x66,0xb5,0xd7,0xc7,0x8f}},cbID={0x0579154a,0x2b53,0x4994,{0xb0,0xd0,0xe7,0x73,0x14,0x8e,0xff,0x85}};
struct Sink:Callback{
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID ri,void** p){if(ri==IID_IUnknown||ri==cbID){*p=this;return S_OK;}*p=NULL;return E_NOINTERFACE;}
 ULONG STDMETHODCALLTYPE AddRef(){return 2;}ULONG STDMETHODCALLTYPE Release(){return 1;}
 HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample* s){
 BYTE* b;if(FAILED(s->GetPointer(&b)))return S_OK;
 {lock_guard<mutex> l(fm);if(!unpack(video,b,s->GetActualDataLength(),nextFrame.data()))return S_OK;
 enqueue(nextFrame.data(),N,true);if(!ready)PostMessage(win,WM_APP+1,0,0);ready=true;}
 received++;return S_OK;
 }
 HRESULT STDMETHODCALLTYPE BufferCB(double,BYTE*,long){return E_NOTIMPL;}
} sink;
#include "PinAudio.h"
bool embedded=false;
IGraphBuilder* graph;IMediaControl* ctrl;
void stop(){
 if(ctrl)ctrl->Stop();drop(ctrl);drop(graph);pinAudio.close();embedded=false;
}
bool capture(const Device& d){
 IBaseFilter* cam=nullptr;devices(d.id,&cam);if(!cam)return false;
 CHECK(CoCreateInstance(CLSID_FilterGraph,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&graph)));
 HRESULT added=graph->AddFilter(cam,d.name.c_str());cam->Release();CHECK(added);
 ICaptureGraphBuilder2* build;
 CHECK(CoCreateInstance(CLSID_CaptureGraphBuilder2,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&build)));build->SetFiltergraph(graph);
 IAMStreamConfig* cfg=NULL;build->FindInterface(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,cam,IID_IAMStreamConfig,(void**)&cfg);
 if(!cfg){drop(build);return false;}
 bool ok=configure(cfg);
 drop(cfg);if(!ok){drop(build);return false;}
 IBaseFilter *g,*end;Grabber* grab;
 CHECK(CoCreateInstance(grabID,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&g)));
 CHECK(graph->AddFilter(g,L"Latest"));g->Release();
 CHECK(g->QueryInterface(igID,(void**)&grab));AM_MEDIA_TYPE mt={};mt.majortype=MEDIATYPE_Video;mt.subtype=GUID_NULL;mt.formattype=GUID_NULL;
 grab->SetMediaType(&mt);grab->SetBufferSamples(FALSE);grab->SetCallback(&sink,0);drop(grab);
 CHECK(CoCreateInstance(nullID,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&end)));CHECK(graph->AddFilter(end,L"Output"));end->Release();
 HRESULT hr=build->RenderStream(&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,cam,g,end);drop(build);CHECK(hr);
 CHECK(g->QueryInterface(igID,(void**)&grab));
 AM_MEDIA_TYPE connected={};hr=grab->GetConnectedMediaType(&connected);drop(grab);CHECK(hr);
 video=describe(connected);CoTaskMemFree(connected.pbFormat);drop(connected.pUnk);
 if(!video.format)return false;
 if(d.model==HD60S)embedded=pinAudio.connect(graph,cam);
 IMediaFilter* mf;CHECK(graph->QueryInterface(IID_PPV_ARGS(&mf)));mf->SetSyncSource(NULL);drop(mf);
 CHECK(graph->QueryInterface(IID_PPV_ARGS(&ctrl)));CHECK(ctrl->Run());return true;
}


int width,height,hover=-1,lastVol=60,meter=0,mode=0,fps=0,inputFps=0;
bool live=false,dragging=false;
RECT bounds[20],prior;
WINDOWPLACEMENT place={sizeof(place)};
const DWORD bg=0xff0c0e13,panel=0xff191d26,ink=0xfff2f5fc,dim=0xff9fa8bb,mint=0xff60f4ce,red=0xffff546c;
void box(Graphics& g,int x,int y,int w,int h,DWORD c,int r=0){
 if(w<=0||h<=0)return;SolidBrush brush{Color(c)};
 if(!r){g.FillRectangle(&brush,x,y,w,h);return;}
 int a=r*2;GraphicsPath path;path.AddArc(x,y,a,a,180,90);path.AddArc(x+w-a,y,a,a,270,90);path.AddArc(x+w-a,y+h-a,a,a,0,90);path.AddArc(x,y+h-a,a,a,90,90);path.CloseFigure();g.FillPath(&brush,&path);
}
void label(Graphics& g,wstring s,int x,int y,int size,DWORD c,bool bold=false,bool center=false,bool symbol=false){
 Font f(symbol?L"Segoe MDL2 Assets":L"Segoe UI",(REAL)size,bold?FontStyleBold:FontStyleRegular,UnitPixel);
 StringFormat fmt;fmt.SetAlignment(center?StringAlignmentCenter:StringAlignmentNear);fmt.SetLineAlignment(StringAlignmentCenter);fmt.SetFormatFlags(StringFormatFlagsNoWrap);
 SolidBrush br{Color(c)};g.DrawString(s.c_str(),-1,&f,PointF((float)x,(float)y),&fmt,&br);
}
void icon(Graphics& g,int id,int x,int y,wstring s,DWORD color=ink){
 bounds[id]={x-19,y-19,x+19,y+19};if(hover==id)box(g,x-18,y-18,36,36,id==5?red:0xff2b303e,9);
 label(g,s,x,y,17,color,false,true,true);
}
void paint(HDC dc){
 if(mode){RECT r={0,0,width,height};FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));return;}
 // Draw only the control strips, keeping the video surface independent.
 for(int strip=0;strip<2;strip++){
 int y0=strip?height-104:0,h=strip?104:topSize();
 Bitmap bmp(width,h,PixelFormat32bppPARGB);Graphics g(&bmp);g.Clear(Color(bg));g.SetSmoothingMode(SmoothingModeAntiAlias);g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
 if(!strip){
 bounds[0]={12,8,64,56};box(g,20,14,36,36,hover==0?ink:mint,11);
 Pen p(Color(bg),4);g.DrawLine(&p,28,39,36,25);g.DrawLine(&p,38,39,46,25);g.DrawLine(&p,32,26,46,26);
 label(g,width<960?L"Trevor’s PS5":width<1150?L"Trevor’s Ultimate App":title,67,31,width<960?16:18,ink,true);
 int base=width-592;
 auto chip=[&](int id,int x,int w,wstring s,bool on,DWORD color){
 bounds[id]={x,13,x+w,51};box(g,x,13,w,38,on?color:hover==id?0xff313749:panel,12);
 label(g,s,x+w/2,32,14,on?bg:ink,true,true);
 };
 chip(13,base,130,frameGen==1?L"Gen · Motion":frameGen==2?L"Gen · Blend":L"Frame Gen  OFF",frameGen,mint);
 chip(14,base+138,106,L"Kira mode",kira,0xffff92e1);
 chip(15,base+252,86,L"Color",adjust,0xffb8a2ff);
 if(adjust){
 box(g,0,64,width,64,0xff12151e);
 int span=(width-144)/2;
 for(int n=0;n<2;n++){
 int x=20+n*span,v=n?contrastPct:saturation;
 label(g,n?L"Contrast":L"Saturation",x,95,14,ink,true);
 int st=x+92,len=span-174;
 bounds[16+n]={st,76,st+len,116};
 box(g,st,94,len,4,0xff363d4c,2);
 int z=len*v/200;if(z>=4)box(g,st,94,z,4,mint,2);
 box(g,st+z-7,89,14,14,ink,7);label(g,to_wstring(v)+L"%",st+len+14,95,14,mint,true);
 }
 bounds[18]={width-111,78,width-19,114};box(g,width-111,78,92,36,hover==18?0xff333949:panel,10);label(g,L"Reset",width-65,96,14,ink,true,true);
 }else for(int i=16;i<=18;i++)bounds[i]={};
 icon(g,1,width-217,32,L"\ue838");icon(g,2,width-175,32,L"\ue897");
 box(g,width-149,21,1,22,0xff313642);
 icon(g,3,width-117,32,L"\ue921");icon(g,4,width-74,32,IsZoomed(win)?L"\ue923":L"\ue922");icon(g,5,width-31,32,L"\ue8bb");
 }else{
 int y=68,c=width/2;
 box(g,0,0,width,1,0xff242934);
 box(g,22,17,8,8,live?mint:red,4);
 bounds[19]={10,3,138,39};
 label(g,active==Auto?L"Select card":names[active],38,21,14,hover==19?ink:live?mint:dim,true);
 label(g,L"\ue70d",121,22,11,dim,false,true,true);
 if(live)label(g,(width>960?L"1080p  /  ":L"")+to_wstring(fps)+L" fps",142,21,13,dim,true);
 wstring tip=GetTickCount64()<until?notice:L"";
 if(tip.empty()&&hover>0){
 const wchar_t* hints[]={L"",L"Open captures",L"Keyboard shortcuts",L"Minimize",L"Maximize / restore",L"Close",L"Mute monitor   ·   M",L"Monitor volume",L"Start / stop recording   ·   R",L"Save screenshot   ·   S",L"Hide controls   ·   C to return",L"Fullscreen   ·   F11",L"Reconnect card   ·   F5",L"G   ·   Motion / Blend / Off",L"Rainbow + music   ·   K",L"Adjust preview   ·   V",L"Saturation",L"Contrast",L"Restore neutral color",L"Choose capture card   ·   D"};
 tip=hints[hover];}
 if(tip.empty()&&!live)tip=L"Choose a card (D) or retry (F5)";
 if(tip.empty()&&audioState<0)tip=L"Audio unavailable   ·   Press F5";
 label(g,tip,c,20,13,ink,true,true);
 label(g,live?(frameGen?to_wstring(genRate)+L" GEN FPS":L"LOW LATENCY"):L"RECONNECT",width-106,21,12,dim,true,true);
 icon(g,12,width-32,21,L"\ue72c",dim);
 icon(g,6,37,y,volume?L"\ue767":L"\ue74f",volume?ink:red);
 bounds[7]={62,y-19,198,y+19};box(g,66,y-2,128,4,0xff363d4c,2);
 int l=128*volume/100;if(l>4)box(g,66,y-2,l,4,mint,2);
 box(g,60+l,y-6,12,12,ink,6);label(g,to_wstring(volume.load())+L"%",205,y,14,ink,true);
 if(width>970)for(int i=0;i<14;i++)box(g,263+i*5,y-8,3,16,i<meter?(i>11?0xffffce72:mint):0xff303541,1);
 int x=c-112;bounds[8]={x,y-23,x+166,y+23};
 box(g,x,y-23,166,46,rec?0xff47202d:hover==8?0xff87ffe3:mint,15);
 box(g,x+19,y-8,16,16,rec?red:bg,rec?4:8);
 int seconds=(int)((GetTickCount64()-startTime)/1000);
 wchar_t tm[64];swprintf(tm,64,L"Stop  %02d:%02d",seconds/60,seconds%60);
 label(g,rec==1?tm:rec==2?L"Saving…":L"Record",x+95,y,16,rec?ink:bg,true,true);
 box(g,c+66,y-23,46,46,panel,14);icon(g,9,c+89,y,L"\ue722");
 x=width-222;bounds[10]={x,y-22,x+140,y+22};box(g,x,y-22,140,44,hover==10?0xff2d3443:panel,13);
 label(g,L"\ue7f4",x+23,y,17,mint,false,true,true);label(g,L"Clean view",x+41,y,14,ink,true);
 icon(g,11,width-43,y,L"\ue740");
 }
 if(strip){
  for(int id=6;id<=12;id++)OffsetRect(&bounds[id],0,y0);
  OffsetRect(&bounds[19],0,y0);
 }
 Graphics screen(dc);screen.DrawImage(&bmp,0,y0);
 }
 RECT mid={0,topSize(),width,height-104};FillRect(dc,&mid,(HBRUSH)GetStockObject(BLACK_BRUSH));
}
void layout(){
 RECT r;GetClientRect(win,&r);width=r.right;height=r.bottom;if(!width||!height)return;
 int h=height-(mode?0:topSize()+104),w=min(width,h*16/9);int hh=w*9/16;
 MoveWindow(view,(width-w)/2,(mode?0:topSize())+(h-hh)/2,w,hh,TRUE);
 InvalidateRect(win,NULL,FALSE);
}
void change(int m){
 if(m==mode)m=0;
 if(mode==2){SetWindowLong(win,GWL_STYLE,WS_POPUP|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_VISIBLE|WS_CLIPCHILDREN);SetWindowPlacement(win,&place);}
 if(mode==1&&prior.right&&!IsZoomed(win)){SetWindowPos(win,NULL,prior.left,prior.top,prior.right-prior.left,prior.bottom-prior.top,SWP_NOZORDER);}
 mode=m;hover=-1;
 if(mode==1){prior={};if(!IsZoomed(win)){
 GetWindowRect(win,&prior);int w=min(width,height*16/9),h=w*9/16;
 SetWindowPos(win,NULL,prior.left+(width-w)/2,prior.top+(height-h)/2,w,h,SWP_NOZORDER);
 }}
 if(mode==2){
 GetWindowPlacement(win,&place);MONITORINFO mi={sizeof(mi)};GetMonitorInfo(MonitorFromWindow(win,MONITOR_DEFAULTTONEAREST),&mi);
 RECT r=mi.rcMonitor;SetWindowLong(win,GWL_STYLE,WS_POPUP|WS_VISIBLE|WS_CLIPCHILDREN);
 SetWindowPos(win,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_FRAMECHANGED);
 }
 layout();
}
atomic<bool> snapping(false);
thread snap;
void screenshot(){
 if(snapping||!live)return;
 if(snap.joinable())snap.join();
 snapping=true; snap=thread([data=current]{
 wstring file=stamp(),raw=file+L".raw";FILE* f=_wfopen(raw.c_str(),L"wb");bool ok=false;
 if(f){fwrite(data.data(),1,N,f);fclose(f);
 ok=done(launch(L"-f rawvideo -pixel_format yuyv422 -video_size 1920x1080 -i "+q(raw)+L" -vf scale=in_color_matrix=bt709 -frames:v 1 -update 1 "+q(file+L".png")));DeleteFileW(raw.c_str());}
 snapping=false;PostMessage(win,WM_APP+3,ok,0);
 });
}
thread audio;
void reconnect(){
 if(rec){toast(L"Stop recording first");return;}
 stop();quit=true;if(audio.joinable())audio.join();quit=false;audioState=0;
 live=false;received=0;shown=0;peak=0;active=Auto;haveLast=false;duplicate=false;
 ShowWindow(view,SW_HIDE);
 {lock_guard<mutex> guard(fm);ready=false;}
 for(const auto& d:devices()){
  if(!selected.empty()&&selected!=d.id)continue;
  if(capture(d)){active=d.model;if(!embedded)audio=thread(monitor,active);toast(d.name);return;}
  stop();
 }
 toast(L"No signal   ·   D to choose card");
}
void chooseCard(){
 if(rec){toast(L"Stop recording first");return;}
 auto list=devices();HMENU menu=CreatePopupMenu();
 AppendMenu(menu,MF_STRING|(selected.empty()?MF_CHECKED:0),1,L"Auto-detect");
 for(int i=0;i<(int)list.size();i++)AppendMenu(menu,MF_STRING|(selected==list[i].id?MF_CHECKED:0),10+i,list[i].name.c_str());
 AppendMenu(menu,MF_SEPARATOR,0,NULL);
 AppendMenu(menu,MF_STRING,2,L"HD60 S driver setup…");
 POINT p={20,height-102};ClientToScreen(win,&p);
 int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_BOTTOMALIGN,p.x,p.y,0,win,NULL);DestroyMenu(menu);
 if(!id)return;
 if(id==2){ShellExecute(win,L"open",L"https://help.elgato.com/hc/en-us/articles/360027961152-Elgato-Hardware-Drivers",NULL,NULL,SW_SHOW);return;}
 selected=id==1?wstring():list.at(id-10).id;reconnect();
}
void action(int id){
 switch(id){
 case 0:toast(L"Kira and Kai got big butts");break;
 case 1:ShellExecute(win,L"open",dir.c_str(),NULL,NULL,SW_SHOW);break;
 case 2:MessageBox(win,L"Share this window in your chat app, then press C to hide the controls.\n\nC     Clean view  /  return\nF11  Fullscreen  /  return\nEsc  Show controls\nM    Mute game playback\nR     Start or stop MP4 recording\nS     Save a PNG screenshot\nG     Frame Gen cycles Motion, Blend, Off (30 fps on 60 Hz)\n       Motion estimates movement. Blend softens fast pans.\nK     Kira mode (rainbow and music)\nV     Saturation and contrast\nD     Choose capture card or HD60 S driver setup\nF5   Reconnect video and audio\n\nEffects apply to the preview only.\n\nDouble-click the picture for fullscreen.\nShift + drag to move clean view.\nMonitor volume does not change recorded audio.\n\nCaptures are saved in Videos \\ Trevor PS5.",title,MB_OK);break;
 case 3:ShowWindow(win,SW_MINIMIZE);break;
 case 4:ShowWindow(win,IsZoomed(win)?SW_RESTORE:SW_MAXIMIZE);break;
 case 5:PostMessage(win,WM_CLOSE,0,0);break;
 case 6:if(volume){lastVol=volume;volume=0;}else volume=lastVol;break;
 case 8:if(live||rec)record();break;
 case 9:screenshot();break;
 case 10:change(1);break;
 case 11:change(2);break;
 case 13:frameGen=(frameGen+1)%3;haveLast=false;duplicate=false;genRate=generated=0;toast(frameGen==1?L"Motion   ·   VSync":frameGen==2?L"Blend   ·   VSync":L"Native preview");break;
 case 14:
 if(kira){PlaySoundW(NULL,NULL,0);kira=false;}
 else{musicStart=GetTickCount64();kira=PlaySoundW(MAKEINTRESOURCEW(101),GetModuleHandle(NULL),SND_RESOURCE|SND_ASYNC|SND_LOOP|SND_NODEFAULT);if(!kira)toast(L"Music playback unavailable");}
 break;
 case 15:adjust=!adjust;layout();break;
 case 18:saturation=contrastPct=100;break;
 case 19:chooseCard();break;
 case 12:reconnect();break;
 }
 InvalidateRect(win,NULL,FALSE);
}


int hit(int x,int y){if(!mode)for(int i=0;i<20;i++)if(PtInRect(bounds+i,{x,y}))return i;return -1;}
bool test=false,frameCheck=false;
ULONGLONG tick,lastFrame,lastMove;
int total=0,rateCount=0,highPeak=0;
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
 int x=(short)LOWORD(l),y=(short)HIWORD(l);
 switch(msg){
 case WM_NCCALCSIZE:return 0;
 case WM_GETMINMAXINFO:{
 auto m=(MINMAXINFO*)l;m->ptMinTrackSize={820,mode?460:540};
 MONITORINFO mi={sizeof(mi)};GetMonitorInfo(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&mi);
 m->ptMaxPosition={mi.rcWork.left-mi.rcMonitor.left,mi.rcWork.top-mi.rcMonitor.top};
 m->ptMaxSize={mi.rcWork.right-mi.rcWork.left,mi.rcWork.bottom-mi.rcWork.top};return 0;}
 case WM_NCHITTEST:{
 POINT pt={x,y};ScreenToClient(h,&pt);x=pt.x;y=pt.y;
 if(mode!=2&&!IsZoomed(h)){
 if(y<6)return x<10?HTTOPLEFT:x>width-10?HTTOPRIGHT:HTTOP;
 if(y>height-6)return x<10?HTBOTTOMLEFT:x>width-10?HTBOTTOMRIGHT:HTBOTTOM;
 if(x<5)return HTLEFT;if(x>width-5)return HTRIGHT;}
 if(mode==1&&GetKeyState(VK_SHIFT)<0)return HTCAPTION;if(!mode&&y<64&&hit(x,y)<0)return HTCAPTION;return HTCLIENT;}
 case WM_SIZE:if(view&&w!=SIZE_MINIMIZED)layout();return 0;
 case WM_ERASEBKGND:return 1;
 case WM_PAINT:{PAINTSTRUCT p;HDC dc=BeginPaint(h,&p);if(width&&height)paint(dc);EndPaint(h,&p);return 0;}
 case WM_LBUTTONDBLCLK:if(mode||hit(x,y)<0)change(2);return 0;
 case WM_RBUTTONUP:if(mode)change(0);return 0;
 case WM_LBUTTONDOWN:{
 int id=hit(x,y);slider=id;if(id!=7&&id!=16&&id!=17){if(id>=0)action(id);return 0;}dragging=true;SetCapture(win);}
 [[fallthrough]];
 case WM_MOUSEMOVE:
 lastMove=GetTickCount64();hover=hit(x,y);SetCursor(LoadCursor(NULL,hover>=0?IDC_HAND:IDC_ARROW));
 if(dragging){if(slider==7){volume=clamp(((x-66)*100+64)/128,0,100);RECT bottom={0,height-104,width,height};InvalidateRect(win,&bottom,FALSE);}else if(slider==16||slider==17){auto r=bounds[slider];if(r.right>r.left)(slider==16?saturation:contrastPct)=clamp(int((x-r.left)*200/(r.right-r.left)),0,200);InvalidateRect(win,NULL,FALSE);}}return 0;
 case WM_LBUTTONUP:dragging=false;ReleaseCapture();return 0;
 case WM_CAPTURECHANGED:dragging=false;return 0;
 case WM_KEYDOWN:if(l&(1<<30))return 0;
 switch(w){case 'D':action(19);break;case VK_ESCAPE:change(0);break;case 'G':action(13);break;case 'K':action(14);break;case 'V':action(15);break;case VK_F11:action(11);break;case 'C':action(10);break;case 'M':action(6);break;case 'R':action(8);break;case 'S':action(9);break;case VK_F5:action(12);break;case VK_F1:action(2);break;}return 0;
 case WM_APP+1:{
 {lock_guard<mutex> guard(fm);if(!ready)return 0;current.swap(nextFrame);ready=false;}
 lastFrame=GetTickCount64();live=true;
 if(test&&total>=2&&total<(frameCheck?14:7)){static int idx=0;int offset=(idx++/2)*8;
 for(int y=0;y<H;y++){BYTE* row=current.data()+y*W*2;for(int x=0;x<W;x++){row[x*2]=((x+offset)/60+y/60)%2?210:32;row[x*2+1]=128;}}}if(IsIconic(h))haveLast=false;else if(render(current.data()))shown++;return 0;}
 case WM_APP+2:toast(w?(l?L"Clip saved":L"Clip saved without audio"):L"Recording failed   ·   Check Videos");return 0;
 case WM_APP+3:toast(w?L"Screenshot saved":L"Screenshot failed");return 0;
 case WM_TIMER:{
 static ULONGLONG lastTimer=0;
 auto now=GetTickCount64();if(now-lastTimer<70)return 0;lastTimer=now;
 int pk=peak.exchange(0);highPeak=max(pk,highPeak);
 meter=max(meter-2,(int)(14*sqrt(pk/32768.0)));
 if(now-lastFrame>1200&&live){live=false;if(rec==1)record();if(mode)change(0);ShowWindow(view,SW_HIDE);}
 if(live&&!IsWindowVisible(view))ShowWindow(view,SW_SHOWNA);
 if(now-tick>=1000){
 fps=(int)round(shown*1000.0/(now-tick));inputFps=(int)round(received.exchange(0)*1000.0/(now-tick));genRate=(int)round(generated*1000.0/(now-tick));generated=0;tick=now;shown=0;
 if(test){
 FILE* f=_wfopen(L"verify.txt",L"a");if(f){fprintf(f,"in=%d presented=%d audio=%d hz=%d peak=%d rec=%d audioBuffers=%d generated=%d kira=%d genMode=%d size=%dx%d\n",inputFps,fps,audioState.load(),rate,highPeak,rec.load(),played.load(),genRate,int(kira),frameGen,vw,vh);fclose(f);}
 total++;
 if(frameCheck){
  if(total==1)action(13);
  if(total==5)change(2);
  if(total==9)action(13);
  if(total==12)change(0);
  if(total==15)PostMessage(h,WM_CLOSE,0,0);
 }else{
 if(total==1){action(13);action(14);action(15);saturation=135;contrastPct=112;}if(total==7){action(18);action(15);action(14);}if(total==8)change(1);if(total==10)change(0);if(total==11)PostMessage(h,WM_CLOSE,0,0);}
 }}
 if(mode&&now-lastMove>1700&&GetForegroundWindow()==win){POINT pt;GetCursorPos(&pt);if(WindowFromPoint(pt)==win||WindowFromPoint(pt)==view)SetCursor(NULL);}
 if(!mode&&!IsIconic(h)){RECT a={0,0,width,topSize()},b={0,height-104,width,height};InvalidateRect(h,&a,FALSE);InvalidateRect(h,&b,FALSE);}
 return 0;}
 case WM_CLOSE:if(rec==1)record();DestroyWindow(h);return 0;
 case WM_DESTROY:PostQuitMessage(0);return 0;
 }
 return DefWindowProc(h,msg,w,l);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR args,int){
 if(wcsstr(args,L"--cards-test"))return cardTests();
 test=wcsstr(args,L"--verify")!=nullptr;
 frameCheck=wcsstr(args,L"--verify-frames")!=nullptr;if(frameCheck)volume=0;
 bool controls=wcsstr(args,L"--controls-test")!=nullptr;
 bool measure=wcsstr(args,L"--motion-test")!=nullptr;
 HWND old=(measure||controls)?NULL:FindWindow(L"TrevorNeoMain",NULL);if(old){ShowWindow(old,SW_RESTORE);SetForegroundWindow(old);return 0;}
 SetProcessDPIAware();CoInitializeEx(NULL,COINIT_MULTITHREADED);ULONG_PTR token;GdiplusStartupInput startup;GdiplusStartup(&token,&startup,NULL);
 wchar_t path[MAX_PATH];SHGetFolderPath(NULL,CSIDL_MYVIDEO|CSIDL_FLAG_CREATE,NULL,0,path);dir=wstring(path)+L"\\Trevor PS5";if(test){GetCurrentDirectory(MAX_PATH,path);dir=path;}CreateDirectory(dir.c_str(),NULL);
 WNDCLASS wc={};wc.style=CS_DBLCLKS;wc.hInstance=inst;wc.lpfnWndProc=proc;wc.lpszClassName=L"TrevorNeoMain";wc.hCursor=LoadCursor(NULL,IDC_ARROW);wc.hIcon=LoadIcon(inst,MAKEINTRESOURCE(1));RegisterClass(&wc);
 RECT area;SystemParametersInfo(SPI_GETWORKAREA,0,&area,0);
 int a=min(1320L,min(area.right-area.left-72,(area.bottom-area.top-230)*16/9)),b=a*9/16+168;
 win=CreateWindow(wc.lpszClassName,title,WS_POPUP|WS_THICKFRAME|WS_MINIMIZEBOX|WS_MAXIMIZEBOX|WS_CLIPCHILDREN,(area.right+area.left-a)/2,(area.top+area.bottom-b)/2,a,b,NULL,NULL,inst,NULL);
 view=CreateWindow(L"STATIC",NULL,WS_CHILD|WS_DISABLED|SS_BLACKRECT,0,0,320,180,win,NULL,inst,NULL);
 layout();
 if(controls){
  for(int size:{820,1320,1920}){
   SetWindowPos(win,NULL,0,0,size,size*9/16+168,SWP_NOACTIVATE);layout();
   HDC dc=GetDC(win);paint(dc);ReleaseDC(win,dc);
   int y=height-36;
   if(hit(37,y)!=6||hit(194,y)!=7||hit(width/2,y)!=8||hit(width/2+89,y)!=9||
      hit(width-150,y)!=10||hit(width-43,y)!=11||hit(width-32,height-83)!=12||hit(63,height-83)!=19)return 4;
   SendMessage(win,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(66,y));if(volume!=0)return 5;
   SendMessage(win,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(130,y));if(volume!=50)return 6;
   SendMessage(win,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(194,y));if(volume!=100)return 7;
   SendMessage(win,WM_LBUTTONUP,0,MAKELPARAM(194,y));
   SendMessage(win,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(37,y));if(volume!=0)return 8;
   SendMessage(win,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(37,y));if(volume!=100)return 9;
  }
  return 0;
 }
 if(measure){benchmark=true;if(!gpu())return 14;return motionTest(wcsstr(args,L"blend")?2:1);}
 ShowWindow(win,SW_SHOW);
 if(!gpu()){if(test){FILE* f=_wfopen(L"verify.txt",L"a");fprintf(f,"shader failed");fclose(f);return 1;}MessageBox(win,L"Direct3D initialization failed.",title,MB_OK);return 1;}
 reconnect();tick=GetTickCount64();SetTimer(win,1,100,NULL);
 // VSync can leave a new frame posted after every Present. Windows normally
 // prioritizes posted messages over input, paint and timer messages.
 MSG msg;ULONGLONG serviced=0;
 while(GetMessage(&msg,NULL,0,0)>0){
  TranslateMessage(&msg);DispatchMessage(&msg);
  if(msg.message!=WM_APP+1||!frameGen)continue;
  MSG input;
  for(int n=0;n<16&&PeekMessage(&input,NULL,0,0,PM_REMOVE|PM_QS_INPUT);n++){
   if(input.message==WM_QUIT){PostQuitMessage((int)input.wParam);break;}
   TranslateMessage(&input);DispatchMessage(&input);
  }
  auto now=GetTickCount64();
  if(now-serviced>=100){
   serviced=now;SendMessage(win,WM_TIMER,1,0);
   if(!mode)UpdateWindow(win);
  }
 }
 quit=true;stop();if(audio.joinable())audio.join();if(writer.joinable())writer.join();if(snap.joinable())snap.join();
 PlaySoundW(NULL,NULL,0);drop(oldTex);drop(oldSRV);drop(motionTarget);drop(motionSRV);drop(motionPS);drop(settings);drop(target);drop(chain);drop(srv);drop(tex);drop(vs);drop(ps);drop(ctx);drop(dev);GdiplusShutdown(token);CoUninitialize();return 0;
}
