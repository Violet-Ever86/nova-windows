// Use the repository's test-only worker gate, not the timing harness's unmodified pool.
#include <NovaTheme.h>
namespace nova_theme { inline auto& loads=lookups; }
#define main unused_timing_entry
#include "bench.cpp"
#undef main
namespace {
using RequestPtr=std::shared_ptr<nova_theme::Request>;
RequestPtr block(Case& c){
 TEST(!nova_theme::next);
 auto job=std::make_shared<nova_theme::Request>(nova_theme::component);
 nova_theme::next=job;
 c.r.Preload(c.style);
 TEST(WaitForSingleObject(job->entered,nova_theme::kTimeout)==WAIT_OBJECT_0);
 TEST(!c.r.SkinReady()&&!c.r.NextMotionFrame()&&!c.r.width());
 return job;
}
void release(RequestPtr job){
 TEST(SetEvent(job->proceed));
 TEST(WaitForSingleObject(job->finished,nova_theme::kTimeout)==WAIT_OBJECT_0);
 TEST(!job->timed_out);
}
void noPending(Case& c){
 MSG msg{};
 TEST(!PeekMessageW(&msg,c.window,NovaRenderer::kSkinReady,NovaRenderer::kSkinReady,PM_REMOVE));
 TEST(!c.r.SkinReady());
}
void regress(){
 Factory g;
 Case test,plain,stat;
 test.init(g,2);plain.init(g,0);stat.init(g,1);
 auto& host=test.r;
 {
  // While a pre-load has not obtained its component path, input must still be usable.
  auto slow=block(test);
  host.Preload(test.style);
  TEST(nova_theme::submissions==1);
  TEST(!host.PrepareDevice(test.surf.rt.Get()));
  host.Resume(1000);
  host.SyncTyping(1,1,1000);
  test.build();
  TEST(!host.has_skin()&&!host.has_motion());
  test.surf.draw(host,1000);
  NovaUIHit h{};
  TEST(host.GetHit(0,&h));
  TEST(host.HitTest(h.rect.x+.5*h.rect.width,h.rect.y+.5*h.rect.height)>=0);
  plain.build();
  plain.surf.draw(plain.r,1000);
  TEST(test.surf.pixels()==plain.surf.pixels());
  TEST(!slow->timed_out);
  release(slow);
  test.waitReady();
  test.build();
  TEST(host.has_motion()&&host.has_skin());
  test.surf.draw(host,1090);
  TEST(host.NextMotionFrame()>0);
  TEST(test.surf.pixels()!=plain.surf.pixels());
  TEST(nova_theme::submissions==1);
  test.suspend(1100);
  std::cout<<"PASS first input while artwork blocked: plain layout pixel match, hits enabled, skin adopted after completion, one submission"<<std::endl;
 }
 {
  // An older in-flight decode cannot overwrite a different theme on the same window.
  host.Reset();
  auto motion=test.style;
  auto stale=block(test);
  test.style=stat.style;
  test.style.skin_window=test.window;
  auto newer=block(test);
  release(newer);
  test.waitReady();
  host.Resume(3000);
  host.SyncTyping(2,1,3000);
  test.build();
  TEST(host.has_skin()&&!host.has_motion());
  test.surf.draw(host,3000);
  auto snapshot=test.surf.pixels();
  release(stale);
  noPending(test);
  test.build();
  TEST(host.has_skin()&&!host.has_motion());
  test.surf.draw(host,3020);
  TEST(test.surf.pixels()==snapshot);
  TEST(!host.NextMotionFrame());
  test.suspend(3030);
  test.style=motion;
  std::cout<<"PASS theme overtaking: late completion ignored on same HWND; no stale notification, no image change"<<std::endl;
 }
 {
  auto abandoned=block(test);
  host.Hibernate();
  release(abandoned);
  noPending(test);
  TEST(!host.width()&&!host.NextMotionFrame());
  auto restarted=block(test);
  release(restarted);test.waitReady();
  TEST(!host.width()&&!host.NextMotionFrame());
  host.Resume(4000);
  host.SyncTyping(3,1,4000);
  test.build();
  test.surf.draw(host,4000);
  TEST(host.has_motion()&&host.NextMotionFrame());
  test.suspend(4050);
  std::cout<<"PASS hibernate with preload pending: cancelled result discarded and retry succeeds"<<std::endl;
 }
 {
  // A keyed scene should retain visible light and an airborne lamp, but no key data.
  host.Resume(5000);
  host.SyncTyping(4,1,5000);
  test.build();
  test.surf.draw(host,5000);
  test.surf.draw(host,5460);
  auto before=test.surf.pixels();
  test.suspend(5700);
  host.TrimDeviceResources();
  host.Hibernate();
  auto restored=block(test);
  release(restored);test.waitReady();
  TEST(host.PrepareDevice(test.surf.rt.Get()));
  host.Resume(720000);
  host.SyncTyping(5,0,720000);
  test.build();test.surf.draw(host,720000);
  auto after=test.surf.pixels();
  auto diff=difference(before,after,8,4,430,125);
  std::cout<<"active_checkpoint_sky_diff="<<diff<<std::endl;
  TEST(diff<30);
  test.surf.draw(host,720620);
  TEST(difference(after,test.surf.pixels(),8,4,430,125)>500);
  test.suspend(720620);
  std::cout<<"PASS keyed scene, frozen visual state and continued playback after hibernation"<<std::endl;
 }
}
}
int main(int argc,char** argv)try{
 TEST(argc==2);
 CALL(CoInitializeEx(nullptr,COINIT_MULTITHREADED));
 nova_theme::component=fs::absolute(fs::path(argv[1])/"NovaSkinRenderer.dll");
 regress();
 CoUninitialize();
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}