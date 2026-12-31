// Console-only renderer benchmark. No desktop window or synthetic keyboard.
#include <NovaTheme.h>
#include <NovaRenderer.h>
#include <wincodec.h>
#include <psapi.h>
#include <iomanip>
#include <iostream>
#include <fstream>
#include <cmath>
#include <vector>
#include <array>
#include <stdexcept>
#include <chrono>
#include <algorithm>
using Microsoft::WRL::ComPtr;
using weasel::NovaRenderer;
namespace fs=std::filesystem;
#define TEST(x) do{if(!(x))throw std::runtime_error("line "+std::to_string(__LINE__)+" "+#x);}while(false)
#define CALL(x) TEST(SUCCEEDED(x))
using Tick=ULONGLONG;
static constexpr float scale=1.5f;
static constexpr UINT W=560,H=360;
static constexpr unsigned delay=1100;
static constexpr int warm=3;
double ms(){
 return std::chrono::duration<double,std::milli>(
   std::chrono::steady_clock::now().time_since_epoch()).count();
}
double cpu(){
 FILETIME a,b,u,k;
 TEST(GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u));
 auto value=[](FILETIME x){return (Tick(x.dwHighDateTime)<<32)+x.dwLowDateTime;};
 return (value(k)+value(u))*.0001;
}
double commit(){
 PROCESS_MEMORY_COUNTERS_EX m{sizeof(m)};
 TEST(GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS*)&m,sizeof(m)));
 return double(m.PrivateUsage)/1048576;
}
struct Content {
 NovaUIBlock block{};
 NovaUIContent value{};
 Content(){
  block.word.text="你好";block.from=0;block.to=5;
  value.letters="nihao";value.block_count=1;value.blocks=&block;
  value.cursor=5;
 }
};
struct Factory {
 ComPtr<IDWriteFactory> dw;
 ComPtr<IWICImagingFactory> wic;
 ComPtr<ID2D1Factory> d2d;
 Factory(){
  CALL(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(dw.GetAddressOf())));
  CALL(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)));
  CALL(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,d2d.GetAddressOf()));
 }
};
struct Surface {
 ComPtr<IWICBitmap> bitmap;
 ComPtr<ID2D1RenderTarget> rt;
 void init(Factory& f){
  CALL(f.wic->CreateBitmap(W,H,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bitmap));
  CALL(f.d2d->CreateWicBitmapRenderTarget(bitmap.Get(),D2D1::RenderTargetProperties(),&rt));
 }
 void draw(NovaRenderer& r,Tick now){
  TEST(r.width()*scale<=W && r.height()*scale<=H && r.width()>0 && r.height()>0);
  rt->BeginDraw();
  rt->Clear(D2D1::ColorF(0,0.f));
  TEST(r.Paint(rt.Get(),scale,-1,true,now));
  CALL(rt->EndDraw());
 }
 std::vector<BYTE> pixels(){
  std::vector<BYTE> rgba(W*H*4);
  CALL(bitmap->CopyPixels(nullptr,W*4,UINT(rgba.size()),rgba.data()));
  return rgba;
 }
};
struct Record {
 double prep{}, device{}, first{}, ready{}, paint{}, full{}, cpuwork{}, gap{}, memory{}, sleep_cpu{}, sleep_ms{};
 unsigned loaded{},loaded_pre{},w{},h{};
};
struct Case {
 int kind{};
 std::string name;
 Content content;
 NovaRenderer::Style style;
 NovaRenderer r;
 Factory *f{};
 Surface surf;
 double hidden_at=0;
 HWND window=nullptr;
 void init(Factory& graphics,int i){
  kind=i;name=i==0?"plain":i==1?"static":"motion";f=&graphics;
  auto path=fs::absolute(name+"/theme.yaml");
  style.theme.reset(nova_ui_theme_load(path.u8string().c_str()),nova_ui_theme_free);
  TEST(style.theme && std::string(nova_ui_theme_problems(style.theme.get())).empty());
  if(kind)style.theme_path=path;
  // The notification target is message-only. It never appears on the desktop.
  window=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,nullptr,nullptr);
  TEST(window);style.skin_window=window;
  surf.init(graphics);
 }
 ~Case(){r.Reset(); if(window)DestroyWindow(window);}
 void waitReady(){
  MSG msg{};
  auto t=ms();
  for(;;){
   if(PeekMessageW(&msg,window,NovaRenderer::kSkinReady,NovaRenderer::kSkinReady,PM_REMOVE))break;
   TEST(ms()-t<8000);
   TEST(MsgWaitForMultipleObjectsEx(0,nullptr,1000,QS_POSTMESSAGE,MWMO_INPUTAVAILABLE)!=WAIT_FAILED);
  }
  TEST(r.SkinReady());
 }
 void build(){TEST(r.BuildContent(f->dw.Get(),&content.value,style,640,false));}
 void suspend(Tick now){
#if NEW_HOST
  r.Suspend(now);
#else
  r.ResetTyping();r.ResetMotion();r.ResetLayout();
#endif
  TEST(!r.NextMotionFrame() && r.HitTest(30,30)==-1);
  hidden_at=ms();
 }
 Record present(int seq, bool preload){
  Record out{};
  const auto commit0=commit();
  if(preload){
#if NEW_HOST
   const auto count=nova_theme::loads.load();
   const auto t=ms();
   r.Preload(style);
   if(kind)waitReady();
   const auto done=ms();
   if(kind)TEST(r.PrepareDevice(surf.rt.Get()));
   out.device=ms()-done;out.prep=done-t;
   out.loaded_pre=nova_theme::loads.load()-count;
   TEST(out.loaded_pre==(kind?1:0));
#endif
  }
  const auto jobs=nova_theme::loads.load();
  const auto cpu0=cpu();
  const auto now=GetTickCount64();
  auto t=ms();
  if(!preload && hidden_at>0)out.gap=t-hidden_at;
#if NEW_HOST
  r.Resume(now);
#endif
  r.SyncTyping(seq,1,now);
  r.MotionActivity(now);
  build();
  if(kind&&!r.has_skin()){
   // The previous host can draw a bare layout before the asynchronous artwork arrives.
   surf.draw(r,now);
   out.first=ms()-t;
   waitReady();
   build();
  }
  TEST(r.has_skin()==(kind!=0)&&r.has_motion()==(kind==2));
  const auto ready=ms();
  surf.draw(r,GetTickCount64());
  const auto end=ms();
  out.full=end-t;out.ready=ready-t;out.paint=end-ready;
  out.cpuwork=cpu()-cpu0;
  out.loaded=nova_theme::loads.load()-jobs;
  if(out.first==0)out.first=out.full;
  out.w=UINT(std::ceil(scale*r.width()));out.h=UINT(std::ceil(scale*r.height()));
  out.memory=commit()-commit0;
  TEST((r.NextMotionFrame()!=0)==(kind==2));
#if NEW_HOST
  TEST(out.loaded==0);
#else
  TEST(out.loaded==(kind?1:0));
#endif
  return out;
 }
};

#if NEW_HOST
using Pixels=std::vector<BYTE>;
int difference(const Pixels& p,const Pixels& q,UINT x0,UINT y0,UINT x1,UINT y1){
 int n=0;
 for(UINT y=y0;y<y1;y++)for(UINT x=x0;x<x1;x++){
  size_t a=4*(y*W+x);
  if(memcmp(p.data()+a,q.data()+a,4))++n;
 }
 return n;
}
int lightpoints(const Pixels& p){
 int n=0;
 for(UINT y=9;y<58;y++)for(UINT x=163;x<280;x++){
  size_t a=4*(y*W+x);
  if(p[a]>140&&p[a+1]>140&&p[a+2]>140)++n;
 }
 return n;
}
void validate(){
 Factory g; Case c;c.init(g,2);auto& r=c.r;
 auto prepare=[&]{
   r.Preload(c.style);c.waitReady();TEST(r.PrepareDevice(c.surf.rt.Get()));
   TEST(!r.NextMotionFrame()&&!r.width()&&!r.height());
 };
 auto show=[&](Tick session,Tick now,UINT keys){
   r.Resume(now);r.SyncTyping(session,keys,now);r.MotionActivity(now);c.build();
   TEST(r.has_motion());c.surf.draw(r,now);TEST(r.NextMotionFrame());
   return c.surf.pixels();
 };
 auto draw=[&](Tick at){c.surf.draw(r,at);return c.surf.pixels();};
 prepare();
 auto start=show(11,10000,0);
 auto frozen=draw(11213);
 int moves=difference(frozen,start,8,4,430,125);
 TEST(moves>500);
 for(int level=0;level<=2;level++){
   const Tick now=(level+1)*100000;
   c.suspend(level?now-100000:11213);
   TEST(!r.NextMotionFrame()&&!r.height()&&!r.width());
   auto jobs=nova_theme::loads.load();
   if(level)r.TrimDeviceResources();
   if(level==2){r.Hibernate();prepare();}
   else if(level)TEST(r.PrepareDevice(c.surf.rt.Get()));
   auto resumed=show(12+level,now,0);
   int changed=difference(frozen,resumed,8,4,430,125);
   std::cout<<"level="<<level<<" animated_px="<<moves<<" changed_after_pause="<<changed
            <<" reloads="<<(nova_theme::loads.load()-jobs)<<std::endl;
   TEST(changed<30 && nova_theme::loads.load()==jobs+(level==2?1:0));
 }
 // Isolate the threshold from ambient animation. Same content on all frames.
 for(UINT i=1;i<=15;i++){
   r.SyncTyping(14,i,300000+i*100);
   draw(300000+i*100);
 }
 auto fifteen=draw(303300);
 r.SyncTyping(14,16,303400);
 auto triggered=draw(303400);
 auto mid=draw(303990);
 auto gathered=draw(305100);
 auto a=lightpoints(fifteen),b=lightpoints(triggered),d=lightpoints(gathered);
 auto particle=difference(mid,triggered,128,6,316,62);
 c.suspend(305100);
 auto reset=show(15,900000,1);
 int e=lightpoints(reset);
 std::cout<<"bright_pixels key15="<<a<<" key16_start="<<b<<" mid_diff="<<particle<<" gathered="<<d<<" reopen="<<e<<std::endl;
 TEST(d-a>350 && d-b>350 && d-e>350 && particle>1500);
 c.suspend(900000);
 std::cout<<"PASS pause, device trim, checkpoint, 16th key aggregation, new session"<<std::endl;
}
#endif

void print(std::ofstream& f,int i,const std::string& mode,const std::string& theme,const Record& x){
 f<<i<<","<<(i<=0?"warm":"valid")<<","<<mode<<","<<theme<<","<<x.prep<<","<<x.device<<","<<x.first<<","<<x.ready<<","<<x.paint<<","<<x.full<<","<<x.cpuwork<<","<<x.gap<<","<<x.memory<<","<<x.loaded_pre<<","<<x.loaded<<","<<x.w<<","<<x.h<<","<<x.sleep_cpu<<","<<x.sleep_ms<<std::endl;
}
void run(int n,const std::string& tag){
 Factory g;
 std::array<Case,3> c{};
 for(int i=0;i<3;i++)c[i].init(g,i);
 std::ofstream f(tag+".csv");
 f<<std::fixed<<std::setprecision(6)<<"cycle,status,mode,theme,preload_cpu_assets_ms,prepare_device_ms,first_paint_ms,layout_and_ready_ms,full_paint_ms,full_ms,cpu_ms,hidden_ms,private_delta_mib,preload_jobs,input_jobs,width,height,idle_cpu_all_ms,idle_wall_ms\n";
 int seq=10;
 for(int i=1-warm;i<=n;i++){
  for(int j=0;j<3;j++){
   auto& x=c[(j+i+3)%3];x.r.Reset();
   auto a=x.present(++seq,true);
   if(NEW_HOST)print(f,i,"preload",x.name,a);
   x.suspend(GetTickCount64());
  }
  auto before=cpu(),t0=ms();
  Sleep(760);
#if !NEW_HOST
  for(auto& x:c)x.r.Reset(); // previous 750 ms retention expiry
#endif
  Sleep(delay-760);
  auto elapsed=ms()-t0;
  auto idlecpu=cpu()-before;
  for(int j=0;j<3;j++){
   auto& x=c[(j+i+3)%3];
   TEST(x.r.NextMotionFrame()==0);
   auto a=x.present(++seq,false);
   a.sleep_cpu=idlecpu;a.sleep_ms=elapsed;
   TEST(a.gap>=1000);
   print(f,i,NEW_HOST?"resume":"cold",x.name,a);
   x.suspend(GetTickCount64());
  }
  if(i%10==0||i==n)std::cout<<tag<<" completed "<<i<<"/"<<n<<std::endl;
 }
 TEST(f.good());
}
int main(int argc,char** argv)try{
 TEST(argc==4);
 CALL(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
 nova_theme::component=fs::absolute(fs::path(argv[1])/"NovaSkinRenderer.dll");
 TEST(fs::is_regular_file(nova_theme::component));
 TEST(fs::is_regular_file(nova_theme::component.parent_path()/"NovaMotionRenderer.dll"));
#if NEW_HOST
 if(std::string(argv[2])=="verify")validate();else
#endif
 run(std::stoi(argv[2]),argv[3]);
 CoUninitialize();
 return 0;
}catch(const std::exception& e){
 std::cerr<<"ERROR: "<<e.what()<<std::endl;return 1;
}
