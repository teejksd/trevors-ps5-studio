#pragma once
// Compare an interpolated image to the known midpoint of a synthetic pan.
// Read back before Present so the test does not depend on desktop capture.
static bool sampleOutput=false;
static vector<BYTE> result;
static bool readBack(){
 ID3D11Texture2D *back=nullptr,*staging=nullptr;
 CHECK(chain->GetBuffer(0,IID_PPV_ARGS(&back)));
 D3D11_TEXTURE2D_DESC desc={};back->GetDesc(&desc);
 desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.MiscFlags=0;
 HRESULT hr=dev->CreateTexture2D(&desc,nullptr,&staging);if(FAILED(hr)){drop(back);return false;}
 ctx->CopyResource(staging,back);drop(back);
 D3D11_MAPPED_SUBRESOURCE mapped={};hr=ctx->Map(staging,0,D3D11_MAP_READ,0,&mapped);
 if(FAILED(hr)){drop(staging);return false;}
 result.resize(vw*vh);
 for(int y=0;y<vh;y++)for(int x=0;x<vw;x++)result[y*vw+x]=((BYTE*)mapped.pData)[y*mapped.RowPitch+x*4];
 ctx->Unmap(staging,0);drop(staging);return true;
}
static int pattern(int kind,int x,int y){
 if(kind==0)return ((x+y*2/3)/57%2)?210:32;
 if(kind==1)return ((x/60+y/60)%2)?210:32;
 return 32+(((x/5*173+y/7*53)^(x/29*29+y/41*97))&159);
}
bool render(BYTE*);
int motionTest(int setting){
 MoveWindow(view,0,0,W,H,TRUE);
 frameGen=setting;vector<BYTE> img(N,128);
 FILE* f=_wfopen(L"motion-test.txt",L"a");if(!f)return 11;
 for(int kind=0;kind<3;kind++)for(int dx:{8,18,26}){
  haveLast=false;duplicate=false;generated=0;
  for(int i=0;i<7;i++){
   int shift=i/2*dx;
   for(int y=0;y<H;y++)for(int x=0;x<W;x++)img[(y*W+x)*2]=pattern(kind,x+shift,y);
   sampleOutput=i==6;
   if(!render(img.data()))return 12;
  }
  if(generated!=2||vw!=W||vh!=H||result.size()!=W*H)return 13;
  double sum=0,seams=0;int n=0,edges=0;
  for(int y=32;y<H-32;y++)for(int x=32;x<W-32;x++){
   auto ref=[&](int col){return (pattern(kind,col+dx*5/2,y)-16)*255.0/219;};
   sum+=abs(result[y*W+x]-ref(x));n++;
   if(x%16==0){seams+=abs((result[y*W+x]-result[y*W+x-1])-(ref(x)-ref(x-1)));edges++;}
  }
  fprintf(f,"mode %d pattern %d pan %d mean %.3f boundary %.3f\n",setting,kind,dx,sum/n,seams/edges);fflush(f);
 }
 // A single repeated frame in a native 60 Hz stream must not arm generation.
 haveLast=false;sampleOutput=false;
 for(int i=0;i<8;i++){
  fill(img.begin(),img.end(),BYTE(i==4?3*10:i*10));
  if(interpolate(img.data()))return 15;
 }
 haveLast=false;
 for(int i=0;i<7;i++){
  fill(img.begin(),img.end(),BYTE((i/2)%2?220:24));
  if(interpolate(img.data()))return 16;
 }
 fclose(f);return 0;
}
