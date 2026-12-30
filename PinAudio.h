// Some HD60 S drivers expose stereo PCM on the video filter itself.
struct PinAudio:Sink{
 HWAVEOUT output=nullptr;
 WAVEHDR buffers[6]={}; short samples[6][4096];int slot=0;
 HRESULT STDMETHODCALLTYPE SampleCB(double,IMediaSample* s) override{
  BYTE* data=nullptr;if(FAILED(s->GetPointer(&data)))return S_OK;
  int left=s->GetActualDataLength()&~3;
  if(left<=0)return S_OK;
  enqueue(data,left,false);
  short* src=(short*)data;int level=0;
  while(left>0){
   int bytes=min(left,8192),v=volume.load();
   auto& header=buffers[slot];bool play=v&&output&&!(header.dwFlags&WHDR_INQUEUE);
   for(int i=0;i<bytes/2;i++){
    level=max(level,abs((int)src[i]));
    if(play)samples[slot][i]=src[i]*v/100;
   }
   if(play){header.dwBufferLength=bytes;if(!waveOutWrite(output,&header,sizeof header))played++;else audioState=-2;slot=(slot+1)%6;}
   src+=bytes/2;left-=bytes;
  }
  peak=max(peak.load(),level);return S_OK;
 }
 void close(){
  if(output){waveOutReset(output);for(auto& b:buffers)waveOutUnprepareHeader(output,&b,sizeof b);waveOutClose(output);output=nullptr;}
  slot=0;
 }
 bool connect(IGraphBuilder* graph,IBaseFilter* cam){
  IEnumPins* pins=nullptr;if(FAILED(cam->EnumPins(&pins)))return false;
  IPin* pin=nullptr;IPin* source=nullptr;
  while(!source&&pins->Next(1,&pin,nullptr)==S_OK){
   PIN_DIRECTION dir;IEnumMediaTypes* types=nullptr;
   if(SUCCEEDED(pin->QueryDirection(&dir))&&dir==PINDIR_OUTPUT&&SUCCEEDED(pin->EnumMediaTypes(&types))){
    AM_MEDIA_TYPE* mt=nullptr;
    while(types->Next(1,&mt,nullptr)==S_OK){
     bool audio=mt->majortype==MEDIATYPE_Audio;
     CoTaskMemFree(mt->pbFormat);drop(mt->pUnk);CoTaskMemFree(mt);
     if(audio){source=pin;source->AddRef();break;}
    }
    drop(types);
   }
   drop(pin);
  }
  drop(pins);if(!source)return false;
  IBaseFilter *tap=nullptr,*end=nullptr;Grabber* grab=nullptr;IPin *input=nullptr,*out=nullptr,*dest=nullptr;
  auto getPin=[](IBaseFilter* filter,PIN_DIRECTION dir,IPin** result){
   IEnumPins* list=nullptr;IPin* p=nullptr;if(FAILED(filter->EnumPins(&list)))return false;
   while(list->Next(1,&p,nullptr)==S_OK){PIN_DIRECTION d;if(SUCCEEDED(p->QueryDirection(&d))&&d==dir){*result=p;break;}drop(p);}
   drop(list);return *result!=nullptr;
  };
  bool ok=[&]()->bool{
   CHECK(CoCreateInstance(grabID,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&tap)));
   CHECK(CoCreateInstance(nullID,NULL,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&end)));
   CHECK(graph->AddFilter(tap,L"Card PCM"));CHECK(graph->AddFilter(end,L"Audio sink"));
   CHECK(tap->QueryInterface(igID,(void**)&grab));
   AM_MEDIA_TYPE fmt={};fmt.majortype=MEDIATYPE_Audio;fmt.subtype=MEDIASUBTYPE_PCM;fmt.formattype=FORMAT_WaveFormatEx;
   CHECK(grab->SetMediaType(&fmt));
   if(!getPin(tap,PINDIR_INPUT,&input)||!getPin(tap,PINDIR_OUTPUT,&out)||!getPin(end,PINDIR_INPUT,&dest))return false;
   CHECK(graph->ConnectDirect(source,input,NULL));CHECK(graph->ConnectDirect(out,dest,NULL));
   AM_MEDIA_TYPE connected={};CHECK(grab->GetConnectedMediaType(&connected));
   WAVEFORMATEX wave={};
   if(connected.cbFormat>=sizeof(wave))memcpy(&wave,connected.pbFormat,sizeof(wave));
   CoTaskMemFree(connected.pbFormat);drop(connected.pUnk);
   if(wave.nChannels!=2||wave.wBitsPerSample!=16||wave.nBlockAlign!=4||!wave.nSamplesPerSec)return false;
   CHECK(grab->SetCallback(this,0));rate=wave.nSamplesPerSec;
   wave.wFormatTag=WAVE_FORMAT_PCM;wave.cbSize=0;
   if(!waveOutOpen(&output,WAVE_MAPPER,&wave,0,0,CALLBACK_NULL)){
    for(int i=0;i<6;i++){buffers[i]={};buffers[i].lpData=(char*)samples[i];buffers[i].dwBufferLength=8192;waveOutPrepareHeader(output,&buffers[i],sizeof(WAVEHDR));}
   }
   audioState=output?1:-2;return true;
  }();
  if(!ok){if(end)graph->RemoveFilter(end);if(tap)graph->RemoveFilter(tap);}
  drop(input);drop(out);drop(dest);drop(grab);drop(tap);drop(end);drop(source);return ok;
 }
} pinAudio;

