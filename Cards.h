#pragma once
#include <dvdmedia.h>
#include <emmintrin.h>

enum Model { Auto, Neo, HD60X, HD60SPlus, HD60S };
const wchar_t* names[]={L"Auto",L"Neo",L"HD60 X",L"HD60 S+",L"HD60 S"};
Model active=Auto;
wstring selected;
struct Device {wstring name,id;Model model;};

Model identify(wstring name){
 wstring key;
 for(wchar_t c:name)if(iswalnum(c)||c==L'+')key+=towupper(c);
 if(key.find(L"HD60S+")!=wstring::npos||key.find(L"HD60SPLUS")!=wstring::npos)return HD60SPlus;
 if(key.find(L"HD60X")!=wstring::npos)return HD60X;
 if(key.find(L"HD60S")!=wstring::npos)return HD60S;
 if(key.find(L"GAMECAPTURENEO")!=wstring::npos||key.find(L"ELGATONEO")!=wstring::npos)return Neo;
 return Auto;
}
vector<Device> devices(const wstring& wanted=L"",IBaseFilter** camera=nullptr){
 vector<Device> result;
 ICreateDevEnum* list=nullptr;IEnumMoniker* it=nullptr;IMoniker* mon;
 if(FAILED(CoCreateInstance(CLSID_SystemDeviceEnum,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&list))))return result;
 list->CreateClassEnumerator(CLSID_VideoInputDeviceCategory,&it,0);drop(list);
 if(!it)return result;
 while(it->Next(1,&mon,NULL)==S_OK){
  IPropertyBag* bag=nullptr;VARIANT v;VariantInit(&v);
  if(SUCCEEDED(mon->BindToStorage(NULL,NULL,IID_PPV_ARGS(&bag)))){
   if(SUCCEEDED(bag->Read(L"FriendlyName",&v,NULL))&&v.vt==VT_BSTR){
    Model model=identify(v.bstrVal);LPOLESTR id=nullptr;
    if(model!=Auto&&SUCCEEDED(mon->GetDisplayName(nullptr,nullptr,&id))){
     if(camera&&wanted==id)mon->BindToObject(NULL,NULL,IID_PPV_ARGS(camera));result.push_back({v.bstrVal,id,model});CoTaskMemFree(id);
    }
   }
   VariantClear(&v);drop(bag);
  }
  drop(mon);
 }
 drop(it);return result;
}

enum Format { Invalid,Yuy2,Nv12,Uyvy };
struct Video {
 Format format=Invalid;
 int stride=0;
 int rows=0;
 REFERENCE_TIME interval=0;
};
Video video;
Video describe(const AM_MEDIA_TYPE& mt,REFERENCE_TIME** clock=nullptr){
 const GUID nv12={0x3231564e,0,0x0010,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
 Format f=mt.subtype==MEDIASUBTYPE_YUY2?Yuy2:mt.subtype==nv12?Nv12:mt.subtype==MEDIASUBTYPE_UYVY?Uyvy:Invalid;
 if(!f||!mt.pbFormat)return {};
 BITMAPINFOHEADER* h;REFERENCE_TIME* t;
 if(mt.formattype==FORMAT_VideoInfo&&mt.cbFormat>=sizeof(VIDEOINFOHEADER)){
  auto p=(VIDEOINFOHEADER*)mt.pbFormat;h=&p->bmiHeader;t=&p->AvgTimePerFrame;
 }else if(mt.formattype==FORMAT_VideoInfo2&&mt.cbFormat>=sizeof(VIDEOINFOHEADER2)){
  auto p=(VIDEOINFOHEADER2*)mt.pbFormat;h=&p->bmiHeader;t=&p->AvgTimePerFrame;
 }else return {};
 if(h->biWidth!=W||(h->biHeight!=H&&h->biHeight!=-H))return {};
 int rows=f==Nv12?H+H/2:H,stride=f==Nv12?W:W*2;
 if(h->biSizeImage&&h->biSizeImage%rows==0&&h->biSizeImage/rows>=stride&&h->biSizeImage/rows<=stride+512)stride=h->biSizeImage/rows;
 if(clock)*clock=t;
 return {f,stride,rows,*t};
}
bool unpack(const Video& v,const BYTE* src,int length,BYTE* dst){
 if(!v.format||length<v.stride*v.rows)return false;
 if(v.format==Yuy2&&v.stride==W*2){memcpy(dst,src,N);return true;}
 for(int y=0;y<H;y++){
  const BYTE* line=src+y*v.stride;BYTE* out=dst+y*W*2;
  if(v.format==Yuy2){memcpy(out,line,W*2);continue;}
  if(v.format==Nv12){
   const BYTE* uv=src+(H+y/2)*v.stride;
   for(int x=0;x<W;x+=16){
    auto a=_mm_loadu_si128((const __m128i*)(line+x)),b=_mm_loadu_si128((const __m128i*)(uv+x));
    _mm_storeu_si128((__m128i*)(out+x*2),_mm_unpacklo_epi8(a,b));
    _mm_storeu_si128((__m128i*)(out+x*2+16),_mm_unpackhi_epi8(a,b));
   }
  }else for(int x=0;x<W*2;x+=16){
   auto a=_mm_loadu_si128((const __m128i*)(line+x));
   _mm_storeu_si128((__m128i*)(out+x),_mm_or_si128(_mm_slli_epi16(a,8),_mm_srli_epi16(a,8)));
  }
 }
 return true;
}
bool configure(IAMStreamConfig* cfg){
 int count=0,size=0;
 if(FAILED(cfg->GetNumberOfCapabilities(&count,&size))||size<=0)return false;
 vector<BYTE> caps(size);
 struct Choice{AM_MEDIA_TYPE* mt;REFERENCE_TIME* t;REFERENCE_TIME period;int rank;};
 vector<Choice> options;vector<AM_MEDIA_TYPE*> allocated;
 for(int i=0;i<count;i++){
  AM_MEDIA_TYPE* mt=nullptr;
  if(cfg->GetStreamCaps(i,&mt,caps.data())!=S_OK||!mt)continue;
  allocated.push_back(mt);REFERENCE_TIME* t=nullptr;auto v=describe(*mt,&t);
  if(!v.format||!t)continue;
  auto c=(VIDEO_STREAM_CONFIG_CAPS*)caps.data();
  for(REFERENCE_TIME p:{166667LL,166833LL,166666LL,(long long)*t,333333LL,333667LL}){
   if(p<160000||p>340000)continue;
   if(size>=sizeof(*c)&&p!=*t&&c->MinFrameInterval>0&&c->MaxFrameInterval>=c->MinFrameInterval&&(p<c->MinFrameInterval||p>c->MaxFrameInterval))continue;
   options.push_back({mt,t,p,(p>170000?10:0)+int(v.format)});
  }
 }
 stable_sort(options.begin(),options.end(),[](const Choice&a,const Choice&b){return a.rank<b.rank;});
 bool ok=false;
 for(auto opt:options){*opt.t=opt.period;if(cfg->SetFormat(opt.mt)==S_OK){ok=true;break;}}
 for(auto mt:allocated){CoTaskMemFree(mt->pbFormat);drop(mt->pUnk);CoTaskMemFree(mt);}
 return ok;
}
int cardTests(){
 if(identify(L"Elgato Game Capture Neo")!=Neo||identify(L"Game Capture HD60 S (#01)")!=HD60S||
 identify(L"Elgato HD60 S+")!=HD60SPlus||identify(L"Game Capture HD60 S Plus")!=HD60SPlus||
 identify(L"Elgato HD60 X")!=HD60X||identify(L"Microphone (HD60X)")!=HD60X||
 identify(L"HD60 Pro")!=Auto||identify(L"Webcam")!=Auto)return 1;
 vector<BYTE> input(N),out(N);for(int i=0;i<N;i++)input[i]=BYTE(i*7+i/133);
 for(auto fmt:{Yuy2,Nv12,Uyvy}){
  Video v={fmt,fmt==Nv12?W:W*2,fmt==Nv12?H*3/2:H,166667};
  if(unpack(v,input.data(),v.stride*v.rows-1,out.data())||!unpack(v,input.data(),N,out.data()))return 2;
  for(int i=0;i<N;i++){
   int x=i/2%W,y=i/(2*W);
   int index=fmt==Yuy2?i:fmt==Uyvy?(i^1):(i%2?(H+y/2)*W+x:y*W+x);
   if(out[i]!=input[index])return 3;
  }
 }
 return 0;
}

