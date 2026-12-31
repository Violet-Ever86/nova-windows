// Build via tsf-list-selection.py. All learning and logs stay in a fresh
// temporary directory. Never activate an input profile or send system keys.
#include <windows.h>
#include <rime_api.h>
#include <cassert>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
static RimeApi* api;
static RimeSessionId session;
static ULONGLONG tick = 100;
static std::string committed;

struct Menu {
  int page = 0, index = 0;
  std::string text, preview;
};

static Menu read_menu() {
  RIME_STRUCT(RimeContext, c);
  assert(api->get_context(session, &c));
  Menu menu;
  menu.page = c.menu.page_no;
  menu.index = c.menu.highlighted_candidate_index;
  if (menu.index >= 0 && menu.index < c.menu.num_candidates)
    menu.text = c.menu.candidates[menu.index].text;
  if (c.commit_text_preview)
    menu.preview = c.commit_text_preview;
  api->free_context(&c);
  return menu;
}

static void collect() {
  RIME_STRUCT(RimeCommit, c);
  if (api->get_commit(session, &c)) {
    if (c.text)
      committed += c.text;
    api->free_commit(&c);
  }
}

// Only substitute the COM host and transport. Down/up and their Test
// callbacks are compiled unchanged, and the menu is produced by librime.
struct ITfContext;
struct WeaselTSF {
  struct {
    bool composing = true, ascii_mode = false;
  } _status;
  bool _async_edit = false, _needSurroundingSync = false, _hadExternalEdit = false;
  BOOL _fTestKeyDownPending = FALSE, _fTestKeyUpPending = FALSE;
  WPARAM _testKeyDownWParam = 0, _testKeyUpWParam = 0;
  LPARAM _testKeyDownLParam = 0;
  ULONGLONG _testKeyDownTick = 0, _testKeyUpTick = 0;
  unsigned arrows = 0;
  bool _IsComposing() { return _status.composing; }
  void _SyncSurroundingContext(ITfContext*) {}
  void _UpdateComposition(ITfContext*) { read_menu(); }
  void _ProcessKeyEvent(WPARAM vk, LPARAM flags, BOOL* eaten) {
    const bool up = (flags & 0x80000000) != 0;
    if (!up && vk == VK_DOWN)
      ++arrows;
    int key = int(vk);
    if (vk == VK_DOWN)
      key = 0xff54;
    if (vk == VK_NUMPAD5)
      key = 0xffb5;
    if (vk == VK_RETURN)
      key = 0xff0d;
    *eaten = api->process_key(session, key, up ? 1 << 30 : 0);
    collect();
    read_menu();
  }
  STDMETHODIMP OnTestKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnKeyDown(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnTestKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*);
  STDMETHODIMP OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL*);
};

static ULONGLONG SimulatedTime() { return tick; }
static SHORT NoModifiers(int) { return 0; }
#define GetTickCount64 SimulatedTime
#define GetKeyState NoModifiers
#include "key-handlers.inc"
#undef GetTickCount64
#undef GetKeyState

static void release(WeaselTSF& host, WPARAM vk) {
  BOOL eaten = FALSE;
  host.OnTestKeyUp(nullptr, vk, 0xc0000001, &eaten);
  if (eaten)
    host.OnKeyUp(nullptr, vk, 0xc0000001, &eaten);
}

static void type_quanpin() {
  committed.clear();
  api->clear_composition(session);
  api->set_property(session, "nova_lm_surrounding", "的版本");
  for (char ch : std::string("diejin")) {
    assert(api->process_key(session, ch, 0));
    read_menu();
    api->process_key(session, ch, 1 << 30);
    read_menu();
  }
}

static void check_repeats() {
  type_quanpin();
  WeaselTSF host;
  BOOL eaten = FALSE;
  host.OnTestKeyDown(nullptr, VK_DOWN, 1, &eaten);
  host.OnKeyDown(nullptr, VK_DOWN, 1, &eaten);
  host.OnKeyDown(nullptr, VK_DOWN, 0x40000001, &eaten);  // auto-repeat
  assert(host.arrows == 2);
  release(host, VK_DOWN);
  host.OnTestKeyDown(nullptr, VK_DOWN, 1, &eaten);  // test-only host
  release(host, VK_DOWN);
  host.OnKeyDown(nullptr, VK_DOWN, 1, &eaten);  // keydown-only host
  release(host, VK_DOWN);
  const auto row5 = read_menu();
  assert(host.arrows == 4 && row5.page == 0 && row5.index == 4);
  host.OnTestKeyDown(nullptr, VK_DOWN, 1, &eaten);
  const auto row6 = read_menu();
  assert(host.arrows == 5 && row6.page == 1 && row6.index == 0);
  tick += 1600;
  host.OnKeyDown(nullptr, VK_DOWN, 0x40000001, &eaten);  // new repeat, different flags
  assert(host.arrows == 6 && read_menu().index == 1);
  release(host, VK_DOWN);
  std::printf("PASS repeats, Test-only and KeyDown-only hosts, rows 5/6: %s/%s\n",
              row5.text.c_str(), row6.text.c_str());
}

static bool check(ULONGLONG delay, WPARAM confirm) {
  WeaselTSF host;
  type_quanpin();
  BOOL eaten = FALSE;
  for (int i = 1; i <= 4; ++i) {
    tick += 120;
    host.OnTestKeyDown(nullptr, VK_DOWN, 1, &eaten);
    assert(eaten);
    if (i == 2)  // Word can probe the same event twice.
      host.OnTestKeyDown(nullptr, VK_DOWN, 1, &eaten);
    if (i == 4)
      break;
    host.OnKeyDown(nullptr, VK_DOWN, 1, &eaten);
    release(host, VK_DOWN);
  }
  const auto shown = read_menu();
  assert(shown.page == 0 && shown.index == 4 && shown.text == shown.preview);
  tick += delay;
  host.OnKeyDown(nullptr, VK_DOWN, 1, &eaten);
  release(host, VK_DOWN);
  if (confirm == VK_LBUTTON) {
    api->select_candidate_on_current_page(session, shown.index);
    collect();
  } else if (confirm == 0) {
    api->commit_composition(session);
    collect();
  } else {
    host.OnTestKeyDown(nullptr, confirm, 1, &eaten);
    if (eaten)
      host.OnKeyDown(nullptr, confirm, 1, &eaten);
    release(host, confirm);
  }
  // Return explicitly requests the original pinyin in the Nova schema.
  const bool ok = host.arrows == 4 &&
                  committed == (confirm == VK_RETURN ? "diejin" : shown.text);
  const char* method = confirm == 0            ? "CommitComposition"
                       : confirm == VK_SPACE   ? "Space"
                       : confirm == VK_NUMPAD5 ? "KP5"
                       : confirm == VK_LBUTTON ? "Click"
                       : confirm == VK_RETURN  ? "Return"
                                               : "5";
  std::printf("%s delay=%llu confirm=%s down=%u selected=%s preview=%s commit=%s\n",
              ok ? "PASS" : "FAIL", delay, method,
              host.arrows, shown.text.c_str(), shown.preview.c_str(), committed.c_str());
  return ok;
}

int wmain(int argc, wchar_t** argv) {
  assert(argc == 2);
  const fs::path runtime(argv[1]);
  const auto dll = LoadLibraryExW((runtime / "rime.dll").c_str(), nullptr,
                                 LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
  assert(dll);
  auto get_api = reinterpret_cast<RimeApi* (*)()>(GetProcAddress(dll, "rime_get_api"));
  assert(get_api);
  api = get_api();
  const auto user_dir = fs::current_path() / "user";
  if (!fs::create_directory(user_dir)) {
    std::fputs("Expected a fresh test directory.\n", stderr);
    return 2;
  }
  const auto user = user_dir.u8string();
  const auto data = (runtime / "data").u8string();
  // Reproduce the fifth row 叠进 and the next page's 碟进 without personal data.
  std::ofstream(user_dir / "nova_learned.txt")
      << "dxjn\t迭进\t" << std::time(nullptr) << "\t0\t22\n"
      << "dxjn\t跌金\t" << std::time(nullptr) << "\t0\t18\n";
  RIME_STRUCT(RimeTraits, traits);
  traits.shared_data_dir = data.c_str();
  traits.user_data_dir = traits.log_dir = user.c_str();
  traits.app_name = "rime.nova.list_test";
  api->setup(&traits);
  api->initialize(nullptr);
  api->join_maintenance_thread();
  session = api->create_session();
  assert(session && api->select_schema(session, "nova"));
  api->set_option(session, "zrm", False);
  api->set_option(session, "quanpin", True);
  api->set_option(session, "ascii_mode", False);
  api->set_option(session, "inline_preedit", True);
  api->set_option(session, "typo_correct", True);
  api->set_property(session, "nova_layout", "quanpin");
  api->set_property(session, "nova_candidate_count", "4");
  api->set_property(session, "nova_lm_input_style", "edit_as_you_go");
  check_repeats();
  bool ok = check(1600, VK_SPACE);
  for (WPARAM key : {VK_SPACE, 0, VK_RETURN, VK_LBUTTON, int('5'), VK_NUMPAD5})
    ok &= check(0, key);
  api->destroy_session(session);
  api->finalize();
  return ok ? 0 : 1;
}
